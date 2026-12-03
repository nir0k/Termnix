#pragma once

// Bytes in JSON, as the app lock and the protections store them; not part of the module's
// interface.

#include <QByteArray>
#include <QJsonObject>

namespace core {

/// Returns the bytes of a base64 field of a JSON object.
inline QByteArray bytesOf(const QJsonObject &o, QStringView name)
{
    return QByteArray::fromBase64(o.value(name).toString().toLatin1());
}

/// Returns bytes as a base64 JSON value.
inline QJsonValue base64(const QByteArray &bytes)
{
    return QString::fromLatin1(bytes.toBase64());
}

} // namespace core
