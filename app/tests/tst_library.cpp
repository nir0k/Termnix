#include "core/Connector.h"
#include "core/Crypto.h"
#include "core/Library.h"

#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>

using namespace core;
using namespace Qt::StringLiterals;

/// Tests of the library: schema, secrets, ordering and moves.
class TestLibrary : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init()
    {
        QVERIFY(m_dir.isValid());
        m_path = m_dir.filePath(QStringLiteral("library-%1.db").arg(m_counter++));
        m_key = crypto::randomBytes(crypto::KeySize);
    }

    /// A new library opens, reopens with its key and refuses another key.
    void keyIsChecked()
    {
        QVERIFY(Library::open(m_path, m_key).has_value());
        QVERIFY(Library::open(m_path, m_key).has_value());
        const auto other = Library::open(m_path, crypto::randomBytes(crypto::KeySize));
        QVERIFY(!other.has_value());
        QVERIFY(!other.error().message.isEmpty());
    }

    /// Only its owner reads the library, the files beside it and the folder made for it; a library
    /// others could read becomes private.
    void isPrivate()
    {
        const QString folder = m_dir.filePath(u"data/termnix-%1"_s.arg(m_counter));
        const QString path = folder + u"/library.db"_s;
        constexpr QFileDevice::Permissions Others =
            QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup |
            QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
        {
            auto lib = std::move(*Library::open(path, m_key));
            QVERIFY(lib->saveHost(sshHost(u"web"_s, QString())));
            for (const QString &name : {folder, path, path + u"-wal"_s, path + u"-shm"_s}) {
                QVERIFY2(QFileInfo::exists(name), qPrintable(name));
                QVERIFY2(!(QFile::permissions(name) & Others), qPrintable(name));
            }
        }
        QVERIFY(QFile::setPermissions(path, QFile::permissions(path) | QFileDevice::ReadOther));
        auto lib = std::move(*Library::open(path, m_key));
        QVERIFY(!(QFile::permissions(path) & Others));
        QCOMPARE(lib->hosts().size(), 1);
    }

    /// Collections and hosts are saved, ordered and found again after reopening.
    void savesAndReloads()
    {
        {
            auto lib = std::move(*Library::open(m_path, m_key));
            QSignalSpy changed(lib.get(), &Library::changed);
            const QString work = *lib->saveCollection({.name = QStringLiteral("Work"),
                                                       .color = QStringLiteral("blue"),
                                                       .icon = QStringLiteral("Globe")});
            const QString prod = *lib->saveCollection({.parentId = work,
                                                       .name = QStringLiteral("Production"),
                                                       .icon = QStringLiteral("Rocket")});
            Host web;
            web.collectionId = prod;
            web.name = QStringLiteral("web-01");
            web.address = QStringLiteral("10.0.1.11");
            web.credentials.user = QStringLiteral("deploy");
            web.credentials.password = QStringLiteral("s3cret");
            web.serial.device = QStringLiteral("/dev/ttyUSB0");
            const auto saved = lib->saveHost(web);
            QVERIFY2(saved.has_value(), saved ? "" : qPrintable(saved.error().detail));
            QVERIFY(changed.count() >= 3);
            QCOMPARE(lib->hostsIn(work).size(), 1);
            QCOMPARE(lib->collectionPath(prod), QStringLiteral("Work / Production"));
            QCOMPARE(lib->hostColor(lib->hosts().first()), QStringLiteral("blue"));
        }
        auto lib = std::move(*Library::open(m_path, m_key));
        QCOMPARE(lib->collections().size(), 2);
        QCOMPARE(lib->hosts().size(), 1);
        const Host h = lib->hosts().first();
        QCOMPARE(h.name, QStringLiteral("web-01"));
        QCOMPARE(h.serial.device, QStringLiteral("/dev/ttyUSB0"));
        QVERIFY(!h.credentials.password.has_value()); // lists hold no secrets
        QCOMPARE(lib->password(QStringLiteral("host"), h.id), QStringLiteral("s3cret"));
    }

    /// Secrets are stored encrypted, never as plain text.
    void secretsAreEncrypted()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        Host h;
        h.name = QStringLiteral("db");
        h.credentials.password = QStringLiteral("very-secret-password");
        const QString id = *lib->saveHost(h);
        Key k;
        k.name = QStringLiteral("prod");
        k.privateKey = QStringLiteral("-----BEGIN OPENSSH PRIVATE KEY-----");
        const QString keyId = *lib->saveKey(k);
        QCOMPARE(lib->privateKey(keyId), QStringLiteral("-----BEGIN OPENSSH PRIVATE KEY-----"));
        lib.reset();
        QFile file(m_path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray raw = file.readAll();
        QVERIFY(!raw.contains("very-secret-password"));
        QVERIFY(!raw.contains("BEGIN OPENSSH"));
        Q_UNUSED(id);
    }

    /// Saving without a password keeps the stored one; an empty password removes it.
    void passwordIsKeptUnlessGiven()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        Host h;
        h.name = QStringLiteral("nas");
        h.credentials.password = QStringLiteral("one");
        h.id = *lib->saveHost(h);
        h.credentials.password.reset();
        h.name = QStringLiteral("nas-2");
        QVERIFY(lib->saveHost(h).has_value());
        QCOMPARE(lib->password(QStringLiteral("host"), h.id), QStringLiteral("one"));
        h.credentials.password = QString();
        QVERIFY(lib->saveHost(h).has_value());
        QCOMPARE(lib->password(QStringLiteral("host"), h.id), QString());
    }

    /// Hosts and collections move and keep the requested order; a collection cannot move into
    /// its own subcollection; deleting a collection deletes its contents.
    void movesAndDeletes()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        const QString a = *lib->saveCollection({.name = QStringLiteral("A")});
        const QString b = *lib->saveCollection({.parentId = a, .name = QStringLiteral("B")});
        Host h1;
        h1.name = QStringLiteral("one");
        Host h2;
        h2.name = QStringLiteral("two");
        const QString id1 = *lib->saveHost(h1);
        const QString id2 = *lib->saveHost(h2);
        QVERIFY(lib->moveHost(id2, QString(), id1).has_value());
        QCOMPARE(lib->hosts().at(0).id, id2);
        QVERIFY(lib->moveHost(id1, b, QString()).has_value());
        QCOMPARE(lib->host(id1)->collectionId, b);
        QVERIFY(!lib->moveCollection(a, b, QString()).has_value());
        QVERIFY(lib->setFavorite(id2, true).has_value());
        QVERIFY(lib->host(id2)->favorite);
        QVERIFY(lib->removeCollection(a).has_value());
        QVERIFY(lib->collections().isEmpty());
        QVERIFY(!lib->host(id1).has_value());
        QVERIFY(lib->host(id2).has_value());
    }

    /// Identities keep their own encrypted password.
    void identities()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        Identity i;
        i.name = QStringLiteral("deploy");
        i.credentials.user = QStringLiteral("deploy");
        i.credentials.password = QStringLiteral("pw");
        const QString id = *lib->saveIdentity(i);
        QCOMPARE(lib->identities().size(), 1);
        QCOMPARE(lib->password(QStringLiteral("identity"), id), QStringLiteral("pw"));
    }

    /// The hosts using an identity or a key are found, through identities too; deleting an
    /// identity or a key leaves its users without it.
    void usersAndRemoval()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        Key k;
        k.name = QStringLiteral("laptop");
        k.privateKey = QStringLiteral("private");
        const QString keyId = *lib->saveKey(k);
        Identity i;
        i.name = QStringLiteral("deploy");
        i.credentials.method = AuthMethod::Key;
        i.credentials.keyId = keyId;
        const QString identityId = *lib->saveIdentity(i);
        const QString collection =
            *lib->saveCollection({.name = QStringLiteral("Work"), .defaultIdentityId = identityId});
        Host viaIdentity;
        viaIdentity.name = QStringLiteral("web");
        viaIdentity.identityId = identityId;
        Host own;
        own.name = QStringLiteral("db");
        own.credentials.method = AuthMethod::Certificate;
        own.credentials.keyId = keyId;
        Host password;
        password.name = QStringLiteral("nas");
        password.credentials.keyId = keyId; // Left over from another method: not a user.
        const QString webId = *lib->saveHost(viaIdentity);
        const QString dbId = *lib->saveHost(own);
        QVERIFY(lib->saveHost(password).has_value());

        QCOMPARE(lib->hostsUsingIdentity(identityId).size(), 1);
        QCOMPARE(lib->hostsUsingIdentity(identityId).at(0).id, webId);
        QCOMPARE(lib->identitiesUsingKey(keyId).size(), 1);
        QStringList users;
        for (const Host &h : lib->hostsUsingKey(keyId)) {
            users.append(h.id);
        }
        users.sort();
        QStringList expected{webId, dbId};
        expected.sort();
        QCOMPARE(users, expected);

        k.id = keyId;
        k.name = QStringLiteral("renamed");
        k.privateKey.reset();
        QVERIFY(lib->saveKey(k).has_value());
        QCOMPARE(lib->key(keyId)->name, QStringLiteral("renamed"));
        QCOMPARE(lib->privateKey(keyId), QStringLiteral("private"));

        QVERIFY(lib->removeIdentity(identityId).has_value());
        QVERIFY(!lib->identity(identityId).has_value());
        QVERIFY(lib->host(webId)->identityId.isEmpty());
        QVERIFY(lib->collection(collection)->defaultIdentityId.isEmpty());
        QVERIFY(lib->removeKey(keyId).has_value());
        QVERIFY(lib->keys().isEmpty());
        QVERIFY(lib->host(dbId)->credentials.keyId.isEmpty());
        QVERIFY(lib->hostsUsingKey(keyId).isEmpty());
    }

    /// A copied host keeps its fields and password, is no favourite and goes after the original;
    /// a name taken among its siblings gets " (copy)".
    void copiesHosts()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        const QString a = *lib->saveCollection({.name = QStringLiteral("A")});
        const QString b = *lib->saveCollection({.name = QStringLiteral("B")});
        Host web;
        web.collectionId = a;
        web.name = QStringLiteral("web");
        web.address = QStringLiteral("web.example");
        web.favorite = true;
        web.credentials.password = QStringLiteral("pw");
        const QString webId = *lib->saveHost(web);
        Host db;
        db.collectionId = a;
        db.name = QStringLiteral("db");
        QVERIFY(lib->saveHost(db).has_value());
        lib->touchHost(webId);

        const QString twin = *lib->copyHost(webId, a);
        QCOMPARE(lib->host(twin)->name, QStringLiteral("web (copy)"));
        QCOMPARE(lib->host(twin)->address, QStringLiteral("web.example"));
        QVERIFY(!lib->host(twin)->favorite);
        QCOMPARE(lib->host(twin)->lastConnected, 0);
        QCOMPARE(lib->password(QStringLiteral("host"), twin), QStringLiteral("pw"));
        const QList<Host> inA = lib->hostsIn(a);
        QCOMPARE(inA.at(0).id, webId);
        QCOMPARE(inA.at(1).id, twin);
        QCOMPARE(lib->host(*lib->copyHost(webId, a))->name, QStringLiteral("web (copy 2)"));
        QCOMPARE(lib->host(*lib->copyHost(webId, b))->name, QStringLiteral("web"));
        QVERIFY(!lib->copyHost(QStringLiteral("missing"), a).has_value());
    }

    /// A copied collection brings its subcollections and their hosts; it cannot go into itself.
    void copiesCollections()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        const QString work = *lib->saveCollection({.name = QStringLiteral("Work")});
        const QString prod =
            *lib->saveCollection({.parentId = work, .name = QStringLiteral("Prod")});
        Host h;
        h.collectionId = prod;
        h.name = QStringLiteral("web");
        h.credentials.password = QStringLiteral("pw");
        QVERIFY(lib->saveHost(h).has_value());
        Host top;
        top.collectionId = work;
        top.name = QStringLiteral("bastion");
        QVERIFY(lib->saveHost(top).has_value());

        const QString copy = *lib->copyCollection(work, QString());
        QCOMPARE(lib->collection(copy)->name, QStringLiteral("Work (copy)"));
        QCOMPARE(lib->collections().size(), 4);
        const QList<Host> copied = lib->hostsIn(copy);
        QCOMPARE(copied.size(), 2);
        for (const Host &c : copied) {
            QVERIFY(c.collectionId != work && c.collectionId != prod);
            if (c.name == QStringLiteral("web")) {
                QCOMPARE(lib->password(QStringLiteral("host"), c.id), QStringLiteral("pw"));
            }
        }
        QCOMPARE(lib->hostsIn(work).size(), 2);
        QVERIFY(!lib->copyCollection(work, prod).has_value());
        QVERIFY(!lib->copyCollection(work, work).has_value());
        QCOMPARE(lib->collections().size(), 4);
    }

    /// Copying a collection reads the library again once, not for every host.
    void copyAnnouncesOnce()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        const QString work = *lib->saveCollection({.name = u"Work"_s});
        for (const QString &name : {u"c"_s, u"a"_s, u"b"_s}) {
            Host h = sshHost(name, QString());
            h.collectionId = work;
            QVERIFY(lib->saveHost(h));
        }
        const QSignalSpy changed(lib.get(), &Library::changed);
        const QString copy = *lib->copyCollection(work, QString());
        QCOMPARE(changed.count(), 1);
        QStringList names;
        for (const Host &h : lib->hostsIn(copy)) {
            names.append(h.name);
        }
        QCOMPARE(names, (QStringList{u"c"_s, u"a"_s, u"b"_s}));
    }

    /// A library of the schema before this one is brought to it with everything it holds.
    void migratesTheSchemaBefore()
    {
        QString id;
        {
            auto lib = std::move(*Library::open(m_path, m_key));
            QVERIFY(lib->saveCollection({.name = u"Work"_s}));
            id = *lib->saveHost(sshHost(u"web"_s, QString()));
        }
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), u"before"_s);
            db.setDatabaseName(m_path);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec(u"ALTER TABLE hosts DROP COLUMN scheme"_s));
            QVERIFY(q.exec(u"ALTER TABLE collections DROP COLUMN scheme"_s));
            QVERIFY(q.exec(u"UPDATE meta SET value = 6 WHERE key = 'schema'"_s));
            q.finish();
            db.close();
        }
        QSqlDatabase::removeDatabase(u"before"_s);
        for (int round = 0; round < 2; ++round) {
            auto lib = Library::open(m_path, m_key);
            QVERIFY(lib.has_value());
            QCOMPARE((*lib)->collections().size(), 1);
            auto host = (*lib)->host(id);
            QVERIFY(host.has_value());
            QCOMPARE(host->name, u"web"_s);
            QCOMPARE(host->scheme, round == 0 ? QString() : u"nord"_s);
            host->scheme = u"nord"_s;
            QVERIFY((*lib)->saveHost(*host));
        }
    }

    /// A host's terminals take its own scheme, or the nearest collection's that has one; both are
    /// kept in the library.
    void schemes()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        const QString work = *lib->saveCollection({.name = u"Work"_s, .scheme = u"dracula"_s});
        const QString sub = *lib->saveCollection({.parentId = work, .name = u"Sub"_s});
        Host web = sshHost(u"web"_s, QString());
        web.collectionId = sub;
        web.id = *lib->saveHost(web);
        QCOMPARE(lib->hostScheme(*lib->host(web.id)), u"dracula"_s);
        web.scheme = u"nord"_s;
        QVERIFY(lib->saveHost(web));
        QCOMPARE(lib->hostScheme(*lib->host(web.id)), u"nord"_s);
        QCOMPARE(lib->hostScheme(sshHost(u"quick"_s, QString())), QString());
        lib.reset();
        lib = std::move(*Library::open(m_path, m_key));
        QCOMPARE(lib->collection(work)->scheme, u"dracula"_s);
        QCOMPARE(lib->host(web.id)->scheme, u"nord"_s);
        // A copy keeps it.
        const QString copy = *lib->copyHost(web.id, QString());
        QCOMPARE(lib->host(copy)->scheme, u"nord"_s);
    }

    /// A library of another schema version is refused with a reason and left as it is.
    void refusesOtherSchemas_data()
    {
        QTest::addColumn<int>("version");
        QTest::newRow("older") << 5;
        QTest::newRow("newer") << 8;
    }
    void refusesOtherSchemas()
    {
        QFETCH(const int, version);
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), u"other"_s);
            db.setDatabaseName(m_path);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec(u"CREATE TABLE meta (key TEXT PRIMARY KEY, value BLOB)"_s));
            QVERIFY(q.exec(u"INSERT INTO meta (key, value) VALUES ('schema', %1)"_s.arg(version)));
            q.finish();
            db.close();
        }
        QSqlDatabase::removeDatabase(u"other"_s);
        const auto lib = Library::open(m_path, m_key);
        QVERIFY(!lib.has_value());
        QVERIFY(!lib.error().message.isEmpty());
        // Opened again it is still of that version.
        QVERIFY(!Library::open(m_path, m_key).has_value());
    }

    /// A deleted host is not brought back by saving it, and a host does not go into a collection
    /// that is gone.
    void savesOnlyWhatExists()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        Host h = sshHost(u"web"_s, QString());
        h.id = *lib->saveHost(h);
        QVERIFY(lib->removeHost(h.id));
        const auto saved = lib->saveHost(h);
        QVERIFY(!saved);
        QVERIFY(!saved.error().message.isEmpty());
        QVERIFY(lib->hosts().isEmpty());
        Host lost = sshHost(u"lost"_s, QString());
        lost.collectionId = u"no-such-collection"_s;
        QVERIFY(!lib->saveHost(lost));
        QVERIFY(lib->hosts().isEmpty());
    }

    /// A collection goes with all its hosts, whichever comes first: the one connected through, or
    /// the one that connects through it. What stays forgets the deleted jump host.
    void removesJumpHostsWithTheirUsers()
    {
        for (const bool jumpFirst : {false, true}) {
            auto lib = std::move(*Library::open(m_path, m_key));
            const QString work = *lib->saveCollection({.name = u"Work"_s});
            const QString sub = *lib->saveCollection({.parentId = work, .name = u"Sub"_s});
            Host bastion = sshHost(u"bastion"_s, QString());
            bastion.collectionId = sub;
            bastion.id = *lib->saveHost(bastion);
            Host web = sshHost(u"web"_s, bastion.id);
            web.collectionId = work;
            web.id = *lib->saveHost(web);
            Host beside = sshHost(u"beside"_s, bastion.id);
            beside.collectionId = sub;
            beside.id = *lib->saveHost(beside);
            QVERIFY(lib->moveHost(jumpFirst ? bastion.id : beside.id, sub,
                                  jumpFirst ? beside.id : bastion.id));
            const QString outside = *lib->saveHost(sshHost(u"outside"_s, bastion.id));
            QVERIFY(lib->removeCollection(work));
            QCOMPARE(lib->hosts().size(), 1);
            QVERIFY(lib->host(outside)->jumpHostId.isEmpty());
            QVERIFY(lib->collections().isEmpty());
            QVERIFY(lib->removeHost(outside));
        }
    }

    /// A host's jump host, keep-alive, startup command and encoding, and a collection's default
    /// jump host, are kept; copies keep the jump host, and deleting it clears the references.
    void jumpHostsAndOptions()
    {
        QString bastion;
        QString web;
        QString work;
        {
            auto lib = std::move(*Library::open(m_path, m_key));
            bastion = *lib->saveHost(sshHost(u"bastion"_s, QString()));
            work = *lib->saveCollection({.name = u"Work"_s, .defaultJumpHostId = bastion});
            Host h = sshHost(u"web"_s, bastion);
            h.collectionId = work;
            h.keepAlive = 0;
            h.startupCommand = u" tmux attach"_s;
            h.encoding = u"windows-1251"_s;
            h.forwards = {{.type = Forward::Type::Dynamic,
                           .bindAddress = QString(),
                           .bindPort = 1080,
                           .destHost = QString(),
                           .destPort = 0}};
            web = *lib->saveHost(h);
        }
        auto lib = std::move(*Library::open(m_path, m_key));
        const Host h = *lib->host(web);
        QCOMPARE(h.jumpHostId, bastion);
        QCOMPARE(h.keepAlive, 0);
        QCOMPARE(h.startupCommand, u" tmux attach"_s);
        QCOMPARE(h.encoding, u"windows-1251"_s);
        QCOMPARE(h.forwards.size(), 1);
        QCOMPARE(h.forwards.first().bindPort, 1080);
        QCOMPARE(lib->collection(work)->defaultJumpHostId, bastion);
        const QString copy = *lib->copyHost(web, work);
        QCOMPARE(lib->host(copy)->jumpHostId, bastion);
        QCOMPARE(lib->host(copy)->forwards, h.forwards);

        QVERIFY(lib->removeHost(bastion));
        QVERIFY(lib->host(web)->jumpHostId.isEmpty());
        QVERIFY(lib->host(copy)->jumpHostId.isEmpty());
        QVERIFY(lib->collection(work)->defaultJumpHostId.isEmpty());
    }

    /// A host's jump hosts are followed in turn, the first reached first; a jump host that is
    /// gone, is not an SSH host or leads in a circle stops the chain with a reason.
    void jumpChains()
    {
        auto lib = std::move(*Library::open(m_path, m_key));
        const QString outer = *lib->saveHost(sshHost(u"outer"_s, QString()));
        const QString inner = *lib->saveHost(sshHost(u"inner"_s, outer));
        const QString web = *lib->saveHost(sshHost(u"web"_s, inner));
        JumpChain chain = jumpChain(*lib->host(web), *lib);
        QVERIFY2(chain.error.isEmpty(), qPrintable(chain.error));
        QCOMPARE(chain.hosts.size(), 2);
        QCOMPARE(chain.hosts.at(0).name, u"outer"_s);
        QCOMPARE(chain.hosts.at(1).name, u"inner"_s);
        QVERIFY(jumpChain(*lib->host(outer), *lib).hosts.isEmpty());

        // A loop: outer now goes through web.
        Host looped = *lib->host(outer);
        looped.jumpHostId = web;
        QVERIFY(lib->saveHost(looped));
        chain = jumpChain(*lib->host(web), *lib);
        QVERIFY(!chain.error.isEmpty());
        QVERIFY(chain.lockedItem.isEmpty());

        // A jump host that is not an SSH host.
        Host telnet = *lib->host(outer);
        telnet.jumpHostId.clear();
        telnet.protocol = Protocol::Telnet;
        QVERIFY(lib->saveHost(telnet));
        QVERIFY(!jumpChain(*lib->host(web), *lib).error.isEmpty());

        // A jump host that is gone, as one deleted while its users were locked.
        Host gone = *lib->host(web);
        gone.jumpHostId = u"no-such-host"_s;
        QVERIFY(!jumpChain(gone, *lib).error.isEmpty());

        // Telnet hosts have no jump hosts at all.
        gone.protocol = Protocol::Telnet;
        QVERIFY(jumpChain(gone, *lib).error.isEmpty());
    }

private:
    /// Returns an SSH host to save, reached through @p jumpHostId.
    static Host sshHost(const QString &name, const QString &jumpHostId)
    {
        Host h;
        h.name = name;
        h.address = name + u".example"_s;
        h.jumpHostId = jumpHostId;
        return h;
    }

    QTemporaryDir m_dir;
    QString m_path;
    QByteArray m_key;
    int m_counter = 0;
};

QTEST_GUILESS_MAIN(TestLibrary)
#include "tst_library.moc"
