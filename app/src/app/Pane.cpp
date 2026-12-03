#include "app/Pane.h"

#include "app/Pickers.h"
#include "app/Settings.h"
#include "app/Shortcuts.h"
#include "core/Connector.h"
#include "core/Library.h"
#include "core/SerialConnection.h"
#include "core/SshConnection.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// How long an attempt waits for the library to be unlocked before it looks again.
constexpr int UnlockWaitMs = 5000;

} // namespace

Pane::Pane(core::Host host, core::Library *library, QWidget *parent)
    : QWidget(parent)
    , m_host(std::move(host))
    , m_library(library)
    , m_view(new terminal::TerminalView(this))
    , m_header(new QWidget(this))
    , m_dot(new QLabel(m_header))
    , m_maximize(new QToolButton(m_header))
    , m_bar(new QFrame(this))
    , m_barText(new QLabel(m_bar))
    , m_barAction(new QPushButton(m_bar))
    , m_barPassword(new QPushButton(m_bar))
    , m_barEdit(new QPushButton(m_bar))
    , m_name(new QLabel(m_host.name, m_header))
    , m_address(new QLabel(m_header))
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_header->setProperty("paneHeader", true);
    m_header->setAttribute(Qt::WA_StyledBackground);
    auto *head = new QHBoxLayout(m_header);
    head->setContentsMargins(theme.px(0.6), theme.px(0.15), theme.px(0.3), theme.px(0.15));
    head->setSpacing(theme.px(0.4));
    auto *glyph = new QLabel(m_header);
    const int iconSize = theme.px(1.0);
    const auto showGlyph = [this, glyph, iconSize] {
        glyph->setPixmap(
            itemIcon(m_host.icon, m_library ? m_library->hostColor(m_host) : m_host.color)
                .pixmap(iconSize, iconSize));
        updateHeader();
    };
    showGlyph();
    connect(ui::Theme::current(), &ui::Theme::changed, glyph, showGlyph);
    ui::setTextRole(m_name, ui::TextRole::Label);
    ui::setTextRole(m_address, ui::TextRole::Hint);
    auto *close = new QToolButton(m_header);
    close->setIcon(ui::icon(QStringLiteral("Close")));
    close->setObjectName(QStringLiteral("closePane"));
    head->addWidget(m_dot);
    head->addWidget(glyph);
    head->addWidget(m_name);
    head->addWidget(m_address, 1);
    head->addWidget(m_maximize);
    head->addWidget(close);
    m_header->setVisible(false);
    setMaximized(false);
    connect(Shortcuts::current(), &Shortcuts::changed, this, [this] { setMaximized(m_maximized); });

    buildBar();
    layout->addWidget(m_header);
    layout->addWidget(m_bar);
    layout->addWidget(buildFindBar());
    layout->addWidget(m_view, 1);

    retranslate();
    m_view->installEventFilter(this);
    connect(m_view, &terminal::TerminalView::dataToSend, this, &Pane::onTyped);
    connect(m_view, &terminal::TerminalView::reportToSend, this, [this](const QByteArray &bytes) {
        // Only this session asked for it: it never goes to other panes, nor into an answer.
        if (!m_prompt) {
            write(bytes);
        }
    });
    connect(m_view, &terminal::TerminalView::bell, this, &Pane::bellRang);
    connect(m_view, &terminal::TerminalView::linkActivated, this,
            [](const QUrl &url) { QDesktopServices::openUrl(url); });
    connect(close, &QToolButton::clicked, this, &Pane::closeRequested);
    connect(m_maximize, &QToolButton::clicked, this, &Pane::maximizeRequested);
    if (m_library) {
        // A session waiting for a jump host to be unlocked connects once it is.
        connect(m_library, &core::Library::changed, this, [this] {
            if (!m_lockedItem.isEmpty() && m_library->isUnlocked(m_lockedItem)) {
                reconnect();
            }
            applyScheme();
        });
    }
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, [this] { connectAgain(m_askPassword); });
    m_keepAlive = m_host.keepAlive;
    open();
}

void Pane::buildBar()
{
    const ui::Theme &theme = *ui::Theme::current();
    m_bar->setProperty("bannerBar", u"info"_s);
    auto *bar = new QHBoxLayout(m_bar);
    bar->setContentsMargins(theme.px(1), theme.px(0.4), theme.px(1), theme.px(0.4));
    m_barText->setWordWrap(true);
    // It may show what a server says.
    m_barText->setTextFormat(Qt::PlainText);
    bar->addWidget(m_barText, 1);
    bar->addWidget(m_barPassword);
    bar->addWidget(m_barEdit);
    bar->addWidget(m_barAction);
    m_bar->setVisible(false);
    connect(m_barAction, &QPushButton::clicked, this, [this] {
        if (m_lockedItem.isEmpty()) {
            reconnect();
        } else {
            Q_EMIT unlockRequested(m_lockedItem);
        }
    });
    connect(m_barPassword, &QPushButton::clicked, this, &Pane::enterPassword);
    connect(m_barEdit, &QPushButton::clicked, this, [this] { Q_EMIT editRequested(m_host.id); });
}

Pane::~Pane()
{
    m_closing = true;
    if (m_connection) {
        // The pane is going away, possibly with its tab: closing must not report back to either.
        m_connection->disconnect(this);
        m_connection->close();
    }
}

void Pane::open()
{
    // Jump hosts that cannot be used stop the session before it starts: it never connects
    // directly instead.
    const core::JumpChain chain =
        m_library ? core::jumpChain(m_host, *m_library) : core::JumpChain{};
    m_lockedItem = chain.lockedItem;
    if (!chain.error.isEmpty()) {
        m_state = State::Failed;
        QString item;
        if (const std::optional<core::Host> h = m_library->host(m_lockedItem)) {
            item = h->name;
        } else if (const std::optional<core::Collection> c = m_library->collection(m_lockedItem)) {
            item = c->name;
        }
        showBar(chain.error, QStringLiteral("warning"),
                m_lockedItem.isEmpty() ? tr("Try again") : tr("Unlock %1").arg(item));
        updateHeader();
        Q_EMIT stateChanged();
        return;
    }
    const ConnectionSettings settings = Settings::currentConnection();
    core::Host host = m_host;
    host.keepAlive = m_keepAlive;
    m_connection =
        m_library
            ? core::makeConnection(host, *m_library,
                                   {.timeout = settings.timeout, .askPassword = m_askPassword})
            : nullptr;
    if (!m_connection) {
        return;
    }
    m_recoder =
        core::Recoder(m_host.protocol == core::Protocol::Serial ? QString() : m_host.encoding);
    core::Connection *conn = m_connection.get();
    conn->setPrompter([this](const core::Prompt &prompt, core::PromptReply reply) {
        answer(prompt, std::move(reply));
    });
    connect(conn, &core::Connection::received, m_view,
            [this](const QByteArray &bytes) { m_view->feed(m_recoder.toTerminal(bytes)); });
    connect(m_view, &terminal::TerminalView::gridSizeChanged, conn, &core::Connection::resize);
    connect(conn, &core::Connection::stateChanged, this, &Pane::onState);
    if (auto *ssh = qobject_cast<core::SshConnection *>(conn)) {
        connect(ssh, &core::SshConnection::touchRequired, this, [this](bool waiting) {
            m_state = waiting ? State::Waiting : State::Connecting;
            showBar(waiting ? tr("Touch your security key to sign in to %1.").arg(m_host.name)
                            : QString());
            updateHeader();
            Q_EMIT stateChanged();
        });
        // Forwarded ports are noted in the terminal; those that failed, in the bar.
        connect(ssh, &core::SshConnection::forwardingReported, this,
                [this](const QStringList &opened, const QStringList &problems) {
                    for (const QString &rule : opened) {
                        m_view->feed("\x1b[2m" + tr("Forwarding %1").arg(rule).toUtf8() +
                                     "\x1b[0m\r\n");
                    }
                    if (!problems.isEmpty()) {
                        showBar(tr("Port forwarding: %1").arg(problems.join(u"; "_s)),
                                QStringLiteral("warning"));
                    }
                });
    }
    conn->resize(m_view->columns(), m_view->rows(), 0, 0);
    conn->open();
    Q_EMIT connectionChanged();
}

core::SshConnection *Pane::sshConnection() const
{
    return qobject_cast<core::SshConnection *>(m_connection.get());
}

core::Credentials Pane::credentials() const
{
    const auto identity = m_library ? m_library->identity(m_host.identityId) : std::nullopt;
    return identity ? identity->credentials : m_host.credentials;
}

void Pane::onState(core::Connection::State state, const QString &message)
{
    const ConnectionSettings settings = Settings::currentConnection();
    switch (state) {
    case core::Connection::State::Idle:
        return;
    case core::Connection::State::Connecting:
        m_state = State::Connecting;
        showBar(tr("Connecting to %1…").arg(m_host.name));
        break;
    case core::Connection::State::Connected:
        m_state = State::Connected;
        m_wasConnected = true;
        m_attempts = 0;
        showBar({});
        if (m_library && !m_host.id.isEmpty()) {
            m_library->touchHost(m_host.id);
        }
        // The startup command is typed into the new shell, as if the person did.
        if (m_host.protocol == core::Protocol::Ssh && !m_host.startupCommand.isEmpty()) {
            write(m_host.startupCommand.toUtf8() + '\r');
        }
        break;
    case core::Connection::State::Closed:
    case core::Connection::State::Failed:
        endPrompt(std::nullopt);
        if (m_closing) {
            m_state = State::Closed;
            showBar(tr("The session is closed."), QStringLiteral("info"), tr("Connect again"));
        } else if (state == core::Connection::State::Closed) {
            // The remote side ended the session, as when its shell exits: it stays ended.
            m_state = State::Closed;
            showBar(tr("The session has ended."), QStringLiteral("info"), tr("Connect again"));
        } else if (m_wasConnected && m_attempts < settings.attempts) {
            // A lost connection is tried again a few times before the person is asked.
            m_state = State::Lost;
            ++m_attempts;
            showBar(tr("Connection lost. Reconnecting in %1 s… (attempt %2 of %3)")
                        .arg(settings.retryAfter)
                        .arg(m_attempts)
                        .arg(settings.attempts),
                    QStringLiteral("warning"), tr("Reconnect now"));
            m_retry.start(std::chrono::seconds(settings.retryAfter));
        } else {
            m_state = State::Failed;
            showBar(tr("The connection failed: %1").arg(message), QStringLiteral("warning"),
                    tr("Try again"));
            // A saved password that the server refuses can be typed instead, or corrected.
            const core::SshConnection *ssh = sshConnection();
            const bool refused = ssh && ssh->signInRefused();
            m_barPassword->setVisible(refused &&
                                      credentials().method == core::AuthMethod::Password);
            m_barEdit->setVisible(refused && !m_host.id.isEmpty());
        }
        break;
    }
    updateHeader();
    Q_EMIT stateChanged();
}

void Pane::reconnect()
{
    // A lost connection goes on as it was; any other attempt starts from what is saved.
    connectAgain(m_askPassword && m_state == State::Lost);
}

void Pane::enterPassword()
{
    connectAgain(true);
}

void Pane::refreshHost()
{
    if (const auto saved = m_library ? m_library->host(m_host.id) : std::nullopt) {
        m_host.keepAlive = saved->keepAlive;
        // Edited since it failed: the new address and account are the ones to try. A serial
        // session keeps the speed it was given.
        if (saved->protocol == core::Protocol::Ssh && m_host.protocol == core::Protocol::Ssh) {
            m_host = *saved;
        }
    }
    m_keepAlive = m_host.keepAlive;
}

void Pane::connectAgain(bool askPassword)
{
    m_askPassword = askPassword;
    m_retry.stop();
    endPrompt(std::nullopt);
    // While Termnix is locked the credentials cannot be read: the attempt waits for the unlock.
    if (m_library && (m_library->isLocked() || !m_library->isUnlocked(m_host.protection))) {
        m_retry.start(UnlockWaitMs);
        return;
    }
    // Only a lost connection goes on as the same session; another one starts from the host's
    // keep-alive, as it is saved now.
    if (m_state != State::Lost) {
        refreshHost();
    }
    m_closing = false;
    if (m_connection) {
        disconnect(m_connection.get(), nullptr, this, nullptr);
        m_connection->close();
    }
    open();
}

void Pane::disconnectSession()
{
    m_retry.stop();
    endPrompt(std::nullopt);
    m_closing = true;
    if (m_connection) {
        m_connection->close();
    }
}

void Pane::setBaudRate(int rate)
{
    m_host.serial.baudRate = rate;
    if (auto *serial = qobject_cast<core::SerialConnection *>(m_connection.get())) {
        serial->setBaudRate(rate);
    }
    Q_EMIT stateChanged();
}

void Pane::setKeepAlive(bool on)
{
    if (on == keepAlive()) {
        return;
    }
    const int interval = m_host.keepAlive > 0 ? m_host.keepAlive : core::DefaultKeepAlive;
    m_keepAlive = on ? interval : 0;
    if (core::SshConnection *ssh = sshConnection()) {
        ssh->setKeepAlive(m_keepAlive);
    }
    Q_EMIT stateChanged();
}

void Pane::sendBreak()
{
    if (auto *serial = qobject_cast<core::SerialConnection *>(m_connection.get())) {
        serial->sendBreak();
    }
}

void Pane::write(const QByteArray &bytes)
{
    if (m_connection) {
        m_connection->write(m_recoder.toHost(bytes));
    }
}

void Pane::showBar(const QString &text, const QString &kind, const QString &action)
{
    m_bar->setProperty("bannerBar", kind == u"warning" ? u"true"_s : u"info"_s);
    ui::setStyleProperty(m_bar, "bannerBar", m_bar->property("bannerBar"));
    m_barText->setText(text);
    m_barAction->setText(action);
    m_barAction->setVisible(!action.isEmpty());
    m_barPassword->setVisible(false);
    m_barEdit->setVisible(false);
    m_bar->setVisible(!text.isEmpty());
}

void Pane::setHeaderVisible(bool visible)
{
    m_header->setVisible(visible);
}

void Pane::setActive(bool active)
{
    ui::setStyleProperty(m_header, "active", active);
}

void Pane::setMaximized(bool maximized)
{
    m_maximize->setIcon(
        ui::icon(maximized ? QStringLiteral("FocusExit") : QStringLiteral("Focus")));
    m_maximized = maximized;
    m_maximize->setToolTip(
        Shortcuts::withKeys(maximized ? tr("Restore") : tr("Maximise"), Action::MaximizePane));
}

void Pane::updateHeader()
{
    m_name->setText(m_host.name);
    m_address->setText(m_library ? core::hostAddressText(m_host, *m_library) : m_host.address);
    const int size = ui::Theme::current()->px(0.6);
    const qreal scale = devicePixelRatioF();
    QPixmap pixmap(QSize(size, size) * scale);
    pixmap.setDevicePixelRatio(scale);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    drawState(painter, QRectF(0, 0, size, size).adjusted(1, 1, -1, -1), m_state);
    painter.end();
    m_dot->setPixmap(pixmap);
}

bool Pane::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_view && event->type() == QEvent::FocusIn) {
        Q_EMIT focused();
    }
    // In the find field Enter goes to the next match, Shift+Enter to the previous one, Esc
    // closes the bar.
    if (watched == m_findText && event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            m_view->searchNext(key->modifiers().testFlag(Qt::ShiftModifier));
            return true;
        }
        if (key->key() == Qt::Key_Escape) {
            closeFind();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace app
