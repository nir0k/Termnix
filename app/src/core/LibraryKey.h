#pragma once

#include "core/Error.h"

#include <QByteArray>

namespace core {

/// Returns the key of the library while the app lock is off: the key kept in the system keyring, or
/// a new one stored there for a new library.
///
/// @param path The library file.
/// @param newLibrary Whether the library has no key yet (Library::isNew()); any other must find its
///        key.
/// @return The key, or an error when the keyring cannot be reached (see keyringUnavailable()) or
///         has lost the key of an existing library.
Result<QByteArray> libraryKey(const QString &path, bool newLibrary);

/// Returns whether libraryKey() failed because no system keyring can be reached, so that the app
/// lock can be offered instead.
bool keyringUnavailable(const Error &error);

} // namespace core
