#pragma once

#include <QWidget>

class QVBoxLayout;
class Settings;

namespace app {

class Locker;
class Protector;

/// The Security section of the settings window: the app lock with its master password, idle time
/// and behaviour while locked, the registered security keys and what unlocks Termnix, the protected
/// collections and hosts, and the trusted host keys. Every choice applies at once; the section is
/// rebuilt when the lock or the library changes.
class SecurityPage : public QWidget
{
    Q_OBJECT

public:
    SecurityPage(Locker *locker, Protector *protector, Settings &settings,
                 QWidget *parent = nullptr);

private:
    /// Builds the section again from the lock's current state.
    void rebuild();
    /// Builds the app lock's settings.
    QWidget *lockSection();
    /// Builds the list of security keys and the choice of what unlocks Termnix.
    QWidget *keysSection();
    /// Builds the list of protected collections and hosts.
    QWidget *protectedSection();
    /// Builds the entry to the trusted host keys.
    QWidget *hostKeysSection();
    /// Turns the app lock on or off, asking for the master password.
    void switchLock(bool on);

    Locker *m_locker;
    Protector *m_protector;
    Settings &m_settings;
    QVBoxLayout *m_layout;
    QWidget *m_content = nullptr;
};

} // namespace app
