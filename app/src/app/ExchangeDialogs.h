#pragma once

#include <QDialog>
#include <QStringList>

class QCheckBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QTreeWidget;
class QTreeWidgetItem;
class QVBoxLayout;

namespace core {
class Library;
struct ExportScope;
} // namespace core

namespace app {

class Protector;

/// The export dialog: everything or chosen collections, with or without credentials, encrypted with
/// a password unless that is turned off. Locked protected items can be unlocked from it; those
/// unlocked here are locked again when it closes.
class ExportDialog : public QDialog
{
    Q_OBJECT

public:
    ExportDialog(core::Library *library, Protector *protector, QWidget *parent = nullptr);

private:
    /// Rebuilds the collection tree and the list of locked items from the library.
    void refresh();
    /// Updates the summary, the password rows and the warning.
    void updateSummary();
    /// Returns what the choices export.
    core::ExportScope scope() const;
    /// Unlocks a protected item in a dialog of its own.
    void unlock(const QString &id);
    /// Checks the choices, asks where to save, and writes the file.
    void exportFile();
    /// Locks again the items unlocked here.
    void relock();

    core::Library *m_library;
    Protector *m_protector;
    /// The items unlocked from this dialog.
    QStringList m_unlocked;
    /// Set while an unlock dialog runs: the rows it was opened from must not be rebuilt under it.
    bool m_unlocking = false;

    QLabel *m_error;
    QRadioButton *m_everything;
    QRadioButton *m_chosen;
    QTreeWidget *m_tree;
    QLabel *m_summary;
    QFrame *m_lockedBox;
    QVBoxLayout *m_lockedRows;
    QCheckBox *m_credentials;
    QCheckBox *m_encrypt;
    QWidget *m_passwordRows;
    QLineEdit *m_password;
    QLineEdit *m_repeat;
    QFrame *m_warning;
    QPushButton *m_export = nullptr;
};

/// Imports a Termnix export: asks for the file and, when it is encrypted, its password, shows what
/// will be added, imports it and says how it went.
///
/// @param library The library to import into.
/// @param parent The parent window of the dialogs.
void importTermnixExport(core::Library *library, QWidget *parent);

} // namespace app
