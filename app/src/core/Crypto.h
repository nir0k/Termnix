#pragma once

#include <QByteArray>
#include <QString>

#include <optional>

namespace core::crypto {

/// The size of a key, in bytes (AES-256).
inline constexpr int KeySize = 32;

/// The cost of Argon2id; the defaults follow RFC 9106's second recommended option.
struct Argon2Params
{
    quint32 iterations = 3;
    quint32 memoryKiB = 64 * 1024;
    quint32 lanes = 4;
};

/// Returns cryptographically random bytes.
///
/// @param size The number of bytes.
/// @return The bytes; empty when the system has no randomness, which is logged.
QByteArray randomBytes(int size);

/// Overwrites a secret in memory and empties it. Other copies of the same value that share its
/// memory keep it: it is overwritten as the last of them is wiped.
void wipe(QByteArray &secret);
void wipe(QString &secret);

/// Derives a key from a password with Argon2id.
///
/// @param password The password as UTF-8.
/// @param salt A random salt of at least 16 bytes, stored next to what the key protects.
/// @param params The cost.
/// @return A KeySize-byte key, or no value when OpenSSL fails (logged).
std::optional<QByteArray> deriveKey(QByteArrayView password, QByteArrayView salt,
                                    const Argon2Params &params = {});

/// Encrypts with AES-256-GCM under a random 96-bit nonce.
///
/// @param key A KeySize-byte key.
/// @param plaintext The data.
/// @param aad Data bound to the ciphertext without being encrypted, such as a record's id.
/// @return nonce (12 bytes) | ciphertext | tag (16 bytes), or no value on failure (logged).
std::optional<QByteArray> seal(QByteArrayView key, QByteArrayView plaintext,
                               QByteArrayView aad = {});

/// Decrypts what seal() produced.
///
/// @param key The key used to seal.
/// @param sealed The sealed bytes.
/// @param aad The same additional data as when sealing.
/// @return The plaintext, or no value when the key, the data or the additional data is wrong.
std::optional<QByteArray> open(QByteArrayView key, QByteArrayView sealed, QByteArrayView aad = {});

} // namespace core::crypto
