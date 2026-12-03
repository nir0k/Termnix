#include "core/LibraryRecords.h"

namespace core::records {

/// Returns a collection as the JSON object of its sealed record.
QJsonObject collectionJson(const Collection &c)
{
    return {{QStringLiteral("id"), c.id},
            {QStringLiteral("parentId"), c.parentId},
            {QStringLiteral("name"), c.name},
            {QStringLiteral("description"), c.description},
            {QStringLiteral("color"), c.color},
            {QStringLiteral("icon"), c.icon},
            {QStringLiteral("position"), c.position},
            {QStringLiteral("expanded"), c.expanded},
            {QStringLiteral("defaultIdentity"), c.defaultIdentityId},
            {QStringLiteral("defaultJumpHost"), c.defaultJumpHostId},
            {QStringLiteral("scheme"), c.scheme}};
}

/// Reads a collection from its sealed record.
Collection collectionFrom(const QJsonObject &o)
{
    return {.id = o.value(u"id").toString(),
            .parentId = o.value(u"parentId").toString(),
            .name = o.value(u"name").toString(),
            .description = o.value(u"description").toString(),
            .color = o.value(u"color").toString(),
            .icon = o.value(u"icon").toString(),
            .position = o.value(u"position").toInt(),
            .expanded = o.value(u"expanded").toBool(true),
            .defaultIdentityId = o.value(u"defaultIdentity").toString(),
            .defaultJumpHostId = o.value(u"defaultJumpHost").toString(),
            .scheme = o.value(u"scheme").toString(),
            .protection = QString()};
}

/// Returns a host with its own password as the JSON object of its sealed record.
QJsonObject hostJson(const Host &h, const QString &password)
{
    const Credentials &c = h.credentials;
    return {{QStringLiteral("id"), h.id},
            {QStringLiteral("collectionId"), h.collectionId},
            {QStringLiteral("name"), h.name},
            {QStringLiteral("description"), h.description},
            {QStringLiteral("color"), h.color},
            {QStringLiteral("icon"), h.icon},
            {QStringLiteral("favorite"), h.favorite},
            {QStringLiteral("position"), h.position},
            {QStringLiteral("protocol"), protocolKey(h.protocol)},
            {QStringLiteral("address"), h.address},
            {QStringLiteral("port"), h.port},
            {QStringLiteral("identityId"), h.identityId},
            {QStringLiteral("user"), c.user},
            {QStringLiteral("method"), authMethodKey(c.method)},
            {QStringLiteral("password"), password},
            {QStringLiteral("keyId"), c.keyId},
            {QStringLiteral("certificate"), c.certificate},
            {QStringLiteral("useAgent"), c.useAgent},
            {QStringLiteral("jumpHost"), h.jumpHostId},
            {QStringLiteral("keepAlive"), h.keepAlive},
            {QStringLiteral("startupCommand"), h.startupCommand},
            {QStringLiteral("encoding"), h.encoding},
            {QStringLiteral("scheme"), h.scheme},
            {QStringLiteral("forwards"), forwardsToJson(h.forwards)},
            {QStringLiteral("serial"), serialToJson(h.serial)},
            {QStringLiteral("lastConnected"), h.lastConnected}};
}

/// Reads a host from its sealed record; its password goes to @p password.
Host hostFrom(const QJsonObject &o, QString *password)
{
    Host h;
    h.id = o.value(u"id").toString();
    h.collectionId = o.value(u"collectionId").toString();
    h.name = o.value(u"name").toString();
    h.description = o.value(u"description").toString();
    h.color = o.value(u"color").toString();
    h.icon = o.value(u"icon").toString();
    h.favorite = o.value(u"favorite").toBool();
    h.position = o.value(u"position").toInt();
    h.protocol = protocolFromKey(o.value(u"protocol").toString());
    h.address = o.value(u"address").toString();
    h.port = o.value(u"port").toInt();
    h.identityId = o.value(u"identityId").toString();
    h.credentials.user = o.value(u"user").toString();
    h.credentials.method = authMethodFromKey(o.value(u"method").toString());
    h.credentials.keyId = o.value(u"keyId").toString();
    h.credentials.certificate = o.value(u"certificate").toString();
    h.credentials.useAgent = o.value(u"useAgent").toBool(true);
    h.jumpHostId = o.value(u"jumpHost").toString();
    h.keepAlive = o.value(u"keepAlive").toInt(DefaultKeepAlive);
    h.startupCommand = o.value(u"startupCommand").toString();
    h.encoding = o.value(u"encoding").toString(h.encoding);
    h.scheme = o.value(u"scheme").toString();
    h.forwards = forwardsFromJson(o.value(u"forwards").toString());
    h.serial = serialFromJson(o.value(u"serial").toString());
    h.lastConnected = o.value(u"lastConnected").toInteger();
    *password = o.value(u"password").toString();
    return h;
}

/// Gives @p host the fields that show from @p shell: its name, icon, colours, description, place
/// and favourite mark, which a protected host keeps plain.
void takeVisible(Host &host, const Host &shell)
{
    host.collectionId = shell.collectionId;
    host.name = shell.name;
    host.description = shell.description;
    host.color = shell.color;
    host.icon = shell.icon;
    host.scheme = shell.scheme;
    host.favorite = shell.favorite;
    host.position = shell.position;
    host.lastConnected = shell.lastConnected;
}

/// Returns what shows of a protected host while it is locked: its name, icon, colours,
/// description and place; nothing of its connection.
Host shellOf(const Host &h)
{
    Host shell;
    shell.id = h.id;
    shell.collectionId = h.collectionId;
    shell.name = h.name;
    shell.description = h.description;
    shell.color = h.color;
    shell.icon = h.icon;
    shell.scheme = h.scheme;
    shell.favorite = h.favorite;
    shell.position = h.position;
    shell.lastConnected = h.lastConnected;
    shell.port = 0;
    return shell;
}

} // namespace core::records
