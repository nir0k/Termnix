#include "app/IdentityEditor.h"

#include "app/FormParts.h"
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
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// The largest certificate file read: certificates are a few kilobytes.
constexpr qint64 MaxCertificateSize = qint64{64} * 1024;

} // namespace

IdentityEditor::IdentityEditor(core::Library *library, core::Identity identity, QWidget *parent)
    : QWidget(parent)
    , m_library(library)
    , m_identity(std::move(identity))
    , m_error(new QLabel(this))
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(theme.px(1));

    auto *head = new QHBoxLayout;
    auto *title =
        new QLabel(m_identity.id.isEmpty() ? tr("New identity") : tr("Edit identity"), this);
    ui::setTextRole(title, ui::TextRole::PageTitle);
    auto *cancel = new QPushButton(tr("Cancel"), this);
    auto *save = new QPushButton(ui::icon(u"Save"_s, ui::IconTone::OnPrimary), tr("Save"), this);
    save->setProperty("role", u"primary"_s);
    save->setDefault(true);
    head->addWidget(title, 1);
    head->addWidget(cancel);
    head->addWidget(save);
    column->addLayout(head);
    m_error->setProperty("inlineError", true);
    m_error->setWordWrap(true);
    m_error->setVisible(false);
    column->addWidget(m_error);

    auto [section, form] = formSection(tr("Credentials"), this);
    m_form = form;
    m_name = new QLineEdit(section);
    m_name->setPlaceholderText(tr("For example, deploy at work"));
    m_user = new QLineEdit(section);
    m_method = new ui::SegmentedControl(section);
    m_method->addOption(tr("Password"), static_cast<int>(core::AuthMethod::Password));
    m_method->addOption(tr("Private key"), static_cast<int>(core::AuthMethod::Key));
    m_method->addOption(tr("Certificate"), static_cast<int>(core::AuthMethod::Certificate));
    m_password = new QLineEdit(section);
    m_password->setEchoMode(QLineEdit::Password);
    m_key = new QComboBox(section);
    auto *import = new QPushButton(tr("Import…"), section);
    m_keyRow = new QWidget(section);
    auto *keyLayout = new QHBoxLayout(m_keyRow);
    keyLayout->setContentsMargins(0, 0, 0, 0);
    keyLayout->addWidget(m_key, 1);
    keyLayout->addWidget(import);
    m_certificateText = new QLabel(section);
    m_certificateText->setWordWrap(true);
    ui::setTextRole(m_certificateText, ui::TextRole::Hint);
    auto *chooseCertificate = new QPushButton(tr("Choose file…"), section);
    m_certificateRow = new QWidget(section);
    auto *certificateLayout = new QHBoxLayout(m_certificateRow);
    certificateLayout->setContentsMargins(0, 0, 0, 0);
    certificateLayout->addWidget(m_certificateText, 1);
    certificateLayout->addWidget(chooseCertificate, 0, Qt::AlignTop);
    m_agent = new QCheckBox(tr("Also try the SSH agent"), section);
    form->addRow(tr("Name"), m_name);
    form->addRow(tr("Username"), m_user);
    form->addRow(tr("Method"), leftAligned(m_method));
    form->addRow(tr("Password"), m_password);
    form->addRow(tr("Private key"), m_keyRow);
    form->addRow(tr("Certificate"), m_certificateRow);
    form->addRow(QString(), m_agent);
    section->setMaximumWidth(theme.px(52));
    column->addWidget(section);
    auto *hint = new QLabel(tr("Changes to an identity apply to every host that uses it."), this);
    ui::setTextRole(hint, ui::TextRole::Hint);
    column->addWidget(hint);
    column->addStretch();

    connect(cancel, &QPushButton::clicked, this, &IdentityEditor::cancelled);
    connect(save, &QPushButton::clicked, this, &IdentityEditor::save);
    connect(m_method, &ui::SegmentedControl::changed, this, &IdentityEditor::updateVisibility);
    connect(m_password, &QLineEdit::textEdited, this, [this] { m_passwordEdited = true; });
    connect(import, &QPushButton::clicked, this, &IdentityEditor::importKey);
    connect(chooseCertificate, &QPushButton::clicked, this, &IdentityEditor::chooseCertificate);
    load();
    m_loaded = edited();
}

void IdentityEditor::load()
{
    const core::Credentials &c = m_identity.credentials;
    m_name->setText(m_identity.name);
    m_user->setText(c.user);
    m_method->setValue(static_cast<int>(c.method));
    const bool hasPassword =
        !m_identity.id.isEmpty() &&
        !m_library->password(u"identity"_s, m_identity.id).value_or(QString()).isEmpty();
    m_password->setPlaceholderText(hasPassword ? tr("Stored — type to replace")
                                               : tr("Asked when empty"));
    fillKeys(c.keyId);
    m_certificate = c.certificate;
    m_certificateText->setText(m_certificate.isEmpty() ? tr("None")
                                                       : certificateText(m_certificate));
    m_agent->setChecked(c.useAgent);
    updateVisibility();
    m_name->setFocus();
}

void IdentityEditor::fillKeys(const QString &id)
{
    m_key->clear();
    for (const core::Key &k : m_library->keys()) {
        m_key->addItem(ui::icon(keyGlyph(k.type)), k.name + u"  "_s + k.type, k.id);
    }
    m_key->setCurrentIndex(std::max(0, m_key->findData(id)));
}

void IdentityEditor::updateVisibility()
{
    const auto method = static_cast<core::AuthMethod>(m_method->value().toInt());
    m_form->setRowVisible(m_password, method == core::AuthMethod::Password);
    m_form->setRowVisible(m_keyRow, method != core::AuthMethod::Password);
    m_form->setRowVisible(m_certificateRow, method == core::AuthMethod::Certificate);
    m_form->setRowVisible(m_agent, method != core::AuthMethod::Password);
}

void IdentityEditor::importKey()
{
    KeyImportDialog dialog(m_library, this);
    if (dialog.exec() == QDialog::Accepted) {
        fillKeys(dialog.key().id);
    }
}

void IdentityEditor::chooseCertificate()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Choose a certificate"), QDir::homePath() + u"/.ssh"_s,
        tr("OpenSSH certificates (*-cert.pub);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaxCertificateSize) {
        showProblem(m_error, tr("The certificate cannot be read."));
        return;
    }
    m_certificate = QString::fromUtf8(file.readAll()).trimmed();
    m_certificateText->setText(certificateText(m_certificate));
    m_error->setVisible(false);
}

core::Identity IdentityEditor::edited() const
{
    core::Identity identity = m_identity;
    identity.name = m_name->text().trimmed();
    core::Credentials &c = identity.credentials;
    c.user = m_user->text().trimmed();
    c.method = static_cast<core::AuthMethod>(m_method->value().toInt());
    if (identity.name.isEmpty()) {
        identity.name = c.user;
    }
    c.keyId = c.method == core::AuthMethod::Password ? QString() : m_key->currentData().toString();
    c.certificate = c.method == core::AuthMethod::Certificate ? m_certificate : QString();
    c.useAgent = m_agent->isChecked();
    c.password = m_passwordEdited ? std::optional<QString>(m_password->text()) : std::nullopt;
    return identity;
}

void IdentityEditor::save()
{
    const core::Identity identity = edited();
    const core::AuthMethod method = identity.credentials.method;
    QString problem;
    QWidget *field = nullptr;
    if (identity.name.isEmpty()) {
        problem = tr("Enter a name or a username.");
        field = m_name;
    } else if (method != core::AuthMethod::Password && m_key->currentData().isNull()) {
        problem = tr("Choose a key, or import one.");
        field = m_key;
    } else if (method == core::AuthMethod::Certificate && m_certificate.isEmpty()) {
        problem = tr("Choose the certificate file.");
    }
    if (!problem.isEmpty()) {
        showProblem(m_error, problem, field);
        return;
    }
    const core::Result<QString> id = m_library->saveIdentity(identity);
    if (!id) {
        showProblem(m_error, id.error().message.isEmpty() ? tr("The identity cannot be saved.")
                                                          : id.error().message);
        qWarning("Saving an identity failed: %s", qPrintable(id.error().detail));
        return;
    }
    m_identity.id = *id;
    Q_EMIT saved(*id);
}

} // namespace app
