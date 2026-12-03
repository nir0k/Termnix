#include "core/Crypto.h"
#include "core/HostKeys.h"
#include "core/KeyFile.h"
#include "core/Library.h"
#include "core/Protection.h"

#include <QFile>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace core;

namespace {

/// A cheap Argon2id cost, so that the tests run fast; the app uses the defaults.
constexpr crypto::Argon2Params Cheap{.iterations = 1, .memoryKiB = 64, .lanes = 1};

/// An ED25519 public key, base64 as in a public key line.
constexpr QLatin1StringView
    Ed25519Key("AAAAC3NzaC1lZDI1NTE5AAAAIOMqqnkVzrm0SdG6UOoqKLsabgH5C9okWi0dh2l9GKJl");

/// Returns a server key of an address.
HostKey serverKey(const QString &address, int port, const QString &type, const QString &key)
{
    return {.id = QString(),
            .address = address,
            .port = port,
            .type = type,
            .key = key,
            .added = 0,
            .protection = QString()};
}

/// Returns an SSH host of a collection.
Host sshHost(const QString &collection, const QString &name, const QString &address)
{
    Host h;
    h.collectionId = collection;
    h.name = name;
    h.address = address;
    return h;
}

} // namespace

/// Tests of trusted host keys: comparing a server's key with them, and the library keeping them
/// plain or sealed with a protected item.
class TestHostKeys : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init()
    {
        QVERIFY(m_dir.isValid());
        m_path = m_dir.filePath(u"library-%1.db"_s.arg(m_counter++));
        m_key = crypto::randomBytes(crypto::KeySize);
    }

    /// A server's key is new, known or changed; places, fingerprints, preferred algorithms and
    /// the sealed form follow OpenSSH.
    void check()
    {
        const HostKey ed = serverKey(u"web"_s, 22, u"ssh-ed25519"_s, Ed25519Key);
        QCOMPARE(checkHostKey({}, ed), HostKeyCheck::New);
        QCOMPARE(checkHostKey({ed}, ed), HostKeyCheck::Known);
        HostKey other = ed;
        other.key = u"AAAA"_s;
        QCOMPARE(checkHostKey({other}, ed), HostKeyCheck::Changed);
        QCOMPARE(checkHostKey({other, ed}, ed), HostKeyCheck::Known);
        // A trusted key of another type only is a changed key too.
        const HostKey rsa = serverKey(u"web"_s, 22, u"ssh-rsa"_s, u"AAAAB3Nza"_s);
        QCOMPARE(checkHostKey({rsa}, ed), HostKeyCheck::Changed);

        QCOMPARE(hostKeyAddress(u" Web.Example.COM "_s), u"web.example.com"_s);
        QCOMPARE(hostKeyPlace(ed), u"web"_s);
        QCOMPARE(hostKeyPlace(serverKey(u"web"_s, 2222, ed.type, ed.key)), u"[web]:2222"_s);
        QCOMPARE(hostKeyFingerprint(ed), fingerprint(u"ssh-ed25519 "_s + Ed25519Key));
        QVERIFY(hostKeyFingerprint(ed).startsWith(u"SHA256:"));

        QCOMPARE(preferredHostKeyAlgorithms({}), QString());
        QCOMPARE(preferredHostKeyAlgorithms({rsa, ed, rsa}),
                 u"rsa-sha2-512,rsa-sha2-256,ssh-ed25519"_s);

        HostKey stored = ed;
        stored.id = u"id"_s;
        stored.added = 42;
        stored.protection = u"item"_s;
        const HostKey read = hostKeyFromJson(hostKeyToJson(stored));
        QCOMPARE(read.id, stored.id);
        QCOMPARE(read.address, stored.address);
        QCOMPARE(read.port, stored.port);
        QCOMPARE(read.type, stored.type);
        QCOMPARE(read.key, stored.key);
        QCOMPARE(read.added, stored.added);
        QVERIFY(read.protection.isEmpty());
    }

    /// Plain keys: trusted by address and port in any letter case, kept after reopening,
    /// replaced and removed.
    void plain()
    {
        {
            auto lib = std::move(*Library::open(m_path, m_key));
            QVERIFY(lib->trustHostKey(
                serverKey(u"Web.Example "_s, 22, u"ssh-ed25519"_s, Ed25519Key), QString(), false));
            QVERIFY(lib->trustHostKey(serverKey(u"web.example"_s, 2222, u"ssh-rsa"_s, u"AAAA"_s),
                                      QString(), false));
        }
        auto lib = std::move(*Library::open(m_path, m_key));
        QCOMPARE(lib->hostKeys().size(), 2);
        const QList<HostKey> keys = lib->hostKeysFor(u"WEB.example"_s, 22);
        QCOMPARE(keys.size(), 1);
        QCOMPARE(keys.constFirst().address, u"web.example"_s);
        QCOMPARE(keys.constFirst().key, QString(Ed25519Key));
        QVERIFY(keys.constFirst().added > 0);
        QVERIFY(keys.constFirst().protection.isEmpty());

        // A second key of the address joins the first; a replacement takes the place of both.
        QVERIFY(lib->trustHostKey(serverKey(u"web.example"_s, 22, u"ssh-rsa"_s, u"AAAB"_s),
                                  QString(), false));
        QCOMPARE(lib->hostKeysFor(u"web.example"_s, 22).size(), 2);
        QVERIFY(lib->trustHostKey(serverKey(u"web.example"_s, 22, u"ssh-ed25519"_s, u"AAAC"_s),
                                  QString(), true));
        QCOMPARE(lib->hostKeysFor(u"web.example"_s, 22).size(), 1);
        QCOMPARE(lib->hostKeysFor(u"web.example"_s, 22).constFirst().key, u"AAAC"_s);
        QCOMPARE(lib->hostKeysFor(u"web.example"_s, 2222).size(), 1);

        QVERIFY(lib->removeHostKey(lib->hostKeysFor(u"web.example"_s, 2222).constFirst().id));
        QVERIFY(lib->hostKeysFor(u"web.example"_s, 2222).isEmpty());
        QCOMPARE(lib->hostKeys().size(), 1);
    }

    /// The keys of a protected collection's hosts are sealed with it: hidden and counted while
    /// it is locked, out of the file, plain again without the protection, and gone with it.
    void protectedCollection()
    {
        QString prod;
        QString db;
        protection::Protection p;
        QByteArray itemKey;
        {
            auto lib = std::move(*Library::open(m_path, m_key));
            prod = *lib->saveCollection({.name = u"Production"_s});
            db = *lib->saveHost(sshHost(prod, u"db"_s, u"db.secret.example"_s));
            QVERIFY(lib->saveHost(sshHost(prod, u"shared-in"_s, u"shared.example"_s)));
            QVERIFY(lib->saveHost(sshHost(QString(), u"shared-out"_s, u"shared.example"_s)));
            QVERIFY(lib->trustHostKey(
                serverKey(u"db.secret.example"_s, 22, u"ssh-ed25519"_s, u"DBKEY"_s), db, false));
            QVERIFY(
                lib->trustHostKey(serverKey(u"shared.example"_s, 22, u"ssh-ed25519"_s, u"SHARED"_s),
                                  QString(), false));
            std::tie(p, itemKey) = *protection::create(prod, u"prod-only-pass"_s, Cheap);
            QVERIFY(lib->protect(p, itemKey));
            // Only the key no host outside uses goes in.
            QCOMPARE(lib->hostKeysFor(u"db.secret.example"_s, 22).constFirst().protection, prod);
            QVERIFY(lib->hostKeysFor(u"shared.example"_s, 22).constFirst().protection.isEmpty());
        }
        QFile file(m_path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QByteArray bytes = file.readAll();
        QFile wal(m_path + u"-wal"_s);
        if (wal.open(QIODevice::ReadOnly)) {
            bytes += wal.readAll();
        }
        QVERIFY(!bytes.contains("db.secret.example"));
        QVERIFY(!bytes.contains("DBKEY"));

        auto lib = std::move(*Library::open(m_path, m_key));
        QCOMPARE(lib->hostKeys().size(), 1);
        QCOMPARE(lib->lockedHostKeys(), 1);
        QVERIFY(lib->hostKeysFor(u"db.secret.example"_s, 22).isEmpty());
        QVERIFY(lib->unlockItem(prod, itemKey));
        QCOMPARE(lib->hostKeys().size(), 2);
        QCOMPARE(lib->lockedHostKeys(), 0);
        // A key trusted for a host inside is sealed too; a locked item takes none.
        QVERIFY(lib->trustHostKey(serverKey(u"db.secret.example"_s, 22, u"ssh-rsa"_s, u"DBRSA"_s),
                                  db, false));
        QCOMPARE(lib->hostKeysFor(u"db.secret.example"_s, 22).size(), 2);
        lib->lockItem(prod);
        QCOMPARE(lib->lockedHostKeys(), 2);
        QVERIFY(!lib->trustHostKey(serverKey(u"db.secret.example"_s, 22, u"ssh-rsa"_s, u"X"_s), db,
                                   false));

        QVERIFY(lib->unlockItem(prod, itemKey));
        QVERIFY(lib->unprotect(prod));
        for (const HostKey &k : lib->hostKeys()) {
            QVERIFY(k.protection.isEmpty());
        }
        QCOMPARE(lib->hostKeys().size(), 3);

        // Protected again and deleted while locked, its keys go with it.
        std::tie(p, itemKey) = *protection::create(prod, u"prod-only-pass"_s, Cheap);
        QVERIFY(lib->protect(p, itemKey));
        lib->lockItem(prod);
        QCOMPARE(lib->lockedHostKeys(), 2);
        QVERIFY(lib->removeCollection(prod));
        QCOMPARE(lib->lockedHostKeys(), 0);
        QCOMPARE(lib->hostKeys().size(), 1);
    }

    /// A protected host seals its keys, and deleting it while locked removes them.
    void protectedHost()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        const QString nas = *lib->saveHost(sshHost(QString(), u"nas"_s, u"nas.example"_s));
        QVERIFY(lib->trustHostKey(serverKey(u"nas.example"_s, 22, u"ssh-ed25519"_s, u"NAS"_s), nas,
                                  false));
        auto [p, itemKey] = *protection::create(nas, u"nas-only-pass"_s, Cheap);
        QVERIFY(lib->protect(p, itemKey));
        QCOMPARE(lib->hostKeys().constFirst().protection, nas);
        lib->lockItem(nas);
        QVERIFY(lib->hostKeys().isEmpty());
        QCOMPARE(lib->lockedHostKeys(), 1);
        QVERIFY(lib->removeHost(nas));
        QCOMPARE(lib->lockedHostKeys(), 0);
    }

private:
    QTemporaryDir m_dir;
    QString m_path;
    QByteArray m_key;
    int m_counter = 0;
};

QTEST_GUILESS_MAIN(TestHostKeys)
#include "tst_hostkeys.moc"
