#pragma once

#include "core/AppLock.h"
#include "core/Error.h"

#include <QObject>
#include <QTimer>

#include <functional>
#include <optional>

namespace core {
class Library;
}

class Settings;

namespace app {

class ScreenWatch;

/// The app lock of the running Termnix: turns it on and off, changes the master password, registers
/// security keys, locks the library and unlocks it, and locks by itself after the idle time and
/// with the screen.
///
/// The lock's data lives in the library; while the lock is off the library key is kept in the
/// system keyring instead. Key derivation (Argon2id) runs off the interface thread; the results
/// arrive in the callbacks on the interface thread.
class Locker : public QObject
{
    Q_OBJECT

public:
    /// Why Termnix is locked, for the lock screen.
    enum class Reason { Start, Idle, Screen, Hand };

    /// A callback taking the outcome of an operation.
    using Done = std::function<void(const core::Result<void> &)>;

    Locker(core::Library *library, Settings &settings, QObject *parent = nullptr);
    ~Locker() override;

    /// Returns whether the app lock is on.
    bool isEnabled() const;
    /// Returns whether Termnix is locked now.
    bool isLocked() const;
    /// Returns the lock's data, or no value while the lock is off.
    std::optional<core::applock::Lock> lockState() const;
    /// Returns why Termnix was locked last.
    Reason reason() const { return m_reason; }
    /// Returns the idle minutes after which Termnix locks; 0 for never.
    int idleMinutes() const;
    /// Tells whether reset() failed for want of a system keyring, so that the reset library
    /// needs a new master password.
    static bool needsNewPassword(const core::Error &error);

    /// Notes whether the system keyring holds the library's key; it does not at first.
    void setKeyInKeyring(bool inKeyring) { m_keyInKeyring = inKeyring; }

    /// Turns the app lock on with a master password; the key leaves the system keyring. When the
    /// keyring does not confirm that, the lock stays off.
    void enable(const QString &password, const Done &done);
    /// Turns the app lock off after checking the master password; the key goes back to the
    /// system keyring.
    void disable(const QString &password, const Done &done);
    /// Replaces the master password after checking the current one.
    void changePassword(const QString &current, const QString &next, const Done &done);
    /// Unlocks with the master password (the password alone opens the library).
    void unlockWithPassword(const QString &password, const Done &done);
    /// Unlocks with a registered security key's secret and, when both are needed, the password;
    /// the key's last use is noted.
    void unlockWithKey(const QString &keyId, const QByteArray &secret, const QString &password,
                       const Done &done);
    /// Resets a library whose master password is forgotten: the credentials are erased and the
    /// library opens with a new key, kept in the system keyring, or wrapped by @p newPassword when
    /// one is given (where no keyring can be reached).
    void reset(const QString &newPassword, const Done &done);

    /// Registers a security key that produced @p secret.
    core::Result<void> addKey(const core::applock::SecurityKey &key, const QByteArray &secret);
    /// Renames a registered security key.
    core::Result<void> renameKey(const QString &id, const QString &name);
    /// Removes a registered security key.
    core::Result<void> removeKey(const QString &id);
    /// Chooses what opens the library.
    core::Result<void> setMode(core::applock::Mode mode);

    /// Locks Termnix now, when the app lock is on.
    void lockNow(Reason reason);
    /// Applies the idle time and the screen setting again after they changed.
    void applySettings();

    /// Restarts the idle time on the person's input anywhere in Termnix.
    bool eventFilter(QObject *watched, QEvent *event) override;

Q_SIGNALS:
    /// Termnix was locked (true) or unlocked (false).
    void lockedChanged(bool locked);
    /// The app lock was turned on or off, or its password, keys or mode changed.
    void changed();

private:
    /// Finishes turning the lock on: undoes it when the keyring still may hold the key.
    ///
    /// @param removed Whether the keyring has no key of the library any more.
    /// @param done Gets the outcome.
    void finishEnabling(bool removed, const Done &done);
    /// Opens a reset library with its new key and announces it.
    ///
    /// @param key The new key.
    /// @param lock The app lock it is kept under; no value when the keyring keeps it.
    core::Result<void> openReset(const QByteArray &key,
                                 const std::optional<core::applock::Lock> &lock);
    /// Stores the lock's data and announces the change.
    core::Result<void> store(const core::applock::Lock &lock);
    /// Changes the stored lock with @p change, which gets the library key.
    core::Result<void> update(
        const std::function<core::Result<void>(core::applock::Lock &, const QByteArray &)> &change);
    /// Unlocks the library with its key and announces it.
    core::Result<void> open(const QByteArray &key);

    core::Library *m_library;
    Settings &m_settings;
    Reason m_reason = Reason::Start;
    bool m_keyInKeyring = false;
    /// Whether the lock is being turned on: it is stored, but may still be undone.
    bool m_enabling = false;
    QTimer m_idle;
    ScreenWatch *m_screen;
};

} // namespace app
