#include "core/HostKeys.h"

#include "core/KeyFile.h"

#include <QStringList>

#include <algorithm>

namespace core {

QString hostKeyAddress(const QString &address)
{
    return address.trimmed().toLower();
}

QString hostKeyPlace(const HostKey &key)
{
    return key.port == 22 ? key.address : QStringLiteral("[%1]:%2").arg(key.address).arg(key.port);
}

QString hostKeyFingerprint(const HostKey &key)
{
    return fingerprint(key.type + u' ' + key.key);
}

HostKeyCheck checkHostKey(const QList<HostKey> &known, const HostKey &server)
{
    if (known.isEmpty()) {
        return HostKeyCheck::New;
    }
    const bool trusted = std::ranges::any_of(
        known, [&](const HostKey &k) { return k.type == server.type && k.key == server.key; });
    return trusted ? HostKeyCheck::Known : HostKeyCheck::Changed;
}

QString preferredHostKeyAlgorithms(const QList<HostKey> &known)
{
    QStringList algorithms;
    for (const HostKey &k : known) {
        // An RSA key signs with SHA-2 in the key exchange; the SHA-1 `ssh-rsa` is not offered.
        const QStringList names = k.type == u"ssh-rsa" ? QStringList{QStringLiteral("rsa-sha2-512"),
                                                                     QStringLiteral("rsa-sha2-256")}
                                                       : QStringList{k.type};
        for (const QString &name : names) {
            if (!algorithms.contains(name)) {
                algorithms.append(name);
            }
        }
    }
    return algorithms.join(u',');
}

QJsonObject hostKeyToJson(const HostKey &key)
{
    return {{QStringLiteral("id"), key.id},     {QStringLiteral("address"), key.address},
            {QStringLiteral("port"), key.port}, {QStringLiteral("type"), key.type},
            {QStringLiteral("key"), key.key},   {QStringLiteral("added"), key.added}};
}

HostKey hostKeyFromJson(const QJsonObject &o)
{
    return {.id = o.value(u"id").toString(),
            .address = o.value(u"address").toString(),
            .port = o.value(u"port").toInt(22),
            .type = o.value(u"type").toString(),
            .key = o.value(u"key").toString(),
            .added = o.value(u"added").toInteger(),
            .protection = QString()};
}

} // namespace core
