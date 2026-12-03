#include "core/Crypto.h"
#include "core/Exchange.h"
#include "core/KeyFile.h"
#include "core/Library.h"
#include "core/Protection.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace core;

namespace {

/// A cheap Argon2id cost, so that the tests run fast; real exports use the defaults.
constexpr crypto::Argon2Params Cheap{.iterations = 1, .memoryKiB = 64, .lanes = 1};

} // namespace

/// Tests of Termnix exports: what goes into a file, the file's encryption, and importing it.
class TestExchange : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init()
    {
        QVERIFY(m_dir.isValid());
        m_source = open();
        // Work / Production with a host behind a jump host in Infra, signing in with an
        // identity whose key is in the keychain; a collection default; a trusted server key.
        Library &lib = *m_source;
        m_key = *generateKey(KeyKind::Ed25519, u"deploy-key"_s, u"key phrase"_s);
        m_key.id = *lib.saveKey(m_key);
        Identity deploy{.id = QString(), .name = u"deploy"_s, .credentials = {}};
        deploy.credentials.user = u"deploy"_s;
        deploy.credentials.method = AuthMethod::Key;
        deploy.credentials.keyId = m_key.id;
        deploy.credentials.password = u"identity-secret"_s;
        const QString deployId = *lib.saveIdentity(deploy);
        const QString work = *lib.saveCollection({.name = u"Work"_s, .icon = u"Globe"_s});
        m_prod = *lib.saveCollection({.parentId = work, .name = u"Production"_s});
        m_infra = *lib.saveCollection({.name = u"Infra"_s});
        Host bastion = host(m_infra, u"bastion"_s);
        bastion.credentials.password = u"bastion-secret"_s;
        const QString bastionId = *lib.saveHost(bastion);
        Host web = host(m_prod, u"web-01"_s);
        web.identityId = deployId;
        web.jumpHostId = bastionId;
        web.forwards = {{.type = Forward::Type::Local,
                         .bindAddress = QString(),
                         .bindPort = 15432,
                         .destHost = u"db"_s,
                         .destPort = 5432}};
        web.startupCommand = u"uptime"_s;
        web.scheme = u"nord"_s;
        QVERIFY(lib.saveHost(web));
        Collection prod = *lib.collection(m_prod);
        prod.defaultIdentityId = deployId;
        prod.defaultJumpHostId = bastionId;
        prod.scheme = u"dracula"_s;
        QVERIFY(lib.saveCollection(prod));
        QVERIFY(lib.trustHostKey({.id = QString(),
                                  .address = u"web-01.example"_s,
                                  .port = 22,
                                  .type = u"ssh-ed25519"_s,
                                  .key = u"AAAAC3NzaC1lZDI1NTE5AAAAIFakeKeyForTheTest"_s,
                                  .added = 0,
                                  .protection = QString()},
                                 QString(), false));
    }

    /// Everything with credentials, encrypted: it reads back with the password and imports with
    /// its structure, references and secrets.
    void roundTrip()
    {
        const ExportData data =
            gatherExport(*m_source, {.everything = true, .collectionIds = {}, .credentials = true});
        const QByteArray file = *writeExport(data, u"export-pass"_s, Cheap);
        QVERIFY(!file.contains("bastion-secret"));
        QVERIFY(!file.contains("web-01"));
        QCOMPARE(*isEncryptedExport(file), true);
        const Result<ExportData> read = readExport(file, u"export-pass"_s);
        QVERIFY2(read.has_value(), qPrintable(read ? QString() : read.error().detail));

        auto target = open();
        const Result<ImportSummary> summary = target->importData(*read);
        QVERIFY2(summary.has_value(), qPrintable(summary ? QString() : summary.error().detail));
        QCOMPARE(summary->collections, 3);
        QCOMPARE(summary->hosts, 2);
        QCOMPARE(summary->identities, 1);
        QCOMPARE(summary->keys, 1);
        QCOMPARE(summary->hostKeys, 1);

        const Host web = byName(*target, u"web-01"_s);
        const Host bastion = byName(*target, u"bastion"_s);
        QCOMPARE(target->collectionPath(web.collectionId), u"Work / Production"_s);
        QCOMPARE(web.jumpHostId, bastion.id);
        QCOMPARE(web.forwards.size(), 1);
        QCOMPARE(web.startupCommand, u"uptime"_s);
        QCOMPARE(web.scheme, u"nord"_s);
        QCOMPARE(target->password(u"host"_s, bastion.id), u"bastion-secret"_s);
        const Identity identity = *target->identity(web.identityId);
        QCOMPARE(target->password(u"identity"_s, identity.id), u"identity-secret"_s);
        QCOMPARE(target->privateKey(identity.credentials.keyId), m_source->privateKey(m_key.id));
        QCOMPARE(target->passphrase(identity.credentials.keyId), u"key phrase"_s);
        const Collection prod = *target->collection(web.collectionId);
        QCOMPARE(prod.defaultIdentityId, identity.id);
        QCOMPARE(prod.defaultJumpHostId, bastion.id);
        QCOMPARE(prod.scheme, u"dracula"_s);
        QCOMPARE(target->hostKeysFor(u"web-01.example"_s, 22).size(), 1);

        // A second import adds the hosts again but reuses the identity and the key.
        const Result<ImportSummary> again = target->importData(*read);
        QCOMPARE(again->hosts, 2);
        QCOMPARE(again->keys, 0);
        QCOMPARE(again->identities, 0);
        QCOMPARE(again->reused, 2);
        QCOMPARE(again->hostKeys, 0);
        QCOMPARE(target->hosts().size(), 4);
    }

    /// A wrong password, a damaged file, something else and a newer format are refused.
    void refusals()
    {
        const ExportData data = gatherExport(*m_source, {});
        QByteArray file = *writeExport(data, u"export-pass"_s, Cheap);
        QVERIFY(!readExport(file, u"wrong-pass"_s));
        const qsizetype at = file.indexOf("\"data\"") + 20;
        file[at] = file.at(at) == 'A' ? 'B' : 'A';
        QVERIFY(!readExport(file, u"export-pass"_s));
        QVERIFY(!isEncryptedExport("{\"hello\": 1}"));
        QVERIFY(!isEncryptedExport("not json"));
        const Result<bool> newer =
            isEncryptedExport(R"({"format": "termnix-export", "version": 99})");
        QVERIFY(!newer);
        QVERIFY(!newer.error().message.isEmpty());
        // A crafted file cannot ask for an enormous key derivation.
        const QByteArray costly =
            R"({"format": "termnix-export", "version": 1, "encrypted": true, "kdf": {"name": )"
            R"("argon2id", "salt": "AAAAAAAAAAAAAAAAAAAAAA==", "iterations": 1, "memoryKiB": )"
            R"(99999999, "lanes": 1}, "data": ""})";
        QVERIFY(!readExport(costly, u"x"_s));
    }

    /// Without credentials and without encryption the file holds no secret; keys go with their
    /// public half and link to a key the target has already.
    void withoutCredentials()
    {
        const ExportData data = gatherExport(
            *m_source, {.everything = true, .collectionIds = {}, .credentials = false});
        const QByteArray file = *writeExport(data, QString());
        QCOMPARE(*isEncryptedExport(file), false);
        QVERIFY(file.contains("web-01"));
        QVERIFY(!file.contains("secret"));
        QVERIFY(!file.contains("PRIVATE KEY"));
        QVERIFY(!file.contains("key phrase"));
        const ExportData read = *readExport(file, QString());

        auto plain = open();
        const ImportSummary summary = *plain->importData(read);
        QCOMPARE(summary.missingKeys, 1);
        QVERIFY(
            plain->identity(byName(*plain, u"web-01"_s).identityId)->credentials.keyId.isEmpty());

        auto withKey = open();
        Key same = m_key;
        same.id.clear();
        same.privateKey = m_source->privateKey(m_key.id);
        const QString keyId = *withKey->saveKey(same);
        QCOMPARE(withKey->importData(read)->reused, 1);
        QCOMPARE(withKey->identity(byName(*withKey, u"web-01"_s).identityId)->credentials.keyId,
                 keyId);
    }

    /// Chosen collections bring the jump hosts they need, with the collections on their way.
    void chosenCollections()
    {
        ExportNotes notes;
        const ExportData data = gatherExport(
            *m_source, {.everything = false, .collectionIds = {m_prod}, .credentials = false},
            &notes);
        QCOMPARE(notes.jumpHosts, 1);
        QCOMPARE(data.hosts.size(), 2);
        QStringList names;
        for (const Collection &c : data.collections) {
            names.append(c.name);
        }
        names.sort();
        QCOMPARE(names, (QStringList{u"Infra"_s, u"Production"_s}));
        auto target = open();
        QVERIFY(target->importData(data));
        // Production's parent was not exported: it goes to the top.
        QCOMPARE(target->collectionPath(byName(*target, u"web-01"_s).collectionId),
                 u"Production"_s);
    }

    /// Locked protected items are left out and named; unlocked, they go along unprotected.
    void protectedItems()
    {
        auto [p, itemKey] = *protection::create(m_infra, u"infra-only-pass"_s, Cheap);
        QVERIFY(m_source->protect(p, itemKey));
        m_source->lockItem(m_infra);
        ExportNotes notes;
        ExportData data = gatherExport(*m_source, {}, &notes);
        QCOMPARE(notes.lockedItems, QStringList{m_infra});
        QCOMPARE(data.hosts.size(), 1);
        QVERIFY(m_source->unlockItem(m_infra, itemKey));
        data = gatherExport(*m_source, {}, &notes);
        QVERIFY(notes.lockedItems.isEmpty());
        QCOMPARE(data.hosts.size(), 2);
        auto target = open();
        QVERIFY(target->importData(data));
        QVERIFY(target->protections().isEmpty());
    }

    /// A server the library trusts a key for keeps it alone: another key for it is left out and
    /// counted. Servers the library does not know get all the keys of the file.
    void hostKeyConflicts()
    {
        auto target = open();
        const HostKey own{
            .address = u"known.example"_s, .type = u"ssh-ed25519"_s, .key = u"AAAA"_s};
        QVERIFY(target->trustHostKey(own, QString(), false));
        ExportData data;
        data.hostKeys = {own, own, own, own};
        data.hostKeys[1].key = u"BBBB"_s;
        data.hostKeys[1].address = u"Known.example"_s;
        data.hostKeys[2].address = u"other.example"_s;
        data.hostKeys[3].address = u"other.example"_s;
        data.hostKeys[3].type = u"ssh-rsa"_s;
        data.hostKeys[3].key = u"CCCC"_s;
        const auto summary = target->importData(data);
        QVERIFY(summary.has_value());
        QCOMPARE(summary->hostKeys, 2);
        QCOMPARE(summary->conflictingHostKeys, 1);
        QCOMPARE(target->hostKeysFor(u"known.example"_s, 22).size(), 1);
        QCOMPARE(target->hostKeysFor(u"known.example"_s, 22).constFirst().key, u"AAAA"_s);
        QCOMPARE(target->hostKeysFor(u"other.example"_s, 22).size(), 2);
    }

    /// A file with a port that is none is refused whole.
    void unusablePorts_data()
    {
        QTest::addColumn<QByteArray>("host");
        QTest::addColumn<bool>("read");
        QTest::newRow("none") << QByteArray("{}") << true;
        QTest::newRow("good") << QByteArray(R"({"port":65535})") << true;
        QTest::newRow("too great") << QByteArray(R"({"port":70000})") << false;
        QTest::newRow("zero") << QByteArray(R"({"port":0})") << false;
        QTest::newRow("serial") << QByteArray(R"({"protocol":"serial","port":0})") << true;
        QTest::newRow("negative") << QByteArray(R"({"port":-5})") << false;
        QTest::newRow("rule") << QByteArray(R"({"forwards":[{"type":"local","bindPort":8080,)"
                                            R"("dest":"db","destPort":5432}]})")
                              << true;
        QTest::newRow("dynamic rule")
            << QByteArray(R"({"forwards":[{"type":"dynamic","bindPort":1080}]})") << true;
        QTest::newRow("listening port")
            << QByteArray(R"({"forwards":[{"type":"dynamic","bindPort":70000}]})") << false;
        QTest::newRow("destination port")
            << QByteArray(R"({"forwards":[{"type":"local","bindPort":8080,)"
                          R"("dest":"db","destPort":70000}]})")
            << false;
    }
    void unusablePorts()
    {
        QFETCH(const QByteArray, host);
        QFETCH(const bool, read);
        const auto data =
            readExport(R"({"format":"termnix-export","version":1,"data":{"hosts":[)" + host + "]}}",
                       QString());
        QCOMPARE(data.has_value(), read);
        QVERIFY(read || !data.error().message.isEmpty());
    }

    /// The file is readable and writable by its owner only; what it replaces stays when it cannot
    /// be written.
    void ownerOnly()
    {
        const QString path = m_dir.filePath(u"export.termnix"_s);
        QVERIFY(saveExportFile(path, "{}"));
        QCOMPARE(QFile(path).permissions() & 0x0077, QFileDevice::Permissions());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("{}"));
        file.close();
        // An older export others could read becomes private too.
        QVERIFY(file.setPermissions(file.permissions() | QFileDevice::ReadOther));
        QVERIFY(saveExportFile(path, "{ }"));
        QCOMPARE(QFile(path).permissions() & 0x0077, QFileDevice::Permissions());
        // Nothing can be written into this folder.
        const QFileDevice::Permissions folder = QFile::permissions(m_dir.path());
        QVERIFY(
            QFile::setPermissions(m_dir.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        const bool saved = saveExportFile(path, "new").has_value();
        QVERIFY(QFile::setPermissions(m_dir.path(), folder));
        QVERIFY(!saved);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("{ }"));
    }

private:
    /// Opens a new library in the temporary folder.
    std::unique_ptr<Library> open()
    {
        return std::move(*Library::open(m_dir.filePath(u"library-%1.db"_s.arg(m_counter++)),
                                        crypto::randomBytes(crypto::KeySize)));
    }

    /// Returns an SSH host to save.
    static Host host(const QString &collection, const QString &name)
    {
        Host h;
        h.collectionId = collection;
        h.name = name;
        h.address = name + u".example"_s;
        return h;
    }

    /// Returns the first host of a name.
    static Host byName(const Library &lib, const QString &name)
    {
        const auto found = std::ranges::find(lib.hosts(), name, &Host::name);
        return found == lib.hosts().end() ? Host() : *found;
    }

    QTemporaryDir m_dir;
    std::unique_ptr<Library> m_source;
    Key m_key;
    QString m_prod;
    QString m_infra;
    int m_counter = 0;
};

QTEST_GUILESS_MAIN(TestExchange)
#include "tst_exchange.moc"
