#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include <expected>
#include <optional>

namespace core::securitykey {

/// A FIDO2 security key plugged in.
struct Device
{
    /// The device path to open, such as `/dev/hidraw4`.
    QString path;
    /// The product name the key reports, such as `YubiKey OTP+FIDO+CCID`.
    QString product;
    /// Whether a PIN is set on the key.
    bool hasPin = false;
};

/// What registering a key yields; stored with the library, it is not secret by itself.
struct Registration
{
    /// The credential the key created for Termnix.
    QByteArray credentialId;
    /// The random salt the key's hmac-secret is computed over.
    QByteArray salt;
};

/// Why an operation on a security key failed.
enum class Problem {
    /// Anything else; the detail says what.
    Other,
    /// The PIN is wrong.
    WrongPin,
    /// The key needs its PIN and none was given.
    PinNeeded,
    /// A PIN was asked for, but the key has none set.
    NoPin,
    /// Too many wrong PINs: the key must be unplugged, or is blocked.
    PinBlocked,
    /// The key was not touched in time.
    NoTouch,
    /// The key does not hold the credential.
    NotThisKey,
};

/// A failed operation: its kind and, in English for the log, what libfido2 said.
struct Failure
{
    Problem problem = Problem::Other;
    QString detail;
};

/// Returns what a problem means for the person, translated.
QString problemText(Problem problem);

/// Lists the FIDO2 keys plugged in.
QList<Device> devices();

/// Registers a key: creates a credential with the hmac-secret extension. Blocks until the key is
/// touched; call it off the interface thread.
///
/// @param path The device path.
/// @param pin The key's PIN, or empty when the key has none.
/// @return The registration, or why it failed.
std::expected<Registration, Failure> registerKey(const QString &path, const QString &pin);

/// Computes the key's secret for a registration: 32 bytes that only this key can produce, from
/// which the key that unlocks the library is derived. Blocks until the key is touched.
///
/// @param path The device path.
/// @param registration The registration made by registerKey().
/// @param pin The key's PIN, or empty to compute the secret without it; the two secrets differ.
/// @return The secret, or why it failed.
std::expected<QByteArray, Failure> secret(const QString &path, const Registration &registration,
                                          const QString &pin);

/// Tells whether a plugged in key holds a credential, without a touch or the PIN.
///
/// @param path The device path.
/// @param credentialId The credential.
bool holds(const QString &path, const QByteArray &credentialId);

/// A credential found on a plugged in key.
struct Located
{
    /// The device path of the key.
    QString path;
    /// The index of the credential in the list asked for.
    qsizetype index = -1;
};

/// Finds which of some credentials a plugged in key holds, without a touch or the PIN.
/// Talks to every key plugged in; call it off the interface thread.
///
/// @param credentialIds The credentials, in the order of preference.
/// @return The key and the credential found, or no value when no key plugged in holds one.
std::optional<Located> locate(const QList<QByteArray> &credentialIds);

} // namespace core::securitykey
