#include "app/KeyDialogs.h"

#include "app/FormParts.h"
#include "app/RunAside.h"
#include "core/KeyFile.h"
#include "core/Library.h"
#include "core/SecurityKey.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// Returns the usual file name of a key of a kind, offered as its name.
QString defaultKeyName(core::KeyKind kind)
{
    return kind == core::KeyKind::Rsa4096 ? u"id_rsa"_s : u"id_ed25519"_s;
}

} // namespace

KeyGenDialog::KeyGenDialog(core::Library *library, QWidget *parent)
    : QDialog(parent)
    , m_library(library)
    , m_error(new QLabel(this))
    , m_name(new QLineEdit(this))
    , m_kind(new ui::SegmentedControl(this))
    , m_passphrase(new QLineEdit(this))
{
    setWindowTitle(tr("Generate an SSH key"));
    setMinimumWidth(ui::Theme::current()->px(32));
    auto *form = new QFormLayout;
    m_kind->addOption(u"ED25519"_s, static_cast<int>(core::KeyKind::Ed25519));
    m_kind->addOption(u"RSA 4096"_s, static_cast<int>(core::KeyKind::Rsa4096));
    m_kind->setValue(static_cast<int>(core::KeyKind::Ed25519));
    m_name->setText(defaultKeyName(core::KeyKind::Ed25519));
    m_passphrase->setEchoMode(QLineEdit::Password);
    m_passphrase->setPlaceholderText(tr("Optional"));
    auto *hint = new QLabel(tr("Kept in the keychain, so you do not type it on connect."), this);
    hint->setWordWrap(true);
    ui::setTextRole(hint, ui::TextRole::Hint);
    auto *kindRow = new QWidget(this);
    auto *kindLayout = new QHBoxLayout(kindRow);
    kindLayout->setContentsMargins(0, 0, 0, 0);
    kindLayout->addWidget(m_kind);
    kindLayout->addStretch();
    form->addRow(tr("Name"), m_name);
    form->addRow(tr("Type"), kindRow);
    form->addRow(tr("Passphrase"), m_passphrase);
    form->addRow(QString(), hint);
    m_generate = dialogFrame(this, m_error, form, tr("Generate"));

    connect(m_name, &QLineEdit::textEdited, this, [this] { m_nameEdited = true; });
    connect(m_kind, &ui::SegmentedControl::changed, this, [this](const QVariant &value) {
        if (!m_nameEdited) {
            m_name->setText(defaultKeyName(static_cast<core::KeyKind>(value.toInt())));
        }
    });
    connect(m_generate, &QPushButton::clicked, this, &KeyGenDialog::generate);
}

void KeyGenDialog::reject()
{
    if (!m_busy) {
        QDialog::reject();
    }
}

void KeyGenDialog::generate()
{
    const QString name = m_name->text().trimmed();
    if (name.isEmpty()) {
        showProblem(m_error, tr("Enter a name."), m_name);
        return;
    }
    m_busy = true;
    m_generate->setEnabled(false);
    m_generate->setText(tr("Generating…"));
    m_error->setVisible(false);
    const auto kind = static_cast<core::KeyKind>(m_kind->value().toInt());
    const QString passphrase = m_passphrase->text();
    runAside<core::Result<core::Key>>(
        this, [kind, name, passphrase] { return core::generateKey(kind, name, passphrase); },
        [this](core::Result<core::Key> key) {
            m_busy = false;
            if (!key) {
                qWarning("Generating a key failed: %s", qPrintable(key.error().detail));
                showError(key.error().message);
                return;
            }
            const core::Result<QString> id = m_library->saveKey(*key);
            if (!id) {
                qWarning("Saving a key failed: %s", qPrintable(id.error().detail));
                showError(id.error().message);
                return;
            }
            m_key = *key;
            m_key.id = *id;
            m_key.privateKey.reset();
            m_key.passphrase.reset();
            accept();
        });
}

void KeyGenDialog::showError(const QString &message)
{
    m_generate->setEnabled(true);
    m_generate->setText(tr("Generate"));
    m_error->setText(message);
    m_error->setVisible(true);
}

SecurityKeyDialog::SecurityKeyDialog(core::Library *library, QWidget *parent)
    : QDialog(parent)
    , m_library(library)
    , m_error(new QLabel(this))
    , m_device(new QComboBox(this))
    , m_pin(new QLineEdit(this))
    , m_status(new QLabel(this))
{
    setWindowTitle(tr("Import from a security key"));
    setMinimumWidth(ui::Theme::current()->px(32));
    auto *form = new QFormLayout;
    auto *refresh = new QToolButton(this);
    refresh->setIcon(ui::icon(u"Refresh"_s));
    refresh->setToolTip(tr("Look for security keys again"));
    auto *deviceRow = new QWidget(this);
    auto *deviceLayout = new QHBoxLayout(deviceRow);
    deviceLayout->setContentsMargins(0, 0, 0, 0);
    deviceLayout->addWidget(m_device, 1);
    deviceLayout->addWidget(refresh);
    m_pin->setEchoMode(QLineEdit::Password);
    m_pin->setPlaceholderText(tr("The security key's PIN"));
    auto *hint = new QLabel(tr("Reads the SSH keys stored on the security key, such as those "
                               "made with ssh-keygen -O resident. The private keys stay on it."),
                            this);
    hint->setWordWrap(true);
    ui::setTextRole(hint, ui::TextRole::Hint);
    m_status->setWordWrap(true);
    m_status->setVisible(false);
    ui::setTextRole(m_status, ui::TextRole::Muted);
    form->addRow(tr("Security key"), deviceRow);
    form->addRow(tr("PIN"), m_pin);
    form->addRow(QString(), hint);
    form->addRow(QString(), m_status);
    m_import = dialogFrame(this, m_error, form, tr("Import"));

    connect(refresh, &QToolButton::clicked, this, &SecurityKeyDialog::refreshDevices);
    connect(m_import, &QPushButton::clicked, this, &SecurityKeyDialog::import);
    refreshDevices();
}

void SecurityKeyDialog::reject()
{
    if (!m_busy) {
        QDialog::reject();
    }
}

void SecurityKeyDialog::refreshDevices()
{
    m_device->clear();
    for (const core::securitykey::Device &device : core::securitykey::devices()) {
        m_device->addItem(ui::icon(u"UsbDrive"_s), device.product, device.path);
    }
    const bool found = m_device->count() > 0;
    if (!found) {
        m_device->addItem(tr("No security key found — plug one in"));
    }
    m_device->setEnabled(found);
    m_import->setEnabled(found);
}

void SecurityKeyDialog::import()
{
    const QString device = m_device->currentData().toString();
    const QString product = m_device->currentText();
    if (device.isEmpty()) {
        return;
    }
    if (m_pin->text().isEmpty()) {
        showError(tr("Enter the security key's PIN."));
        m_pin->setFocus();
        return;
    }
    m_busy = true;
    m_import->setEnabled(false);
    m_error->setVisible(false);
    m_status->setText(tr("Reading the keys from %1…").arg(product));
    m_status->setVisible(true);
    const QString pin = m_pin->text();
    runAside<core::Result<QList<core::Key>>>(
        this, [device, pin] { return core::readSecurityKeyKeys(device, pin); },
        [this, product](core::Result<QList<core::Key>> keys) {
            m_busy = false;
            m_status->setVisible(false);
            if (!keys) {
                qWarning("Reading a security key failed: %s", qPrintable(keys.error().detail));
                showError(keys.error().message);
                return;
            }
            QList<core::Key> named = *keys;
            for (core::Key &k : named) {
                // The application is `ssh:` with an optional name, such as `ssh:github`.
                const QString label = k.name.startsWith(u"ssh:") ? k.name.mid(4) : k.name;
                k.name = label.isEmpty() ? product : label + u" · "_s + product;
            }
            store(named);
        });
}

void SecurityKeyDialog::store(const QList<core::Key> &keys)
{
    if (keys.isEmpty()) {
        showError(tr("The security key holds no SSH keys."));
        return;
    }
    for (const core::Key &k : keys) {
        if (std::ranges::any_of(m_library->keys(), [&](const core::Key &known) {
                return known.publicKey == k.publicKey;
            })) {
            continue;
        }
        const core::Result<QString> id = m_library->saveKey(k);
        if (!id) {
            qWarning("Saving a key failed: %s", qPrintable(id.error().detail));
            showError(id.error().message);
            return;
        }
        m_keyIds.append(*id);
    }
    if (m_keyIds.isEmpty()) {
        showError(tr("The keys of this security key are in the keychain already."));
        return;
    }
    accept();
}

void SecurityKeyDialog::showError(const QString &message)
{
    m_import->setEnabled(m_device->isEnabled());
    m_error->setText(message);
    m_error->setVisible(true);
}

} // namespace app
