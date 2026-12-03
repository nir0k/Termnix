#include "core/LibraryKey.h"

#include "core/Crypto.h"
#include "core/Keyring.h"

#include <QCoreApplication>

namespace core {

namespace {

/// The detail prefix of the error of an unreachable keyring.
constexpr QLatin1StringView Unreachable("the system keyring cannot be reached: ");

} // namespace

Result<QByteArray> libraryKey(const QString &path, bool newLibrary)
{
    QString error;
    if (const std::optional<QByteArray> stored = keyring::libraryKey(path, &error);
        stored && stored->size() == crypto::KeySize) {
        return *stored;
    }
    if (!error.isEmpty()) {
        return fail(QString(Unreachable) + error,
                    QCoreApplication::translate(
                        "core::LibraryKey",
                        "The system keyring cannot be reached, so the library cannot be opened."));
    }
    if (!newLibrary) {
        return fail(
            QStringLiteral("the keyring has no key for the existing library"),
            QCoreApplication::translate(
                "core::LibraryKey", "The key of the library is missing from the system keyring."));
    }
    QByteArray key = crypto::randomBytes(crypto::KeySize);
    if (key.isEmpty() || !keyring::storeLibraryKey(path, key, &error)) {
        return fail(
            QString(Unreachable) + error,
            QCoreApplication::translate("core::LibraryKey",
                                        "The library key cannot be stored in the system keyring."));
    }
    qInfo("A new library key was stored in the system keyring");
    return key;
}

bool keyringUnavailable(const Error &error)
{
    return error.detail.startsWith(Unreachable);
}

} // namespace core
