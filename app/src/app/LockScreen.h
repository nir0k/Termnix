#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;

namespace app {

class Locker;
class SecurityKeyStep;

/// The screen of the locked Termnix, in place of the window's content: why it is locked and how
/// many sessions are still connected, the master password, and a security key — found among those
/// plugged in without a touch, then its PIN when it asks for one, then a touch. When both are
/// needed, the key follows the password. A forgotten password leads to resetting the library.
class LockScreen : public QWidget
{
    Q_OBJECT

public:
    LockScreen(Locker *locker, QWidget *parent = nullptr);

    /// Shows the screen afresh for a new lock.
    ///
    /// @param sessions The number of sessions still connected.
    void prepare(int sessions);

private:
    /// Unlocks with the password, or goes on to the key when both are needed.
    void unlockWithPassword();
    /// Goes on to a security key.
    void useKey();
    /// Shows the password and the choices.
    void showPassword();
    /// Resets the library after asking, with a new master password when no keyring is there.
    void resetLibrary();
    /// Shows an error under the title.
    void showError(const QString &message);
    /// Disables the controls while an operation runs.
    void setBusy(bool busy);

    Locker *m_locker;
    QLabel *m_reason;
    QLabel *m_error;
    QWidget *m_passwordPage;
    QLineEdit *m_password;
    QPushButton *m_unlock;
    QWidget *m_or;
    QPushButton *m_useKey;
    QLabel *m_bothHint;
    SecurityKeyStep *m_key;
    QPushButton *m_reset;
    /// The password typed before the key when both are needed.
    QString m_pendingPassword;
};

} // namespace app
