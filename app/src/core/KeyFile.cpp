#include "core/KeyFile.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QTimeZone>
#include <QtEndian>

#include <cstdlib>
#include <cstring>
#include <libssh/libssh.h>
#include <libssh/sk_api.h>
#include <utility>

namespace core {

namespace {

/// The detail of an error that asks for the passphrase.
constexpr QLatin1StringView PassphraseDetail("needsPassphrase");

/// The armour of an OpenSSH private key.
constexpr QByteArrayView OpenSshBegin("-----BEGIN OPENSSH PRIVATE KEY-----");
constexpr QByteArrayView OpenSshEnd("-----END OPENSSH PRIVATE KEY-----");

/// Tidies pasted key text: no surrounding white space, Unix line ends, one final line end.
QByteArray tidy(QByteArrayView text)
{
    QByteArray result = text.trimmed().toByteArray();
    result.replace("\r\n", "\n");
    result.replace('\r', '\n');
    result.append('\n');
    return result;
}

/// Returns the cipher named in an OpenSSH private key ("none" for an unencrypted one), or an
/// empty array when the text is not such a key.
QByteArray openSshCipher(QByteArrayView text)
{
    const qsizetype begin = text.indexOf(OpenSshBegin);
    const qsizetype end = text.indexOf(OpenSshEnd);
    if (begin < 0 || end < begin) {
        return {};
    }
    const qsizetype start = begin + OpenSshBegin.size();
    const QByteArray body =
        QByteArray::fromBase64(text.mid(start, end - start).toByteArray().simplified());
    // "openssh-key-v1\0", then the cipher name as a string: a 32-bit big-endian length and bytes.
    constexpr QByteArrayView Magic("openssh-key-v1\0", 15);
    if (!body.startsWith(Magic) || body.size() < Magic.size() + 4) {
        return {};
    }
    const auto length = qFromBigEndian<quint32>(body.constData() + Magic.size());
    const qsizetype offset = Magic.size() + 4;
    if (std::cmp_greater(length, body.size() - offset)) {
        return {};
    }
    return body.mid(offset, static_cast<qsizetype>(length));
}

/// Reads the fields of the SSH wire format (RFC 4251): strings with a 32-bit big-endian length
/// and fixed-size integers. Every read fails once the data runs out.
class WireReader
{
public:
    explicit WireReader(QByteArrayView data)
        : m_data(data)
    {}

    /// Reads a string (also an mpint or a nested blob).
    std::optional<QByteArray> string()
    {
        const std::optional<quint32> length = uint32();
        if (!length || std::cmp_greater(*length, m_data.size() - m_at)) {
            return std::nullopt;
        }
        QByteArray value = m_data.mid(m_at, static_cast<qsizetype>(*length)).toByteArray();
        m_at += static_cast<qsizetype>(*length);
        return value;
    }

    /// Reads a 32-bit unsigned integer.
    std::optional<quint32> uint32() { return fixed<quint32>(); }
    /// Reads a 64-bit unsigned integer.
    std::optional<quint64> uint64() { return fixed<quint64>(); }
    /// Returns whether every byte was read.
    bool atEnd() const { return m_at == m_data.size(); }

private:
    /// Reads a big-endian integer of type T.
    template <typename T> std::optional<T> fixed()
    {
        if (m_data.size() - m_at < qsizetype{sizeof(T)}) {
            return std::nullopt;
        }
        const T value = qFromBigEndian<T>(m_data.constData() + m_at);
        m_at += qsizetype{sizeof(T)};
        return value;
    }

    QByteArrayView m_data;
    qsizetype m_at = 0;
};

/// Returns the SHA256 fingerprint of a public key blob, as OpenSSH shows it.
QString blobFingerprint(QByteArrayView blob)
{
    const QByteArray hash = QCryptographicHash::hash(blob, QCryptographicHash::Sha256);
    return QStringLiteral("SHA256:") +
           QString::fromLatin1(hash.toBase64(QByteArray::OmitTrailingEquals));
}

/// Returns the blob of a public key or certificate line ("type base64 [comment]"); empty when the
/// line has no such blob.
QByteArray lineBlob(const QString &line)
{
    const QStringList parts = line.simplified().split(u' ');
    if (parts.size() < 2) {
        return {};
    }
    const auto decoded = QByteArray::fromBase64Encoding(parts.at(1).toLatin1(),
                                                        QByteArray::AbortOnBase64DecodingErrors);
    return decoded ? *decoded : QByteArray();
}

/// Returns how many fields of its public key a certificate type carries after the nonce
/// (PROTOCOL.certkeys); -1 for a type Termnix does not know.
int certificateKeyFields(QByteArrayView type)
{
    if (type.startsWith("ssh-ed25519-cert")) {
        return 1;
    }
    if (type.startsWith("ssh-rsa-cert") || type.startsWith("ecdsa-sha2-") ||
        type.startsWith("sk-ssh-ed25519-cert")) {
        return 2;
    }
    if (type.startsWith("sk-ecdsa-sha2-")) {
        return 3;
    }
    if (type.startsWith("ssh-dss-cert")) {
        return 4;
    }
    return -1;
}

/// Returns the time of a certificate's validity bound, or an invalid time for no limit.
QDateTime certificateTime(quint64 seconds, bool end)
{
    // "Forever" is all ones at the end and zero at the start; a later date does not fit QDateTime.
    if ((end && seconds == ~quint64{0}) || (!end && seconds == 0) ||
        seconds > quint64{253402300799}) {
        return {};
    }
    return QDateTime::fromSecsSinceEpoch(static_cast<qint64>(seconds), QTimeZone::UTC);
}

/// Describes a key parsed by libssh for the keychain: its type and public key line.
Result<Key> describe(ssh_key parsed, const QString &name)
{
    char *base64 = nullptr;
    if (ssh_pki_export_pubkey_base64(parsed, &base64) != SSH_OK) {
        return fail(QStringLiteral("exporting the public key of %1 failed").arg(name),
                    QCoreApplication::translate("core::KeyFile", "The key cannot be read."));
    }
    const QString type = QString::fromUtf8(ssh_key_type_to_char(ssh_key_type(parsed)));
    Key result;
    result.name = name;
    result.type = type;
    result.publicKey = type + u' ' + QString::fromUtf8(base64);
    ssh_string_free_char(base64);
    return result;
}

/// A libssh PIN callback (`ssh_auth_callback`) that answers with the PIN in @p userdata, a
/// QByteArray; it refuses when there is no PIN.
int givePin(const char * /*prompt*/, char *buffer, size_t length, int /*echo*/, int /*verify*/,
            void *userdata)
{
    const auto *pin = static_cast<const QByteArray *>(userdata);
    if (pin->isEmpty() || std::cmp_greater_equal(pin->size(), length)) {
        return SSH_ERROR;
    }
    std::memcpy(buffer, pin->constData(), static_cast<size_t>(pin->size()));
    buffer[pin->size()] = '\0';
    return SSH_OK;
}

} // namespace

Result<Key> readKey(QByteArrayView text, const QString &name, const QString &passphrase)
{
    const QByteArray key = tidy(text);
    ssh_key parsed = nullptr;
    const QByteArray pass = passphrase.toUtf8();
    if (ssh_pki_import_privkey_base64(key.constData(), pass.isEmpty() ? nullptr : pass.constData(),
                                      refusePassphrasePrompt, nullptr, &parsed) != SSH_OK) {
        // An encrypted key without its passphrase fails the same way as a wrong passphrase.
        if (isEncryptedKey(key)) {
            return fail(
                QString(PassphraseDetail),
                passphrase.isEmpty()
                    ? QCoreApplication::translate("core::KeyFile", "The key needs its passphrase.")
                    : QCoreApplication::translate("core::KeyFile", "The passphrase is wrong."));
        }
        return fail(QStringLiteral("the text of %1 is not a private key").arg(name),
                    QCoreApplication::translate("core::KeyFile", "This is not a private key."));
    }
    Result<Key> result = describe(parsed, name);
    ssh_key_free(parsed);
    if (result) {
        result->privateKey = QString::fromUtf8(key);
        result->passphrase = passphrase;
    }
    return result;
}

bool isEncryptedKey(QByteArrayView text)
{
    if (const QByteArray cipher = openSshCipher(text); !cipher.isEmpty()) {
        return cipher != "none";
    }
    // PEM: "Proc-Type: 4,ENCRYPTED" in a traditional key, or a PKCS #8 "ENCRYPTED PRIVATE KEY".
    return text.contains("PRIVATE KEY-----") && text.contains("ENCRYPTED");
}

int refusePassphrasePrompt(const char * /*prompt*/, char * /*buffer*/, size_t /*length*/,
                           int /*echo*/, int /*verify*/, void * /*userdata*/)
{
    return SSH_ERROR;
}

bool needsPassphrase(const Error &error)
{
    return error.detail == PassphraseDetail;
}

Result<Key> generateKey(KeyKind kind, const QString &name, const QString &passphrase)
{
    const bool rsa = kind == KeyKind::Rsa4096;
    ssh_pki_ctx context = ssh_pki_ctx_new();
    if (context == nullptr) {
        return fail(QStringLiteral("creating a key context failed"),
                    QCoreApplication::translate("core::KeyFile", "The key cannot be generated."));
    }
    if (rsa) {
        const int bits = 4096;
        ssh_pki_ctx_options_set(context, SSH_PKI_OPTION_RSA_KEY_SIZE, &bits);
    }
    ssh_key generated = nullptr;
    const int rc =
        ssh_pki_generate_key(rsa ? SSH_KEYTYPE_RSA : SSH_KEYTYPE_ED25519, context, &generated);
    ssh_pki_ctx_free(context);
    if (rc != SSH_OK) {
        return fail(QStringLiteral("generating a %1 key failed").arg(rsa ? u"RSA" : u"ED25519"),
                    QCoreApplication::translate("core::KeyFile", "The key cannot be generated."));
    }
    const QByteArray pass = passphrase.toUtf8();
    char *text = nullptr;
    if (ssh_pki_export_privkey_base64_format(generated, pass.isEmpty() ? nullptr : pass.constData(),
                                             nullptr, nullptr, &text,
                                             SSH_FILE_FORMAT_OPENSSH) != SSH_OK) {
        ssh_key_free(generated);
        return fail(QStringLiteral("exporting a generated key failed"),
                    QCoreApplication::translate("core::KeyFile", "The key cannot be generated."));
    }
    Result<Key> result = describe(generated, name);
    ssh_key_free(generated);
    if (result) {
        result->privateKey = QString::fromUtf8(tidy(text));
        result->passphrase = passphrase;
    }
    ssh_string_free_char(text);
    return result;
}

Result<QList<Key>> readSecurityKeyKeys(const QString &device, const QString &pin)
{
    ssh_pki_ctx context = ssh_pki_ctx_new();
    if (context == nullptr) {
        return fail(QStringLiteral("creating a key context failed"),
                    QCoreApplication::translate("core::KeyFile",
                                                "The keys on the security key cannot be read."));
    }
    if (!device.isEmpty()) {
        ssh_pki_ctx_sk_callbacks_option_set(context, SSH_SK_OPTION_NAME_DEVICE_PATH,
                                            device.toUtf8().constData(), true);
    }
    QByteArray pinBytes = pin.toUtf8();
    ssh_pki_ctx_set_sk_pin_callback(context, givePin, &pinBytes);
    ssh_key *found = nullptr;
    size_t count = 0;
    const int rc = ssh_sk_resident_keys_load(context, &found, &count);
    ssh_pki_ctx_free(context);
    pinBytes.fill('\0');
    if (rc != SSH_OK) {
        const char *reason = QT_TRANSLATE_NOOP(
            "core::KeyFile", "The keys on the security key cannot be read. Check the PIN.");
        if (rc == SSH_SK_ERR_PIN_REQUIRED) {
            reason = QT_TRANSLATE_NOOP("core::KeyFile", "The PIN is missing or wrong.");
        } else if (rc == SSH_SK_ERR_DEVICE_NOT_FOUND) {
            reason = QT_TRANSLATE_NOOP("core::KeyFile", "No security key was found.");
        }
        return fail(QStringLiteral("reading the keys of a security key failed: %1").arg(rc),
                    QCoreApplication::translate("core::KeyFile", reason));
    }
    QList<Key> keys;
    QString problem;
    for (size_t i = 0; i < count; ++i) {
        ssh_key key = found[i];
        char *text = nullptr;
        if (problem.isEmpty() &&
            ssh_pki_export_privkey_base64_format(key, nullptr, nullptr, nullptr, &text,
                                                 SSH_FILE_FORMAT_OPENSSH) == SSH_OK) {
            if (Result<Key> described = describe(key, QString()); described) {
                // The application is the last field of a security key's public key blob.
                WireReader reader(lineBlob(described->publicKey));
                QByteArray application;
                while (const std::optional<QByteArray> field = reader.string()) {
                    application = *field;
                }
                described->name = QString::fromUtf8(application);
                described->privateKey = QString::fromUtf8(tidy(text));
                described->passphrase = QString();
                keys.append(*described);
            } else {
                problem = described.error().detail;
            }
        } else if (problem.isEmpty()) {
            problem = QStringLiteral("exporting a key of a security key failed");
        }
        ssh_string_free_char(text);
        ssh_key_free(key);
    }
    // NOLINTNEXTLINE(cppcoreguidelines-no-malloc): libssh allocates the array with malloc.
    std::free(static_cast<void *>(found));
    if (!problem.isEmpty()) {
        return fail(problem, QCoreApplication::translate(
                                 "core::KeyFile", "The keys on the security key cannot be read."));
    }
    return keys;
}

QString fingerprint(const QString &publicKey)
{
    const QByteArray blob = lineBlob(publicKey);
    return blob.isEmpty() ? QString() : blobFingerprint(blob);
}

std::optional<Certificate> readCertificate(const QString &text)
{
    WireReader reader(lineBlob(text));
    Certificate result;
    const std::optional<QByteArray> type = reader.string();
    if (!type) {
        return std::nullopt;
    }
    const int keyFields = certificateKeyFields(*type);
    // The nonce, then the fields of the certified public key.
    if (keyFields < 0 || !reader.string()) {
        return std::nullopt;
    }
    for (int i = 0; i < keyFields; ++i) {
        if (!reader.string()) {
            return std::nullopt;
        }
    }
    const std::optional<quint64> serial = reader.uint64();
    const std::optional<quint32> kind = reader.uint32();
    const std::optional<QByteArray> keyId = reader.string();
    const std::optional<QByteArray> principals = reader.string();
    const std::optional<quint64> validAfter = reader.uint64();
    const std::optional<quint64> validBefore = reader.uint64();
    // Critical options, extensions and the reserved field come before the signer's key.
    const bool skipped = reader.string() && reader.string() && reader.string();
    const std::optional<QByteArray> signer = skipped ? reader.string() : std::nullopt;
    if (!serial || !kind || !keyId || !principals || !validAfter || !validBefore || !signer) {
        return std::nullopt;
    }
    result.type = QString::fromLatin1(*type);
    result.keyId = QString::fromUtf8(*keyId);
    WireReader names(*principals);
    while (const std::optional<QByteArray> name = names.string()) {
        result.principals.append(QString::fromUtf8(*name));
    }
    result.validAfter = certificateTime(*validAfter, false);
    result.validBefore = certificateTime(*validBefore, true);
    result.signer = blobFingerprint(*signer);
    return result;
}

} // namespace core
