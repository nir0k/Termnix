#include "core/KeyFile.h"

#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <libssh/libssh.h>

using namespace Qt::StringLiterals;

/// Reading private keys for the keychain from pasted text and from files.
class TestKeyFile : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Makes an ED25519 key in OpenSSH format, unencrypted and with a passphrase.
    void initTestCase()
    {
        ssh_key key = nullptr;
        QCOMPARE(ssh_pki_generate_key(SSH_KEYTYPE_ED25519, nullptr, &key), SSH_OK);
        char *publicKey = nullptr;
        QCOMPARE(ssh_pki_export_pubkey_base64(key, &publicKey), SSH_OK);
        m_publicKey = u"ssh-ed25519 "_s + QString::fromUtf8(publicKey);
        ssh_string_free_char(publicKey);
        m_plain = exportKey(key, nullptr);
        m_encrypted = exportKey(key, "secret words");
        ssh_key_free(key);
        QVERIFY(!m_plain.isEmpty());
        QVERIFY(!m_encrypted.isEmpty());
    }

    /// A pasted key, with the white space and line ends of a clipboard, is read and tidied.
    void pastedKey()
    {
        QByteArray pasted = "\n  " + m_plain;
        pasted.replace("\n", "\r\n");
        QVERIFY(!core::isEncryptedKey(pasted));
        const auto key = core::readKey(pasted, u"laptop"_s, QString());
        QVERIFY2(key.has_value(), qPrintable(key ? QString() : key.error().detail));
        QCOMPARE(key->name, u"laptop"_s);
        QCOMPARE(key->type, u"ssh-ed25519"_s);
        QCOMPARE(key->publicKey, m_publicKey);
        QCOMPARE(key->privateKey->toUtf8(), m_plain.trimmed() + '\n');
        QCOMPARE(key->passphrase, QString());
    }

    /// An encrypted key asks for its passphrase, refuses a wrong one and opens with the right one.
    void encryptedKey()
    {
        QVERIFY(core::isEncryptedKey(m_encrypted));
        const auto missing = core::readKey(m_encrypted, u"k"_s, QString());
        QVERIFY(!missing && core::needsPassphrase(missing.error()));
        const auto wrong = core::readKey(m_encrypted, u"k"_s, u"other words"_s);
        QVERIFY(!wrong && core::needsPassphrase(wrong.error()));
        QVERIFY(wrong.error().message != missing.error().message);
        const auto key = core::readKey(m_encrypted, u"k"_s, u"secret words"_s);
        QVERIFY(key.has_value());
        QCOMPARE(key->publicKey, m_publicKey);
        QCOMPARE(key->passphrase, u"secret words"_s);
    }

    /// PEM keys are read too; an encrypted one asks for its passphrase.
    void pemKey()
    {
        ssh_key generated = nullptr;
        QCOMPARE(ssh_pki_generate_key(SSH_KEYTYPE_ECDSA_P256, nullptr, &generated), SSH_OK);
        const QByteArray plain = exportKey(generated, nullptr, SSH_FILE_FORMAT_PEM);
        const QByteArray encrypted = exportKey(generated, "pem words", SSH_FILE_FORMAT_PEM);
        ssh_key_free(generated);
        QVERIFY(plain.startsWith("-----BEGIN"));
        QVERIFY(!core::isEncryptedKey(plain));
        QVERIFY(core::isEncryptedKey(encrypted));
        QVERIFY(core::readKey(plain, u"pem"_s, QString()).has_value());
        const auto missing = core::readKey(encrypted, u"pem"_s, QString());
        QVERIFY(!missing && core::needsPassphrase(missing.error()));
        const auto key = core::readKey(encrypted, u"pem"_s, u"pem words"_s);
        QVERIFY(key.has_value());
        QCOMPARE(key->type, u"ecdsa-sha2-nistp256"_s);
    }

    /// Text that is no key, or a damaged key, is refused without asking for a passphrase.
    void notAKey()
    {
        QByteArray damaged = m_plain;
        damaged.truncate(damaged.size() / 2);
        damaged += "\n-----END OPENSSH PRIVATE KEY-----\n";
        for (const QByteArray &text :
             {QByteArray("hello"), QByteArray(), m_publicKey.toUtf8(), damaged}) {
            QVERIFY(!core::isEncryptedKey(text));
            const auto key = core::readKey(text, u"k"_s, QString());
            QVERIFY(!key);
            QVERIFY(!core::needsPassphrase(key.error()));
        }
    }

    /// Generated keys open with their passphrase and keep it; RSA keys have 4096 bits.
    void generatedKeys()
    {
        const auto ed = core::generateKey(core::KeyKind::Ed25519, u"new"_s, u"gen words"_s);
        QVERIFY2(ed.has_value(), qPrintable(ed ? QString() : ed.error().detail));
        QCOMPARE(ed->type, u"ssh-ed25519"_s);
        QCOMPARE(ed->name, u"new"_s);
        QCOMPARE(ed->passphrase, u"gen words"_s);
        QVERIFY(core::isEncryptedKey(ed->privateKey->toUtf8()));
        const auto read = core::readKey(ed->privateKey->toUtf8(), u"new"_s, u"gen words"_s);
        QVERIFY(read.has_value());
        QCOMPARE(read->publicKey, ed->publicKey);

        const auto rsa = core::generateKey(core::KeyKind::Rsa4096, u"rsa"_s, QString());
        QVERIFY(rsa.has_value());
        QCOMPARE(rsa->type, u"ssh-rsa"_s);
        QVERIFY(!core::isEncryptedKey(rsa->privateKey->toUtf8()));
        QVERIFY(core::readKey(rsa->privateKey->toUtf8(), u"rsa"_s, QString()).has_value());
        // The public key blob: the type, the exponent, then the modulus with a leading zero byte.
        const QByteArray blob = QByteArray::fromBase64(rsa->publicKey.section(u' ', 1).toLatin1());
        qsizetype at = 0;
        quint32 length = 0;
        for (int field = 0; field < 3; ++field) {
            QVERIFY(blob.size() >= at + 4);
            length = qFromBigEndian<quint32>(blob.constData() + at);
            at += 4 + qsizetype{length};
        }
        QCOMPARE(length, 4096U / 8 + 1);
    }

    /// The fingerprint is the one libssh (and OpenSSH) shows; a line that is no key has none.
    void keyFingerprint()
    {
        ssh_key key = nullptr;
        const QByteArray base64 = m_publicKey.section(u' ', 1).toLatin1();
        QCOMPARE(ssh_pki_import_pubkey_base64(base64.constData(), SSH_KEYTYPE_ED25519, &key),
                 SSH_OK);
        unsigned char *hash = nullptr;
        size_t length = 0;
        QCOMPARE(ssh_get_publickey_hash(key, SSH_PUBLICKEY_HASH_SHA256, &hash, &length), 0);
        char *expected = ssh_get_fingerprint_hash(SSH_PUBLICKEY_HASH_SHA256, hash, length);
        QCOMPARE(core::fingerprint(m_publicKey + u" comment"_s), QString::fromLatin1(expected));
        ssh_string_free_char(expected);
        ssh_clean_pubkey_hash(&hash);
        ssh_key_free(key);
        QVERIFY(core::fingerprint(u"ssh-ed25519"_s).isEmpty());
        QVERIFY(core::fingerprint(u"ssh-ed25519 !!!"_s).isEmpty());
    }

    /// A certificate signed by ssh-keygen shows its key id, principals, validity and signer.
    void certificate()
    {
        const QString keygen = QStandardPaths::findExecutable(u"ssh-keygen"_s);
        if (keygen.isEmpty()) {
            QSKIP("ssh-keygen is not installed");
        }
        QTemporaryDir dir;
        const auto run = [&](const QStringList &arguments) {
            QProcess process;
            process.start(keygen, arguments);
            return process.waitForFinished() && process.exitCode() == 0;
        };
        const QString ca = dir.filePath(u"ca"_s);
        const QString user = dir.filePath(u"user"_s);
        QVERIFY(run({u"-q"_s, u"-t"_s, u"ed25519"_s, u"-N"_s, QString(), u"-f"_s, ca}));
        QVERIFY(run({u"-q"_s, u"-t"_s, u"ed25519"_s, u"-N"_s, QString(), u"-f"_s, user}));
        QVERIFY(run({u"-q"_s, u"-s"_s, ca, u"-I"_s, u"alice@work"_s, u"-n"_s, u"alice,deploy"_s,
                     u"-V"_s, u"20260101000000Z:20261231235959Z"_s, user + u".pub"_s}));
        QFile file(user + u"-cert.pub"_s);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto cert = core::readCertificate(QString::fromUtf8(file.readAll()));
        QVERIFY(cert.has_value());
        QCOMPARE(cert->type, u"ssh-ed25519-cert-v01@openssh.com"_s);
        QCOMPARE(cert->keyId, u"alice@work"_s);
        QCOMPARE(cert->principals, QStringList({u"alice"_s, u"deploy"_s}));
        QCOMPARE(cert->validAfter, QDateTime(QDate(2026, 1, 1), QTime(0, 0), QTimeZone::UTC));
        QCOMPARE(cert->validBefore,
                 QDateTime(QDate(2026, 12, 31), QTime(23, 59, 59), QTimeZone::UTC));
        QFile caKey(ca + u".pub"_s);
        QVERIFY(caKey.open(QIODevice::ReadOnly));
        QCOMPARE(cert->signer, core::fingerprint(QString::fromUtf8(caKey.readAll())));

        QVERIFY(run({u"-q"_s, u"-s"_s, ca, u"-I"_s, u"forever"_s, user + u".pub"_s}));
        QFile again(user + u"-cert.pub"_s);
        QVERIFY(again.open(QIODevice::ReadOnly));
        const auto forever = core::readCertificate(QString::fromUtf8(again.readAll()));
        QVERIFY(forever.has_value());
        QVERIFY(!forever->validAfter.isValid());
        QVERIFY(!forever->validBefore.isValid());
        QVERIFY(forever->principals.isEmpty());

        QVERIFY(!core::readCertificate(m_publicKey).has_value());
        QVERIFY(!core::readCertificate(u"nonsense"_s).has_value());
    }

private:
    /// Exports a private key, in OpenSSH format unless told otherwise, encrypted when a passphrase
    /// is given.
    static QByteArray exportKey(ssh_key key, const char *passphrase,
                                enum ssh_file_format_e format = SSH_FILE_FORMAT_OPENSSH)
    {
        char *text = nullptr;
        if (ssh_pki_export_privkey_base64_format(key, passphrase, nullptr, nullptr, &text,
                                                 format) != SSH_OK) {
            return {};
        }
        QByteArray result(text);
        ssh_string_free_char(text);
        return result;
    }

    QString m_publicKey;
    QByteArray m_plain;
    QByteArray m_encrypted;
};

QTEST_MAIN(TestKeyFile)
#include "tst_keyfile.moc"
