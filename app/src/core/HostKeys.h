#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

namespace core {

/// A server key the person trusted for an address and port.
struct HostKey
{
    QString id{};
    /// The address as connected to, in lower case (see hostKeyAddress()).
    QString address{};
    int port = 22;
    /// The key type, such as `ssh-ed25519` or `ecdsa-sha2-nistp256`.
    QString type{};
    /// The public key, base64 as in a public key line.
    QString key{};
    /// When it was trusted, in milliseconds since the epoch.
    qint64 added = 0;
    /// The protected item whose contents hold it; empty when it is stored plain. Filled in by the
    /// library, not stored.
    QString protection{};
};

/// How a server's key compares with the trusted keys of its address and port.
enum class HostKeyCheck {
    /// The key is trusted.
    Known,
    /// No key is trusted for the address and port yet.
    New,
    /// Other keys are trusted for the address and port: the server's key changed, or someone may
    /// be intercepting the connection.
    Changed,
};

/// Returns the form of an address host keys are stored under: trimmed and in lower case.
QString hostKeyAddress(const QString &address);

/// Returns where a key belongs as OpenSSH writes it: the address, or `[address]:port` for a port
/// other than 22.
QString hostKeyPlace(const HostKey &key);

/// Returns the SHA256 fingerprint of a key as OpenSSH shows it, such as `SHA256:…`; empty when
/// its key is no valid base64 blob.
QString hostKeyFingerprint(const HostKey &key);

/// Compares a server's key with the trusted keys of its address and port.
///
/// @param known The keys trusted for the server's address and port.
/// @param server The server's key; its type and key are compared.
HostKeyCheck checkHostKey(const QList<HostKey> &known, const HostKey &server);

/// Returns the host key algorithms of trusted keys, for the key exchange to prefer them, such as
/// `ssh-ed25519,rsa-sha2-512,rsa-sha2-256`; empty for no keys. Without it a server with several
/// keys could show another type than the trusted one, which would look like a changed key.
QString preferredHostKeyAlgorithms(const QList<HostKey> &known);

/// Returns a key as the JSON object of its sealed record; the protection is left out.
QJsonObject hostKeyToJson(const HostKey &key);

/// Reads a key from its sealed record.
HostKey hostKeyFromJson(const QJsonObject &o);

} // namespace core
