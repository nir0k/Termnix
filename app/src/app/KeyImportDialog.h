#pragma once

#include "core/Model.h"

#include <QDialog>

class QFormLayout;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QWidget;

namespace core {
class Library;
}

namespace app {

/// Imports a private key into the keychain: its text pasted, or read from a file, and for an
/// encrypted key its passphrase. The name is optional: a key read from a file is named after the
/// file, a pasted one after its type and fingerprint.
///
/// A private key already on the clipboard is filled in when the dialog opens. Save checks the
/// key, stores it in the library and closes the dialog.
class KeyImportDialog : public QDialog
{
    Q_OBJECT

public:
    explicit KeyImportDialog(core::Library *library, QWidget *parent = nullptr);

    /// Returns the stored key after Save, with its id and without its secrets.
    const core::Key &key() const { return m_key; }

private:
    /// Fills the text and the name from a key file the person chooses.
    void chooseFile();
    /// Shows the passphrase row when the text is an encrypted key.
    void updatePassphrase();
    /// Checks and stores the key, then closes the dialog; shows the reason when it cannot.
    void save();
    /// Shows an error above the fields.
    void showError(const QString &message);

    core::Library *m_library;
    QLabel *m_error;
    QFormLayout *m_form;
    QLineEdit *m_name;
    QPlainTextEdit *m_text;
    QWidget *m_passphraseRow;
    QLineEdit *m_passphrase;
    core::Key m_key;
};

} // namespace app
