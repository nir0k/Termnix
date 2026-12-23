// The header of TerminalTab: its buttons, the title of a split, and the Files panel beside
// the panes. The panes and their layout are in TerminalTab.cpp.

#include "app/FileBrowser.h"
#include "app/FilesPanel.h"
#include "app/Pickers.h"
#include "app/Shortcuts.h"
#include "app/SplitParts.h"
#include "app/TerminalTab.h"
#include "core/Connector.h"
#include "core/Library.h"
#include "core/SerialConnection.h"
#include "core/SshConnection.h"
#include "ui/Icons.h"
#include "ui/PanelCorners.h"
#include "ui/Popups.h"
#include "ui/Theme.h"

#include <QClipboard>
#include <QComboBox>
#include <QGuiApplication>
#include <QLabel>
#include <QMenu>
#include <QSplitter>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

QString TerminalTab::title() const
{
    if (m_slots.size() > 1) {
        if (!m_collectionName.isEmpty()) {
            return m_collectionName;
        }
        QStringList names;
        for (const Pane *pane : panes()) {
            names.append(pane->host().name);
        }
        return names.join(u", "_s);
    }
    const Pane *pane = activePane();
    return pane ? pane->host().name : tr("Empty");
}

QIcon TerminalTab::icon() const
{
    if (m_slots.size() > 1) {
        return m_collectionName.isEmpty() ? ui::icon(u"Split"_s)
                                          : itemIcon(m_collectionIcon, m_collectionColour);
    }
    const Pane *pane = activePane();
    if (!pane) {
        return ui::icon(u"Terminal"_s);
    }
    const QString colour = m_library ? m_library->hostColor(pane->host()) : pane->host().color;
    return itemIcon(pane->host().icon, colour);
}

Pane::State TerminalTab::state() const
{
    const Pane *pane = activePane();
    return pane ? pane->state() : Pane::State::Closed;
}

void TerminalTab::refreshHeader()
{
    const ui::Theme &theme = *ui::Theme::current();
    const int size = theme.px(1.0);
    const bool split = m_slots.size() > 1;
    const Pane *pane = activePane();
    m_glyph->setVisible(split || pane);
    m_title->setVisible(split || pane);
    QString subtitle;
    if (split) {
        m_title->setText(m_collectionName.isEmpty() ? tr("Split") : title());
        subtitle = tr("%n panes", nullptr, static_cast<int>(m_slots.size()));
    } else if (pane) {
        m_title->setText(pane->host().name);
        // A serial line has its own label; a quick connection is named by its address.
        const QString address =
            m_library ? core::hostAddressText(pane->host(), *m_library) : pane->host().address;
        const bool serial = pane->host().protocol == core::Protocol::Serial;
        subtitle = serial || address == pane->host().name ? QString() : address;
    }
    m_glyph->setPixmap(icon().pixmap(size, size));
    m_subtitle->setText(subtitle);
    m_subtitle->setVisible(!subtitle.isEmpty());
    refreshFilesButton();
    refreshInfoButton();
    refreshSessionButtons();
    refreshSerial();
    m_broadcastButton->setVisible(split);
    m_broadcastBar->setVisible(m_broadcast && split);
    if (auto *text = m_broadcastBar->findChild<QLabel *>(u"broadcastText"_s)) {
        text->setText(
            tr("Typing goes to all %n panes.", nullptr, static_cast<int>(panes().size())));
    }
}

void TerminalTab::refreshSessionButtons()
{
    const Pane *pane = activePane();
    m_reconnectButton->setVisible(pane);
    const bool ssh = pane && pane->host().protocol == core::Protocol::Ssh;
    m_keepAliveButton->setVisible(ssh);
    if (!ssh) {
        return;
    }
    m_keepAliveButton->setChecked(pane->keepAlive());
    m_keepAliveButton->setToolTip(pane->keepAlive()
                                      ? tr("Keep-alive: every %1 s").arg(pane->keepAliveInterval())
                                      : tr("Keep-alive"));
}

void TerminalTab::refreshSerial()
{
    const Pane *pane = activePane();
    const bool serial = pane && pane->host().protocol == core::Protocol::Serial;
    m_line->setVisible(serial);
    m_baud->setVisible(serial);
    m_break->setVisible(serial);
    if (!serial) {
        return;
    }
    // "/dev/ttyUSB0 · 8N1 · RTS/CTS": data bits, parity and stop bits as terminal programs
    // write them; the baud rate is in the list beside it.
    const core::SerialLine &line = pane->host().serial;
    const QString parity =
        line.parity.isEmpty() || line.parity == u"none" ? u"N"_s : line.parity.left(1).toUpper();
    QString text =
        u"%1 · %2%3%4"_s.arg(line.device).arg(line.dataBits).arg(parity).arg(line.stopBits);
    if (line.flowControl == u"hardware") {
        text += u" · RTS/CTS"_s;
    } else if (line.flowControl == u"software") {
        text += u" · XON/XOFF"_s;
    }
    m_line->setText(text);
    const QSignalBlocker blocker(m_baud);
    m_baud->clear();
    QList<qint32> rates = core::SerialConnection::standardBaudRates();
    if (!rates.contains(line.baudRate)) {
        rates.append(line.baudRate);
        std::ranges::sort(rates);
    }
    for (const qint32 rate : rates) {
        m_baud->addItem(QString::number(rate), rate);
    }
    m_baud->setCurrentIndex(m_baud->findData(line.baudRate));
    m_break->setEnabled(pane->state() == Pane::State::Connected);
}

void TerminalTab::openLayoutMenu()
{
    auto *menu = new LayoutMenu(m_layout, this);
    connect(menu, &LayoutMenu::chosen, this, &TerminalTab::setLayoutKey);
    menu->adjustSize();
    ui::showNear(menu, m_layoutButton);
}

void TerminalTab::toggleFiles()
{
    if (m_files) {
        closeFiles();
    } else if (Pane *pane = activePane(); pane && pane->host().protocol == core::Protocol::Ssh) {
        // One panel lies beside the panes at a time.
        closeInfo();
        openFiles(pane);
    }
    refreshFilesButton();
    refreshInfoButton();
}

void TerminalTab::toggleInfo()
{
    if (m_info) {
        closeInfo();
    } else if (Pane *pane = activePane(); pane && pane->host().protocol == core::Protocol::Ssh) {
        closeFiles();
        openInfo(pane);
    }
    refreshFilesButton();
    refreshInfoButton();
}

void TerminalTab::showFind() const
{
    if (Pane *pane = activePane()) {
        pane->showFind();
    }
}

void TerminalTab::findNext(bool backwards) const
{
    if (Pane *pane = activePane()) {
        pane->findNext(backwards);
    }
}

QMenu *TerminalTab::sessionMenu()
{
    Pane *pane = activePane();
    if (!pane) {
        return nullptr;
    }
    const core::Host host = pane->host();
    auto *menu = new QMenu(this);
    menu->setObjectName(u"sessionMenu"_s);
    menu->addAction(ui::icon(u"Disconnect"_s), tr("Disconnect"), pane, &Pane::disconnectSession);
    menu->addSeparator();
    QAction *newTab = menu->addAction(ui::icon(u"Add"_s), tr("New tab for this host"), this,
                                      [this, host] { Q_EMIT hostTabRequested(host); });
    newTab->setShortcut(Shortcuts::current()->keys(Action::NewTabForHost).value(0));
    QAction *edit = menu->addAction(ui::icon(u"Edit"_s), tr("Edit host…"), this,
                                    [this, host] { Q_EMIT editHostRequested(host.id); });
    // A quick connection has no saved host to edit.
    edit->setEnabled(!host.id.isEmpty());
    menu->addAction(ui::icon(u"Copy"_s), tr("Copy address"), this, [this, host] {
        QGuiApplication::clipboard()->setText(m_library ? core::hostAddressText(host, *m_library)
                                                        : host.address);
    });
    menu->addSeparator();
    QAction *find = menu->addAction(ui::icon(u"Search"_s), tr("Find…"), pane, &Pane::showFind);
    find->setShortcut(Shortcuts::current()->keys(Action::Find).value(0));
    menu->addAction(tr("Clear scrollback"), pane, &Pane::clearScrollback);
    menu->addAction(tr("Reset terminal"), pane, &Pane::resetTerminal);
    return menu;
}

void TerminalTab::openMenu()
{
    if (QMenu *menu = sessionMenu()) {
        menu->exec(m_menuButton->mapToGlobal(QPoint(0, m_menuButton->height())));
        menu->deleteLater();
    }
}

void TerminalTab::openTerminalMenu(Pane *pane, const QPoint &globalPos)
{
    // Every action works on the pane, so the menu goes with it.
    auto *menu = new QMenu(pane);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const terminal::TerminalView *view = pane->view();
    const auto add = [menu](const QIcon &icon, const QString &text, std::optional<Action> action) {
        QAction *entry = menu->addAction(icon, text);
        if (action) {
            entry->setShortcut(Shortcuts::current()->keys(*action).value(0));
        }
        return entry;
    };
    QAction *copy = add(ui::icon(u"Copy"_s), tr("Copy"), Action::Copy);
    copy->setEnabled(!view->selectedText().isEmpty());
    connect(copy, &QAction::triggered, view, &terminal::TerminalView::copy);
    QAction *paste = add(ui::icon(u"Paste"_s), tr("Paste"), Action::Paste);
    paste->setEnabled(!QGuiApplication::clipboard()->text().isEmpty());
    connect(paste, &QAction::triggered, view, &terminal::TerminalView::paste);
    connect(add({}, tr("Select all"), std::nullopt), &QAction::triggered, view,
            &terminal::TerminalView::selectAll);
    menu->addSeparator();
    connect(add(ui::icon(u"Search"_s), tr("Find…"), Action::Find), &QAction::triggered, pane,
            &Pane::showFind);
    connect(add({}, tr("Clear scrollback"), std::nullopt), &QAction::triggered, pane,
            &Pane::clearScrollback);
    menu->addSeparator();
    QAction *right = add({}, tr("Split right"), Action::SplitRight);
    QAction *down = add({}, tr("Split down"), Action::SplitDown);
    for (QAction *entry : {right, down}) {
        entry->setEnabled(m_slots.size() < 4);
    }
    connect(right, &QAction::triggered, this, &TerminalTab::splitRight);
    connect(down, &QAction::triggered, this, &TerminalTab::splitDown);
    menu->popup(globalPos);
}

QWidget *TerminalTab::addSideGround()
{
    // The panel is a card of its own: below the header it keeps a gap of the window's background,
    // as it does from the panes.
    const ui::Theme &theme = *ui::Theme::current();
    auto *ground = new QWidget(m_split);
    ground->setProperty("panelGround", true);
    ground->setAttribute(Qt::WA_StyledBackground);
    auto *column = new QVBoxLayout(ground);
    column->setContentsMargins(0, theme.px(0.4), 0, 0);
    m_split->addWidget(ground);
    // The width the person gave it last, or a first one that leaves the terminal most of the tab.
    const int stored = Settings::current() ? Settings::current()->sidePanelWidth() : 0;
    const int wanted = stored > 0 ? stored : theme.px(20);
    const int width = std::min(wanted, std::max(theme.px(14), m_split->width() / 2));
    m_split->setSizes({std::max(m_split->width() - width, width), width});
    return ground;
}

void TerminalTab::storeSideWidth() const
{
    if (m_split->count() > 1 && Settings::current()) {
        Settings::current()->setSidePanelWidth(m_split->sizes().last());
    }
}

void TerminalTab::removeSideGround(QWidget *panel)
{
    // The panel goes with the ground it lies on.
    QWidget *ground = panel->parentWidget();
    ground->hide();
    ground->deleteLater();
}

void TerminalTab::openFiles(Pane *pane)
{
    QWidget *ground = addSideGround();
    auto *panel = new FilesPanel(pane, ground);
    ground->layout()->addWidget(panel);
    new ui::PanelCorners(panel);
    m_files = panel;
    connect(panel, &FilesPanel::closeRequested, this, [this] {
        closeFiles();
        refreshFilesButton();
    });
    connect(panel, &FilesPanel::openInTabRequested, this, [this, panel](const QString &path) {
        const Pane *owner = panel->pane();
        const core::SshConnection *connection = owner ? owner->sshConnection() : nullptr;
        if (owner && connection) {
            Q_EMIT filesTabRequested(owner->host(), connection->sftp(), path);
            closeFiles();
            refreshFilesButton();
        }
    });
    // The panel goes with its session.
    connect(pane, &QObject::destroyed, panel, [this] {
        closeFiles();
        refreshFilesButton();
    });
    panel->browser()->setFocus();
}

void TerminalTab::closeFiles()
{
    if (m_files) {
        removeSideGround(m_files);
        m_files = nullptr;
    }
    if (const Pane *pane = activePane()) {
        pane->view()->setFocus();
    }
}

void TerminalTab::openInfo(Pane *pane)
{
    QWidget *ground = addSideGround();
    auto *panel = new InfoPanel(pane, ground);
    ground->layout()->addWidget(panel);
    new ui::PanelCorners(panel);
    m_info = panel;
    connect(panel, &InfoPanel::closeRequested, this, [this] {
        closeInfo();
        refreshInfoButton();
    });
    // The panel goes with its session.
    connect(pane, &QObject::destroyed, panel, [this] {
        closeInfo();
        refreshInfoButton();
    });
}

void TerminalTab::closeInfo()
{
    if (m_info) {
        removeSideGround(m_info);
        m_info = nullptr;
    }
    if (const Pane *pane = activePane()) {
        pane->view()->setFocus();
    }
}

void TerminalTab::refreshInfoButton()
{
    const Pane *pane = activePane();
    const bool ssh = pane && pane->host().protocol == core::Protocol::Ssh;
    m_infoButton->setVisible(m_info || ssh);
    m_infoButton->setChecked(m_info != nullptr);
    m_infoButton->setToolTip(m_slots.size() > 1 ? tr("Info & status of the active pane")
                                                : tr("Info & status"));
}

void TerminalTab::refreshFilesButton()
{
    const Pane *pane = activePane();
    m_filesButton->setVisible(m_files || (pane && pane->host().protocol == core::Protocol::Ssh));
    m_filesButton->setChecked(m_files != nullptr);
    m_filesButton->setToolTip(Shortcuts::withKeys(
        m_slots.size() > 1 ? tr("Files for the active pane") : tr("Files over SFTP"),
        Action::FilesPanel));
}

} // namespace app
