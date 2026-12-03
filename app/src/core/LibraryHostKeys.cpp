// Trusted host keys of the library: plain by address and port, or sealed with the contents of a
// protected item.

#include "core/Library.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

#include <algorithm>

namespace core {

namespace {

/// The kind of a sealed record that holds a trusted key.
constexpr QLatin1StringView SealedKind("hostkey");

/// Returns the place of an address and port, to compare keys and hosts by.
QString placeOf(const QString &address, int port)
{
    return hostKeyAddress(address) + u'\n' + QString::number(port);
}

/// Runs a query with values bound in order and turns a failure into an error.
Result<void> exec(QSqlQuery &q, const QString &statement, std::initializer_list<QVariant> values)
{
    q.prepare(statement);
    for (const QVariant &v : values) {
        q.addBindValue(v);
    }
    if (!q.exec()) {
        return fail(QStringLiteral("saving a host key failed: ") + q.lastError().text(),
                    Library::tr("The host key cannot be saved."));
    }
    return {};
}

} // namespace

QList<HostKey> Library::hostKeysFor(const QString &address, int port) const
{
    const QString place = placeOf(address, port);
    QList<HostKey> result;
    for (const HostKey &k : m_hostKeys) {
        if (placeOf(k.address, k.port) == place) {
            result.append(k);
        }
    }
    return result;
}

Result<void> Library::storeHostKey(const HostKey &key, const QString &owner)
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (owner.isEmpty()) {
        if (auto ok = exec(q,
                           QStringLiteral("INSERT OR REPLACE INTO host_keys (id, address, port, "
                                          "type, key, added) VALUES (?, ?, ?, ?, ?, ?)"),
                           {key.id, key.address, key.port, key.type, key.key, key.added});
            !ok) {
            return ok;
        }
        return exec(q, QStringLiteral("DELETE FROM sealed WHERE id = ?"), {key.id});
    }
    const QByteArray itemKey = m_itemKeys.value(owner);
    const std::optional<QByteArray> data =
        itemKey.isEmpty()
            ? std::nullopt
            : crypto::seal(itemKey,
                           QJsonDocument(hostKeyToJson(key)).toJson(QJsonDocument::Compact),
                           protection::recordAad(key.id));
    if (!data) {
        return fail(QStringLiteral("the protected item %1 is locked").arg(owner),
                    tr("Unlock the protected item first."));
    }
    if (auto ok = exec(q,
                       QStringLiteral("INSERT OR REPLACE INTO sealed (id, owner, kind, data) "
                                      "VALUES (?, ?, ?, ?)"),
                       {key.id, owner, QString(SealedKind), *data});
        !ok) {
        return ok;
    }
    return exec(q, QStringLiteral("DELETE FROM host_keys WHERE id = ?"), {key.id});
}

Result<void> Library::trustHostKey(HostKey key, const QString &hostId, bool replace)
{
    // A host missing from the lists may be in a locked item: its key must not go in plain.
    const std::optional<Host> h = hostId.isEmpty() ? std::nullopt : host(hostId);
    const QString owner = h ? h->protection : QString();
    if (!hostId.isEmpty() && !h) {
        return fail(QStringLiteral("trusting a key for unknown or locked host %1").arg(hostId),
                    tr("Unlock the protected item first."));
    }
    if (!isUnlocked(owner)) {
        return fail(QStringLiteral("the protected item %1 is locked").arg(owner),
                    tr("Unlock the protected item first."));
    }
    key.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    key.address = hostKeyAddress(key.address);
    key.added = QDateTime::currentMSecsSinceEpoch();
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    QSqlQuery q(db);
    Result<void> ok;
    if (replace) {
        for (const HostKey &old : hostKeysFor(key.address, key.port)) {
            for (const char *statement :
                 {"DELETE FROM host_keys WHERE id = ?", "DELETE FROM sealed WHERE id = ?"}) {
                if (ok) {
                    ok = exec(q, QString::fromLatin1(statement), {old.id});
                }
            }
        }
    }
    if (ok) {
        ok = storeHostKey(key, owner);
    }
    if (!ok || !db.commit()) {
        db.rollback();
        return ok ? fail(QStringLiteral("committing a host key failed"),
                         tr("The host key cannot be saved."))
                  : ok;
    }
    qInfo("A host key was trusted for %s", qPrintable(hostKeyPlace(key)));
    reload();
    return {};
}

Result<void> Library::removeHostKey(const QString &id)
{
    // Only a readable key is removed: a sealed one of a locked item cannot be named.
    if (!std::ranges::contains(m_hostKeys, id, &HostKey::id)) {
        return fail(QStringLiteral("removing unknown host key %1").arg(id));
    }
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    QSqlQuery q(db);
    Result<void> ok;
    for (const char *statement :
         {"DELETE FROM host_keys WHERE id = ?", "DELETE FROM sealed WHERE id = ?"}) {
        if (ok) {
            ok = exec(q, QString::fromLatin1(statement), {id});
        }
    }
    if (!ok || !db.commit()) {
        db.rollback();
        return ok ? fail(QStringLiteral("committing a removed host key failed"),
                         tr("The host key cannot be removed."))
                  : ok;
    }
    reload();
    return {};
}

Result<void> Library::sealHostKeys(const QString &protectionId)
{
    // The places the item's hosts connect to, and those of every other host.
    QList<Host> inside;
    if (collection(protectionId)) {
        inside = hostsIn(protectionId);
    } else if (const std::optional<Host> h = host(protectionId)) {
        inside.append(*h);
    }
    QSet<QString> insideIds;
    QSet<QString> places;
    for (const Host &h : inside) {
        insideIds.insert(h.id);
        if (h.protocol == Protocol::Ssh) {
            places.insert(placeOf(h.address, h.port));
        }
    }
    for (const Host &h : m_hosts) {
        if (!insideIds.contains(h.id) && h.protocol == Protocol::Ssh) {
            places.remove(placeOf(h.address, h.port));
        }
    }
    for (const HostKey &k : m_hostKeys) {
        if (k.protection.isEmpty() && places.contains(placeOf(k.address, k.port))) {
            if (auto ok = storeHostKey(k, protectionId); !ok) {
                return ok;
            }
        }
    }
    return {};
}

void Library::loadHostKeys()
{
    const QSqlDatabase db = QSqlDatabase::database(m_connection);
    m_hostKeys.clear();
    m_lockedHostKeys = 0;
    QSqlQuery q(db);
    q.exec(QStringLiteral("SELECT id, address, port, type, key, added FROM host_keys"));
    while (q.next()) {
        m_hostKeys.append({.id = q.value(0).toString(),
                           .address = q.value(1).toString(),
                           .port = q.value(2).toInt(),
                           .type = q.value(3).toString(),
                           .key = q.value(4).toString(),
                           .added = q.value(5).toLongLong(),
                           .protection = QString()});
    }
    q.prepare(QStringLiteral("SELECT id, owner, data FROM sealed WHERE kind = ?"));
    q.addBindValue(QString(SealedKind));
    q.exec();
    while (q.next()) {
        const QString id = q.value(0).toString();
        const QString owner = q.value(1).toString();
        const QByteArray itemKey = m_itemKeys.value(owner);
        if (itemKey.isEmpty()) {
            ++m_lockedHostKeys;
            continue;
        }
        const std::optional<QByteArray> json =
            crypto::open(itemKey, q.value(2).toByteArray(), protection::recordAad(id));
        if (!json) {
            qWarning("A sealed host key of a protected item does not open; it is skipped");
            continue;
        }
        HostKey key = hostKeyFromJson(QJsonDocument::fromJson(*json).object());
        key.protection = owner;
        m_hostKeys.append(key);
    }
    std::ranges::sort(m_hostKeys, [](const HostKey &a, const HostKey &b) {
        return std::tie(a.address, a.port, a.type, a.added) <
               std::tie(b.address, b.port, b.type, b.added);
    });
}

} // namespace core
