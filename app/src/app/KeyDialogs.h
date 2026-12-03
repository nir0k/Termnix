#pragma once

#include "core/Model.h"

#include <QDialog>
#include <QStringList>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace core {
class Library;
}
namespace ui {
class SegmentedControl;
}

namespace app {

/// Generates an SSH key pair into the keychain: ED25519 (default) or RSA 4096, with a name and an
/// optional passphrase kept with the key.
///
/// Generate works off the interface thread, stores the key in the library and closes the dialog;
/// the dialog cannot be cancelled meanwhile.
class KeyGenDialog : public QDialog
{
    Q_OBJECT

public:
    explicit KeyGenDialog(core::Library *library, QWidget *parent = nullptr);

    /// Returns the stored key after Generate, with its id and without its secrets.
    const core::Key &key() const { return m_key; }

    /// Closes the dialog, except while the key is being generated.
    void reject() override;

private:
    /// Generates and stores the key.
    void generate();
    /// Shows an error above the fields and lets the person try again.
    void showError(const QString &message);

    core::Library *m_library;
    QLabel *m_error;
    QLineEdit *m_name;
    ui::SegmentedControl *m_kind;
    QLineEdit *m_passphrase;
    QPushButton *m_generate = nullptr;
    bool m_busy = false;
    bool m_nameEdited = false;
    core::Key m_key;
};

/// Imports the SSH keys stored on a security key: the person picks a plugged in key and types its
/// PIN; keys already in the keychain are skipped.
///
/// Import reads the keys off the interface thread, stores the new ones and closes the dialog;
/// the dialog cannot be cancelled meanwhile.
class SecurityKeyDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SecurityKeyDialog(core::Library *library, QWidget *parent = nullptr);

    /// Returns the ids of the keys stored by Import.
    const QStringList &keyIds() const { return m_keyIds; }

    /// Closes the dialog, except while the keys are being read.
    void reject() override;

private:
    /// Lists the security keys plugged in.
    void refreshDevices();
    /// Reads the keys from the chosen security key and stores the new ones.
    void import();
    /// Stores the keys read, skipping those the keychain has, then closes the dialog.
    void store(const QList<core::Key> &keys);
    /// Shows an error above the fields and lets the person try again.
    void showError(const QString &message);

    core::Library *m_library;
    QLabel *m_error;
    QComboBox *m_device;
    QLineEdit *m_pin;
    QLabel *m_status;
    QPushButton *m_import = nullptr;
    bool m_busy = false;
    QStringList m_keyIds;
};

} // namespace app
