#pragma once

#include "core/Model.h"

#include <QList>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QRadioButton;
class QSpinBox;
class QToolButton;

namespace core {
class Library;
}
namespace ui {
class SegmentedControl;
}

namespace app {

class ColourButton;
class IconButton;
class Protector;

/// The host editor, shown in the host's tab: Edit → Cancel/Save.
class HostEditor : public QWidget
{
    Q_OBJECT

public:
    /// Edits a host; a host without id is a new one. @p protector protects it from its
    /// Protection row.
    HostEditor(core::Library *library, Protector *protector, core::Host host,
               QWidget *parent = nullptr);

    /// Returns the id of the edited host; empty for a new host not saved yet.
    QString hostId() const { return m_host.id; }
    /// Returns whether the fields were changed since they were filled.
    bool hasUnsavedChanges() const { return edited(m_host) != m_loaded; }

Q_SIGNALS:
    /// The host was saved under @p id.
    void saved(const QString &id);
    void cancelled();

private:
    /// Builds the sections.
    QWidget *buildGeneral();
    QWidget *buildConnection();
    QWidget *buildAuthentication();
    /// Builds the folded Advanced section: keep-alive and startup command for SSH, the encoding
    /// for SSH and Telnet.
    QWidget *buildAdvanced();
    /// Fills the Advanced section from the host and unfolds it when it holds changed values.
    void loadAdvanced();
    /// Copies the Advanced section and the jump host into @p host.
    void saveAdvanced(core::Host &host) const;
    /// Adds a port forwarding rule (@p index -1) or changes one, in a dialog.
    void editForward(int index);
    /// Lists the port forwarding rules.
    void showForwards();
    /// Fills the fields from the host.
    void load();
    /// Shows the fields of the chosen protocol and sign-in method.
    void updateVisibility();
    /// Returns @p base with what the fields hold, whether or not it can be saved so.
    core::Host edited(const core::Host &base) const;
    /// Validates the fields and saves the host.
    void save();
    /// Imports a private key into the keychain, pasted or from a file, and selects it.
    void importKey();
    /// Reads an OpenSSH certificate file.
    void chooseCertificate();
    /// Moves the host's own credentials into a new identity of the keychain, asking for its name,
    /// and makes the host use it. The host's own password is cleared when the host is saved.
    void saveAsIdentity();
    /// Lists the serial ports found.
    void refreshPorts();

    core::Library *m_library = nullptr;
    Protector *m_protector = nullptr;
    core::Host m_host;
    /// The host as the fields had it once filled.
    core::Host m_loaded;
    QString m_certificate;
    bool m_passwordEdited = false;

    QLabel *m_error = nullptr;
    QLineEdit *m_name = nullptr;
    QComboBox *m_collection = nullptr;
    QPlainTextEdit *m_description = nullptr;
    ColourButton *m_colour = nullptr;
    IconButton *m_icon = nullptr;
    QComboBox *m_scheme = nullptr;
    ui::SegmentedControl *m_protocol = nullptr;
    QFormLayout *m_connectionForm = nullptr;
    /// The fields of the rows shown for SSH and Telnet, and for serial lines.
    QList<QWidget *> m_networkFields;
    QList<QWidget *> m_serialFields;
    QLineEdit *m_address = nullptr;
    QSpinBox *m_port = nullptr;
    QComboBox *m_jumpHost = nullptr;
    QComboBox *m_device = nullptr;
    QComboBox *m_baud = nullptr;
    QComboBox *m_dataBits = nullptr;
    QComboBox *m_parity = nullptr;
    QComboBox *m_stopBits = nullptr;
    QComboBox *m_flow = nullptr;
    ui::SegmentedControl *m_enter = nullptr;
    QCheckBox *m_localEcho = nullptr;
    QFrame *m_authSection = nullptr;
    QRadioButton *m_useIdentity = nullptr;
    QRadioButton *m_useOwn = nullptr;
    QComboBox *m_identity = nullptr;
    QWidget *m_ownRows = nullptr;
    ui::SegmentedControl *m_method = nullptr;
    QWidget *m_methodRow = nullptr;
    QLineEdit *m_user = nullptr;
    QWidget *m_passwordRow = nullptr;
    QLineEdit *m_password = nullptr;
    QWidget *m_keyRow = nullptr;
    QComboBox *m_key = nullptr;
    QWidget *m_certificateRow = nullptr;
    QLabel *m_certificateText = nullptr;
    QCheckBox *m_agent = nullptr;
    QWidget *m_saveIdentityRow = nullptr;
    QFrame *m_advancedSection = nullptr;
    QToolButton *m_advancedToggle = nullptr;
    QWidget *m_advancedBody = nullptr;
    QFormLayout *m_advancedForm = nullptr;
    QWidget *m_keepAliveRow = nullptr;
    QCheckBox *m_keepAliveOn = nullptr;
    QSpinBox *m_keepAlive = nullptr;
    QLineEdit *m_startupCommand = nullptr;
    QComboBox *m_encoding = nullptr;
    /// The port forwarding rules as edited; saved with the host.
    QList<core::Forward> m_forwards;
    QWidget *m_forwardsRow = nullptr;
    QListWidget *m_forwardList = nullptr;
};

} // namespace app
