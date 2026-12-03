#include "app/FormParts.h"
#include "app/HostEditor.h"
#include "app/KeyImportDialog.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>

// The host editor's authentication section and its actions: importing a key, choosing a
// certificate and saving the credentials as an identity. The rest of the editor is in
// HostEditor.cpp.

using namespace Qt::StringLiterals;

namespace app {

QWidget *HostEditor::buildAuthentication()
{
    auto [section, form] = formSection(tr("Authentication"), this);
    m_authSection = section;
    m_useIdentity = new QRadioButton(tr("Saved identity"), section);
    m_useOwn = new QRadioButton(tr("Only for this host"), section);
    m_identity = formCombo(section);
    for (const core::Identity &i : m_library->identities()) {
        m_identity->addItem(ui::icon(u"Profile"_s), i.name + u" — "_s + i.credentials.user, i.id);
    }
    if (m_library->identities().isEmpty()) {
        m_useIdentity->setEnabled(false);
        m_useIdentity->setToolTip(tr("The keychain has no identities yet."));
    }
    form->addRow(m_useIdentity);
    form->addRow(QString(), m_identity);
    form->addRow(m_useOwn);

    m_ownRows = new QWidget(section);
    auto *own = new QFormLayout(m_ownRows);
    own->setContentsMargins(ui::Theme::current()->px(1.6), 0, 0, 0);
    own->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_method = new ui::SegmentedControl(m_ownRows);
    m_method->addOption(tr("Password"), static_cast<int>(core::AuthMethod::Password));
    m_method->addOption(tr("Private key"), static_cast<int>(core::AuthMethod::Key));
    m_method->addOption(tr("Certificate"), static_cast<int>(core::AuthMethod::Certificate));
    m_methodRow = leftAligned(m_method);
    m_user = new QLineEdit(m_ownRows);
    m_password = new QLineEdit(m_ownRows);
    m_password->setEchoMode(QLineEdit::Password);
    m_passwordRow = m_password;
    m_key = formCombo(m_ownRows);
    for (const core::Key &k : m_library->keys()) {
        m_key->addItem(ui::icon(k.type.startsWith(u"sk-") ? u"UsbDrive"_s : u"Key"_s),
                       k.name + u"  "_s + k.type, k.id);
    }
    auto *import = new QPushButton(tr("Import…"), m_ownRows);
    m_keyRow = new QWidget(m_ownRows);
    auto *keyLayout = new QHBoxLayout(m_keyRow);
    keyLayout->setContentsMargins(0, 0, 0, 0);
    keyLayout->addWidget(m_key, 1);
    keyLayout->addWidget(import);
    m_certificateText = new QLabel(tr("None"), m_ownRows);
    m_certificateText->setWordWrap(true);
    ui::setTextRole(m_certificateText, ui::TextRole::Hint);
    auto *chooseCert = new QPushButton(tr("Choose file…"), m_ownRows);
    m_certificateRow = new QWidget(m_ownRows);
    auto *certLayout = new QHBoxLayout(m_certificateRow);
    certLayout->setContentsMargins(0, 0, 0, 0);
    certLayout->addWidget(m_certificateText, 1);
    certLayout->addWidget(chooseCert, 0, Qt::AlignTop);
    m_agent = new QCheckBox(tr("Also try the SSH agent"), m_ownRows);
    auto *saveIdentity = new QPushButton(tr("Save as a new identity…"), m_ownRows);
    saveIdentity->setToolTip(tr("Moves these credentials into the keychain, to share them with "
                                "other hosts"));
    m_saveIdentityRow = leftAligned(saveIdentity);
    own->addRow(tr("Method"), m_methodRow);
    own->addRow(tr("Username"), m_user);
    own->addRow(tr("Password"), m_passwordRow);
    own->addRow(tr("Private key"), m_keyRow);
    own->addRow(tr("Certificate"), m_certificateRow);
    own->addRow(QString(), m_agent);
    own->addRow(QString(), m_saveIdentityRow);
    form->addRow(m_ownRows);

    connect(m_useIdentity, &QRadioButton::toggled, this, &HostEditor::updateVisibility);
    connect(m_method, &ui::SegmentedControl::changed, this, &HostEditor::updateVisibility);
    connect(m_password, &QLineEdit::textEdited, this, [this] { m_passwordEdited = true; });
    connect(import, &QPushButton::clicked, this, &HostEditor::importKey);
    connect(chooseCert, &QPushButton::clicked, this, &HostEditor::chooseCertificate);
    connect(saveIdentity, &QPushButton::clicked, this, &HostEditor::saveAsIdentity);
    return section;
}

void HostEditor::importKey()
{
    KeyImportDialog dialog(m_library, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const core::Key &key = dialog.key();
    m_key->addItem(ui::icon(key.type.startsWith(u"sk-") ? u"UsbDrive"_s : u"Key"_s),
                   key.name + u"  "_s + key.type, key.id);
    m_key->setCurrentIndex(m_key->count() - 1);
}

void HostEditor::chooseCertificate()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Choose a certificate"), QDir::homePath() + u"/.ssh"_s,
        tr("OpenSSH certificates (*-cert.pub);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        showProblem(m_error, tr("The certificate cannot be read."));
        return;
    }
    m_certificate = QString::fromUtf8(file.readAll()).trimmed();
    m_certificateText->setText(certificateText(m_certificate));
}

void HostEditor::saveAsIdentity()
{
    core::Identity identity;
    core::Credentials &c = identity.credentials;
    c.user = m_user->text().trimmed();
    c.method = static_cast<core::AuthMethod>(m_method->value().toInt());
    QString problem;
    QWidget *field = nullptr;
    if (c.method != core::AuthMethod::Password && m_key->currentData().isNull()) {
        problem = tr("Choose a key, or import one.");
        field = m_key;
    } else if (c.method == core::AuthMethod::Certificate && m_certificate.isEmpty()) {
        problem = tr("Choose the certificate file.");
    }
    if (!problem.isEmpty()) {
        showProblem(m_error, problem, field);
        return;
    }
    const QString address = m_address->text().trimmed();
    const QString suggested =
        c.user.isEmpty() || address.isEmpty() ? c.user : c.user + u'@' + address;
    bool ok = false;
    identity.name = QInputDialog::getText(this, tr("Save as a new identity"), tr("Name"),
                                          QLineEdit::Normal, suggested, &ok)
                        .trimmed();
    if (!ok) {
        return;
    }
    if (identity.name.isEmpty()) {
        showProblem(m_error, tr("Enter a name for the identity."));
        return;
    }
    if (c.method == core::AuthMethod::Password) {
        // A password typed now goes with the identity; otherwise the one the host keeps.
        if (m_passwordEdited) {
            c.password = m_password->text();
        } else if (!m_host.id.isEmpty()) {
            c.password = m_library->password(u"host"_s, m_host.id);
        }
    } else {
        c.keyId = m_key->currentData().toString();
        c.certificate = c.method == core::AuthMethod::Certificate ? m_certificate : QString();
        c.useAgent = m_agent->isChecked();
    }
    const core::Result<QString> id = m_library->saveIdentity(identity);
    if (!id) {
        showProblem(m_error, id.error().message.isEmpty() ? tr("The identity cannot be saved.")
                                                          : id.error().message);
        qWarning("Saving an identity failed: %s", qPrintable(id.error().detail));
        return;
    }
    m_identity->addItem(ui::icon(u"Profile"_s), identity.name + u" — "_s + c.user, *id);
    m_identity->setCurrentIndex(m_identity->count() - 1);
    m_useIdentity->setEnabled(true);
    m_useIdentity->setToolTip(QString());
    m_useIdentity->setChecked(true);
    // The password now lives in the identity; the host's own copy goes when the host is saved.
    m_password->clear();
    m_passwordEdited = true;
    m_error->setVisible(false);
    updateVisibility();
}

} // namespace app
