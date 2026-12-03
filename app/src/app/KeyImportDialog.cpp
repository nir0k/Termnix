#include "app/KeyImportDialog.h"

#include "app/FormParts.h"
#include "core/KeyFile.h"
#include "core/Library.h"
#include "ui/Theme.h"

#include <QClipboard>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// The largest key file read: private keys are a few kilobytes, RSA 16384 included.
constexpr qint64 MaxKeyFileSize = qint64{64} * 1024;

} // namespace

KeyImportDialog::KeyImportDialog(core::Library *library, QWidget *parent)
    : QDialog(parent)
    , m_library(library)
    , m_error(new QLabel(this))
    , m_form(new QFormLayout)
    , m_name(new QLineEdit(this))
    , m_text(new QPlainTextEdit(this))
    , m_passphraseRow(new QWidget(this))
    , m_passphrase(new QLineEdit(m_passphraseRow))
{
    setWindowTitle(tr("Import a private key"));
    const ui::Theme &theme = *ui::Theme::current();
    setMinimumWidth(theme.px(36));
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(theme.px(0.75));
    auto *title = new QLabel(windowTitle(), this);
    ui::setTextRole(title, ui::TextRole::SectionTitle);
    layout->addWidget(title);
    m_error->setProperty("inlineError", true);
    m_error->setWordWrap(true);
    m_error->setVisible(false);
    layout->addWidget(m_error);

    auto *form = m_form;
    form->setHorizontalSpacing(theme.px(1));
    form->setVerticalSpacing(theme.px(0.6));
    m_name->setPlaceholderText(tr("Optional: named after the file or the key"));
    form->addRow(tr("Name"), m_name);

    auto *keyColumn = new QWidget(this);
    auto *keyLayout = new QVBoxLayout(keyColumn);
    keyLayout->setContentsMargins(0, 0, 0, 0);
    keyLayout->setSpacing(theme.px(0.4));
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_text->setPlaceholderText(
        tr("Paste the private key here: -----BEGIN OPENSSH PRIVATE KEY----- …"));
    m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_text->setTabChangesFocus(true);
    // The style sheet gives this field the height of about eight lines.
    m_text->setProperty("keyText", true);
    auto *fromFile = new QPushButton(tr("From file…"), keyColumn);
    auto *formats =
        new QLabel(tr("OpenSSH or PEM. The key is kept encrypted in the library."), keyColumn);
    formats->setWordWrap(true);
    ui::setTextRole(formats, ui::TextRole::Hint);
    auto *below = new QHBoxLayout;
    below->addWidget(formats, 1);
    below->addWidget(fromFile, 0, Qt::AlignTop);
    keyLayout->addWidget(m_text);
    keyLayout->addLayout(below);
    form->addRow(tr("Private key"), keyColumn);

    auto *passphraseLayout = new QVBoxLayout(m_passphraseRow);
    passphraseLayout->setContentsMargins(0, 0, 0, 0);
    m_passphrase->setEchoMode(QLineEdit::Password);
    m_passphrase->setPlaceholderText(tr("The key is encrypted"));
    passphraseLayout->addWidget(m_passphrase);
    form->addRow(tr("Passphrase"), m_passphraseRow);
    layout->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Save, this);
    // The box has polished its buttons already; the new role needs a fresh polish.
    QPushButton *saveButton = buttons->button(QDialogButtonBox::Save);
    saveButton->setProperty("role", u"primary"_s);
    saveButton->style()->unpolish(saveButton);
    saveButton->style()->polish(saveButton);
    layout->addWidget(buttons);

    // A key copied just before opening the dialog is the usual case of pasting.
    const QString clipboard = QGuiApplication::clipboard()->text();
    if (clipboard.contains(u"PRIVATE KEY-----"_s)) {
        m_text->setPlainText(clipboard.trimmed());
    }
    updatePassphrase();

    connect(m_text, &QPlainTextEdit::textChanged, this, &KeyImportDialog::updatePassphrase);
    connect(fromFile, &QPushButton::clicked, this, &KeyImportDialog::chooseFile);
    connect(buttons, &QDialogButtonBox::accepted, this, &KeyImportDialog::save);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void KeyImportDialog::chooseFile()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Import a private key"),
                                                      QDir::homePath() + u"/.ssh"_s);
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        showError(tr("The key file cannot be read."));
        return;
    }
    if (file.size() > MaxKeyFileSize) {
        showError(tr("The file is too large for a private key."));
        return;
    }
    m_text->setPlainText(QString::fromUtf8(file.readAll()).trimmed());
    m_name->setText(QFileInfo(path).fileName());
    m_error->setVisible(false);
}

void KeyImportDialog::updatePassphrase()
{
    const bool encrypted = core::isEncryptedKey(m_text->toPlainText().toUtf8());
    m_form->setRowVisible(m_passphraseRow, encrypted);
    if (!encrypted) {
        m_passphrase->clear();
    }
}

void KeyImportDialog::save()
{
    const QString name = m_name->text().trimmed();
    if (m_text->toPlainText().trimmed().isEmpty()) {
        showError(tr("Paste a private key or choose its file."));
        m_text->setFocus();
        return;
    }
    core::Result<core::Key> key =
        core::readKey(m_text->toPlainText().toUtf8(), name, m_passphrase->text());
    if (!key) {
        showError(key.error().message);
        if (core::needsPassphrase(key.error())) {
            m_passphrase->setFocus();
            m_passphrase->selectAll();
        }
        return;
    }
    if (name.isEmpty()) {
        // Without a name the key is called after its type and the start of its fingerprint,
        // such as "ED25519 Udn/uxgp"; it can be renamed in the keychain.
        key->name = keyTypeText(key->type) + u' ' +
                    core::fingerprint(key->publicKey).section(u':', 1).left(8);
    }
    const core::Result<QString> id = m_library->saveKey(*key);
    if (!id) {
        showError(id.error().message);
        return;
    }
    m_key = *key;
    m_key.id = *id;
    m_key.privateKey.reset();
    m_key.passphrase.reset();
    accept();
}

void KeyImportDialog::showError(const QString &message)
{
    m_error->setText(message);
    m_error->setVisible(true);
}

} // namespace app
