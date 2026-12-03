#include "core/Library.h"

#include "core/Crypto.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace core {

namespace {

/// The schema version this Termnix writes.
constexpr int SchemaVersion = 7;

/// The value sealed into a new library to recognise its key later.
constexpr QLatin1StringView KeyCheck("termnix library");

/// The tables. Secrets are sealed with the library key. A protection holds the sealed item key of a
/// collection or host; a sealed record holds a subcollection, host or trusted host key of a
/// protected collection, or the details of a protected host, sealed with that key. Port forwarding
/// rules and serial settings are JSON.
constexpr std::array<const char *, 8> Schema{
    "CREATE TABLE meta (key TEXT PRIMARY KEY, value BLOB)",
    R"(CREATE TABLE collections (id TEXT PRIMARY KEY, parent_id TEXT NOT NULL DEFAULT '',
        name TEXT NOT NULL, description TEXT NOT NULL DEFAULT '', color TEXT NOT NULL DEFAULT '',
        icon TEXT NOT NULL DEFAULT 'Server', position INTEGER NOT NULL DEFAULT 0,
        expanded INTEGER NOT NULL DEFAULT 1, default_identity TEXT NOT NULL DEFAULT '',
        default_jump_host TEXT NOT NULL DEFAULT '', scheme TEXT NOT NULL DEFAULT ''))",
    R"(CREATE TABLE hosts (id TEXT PRIMARY KEY, collection_id TEXT NOT NULL DEFAULT '',
        name TEXT NOT NULL, description TEXT NOT NULL DEFAULT '', color TEXT NOT NULL DEFAULT '',
        icon TEXT NOT NULL DEFAULT 'Server', favorite INTEGER NOT NULL DEFAULT 0,
        position INTEGER NOT NULL DEFAULT 0, protocol TEXT NOT NULL DEFAULT 'ssh',
        address TEXT NOT NULL DEFAULT '', port INTEGER NOT NULL DEFAULT 22,
        identity_id TEXT NOT NULL DEFAULT '', user TEXT NOT NULL DEFAULT '',
        auth_method TEXT NOT NULL DEFAULT 'password', password BLOB,
        key_id TEXT NOT NULL DEFAULT '', certificate TEXT NOT NULL DEFAULT '',
        use_agent INTEGER NOT NULL DEFAULT 1, jump_host TEXT NOT NULL DEFAULT '',
        keep_alive INTEGER NOT NULL DEFAULT 60, startup_command TEXT NOT NULL DEFAULT '',
        encoding TEXT NOT NULL DEFAULT 'UTF-8', forwards TEXT NOT NULL DEFAULT '',
        serial TEXT NOT NULL DEFAULT '', last_connected INTEGER NOT NULL DEFAULT 0,
        scheme TEXT NOT NULL DEFAULT ''))",
    R"(CREATE TABLE identities (id TEXT PRIMARY KEY, name TEXT NOT NULL,
        user TEXT NOT NULL DEFAULT '', auth_method TEXT NOT NULL DEFAULT 'password', password BLOB,
        key_id TEXT NOT NULL DEFAULT '', certificate TEXT NOT NULL DEFAULT '',
        use_agent INTEGER NOT NULL DEFAULT 1))",
    R"(CREATE TABLE keys (id TEXT PRIMARY KEY, name TEXT NOT NULL, type TEXT NOT NULL DEFAULT '',
        public_key TEXT NOT NULL DEFAULT '', private_key BLOB, passphrase BLOB))",
    "CREATE TABLE protections (id TEXT PRIMARY KEY, data BLOB NOT NULL)",
    R"(CREATE TABLE sealed (id TEXT PRIMARY KEY, owner TEXT NOT NULL, kind TEXT NOT NULL,
        data BLOB NOT NULL))",
    R"(CREATE TABLE host_keys (id TEXT PRIMARY KEY, address TEXT NOT NULL, port INTEGER NOT NULL,
        type TEXT NOT NULL, key TEXT NOT NULL, added INTEGER NOT NULL))",
};

/// What brings a library of an older schema to the next one, by the schema it starts from. Older
/// ones than the first here are refused.
const QMap<int, QStringList> &migrations()
{
    static const QMap<int, QStringList> list{
        // The terminal colour schemes of hosts and collections.
        {6,
         {u"ALTER TABLE collections ADD COLUMN scheme TEXT NOT NULL DEFAULT ''"_s,
          u"ALTER TABLE hosts ADD COLUMN scheme TEXT NOT NULL DEFAULT ''"_s}},
    };
    return list;
}

/// Makes the folder and file of a library, when they are missing, and lets only their owner read
/// them: names, addresses and trusted keys are not sealed. The files SQLite keeps beside the
/// library get the same; new ones take the library's permissions.
void makePrivate(const QString &path)
{
    constexpr QFileDevice::Permissions OwnerOnly = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    QDir().mkpath(QFileInfo(path).absolutePath(), OwnerOnly | QFileDevice::ExeOwner);
    if (!QFileInfo::exists(path)) {
        // Opening it says why when it cannot be made.
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly, OwnerOnly)) {
            return;
        }
    }
    for (const QString &name : {path, path + u"-wal"_s, path + u"-shm"_s}) {
        if (QFileInfo::exists(name) && !QFile::setPermissions(name, OwnerOnly)) {
            qWarning("The permissions of %s cannot be changed", qPrintable(name));
        }
    }
}

} // namespace

Library::Library(QString connection, QByteArray key)
    : m_connection(std::move(connection))
    , m_key(std::move(key))
{}

Library::~Library()
{
    {
        QSqlDatabase db = QSqlDatabase::database(m_connection, false);
        db.close();
    }
    QSqlDatabase::removeDatabase(m_connection);
}

QString Library::defaultPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
           QStringLiteral("/termnix/library.db");
}

Result<std::unique_ptr<Library>> Library::open(const QString &path, const QByteArray &key)
{
    if (!key.isEmpty() && key.size() != crypto::KeySize) {
        return fail(QStringLiteral("library key has a wrong size"));
    }
    makePrivate(path);
    const QString connection = QStringLiteral("library-") + QUuid::createUuid().toString();
    std::unique_ptr<Library> library(new Library(connection, key));
    library->m_path = path;
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
    db.setDatabaseName(path);
    if (!db.open()) {
        return fail(QStringLiteral("opening %1 failed: %2").arg(path, db.lastError().text()));
    }
    QSqlQuery pragma(db);
    pragma.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
    // Deleted rows are overwritten, so that what a protection seals leaves no plain copy behind.
    pragma.exec(QStringLiteral("PRAGMA secure_delete=ON"));
    if (auto prepared = library->prepareSchema(); !prepared) {
        return std::unexpected(prepared.error());
    }
    // A library opened locked is checked when it is unlocked.
    if (auto checked = key.isEmpty() ? Result<void>{} : library->checkKey(); !checked) {
        return std::unexpected(checked.error());
    }
    library->reload();
    return library;
}

Result<void> Library::prepareSchema()
{
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    int version = 0;
    if (q.exec(QStringLiteral("SELECT value FROM meta WHERE key = 'schema'")) && q.next()) {
        version = q.value(0).toInt();
    }
    if (version > SchemaVersion) {
        return fail(
            QStringLiteral("library schema %1 is newer than %2").arg(version).arg(SchemaVersion),
            tr("The library was written by a newer version of Termnix."));
    }
    if (version == SchemaVersion) {
        return {};
    }
    if (version > 0 && version < migrations().firstKey()) {
        return fail(
            QStringLiteral("library schema %1 is older than %2").arg(version).arg(SchemaVersion),
            tr("The library was written by a version of Termnix that is no longer supported."));
    }
    QStringList statements;
    if (version == 0) {
        for (const char *statement : Schema) {
            statements.append(QString::fromLatin1(statement));
        }
    } else {
        for (int from = version; from < SchemaVersion; ++from) {
            statements.append(migrations().value(from));
        }
        qInfo("Bringing the library from schema %d to %d", version, SchemaVersion);
    }
    db.transaction();
    for (const QString &statement : std::as_const(statements)) {
        if (!q.exec(statement)) {
            db.rollback();
            return fail(QStringLiteral("preparing the library failed: ") + q.lastError().text());
        }
    }
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO meta (key, value) VALUES ('schema', ?)"));
    q.addBindValue(SchemaVersion);
    if (!q.exec() || !db.commit()) {
        db.rollback();
        return fail(QStringLiteral("marking the schema failed: ") + q.lastError().text());
    }
    return {};
}

Result<void> Library::checkKey()
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (q.exec(QStringLiteral("SELECT value FROM meta WHERE key = 'check'")) && q.next()) {
        if (unseal(QStringLiteral("meta:check"), q.value(0).toByteArray()) != KeyCheck) {
            return fail(QStringLiteral("the library key does not open the library"),
                        tr("The library cannot be opened with this key."));
        }
        return {};
    }
    q.prepare(QStringLiteral("INSERT INTO meta (key, value) VALUES ('check', ?)"));
    q.addBindValue(seal(QStringLiteral("meta:check"), KeyCheck));
    if (!q.exec()) {
        return fail(QStringLiteral("marking the library failed: ") + q.lastError().text());
    }
    return {};
}

QByteArray Library::seal(const QString &aad, const QString &secret) const
{
    QByteArray plain = secret.toUtf8();
    const std::optional<QByteArray> sealed = crypto::seal(m_key, plain, aad.toUtf8());
    crypto::wipe(plain);
    return sealed.value_or(QByteArray());
}

std::optional<QString> Library::unseal(const QString &aad, const QByteArray &sealed) const
{
    if (sealed.isEmpty()) {
        return QString();
    }
    std::optional<QByteArray> plain = crypto::open(m_key, sealed, aad.toUtf8());
    if (!plain) {
        return std::nullopt;
    }
    QString secret = QString::fromUtf8(*plain);
    crypto::wipe(*plain);
    return secret;
}

std::optional<QString> Library::readSecret(const QString &table, const QString &column,
                                           const QString &id) const
{
    if (isLocked()) {
        return std::nullopt;
    }
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT %1 FROM %2 WHERE id = ?").arg(column, table));
    q.addBindValue(id);
    if (!q.exec() || !q.next()) {
        return std::nullopt;
    }
    return unseal(table + u':' + id + u':' + column, q.value(0).toByteArray());
}

std::optional<QString> Library::password(const QString &owner, const QString &id) const
{
    if (owner == u"identity") {
        return readSecret(QStringLiteral("identities"), QStringLiteral("password"), id);
    }
    // A host whose record is sealed keeps its password with it, readable while unlocked.
    if (const auto sealed = m_sealedPasswords.constFind(id); sealed != m_sealedPasswords.cend()) {
        return *sealed;
    }
    if (const auto h = host(id); h && !h->protection.isEmpty()) {
        return std::nullopt;
    }
    return readSecret(QStringLiteral("hosts"), QStringLiteral("password"), id);
}

std::optional<QString> Library::privateKey(const QString &id) const
{
    return readSecret(QStringLiteral("keys"), QStringLiteral("private_key"), id);
}

std::optional<QString> Library::passphrase(const QString &id) const
{
    return readSecret(QStringLiteral("keys"), QStringLiteral("passphrase"), id);
}

std::optional<Collection> Library::collection(const QString &id) const
{
    const auto it = std::ranges::find(m_collections, id, &Collection::id);
    return it == m_collections.end() ? std::nullopt : std::optional(*it);
}

std::optional<Host> Library::host(const QString &id) const
{
    const auto it = std::ranges::find(m_hosts, id, &Host::id);
    return it == m_hosts.end() ? std::nullopt : std::optional(*it);
}

std::optional<Identity> Library::identity(const QString &id) const
{
    const auto it = std::ranges::find(m_identities, id, &Identity::id);
    return it == m_identities.end() ? std::nullopt : std::optional(*it);
}

std::optional<Key> Library::key(const QString &id) const
{
    const auto it = std::ranges::find(m_keys, id, &Key::id);
    return it == m_keys.end() ? std::nullopt : std::optional(*it);
}

QList<Host> Library::hostsIn(const QString &collectionId) const
{
    QStringList ids{collectionId};
    for (qsizetype i = 0; i < ids.size(); ++i) {
        for (const Collection &c : m_collections) {
            if (c.parentId == ids.at(i)) {
                ids.append(c.id);
            }
        }
    }
    QList<Host> result;
    for (const Host &h : m_hosts) {
        if (ids.contains(h.collectionId)) {
            result.append(h);
        }
    }
    return result;
}

QStringList Library::lockedItemsIn(const QString &collectionId) const
{
    QStringList ids{collectionId};
    QStringList locked;
    for (qsizetype i = 0; i < ids.size(); ++i) {
        for (const Collection &c : m_collections) {
            if (c.parentId != ids.at(i)) {
                continue;
            }
            // A locked collection's contents are not in the library until it is unlocked.
            if (c.protection == c.id && !isUnlocked(c.id)) {
                locked.append(c.id);
            } else {
                ids.append(c.id);
            }
        }
    }
    for (const Host &h : m_hosts) {
        if (ids.contains(h.collectionId) && h.protection == h.id && !isUnlocked(h.id)) {
            locked.append(h.id);
        }
    }
    return locked;
}

QList<Host> Library::hostsUsingIdentity(const QString &id) const
{
    QList<Host> result;
    for (const Host &h : m_hosts) {
        if (!id.isEmpty() && h.identityId == id) {
            result.append(h);
        }
    }
    return result;
}

namespace {

/// Returns whether credentials sign in with a key: the key or certificate method with that key.
bool usesKey(const Credentials &credentials, const QString &keyId)
{
    return !keyId.isEmpty() && credentials.method != AuthMethod::Password &&
           credentials.keyId == keyId;
}

} // namespace

QList<Identity> Library::identitiesUsingKey(const QString &id) const
{
    QList<Identity> result;
    for (const Identity &i : m_identities) {
        if (usesKey(i.credentials, id)) {
            result.append(i);
        }
    }
    return result;
}

QList<Host> Library::hostsUsingKey(const QString &id) const
{
    QStringList identities;
    for (const Identity &i : identitiesUsingKey(id)) {
        identities.append(i.id);
    }
    QList<Host> result;
    for (const Host &h : m_hosts) {
        // A host with an identity signs in with the identity's credentials, not its own.
        if (h.identityId.isEmpty() ? usesKey(h.credentials, id)
                                   : identities.contains(h.identityId)) {
            result.append(h);
        }
    }
    return result;
}

QString Library::hostColor(const Host &host) const
{
    if (!host.color.isEmpty()) {
        return host.color;
    }
    QString id = host.collectionId;
    while (!id.isEmpty()) {
        const std::optional<Collection> c = collection(id);
        if (!c) {
            break;
        }
        if (!c->color.isEmpty()) {
            return c->color;
        }
        id = c->parentId;
    }
    return {};
}

QString Library::hostScheme(const Host &host) const
{
    QString scheme = host.scheme;
    for (QString id = host.collectionId; scheme.isEmpty() && !id.isEmpty();) {
        const std::optional<Collection> c = collection(id);
        scheme = c ? c->scheme : QString();
        id = c ? c->parentId : QString();
    }
    return scheme;
}

QString Library::collectionPath(const QString &id) const
{
    QStringList names;
    QString current = id;
    while (!current.isEmpty()) {
        const std::optional<Collection> c = collection(current);
        if (!c) {
            break;
        }
        names.prepend(c->name);
        current = c->parentId;
    }
    return names.join(QStringLiteral(" / "));
}

} // namespace core
