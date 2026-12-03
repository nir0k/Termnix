// The library and the app lock: locking and unlocking it in memory, the lock's stored data, and
// the reset of a library whose key is lost.

#include "core/Crypto.h"
#include "core/Library.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

namespace core {

namespace {

/// The meta entry that holds the app lock's data.
constexpr QLatin1StringView LockEntry("lock");

} // namespace

Result<void> Library::reset(const QByteArray &key)
{
    if (key.size() != crypto::KeySize) {
        return fail(QStringLiteral("resetting a library needs a new key"));
    }
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    QSqlQuery q(db);
    for (const char *statement :
         {"UPDATE hosts SET password = NULL, key_id = ''",
          "UPDATE identities SET password = NULL, key_id = ''", "DELETE FROM keys",
          "DELETE FROM meta WHERE key IN ('check', 'lock')"}) {
        if (!q.exec(QString::fromLatin1(statement))) {
            const QString error = q.lastError().text();
            db.rollback();
            return fail(QStringLiteral("resetting the library failed: ") + error,
                        tr("The library cannot be reset."));
        }
    }
    if (!db.commit()) {
        return fail(QStringLiteral("resetting the library failed: ") + db.lastError().text(),
                    tr("The library cannot be reset."));
    }
    // The new key marks the library, as for a new one.
    m_key = key;
    if (auto checked = checkKey(); !checked) {
        lock();
        return checked;
    }
    reload();
    return {};
}

void Library::lock()
{
    m_key.fill('\0');
    m_key.clear();
    // Unlocked protected items stay open only until the app locks.
    for (QByteArray &key : m_itemKeys) {
        key.fill('\0');
    }
    m_itemKeys.clear();
    reload();
}

void Library::forgetSealedPassword(const QString &hostId)
{
    if (const auto it = m_sealedPasswords.find(hostId); it != m_sealedPasswords.end()) {
        crypto::wipe(*it);
        m_sealedPasswords.erase(it);
    }
}

Result<void> Library::unlock(const QByteArray &key)
{
    m_key = key;
    if (auto checked = checkKey(); !checked) {
        m_key.fill('\0');
        m_key.clear();
        return checked;
    }
    return {};
}

bool Library::isNew() const
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    return q.exec(QStringLiteral("SELECT 1 FROM meta WHERE key IN ('check', 'lock')")) && !q.next();
}

Result<void> Library::begin(const QByteArray &key)
{
    if (!isNew() || key.size() != crypto::KeySize) {
        return fail(QStringLiteral("only a new library can be given a key"));
    }
    m_key = key;
    return {};
}

QByteArray Library::lockData() const
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT value FROM meta WHERE key = ?"));
    q.addBindValue(QString(LockEntry));
    return q.exec() && q.next() ? q.value(0).toByteArray() : QByteArray();
}

Result<void> Library::setLockData(const QByteArray &data)
{
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    QSqlQuery q(db);
    if (data.isEmpty()) {
        q.prepare(QStringLiteral("DELETE FROM meta WHERE key = ?"));
        q.addBindValue(QString(LockEntry));
    } else {
        q.prepare(QStringLiteral("INSERT OR REPLACE INTO meta (key, value) VALUES (?, ?)"));
        q.addBindValue(QString(LockEntry));
        q.addBindValue(data);
    }
    const auto failed = [&db](const QString &detail) {
        db.rollback();
        return fail(QStringLiteral("storing the app lock failed: ") + detail,
                    tr("The app lock cannot be saved."));
    };
    if (!q.exec()) {
        return failed(q.lastError().text());
    }
    if (!data.isEmpty() && !isLocked()) {
        // A library just started has no mark yet.
        if (auto checked = checkKey(); !checked) {
            return failed(checked.error().detail);
        }
    }
    if (!db.commit()) {
        return failed(db.lastError().text());
    }
    return {};
}

} // namespace core
