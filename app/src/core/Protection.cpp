#include "core/Protection.h"

#include "core/JsonBytes.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

#include <algorithm>

namespace core::protection {

namespace {

/// The size of the salt of the password's key.
constexpr int SaltSize = 16;

/// Returns the additional data that binds a sealed item key to its item and role.
QByteArray aad(const QString &id, const char *role, const QString &slotId = {})
{
    QByteArray result = "termnix protection " + id.toUtf8() + ' ' + role;
    if (!slotId.isEmpty()) {
        result += ':' + slotId.toUtf8();
    }
    return result;
}

/// Derives the password's key; no key for an empty password.
std::optional<QByteArray> passwordKey(const Protection &protection, const QString &password)
{
    if (password.isEmpty()) {
        return std::nullopt;
    }
    return crypto::deriveKey(password.toUtf8(), protection.salt, protection.params);
}

/// Seals the item key with a new password: a new salt and seal.
Result<void> setPassword(Protection &protection, const QByteArray &itemKey, const QString &password)
{
    if (password.size() < MinPasswordLength) {
        return fail(QStringLiteral("an item password is too short"),
                    QCoreApplication::translate("core::Protection",
                                                "The password needs at least 8 characters."));
    }
    protection.salt = crypto::randomBytes(SaltSize);
    const std::optional<QByteArray> key = passwordKey(protection, password);
    const std::optional<QByteArray> sealed =
        key ? crypto::seal(*key, itemKey, aad(protection.id, "password")) : std::nullopt;
    if (protection.salt.isEmpty() || !sealed) {
        return fail(QStringLiteral("sealing an item key with its password failed"),
                    QCoreApplication::translate("core::Protection", "The password cannot be set."));
    }
    protection.sealed = *sealed;
    return {};
}

} // namespace

QByteArray recordAad(const QString &id)
{
    return "termnix sealed record " + id.toUtf8();
}

QByteArray toJson(const Protection &protection)
{
    QJsonArray keys;
    for (const KeySlot &k : protection.keys) {
        keys.append(QJsonObject{{QStringLiteral("id"), k.id},
                                {QStringLiteral("name"), k.name},
                                {QStringLiteral("added"), k.added},
                                {QStringLiteral("pin"), k.pin},
                                {QStringLiteral("credential"), base64(k.credentialId)},
                                {QStringLiteral("hmacSalt"), base64(k.hmacSalt)},
                                {QStringLiteral("sealed"), base64(k.sealed)}});
    }
    const QJsonObject o{
        {QStringLiteral("version"), 1},
        {QStringLiteral("id"), protection.id},
        {QStringLiteral("salt"), base64(protection.salt)},
        {QStringLiteral("iterations"), static_cast<qint64>(protection.params.iterations)},
        {QStringLiteral("memoryKiB"), static_cast<qint64>(protection.params.memoryKiB)},
        {QStringLiteral("lanes"), static_cast<qint64>(protection.params.lanes)},
        {QStringLiteral("sealed"), base64(protection.sealed)},
        {QStringLiteral("keys"), keys}};
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

std::optional<Protection> fromJson(QByteArrayView json)
{
    const QJsonObject o = QJsonDocument::fromJson(json.toByteArray()).object();
    if (o.value(u"version").toInt() != 1) {
        return std::nullopt;
    }
    Protection protection;
    protection.id = o.value(u"id").toString();
    protection.salt = bytesOf(o, u"salt");
    protection.params.iterations = static_cast<quint32>(o.value(u"iterations").toInteger());
    protection.params.memoryKiB = static_cast<quint32>(o.value(u"memoryKiB").toInteger());
    protection.params.lanes = static_cast<quint32>(o.value(u"lanes").toInteger());
    protection.sealed = bytesOf(o, u"sealed");
    const QJsonArray keys = o.value(u"keys").toArray();
    for (const auto &value : keys) {
        const QJsonObject k = value.toObject();
        protection.keys.append({.id = k.value(u"id").toString(),
                                .name = k.value(u"name").toString(),
                                .added = k.value(u"added").toInteger(),
                                .pin = k.value(u"pin").toBool(true),
                                .credentialId = bytesOf(k, u"credential"),
                                .hmacSalt = bytesOf(k, u"hmacSalt"),
                                .sealed = bytesOf(k, u"sealed")});
    }
    if (protection.id.isEmpty() || protection.salt.isEmpty() || protection.sealed.isEmpty() ||
        protection.params.iterations == 0 || protection.params.memoryKiB == 0 ||
        protection.params.lanes == 0) {
        return std::nullopt;
    }
    return protection;
}

Result<std::pair<Protection, QByteArray>> create(const QString &id, const QString &password,
                                                 const crypto::Argon2Params &params)
{
    Protection protection;
    protection.id = id;
    protection.params = params;
    const QByteArray itemKey = crypto::randomBytes(crypto::KeySize);
    if (itemKey.isEmpty()) {
        return fail(QStringLiteral("no randomness for an item key"),
                    QCoreApplication::translate("core::Protection", "The password cannot be set."));
    }
    if (auto set = setPassword(protection, itemKey, password); !set) {
        return std::unexpected(set.error());
    }
    return std::pair{protection, itemKey};
}

Result<QByteArray> unlockWithPassword(const Protection &protection, const QString &password)
{
    const std::optional<QByteArray> key = passwordKey(protection, password);
    const std::optional<QByteArray> itemKey =
        key ? crypto::open(*key, protection.sealed, aad(protection.id, "password")) : std::nullopt;
    if (!itemKey) {
        return fail(QStringLiteral("a wrong item password was given"),
                    QCoreApplication::translate("core::Protection", "The password is wrong."));
    }
    return *itemKey;
}

Result<QByteArray> unlockWithKey(const Protection &protection, const QString &slotId,
                                 const QByteArray &secret)
{
    const auto slot = std::ranges::find(protection.keys, slotId, &KeySlot::id);
    const std::optional<QByteArray> itemKey =
        slot == protection.keys.end()
            ? std::nullopt
            : crypto::open(secret, slot->sealed, aad(protection.id, "key", slotId));
    if (!itemKey) {
        return fail(QStringLiteral("a security key gave a wrong secret for an item"),
                    QCoreApplication::translate("core::Protection",
                                                "The security key does not unlock it."));
    }
    return *itemKey;
}

Result<void> changePassword(Protection &protection, const QByteArray &itemKey,
                            const QString &password)
{
    Protection changed = protection;
    if (auto set = setPassword(changed, itemKey, password); !set) {
        return set;
    }
    protection = changed;
    return {};
}

Result<QString> addKey(Protection &protection, const QByteArray &itemKey, KeySlot slot,
                       const QByteArray &secret)
{
    slot.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    slot.added = QDateTime::currentMSecsSinceEpoch();
    const std::optional<QByteArray> sealed =
        crypto::seal(secret, itemKey, aad(protection.id, "key", slot.id));
    if (!sealed) {
        return fail(
            QStringLiteral("sealing an item key with a security key failed"),
            QCoreApplication::translate("core::Protection", "The security key cannot be added."));
    }
    slot.sealed = *sealed;
    protection.keys.append(slot);
    return slot.id;
}

} // namespace core::protection
