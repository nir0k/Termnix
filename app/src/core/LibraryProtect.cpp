// Protected collections and hosts: protecting an item, removing its protection, and unlocking or
// locking it.

#include "core/Library.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

namespace core {

namespace {

/// Writes a protection's stored form.
Result<void> writeProtection(const QString &connection, const protection::Protection &p)
{
    QSqlQuery q(QSqlDatabase::database(connection));
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO protections (id, data) VALUES (?, ?)"));
    q.addBindValue(p.id);
    q.addBindValue(protection::toJson(p));
    if (!q.exec()) {
        return fail(QStringLiteral("saving a protection failed: ") + q.lastError().text(),
                    Library::tr("The protection cannot be saved."));
    }
    return {};
}

} // namespace

QString Library::protectionOf(const QString &id) const
{
    if (const std::optional<Collection> c = collection(id)) {
        return c->protection;
    }
    if (const std::optional<Host> h = host(id)) {
        return h->protection;
    }
    // An item inside a locked protected collection is not in the lists; its sealed record names
    // the collection.
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(
        QStringLiteral("SELECT owner FROM sealed WHERE id = ? AND kind IN ('host', 'collection')"));
    q.addBindValue(id);
    return q.exec() && q.next() ? q.value(0).toString() : QString();
}

Result<void> Library::protect(const protection::Protection &protection, const QByteArray &itemKey)
{
    const QString &id = protection.id;
    const std::optional<Collection> c = collection(id);
    const std::optional<Host> h = c ? std::nullopt : host(id);
    if (!c && !h) {
        return fail(QStringLiteral("protecting unknown item %1").arg(id));
    }
    if (isLocked()) {
        return fail(QStringLiteral("the library is locked"), tr("Unlock Termnix first."));
    }
    // Protections do not nest: an item in a protected collection is protected already, and a
    // collection holding a protected item would hide that item's own password.
    if (!coverOf(c ? c->parentId : h->collectionId).isEmpty() || m_protections.contains(id) ||
        (c && holdsProtection(id))) {
        return fail(QStringLiteral("item %1 cannot be protected").arg(id),
                    c ? tr("This collection is protected already or holds a protected item.")
                      : tr("This host is protected already."));
    }
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    m_protections.insert(id, protection);
    m_itemKeys.insert(id, itemKey);
    auto ok = writeProtection(m_connection, protection);
    if (ok) {
        ok = c ? restoreSubtree(id) : storeHost(*h, std::nullopt);
    }
    if (ok) {
        ok = sealHostKeys(id);
    }
    if (!ok || !db.commit()) {
        db.rollback();
        m_itemKeys.remove(id);
        reload();
        return ok ? fail(QStringLiteral("committing a protection failed")) : ok;
    }
    dropPlainPages();
    qInfo("A collection or host was protected");
    reload();
    return {};
}

void Library::dropPlainPages()
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    // The first value tells whether another reader kept the log from being emptied.
    if (!q.exec(QStringLiteral("PRAGMA wal_checkpoint(TRUNCATE)")) || !q.next() ||
        q.value(0).toInt() != 0) {
        qWarning("The write-ahead log still holds what was sealed, until it is emptied later: %s",
                 qPrintable(q.lastError().text()));
    }
}

Result<void> Library::unprotect(const QString &id)
{
    if (!m_protections.contains(id) || !m_itemKeys.contains(id)) {
        return fail(QStringLiteral("item %1 is not unlocked").arg(id),
                    tr("Unlock the protected item first."));
    }
    const std::optional<Collection> c = collection(id);
    const std::optional<Host> h = c ? std::nullopt : host(id);
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    // Without the protection, the item's place is plain: storing writes its contents plain.
    const protection::Protection kept = m_protections.take(id);
    Result<void> ok;
    if (c) {
        ok = restoreSubtree(id);
    } else if (h) {
        ok = storeHost(*h, std::nullopt);
    }
    for (const HostKey &k : m_hostKeys) {
        if (ok && k.protection == id) {
            ok = storeHostKey(k, QString());
        }
    }
    QSqlQuery q(db);
    for (const char *statement :
         {"DELETE FROM sealed WHERE owner = ?", "DELETE FROM protections WHERE id = ?"}) {
        if (ok) {
            q.prepare(QString::fromLatin1(statement));
            q.addBindValue(id);
            if (!q.exec()) {
                ok = fail(QStringLiteral("removing a protection failed: ") + q.lastError().text());
            }
        }
    }
    if (!ok || !db.commit()) {
        db.rollback();
        m_protections.insert(id, kept);
        reload();
        return ok ? fail(QStringLiteral("committing an unprotection failed")) : ok;
    }
    m_itemKeys.remove(id);
    qInfo("A collection or host is no longer protected");
    reload();
    return {};
}

Result<void> Library::updateProtection(const protection::Protection &protection)
{
    if (!m_protections.contains(protection.id)) {
        return fail(QStringLiteral("updating unknown protection %1").arg(protection.id));
    }
    if (auto ok = writeProtection(m_connection, protection); !ok) {
        return ok;
    }
    m_protections.insert(protection.id, protection);
    Q_EMIT changed();
    return {};
}

Result<void> Library::unlockItem(const QString &id, const QByteArray &itemKey)
{
    if (!m_protections.contains(id) || itemKey.size() != crypto::KeySize) {
        return fail(QStringLiteral("unlocking unknown item %1").arg(id));
    }
    m_itemKeys.insert(id, itemKey);
    reload();
    return {};
}

void Library::lockItem(const QString &id)
{
    if (QByteArray key = m_itemKeys.take(id); !key.isEmpty()) {
        key.fill('\0');
        reload();
    }
}

} // namespace core
