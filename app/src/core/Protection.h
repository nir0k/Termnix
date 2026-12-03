#pragma once

#include "core/Crypto.h"
#include "core/Error.h"

#include <QByteArray>
#include <QList>
#include <QString>

#include <optional>
#include <utility>

/// The keys of a protected collection or host.
///
/// The item has a random key of its own that encrypts its contents. That key is sealed
/// (AES-256-GCM) by the key derived from the item's password with Argon2id, and, for every
/// security key added to the item, by the secret only that security key produces for the item's
/// salt (FIDO2 hmac-secret). The library key opens none of it, so the master password cannot
/// reset an item's password, and items are protected with the app lock off as well.
namespace core::protection {

/// A security key that also unlocks the item; its credential is the item's own.
struct KeySlot
{
    QString id{};
    /// The name shown, such as the key's product name.
    QString name{};
    /// When it was added, in milliseconds since the epoch.
    qint64 added = 0;
    /// Whether the key's PIN is asked; the secret differs without it.
    bool pin = true;
    /// The FIDO2 credential created for the item, and the salt of its hmac-secret.
    QByteArray credentialId{};
    QByteArray hmacSalt{};
    /// The item key sealed with the key's secret.
    QByteArray sealed{};
};

/// The stored protection of an item; none of it opens the item on its own.
struct Protection
{
    /// The id of the protected collection or host.
    QString id{};
    /// The salt and cost of the password's key.
    QByteArray salt{};
    crypto::Argon2Params params{};
    /// The item key sealed with the password's key.
    QByteArray sealed{};
    QList<KeySlot> keys;
};

/// The shortest password accepted for an item.
inline constexpr int MinPasswordLength = 8;

/// Writes a protection as the JSON text kept in the library.
QByteArray toJson(const Protection &protection);

/// Reads a protection from the library's JSON text; no value when it cannot be read.
std::optional<Protection> fromJson(QByteArrayView json);

/// Creates the protection of an item with a new random item key. Takes a moment (Argon2id).
///
/// @param id The id of the collection or host.
/// @param password The item's password, at least MinPasswordLength characters.
/// @param params The cost of Argon2id; the defaults outside tests.
/// @return The protection and the item key, or an error when the password is too short or the
///         cryptography fails.
Result<std::pair<Protection, QByteArray>> create(const QString &id, const QString &password,
                                                 const crypto::Argon2Params &params = {});

/// Opens the item key with the item's password. Takes a moment (Argon2id).
///
/// @return The item key, or an error when the password is wrong.
Result<QByteArray> unlockWithPassword(const Protection &protection, const QString &password);

/// Opens the item key with the secret a security key of the item produced.
///
/// @return The item key, or an error when the secret is wrong.
Result<QByteArray> unlockWithKey(const Protection &protection, const QString &slotId,
                                 const QByteArray &secret);

/// Replaces the item's password; its security keys keep working. Takes a moment (Argon2id).
///
/// @param protection The protection, changed in place on success.
/// @param itemKey The item key.
/// @param password The new password.
/// @return Nothing, or an error when the password is too short or the cryptography fails.
Result<void> changePassword(Protection &protection, const QByteArray &itemKey,
                            const QString &password);

/// Adds a security key that also unlocks the item.
///
/// @param protection The protection, changed in place on success.
/// @param itemKey The item key.
/// @param slot The key's name, PIN choice, credential and salt; its id, date and seal are set.
/// @param secret The secret the key produced for the salt.
/// @return The slot's id, or an error when the cryptography fails.
Result<QString> addKey(Protection &protection, const QByteArray &itemKey, KeySlot slot,
                       const QByteArray &secret);

/// Returns the additional data that binds an item's sealed record to its id.
QByteArray recordAad(const QString &id);

} // namespace core::protection
