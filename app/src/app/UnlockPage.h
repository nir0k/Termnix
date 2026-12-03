#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;

namespace app {

class Protector;
class SecurityKeyStep;

/// The page of a locked protected collection or host: its name, what the password opens, the
/// password field, a security key of the item when it has one, and the deletion of the item with
/// everything it protects when the password is lost.
class UnlockPage : public QWidget
{
    Q_OBJECT

public:
    explicit UnlockPage(Protector *protector, QWidget *parent = nullptr);

    /// Shows the unlock form of a protected collection or host.
    void showItem(const QString &id);
    /// Replaces the hint on how long the item stays unlocked, and hides the deletion: for an
    /// unlock that lasts only while something is done, such as an export.
    void setTemporary(const QString &hint);

private:
    /// Unlocks with the password.
    void unlock();
    /// Goes on to a security key of the item.
    void useKey();
    /// Shows the password step.
    void showPassword();
    /// Deletes the item with everything it protects, after asking.
    void deleteItem();
    /// Shows an error under the title.
    void showError(const QString &message);
    /// Disables the controls while an operation runs.
    void setBusy(bool busy);

    Protector *m_protector;
    QString m_id;
    QLabel *m_title;
    QLabel *m_text;
    QLabel *m_error;
    QWidget *m_passwordPage;
    QLineEdit *m_password;
    QPushButton *m_unlock;
    QPushButton *m_useKey;
    SecurityKeyStep *m_key;
    QLabel *m_hint;
    QPushButton *m_delete;
};

/// Asks in a dialog to unlock a protected collection or host: its unlock form, without the
/// deletion, and a button that gives up.
///
/// @param protector The protected items.
/// @param id The locked item.
/// @param hint Replaces the form's hint on how long the item stays unlocked.
/// @param giveUp The text of the button that closes the dialog without unlocking, such as "Skip".
/// @param parent The window the dialog belongs to.
/// @return Whether the item is unlocked when the dialog closes.
bool askUnlock(Protector *protector, const QString &id, const QString &hint, const QString &giveUp,
               QWidget *parent);

} // namespace app
