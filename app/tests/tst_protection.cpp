#include "core/Connector.h"
#include "core/Crypto.h"
#include "core/Library.h"
#include "core/Protection.h"

#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace core;

namespace {

/// A cheap Argon2id cost, so that the tests run fast; the app uses the defaults.
constexpr crypto::Argon2Params Cheap{.iterations = 1, .memoryKiB = 64, .lanes = 1};

} // namespace

/// Tests of protected collections and hosts: the item keys, and the library sealing, hiding and
/// showing their contents.
class TestProtection : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init()
    {
        QVERIFY(m_dir.isValid());
        m_path = m_dir.filePath(u"library-%1.db"_s.arg(m_counter++));
        m_key = crypto::randomBytes(crypto::KeySize);
    }

    /// The item's password and its security keys open the item key; others do not.
    void itemKeys()
    {
        auto created = protection::create(u"item"_s, u"prod-only-pass"_s, Cheap);
        QVERIFY(created.has_value());
        auto [p, itemKey] = *created;
        QCOMPARE(*protection::unlockWithPassword(p, u"prod-only-pass"_s), itemKey);
        QVERIFY(!protection::unlockWithPassword(p, u"wrong-pass"_s));
        QVERIFY(!protection::create(u"item"_s, u"short"_s, Cheap));

        const QByteArray secret = crypto::randomBytes(crypto::KeySize);
        protection::KeySlot slot;
        slot.name = u"YubiKey"_s;
        slot.credentialId = "credential";
        slot.hmacSalt = crypto::randomBytes(32);
        const QString slotId = *protection::addKey(p, itemKey, slot, secret);
        QCOMPARE(*protection::unlockWithKey(p, slotId, secret), itemKey);
        QVERIFY(!protection::unlockWithKey(p, slotId, crypto::randomBytes(crypto::KeySize)));

        QVERIFY(protection::changePassword(p, itemKey, u"new-prod-pass"_s));
        QVERIFY(!protection::unlockWithPassword(p, u"prod-only-pass"_s));
        const auto read = protection::fromJson(protection::toJson(p));
        QVERIFY(read.has_value());
        QCOMPARE(*protection::unlockWithPassword(*read, u"new-prod-pass"_s), itemKey);
        QCOMPARE(*protection::unlockWithKey(*read, slotId, secret), itemKey);
    }

    /// A protected collection seals its subcollections and hosts: locked, they leave the lists
    /// and the file; unlocked, they come back with their passwords and changes are sealed again.
    void collection()
    {
        QString prod;
        QString web;
        QByteArray itemKey;
        protection::Protection p;
        {
            auto lib = std::move(*Library::open(m_path, m_key));
            prod = *lib->saveCollection({.name = u"Production"_s});
            const QString eu = *lib->saveCollection({.parentId = prod, .name = u"Europe"_s});
            web = *lib->saveHost(host(eu, u"web-secret-name"_s, u"web.secret.example"_s, u"pw"_s));
            std::tie(p, itemKey) = *protection::create(prod, u"prod-only-pass"_s, Cheap);
            QVERIFY(lib->protect(p, itemKey));
            QVERIFY(lib->isUnlocked(prod));
            QCOMPARE(lib->host(web)->protection, prod);
            QCOMPARE(lib->collection(prod)->protection, prod);
            QCOMPARE(lib->password(u"host"_s, web), u"pw"_s);
        }
        // The file holds neither the host's name nor its address in the open.
        QFile file(m_path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QByteArray bytes = file.readAll();
        QFile wal(m_path + u"-wal"_s);
        if (wal.open(QIODevice::ReadOnly)) {
            bytes += wal.readAll();
        }
        QVERIFY(!bytes.contains("web-secret-name"));
        QVERIFY(!bytes.contains("web.secret.example"));
        QVERIFY(!bytes.contains("Europe"));

        auto lib = std::move(*Library::open(m_path, m_key));
        QVERIFY(lib->collection(prod).has_value());
        QVERIFY(!lib->isUnlocked(prod));
        QVERIFY(!lib->host(web).has_value());
        QCOMPARE(lib->collections().size(), 1);
        QVERIFY(lib->hostsIn(prod).isEmpty());
        // Locked, nothing goes in.
        QVERIFY(!lib->saveHost(host(prod, u"new"_s, u"a"_s, QString())));

        const auto opened =
            protection::unlockWithPassword(lib->protections().value(prod), u"prod-only-pass"_s);
        QVERIFY(opened.has_value());
        QVERIFY(lib->unlockItem(prod, *opened));
        QCOMPARE(lib->collections().size(), 2);
        QCOMPARE(lib->host(web)->address, u"web.secret.example"_s);
        QCOMPARE(lib->password(u"host"_s, web), u"pw"_s);
        Host changed = *lib->host(web);
        changed.address = u"web2.secret.example"_s;
        changed.credentials.password.reset();
        QVERIFY(lib->saveHost(changed));
        QCOMPARE(lib->password(u"host"_s, web), u"pw"_s);

        // A plain host moved in is sealed and keeps its password; moved out, it is plain again.
        const QString plain =
            *lib->saveHost(host(QString(), u"plain"_s, u"plain.example"_s, u"plain-pw"_s));
        QVERIFY(lib->moveHost(plain, prod, QString()));
        QCOMPARE(lib->host(plain)->protection, prod);
        QCOMPARE(lib->password(u"host"_s, plain), u"plain-pw"_s);
        QVERIFY(plainHostCount(*lib, u"plain"_s) == 0);
        QVERIFY(lib->moveHost(plain, QString(), QString()));
        QVERIFY(lib->host(plain)->protection.isEmpty());
        QCOMPARE(lib->password(u"host"_s, plain), u"plain-pw"_s);
        QVERIFY(plainHostCount(*lib, u"plain"_s) == 1);

        lib->lockItem(prod);
        QVERIFY(!lib->host(web).has_value());
        QVERIFY(lib->unlockItem(prod, itemKey));
        QCOMPARE(lib->host(web)->address, u"web2.secret.example"_s);
        lib->lock();
        QVERIFY(!lib->host(web).has_value());
        QVERIFY(lib->unlock(m_key));
        QVERIFY(lib->unlockItem(prod, itemKey));

        // Without the protection everything is plain again.
        QVERIFY(lib->unprotect(prod));
        QVERIFY(lib->protections().isEmpty());
        QVERIFY(lib->host(web)->protection.isEmpty());
        QCOMPARE(lib->password(u"host"_s, web), u"pw"_s);
        QVERIFY(plainHostCount(*lib, u"web-secret-name"_s) == 1);
    }

    /// A protected host keeps a plain shell: locked, it shows its name and moves, but not its
    /// address; unlocked, its connection comes back.
    void host()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        const QString work = *lib->saveCollection({.name = u"Work"_s});
        const QString db = *lib->saveHost(host(work, u"db"_s, u"db.secret.example"_s, u"db-pw"_s));
        auto [p, itemKey] = *protection::create(db, u"db-only-pass"_s, Cheap);
        QVERIFY(lib->protect(p, itemKey));
        lib->lockItem(db);
        QCOMPARE(lib->host(db)->name, u"db"_s);
        QVERIFY(lib->host(db)->address.isEmpty());
        QVERIFY(!lib->password(u"host"_s, db).has_value());
        QVERIFY(lib->setFavorite(db, true));
        QVERIFY(lib->moveHost(db, QString(), QString()));
        QVERIFY(lib->unlockItem(db, itemKey));
        QCOMPARE(lib->host(db)->address, u"db.secret.example"_s);
        QVERIFY(lib->host(db)->favorite);
        QVERIFY(lib->host(db)->collectionId.isEmpty());
        QCOMPARE(lib->password(u"host"_s, db), u"db-pw"_s);
        QVERIFY(!lib->copyHost(db, QString()));
        // A protected host does not go into a protected collection, nor nest.
        auto [cp, collectionKey] = *protection::create(work, u"work-only-pass"_s, Cheap);
        QVERIFY(lib->protect(cp, collectionKey));
        QVERIFY(!lib->moveHost(db, work, QString()));
        Host edited = *lib->host(db);
        edited.collectionId = work;
        QVERIFY(!lib->saveHost(edited));
        QCOMPARE(lib->host(db)->address, u"db.secret.example"_s);
    }

    /// A locked host is not saved, as its details cannot be sealed: the change would be lost.
    void lockedHostIsNotSaved()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        const QString prod = *lib->saveCollection({.name = u"Production"_s});
        const QString inside =
            *lib->saveHost(host(prod, u"in"_s, u"in.secret.example"_s, QString()));
        const QString own =
            *lib->saveHost(host(QString(), u"own"_s, u"own.secret.example"_s, QString()));
        auto [cp, collectionKey] = *protection::create(prod, u"prod-only-pass"_s, Cheap);
        QVERIFY(lib->protect(cp, collectionKey));
        auto [hp, hostKey] = *protection::create(own, u"own-only-pass"_s, Cheap);
        QVERIFY(lib->protect(hp, hostKey));
        Host changedInside = *lib->host(inside);
        Host changedOwn = *lib->host(own);
        changedInside.address = u"changed.example"_s;
        changedOwn.address = u"changed.example"_s;
        lib->lockItem(prod);
        lib->lockItem(own);
        for (const Host &h : {changedInside, changedOwn}) {
            const auto saved = lib->saveHost(h);
            QVERIFY(!saved);
            QCOMPARE(saved.error().message, u"Unlock the protected item first."_s);
        }
        QVERIFY(lib->unlockItem(own, hostKey));
        QCOMPARE(lib->host(own)->address, u"own.secret.example"_s);
        QVERIFY(lib->saveHost(changedOwn));
        QCOMPARE(lib->host(own)->address, u"changed.example"_s);
    }

    /// A protected collection deleted with a jump host in its subcollection leaves nothing behind,
    /// least of all a plain record.
    void removeWithJumpHosts()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        const QString prod = *lib->saveCollection({.name = u"Production"_s});
        const QString sub = *lib->saveCollection({.parentId = prod, .name = u"Sub"_s});
        const QString bastion =
            *lib->saveHost(host(sub, u"bastion"_s, u"bastion.example"_s, QString()));
        Host web = host(prod, u"web"_s, u"web.example"_s, QString());
        web.jumpHostId = bastion;
        QVERIFY(lib->saveHost(web));
        auto [p, itemKey] = *protection::create(prod, u"prod-only-pass"_s, Cheap);
        QVERIFY(lib->protect(p, itemKey));
        QVERIFY(lib->removeCollection(prod));
        QVERIFY(lib->hosts().isEmpty());
        QCOMPARE(plainHostCount(*lib, u"web"_s), 0);
    }

    /// An identity and a key deleted while an item is locked are forgotten when it is unlocked.
    void forgetsDeletedIdentities()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        Identity identity;
        identity.name = u"deploy"_s;
        identity.id = *lib->saveIdentity(identity);
        Key key;
        key.name = u"key"_s;
        key.privateKey = u"private"_s;
        key.id = *lib->saveKey(key);
        Collection prod{.name = u"Production"_s};
        prod.id = *lib->saveCollection(prod);
        Collection sub{.parentId = prod.id, .name = u"Sub"_s};
        sub.defaultIdentityId = identity.id;
        sub.id = *lib->saveCollection(sub);
        Host web = host(prod.id, u"web"_s, u"web.example"_s, QString());
        web.identityId = identity.id;
        web.credentials.keyId = key.id;
        web.id = *lib->saveHost(web);
        auto [p, itemKey] = *protection::create(prod.id, u"prod-only-pass"_s, Cheap);
        QVERIFY(lib->protect(p, itemKey));
        lib->lockItem(prod.id);
        QVERIFY(lib->removeIdentity(identity.id));
        QVERIFY(lib->removeKey(key.id));
        QVERIFY(lib->unlockItem(prod.id, itemKey));
        QVERIFY(lib->host(web.id)->identityId.isEmpty());
        QVERIFY(lib->host(web.id)->credentials.keyId.isEmpty());
        QVERIFY(lib->collection(sub.id)->defaultIdentityId.isEmpty());
    }

    /// A locked protected collection is deleted with everything sealed under it.
    void removeLocked()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        const QString prod = *lib->saveCollection({.name = u"Production"_s});
        QVERIFY(lib->saveHost(host(prod, u"web"_s, u"web.example"_s, u"pw"_s)));
        auto [p, itemKey] = *protection::create(prod, u"prod-only-pass"_s, Cheap);
        QVERIFY(lib->protect(p, itemKey));
        lib->lockItem(prod);
        QVERIFY(lib->removeCollection(prod));
        QVERIFY(lib->collections().isEmpty());
        QVERIFY(lib->protections().isEmpty());
        QSqlQuery q(QSqlDatabase::database(QSqlDatabase::connectionNames().constFirst()));
        QVERIFY(q.exec(u"SELECT count(*) FROM sealed"_s) && q.next());
        QCOMPARE(q.value(0).toInt(), 0);
    }

    /// A protected host keeps its jump host and SSH options sealed; a locked jump host, or one in
    /// a locked collection, stops the chain and names the item to unlock.
    void lockedJumpHosts()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        const QString bastion =
            *lib->saveHost(host(QString(), u"bastion"_s, u"bastion.example"_s, QString()));
        Host web = host(QString(), u"web"_s, u"web.example"_s, QString());
        web.jumpHostId = bastion;
        web.startupCommand = u"uptime"_s;
        web.scheme = u"nord"_s;
        web.keepAlive = 15;
        web.forwards = {{.type = Forward::Type::Local,
                         .bindAddress = QString(),
                         .bindPort = 15432,
                         .destHost = u"db.secret.example"_s,
                         .destPort = 5432}};
        const QString webId = *lib->saveHost(web);

        // The protected host's options are sealed with it and come back when unlocked.
        auto [wp, webKey] = *protection::create(webId, u"web-only-pass"_s, Cheap);
        QVERIFY(lib->protect(wp, webKey));
        lib->lockItem(webId);
        QVERIFY(lib->host(webId)->jumpHostId.isEmpty());
        QVERIFY(lib->host(webId)->forwards.isEmpty());
        // What a terminal of it looks like shows while it is locked, as its colour does.
        QCOMPARE(lib->host(webId)->scheme, u"nord"_s);
        QVERIFY(lib->unlockItem(webId, webKey));
        QCOMPARE(lib->host(webId)->forwards, web.forwards);
        QCOMPARE(lib->host(webId)->jumpHostId, bastion);
        QCOMPARE(lib->host(webId)->startupCommand, u"uptime"_s);
        QCOMPARE(lib->host(webId)->scheme, u"nord"_s);
        QCOMPARE(lib->host(webId)->keepAlive, 15);

        // A locked protected jump host.
        auto [bp, bastionKey] = *protection::create(bastion, u"bastion-only-pass"_s, Cheap);
        QVERIFY(lib->protect(bp, bastionKey));
        lib->lockItem(bastion);
        JumpChain chain = jumpChain(*lib->host(webId), *lib);
        QCOMPARE(chain.lockedItem, bastion);
        QVERIFY(chain.error.contains(u"bastion"_s));
        QVERIFY(lib->unlockItem(bastion, bastionKey));
        QVERIFY(lib->unprotect(bastion));

        // A jump host inside a locked collection is not in the lists at all.
        const QString infra = *lib->saveCollection({.name = u"Infra"_s});
        QVERIFY(lib->moveHost(bastion, infra, QString()));
        auto [cp, infraKey] = *protection::create(infra, u"infra-only-pass"_s, Cheap);
        QVERIFY(lib->protect(cp, infraKey));
        lib->lockItem(infra);
        QVERIFY(!lib->host(bastion).has_value());
        chain = jumpChain(*lib->host(webId), *lib);
        QCOMPARE(chain.lockedItem, infra);
        QVERIFY(chain.error.contains(u"Infra"_s));
        QVERIFY(lib->unlockItem(infra, infraKey));
        QVERIFY(jumpChain(*lib->host(webId), *lib).error.isEmpty());
    }

    /// Nothing plain of a host stays in the library's files once it comes under a protection: by
    /// moving it, by saving it in another place, or by moving its collection.
    void nothingPlainStays_data()
    {
        QTest::addColumn<int>("way");
        QTest::newRow("host moved") << 0;
        QTest::newRow("host saved") << 1;
        QTest::newRow("collection moved") << 2;
    }
    void nothingPlainStays()
    {
        QFETCH(const int, way);
        auto lib = std::move(*Library::open(m_path, m_key));
        const QString prod = *lib->saveCollection({.name = u"Production"_s});
        const QString open = *lib->saveCollection({.name = u"Open"_s});
        auto [p, itemKey] = *protection::create(prod, u"prod-only-pass"_s, Cheap);
        QVERIFY(lib->protect(p, itemKey));
        const QString web =
            *lib->saveHost(host(open, u"web-secret-name"_s, u"web.secret.example"_s, u"pw"_s));
        QVERIFY(filesHold("web.secret.example"));
        if (way == 0) {
            QVERIFY(lib->moveHost(web, prod, QString()));
        } else if (way == 1) {
            Host h = *lib->host(web);
            h.collectionId = prod;
            QVERIFY(lib->saveHost(h));
        } else {
            QVERIFY(lib->moveCollection(open, prod, QString()));
        }
        QCOMPARE(lib->host(web)->protection, prod);
        QVERIFY(!filesHold("web.secret.example"));
        QVERIFY(!filesHold("web-secret-name"));
        QCOMPARE(lib->password(u"host"_s, web), u"pw"_s);
    }

private:
    /// Tells whether the library's file or its write-ahead log holds a text.
    bool filesHold(const QByteArray &text) const
    {
        for (const QString &path : {m_path, m_path + u"-wal"_s}) {
            QFile file(path);
            if (file.open(QIODevice::ReadOnly) && file.readAll().contains(text)) {
                return true;
            }
        }
        return false;
    }

    /// Returns a host with an address and its own password.
    static Host host(const QString &collection, const QString &name, const QString &address,
                     const QString &password)
    {
        Host h;
        h.collectionId = collection;
        h.name = name;
        h.address = address;
        h.credentials.password = password;
        return h;
    }

    /// Counts the plain rows of hosts with a name.
    static int plainHostCount(const Library &lib, const QString &name)
    {
        Q_UNUSED(lib);
        QSqlQuery q(QSqlDatabase::database(QSqlDatabase::connectionNames().constFirst()));
        q.prepare(u"SELECT count(*) FROM hosts WHERE name = ?"_s);
        q.addBindValue(name);
        return q.exec() && q.next() ? q.value(0).toInt() : -1;
    }

    QTemporaryDir m_dir;
    QString m_path;
    QByteArray m_key;
    int m_counter = 0;
};

QTEST_GUILESS_MAIN(TestProtection)
#include "tst_protection.moc"
