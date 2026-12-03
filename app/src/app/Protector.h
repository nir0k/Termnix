#pragma once

#include "core/Error.h"
#include "core/Protection.h"

#include <QObject>

#include <functional>

namespace core {
class Library;
}

namespace app {

/// Protects collections and hosts and opens them. Key derivation (Argon2id) runs off the interface
/// thread; the outcome arrives in the callback on the interface thread. Everything else is done by
/// the library at once.
class Protector : public QObject
{
    Q_OBJECT

public:
    /// A callback taking the outcome of an operation.
    using Done = std::function<void(const core::Result<void> &)>;

    explicit Protector(core::Library *library, QObject *parent = nullptr);

    /// Returns the library whose items are protected.
    core::Library *library() const { return m_library; }

    /// Protects an item with a password; it stays unlocked.
    void protect(const QString &id, const QString &password, const Done &done);
    /// Unlocks a protected item with its password.
    void unlockWithPassword(const QString &id, const QString &password, const Done &done);
    /// Unlocks a protected item with a secret its security key produced.
    core::Result<void> unlockWithKey(const QString &id, const QString &slotId,
                                     const QByteArray &secret);
    /// Replaces the password of an unlocked protected item.
    void changePassword(const QString &id, const QString &password, const Done &done);
    /// Adds a security key to an unlocked protected item.
    core::Result<void> addKey(const QString &id, const core::protection::KeySlot &slot,
                              const QByteArray &secret);
    /// Removes a security key from a protected item.
    core::Result<void> removeKey(const QString &id, const QString &slotId);

private:
    core::Library *m_library;
};

} // namespace app
