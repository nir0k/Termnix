#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantMap>

namespace app {

/// Notices when the screen locks or the computer goes to sleep, through systemd-logind on the
/// system bus: the session's Lock signal and its LockedHint, which GNOME and KDE Plasma set, and
/// the manager's PrepareForSleep. sway with swaylock locks through `loginctl lock-session`, which
/// sends Lock. Inside Flatpak this needs `--system-talk-name=org.freedesktop.login1`.
///
/// Without logind nothing is noticed; that is logged once.
class ScreenWatch : public QObject
{
    Q_OBJECT

public:
    explicit ScreenWatch(QObject *parent = nullptr);

Q_SIGNALS:
    /// The screen locked or the computer is going to sleep.
    void locked();

private Q_SLOTS:
    /// The session was asked to lock.
    void onLock();
    /// A property of the session changed; LockedHint turning true means the screen locked.
    void onPropertiesChanged(const QString &interface, const QVariantMap &changed,
                             const QStringList &invalidated);
    /// The computer is about to sleep (true) or woke up.
    void onPrepareForSleep(bool start);
};

} // namespace app
