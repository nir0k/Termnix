// Termnix exports: what goes into a `.termnix` file, the file's format and its encryption.
// Importing into the library is in LibraryImport.cpp.

#include "core/Exchange.h"

#include "core/Library.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace core {

namespace {

/// What the file says it is, and the format version this Termnix writes and reads.
constexpr QLatin1StringView Format("termnix-export");
constexpr int Version = 1;
/// Bound to the encrypted content, so that it cannot pass for something else.
constexpr QByteArrayView Aad("termnix-export 1");
/// The bounds of Argon2id costs a file may ask for, so that a crafted file cannot exhaust the
/// computer.
constexpr quint32 MaxIterations = 16;
constexpr quint32 MaxMemoryKiB = 1024 * 1024;
constexpr quint32 MaxLanes = 16;

/// Returns the error of a file that is not a readable export.
std::unexpected<Error> notAnExport(const QString &detail)
{
    return fail(detail,
                QCoreApplication::translate("core::Exchange",
                                            "The file is not a Termnix export, or it is damaged."));
}

/// Returns JSON text parsed as a value, for the fields the library stores as JSON text.
QJsonValue parsed(const QString &text)
{
    const QJsonDocument document = QJsonDocument::fromJson(text.toUtf8());
    return document.isArray() ? QJsonValue(document.array()) : QJsonValue(document.object());
}

/// Returns a JSON value as the text the library stores.
QString unparsed(const QJsonValue &value)
{
    const QJsonDocument document =
        value.isArray() ? QJsonDocument(value.toArray()) : QJsonDocument(value.toObject());
    return QString::fromUtf8(document.toJson(QJsonDocument::Compact));
}

/// Adds the secret fields that have a value.
void putSecret(QJsonObject &o, const QString &name, const std::optional<QString> &value)
{
    if (value) {
        o.insert(name, *value);
    }
}

/// Reads a secret field: no value when it is absent.
std::optional<QString> takeSecret(const QJsonObject &o, const QString &name)
{
    return o.contains(name) ? std::optional(o.value(name).toString()) : std::nullopt;
}

/// Returns credentials as JSON fields of @p o.
void putCredentials(QJsonObject &o, const Credentials &c)
{
    o.insert(u"user"_s, c.user);
    o.insert(u"method"_s, authMethodKey(c.method));
    o.insert(u"keyId"_s, c.keyId);
    o.insert(u"certificate"_s, c.certificate);
    o.insert(u"useAgent"_s, c.useAgent);
    putSecret(o, u"password"_s, c.password);
}

/// Reads credentials from the JSON fields of @p o.
Credentials takeCredentials(const QJsonObject &o)
{
    Credentials c;
    c.user = o.value(u"user").toString();
    c.method = authMethodFromKey(o.value(u"method").toString());
    c.keyId = o.value(u"keyId").toString();
    c.certificate = o.value(u"certificate").toString();
    c.useAgent = o.value(u"useAgent").toBool(true);
    c.password = takeSecret(o, u"password"_s);
    return c;
}

/// Returns what the file holds as one JSON object.
QJsonObject toJson(const ExportData &data)
{
    QJsonArray collections;
    for (const Collection &c : data.collections) {
        collections.append(QJsonObject{{u"id"_s, c.id},
                                       {u"parentId"_s, c.parentId},
                                       {u"name"_s, c.name},
                                       {u"description"_s, c.description},
                                       {u"color"_s, c.color},
                                       {u"icon"_s, c.icon},
                                       {u"position"_s, c.position},
                                       {u"defaultIdentity"_s, c.defaultIdentityId},
                                       {u"defaultJumpHost"_s, c.defaultJumpHostId},
                                       {u"scheme"_s, c.scheme}});
    }
    QJsonArray hosts;
    for (const Host &h : data.hosts) {
        QJsonObject o{{u"id"_s, h.id},
                      {u"collectionId"_s, h.collectionId},
                      {u"name"_s, h.name},
                      {u"description"_s, h.description},
                      {u"color"_s, h.color},
                      {u"icon"_s, h.icon},
                      {u"favorite"_s, h.favorite},
                      {u"position"_s, h.position},
                      {u"protocol"_s, protocolKey(h.protocol)},
                      {u"address"_s, h.address},
                      {u"port"_s, h.port},
                      {u"identityId"_s, h.identityId},
                      {u"jumpHost"_s, h.jumpHostId},
                      {u"keepAlive"_s, h.keepAlive},
                      {u"startupCommand"_s, h.startupCommand},
                      {u"encoding"_s, h.encoding},
                      {u"scheme"_s, h.scheme},
                      {u"forwards"_s, parsed(forwardsToJson(h.forwards))},
                      {u"serial"_s, parsed(serialToJson(h.serial))}};
        putCredentials(o, h.credentials);
        hosts.append(o);
    }
    QJsonArray identities;
    for (const Identity &i : data.identities) {
        QJsonObject o{{u"id"_s, i.id}, {u"name"_s, i.name}};
        putCredentials(o, i.credentials);
        identities.append(o);
    }
    QJsonArray keys;
    for (const Key &k : data.keys) {
        QJsonObject o{{u"id"_s, k.id},
                      {u"name"_s, k.name},
                      {u"type"_s, k.type},
                      {u"publicKey"_s, k.publicKey}};
        putSecret(o, u"privateKey"_s, k.privateKey);
        putSecret(o, u"passphrase"_s, k.passphrase);
        keys.append(o);
    }
    QJsonArray hostKeys;
    for (const HostKey &k : data.hostKeys) {
        hostKeys.append(QJsonObject{{u"address"_s, k.address},
                                    {u"port"_s, k.port},
                                    {u"type"_s, k.type},
                                    {u"key"_s, k.key}});
    }
    return {{u"collections"_s, collections},
            {u"hosts"_s, hosts},
            {u"identities"_s, identities},
            {u"keys"_s, keys},
            {u"hostKeys"_s, hostKeys}};
}

/// Tells whether a value is a port number.
bool isPort(const QJsonValue &value)
{
    const int port = value.toInt();
    return port >= 1 && port <= 65535;
}

/// Tells whether the ports of a host and of its forwarding rules are port numbers; a serial host
/// has none.
bool hasPorts(const QJsonObject &host)
{
    const QJsonArray forwards = host.value(u"forwards").toArray();
    const bool serial = protocolFromKey(host.value(u"protocol").toString()) == Protocol::Serial;
    return (serial || isPort(host.value(u"port").toInt(22))) &&
           std::ranges::all_of(forwards, [](const QJsonValue &v) {
               // A dynamic rule has no destination of its own.
               return isPort(v[u"bindPort"]) &&
                      (v[u"type"].toString() == u"dynamic" || isPort(v[u"destPort"]));
           });
}

/// Reads what the file holds from its JSON object; missing fields take their defaults.
///
/// @return What the file holds, or an error when a port in it is none: Termnix writes no such
///         file.
Result<ExportData> fromJson(const QJsonObject &o)
{
    ExportData data;
    for (const QJsonValue v : o.value(u"collections").toArray()) {
        const QJsonObject c = v.toObject();
        data.collections.append({.id = c.value(u"id").toString(),
                                 .parentId = c.value(u"parentId").toString(),
                                 .name = c.value(u"name").toString(),
                                 .description = c.value(u"description").toString(),
                                 .color = c.value(u"color").toString(),
                                 .icon = c.value(u"icon").toString(u"Server"_s),
                                 .position = c.value(u"position").toInt(),
                                 .expanded = true,
                                 .defaultIdentityId = c.value(u"defaultIdentity").toString(),
                                 .defaultJumpHostId = c.value(u"defaultJumpHost").toString(),
                                 .scheme = c.value(u"scheme").toString(),
                                 .protection = QString()});
    }
    for (const QJsonValue v : o.value(u"hosts").toArray()) {
        const QJsonObject j = v.toObject();
        if (!hasPorts(j)) {
            return notAnExport(u"an export holds a host with an unusable port"_s);
        }
        Host h;
        h.id = j.value(u"id").toString();
        h.collectionId = j.value(u"collectionId").toString();
        h.name = j.value(u"name").toString();
        h.description = j.value(u"description").toString();
        h.color = j.value(u"color").toString();
        h.icon = j.value(u"icon").toString(h.icon);
        h.favorite = j.value(u"favorite").toBool();
        h.position = j.value(u"position").toInt();
        h.protocol = protocolFromKey(j.value(u"protocol").toString());
        h.address = j.value(u"address").toString();
        h.port = j.value(u"port").toInt(h.port);
        h.identityId = j.value(u"identityId").toString();
        h.credentials = takeCredentials(j);
        h.jumpHostId = j.value(u"jumpHost").toString();
        h.keepAlive = j.value(u"keepAlive").toInt(DefaultKeepAlive);
        h.startupCommand = j.value(u"startupCommand").toString();
        h.encoding = j.value(u"encoding").toString(h.encoding);
        h.scheme = j.value(u"scheme").toString();
        h.forwards = forwardsFromJson(unparsed(j.value(u"forwards")));
        h.serial = serialFromJson(unparsed(j.value(u"serial")));
        data.hosts.append(h);
    }
    for (const QJsonValue v : o.value(u"identities").toArray()) {
        const QJsonObject j = v.toObject();
        data.identities.append({.id = j.value(u"id").toString(),
                                .name = j.value(u"name").toString(),
                                .credentials = takeCredentials(j)});
    }
    for (const QJsonValue v : o.value(u"keys").toArray()) {
        const QJsonObject j = v.toObject();
        data.keys.append({.id = j.value(u"id").toString(),
                          .name = j.value(u"name").toString(),
                          .type = j.value(u"type").toString(),
                          .publicKey = j.value(u"publicKey").toString(),
                          .privateKey = takeSecret(j, u"privateKey"_s),
                          .passphrase = takeSecret(j, u"passphrase"_s)});
    }
    for (const QJsonValue v : o.value(u"hostKeys").toArray()) {
        const QJsonObject j = v.toObject();
        data.hostKeys.append({.id = QString(),
                              .address = j.value(u"address").toString(),
                              .port = j.value(u"port").toInt(22),
                              .type = j.value(u"type").toString(),
                              .key = j.value(u"key").toString(),
                              .added = 0,
                              .protection = QString()});
    }
    return data;
}

/// Reads the envelope of an export: its JSON object, checked for format and version.
Result<QJsonObject> envelope(const QByteArray &file)
{
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(file, &error);
    QJsonObject o = document.object();
    if (error.error != QJsonParseError::NoError || o.value(u"format").toString() != Format) {
        return notAnExport(u"not a Termnix export"_s);
    }
    if (o.value(u"version").toInt() > Version) {
        return fail(
            u"export version %1 is newer than %2"_s.arg(o.value(u"version").toInt()).arg(Version),
            QCoreApplication::translate("core::Exchange",
                                        "The file was written by a newer version of Termnix."));
    }
    return o;
}

} // namespace

ExportData gatherExport(const Library &library, const ExportScope &scope, ExportNotes *notes)
{
    ExportNotes local;
    ExportNotes &n = notes ? *notes : local;
    n = {};
    // A locked protected item shows only its shell, and its contents are not in the lists.
    const auto locked = [&](const QString &protection) { return !library.isUnlocked(protection); };
    QSet<QString> chosen;
    for (const Collection &c : library.collections()) {
        bool inScope = scope.everything;
        for (QString id = c.id; !inScope && !id.isEmpty();) {
            inScope = scope.collectionIds.contains(id);
            const std::optional<Collection> parent = library.collection(id);
            id = parent ? parent->parentId : QString();
        }
        if (!inScope) {
            continue;
        }
        if (locked(c.protection)) {
            if (c.protection == c.id) {
                n.lockedItems.append(c.id);
            }
            continue;
        }
        chosen.insert(c.id);
    }

    ExportData data;
    QSet<QString> hostIds;
    for (const Host &h : library.hosts()) {
        if (!(h.collectionId.isEmpty() ? scope.everything : chosen.contains(h.collectionId))) {
            continue;
        }
        if (locked(h.protection)) {
            n.lockedItems.append(h.id);
            continue;
        }
        data.hosts.append(h);
        hostIds.insert(h.id);
    }
    // The jump hosts the exported hosts need, with the collections on their way.
    for (qsizetype i = 0; i < data.hosts.size(); ++i) {
        const std::optional<Host> jump = library.host(data.hosts.at(i).jumpHostId);
        if (!jump || hostIds.contains(jump->id) || locked(jump->protection)) {
            continue;
        }
        data.hosts.append(*jump);
        hostIds.insert(jump->id);
        ++n.jumpHosts;
        for (QString id = jump->collectionId; !id.isEmpty() && !chosen.contains(id);) {
            chosen.insert(id);
            const std::optional<Collection> c = library.collection(id);
            id = c ? c->parentId : QString();
        }
    }
    for (const Collection &c : library.collections()) {
        if (chosen.contains(c.id)) {
            data.collections.append(c);
        }
    }

    // The identities the hosts and collections use, and the keys of both.
    QSet<QString> identityIds;
    QSet<QString> keyIds;
    for (Host &h : data.hosts) {
        if (!h.identityId.isEmpty()) {
            identityIds.insert(h.identityId);
        } else if (h.credentials.method != AuthMethod::Password) {
            keyIds.insert(h.credentials.keyId);
        }
        if (scope.credentials) {
            h.credentials.password = library.password(u"host"_s, h.id);
        }
        for (const HostKey &k : library.hostKeysFor(h.address, h.port)) {
            const bool known = std::ranges::any_of(data.hostKeys, [&](const HostKey &other) {
                return other.address == k.address && other.port == k.port && other.key == k.key;
            });
            if (h.protocol == Protocol::Ssh && !known) {
                data.hostKeys.append(k);
            }
        }
    }
    for (const Collection &c : data.collections) {
        identityIds.insert(c.defaultIdentityId);
    }
    for (Identity i : library.identities()) {
        if (!identityIds.contains(i.id)) {
            continue;
        }
        if (i.credentials.method != AuthMethod::Password) {
            keyIds.insert(i.credentials.keyId);
        }
        if (scope.credentials) {
            i.credentials.password = library.password(u"identity"_s, i.id);
        }
        data.identities.append(i);
    }
    for (Key k : library.keys()) {
        if (!keyIds.contains(k.id)) {
            continue;
        }
        if (scope.credentials) {
            k.privateKey = library.privateKey(k.id);
            k.passphrase = library.passphrase(k.id);
        }
        data.keys.append(k);
    }
    return data;
}

Result<QByteArray> writeExport(const ExportData &data, const QString &password,
                               const crypto::Argon2Params &params)
{
    const QByteArray content = QJsonDocument(toJson(data)).toJson(QJsonDocument::Compact);
    QJsonObject file{{u"format"_s, QString(Format)}, {u"version"_s, Version}};
    if (password.isEmpty()) {
        file.insert(u"encrypted"_s, false);
        file.insert(u"data"_s, toJson(data));
        return QJsonDocument(file).toJson(QJsonDocument::Indented);
    }
    const QByteArray salt = crypto::randomBytes(16);
    const std::optional<QByteArray> key =
        salt.isEmpty() ? std::nullopt : crypto::deriveKey(password.toUtf8(), salt, params);
    const std::optional<QByteArray> sealed = key ? crypto::seal(*key, content, Aad) : std::nullopt;
    if (!sealed) {
        return fail(
            u"encrypting an export failed"_s,
            QCoreApplication::translate("core::Exchange", "The export cannot be encrypted."));
    }
    file.insert(u"encrypted"_s, true);
    file.insert(u"kdf"_s, QJsonObject{{u"name"_s, u"argon2id"_s},
                                      {u"salt"_s, QString::fromLatin1(salt.toBase64())},
                                      {u"iterations"_s, static_cast<qint64>(params.iterations)},
                                      {u"memoryKiB"_s, static_cast<qint64>(params.memoryKiB)},
                                      {u"lanes"_s, static_cast<qint64>(params.lanes)}});
    file.insert(u"data"_s, QString::fromLatin1(sealed->toBase64()));
    return QJsonDocument(file).toJson(QJsonDocument::Indented);
}

Result<bool> isEncryptedExport(const QByteArray &file)
{
    const Result<QJsonObject> o = envelope(file);
    if (!o) {
        return std::unexpected(o.error());
    }
    return o->value(u"encrypted").toBool();
}

Result<ExportData> readExport(const QByteArray &file, const QString &password)
{
    const Result<QJsonObject> o = envelope(file);
    if (!o) {
        return std::unexpected(o.error());
    }
    if (!o->value(u"encrypted").toBool()) {
        return fromJson(o->value(u"data").toObject());
    }
    const QJsonObject kdf = o->value(u"kdf").toObject();
    const crypto::Argon2Params params{
        .iterations = static_cast<quint32>(kdf.value(u"iterations").toInteger()),
        .memoryKiB = static_cast<quint32>(kdf.value(u"memoryKiB").toInteger()),
        .lanes = static_cast<quint32>(kdf.value(u"lanes").toInteger())};
    const QByteArray salt = QByteArray::fromBase64(kdf.value(u"salt").toString().toLatin1());
    if (kdf.value(u"name").toString() != u"argon2id" || salt.size() < 16 || params.iterations < 1 ||
        params.iterations > MaxIterations || params.memoryKiB < 8 ||
        params.memoryKiB > MaxMemoryKiB || params.lanes < 1 || params.lanes > MaxLanes) {
        return notAnExport(u"unusable key derivation in an export"_s);
    }
    const std::optional<QByteArray> key = crypto::deriveKey(password.toUtf8(), salt, params);
    const std::optional<QByteArray> content =
        key ? crypto::open(*key, QByteArray::fromBase64(o->value(u"data").toString().toLatin1()),
                           Aad)
            : std::nullopt;
    if (!content) {
        return fail(u"an export did not open"_s,
                    QCoreApplication::translate("core::Exchange",
                                                "The password is wrong, or the file is damaged."));
    }
    return fromJson(QJsonDocument::fromJson(*content).object());
}

Result<void> saveExportFile(const QString &path, const QByteArray &bytes)
{
    // Written beside and moved into place: an older export stays until the new one is complete.
    // Owner only before anything is written: the file may hold credentials.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) ||
        !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
        file.write(bytes) != bytes.size() || !file.commit()) {
        return fail(u"writing an export failed: %1"_s.arg(file.errorString()),
                    QCoreApplication::translate("core::Exchange", "The file cannot be written: %1")
                        .arg(file.errorString()));
    }
    return {};
}

} // namespace core
