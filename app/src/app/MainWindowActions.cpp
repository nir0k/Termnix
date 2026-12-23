#include "app/CollectionEditor.h"
#include "app/FilesTab.h"
#include "app/HostEditor.h"
#include "app/KeychainTab.h"
#include "app/MainWindow.h"
#include "app/Pages.h"
#include "app/QuickConnect.h"
#include "app/SettingsTab.h"
#include "app/Sidebar.h"
#include "app/SplitParts.h"
#include "app/TabBar.h"
#include "app/TerminalTab.h"
#include "app/UnlockPage.h"
#include "core/Library.h"
#include "ui/Popups.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QDrag>
#include <QMimeData>
#include <QStackedWidget>

// The window's actions on hosts and collections: opening their pages, connecting, editing and
// quick connect. The window itself and its tabs are in MainWindow.cpp.

using namespace Qt::StringLiterals;

namespace app {

void MainWindow::openHost(const QString &id)
{
    // A locked protected host shows its unlock form, even beside its open sessions.
    const bool locked = !m_library->isUnlocked(m_library->protectionOf(id));
    // The last used session of the host comes first: a terminal or a Files tab.
    QWidget *best = nullptr;
    for (int i = 1; i < m_stack->count() && !id.isEmpty(); ++i) {
        QWidget *widget = m_stack->widget(i);
        const auto *tab = qobject_cast<TerminalTab *>(widget);
        const auto *files = qobject_cast<FilesTab *>(widget);
        const bool ofHost =
            (tab && std::ranges::any_of(tab->panes(),
                                        [&](const Pane *p) { return p->host().id == id; })) ||
            (files && files->host().id == id);
        if (ofHost && (!best || m_used.value(widget) > m_used.value(best))) {
            best = widget;
        }
    }
    if (best && !locked) {
        m_tabs->setCurrentIndex(indexOf(best));
        if (auto *tab = qobject_cast<TerminalTab *>(best)) {
            tab->activateHost(id);
        }
        return;
    }
    if (LaunchPage *open = hostPage(id)) {
        m_tabs->setCurrentIndex(indexOf(open));
        return;
    }
    LaunchPage *page = pageTab();
    page->showHost(id);
    refreshTab(page);
    onCurrentChanged(m_tabs->currentIndex());
}

LaunchPage *MainWindow::hostPage(const QString &id) const
{
    // A quick connection has no saved host; a collection's page has no host either.
    for (int i = 1; i < m_stack->count() && !id.isEmpty(); ++i) {
        auto *page = qobject_cast<LaunchPage *>(m_stack->widget(i));
        if (page && page->hostId() == id) {
            return page;
        }
    }
    return nullptr;
}

LaunchPage *MainWindow::pageTab()
{
    // An unused page tab is reused, so that browsing hosts does not pile up tabs.
    for (int i = 0; i < m_tabs->count(); ++i) {
        auto *page = qobject_cast<LaunchPage *>(m_stack->widget(i + 1));
        if (page && m_tabs->isPreview(i)) {
            m_tabs->setCurrentIndex(i);
            return page;
        }
    }
    auto *page = new LaunchPage(m_library, m_protector, this);
    connect(page, &LaunchPage::connectRequested, this, [this, page] {
        if (const auto host = m_library->host(page->hostId())) {
            connectHost(*host, page);
        } else if (!page->collectionId().isEmpty()) {
            connectCollection(page->collectionId(), page);
        }
    });
    connect(page, &LaunchPage::editRequested, this, [this, page] {
        if (!page->hostId().isEmpty()) {
            editHost(page->hostId(), page);
        } else {
            editCollection(page->collectionId(), QString(), page);
        }
    });
    connect(page, &LaunchPage::filesRequested, this, [this, page] {
        if (const auto host = m_library->host(page->hostId())) {
            openFiles(*host, nullptr, QString(), page);
        }
    });
    connect(page, &LaunchPage::splitChosen, this,
            [this](bool split) { m_settings.setConnectAllSplit(split); });
    m_stack->addWidget(page);
    const int index = m_tabs->addTab(QString());
    m_tabs->setPreview(index, true);
    m_tabs->setCurrentIndex(index);
    updateStartPage();
    return page;
}

void MainWindow::openCollection(const QString &id)
{
    // A locked protected collection shows its unlock form, even beside its open split tab.
    const bool locked = !m_library->isUnlocked(m_library->protectionOf(id));
    for (int i = 1; i < m_stack->count() && !locked; ++i) {
        if (auto *tab = qobject_cast<TerminalTab *>(m_stack->widget(i));
            tab && tab->collectionId() == id) {
            m_tabs->setCurrentIndex(i - 1);
            return;
        }
    }
    for (int i = 0; i < m_tabs->count(); ++i) {
        auto *page = qobject_cast<LaunchPage *>(m_stack->widget(i + 1));
        if (page && page->collectionId() == id) {
            m_tabs->setCurrentIndex(i);
            return;
        }
    }
    LaunchPage *page = pageTab();
    page->showCollection(id, m_settings.connectAllSplit());
    refreshTab(page);
    onCurrentChanged(m_tabs->currentIndex());
}

TerminalTab *MainWindow::makeTerminalTab()
{
    auto *tab = new TerminalTab(m_library, this);
    wire(tab);
    return tab;
}

void MainWindow::wire(TerminalTab *tab)
{
    tab->applySettings(m_terminal);
    tab->setMovableSessions([this] { return movableSessions(); });
    connect(tab, &TerminalTab::changed, this, [this, tab] {
        refreshTab(tab);
        refreshSessionStates();
        if (tab == m_stack->currentWidget()) {
            if (const Pane *pane = tab->activePane()) {
                m_sidebar->setCurrent(pane->host().id, QString());
            }
        }
    });
    connect(tab, &TerminalTab::emptied, this, [this, tab] {
        const int index = indexOf(tab);
        if (index >= 0) {
            m_tabs->removeTab(index);
            m_stack->removeWidget(tab);
            m_names.remove(tab);
            tab->deleteLater();
            updateStartPage();
            refreshSessionStates();
        }
    });
    connect(tab, &TerminalTab::sessionsReleased, this, [this, tab](const QList<Pane *> &panes) {
        // Beside the tab they come from, which stays the current one.
        int index = indexOf(tab);
        for (Pane *pane : panes) {
            TerminalTab *own = makeTerminalTab();
            own->takeIn(pane);
            ++index;
            m_stack->insertWidget(index + 1, own);
            m_tabs->insertTab(index, QString());
            refreshTab(own);
        }
        refreshSessionStates();
    });
    connect(tab, &TerminalTab::filesTabRequested, this,
            [this](const core::Host &host, core::Sftp *sftp, const QString &path) {
                openFiles(host, sftp, path);
            });
    connect(tab, &TerminalTab::hostTabRequested, this,
            [this](const core::Host &host) { connectHost(host); });
    connect(tab, &TerminalTab::editHostRequested, this,
            [this](const QString &id) { editHost(id); });
    // The item that keeps a jump host locked shows its unlock form on its page.
    connect(tab, &TerminalTab::unlockRequested, this, [this](const QString &id) {
        if (m_library->collection(id)) {
            openCollection(id);
        } else {
            openHost(id);
        }
    });
    connect(tab, &TerminalTab::bellRang, this, [this, tab] {
        if (m_terminal.audibleBell) {
            QApplication::beep();
        }
        if (tab != m_stack->currentWidget()) {
            m_tabs->setAttention(indexOf(tab), true);
        }
    });
}

QList<TerminalTab *> MainWindow::movableSessions() const
{
    QList<TerminalTab *> tabs;
    for (int i = 1; i < m_stack->count(); ++i) {
        if (auto *tab = qobject_cast<TerminalTab *>(m_stack->widget(i));
            tab && tab->isSingleSession()) {
            tabs.append(tab);
        }
    }
    std::ranges::sort(
        tabs, [this](TerminalTab *a, TerminalTab *b) { return m_used.value(a) > m_used.value(b); });
    return tabs;
}

void MainWindow::dragSession(int index, int previous)
{
    auto *tab = qobject_cast<TerminalTab *>(m_stack->widget(index + 1));
    if (!tab || !tab->isSingleSession()) {
        return;
    }
    if (previous >= 0 && previous < m_tabs->count()) {
        m_tabs->setCurrentIndex(previous);
    }
    auto *mime = new QMimeData;
    mime->setData(SessionMime, QByteArray::number(reinterpret_cast<quintptr>(tab)));
    auto *drag = new QDrag(m_tabs);
    drag->setMimeData(mime);
    const int size = ui::Theme::current()->px(1.5);
    drag->setPixmap(tab->icon().pixmap(size, size));
    drag->exec(Qt::MoveAction);
}

void MainWindow::connectHost(const core::Host &host, QWidget *page)
{
    // A locked protected host connects only after its unlock form on its page.
    if (!m_library->isUnlocked(host.protection)) {
        openHost(host.id);
        return;
    }
    TerminalTab *tab = makeTerminalTab();
    tab->addHost(host);
    // The session takes the place of the host's page, however it was asked for.
    putTab(tab, page ? page : hostPage(host.id));
    refreshSessionStates();
}

void MainWindow::doubleClickHost(const QString &id)
{
    const auto host = m_library->host(id);
    if (!host) {
        return;
    }
    const DoubleClick action = m_settings.doubleClick();
    if (action == DoubleClick::Edit && m_library->isUnlocked(host->protection)) {
        // The first click of the two has just opened the host's page.
        editHost(id, hostPage(id));
    } else if (action == DoubleClick::Files && host->protocol == core::Protocol::Ssh) {
        openFiles(*host);
    } else {
        connectHost(*host);
    }
}

void MainWindow::openHostFiles(const QString &id)
{
    if (const auto host = m_library->host(id)) {
        openFiles(*host);
    }
}

void MainWindow::openFiles(const core::Host &host, core::Sftp *sftp, const QString &path,
                           QWidget *page)
{
    // A locked protected host opens its files only after its unlock form on its page.
    if (!m_library->isUnlocked(host.protection) || host.protocol != core::Protocol::Ssh) {
        openHost(host.id);
        return;
    }
    auto *tab = new FilesTab(m_library, host, sftp, path, this);
    wire(tab);
    putTab(tab, page ? page : hostPage(host.id));
}

void MainWindow::connectCollection(const QString &id, QWidget *page)
{
    const auto collection = m_library->collection(id);
    if (collection && !m_library->isUnlocked(collection->protection)) {
        openCollection(id);
        return;
    }
    if (!collection) {
        return;
    }
    // Locked protected hosts and subcollections inside ask to be unlocked, one after another;
    // an unlocked collection may show more of them, and a skipped item stays out.
    QStringList asked;
    for (;;) {
        const QStringList locked = m_library->lockedItemsIn(id);
        const auto next = std::ranges::find_if(
            locked, [&asked](const QString &item) { return !asked.contains(item); });
        if (next == locked.end()) {
            break;
        }
        asked.append(*next);
        askUnlock(m_protector, *next,
                  tr("Stays unlocked until Termnix locks or quits. Skip connects to the other "
                     "hosts without it."),
                  tr("Skip"), this);
    }
    QList<core::Host> hosts = m_library->hostsIn(id);
    hosts.removeIf([this](const core::Host &h) { return !m_library->isUnlocked(h.protection); });
    if (hosts.isEmpty()) {
        return;
    }
    if (m_settings.connectAllSplit() && hosts.size() <= 4) {
        TerminalTab *tab = makeTerminalTab();
        for (const core::Host &h : hosts) {
            tab->addHost(h);
        }
        tab->setCollection(id, collection->name, collection->icon, collection->color);
        putTab(tab, page);
    } else {
        for (qsizetype i = 0; i < hosts.size(); ++i) {
            connectHost(hosts.at(i), i == 0 ? page : nullptr);
        }
    }
    refreshSessionStates();
}

void MainWindow::editHost(const QString &id, QWidget *page)
{
    const auto host = m_library->host(id);
    if (!host) {
        return;
    }
    for (int i = 1; i < m_stack->count(); ++i) {
        const auto *open = qobject_cast<HostEditor *>(m_stack->widget(i));
        if (open && open->hostId() == id) {
            m_tabs->setCurrentIndex(i - 1);
            return;
        }
    }
    auto *editor = new HostEditor(m_library, m_protector, *host, this);
    wire(editor);
    putTab(editor, page);
}

void MainWindow::newHost(const QString &collectionId, const core::Host &base)
{
    core::Host host = base;
    host.collectionId = collectionId;
    const ConnectionSettings defaults = m_settings.connection();
    if (host.keepAlive == 0) {
        host.keepAlive = defaults.keepAlive;
    }
    if (host.credentials.user.isEmpty()) {
        host.credentials.user = defaults.user;
    }
    if (const auto c = m_library->collection(collectionId)) {
        host.identityId = c->defaultIdentityId;
        host.jumpHostId = c->defaultJumpHostId;
    }
    auto *editor = new HostEditor(m_library, m_protector, host, this);
    wire(editor);
    putTab(editor);
}

void MainWindow::editCollection(const QString &id, const QString &parentId, QWidget *page)
{
    for (int i = 1; i < m_stack->count() && !id.isEmpty(); ++i) {
        const auto *open = qobject_cast<CollectionEditor *>(m_stack->widget(i));
        if (open && open->collectionId() == id) {
            m_tabs->setCurrentIndex(i - 1);
            return;
        }
    }
    core::Collection collection;
    if (const auto existing = m_library->collection(id)) {
        collection = *existing;
    } else {
        collection.parentId = parentId;
    }
    auto *editor = new CollectionEditor(m_library, m_protector, collection, this);
    wire(editor);
    putTab(editor, page);
}

void MainWindow::openSettings()
{
    for (int i = 1; i < m_stack->count(); ++i) {
        if (qobject_cast<SettingsTab *>(m_stack->widget(i))) {
            m_tabs->setCurrentIndex(i - 1);
            return;
        }
    }
    auto *settings = new SettingsTab(m_settings, m_locker, m_protector, this);
    settings->showSection(m_settingsSection);
    connect(settings, &SettingsTab::appearanceChanged, this, &MainWindow::appearanceChanged);
    connect(settings, &SettingsTab::languageChanged, this, &MainWindow::languageChanged);
    connect(settings, &SettingsTab::sidebarChanged, this, &MainWindow::applyListSettings);
    connect(settings, &SettingsTab::trayChanged, this, &MainWindow::trayChanged);
    connect(settings, &SettingsTab::terminalChanged, this,
            [this] { applyTerminalSettings(m_settings.terminal()); });
    connect(settings, &SettingsTab::sectionChanged, this,
            [this](int section) { m_settingsSection = section; });
    putTab(settings);
}

void MainWindow::openKeychain()
{
    for (int i = 1; i < m_stack->count(); ++i) {
        if (qobject_cast<KeychainTab *>(m_stack->widget(i))) {
            m_tabs->setCurrentIndex(i - 1);
            return;
        }
    }
    auto *keychain = new KeychainTab(m_library, this);
    wire(keychain);
    putTab(keychain);
}

void MainWindow::quickConnect(bool files)
{
    auto *palette = new QuickConnect(m_library, files, this);
    connect(palette, &QuickConnect::filesHostChosen, this, &MainWindow::openHostFiles);
    connect(palette, &QuickConnect::filesAddressChosen, this,
            [this](const core::Host &host) { openFiles(host); });
    connect(palette, &QuickConnect::hostChosen, this, [this](const QString &id) {
        if (const auto host = m_library->host(id)) {
            connectHost(*host);
        }
    });
    connect(palette, &QuickConnect::addressChosen, this,
            [this](const core::Host &host) { connectHost(host); });
    connect(palette, &QuickConnect::saveRequested, this,
            [this](const core::Host &host) { newHost(QString(), host); });
    connect(palette, &QuickConnect::newHostRequested, this, [this] { newHost(QString()); });
    palette->open(this);
}

} // namespace app
