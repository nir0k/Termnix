#pragma once

#include <QByteArray>
#include <QString>

#include <optional>

namespace core::keyring {

/// Each library has an entry of its own, named by the absolute path of its file.

/// Stores a library's key in the system keyring: the Secret Service of the desktop, or the
/// Secret portal inside Flatpak, which libsecret picks by itself.
///
/// @param library The library file.
/// @param key The key's bytes.
/// @param[out] error Why storing failed, in English for the log.
/// @return Whether the key was stored.
bool storeLibraryKey(const QString &library, const QByteArray &key, QString *error = nullptr);

/// Reads a library's key from the system keyring.
///
/// @param library The library file.
/// @param[out] error Why reading failed, in English for the log; empty when there is no key.
/// @return The key, or no value when none is stored or the keyring cannot be reached.
std::optional<QByteArray> libraryKey(const QString &library, QString *error = nullptr);

/// Removes a library's key from the system keyring, as when the app lock is turned on.
///
/// @param library The library file.
/// @return Whether the key is gone (also true when there was none).
bool removeLibraryKey(const QString &library);

} // namespace core::keyring
