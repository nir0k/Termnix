#include "app/Protector.h"

#include "app/RunAside.h"
#include "core/Library.h"

#include <utility>

namespace app {

namespace {

/// The error of an operation on a locked or unknown item.
core::Error notOpen(const QString &id)
{
    return {.detail = QStringLiteral("protected item %1 is not unlocked").arg(id),
            .message = Protector::tr("Unlock it first.")};
}

} // namespace

Protector::Protector(core::Library *library, QObject *parent)
    : QObject(parent)
    , m_library(library)
{}

void Protector::protect(const QString &id, const QString &password, const Done &done)
{
    using Created = core::Result<std::pair<core::protection::Protection, QByteArray>>;
    runAside<Created>(
        this, [id, password] { return core::protection::create(id, password); },
        [this, done](const Created &created) {
            done(created ? m_library->protect(created->first, created->second)
                         : std::unexpected(created.error()));
        });
}

void Protector::unlockWithPassword(const QString &id, const QString &password, const Done &done)
{
    if (!m_library->protections().contains(id)) {
        done(std::unexpected(notOpen(id)));
        return;
    }
    const core::protection::Protection protection = m_library->protections().value(id);
    runAside<core::Result<QByteArray>>(
        this,
        [protection, password] {
            return core::protection::unlockWithPassword(protection, password);
        },
        [this, id, done](const core::Result<QByteArray> &key) {
            done(key ? m_library->unlockItem(id, *key) : std::unexpected(key.error()));
        });
}

core::Result<void> Protector::unlockWithKey(const QString &id, const QString &slotId,
                                            const QByteArray &secret)
{
    const auto key =
        core::protection::unlockWithKey(m_library->protections().value(id), slotId, secret);
    return key ? m_library->unlockItem(id, *key) : std::unexpected(key.error());
}

void Protector::changePassword(const QString &id, const QString &password, const Done &done)
{
    const QByteArray itemKey = m_library->itemKey(id);
    if (itemKey.isEmpty()) {
        done(std::unexpected(notOpen(id)));
        return;
    }
    runAside<core::Result<core::protection::Protection>>(
        this,
        [protection = m_library->protections().value(id), itemKey,
         password]() -> core::Result<core::protection::Protection> {
            core::protection::Protection changed = protection;
            if (auto set = core::protection::changePassword(changed, itemKey, password); !set) {
                return std::unexpected(set.error());
            }
            return changed;
        },
        [this, done](const core::Result<core::protection::Protection> &changed) {
            done(changed ? m_library->updateProtection(*changed)
                         : std::unexpected(changed.error()));
        });
}

core::Result<void> Protector::addKey(const QString &id, const core::protection::KeySlot &slot,
                                     const QByteArray &secret)
{
    const QByteArray itemKey = m_library->itemKey(id);
    if (itemKey.isEmpty()) {
        return std::unexpected(notOpen(id));
    }
    core::protection::Protection protection = m_library->protections().value(id);
    if (auto added = core::protection::addKey(protection, itemKey, slot, secret); !added) {
        return std::unexpected(added.error());
    }
    return m_library->updateProtection(protection);
}

core::Result<void> Protector::removeKey(const QString &id, const QString &slotId)
{
    core::protection::Protection protection = m_library->protections().value(id);
    protection.keys.removeIf(
        [&](const core::protection::KeySlot &slot) { return slot.id == slotId; });
    return m_library->updateProtection(protection);
}

} // namespace app
