#include "app/Locker.h"

#include "app/RunAside.h"
#include "app/ScreenWatch.h"
#include "app/Settings.h"
#include "core/Crypto.h"
#include "core/Keyring.h"
#include "core/Library.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QEvent>

#include <algorithm>

namespace app {

namespace {

/// The detail of reset()'s failure for want of a keyring.
constexpr QLatin1StringView NoKeyring("storing the new library key failed: ");

/// Returns an error for the log and the person.
core::Error error(const QString &detail, const QString &message)
{
    return {.detail = detail, .message = message};
}

} // namespace

Locker::Locker(core::Library *library, Settings &settings, QObject *parent)
    : QObject(parent)
    , m_library(library)
    , m_settings(settings)
    , m_screen(new ScreenWatch(this))
{
    m_idle.setSingleShot(true);
    connect(&m_idle, &QTimer::timeout, this, [this] { lockNow(Reason::Idle); });
    connect(m_screen, &ScreenWatch::locked, this, [this] {
        if (m_settings.lockWithScreen()) {
            lockNow(Reason::Screen);
        }
    });
    QCoreApplication::instance()->installEventFilter(this);
    applySettings();
}

Locker::~Locker()
{
    QCoreApplication::instance()->removeEventFilter(this);
}

bool Locker::isEnabled() const
{
    return !m_library->lockData().isEmpty();
}

int Locker::idleMinutes() const
{
    return m_settings.lockAfterMinutes();
}

bool Locker::needsNewPassword(const core::Error &error)
{
    return error.detail.startsWith(NoKeyring);
}

bool Locker::isLocked() const
{
    return m_library->isLocked();
}

std::optional<core::applock::Lock> Locker::lockState() const
{
    const QByteArray data = m_library->lockData();
    return data.isEmpty() ? std::nullopt : core::applock::fromJson(data);
}

void Locker::applySettings()
{
    const int minutes = m_settings.lockAfterMinutes();
    m_idle.setInterval(minutes * 60 * 1000);
    if (minutes > 0 && isEnabled() && !isLocked()) {
        m_idle.start();
    } else {
        m_idle.stop();
    }
}

bool Locker::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::KeyPress:
    case QEvent::MouseButtonPress:
    case QEvent::Wheel:
        if (m_idle.isActive()) {
            m_idle.start();
        }
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}

void Locker::lockNow(Reason reason)
{
    if (!isEnabled() || isLocked() || m_enabling) {
        return;
    }
    m_reason = reason;
    m_idle.stop();
    m_library->lock();
    qInfo("Termnix was locked");
    Q_EMIT lockedChanged(true);
}

core::Result<void> Locker::open(const QByteArray &key)
{
    if (auto unlocked = m_library->unlock(key); !unlocked) {
        return unlocked;
    }
    qInfo("Termnix was unlocked");
    applySettings();
    Q_EMIT lockedChanged(false);
    return {};
}

core::Result<void> Locker::store(const core::applock::Lock &lock)
{
    if (auto stored = m_library->setLockData(core::applock::toJson(lock)); !stored) {
        return stored;
    }
    Q_EMIT changed();
    return {};
}

core::Result<void> Locker::update(
    const std::function<core::Result<void>(core::applock::Lock &, const QByteArray &)> &change)
{
    std::optional<core::applock::Lock> lock = lockState();
    if (!lock || isLocked()) {
        return std::unexpected(error(QStringLiteral("the app lock is off or locked"),
                                     tr("The app lock cannot be changed now.")));
    }
    if (auto changedLock = change(*lock, m_library->libraryKey()); !changedLock) {
        return changedLock;
    }
    return store(*lock);
}

void Locker::enable(const QString &password, const Done &done)
{
    const QByteArray key = m_library->libraryKey();
    runAside<core::Result<core::applock::Lock>>(
        this, [key, password] { return core::applock::create(key, password); },
        [this, done](const core::Result<core::applock::Lock> &lock) {
            if (!lock) {
                done(std::unexpected(lock.error()));
                return;
            }
            m_enabling = true;
            if (auto stored = store(*lock); !stored) {
                m_enabling = false;
                done(stored);
                return;
            }
            if (!m_keyInKeyring) {
                finishEnabling(true, done);
                return;
            }
            // Nothing that opens the library may stay unprotected: the keyring's copy goes.
            runAside<bool>(
                this, [path = m_library->path()] { return core::keyring::removeLibraryKey(path); },
                [this, done](bool removed) { finishEnabling(removed, done); });
        });
}

void Locker::finishEnabling(bool removed, const Done &done)
{
    m_enabling = false;
    if (!removed) {
        if (auto undone = m_library->setLockData(QByteArray()); !undone) {
            qWarning("Undoing the app lock failed: %s", qPrintable(undone.error().detail));
        }
        Q_EMIT changed();
        done(std::unexpected(
            error(QStringLiteral("removing the library key from the keyring failed"),
                  tr("The key cannot be removed from the system keyring, so the app "
                     "lock stays off."))));
        return;
    }
    m_keyInKeyring = false;
    qInfo("The app lock was turned on");
    applySettings();
    done({});
}

void Locker::disable(const QString &password, const Done &done)
{
    const std::optional<core::applock::Lock> lock = lockState();
    if (!lock) {
        done({});
        return;
    }
    const QByteArray key = m_library->libraryKey();
    /// What became of the key on the way to the keyring.
    struct Returned
    {
        bool passwordRight = false;
        bool stored = false;
        QString detail{};
    };
    runAside<Returned>(
        this,
        [lock = *lock, key, password, path = m_library->path()] {
            Returned r{.passwordRight = core::applock::checkPassword(lock, key, password)};
            r.stored = r.passwordRight && core::keyring::storeLibraryKey(path, key, &r.detail);
            return r;
        },
        [this, done](const Returned &r) {
            if (!r.passwordRight) {
                done(std::unexpected(error(QStringLiteral("a wrong master password was given"),
                                           tr("The master password is wrong."))));
                return;
            }
            if (!r.stored) {
                done(std::unexpected(
                    error(QStringLiteral("storing the library key failed: ") + r.detail,
                          tr("The system keyring cannot be reached, so the app lock stays on."))));
                return;
            }
            m_keyInKeyring = true;
            if (auto stored = m_library->setLockData(QByteArray()); !stored) {
                done(stored);
                return;
            }
            qInfo("The app lock was turned off");
            applySettings();
            Q_EMIT changed();
            done({});
        });
}

void Locker::changePassword(const QString &current, const QString &next, const Done &done)
{
    const std::optional<core::applock::Lock> lock = lockState();
    if (!lock) {
        done({});
        return;
    }
    const QByteArray key = m_library->libraryKey();
    runAside<core::Result<core::applock::Lock>>(
        this,
        [lock = *lock, key, current, next]() -> core::Result<core::applock::Lock> {
            if (!core::applock::checkPassword(lock, key, current)) {
                return std::unexpected(
                    core::Error{.detail = QStringLiteral("a wrong master password was given"),
                                .message = Locker::tr("The current master password is wrong.")});
            }
            core::applock::Lock changed = lock;
            if (auto set = core::applock::changePassword(changed, key, next); !set) {
                return std::unexpected(set.error());
            }
            return changed;
        },
        [this, done](const core::Result<core::applock::Lock> &changed) {
            done(changed ? store(*changed) : std::unexpected(changed.error()));
        });
}

void Locker::unlockWithPassword(const QString &password, const Done &done)
{
    const std::optional<core::applock::Lock> lock = lockState();
    if (!lock) {
        done({});
        return;
    }
    runAside<core::Result<QByteArray>>(
        this,
        [lock = *lock, password] { return core::applock::unlockWithPassword(lock, password); },
        [this, done](const core::Result<QByteArray> &key) {
            done(key ? open(*key) : std::unexpected(key.error()));
        });
}

void Locker::unlockWithKey(const QString &keyId, const QByteArray &secret, const QString &password,
                           const Done &done)
{
    const std::optional<core::applock::Lock> lock = lockState();
    if (!lock) {
        done({});
        return;
    }
    runAside<core::Result<QByteArray>>(
        this,
        [lock = *lock, keyId, secret, password] {
            return core::applock::unlockWithKey(lock, keyId, secret, password);
        },
        [this, keyId, done](const core::Result<QByteArray> &key) {
            if (!key) {
                done(std::unexpected(key.error()));
                return;
            }
            if (auto opened = open(*key); !opened) {
                done(opened);
                return;
            }
            // The key's last use is shown in Settings → Security.
            const auto noted = update([&keyId](core::applock::Lock &state, const QByteArray &) {
                for (core::applock::SecurityKey &k : state.keys) {
                    if (k.id == keyId) {
                        k.lastUsed = QDateTime::currentMSecsSinceEpoch();
                    }
                }
                return core::Result<void>{};
            });
            if (!noted) {
                qWarning("Noting a security key's use failed: %s",
                         qPrintable(noted.error().detail));
            }
            done({});
        });
}

core::Result<void> Locker::openReset(const QByteArray &key,
                                     const std::optional<core::applock::Lock> &lock)
{
    if (auto reset = m_library->reset(key); !reset) {
        return reset;
    }
    if (auto stored = lock ? store(*lock) : core::Result<void>{}; !stored) {
        return stored;
    }
    m_keyInKeyring = !lock;
    qWarning("The library was reset: its credentials were erased");
    if (!lock) {
        Q_EMIT changed();
    }
    applySettings();
    Q_EMIT lockedChanged(false);
    return {};
}

void Locker::reset(const QString &newPassword, const Done &done)
{
    const QByteArray key = core::crypto::randomBytes(core::crypto::KeySize);
    if (newPassword.isEmpty()) {
        // The reason the key was not stored; no value when it was.
        runAside<std::optional<QString>>(
            this,
            [key, path = m_library->path()] {
                QString detail;
                return core::keyring::storeLibraryKey(path, key, &detail) ? std::nullopt
                                                                          : std::optional(detail);
            },
            [this, key, done](const std::optional<QString> &detail) {
                if (detail) {
                    done(std::unexpected(
                        error(QString(NoKeyring) + *detail,
                              tr("The system keyring cannot be reached. Set a new master password "
                                 "instead."))));
                    return;
                }
                done(openReset(key, std::nullopt));
            });
        return;
    }
    runAside<core::Result<core::applock::Lock>>(
        this, [key, newPassword] { return core::applock::create(key, newPassword); },
        [this, key, done](const core::Result<core::applock::Lock> &lock) {
            done(lock ? openReset(key, *lock) : std::unexpected(lock.error()));
        });
}

core::Result<void> Locker::addKey(const core::applock::SecurityKey &key, const QByteArray &secret)
{
    return update(
        [&](core::applock::Lock &lock, const QByteArray &libraryKey) -> core::Result<void> {
            if (auto added = core::applock::addKey(lock, libraryKey, key, secret); !added) {
                return std::unexpected(added.error());
            }
            return {};
        });
}

core::Result<void> Locker::renameKey(const QString &id, const QString &name)
{
    return update([&](core::applock::Lock &lock, const QByteArray &) {
        for (core::applock::SecurityKey &k : lock.keys) {
            if (k.id == id) {
                k.name = name;
            }
        }
        return core::Result<void>{};
    });
}

core::Result<void> Locker::removeKey(const QString &id)
{
    return update([&](core::applock::Lock &lock, const QByteArray &libraryKey) {
        return core::applock::removeKey(lock, libraryKey, id);
    });
}

core::Result<void> Locker::setMode(core::applock::Mode mode)
{
    return update([mode](core::applock::Lock &lock, const QByteArray &libraryKey) {
        return core::applock::setMode(lock, libraryKey, mode);
    });
}

} // namespace app
