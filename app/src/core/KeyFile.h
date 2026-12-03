#pragma once

#include "core/Error.h"
#include "core/Model.h"

#include <QDateTime>
#include <QList>
#include <QStringList>

#include <cstddef>

namespace core {

/// Reads a private key for the keychain from its text: its type, its public key and its text.
/// Keys on security keys (`sk-ssh-ed25519`) are read the same way; their text holds only a handle.
///
/// @param text The private key in OpenSSH or PEM format, as in a key file or pasted; surrounding
///             white space and Windows line ends are tidied.
/// @param name The name of the key in the keychain.
/// @param passphrase The key's passphrase; empty for none.
/// @return The key; or an error, with `needsPassphrase` set in the detail when the key is
///         encrypted and the passphrase is missing or wrong.
Result<Key> readKey(QByteArrayView text, const QString &name, const QString &passphrase);

/// Returns whether a private key's text is encrypted with a passphrase: an OpenSSH key whose
/// cipher is not `none`, or an encrypted PEM key. Text that is no key is not encrypted.
bool isEncryptedKey(QByteArrayView text);

/// A libssh passphrase callback (`ssh_auth_callback`) that refuses. libssh gets it when a key
/// is read without a passphrase: otherwise OpenSSL asks for the passphrase of an encrypted PEM key
/// on the terminal and blocks.
///
/// @return Always SSH_ERROR (-1); nothing is written to the buffer.
int refusePassphrasePrompt(const char *prompt, char *buffer, size_t length, int echo, int verify,
                           void *userdata);

/// Returns whether a failed readKey() was refused for a missing or wrong passphrase.
bool needsPassphrase(const Error &error);

/// The kinds of key the keychain generates.
enum class KeyKind { Ed25519, Rsa4096 };

/// Generates a key pair for the keychain. RSA takes a moment; call it off the interface thread.
///
/// @param kind The kind of key.
/// @param name The name of the key in the keychain.
/// @param passphrase The passphrase that encrypts the private key text; empty for none.
/// @return The key with its private key in OpenSSH format and its passphrase, not yet saved; or
///         an error when libssh cannot generate or export it.
Result<Key> generateKey(KeyKind kind, const QString &name, const QString &passphrase);

/// Reads the SSH keys stored on a security key (resident keys, created with
/// `ssh-keygen -O resident`). Blocks while it talks to the key, and until a touch when several
/// keys are plugged in and @p device is empty; call it off the interface thread.
///
/// @param device The device path of the security key, such as `/dev/hidraw4`; empty lets libssh
///        choose.
/// @param pin The security key's PIN; reading the stored keys needs it.
/// @return The keys, each holding only the handle of its private key and named after its
///         application (such as `ssh:` or `ssh:github`); or an error when the key cannot be
///         read, its PIN is wrong or missing.
Result<QList<Key>> readSecurityKeyKeys(const QString &device, const QString &pin);

/// Returns the SHA256 fingerprint of a public key line ("type base64 [comment]") as OpenSSH
/// shows it, such as `SHA256:…`; empty when the line is no public key.
QString fingerprint(const QString &publicKey);

/// What an OpenSSH certificate says about itself.
struct Certificate
{
    /// The certificate type, such as `ssh-ed25519-cert-v01@openssh.com`.
    QString type{};
    /// The key id the signer gave it.
    QString keyId{};
    /// The users (or hosts) it is valid for; empty for any.
    QStringList principals;
    /// The start and end of its validity in UTC; an invalid time for no limit.
    QDateTime validAfter{};
    QDateTime validBefore{};
    /// The SHA256 fingerprint of the certificate authority's key that signed it.
    QString signer{};
};

/// Reads an OpenSSH certificate (`*-cert.pub` text: "type base64 [comment]").
///
/// @return Its contents, or no value when the text is no certificate Termnix can read.
std::optional<Certificate> readCertificate(const QString &text);

} // namespace core
