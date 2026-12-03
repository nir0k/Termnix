// Where the library's collections and hosts are stored: plain in their tables, or sealed with the
// key of the protected item that covers them; and loading them back.

#include "core/Library.h"
#include "core/LibraryQuery.h"
#include "core/LibraryRecords.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlQuery>

#include <algorithm>

namespace core {

namespace {

/// Binds values in order, see bind().
void bindAll(QSqlQuery &q, std::initializer_list<QVariant> values)
{
    for (const QVariant &v : values) {
        bind(q, v);
    }
}

} // namespace

QString Library::coverOf(const QString &collectionId) const
{
    for (QString id = collectionId; !id.isEmpty();) {
        if (m_protections.contains(id)) {
            return id;
        }
        const std::optional<Collection> c = collection(id);
        id = c ? c->parentId : QString();
    }
    return {};
}

bool Library::holdsProtection(const QString &collectionId) const
{
    if (m_protections.contains(collectionId)) {
        return true;
    }
    for (const Collection &c : m_collections) {
        if (c.parentId == collectionId && holdsProtection(c.id)) {
            return true;
        }
    }
    return std::ranges::any_of(m_hosts, [&](const Host &h) {
        return h.collectionId == collectionId && m_protections.contains(h.id);
    });
}

Result<void> Library::storeCollection(const Collection &collection)
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    const QString cover = coverOf(collection.parentId);
    if (cover.isEmpty()) {
        q.prepare(QStringLiteral(
            "INSERT OR REPLACE INTO collections (id, parent_id, name, description, color, icon, "
            "position, expanded, default_identity, default_jump_host, scheme) "
            "VALUES (?,?,?,?,?,?,?,?,?,?,?)"));
        bindAll(q, {collection.id, collection.parentId, collection.name, collection.description,
                    collection.color, collection.icon, collection.position, collection.expanded,
                    collection.defaultIdentityId, collection.defaultJumpHostId, collection.scheme});
        if (auto ok = run(q, "saving a collection"); !ok) {
            return ok;
        }
        q.prepare(QStringLiteral("DELETE FROM sealed WHERE id = ?"));
        bindAll(q, {collection.id});
        return run(q, "unsealing a collection");
    }
    const QByteArray key = m_itemKeys.value(cover);
    const std::optional<QByteArray> data =
        key.isEmpty()
            ? std::nullopt
            : crypto::seal(
                  key,
                  QJsonDocument(records::collectionJson(collection)).toJson(QJsonDocument::Compact),
                  protection::recordAad(collection.id));
    if (!data) {
        return fail(QStringLiteral("the protected collection %1 is locked").arg(cover),
                    tr("Unlock the protected collection first."));
    }
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO sealed (id, owner, kind, data) "
                             "VALUES (?, ?, 'collection', ?)"));
    bindAll(q, {collection.id, cover, *data});
    if (auto ok = run(q, "sealing a collection"); !ok) {
        return ok;
    }
    q.prepare(QStringLiteral("DELETE FROM collections WHERE id = ?"));
    bindAll(q, {collection.id});
    return run(q, "sealing a collection");
}

Result<void> Library::storeHost(const Host &host, const std::optional<QString> &password)
{
    const QString cover = coverOf(host.collectionId);
    // Its details would be sealed twice, and lost with the collection's protection.
    if (!cover.isEmpty() && m_protections.contains(host.id)) {
        return fail(QStringLiteral("a protected item cannot go into a protected collection"),
                    tr("A protected item cannot go into a protected collection."));
    }
    const QString owner = cover.isEmpty() && m_protections.contains(host.id) ? host.id : cover;
    // The password goes with the record: the one given, or the one stored, sealed or plain.
    const QString kept =
        password ? *password : this->password(QStringLiteral("host"), host.id).value_or(QString());
    QSqlQuery q(QSqlDatabase::database(m_connection));
    const auto writeRow = [&](const Host &h) {
        q.prepare(QStringLiteral(
            "INSERT INTO hosts (id, collection_id, name, description, color, icon, favorite, "
            "position, protocol, address, port, identity_id, user, auth_method, key_id, "
            "certificate, use_agent, jump_host, keep_alive, startup_command, encoding, forwards, "
            "serial, last_connected, scheme) "
            "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?) "
            "ON CONFLICT(id) DO UPDATE SET collection_id = excluded.collection_id, "
            "name = excluded.name, description = excluded.description, color = excluded.color, "
            "icon = excluded.icon, favorite = excluded.favorite, position = excluded.position, "
            "protocol = excluded.protocol, address = excluded.address, port = excluded.port, "
            "identity_id = excluded.identity_id, user = excluded.user, "
            "auth_method = excluded.auth_method, key_id = excluded.key_id, "
            "certificate = excluded.certificate, use_agent = excluded.use_agent, "
            "jump_host = excluded.jump_host, keep_alive = excluded.keep_alive, "
            "startup_command = excluded.startup_command, encoding = excluded.encoding, "
            "forwards = excluded.forwards, "
            "serial = excluded.serial, last_connected = excluded.last_connected, "
            "scheme = excluded.scheme"));
        const Credentials &c = h.credentials;
        bindAll(q, {h.id,
                    h.collectionId,
                    h.name,
                    h.description,
                    h.color,
                    h.icon,
                    h.favorite,
                    h.position,
                    protocolKey(h.protocol),
                    h.address,
                    h.port,
                    h.identityId,
                    c.user,
                    authMethodKey(c.method),
                    c.keyId,
                    c.certificate,
                    c.useAgent,
                    h.jumpHostId,
                    h.keepAlive,
                    h.startupCommand,
                    h.encoding,
                    forwardsToJson(h.forwards),
                    serialToJson(h.serial),
                    h.lastConnected,
                    h.scheme});
        return run(q, "saving a host");
    };
    if (owner.isEmpty()) {
        if (auto ok = writeRow(host); !ok) {
            return ok;
        }
        if (password || m_sealedPasswords.contains(host.id)) {
            q.prepare(QStringLiteral("UPDATE hosts SET password = ? WHERE id = ?"));
            bindAll(q,
                    {kept.isEmpty() ? QByteArray()
                                    : seal(QStringLiteral("hosts:") + host.id + u":password", kept),
                     host.id});
            if (auto ok = run(q, "saving a password"); !ok) {
                return ok;
            }
        }
        forgetSealedPassword(host.id);
        q.prepare(QStringLiteral("DELETE FROM sealed WHERE id = ?"));
        bindAll(q, {host.id});
        return run(q, "unsealing a host");
    }
    const QByteArray key = m_itemKeys.value(owner);
    if (key.isEmpty() && owner == host.id) {
        // A locked protected host can still move or change what the tree shows: its shell; the
        // sealed details keep its connection.
        return writeRow(records::shellOf(host));
    }
    std::optional<QByteArray> data;
    if (!key.isEmpty()) {
        QByteArray json =
            QJsonDocument(records::hostJson(host, kept)).toJson(QJsonDocument::Compact);
        data = crypto::seal(key, json, protection::recordAad(host.id));
        crypto::wipe(json);
    }
    if (!data) {
        return fail(QStringLiteral("the protected item %1 is locked").arg(owner),
                    tr("Unlock the protected item first."));
    }
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO sealed (id, owner, kind, data) "
                             "VALUES (?, ?, ?, ?)"));
    bindAll(q, {host.id, owner,
                owner == host.id ? QStringLiteral("details") : QStringLiteral("host"), *data});
    if (auto ok = run(q, "sealing a host"); !ok) {
        return ok;
    }
    if (owner == host.id) {
        // The protected host's plain row keeps only what the tree shows, and no password.
        if (auto ok = writeRow(records::shellOf(host)); !ok) {
            return ok;
        }
        q.prepare(QStringLiteral("UPDATE hosts SET password = NULL WHERE id = ?"));
    } else {
        q.prepare(QStringLiteral("DELETE FROM hosts WHERE id = ?"));
    }
    bindAll(q, {host.id});
    if (auto ok = run(q, "sealing a host"); !ok) {
        return ok;
    }
    forgetSealedPassword(host.id);
    m_sealedPasswords.insert(host.id, kept);
    return {};
}

Result<void> Library::restoreSubtree(const QString &collectionId)
{
    // The lists are walked as they are now; storing does not change them.
    for (const Collection &c : m_collections) {
        if (c.parentId != collectionId) {
            continue;
        }
        if (auto ok = storeCollection(c); !ok) {
            return ok;
        }
        if (auto ok = restoreSubtree(c.id); !ok) {
            return ok;
        }
    }
    for (const Host &h : m_hosts) {
        if (h.collectionId == collectionId) {
            if (auto ok = storeHost(h, std::nullopt); !ok) {
                return ok;
            }
        }
    }
    return {};
}

Result<void> Library::forgetJumpHosts(const QStringList &hostIds, const QStringList &collectionIds)
{
    // The lists are walked as they are now; storing does not change them.
    for (Host h : m_hosts) {
        if (hostIds.contains(h.jumpHostId) && !hostIds.contains(h.id)) {
            h.jumpHostId.clear();
            if (auto ok = storeHost(h, std::nullopt); !ok) {
                return ok;
            }
        }
    }
    for (Collection c : m_collections) {
        if (hostIds.contains(c.defaultJumpHostId) && !collectionIds.contains(c.id)) {
            c.defaultJumpHostId.clear();
            if (auto ok = storeCollection(c); !ok) {
                return ok;
            }
        }
    }
    return {};
}

Result<void> Library::eraseHost(const QString &id)
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    for (const char *statement :
         {"DELETE FROM hosts WHERE id = ?", "DELETE FROM sealed WHERE id = ?",
          "DELETE FROM sealed WHERE owner = ?", "DELETE FROM protections WHERE id = ?"}) {
        q.prepare(QString::fromLatin1(statement));
        bindAll(q, {id});
        if (auto ok = run(q, "deleting a host"); !ok) {
            return ok;
        }
    }
    m_protections.remove(id);
    m_itemKeys.remove(id);
    forgetSealedPassword(id);
    return {};
}

Result<void> Library::eraseCollection(const QString &id)
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    for (const char *statement :
         {"DELETE FROM collections WHERE id = ?", "DELETE FROM sealed WHERE id = ?",
          "DELETE FROM sealed WHERE owner = ?", "DELETE FROM protections WHERE id = ?"}) {
        q.prepare(QString::fromLatin1(statement));
        bindAll(q, {id});
        if (auto ok = run(q, "deleting a collection"); !ok) {
            return ok;
        }
    }
    m_protections.remove(id);
    m_itemKeys.remove(id);
    return {};
}

Result<void> Library::renumberHosts(const QStringList &ids)
{
    for (qsizetype i = 0; i < ids.size(); ++i) {
        std::optional<Host> h = host(ids.at(i));
        if (!h) {
            continue;
        }
        h->position = static_cast<int>(i);
        if (auto ok = storeHost(*h, std::nullopt); !ok) {
            return ok;
        }
    }
    return {};
}

Result<void> Library::renumberCollections(const QStringList &ids)
{
    for (qsizetype i = 0; i < ids.size(); ++i) {
        std::optional<Collection> c = collection(ids.at(i));
        if (!c) {
            continue;
        }
        c->position = static_cast<int>(i);
        if (auto ok = storeCollection(*c); !ok) {
            return ok;
        }
    }
    return {};
}

void Library::reload()
{
    const QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    m_collections.clear();
    q.exec(QStringLiteral("SELECT id, parent_id, name, description, color, icon, position, "
                          "expanded, default_identity, default_jump_host, scheme FROM "
                          "collections"));
    while (q.next()) {
        m_collections.append({.id = q.value(0).toString(),
                              .parentId = q.value(1).toString(),
                              .name = q.value(2).toString(),
                              .description = q.value(3).toString(),
                              .color = q.value(4).toString(),
                              .icon = q.value(5).toString(),
                              .position = q.value(6).toInt(),
                              .expanded = q.value(7).toBool(),
                              .defaultIdentityId = q.value(8).toString(),
                              .defaultJumpHostId = q.value(9).toString(),
                              .scheme = q.value(10).toString(),
                              .protection = QString()});
    }
    m_hosts.clear();
    q.exec(QStringLiteral("SELECT id, collection_id, name, description, color, icon, favorite, "
                          "position, protocol, address, port, identity_id, user, auth_method, "
                          "key_id, certificate, use_agent, jump_host, keep_alive, startup_command, "
                          "encoding, forwards, serial, last_connected, scheme FROM hosts"));
    while (q.next()) {
        Host h;
        h.id = q.value(0).toString();
        h.collectionId = q.value(1).toString();
        h.name = q.value(2).toString();
        h.description = q.value(3).toString();
        h.color = q.value(4).toString();
        h.icon = q.value(5).toString();
        h.favorite = q.value(6).toBool();
        h.position = q.value(7).toInt();
        h.protocol = protocolFromKey(q.value(8).toString());
        h.address = q.value(9).toString();
        h.port = q.value(10).toInt();
        h.identityId = q.value(11).toString();
        h.credentials.user = q.value(12).toString();
        h.credentials.method = authMethodFromKey(q.value(13).toString());
        h.credentials.keyId = q.value(14).toString();
        h.credentials.certificate = q.value(15).toString();
        h.credentials.useAgent = q.value(16).toBool();
        h.jumpHostId = q.value(17).toString();
        h.keepAlive = q.value(18).toInt();
        h.startupCommand = q.value(19).toString();
        h.encoding = q.value(20).toString();
        h.forwards = forwardsFromJson(q.value(21).toString());
        h.serial = serialFromJson(q.value(22).toString());
        h.lastConnected = q.value(23).toLongLong();
        h.scheme = q.value(24).toString();
        m_hosts.append(h);
    }

    m_protections.clear();
    q.exec(QStringLiteral("SELECT data FROM protections"));
    while (q.next()) {
        if (const auto p = protection::fromJson(q.value(0).toByteArray())) {
            m_protections.insert(p->id, *p);
        }
    }
    // The contents of the unlocked items join the lists.
    for (QString &password : m_sealedPasswords) {
        crypto::wipe(password);
    }
    m_sealedPasswords.clear();
    QSqlQuery sealed(db);
    sealed.prepare(
        QStringLiteral("SELECT id, kind, data FROM sealed WHERE owner = ? AND kind <> 'hostkey'"));
    for (auto it = m_itemKeys.cbegin(); it != m_itemKeys.cend(); ++it) {
        sealed.addBindValue(it.key());
        sealed.exec();
        while (sealed.next()) {
            const QString id = sealed.value(0).toString();
            // The shell of a protected host holds what the tree shows; the details, the rest.
            const QString kind = sealed.value(1).toString();
            std::optional<QByteArray> json =
                crypto::open(it.value(), sealed.value(2).toByteArray(), protection::recordAad(id));
            if (!json) {
                qWarning("A sealed record of a protected item does not open; it is skipped");
                continue;
            }
            const QJsonObject o = QJsonDocument::fromJson(*json).object();
            crypto::wipe(*json);
            if (kind == u"collection") {
                m_collections.append(records::collectionFrom(o));
                continue;
            }
            QString password;
            Host h = records::hostFrom(o, &password);
            m_sealedPasswords.insert(h.id, password);
            if (kind == u"details") {
                for (Host &shell : m_hosts) {
                    if (shell.id == h.id) {
                        records::takeVisible(h, shell);
                        shell = h;
                    }
                }
            } else {
                m_hosts.append(h);
            }
        }
    }

    loadHostKeys();

    for (Collection &c : m_collections) {
        c.protection = coverOf(c.id);
    }
    for (Host &h : m_hosts) {
        const QString cover = coverOf(h.collectionId);
        h.protection = cover.isEmpty() && m_protections.contains(h.id) ? h.id : cover;
    }
    std::ranges::stable_sort(m_collections, [](const Collection &a, const Collection &b) {
        return std::tie(a.parentId, a.position, a.name) < std::tie(b.parentId, b.position, b.name);
    });
    std::ranges::stable_sort(m_hosts, [](const Host &a, const Host &b) {
        return std::tie(a.collectionId, a.position, a.name) <
               std::tie(b.collectionId, b.position, b.name);
    });

    m_identities.clear();
    q.exec(QStringLiteral("SELECT id, name, user, auth_method, key_id, certificate, use_agent "
                          "FROM identities ORDER BY name"));
    while (q.next()) {
        Identity i;
        i.id = q.value(0).toString();
        i.name = q.value(1).toString();
        i.credentials.user = q.value(2).toString();
        i.credentials.method = authMethodFromKey(q.value(3).toString());
        i.credentials.keyId = q.value(4).toString();
        i.credentials.certificate = q.value(5).toString();
        i.credentials.useAgent = q.value(6).toBool();
        m_identities.append(i);
    }
    m_keys.clear();
    q.exec(QStringLiteral("SELECT id, name, type, public_key FROM keys ORDER BY name"));
    while (q.next()) {
        m_keys.append({.id = q.value(0).toString(),
                       .name = q.value(1).toString(),
                       .type = q.value(2).toString(),
                       .publicKey = q.value(3).toString(),
                       .privateKey = std::nullopt,
                       .passphrase = std::nullopt});
    }
    dropUnknownReferences();
    Q_EMIT changed();
}

void Library::dropUnknownReferences()
{
    for (Host &h : m_hosts) {
        if (!identity(h.identityId)) {
            h.identityId.clear();
        }
        if (!key(h.credentials.keyId)) {
            h.credentials.keyId.clear();
        }
    }
    for (Collection &c : m_collections) {
        if (!identity(c.defaultIdentityId)) {
            c.defaultIdentityId.clear();
        }
    }
}

} // namespace core
