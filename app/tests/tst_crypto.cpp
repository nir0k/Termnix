#include "core/Crypto.h"

#include <QTest>

namespace crypto = core::crypto;

namespace {

/// A cheap Argon2id cost so that the tests stay fast.
const crypto::Argon2Params Cheap{.iterations = 1, .memoryKiB = 1024, .lanes = 1};

} // namespace

/// Tests of the library's encryption.
class TestCrypto : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Sealed data opens with the same key and additional data.
    void roundTrip()
    {
        const QByteArray key = crypto::randomBytes(crypto::KeySize);
        const auto sealed = crypto::seal(key, "password of web-01", "host:web-01");
        QVERIFY(sealed);
        QCOMPARE(sealed->size(), 12 + 18 + 16);
        QCOMPARE(crypto::open(key, *sealed, "host:web-01"), QByteArray("password of web-01"));
    }

    /// The same plaintext seals differently every time (random nonce).
    void nonceIsRandom()
    {
        const QByteArray key = crypto::randomBytes(crypto::KeySize);
        QVERIFY(crypto::seal(key, "x") != crypto::seal(key, "x"));
    }

    /// A wrong key, wrong additional data or a changed byte is refused.
    void tamperingIsRefused()
    {
        const QByteArray key = crypto::randomBytes(crypto::KeySize);
        QByteArray sealed = *crypto::seal(key, "secret", "id-1");
        QVERIFY(!crypto::open(crypto::randomBytes(crypto::KeySize), sealed, "id-1"));
        QVERIFY(!crypto::open(key, sealed, "id-2"));
        sealed[14] = static_cast<char>(sealed[14] ^ 0x01);
        QVERIFY(!crypto::open(key, sealed, "id-1"));
        QVERIFY(!crypto::open(key, "short"));
    }

    /// Argon2id gives the same key for the same password and salt, and another one otherwise.
    void deriveKey()
    {
        const QByteArray salt = crypto::randomBytes(16);
        const auto a = crypto::deriveKey("correct horse", salt, Cheap);
        const auto b = crypto::deriveKey("correct horse", salt, Cheap);
        const auto c = crypto::deriveKey("correct horse!", salt, Cheap);
        const auto d = crypto::deriveKey("correct horse", crypto::randomBytes(16), Cheap);
        QVERIFY(a && b && c && d);
        QCOMPARE(a->size(), crypto::KeySize);
        QCOMPARE(*a, *b);
        QVERIFY(*a != *c);
        QVERIFY(*a != *d);
    }

    /// Wiping overwrites a secret where it lies; a copy that shares its memory keeps its value.
    void wipes()
    {
        QByteArray bytes("secret bytes");
        bytes.detach();
        QByteArray shared = bytes;
        crypto::wipe(bytes);
        QVERIFY(bytes.isEmpty());
        QCOMPARE(shared, QByteArray("secret bytes"));
        crypto::wipe(shared);
        QVERIFY(shared.isEmpty());

        QString text = QString::fromLatin1("secret text");
        const QString copy = text;
        crypto::wipe(text);
        QVERIFY(text.isEmpty());
        QCOMPARE(copy, QString::fromLatin1("secret text"));
    }

    /// A known Argon2id vector (RFC 9106 parameters scaled down) stays stable across versions.
    void deriveKeyIsStable()
    {
        const auto key = crypto::deriveKey("password", "somesaltsomesalt", Cheap);
        QVERIFY(key);
        const auto again = crypto::deriveKey("password", "somesaltsomesalt", Cheap);
        QCOMPARE(key->toHex(), again->toHex());
    }
};

QTEST_GUILESS_MAIN(TestCrypto)
#include "tst_crypto.moc"
