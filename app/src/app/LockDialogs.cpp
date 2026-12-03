#include "app/LockDialogs.h"

#include "app/FormParts.h"
#include "app/RunAside.h"
#include "core/AppLock.h"
#include "core/SecurityKey.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// Creates a password field.
QLineEdit *passwordField(QWidget *parent)
{
    auto *field = new QLineEdit(parent);
    field->setEchoMode(QLineEdit::Password);
    return field;
}

/// Creates a hint that wraps.
QLabel *hint(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    ui::setTextRole(label, ui::TextRole::Hint);
    return label;
}

/// What registering a key yields: the registration and the secret, or why it failed.
struct Registered
{
    core::securitykey::Registration registration;
    QByteArray secret;
    core::securitykey::Failure failure;
    bool ok = false;
};

} // namespace

PasswordDialog::PasswordDialog(Kind kind, Subject subject, const QString &title,
                               const QString &text, const QString &button, Action action,
                               QWidget *parent)
    : QDialog(parent)
    , m_kind(kind)
    , m_subject(subject)
    , m_action(std::move(action))
    , m_error(new QLabel(this))
    , m_buttonText(button)
{
    setWindowTitle(title);
    setMinimumWidth(ui::Theme::current()->px(30));
    auto *form = new QFormLayout;
    if (!text.isEmpty()) {
        auto *intro = new QLabel(text, this);
        intro->setWordWrap(true);
        form->addRow(intro);
    }
    const bool master = subject == Subject::Master;
    const QString field = master ? tr("Master password") : tr("Password");
    if (kind != Kind::Set) {
        m_current = passwordField(this);
        form->addRow(field, m_current);
    }
    if (kind != Kind::Confirm) {
        m_next = passwordField(this);
        m_repeat = passwordField(this);
        form->addRow(kind == Kind::Change ? tr("New password") : field, m_next);
        form->addRow(tr("Repeat"), m_repeat);
        form->addRow(
            QString(),
            hint(master ? tr("At least 8 characters. A forgotten master password cannot be "
                             "recovered: without a security key the library can only be reset, "
                             "deleting the saved credentials.")
                        : tr("At least 8 characters. It cannot be recovered or reset, not even "
                             "with the master password. If it is forgotten and no security key of "
                             "the item is at hand, the protected hosts and their credentials can "
                             "only be deleted."),
                 this));
    }
    m_accept = dialogFrame(this, m_error, form, button);
    connect(m_accept, &QPushButton::clicked, this, &PasswordDialog::submit);
}

void PasswordDialog::reject()
{
    if (!m_busy) {
        QDialog::reject();
    }
}

void PasswordDialog::submit()
{
    const QString current = m_current ? m_current->text() : QString();
    const QString next = m_next ? m_next->text() : QString();
    if (m_current && current.isEmpty()) {
        showError(m_subject == Subject::Master ? tr("Enter the master password.")
                                               : tr("Enter the password."));
        m_current->setFocus();
        return;
    }
    if (m_next) {
        if (next.size() < core::applock::MinPasswordLength) {
            showError(tr("The password needs at least 8 characters."));
            m_next->setFocus();
            return;
        }
        if (next != m_repeat->text()) {
            showError(tr("The two passwords differ."));
            m_repeat->setFocus();
            m_repeat->selectAll();
            return;
        }
    }
    m_busy = true;
    m_accept->setEnabled(false);
    m_accept->setText(tr("Working…"));
    m_error->setVisible(false);
    m_action(current, next, [this](const QString &error) {
        m_busy = false;
        if (error.isEmpty()) {
            accept();
        } else {
            showError(error);
        }
    });
}

void PasswordDialog::showError(const QString &message)
{
    m_accept->setEnabled(true);
    m_accept->setText(m_buttonText);
    m_error->setText(message);
    m_error->setVisible(true);
}

SecurityKeyRegisterDialog::SecurityKeyRegisterDialog(Add add, QWidget *parent)
    : QDialog(parent)
    , m_store(std::move(add))
    , m_error(new QLabel(this))
    , m_device(new QComboBox(this))
    , m_name(new QLineEdit(this))
    , m_pin(passwordField(this))
    , m_requirePin(new QCheckBox(tr("Require the key's PIN"), this))
    , m_status(new QLabel(this))
{
    setWindowTitle(tr("Add a security key"));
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
    m_status->setWordWrap(true);
    ui::setTextRole(m_status, ui::TextRole::Muted);
    m_status->setText(tr("When you press Add, touch the key when it blinks, twice: once to "
                         "create its credential for Termnix and once to read its secret."));
    form->addRow(tr("Security key"), deviceRow);
    form->addRow(tr("Name"), m_name);
    form->addRow(tr("PIN"), m_pin);
    form->addRow(QString(), m_requirePin);
    form->addRow(QString(),
                 hint(tr("Without the PIN, anyone holding the key can open Termnix."), this));
    form->addRow(QString(), m_status);
    m_add = dialogFrame(this, m_error, form, tr("Add"));

    connect(refresh, &QToolButton::clicked, this, &SecurityKeyRegisterDialog::refreshDevices);
    connect(m_device, &QComboBox::currentIndexChanged, this, &SecurityKeyRegisterDialog::updatePin);
    connect(m_add, &QPushButton::clicked, this, &SecurityKeyRegisterDialog::add);
    refreshDevices();
}

void SecurityKeyRegisterDialog::reject()
{
    if (!m_busy) {
        QDialog::reject();
    }
}

void SecurityKeyRegisterDialog::refreshDevices()
{
    m_device->clear();
    for (const core::securitykey::Device &device : core::securitykey::devices()) {
        m_device->addItem(ui::icon(u"UsbDrive"_s), device.product,
                          QStringList{device.path, device.hasPin ? u"pin"_s : QString()});
    }
    const bool found = m_device->count() > 0;
    if (!found) {
        m_device->addItem(tr("No security key found — plug one in"));
    }
    m_device->setEnabled(found);
    m_add->setEnabled(found);
    updatePin();
}

void SecurityKeyRegisterDialog::updatePin()
{
    const QStringList device = m_device->currentData().toStringList();
    const bool hasPin = device.value(1) == u"pin";
    m_pin->setEnabled(hasPin);
    m_pin->setPlaceholderText(hasPin ? QString() : tr("The key has no PIN"));
    m_requirePin->setEnabled(hasPin);
    m_requirePin->setChecked(hasPin);
    // The name follows the chosen key until the person types one.
    if (m_name->text().isEmpty() || !m_name->isModified()) {
        m_name->setText(device.isEmpty() ? QString() : m_device->currentText());
    }
}

void SecurityKeyRegisterDialog::add()
{
    const QStringList device = m_device->currentData().toStringList();
    const QString path = device.value(0);
    const bool hasPin = device.value(1) == u"pin";
    const QString name = m_name->text().trimmed();
    if (path.isEmpty()) {
        return;
    }
    if (name.isEmpty()) {
        showError(tr("Enter a name."));
        m_name->setFocus();
        return;
    }
    if (hasPin && m_pin->text().isEmpty()) {
        showError(tr("Enter the key's PIN."));
        m_pin->setFocus();
        return;
    }
    m_busy = true;
    m_add->setEnabled(false);
    m_error->setVisible(false);
    m_status->setText(tr("Touch the key when it blinks, then once more."));
    const QString pin = m_pin->text();
    const bool requirePin = hasPin && m_requirePin->isChecked();
    runAside<Registered>(
        this,
        [path, pin, requirePin] {
            Registered result;
            const auto registration = core::securitykey::registerKey(path, pin);
            if (!registration) {
                result.failure = registration.error();
                return result;
            }
            const auto secret =
                core::securitykey::secret(path, *registration, requirePin ? pin : QString());
            if (!secret) {
                result.failure = secret.error();
                return result;
            }
            result.registration = *registration;
            result.secret = *secret;
            result.ok = true;
            return result;
        },
        [this, name, requirePin](const Registered &result) {
            m_busy = false;
            if (!result.ok) {
                qWarning("Registering a security key failed: %s",
                         qPrintable(result.failure.detail));
                showError(core::securitykey::problemText(result.failure.problem));
                return;
            }
            if (auto added = m_store(name, requirePin, result.registration, result.secret);
                !added) {
                showError(added.error().message);
                return;
            }
            accept();
        });
}

void SecurityKeyRegisterDialog::showError(const QString &message)
{
    m_add->setEnabled(m_device->isEnabled());
    m_status->setText(tr("Touch the key when it blinks, twice."));
    m_error->setText(message);
    m_error->setVisible(true);
}

} // namespace app
