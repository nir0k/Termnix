#pragma once

#include "core/Error.h"
#include "core/SecurityKey.h"

#include <QDialog>

#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace app {

/// Asks for a password: the master password or the password of a protected item — a new one typed
/// twice, the current one and a new one, or only the current one to confirm a change. The action
/// runs when the fields are valid; the dialog closes when it succeeds and shows its error
/// otherwise.
class PasswordDialog : public QDialog
{
    Q_OBJECT

public:
    /// Which passwords are asked.
    enum class Kind {
        /// A new password, typed twice.
        Set,
        /// The current password and a new one, typed twice.
        Change,
        /// The current password.
        Confirm,
    };

    /// Whose password it is; it names the fields and what a lost password means.
    enum class Subject {
        /// The master password of the app lock.
        Master,
        /// The password of a protected collection or host.
        Item,
    };

    /// Finishes an action: an empty error closes the dialog, any other is shown.
    using Finish = std::function<void(const QString &error)>;
    /// The action, given the current and the new password (each empty when not asked).
    using Action =
        std::function<void(const QString &current, const QString &next, const Finish &finish)>;

    /// @param kind Which passwords are asked.
    /// @param subject Whose password it is.
    /// @param title The window title and heading.
    /// @param text What the dialog is for, shown under the heading; empty for none.
    /// @param button The text of the accepting button.
    /// @param action Runs the change; it may finish later.
    /// @param parent The parent window.
    PasswordDialog(Kind kind, Subject subject, const QString &title, const QString &text,
                   const QString &button, Action action, QWidget *parent = nullptr);

    /// Closes the dialog, except while the action runs.
    void reject() override;

private:
    /// Checks the fields and runs the action.
    void submit();
    /// Shows an error and lets the person try again.
    void showError(const QString &message);

    Kind m_kind;
    Subject m_subject;
    Action m_action;
    QLabel *m_error;
    QLineEdit *m_current = nullptr;
    QLineEdit *m_next = nullptr;
    QLineEdit *m_repeat = nullptr;
    QPushButton *m_accept = nullptr;
    QString m_buttonText;
    bool m_busy = false;
};

/// Registers a security key: the key is chosen among those plugged in, its PIN is asked when it has
/// one, and two touches create a credential and read its secret, which the caller stores — for the
/// app lock or for a protected item. "Require the key's PIN" is on by default.
class SecurityKeyRegisterDialog : public QDialog
{
    Q_OBJECT

public:
    /// Stores a registered key: its name, whether its PIN is required, its credential and salt,
    /// and the secret it produced. An error keeps the dialog open.
    using Add = std::function<core::Result<void>(const QString &name, bool pin,
                                                 const core::securitykey::Registration &,
                                                 const QByteArray &secret)>;

    SecurityKeyRegisterDialog(Add add, QWidget *parent = nullptr);

    /// Closes the dialog, except while the key is being registered.
    void reject() override;

private:
    /// Lists the security keys plugged in.
    void refreshDevices();
    /// Shows the PIN fields the chosen key needs.
    void updatePin();
    /// Registers the key and hands it to the caller to store.
    void add();
    /// Shows an error and lets the person try again.
    void showError(const QString &message);

    Add m_store;
    QLabel *m_error;
    QComboBox *m_device;
    QLineEdit *m_name;
    QLineEdit *m_pin;
    QCheckBox *m_requirePin;
    QLabel *m_status;
    QPushButton *m_add = nullptr;
    bool m_busy = false;
};

} // namespace app
