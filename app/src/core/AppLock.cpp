#include "core/AppLock.h"

#include "core/JsonBytes.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

#include <algorithm>

namespace core::applock {

namespace {

/// The size of the salt of the master password's key.
constexpr int SaltSize = 16;

/// Returns the additional data that binds a sealed part of the lock to its role and key.
QByteArray aad(const char *role, const QString &keyId = {})
{
    return QByteArray("termnix lock ") + role +
           (keyId.isEmpty() ? QByteArray() : ':' + keyId.toUtf8());
}

/// The error of a lock whose parts no longer open, for the log and the person.
Error damaged()
{
    return {QStringLiteral("the app lock's stored keys do not open"),
            QCoreApplication::translate("core::AppLock", "The app lock's data is damaged.")};
}

/// Derives the master password's key with the lock's salt and cost; no key for an empty
/// password, which is never the master password.
std::optional<QByteArray> passwordKey(const Lock &lock, const QString &password)
{
    if (password.isEmpty()) {
        return std::nullopt;
    }
    return crypto::deriveKey(password.toUtf8(), lock.salt, lock.params);
}

/// Opens W, the library key under the password's key, from its copy under the library key.
std::optional<QByteArray> wrappedKey(const Lock &lock, const QByteArray &libraryKey)
{
    return crypto::open(libraryKey, lock.escrow, aad("escrow"));
}

/// Seals what a security key's slot holds: K when either opens the library, W when both are
/// needed.
Result<void> sealSlot(const Lock &lock, SecurityKey &key, const QByteArray &libraryKey)
{
    const std::optional<QByteArray> own =
        crypto::open(libraryKey, key.escrow, aad("key escrow", key.id));
    const std::optional<QByteArray> inner =
        lock.mode == Mode::Either ? std::optional(libraryKey) : wrappedKey(lock, libraryKey);
    if (!own || !inner) {
        return std::unexpected(damaged());
    }
    const std::optional<QByteArray> slot = crypto::seal(*own, *inner, aad("slot", key.id));
    if (!slot) {
        return std::unexpected(damaged());
    }
    key.slot = *slot;
    return {};
}

/// Seals the slots of every security key again after the mode or W changed.
Result<void> sealSlots(Lock &lock, const QByteArray &libraryKey)
{
    for (SecurityKey &key : lock.keys) {
        if (auto sealed = sealSlot(lock, key, libraryKey); !sealed) {
            return sealed;
        }
    }
    return {};
}

/// Sets a new master password: a new salt, W and its copy, and the slots that hold W.
Result<void> setPassword(Lock &lock, const QByteArray &libraryKey, const QString &password)
{
    if (password.size() < MinPasswordLength) {
        return fail(QStringLiteral("the master password is too short"),
                    QCoreApplication::translate(
                        "core::AppLock", "The master password needs at least 8 characters."));
    }
    lock.salt = crypto::randomBytes(SaltSize);
    const std::optional<QByteArray> key = passwordKey(lock, password);
    const std::optional<QByteArray> wrapped =
        key ? crypto::seal(*key, libraryKey, aad("password")) : std::nullopt;
    const std::optional<QByteArray> escrow =
        wrapped ? crypto::seal(libraryKey, *wrapped, aad("escrow")) : std::nullopt;
    if (lock.salt.isEmpty() || !escrow) {
        return fail(
            QStringLiteral("sealing the library key with the master password failed"),
            QCoreApplication::translate("core::AppLock", "The master password cannot be set."));
    }
    lock.escrow = *escrow;
    lock.password = lock.mode == Mode::Either ? *wrapped : QByteArray();
    return sealSlots(lock, libraryKey);
}

} // namespace

QByteArray toJson(const Lock &lock)
{
    QJsonArray keys;
    for (const SecurityKey &k : lock.keys) {
        keys.append(QJsonObject{{QStringLiteral("id"), k.id},
                                {QStringLiteral("name"), k.name},
                                {QStringLiteral("added"), k.added},
                                {QStringLiteral("lastUsed"), k.lastUsed},
                                {QStringLiteral("pin"), k.pin},
                                {QStringLiteral("credential"), base64(k.credentialId)},
                                {QStringLiteral("hmacSalt"), base64(k.hmacSalt)},
                                {QStringLiteral("sealedKey"), base64(k.sealedKey)},
                                {QStringLiteral("escrow"), base64(k.escrow)},
                                {QStringLiteral("slot"), base64(k.slot)}});
    }
    const QJsonObject o{{QStringLiteral("version"), 1},
                        {QStringLiteral("mode"), lock.mode == Mode::Both
                                                     ? QStringLiteral("both")
                                                     : QStringLiteral("either")},
                        {QStringLiteral("salt"), base64(lock.salt)},
                        {QStringLiteral("iterations"), static_cast<qint64>(lock.params.iterations)},
                        {QStringLiteral("memoryKiB"), static_cast<qint64>(lock.params.memoryKiB)},
                        {QStringLiteral("lanes"), static_cast<qint64>(lock.params.lanes)},
                        {QStringLiteral("password"), base64(lock.password)},
                        {QStringLiteral("escrow"), base64(lock.escrow)},
                        {QStringLiteral("keys"), keys}};
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

std::optional<Lock> fromJson(QByteArrayView json)
{
    const QJsonDocument document = QJsonDocument::fromJson(json.toByteArray());
    const QJsonObject o = document.object();
    if (o.value(u"version").toInt() != 1) {
        return std::nullopt;
    }
    Lock lock;
    lock.mode = o.value(u"mode").toString() == u"both" ? Mode::Both : Mode::Either;
    lock.salt = bytesOf(o, u"salt");
    lock.params.iterations = static_cast<quint32>(o.value(u"iterations").toInteger());
    lock.params.memoryKiB = static_cast<quint32>(o.value(u"memoryKiB").toInteger());
    lock.params.lanes = static_cast<quint32>(o.value(u"lanes").toInteger());
    lock.password = bytesOf(o, u"password");
    lock.escrow = bytesOf(o, u"escrow");
    const QJsonArray keys = o.value(u"keys").toArray();
    for (const auto &value : keys) {
        const QJsonObject k = value.toObject();
        lock.keys.append({.id = k.value(u"id").toString(),
                          .name = k.value(u"name").toString(),
                          .added = k.value(u"added").toInteger(),
                          .lastUsed = k.value(u"lastUsed").toInteger(),
                          .pin = k.value(u"pin").toBool(true),
                          .credentialId = bytesOf(k, u"credential"),
                          .hmacSalt = bytesOf(k, u"hmacSalt"),
                          .sealedKey = bytesOf(k, u"sealedKey"),
                          .escrow = bytesOf(k, u"escrow"),
                          .slot = bytesOf(k, u"slot")});
    }
    if (lock.salt.isEmpty() || lock.escrow.isEmpty() || lock.params.iterations == 0 ||
        lock.params.memoryKiB == 0 || lock.params.lanes == 0) {
        return std::nullopt;
    }
    return lock;
}

Result<Lock> create(const QByteArray &libraryKey, const QString &password,
                    const crypto::Argon2Params &params)
{
    Lock lock;
    lock.params = params;
    if (auto set = setPassword(lock, libraryKey, password); !set) {
        return std::unexpected(set.error());
    }
    return lock;
}

Result<QByteArray> unlockWithPassword(const Lock &lock, const QString &password)
{
    if (lock.mode == Mode::Both) {
        return fail(QStringLiteral("the app lock needs a security key as well"),
                    QCoreApplication::translate("core::AppLock", "Touch a security key as well."));
    }
    const std::optional<QByteArray> key = passwordKey(lock, password);
    const std::optional<QByteArray> library =
        key ? crypto::open(*key, lock.password, aad("password")) : std::nullopt;
    if (!library) {
        return fail(QStringLiteral("a wrong master password was given"),
                    QCoreApplication::translate("core::AppLock", "The master password is wrong."));
    }
    return *library;
}

Result<QByteArray> unlockWithKey(const Lock &lock, const QString &keyId, const QByteArray &secret,
                                 const QString &password)
{
    const auto key = std::ranges::find(lock.keys, keyId, &SecurityKey::id);
    if (key == lock.keys.end()) {
        return fail(
            QStringLiteral("security key %1 is not registered").arg(keyId),
            QCoreApplication::translate("core::AppLock", "This security key is not registered."));
    }
    const std::optional<QByteArray> own = crypto::open(secret, key->sealedKey, aad("key", keyId));
    const std::optional<QByteArray> inner =
        own ? crypto::open(*own, key->slot, aad("slot", keyId)) : std::nullopt;
    if (!inner) {
        return fail(QStringLiteral("security key %1 gave a wrong secret").arg(keyId),
                    QCoreApplication::translate(
                        "core::AppLock",
                        "The security key does not open the library. Check its PIN setting."));
    }
    if (lock.mode == Mode::Either) {
        return *inner;
    }
    const std::optional<QByteArray> passwordOwn = passwordKey(lock, password);
    const std::optional<QByteArray> library =
        passwordOwn ? crypto::open(*passwordOwn, *inner, aad("password")) : std::nullopt;
    if (!library) {
        return fail(QStringLiteral("a wrong master password was given with a security key"),
                    QCoreApplication::translate("core::AppLock", "The master password is wrong."));
    }
    return *library;
}

bool checkPassword(const Lock &lock, const QByteArray &libraryKey, const QString &password)
{
    const std::optional<QByteArray> wrapped = wrappedKey(lock, libraryKey);
    const std::optional<QByteArray> key = wrapped ? passwordKey(lock, password) : std::nullopt;
    const std::optional<QByteArray> library =
        key ? crypto::open(*key, *wrapped, aad("password")) : std::nullopt;
    return library && *library == libraryKey;
}

Result<void> changePassword(Lock &lock, const QByteArray &libraryKey, const QString &password)
{
    Lock changed = lock;
    if (auto set = setPassword(changed, libraryKey, password); !set) {
        return set;
    }
    lock = changed;
    return {};
}

Result<QString> addKey(Lock &lock, const QByteArray &libraryKey, SecurityKey key,
                       const QByteArray &secret)
{
    key.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    key.added = QDateTime::currentMSecsSinceEpoch();
    key.lastUsed = 0;
    const QByteArray own = crypto::randomBytes(crypto::KeySize);
    const std::optional<QByteArray> sealedKey = crypto::seal(secret, own, aad("key", key.id));
    const std::optional<QByteArray> escrow =
        crypto::seal(libraryKey, own, aad("key escrow", key.id));
    if (own.isEmpty() || !sealedKey || !escrow) {
        return fail(
            QStringLiteral("sealing a security key's own key failed"),
            QCoreApplication::translate("core::AppLock", "The security key cannot be added."));
    }
    key.sealedKey = *sealedKey;
    key.escrow = *escrow;
    if (auto sealed = sealSlot(lock, key, libraryKey); !sealed) {
        return std::unexpected(sealed.error());
    }
    lock.keys.append(key);
    return key.id;
}

Result<void> removeKey(Lock &lock, const QByteArray &libraryKey, const QString &keyId)
{
    lock.keys.removeIf([&](const SecurityKey &k) { return k.id == keyId; });
    return lock.keys.isEmpty() && lock.mode == Mode::Both ? setMode(lock, libraryKey, Mode::Either)
                                                          : Result<void>{};
}

Result<void> setMode(Lock &lock, const QByteArray &libraryKey, Mode mode)
{
    if (mode == Mode::Both && lock.keys.isEmpty()) {
        return fail(QStringLiteral("both needs a security key"),
                    QCoreApplication::translate("core::AppLock", "Add a security key first."));
    }
    const std::optional<QByteArray> wrapped = wrappedKey(lock, libraryKey);
    if (!wrapped) {
        return std::unexpected(damaged());
    }
    Lock changed = lock;
    changed.mode = mode;
    changed.password = mode == Mode::Either ? *wrapped : QByteArray();
    if (auto sealed = sealSlots(changed, libraryKey); !sealed) {
        return sealed;
    }
    lock = changed;
    return {};
}

} // namespace core::applock
