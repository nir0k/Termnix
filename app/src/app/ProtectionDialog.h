#pragma once

#include <QDialog>

class QVBoxLayout;

namespace app {

class Protector;

/// Asks for a password and protects an item with it.
///
/// @param protector Protects the item.
/// @param id The collection or host.
/// @param parent The parent window of the dialog.
void protectItem(Protector *protector, const QString &id, QWidget *parent);

/// Creates the Protection row of an editor: what protects the item, and Protect… or Protection…; it
/// follows the library.
///
/// @param protector Protects the item.
/// @param id The collection or host; empty for one not saved yet, which cannot be protected.
/// @param parent The parent widget.
QWidget *protectionRow(Protector *protector, const QString &id, QWidget *parent);

/// The protection of an unlocked collection or host: its password, the security keys that also
/// unlock it, and removing the protection. Every change applies at once; the dialog follows the
/// library.
class ProtectionDialog : public QDialog
{
    Q_OBJECT

public:
    ProtectionDialog(Protector *protector, const QString &id, QWidget *parent = nullptr);

private:
    /// Builds the content again from the item's protection.
    void rebuild();
    /// Asks for a new password and sets it.
    void changePassword();
    /// Registers a security key and adds it to the item.
    void addKey();
    /// Removes the protection after asking.
    void unprotect();

    Protector *m_protector;
    QString m_id;
    QVBoxLayout *m_layout;
    QWidget *m_content = nullptr;
};

} // namespace app
