#include "core/Keyring.h"

#include <QFileInfo>

// libsecret's GLib headers use the word "signals", which Qt reserves without QT_NO_KEYWORDS.
#include <libsecret/secret.h>

namespace core::keyring {

namespace {

/// The schema of Termnix's keyring entries.
const SecretSchema *schema()
{
    static const SecretSchema s = {
        "io.github.nir0k.Termnix.LibraryKey",
        SECRET_SCHEMA_NONE,
        {{"library", SECRET_SCHEMA_ATTRIBUTE_STRING}, {nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING}},
        0,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr};
    return &s;
}

/// Returns the value of the `library` attribute of a library's entry: the library file's
/// absolute path, so that every library has an entry of its own.
QByteArray entry(const QString &library)
{
    return QFileInfo(library).absoluteFilePath().toUtf8();
}

/// Takes the message of a GLib error and frees it.
QString takeError(GError *error)
{
    if (!error) {
        return {};
    }
    QString message = QString::fromUtf8(error->message);
    g_error_free(error);
    return message;
}

} // namespace

bool storeLibraryKey(const QString &library, const QByteArray &key, QString *error)
{
    GError *gerror = nullptr;
    // The key is stored as Base64 text: the simple password API takes strings.
    const QByteArray text = key.toBase64();
    const gboolean ok = secret_password_store_sync(
        schema(), SECRET_COLLECTION_DEFAULT, "Termnix library key", text.constData(), nullptr,
        &gerror, "library", entry(library).constData(), nullptr);
    const QString message = takeError(gerror);
    if (!ok) {
        if (error) {
            *error = message;
        }
        return false;
    }
    return true;
}

std::optional<QByteArray> libraryKey(const QString &library, QString *error)
{
    GError *gerror = nullptr;
    gchar *text = secret_password_lookup_sync(schema(), nullptr, &gerror, "library",
                                              entry(library).constData(), nullptr);
    const QString message = takeError(gerror);
    if (error) {
        *error = message;
    }
    if (!text) {
        return std::nullopt;
    }
    QByteArray key = QByteArray::fromBase64(QByteArray(text));
    secret_password_free(text);
    return key;
}

bool removeLibraryKey(const QString &library)
{
    GError *gerror = nullptr;
    secret_password_clear_sync(schema(), nullptr, &gerror, "library", entry(library).constData(),
                               nullptr);
    return takeError(gerror).isEmpty();
}

} // namespace core::keyring
