#include "app/MainWindow.h"

#include "app/CollectionEditor.h"
#include "app/ExchangeDialogs.h"
#include "app/FilesTab.h"
#include "app/LockScreen.h"
#include "app/Locker.h"
#include "app/OwnSchemes.h"
#include "app/Pages.h"
#include "app/ProtectionDialog.h"
#include "app/Shortcuts.h"
#include "app/Sidebar.h"
#include "app/TabBar.h"
#include "app/TerminalTab.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/PanelCorners.h"
#include "ui/Popups.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDialog>
#include <QHBoxLayout>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

MainWindow::MainWindow(core::Library *library, Settings &settings, Locker *locker,
                       Protector *protector, QWidget *parent)
    : QMainWindow(parent)
    , m_library(library)
    , m_settings(settings)
    , m_terminal(settings.terminal())
    , m_locker(locker)
    , m_protector(protector)
    , m_root(new QStackedWidget(this))
    , m_main(new QWidget(m_root))
    , m_splitter(new QSplitter(m_main))
    , m_lockScreen(new LockScreen(locker, m_root))
    , m_sidebar(new Sidebar(library, m_splitter))
    , m_tabs(new TabBar(this))
    , m_stack(new QStackedWidget(this))
    , m_start(new StartPage(this))
    , m_sidebarButton(new QToolButton(this))
    , m_sidebarHide(new QToolButton(this))
    , m_tabList(new QToolButton(this))

{
    setWindowTitle(u"Termnix"_s);
    // Only a window made translucent shows the desktop through its terminals; everything else in it
    // paints its own ground.
    setAttribute(Qt::WA_TranslucentBackground, m_terminal.opacity < 100);
    m_root->setProperty("windowGround", true);
    m_root->setAttribute(Qt::WA_StyledBackground);
    const ui::Theme &theme = *ui::Theme::current();
    auto *right = new QWidget(m_splitter);
    right->setProperty("panelGround", true);
    right->setAttribute(Qt::WA_StyledBackground);
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);
    auto *strip = new QWidget(right);
    strip->setProperty("tabStrip", true);
    strip->setAttribute(Qt::WA_StyledBackground);
    auto *stripLayout = new QHBoxLayout(strip);
    stripLayout->setContentsMargins(theme.px(0.4), 0, theme.px(0.4), 0);
    stripLayout->setSpacing(theme.px(0.25));
    strip->setFixedHeight(theme.px(ui::PanelHeaderRem));
    // The button that hides the sidebar lies in its header; while it is hidden, the one that shows
    // it starts the tab strip.
    for (QToolButton *button : {m_sidebarButton, m_sidebarHide}) {
        button->setProperty("header", true);
        button->setIconSize(QSize(theme.px(1.25), theme.px(1.25)));
        button->setAccessibleName(tr("Show or hide the sidebar"));
        Shortcuts::bindToolTip(button, tr("Show or hide the sidebar"), Action::ToggleSidebar);
    }
    m_sidebarButton->setObjectName(u"showSidebar"_s);
    m_sidebarButton->setIcon(ui::icon(u"SidebarShow"_s));
    m_sidebarHide->setObjectName(u"hideSidebar"_s);
    m_sidebarHide->setIcon(
        ui::icon(u"SidebarHide"_s, ui::IconTone::Idle, ui::IconSurface::Sidebar));
    m_sidebar->addHeaderButton(m_sidebarHide);
    auto *add = new QToolButton(strip);
    add->setIcon(ui::icon(u"Add"_s));
    Shortcuts::bindToolTip(add, tr("Quick connect"), Action::QuickConnect);
    stripLayout->addWidget(m_sidebarButton);
    stripLayout->addWidget(m_tabs, 0, Qt::AlignBottom);
    stripLayout->addWidget(add);
    stripLayout->addStretch();
    m_tabList->setIcon(ui::icon(u"ChevronDown"_s));
    m_tabList->setToolTip(tr("All tabs"));
    stripLayout->addWidget(m_tabList);
    rightLayout->addWidget(strip);
    rightLayout->addWidget(m_stack, 1);
    m_stack->addWidget(m_start);
    m_splitter->addWidget(m_sidebar);
    m_splitter->addWidget(right);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setChildrenCollapsible(false);
    // The sidebar and the content with its tab strip are rounded panels on the window's ground, as
    // in VS Code; the style sheet widens the handle to the same gap.
    const int gap = theme.px(0.4);
    m_splitter->setProperty("panels", true);
    m_splitter->setProperty("windowPanels", true);
    m_splitter->setContentsMargins(gap, gap, gap, gap);
    for (QWidget *panel : {static_cast<QWidget *>(m_sidebar), right}) {
        new ui::PanelCorners(panel, ui::PanelCorners::AllCorners, ui::PanelCorners::Ground::Window);
    }
    m_splitter->setSizes({theme.px(18), theme.px(60)});
    m_stack->setObjectName(u"tabPages"_s);
    auto *mainLayout = new QVBoxLayout(m_main);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->addWidget(m_splitter);
    m_root->addWidget(m_main);
    m_root->addWidget(m_lockScreen);
    setCentralWidget(m_root);
    m_toast = new ui::Toast(m_stack);

    connect(m_sidebarButton, &QToolButton::clicked, this, [this] { toggleSidebarByButton(true); });
    connect(m_sidebarHide, &QToolButton::clicked, this, [this] { toggleSidebarByButton(false); });
    connect(add, &QToolButton::clicked, this, [this] { quickConnect(); });
    connect(m_tabList, &QToolButton::clicked, this, &MainWindow::showTabList);
    connect(m_tabs, &QTabBar::currentChanged, this, &MainWindow::onCurrentChanged);
    connect(m_tabs, &QTabBar::tabCloseRequested, this, &MainWindow::closeTab);
    m_tabs->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tabs, &QWidget::customContextMenuRequested, this, &MainWindow::showTabMenu);
    connect(m_tabs, &TabBar::tabDragRequested, this, &MainWindow::dragSession);
    connect(m_tabs, &QTabBar::tabMoved, this, [this](int from, int to) {
        QWidget *w = m_stack->widget(from + 1);
        m_stack->removeWidget(w);
        m_stack->insertWidget(to + 1, w);
    });
    connect(m_sidebar, &Sidebar::hostClicked, this, &MainWindow::openHost);
    connect(m_sidebar, &Sidebar::hostActivated, this, [this](const QString &id) {
        if (const auto host = m_library->host(id)) {
            connectHost(*host);
        }
    });
    connect(m_sidebar, &Sidebar::hostDoubleClicked, this, &MainWindow::doubleClickHost);
    connect(m_sidebar, &Sidebar::filesRequested, this, &MainWindow::openHostFiles);
    connect(m_sidebar, &Sidebar::collectionClicked, this, &MainWindow::openCollection);
    connect(m_sidebar, &Sidebar::connectAllRequested, this,
            [this](const QString &id) { connectCollection(id); });
    connect(m_sidebar, &Sidebar::newHostRequested, this, [this](const QString &c) { newHost(c); });
    connect(m_sidebar, &Sidebar::newCollectionRequested, this,
            [this](const QString &parentId) { editCollection(QString(), parentId); });
    connect(m_sidebar, &Sidebar::editHostRequested, this,
            [this](const QString &id) { editHost(id); });
    connect(m_sidebar, &Sidebar::editCollectionRequested, this,
            [this](const QString &id) { editCollection(id, QString()); });
    connect(m_sidebar, &Sidebar::settingsRequested, this, &MainWindow::openSettings);
    connect(m_sidebar, &Sidebar::lockRequested, this, &MainWindow::lockByHand);
    connect(m_locker, &Locker::changed, this,
            [this] { m_sidebar->setLockAvailable(m_locker->isEnabled()); });
    connect(m_locker, &Locker::lockedChanged, this, &MainWindow::applyLock);
    connect(m_sidebar, &Sidebar::protectRequested, this,
            [this](const QString &id) { protectItem(m_protector, id, this); });
    connect(m_sidebar, &Sidebar::protectionRequested, this, [this](const QString &id) {
        ProtectionDialog dialog(m_protector, id, this);
        dialog.exec();
    });
    if (OwnSchemes::current()) {
        connect(OwnSchemes::current(), &OwnSchemes::changed, this,
                [this] { applyTerminalSettings(m_settings.terminal()); });
    }
    connect(m_sidebar, &Sidebar::keychainRequested, this, &MainWindow::openKeychain);
    connect(m_sidebar, &Sidebar::failed, this,
            [this](const QString &m) { m_toast->showMessage(m); });
    // A choice in the sidebar lying over a narrow window's content puts it away.
    for (const auto signal :
         {&Sidebar::hostClicked, &Sidebar::hostActivated, &Sidebar::hostDoubleClicked,
          &Sidebar::filesRequested, &Sidebar::collectionClicked, &Sidebar::connectAllRequested,
          &Sidebar::newHostRequested, &Sidebar::newCollectionRequested, &Sidebar::editHostRequested,
          &Sidebar::editCollectionRequested, &Sidebar::protectRequested,
          &Sidebar::protectionRequested}) {
        connect(m_sidebar, signal, this, &MainWindow::closeOverlay);
    }
    for (const auto signal :
         {&Sidebar::settingsRequested, &Sidebar::keychainRequested, &Sidebar::lockRequested}) {
        connect(m_sidebar, signal, this, &MainWindow::closeOverlay);
    }
    connect(m_start, &StartPage::quickConnectRequested, this, [this] { quickConnect(); });
    connect(m_start, &StartPage::newHostRequested, this, [this] { newHost(QString()); });
    connect(m_start, &StartPage::importRequested, this,
            [this] { importTermnixExport(m_library, this); });
    connect(m_library, &core::Library::changed, this, [this] {
        // Tabs of deleted items go on the way.
        QList<QWidget *> widgets;
        for (int i = 1; i < m_stack->count(); ++i) {
            widgets.append(m_stack->widget(i));
        }
        for (QWidget *widget : std::as_const(widgets)) {
            refreshTab(widget);
        }
        updateStartPage();
    });

    installShortcuts();
    connect(Shortcuts::current(), &Shortcuts::changed, this, &MainWindow::installShortcuts);
    m_sidebar->setFoldedSections(settings.foldedSections());
    restoreGeometry(settings.windowGeometry());
    if (!settings.splitterState().isEmpty()) {
        m_splitter->restoreState(settings.splitterState());
    }
    if (geometry().width() < theme.px(30)) {
        resize(theme.px(72), theme.px(46));
    }
    setSidebarShown(settings.sidebarVisible());
    updateStartPage();
    m_sidebar->setLockAvailable(m_locker->isEnabled());
    applyListSettings();
    applyLock(m_locker->isLocked());
}

void MainWindow::applyLock(bool locked)
{
    for (QShortcut *shortcut : std::as_const(m_shortcuts)) {
        shortcut->setEnabled(!locked);
    }
    if (!locked) {
        m_root->setCurrentWidget(m_main);
        onCurrentChanged(m_tabs->currentIndex());
        if (m_restorePending) {
            restoreTabs();
        }
        return;
    }
    // Nothing of the library stays on screen: dialogs, popups and the palette close.
    for (QWidget *w : QApplication::topLevelWidgets()) {
        if (w != this && w->isVisible() &&
            (qobject_cast<QDialog *>(w) || (w->windowFlags() & Qt::Popup) == Qt::Popup)) {
            w->close();
        }
    }
    // So do the collection editors, and the sessions unless they are kept. A lock that came by
    // itself cannot ask about unsaved changes: they wait behind the lock screen.
    const bool keepSessions = m_settings.keepSessionsLocked();
    QList<QWidget *> closing;
    for (int i = 1; i < m_stack->count(); ++i) {
        QWidget *tab = m_stack->widget(i);
        const bool session = qobject_cast<TerminalTab *>(tab) || qobject_cast<FilesTab *>(tab);
        const bool editor =
            qobject_cast<CollectionEditor *>(tab) && (m_discardOnLock || !hasUnsavedChanges(tab));
        if ((session && !keepSessions) || editor) {
            closing.append(tab);
        }
    }
    removeTabs(closing);
    m_lockScreen->prepare(liveSessions());
    m_root->setCurrentWidget(m_lockScreen);
}

int MainWindow::liveSessions() const
{
    int live = 0;
    for (int i = 1; i < m_stack->count(); ++i) {
        if (auto *tab = qobject_cast<TerminalTab *>(m_stack->widget(i))) {
            live += static_cast<int>(std::ranges::count_if(tab->panes(), [](const Pane *pane) {
                return pane->state() == Pane::State::Connected ||
                       pane->state() == Pane::State::Connecting ||
                       pane->state() == Pane::State::Waiting;
            }));
        }
    }
    return live;
}

void MainWindow::updateStartPage()
{
    m_tabList->setVisible(m_tabs->count() > 1);
    m_start->setEmptyLibrary(m_library->hosts().isEmpty() && m_library->collections().isEmpty());
    if (m_tabs->count() == 0) {
        m_stack->setCurrentWidget(m_start);
        m_sidebar->setCurrent(QString(), QString());
        m_sidebar->setKeychainActive(false);
    }
}

void MainWindow::refreshSessionStates()
{
    // A host with several sessions shows its best state.
    const auto rank = [](Pane::State s) {
        switch (s) {
        case Pane::State::Connected:
            return 5;
        case Pane::State::Waiting:
            return 4;
        case Pane::State::Connecting:
            return 3;
        case Pane::State::Lost:
            return 2;
        case Pane::State::Failed:
            return 1;
        case Pane::State::Closed:
            break;
        }
        return 0;
    };
    QHash<QString, Pane::State> states;
    for (int i = 1; i < m_stack->count(); ++i) {
        if (auto *tab = qobject_cast<TerminalTab *>(m_stack->widget(i))) {
            for (const Pane *pane : tab->panes()) {
                const QString id = pane->host().id;
                if (id.isEmpty() || pane->state() == Pane::State::Closed) {
                    continue;
                }
                if (!states.contains(id) || rank(pane->state()) > rank(states.value(id))) {
                    states.insert(id, pane->state());
                }
            }
        }
    }
    m_sidebar->setSessionStates(states);
}

void MainWindow::applyTerminalSettings(const TerminalSettings &settings)
{
    m_terminal = settings;
    for (int i = 1; i < m_stack->count(); ++i) {
        if (auto *tab = qobject_cast<TerminalTab *>(m_stack->widget(i))) {
            tab->applySettings(settings);
        }
    }
}

void MainWindow::saveState()
{
    m_settings.setWindowGeometry(saveGeometry());
    // A narrow window's splitter holds the content alone; the wide layout is kept.
    if (!m_narrow) {
        m_settings.setSplitterState(m_splitter->saveState());
    }
    m_settings.setSidebarVisible(m_narrow ? m_wideShown : m_sidebar->isVisible());
    m_settings.setFoldedSections(m_sidebar->foldedSections());
    // Tabs that still wait to come back stay as they were saved.
    if (!m_restorePending) {
        QStringList tabs;
        for (int i = 1; i < m_stack->count() && m_settings.restoreTabs(); ++i) {
            tabs.append(describeTab(m_stack->widget(i)));
        }
        tabs.removeAll(QString());
        m_settings.setOpenTabs(tabs);
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    saveState();
    if (m_quitting) {
        event->accept();
        return;
    }
    if (m_closeToTray) {
        hide();
        event->ignore();
        return;
    }
    if (!confirmQuit()) {
        event->ignore();
        return;
    }
    event->accept();
    Q_EMIT quitRequested();
}

} // namespace app
