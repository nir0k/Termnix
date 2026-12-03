// Changes to the library: saving, deleting and moving collections, hosts, identities and keys.

#include "core/Library.h"
#include "core/LibraryQuery.h"

#include <QDateTime>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

#include <algorithm>

namespace core {

namespace {

/// Places @p id before @p beforeId in a list of sibling ids (at the end when not found).
QStringList placed(QStringList siblings, const QString &id, const QString &beforeId)
{
    siblings.removeAll(id);
    const qsizetype at = beforeId.isEmpty() ? -1 : siblings.indexOf(beforeId);
    siblings.insert(at < 0 ? siblings.size() : at, id);
    return siblings;
}

} // namespace

QString Library::newId()
{
    return QUuid::createUuidV7().toString(QUuid::WithoutBraces);
}

Result<void> Library::finish(Result<void> ok)
{
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    if (ok && !db.commit()) {
        ok = fail(QStringLiteral("committing a change failed: ") + db.lastError().text());
    }
    if (!ok) {
        db.rollback();
    }
    reload();
    return ok;
}

Result<QString> Library::saveCollection(Collection collection)
{
    if (collection.id.isEmpty()) {
        collection.id = newId();
        collection.position = static_cast<int>(
            std::ranges::count(m_collections, collection.parentId, &Collection::parentId));
    }
    if (auto ok = storeCollection(collection); !ok) {
        return std::unexpected(ok.error());
    }
    reload();
    return collection.id;
}

Result<void> Library::removeCollection(const QString &id)
{
    // A locked protected collection has no contents in the lists: its sealed records go with
    // its protection.
    QStringList ids{id};
    for (qsizetype i = 0; i < ids.size(); ++i) {
        for (const Collection &c : m_collections) {
            if (c.parentId == ids.at(i)) {
                ids.append(c.id);
            }
        }
    }
    QStringList hostIds;
    for (const Host &h : m_hosts) {
        if (ids.contains(h.collectionId)) {
            hostIds.append(h.id);
        }
    }
    QSqlDatabase::database(m_connection).transaction();
    // What stays forgets the deleted jump hosts first; what goes is not written again.
    auto ok = forgetJumpHosts(hostIds, ids);
    for (const QString &h : std::as_const(hostIds)) {
        if (ok) {
            ok = eraseHost(h);
        }
    }
    for (const QString &c : std::as_const(ids)) {
        if (ok) {
            ok = eraseCollection(c);
        }
    }
    return finish(ok);
}

Result<void> Library::moveCollection(const QString &id, const QString &parentId,
                                     const QString &beforeId)
{
    std::optional<Collection> moved = collection(id);
    if (!moved) {
        return fail(QStringLiteral("moving unknown collection %1").arg(id));
    }
    // A collection cannot go into itself or one of its subcollections.
    for (QString p = parentId; !p.isEmpty();) {
        if (p == id) {
            return fail(QStringLiteral("a collection cannot move into itself"));
        }
        const std::optional<Collection> c = collection(p);
        p = c ? c->parentId : QString();
    }
    const QString from = coverOf(moved->parentId);
    const QString to = coverOf(parentId);
    if (!to.isEmpty() && holdsProtection(id)) {
        return fail(QStringLiteral("a protected item cannot go into a protected collection"),
                    tr("A protected item cannot go into a protected collection."));
    }
    QStringList siblings;
    for (const Collection &c : m_collections) {
        if (c.parentId == parentId) {
            siblings.append(c.id);
        }
    }
    QSqlDatabase::database(m_connection).transaction();
    moved->parentId = parentId;
    for (Collection &c : m_collections) {
        if (c.id == id) {
            c.parentId = parentId;
        }
    }
    // Into or out of a protected collection, the contents are sealed or unsealed with it.
    auto ok = storeCollection(*moved);
    if (ok && from != to) {
        ok = restoreSubtree(id);
    }
    if (ok) {
        ok = renumberCollections(placed(siblings, id, beforeId));
    }
    ok = finish(ok);
    if (ok && from.isEmpty() && !to.isEmpty()) {
        dropPlainPages();
    }
    return ok;
}

void Library::setExpanded(const QString &id, bool expanded)
{
    for (Collection &c : m_collections) {
        if (c.id == id) {
            c.expanded = expanded;
            if (auto ok = storeCollection(c); !ok) {
                qWarning("Saving whether a collection is unfolded failed: %s",
                         qPrintable(ok.error().detail));
            }
        }
    }
}

Result<QString> Library::saveHost(Host host)
{
    // Secrets cannot be sealed without the key; saving now would erase them.
    if (isLocked()) {
        return fail(QStringLiteral("the library is locked"), tr("Unlock Termnix first."));
    }
    if (host.id.isEmpty()) {
        host.id = newId();
        host.position =
            static_cast<int>(std::ranges::count(m_hosts, host.collectionId, &Host::collectionId));
    } else if (!isUnlocked(protectionOf(host.id))) {
        return fail(QStringLiteral("the host %1 is locked").arg(host.id),
                    tr("Unlock the protected item first."));
    } else if (!this->host(host.id)) {
        return fail(QStringLiteral("saving unknown host %1").arg(host.id),
                    tr("The host no longer exists."));
    }
    if (!host.collectionId.isEmpty() && !collection(host.collectionId)) {
        return fail(QStringLiteral("saving a host in unknown collection %1").arg(host.collectionId),
                    tr("The collection no longer exists."));
    }
    const std::optional<Host> before = this->host(host.id);
    if (auto ok = storeHost(host, host.credentials.password); !ok) {
        return std::unexpected(ok.error());
    }
    reload();
    if (before && before->protection.isEmpty() && !coverOf(host.collectionId).isEmpty()) {
        dropPlainPages();
    }
    return host.id;
}

Result<void> Library::removeHost(const QString &id)
{
    QSqlDatabase::database(m_connection).transaction();
    auto ok = forgetJumpHosts({id}, {});
    if (ok) {
        ok = eraseHost(id);
    }
    return finish(ok);
}

Result<void> Library::moveHost(const QString &id, const QString &collectionId,
                               const QString &beforeId)
{
    std::optional<Host> moved = host(id);
    if (!moved) {
        return fail(QStringLiteral("moving unknown host %1").arg(id));
    }
    QStringList siblings;
    for (const Host &h : m_hosts) {
        if (h.collectionId == collectionId) {
            siblings.append(h.id);
        }
    }
    const bool wasPlain = moved->protection.isEmpty();
    QSqlDatabase::database(m_connection).transaction();
    moved->collectionId = collectionId;
    auto ok = storeHost(*moved, std::nullopt);
    if (ok) {
        for (Host &h : m_hosts) {
            if (h.id == id) {
                h.collectionId = collectionId;
            }
        }
        ok = renumberHosts(placed(siblings, id, beforeId));
    }
    ok = finish(ok);
    if (ok && wasPlain && !coverOf(collectionId).isEmpty()) {
        dropPlainPages();
    }
    return ok;
}

Result<void> Library::setFavorite(const QString &id, bool favorite)
{
    std::optional<Host> h = host(id);
    if (!h) {
        return fail(QStringLiteral("marking unknown host %1").arg(id));
    }
    h->favorite = favorite;
    if (auto ok = storeHost(*h, std::nullopt); !ok) {
        return ok;
    }
    reload();
    return {};
}

void Library::touchHost(const QString &id)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (Host &h : m_hosts) {
        if (h.id == id) {
            h.lastConnected = now;
            if (auto ok = storeHost(h, std::nullopt); !ok) {
                qWarning("Noting a connection failed: %s", qPrintable(ok.error().detail));
            }
        }
    }
}

Result<QString> Library::saveIdentity(Identity identity)
{
    // Secrets cannot be sealed without the key; saving now would erase them.
    if (isLocked()) {
        return fail(QStringLiteral("the library is locked"), tr("Unlock Termnix first."));
    }
    if (identity.id.isEmpty()) {
        identity.id = newId();
    }
    if (auto ok = storeIdentity(identity); !ok) {
        return std::unexpected(ok.error());
    }
    reload();
    return identity.id;
}

Result<void> Library::storeIdentity(const Identity &identity)
{
    const Credentials &c = identity.credentials;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral(
        "INSERT INTO identities (id, name, user, auth_method, key_id, certificate, use_agent) "
        "VALUES (?,?,?,?,?,?,?) ON CONFLICT(id) DO UPDATE SET name = excluded.name, "
        "user = excluded.user, auth_method = excluded.auth_method, key_id = excluded.key_id, "
        "certificate = excluded.certificate, use_agent = excluded.use_agent"));
    for (const QVariant &v : {QVariant(identity.id), QVariant(identity.name), QVariant(c.user),
                              QVariant(authMethodKey(c.method)), QVariant(c.keyId),
                              QVariant(c.certificate), QVariant(c.useAgent)}) {
        bind(q, v);
    }
    if (auto ok = run(q, "saving an identity"); !ok) {
        return ok;
    }
    if (c.password) {
        q.prepare(QStringLiteral("UPDATE identities SET password = ? WHERE id = ?"));
        bind(q,
             c.password->isEmpty()
                 ? QByteArray()
                 : seal(QStringLiteral("identities:") + identity.id + u":password", *c.password));
        bind(q, identity.id);
        return run(q, "saving a password");
    }
    return {};
}

Result<QString> Library::saveKey(Key key)
{
    // Secrets cannot be sealed without the key; saving now would erase them.
    if (isLocked()) {
        return fail(QStringLiteral("the library is locked"), tr("Unlock Termnix first."));
    }
    if (key.id.isEmpty()) {
        key.id = newId();
    }
    if (auto ok = storeKey(key); !ok) {
        return std::unexpected(ok.error());
    }
    reload();
    return key.id;
}

Result<void> Library::storeKey(const Key &key)
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral(
        "INSERT INTO keys (id, name, type, public_key) VALUES (?,?,?,?) ON CONFLICT(id) DO UPDATE "
        "SET name = excluded.name, type = excluded.type, public_key = excluded.public_key"));
    for (const QVariant &v :
         {QVariant(key.id), QVariant(key.name), QVariant(key.type), QVariant(key.publicKey)}) {
        bind(q, v);
    }
    if (auto ok = run(q, "saving a key"); !ok) {
        return ok;
    }
    for (const auto &[column, value] : {std::pair{QStringLiteral("private_key"), key.privateKey},
                                        std::pair{QStringLiteral("passphrase"), key.passphrase}}) {
        if (!value) {
            continue;
        }
        q.prepare(QStringLiteral("UPDATE keys SET %1 = ? WHERE id = ?").arg(column));
        bind(q, value->isEmpty() ? QByteArray()
                                 : seal(QStringLiteral("keys:") + key.id + u':' + column, *value));
        bind(q, key.id);
        if (auto ok = run(q, "saving a key secret"); !ok) {
            return ok;
        }
    }
    return {};
}

Result<void> Library::removeIdentity(const QString &id)
{
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    QSqlQuery q(db);
    for (const char *statement : {"UPDATE hosts SET identity_id = '' WHERE identity_id = ?",
                                  "UPDATE collections SET default_identity = '' "
                                  "WHERE default_identity = ?",
                                  "DELETE FROM identities WHERE id = ?"}) {
        q.prepare(QString::fromLatin1(statement));
        bind(q, id);
        if (auto ok = run(q, "deleting an identity"); !ok) {
            return finish(ok);
        }
    }
    return finish({});
}

Result<void> Library::removeKey(const QString &id)
{
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    QSqlQuery q(db);
    for (const char *statement :
         {"UPDATE hosts SET key_id = '' WHERE key_id = ?",
          "UPDATE identities SET key_id = '' WHERE key_id = ?", "DELETE FROM keys WHERE id = ?"}) {
        q.prepare(QString::fromLatin1(statement));
        bind(q, id);
        if (auto ok = run(q, "deleting a key"); !ok) {
            return finish(ok);
        }
    }
    return finish({});
}

} // namespace core
