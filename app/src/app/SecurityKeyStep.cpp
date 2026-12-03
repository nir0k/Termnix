#include "app/SecurityKeyStep.h"

#include "app/RunAside.h"
#include "core/SecurityKey.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include <expected>
#include <optional>

using namespace Qt::StringLiterals;

namespace app {

SecurityKeyStep::SecurityKeyStep(const QString &backText, QWidget *parent)
    : QWidget(parent)
    , m_title(new QLabel(this))
    , m_hint(new QLabel(this))
    , m_pin(new QLineEdit(this))
    , m_action(new QPushButton(this))
    , m_back(new QPushButton(backText, this))
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(theme.px(0.6));
    auto *glyph = new QLabel(this);
    const int size = theme.px(2.5);
    glyph->setPixmap(ui::icon(u"UsbDrive"_s).pixmap(size, size));
    m_title->setAlignment(Qt::AlignCenter);
    m_title->setWordWrap(true);
    ui::setTextRole(m_title, ui::TextRole::Label);
    m_hint->setAlignment(Qt::AlignCenter);
    m_hint->setWordWrap(true);
    ui::setTextRole(m_hint, ui::TextRole::Hint);
    m_pin->setEchoMode(QLineEdit::Password);
    m_pin->setPlaceholderText(tr("Security key PIN"));
    m_action->setProperty("role", u"primary"_s);
    layout->addWidget(glyph, 0, Qt::AlignHCenter);
    for (QWidget *w : std::initializer_list<QWidget *>{m_title, m_hint, m_pin, m_action, m_back}) {
        layout->addWidget(w);
    }
    connect(m_pin, &QLineEdit::returnPressed, this, &SecurityKeyStep::touch);
    connect(m_action, &QPushButton::clicked, this, [this] {
        // Without a key found the button looks again; with one, it goes on with the PIN.
        if (m_path.isEmpty()) {
            start(m_candidates);
        } else {
            touch();
        }
    });
    connect(m_back, &QPushButton::clicked, this, &SecurityKeyStep::back);
}

void SecurityKeyStep::start(const QList<Candidate> &candidates)
{
    m_candidates = candidates;
    m_path.clear();
    m_pin->clear();
    showStep(tr("Looking for your security key…"), QString(), false, false);
    setBusy(true);
    QList<QByteArray> credentials;
    for (const Candidate &c : candidates) {
        credentials.append(c.credentialId);
    }
    runAside<std::optional<core::securitykey::Located>>(
        this, [credentials] { return core::securitykey::locate(credentials); },
        [this](const std::optional<core::securitykey::Located> &found) {
            setBusy(false);
            if (!found) {
                showStep(tr("Plug in a registered security key"), tr("Then try again."), false,
                         true);
                return;
            }
            m_path = found->path;
            m_found = m_candidates.at(found->index);
            if (m_found.pin) {
                showStep(tr("Enter the PIN of %1").arg(m_found.name), QString(), true, false);
            } else {
                touch();
            }
        });
}

void SecurityKeyStep::touch()
{
    if (m_path.isEmpty() || m_busy) {
        return;
    }
    if (m_found.pin && m_pin->text().isEmpty()) {
        Q_EMIT failed(tr("Enter the security key's PIN."));
        return;
    }
    showStep(tr("Touch your security key"), tr("%1 · blinking").arg(m_found.name), false, false);
    setBusy(true);
    const QString path = m_path;
    const core::securitykey::Registration registration{.credentialId = m_found.credentialId,
                                                       .salt = m_found.hmacSalt};
    const QString pin = m_found.pin ? m_pin->text() : QString();
    runAside<std::expected<QByteArray, core::securitykey::Failure>>(
        this,
        [path, registration, pin] { return core::securitykey::secret(path, registration, pin); },
        [this](const std::expected<QByteArray, core::securitykey::Failure> &secret) {
            setBusy(false);
            if (!secret) {
                qWarning("Reading a security key failed: %s", qPrintable(secret.error().detail));
                fail(core::securitykey::problemText(secret.error().problem));
                return;
            }
            Q_EMIT secretRead(m_found.id, *secret);
        });
}

void SecurityKeyStep::fail(const QString &message)
{
    Q_EMIT failed(message);
    if (m_found.pin && !m_path.isEmpty()) {
        showStep(tr("Enter the PIN of %1").arg(m_found.name), QString(), true, false);
        m_pin->selectAll();
    } else {
        m_path.clear();
        showStep(tr("Touch your security key"), QString(), false, true);
    }
}

void SecurityKeyStep::showStep(const QString &title, const QString &hint, bool pin, bool retry)
{
    m_title->setText(title);
    m_hint->setText(hint);
    m_hint->setVisible(!hint.isEmpty());
    m_pin->setVisible(pin);
    m_action->setVisible(pin || retry);
    m_action->setText(retry ? tr("Try again") : tr("Continue"));
    if (pin) {
        m_pin->setFocus();
    }
}

void SecurityKeyStep::setBusy(bool busy)
{
    m_busy = busy;
    for (QWidget *w : std::initializer_list<QWidget *>{m_pin, m_action, m_back}) {
        w->setEnabled(!busy);
    }
}

} // namespace app
