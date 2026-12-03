#pragma once

#include "core/Model.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;

namespace core {
class Library;
}
namespace ui {
class SegmentedControl;
}

namespace app {

/// The editor of an identity, shown on the keychain's page in place of the identity: Edit →
/// Cancel/Save, like the host editor. An identity keeps a name, a username and one sign-in method
/// with its password, key or certificate.
class IdentityEditor : public QWidget
{
    Q_OBJECT

public:
    /// Edits an identity; an identity without id is a new one.
    IdentityEditor(core::Library *library, core::Identity identity, QWidget *parent = nullptr);

    /// Returns the id of the edited identity; empty for a new one not saved yet.
    QString identityId() const { return m_identity.id; }
    /// Returns whether the fields were changed since they were filled.
    bool hasUnsavedChanges() const { return edited() != m_loaded; }

Q_SIGNALS:
    /// The identity was saved under @p id.
    void saved(const QString &id);
    void cancelled();

private:
    /// Fills the fields from the identity.
    void load();
    /// Shows the rows of the chosen sign-in method.
    void updateVisibility();
    /// Lists the keys of the keychain, selecting @p id.
    void fillKeys(const QString &id);
    /// Imports a private key into the keychain, pasted or from a file, and selects it.
    void importKey();
    /// Reads an OpenSSH certificate file.
    void chooseCertificate();
    /// Returns the identity as the fields have it, whether or not it can be saved so.
    core::Identity edited() const;
    /// Validates the fields and saves the identity.
    void save();

    core::Library *m_library;
    core::Identity m_identity;
    /// The identity as the fields had it once filled.
    core::Identity m_loaded;
    QString m_certificate;
    bool m_passwordEdited = false;

    QLabel *m_error;
    QFormLayout *m_form = nullptr;
    QLineEdit *m_name = nullptr;
    QLineEdit *m_user = nullptr;
    ui::SegmentedControl *m_method = nullptr;
    QLineEdit *m_password = nullptr;
    QWidget *m_keyRow = nullptr;
    QComboBox *m_key = nullptr;
    QWidget *m_certificateRow = nullptr;
    QLabel *m_certificateText = nullptr;
    QCheckBox *m_agent = nullptr;
};

} // namespace app
