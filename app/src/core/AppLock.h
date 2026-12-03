#pragma once

#include "core/Crypto.h"
#include "core/Error.h"

#include <QByteArray>
#include <QList>
#include <QString>

#include <optional>

/// The app lock's keys: how the library key is kept while the lock is on, so that only the master
/// password, or a registered security key, or both, open it.
///
/// The library key K is wrapped (AES-256-GCM) by the key derived from the master password with
/// Argon2id: W = seal(password key, K). Each security key holds a random key R of its own, wrapped
/// by the 32-byte secret only that security key produces (FIDO2 hmac-secret). Its slot holds K
/// under R when either the password or a key opens the library, and W under R when both are
/// needed; W itself is then stored nowhere in the open. Copies of W and of every R are also kept
/// under K, so that the unlocked app can change the mode, the password or add a key without
/// asking for every security key again.
namespace core::applock {

/// What opens the library.
enum class Mode {
    /// The master password, or any registered security key.
    Either,
    /// The master password and a registered security key together.
    Both,
};

/// A security key registered to unlock the library.
struct SecurityKey
{
    QString id{};
    QString name{};
    /// When it was added and last used, in milliseconds since the epoch; 0 for never used.
    qint64 added = 0;
    qint64 lastUsed = 0;
    /// Whether the key's PIN is asked on every unlock; its secret then differs from the one
    /// without the PIN, so the choice is fixed when the key is added.
    bool pin = true;
    /// The FIDO2 credential and the salt its hmac-secret is computed over.
    QByteArray credentialId{};
    QByteArray hmacSalt{};
    /// R sealed with the key's secret.
    QByteArray sealedKey{};
    /// R sealed with the library key.
    QByteArray escrow{};
    /// K (Either) or W (Both) sealed with R.
    QByteArray slot{};
};

/// The app lock's stored state; none of it opens the library on its own.
struct Lock
{
    Mode mode = Mode::Either;
    /// The salt and cost of the master password's key.
    QByteArray salt{};
    crypto::Argon2Params params{};
    /// W, kept only while the password alone opens the library (Either).
    QByteArray password{};
    /// W sealed with the library key.
    QByteArray escrow{};
    QList<SecurityKey> keys;
};

/// The shortest master password accepted.
inline constexpr int MinPasswordLength = 8;

/// Writes the lock as the JSON text kept in the library.
QByteArray toJson(const Lock &lock);

/// Reads the lock from the library's JSON text.
///
/// @return The lock, or no value when the text is not a lock Termnix can read.
std::optional<Lock> fromJson(QByteArrayView json);

/// Creates the lock of a library: the master password alone opens it, no security key yet.
/// Derives the password's key with Argon2id, which takes a moment; call it off the interface
/// thread.
///
/// @param libraryKey The library key.
/// @param password The master password, at least MinPasswordLength characters.
/// @param params The cost of Argon2id; the defaults outside tests.
/// @return The lock, or an error when the password is too short or the cryptography fails.
Result<Lock> create(const QByteArray &libraryKey, const QString &password,
                    const crypto::Argon2Params &params = {});

/// Opens the library key with the master password, when the password alone opens it.
/// Takes a moment (Argon2id).
///
/// @return The library key, or an error when the password is wrong or a security key is needed
///         as well.
Result<QByteArray> unlockWithPassword(const Lock &lock, const QString &password);

/// Opens the library key with a security key's secret and, when both are needed, the master
/// password.
///
/// @param lock The lock.
/// @param keyId The registered security key that produced the secret.
/// @param secret The secret the key produced (hmac-secret over its salt).
/// @param password The master password when the mode is Both; ignored otherwise.
/// @return The library key, or an error when the secret or the password is wrong.
Result<QByteArray> unlockWithKey(const Lock &lock, const QString &keyId, const QByteArray &secret,
                                 const QString &password);

/// Tells whether a password is the master password, as when turning the lock off or changing the
/// password. Takes a moment (Argon2id).
bool checkPassword(const Lock &lock, const QByteArray &libraryKey, const QString &password);

/// Replaces the master password; the security keys keep working without being touched.
/// Takes a moment (Argon2id).
///
/// @return Nothing, or an error when the new password is too short or the lock is damaged.
Result<void> changePassword(Lock &lock, const QByteArray &libraryKey, const QString &password);

/// Registers a security key.
///
/// @param lock The lock.
/// @param libraryKey The library key.
/// @param key The key's name, PIN choice, credential and salt; its id, dates and sealed parts are
///        filled in.
/// @param secret The secret the key produced for the salt.
/// @return The id of the key, or an error when the lock is damaged.
Result<QString> addKey(Lock &lock, const QByteArray &libraryKey, SecurityKey key,
                       const QByteArray &secret);

/// Removes a security key. Without keys left, the master password alone opens the library.
///
/// @return Nothing, or an error when the lock is damaged.
Result<void> removeKey(Lock &lock, const QByteArray &libraryKey, const QString &keyId);

/// Chooses what opens the library. Both needs at least one security key.
///
/// @return Nothing, or an error when Both is asked without keys or the lock is damaged.
Result<void> setMode(Lock &lock, const QByteArray &libraryKey, Mode mode);

} // namespace core::applock
