#include "core/AppLock.h"
#include "core/Crypto.h"
#include "core/Library.h"

#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace core;

namespace {

/// A cheap Argon2id cost, so that the tests run fast; the app uses the defaults.
constexpr crypto::Argon2Params Cheap{.iterations = 1, .memoryKiB = 64, .lanes = 1};

/// A registered security key stand-in: its id and the secret it would produce.
struct FakeKey
{
    QString id;
    QByteArray secret;
};

} // namespace

/// Tests of the app lock: the master password, security keys in both modes, and the library
/// locked in memory, its lock data and its reset.
class TestAppLock : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init()
    {
        m_libraryKey = crypto::randomBytes(crypto::KeySize);
        auto lock = applock::create(m_libraryKey, u"correct horse"_s, Cheap);
        QVERIFY(lock.has_value());
        m_lock = *lock;
    }

    /// The master password opens the library key; another one and a short one do not.
    void password()
    {
        QCOMPARE(*applock::unlockWithPassword(m_lock, u"correct horse"_s), m_libraryKey);
        QVERIFY(!applock::unlockWithPassword(m_lock, u"wrong horse"_s));
        QVERIFY(applock::checkPassword(m_lock, m_libraryKey, u"correct horse"_s));
        QVERIFY(!applock::checkPassword(m_lock, m_libraryKey, u"wrong horse"_s));
        QVERIFY(!applock::create(m_libraryKey, u"short"_s, Cheap));
    }

    /// The lock survives its JSON form; damaged text is refused.
    void json()
    {
        const FakeKey key = addKey(u"YubiKey"_s, false);
        const auto read = applock::fromJson(applock::toJson(m_lock));
        QVERIFY(read.has_value());
        QCOMPARE(read->keys.size(), 1);
        QCOMPARE(read->keys.at(0).name, u"YubiKey"_s);
        QVERIFY(!read->keys.at(0).pin);
        QCOMPARE(*applock::unlockWithPassword(*read, u"correct horse"_s), m_libraryKey);
        QCOMPARE(*applock::unlockWithKey(*read, key.id, key.secret, QString()), m_libraryKey);
        QVERIFY(!applock::fromJson("{}"));
        QVERIFY(!applock::fromJson("not json"));
    }

    /// Either: a key alone opens the library; another key's secret does not.
    void eitherMode()
    {
        const FakeKey one = addKey(u"one"_s, true);
        const FakeKey two = addKey(u"two"_s, true);
        QCOMPARE(*applock::unlockWithKey(m_lock, one.id, one.secret, QString()), m_libraryKey);
        QCOMPARE(*applock::unlockWithKey(m_lock, two.id, two.secret, QString()), m_libraryKey);
        QVERIFY(!applock::unlockWithKey(m_lock, one.id, two.secret, QString()));
        QVERIFY(!applock::unlockWithKey(m_lock, u"unknown"_s, one.secret, QString()));
    }

    /// Both: the password alone and a key alone do not open the library; together they do.
    void bothMode()
    {
        QVERIFY(!applock::setMode(m_lock, m_libraryKey, applock::Mode::Both));
        const FakeKey key = addKey(u"key"_s, true);
        QVERIFY(applock::setMode(m_lock, m_libraryKey, applock::Mode::Both));
        QVERIFY(m_lock.password.isEmpty());
        QVERIFY(!applock::unlockWithPassword(m_lock, u"correct horse"_s));
        QVERIFY(!applock::unlockWithKey(m_lock, key.id, key.secret, QString()));
        QVERIFY(!applock::unlockWithKey(m_lock, key.id, key.secret, u"wrong horse"_s));
        QCOMPARE(*applock::unlockWithKey(m_lock, key.id, key.secret, u"correct horse"_s),
                 m_libraryKey);
        // A key added while both are needed needs the password as well.
        const FakeKey later = addKey(u"later"_s, true);
        QVERIFY(!applock::unlockWithKey(m_lock, later.id, later.secret, QString()));
        QCOMPARE(*applock::unlockWithKey(m_lock, later.id, later.secret, u"correct horse"_s),
                 m_libraryKey);
        // Back to either: the password and the keys work alone again.
        QVERIFY(applock::setMode(m_lock, m_libraryKey, applock::Mode::Either));
        QCOMPARE(*applock::unlockWithPassword(m_lock, u"correct horse"_s), m_libraryKey);
        QCOMPARE(*applock::unlockWithKey(m_lock, key.id, key.secret, QString()), m_libraryKey);
    }

    /// A new password replaces the old one without touching the keys, in both modes.
    void changePassword()
    {
        const FakeKey key = addKey(u"key"_s, true);
        QVERIFY(applock::setMode(m_lock, m_libraryKey, applock::Mode::Both));
        QVERIFY(!applock::changePassword(m_lock, m_libraryKey, u"short"_s));
        QVERIFY(applock::changePassword(m_lock, m_libraryKey, u"battery staple"_s));
        QVERIFY(!applock::unlockWithKey(m_lock, key.id, key.secret, u"correct horse"_s));
        QCOMPARE(*applock::unlockWithKey(m_lock, key.id, key.secret, u"battery staple"_s),
                 m_libraryKey);
        QVERIFY(applock::setMode(m_lock, m_libraryKey, applock::Mode::Either));
        QCOMPARE(*applock::unlockWithPassword(m_lock, u"battery staple"_s), m_libraryKey);
    }

    /// Removing the last key while both are needed lets the password alone open the library.
    void removeLastKey()
    {
        const FakeKey key = addKey(u"key"_s, true);
        QVERIFY(applock::setMode(m_lock, m_libraryKey, applock::Mode::Both));
        QVERIFY(applock::removeKey(m_lock, m_libraryKey, key.id));
        QCOMPARE(m_lock.mode, applock::Mode::Either);
        QCOMPARE(*applock::unlockWithPassword(m_lock, u"correct horse"_s), m_libraryKey);
    }

    /// A locked library reads no secrets and refuses to save them; unlocking needs its key.
    void libraryLocks()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"library.db"_s);
        QString hostId;
        {
            auto lib = std::move(*Library::open(path, m_libraryKey));
            Host h;
            h.name = u"web"_s;
            h.credentials.password = u"pw"_s;
            hostId = *lib->saveHost(h);
            QVERIFY(lib->setLockData(applock::toJson(m_lock)));
            lib->lock();
            QVERIFY(lib->isLocked());
            QVERIFY(!lib->password(u"host"_s, hostId).has_value());
            QVERIFY(!lib->saveHost(*lib->host(hostId)));
            QVERIFY(!lib->unlock(crypto::randomBytes(crypto::KeySize)));
            QVERIFY(lib->isLocked());
            QVERIFY(lib->unlock(m_libraryKey));
            QCOMPARE(lib->password(u"host"_s, hostId), u"pw"_s);
        }
        // Opened locked, as at every start: the lists and the lock are there, the secrets are not.
        auto locked = std::move(*Library::open(path, QByteArray()));
        QVERIFY(locked->isLocked());
        QCOMPARE(locked->hosts().size(), 1);
        QCOMPARE(locked->lockData(), applock::toJson(m_lock));
        QVERIFY(locked->unlock(m_libraryKey));
        QVERIFY(locked->setLockData(QByteArray()));
        QVERIFY(locked->lockData().isEmpty());
    }

    /// A library stays new until its first app lock is stored: a start that ends before that leaves
    /// nothing behind that the next one would need a key for.
    void newLibrary()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"library.db"_s);
        {
            auto lib = std::move(*Library::open(path, QByteArray()));
            QVERIFY(lib->isNew());
            QVERIFY(lib->begin(m_libraryKey));
            QVERIFY(!lib->isLocked());
        }
        {
            auto lib = std::move(*Library::open(path, QByteArray()));
            QVERIFY(lib->isNew());
            QVERIFY(lib->isLocked());
            QVERIFY(!lib->begin("short"));
            QVERIFY(lib->begin(m_libraryKey));
            QVERIFY(lib->setLockData(applock::toJson(m_lock)));
            QVERIFY(!lib->isNew());
            QVERIFY(!lib->begin(m_libraryKey));
        }
        auto lib = std::move(*Library::open(path, QByteArray()));
        QVERIFY(!lib->isNew());
        QVERIFY(!lib->unlock(crypto::randomBytes(crypto::KeySize)));
        QVERIFY(lib->unlock(m_libraryKey));
    }

    /// A reset keeps hosts and identities, erases passwords and keys, and takes a new key.
    void reset()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"library.db"_s);
        {
            auto lib = std::move(*Library::open(path, m_libraryKey));
            Key k;
            k.name = u"laptop"_s;
            k.privateKey = u"private"_s;
            const QString keyId = *lib->saveKey(k);
            Identity i;
            i.name = u"deploy"_s;
            i.credentials.user = u"deploy"_s;
            i.credentials.method = AuthMethod::Key;
            i.credentials.keyId = keyId;
            QVERIFY(lib->saveIdentity(i));
            Host h;
            h.name = u"web"_s;
            h.credentials.password = u"pw"_s;
            QVERIFY(lib->saveHost(h));
            QVERIFY(lib->setLockData(applock::toJson(m_lock)));
        }
        // The key is lost: the library opens locked and is reset with a new one.
        auto lib = std::move(*Library::open(path, QByteArray()));
        const QByteArray fresh = crypto::randomBytes(crypto::KeySize);
        QVERIFY(lib->reset(fresh));
        QVERIFY(!lib->isLocked());
        QCOMPARE(lib->hosts().size(), 1);
        QCOMPARE(lib->password(u"host"_s, lib->hosts().at(0).id), QString());
        QVERIFY(lib->keys().isEmpty());
        QCOMPARE(lib->identities().at(0).credentials.user, u"deploy"_s);
        QVERIFY(lib->identities().at(0).credentials.keyId.isEmpty());
        QVERIFY(lib->lockData().isEmpty());
        lib.reset();
        QVERIFY(Library::open(path, fresh).has_value());
        QVERIFY(!Library::open(path, m_libraryKey).has_value());
    }

private:
    /// Registers a stand-in security key with a random secret.
    FakeKey addKey(const QString &name, bool pin)
    {
        FakeKey key{.id = QString(), .secret = crypto::randomBytes(crypto::KeySize)};
        applock::SecurityKey info;
        info.name = name;
        info.pin = pin;
        info.credentialId = "credential";
        info.hmacSalt = crypto::randomBytes(32);
        const auto id = applock::addKey(m_lock, m_libraryKey, info, key.secret);
        key.id = id.value_or(QString());
        return key;
    }

    QByteArray m_libraryKey;
    applock::Lock m_lock;
};

QTEST_GUILESS_MAIN(TestAppLock)
#include "tst_applock.moc"
