#pragma once

#include "app/Confirm.h"
#include "app/Settings.h"
#include "core/Model.h"

#include <QHash>
#include <QMainWindow>

class QJsonObject;
class QShortcut;
class QSplitter;
class QStackedWidget;
class QToolButton;

namespace core {
class Library;
class Sftp;
} // namespace core
namespace ui {
class Toast;
}

namespace app {

class CollectionEditor;
class FilesTab;
class HostEditor;
class KeychainTab;
class LaunchPage;
class LockScreen;
class Locker;
class Protector;
class Sidebar;
class StartPage;
class TabBar;
class TerminalTab;

/// The main window: the sidebar and the tabs of host pages, editors and sessions. There is no fixed
/// tab: a click on a host shows its session or its page.
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    /// @param library The library.
    /// @param settings The device preferences.
    /// @param locker The app lock: while locked, the window shows the lock screen.
    /// @param protector Protects and unlocks collections and hosts.
    /// @param parent The parent widget.
    MainWindow(core::Library *library, Settings &settings, Locker *locker, Protector *protector,
               QWidget *parent = nullptr);

    /// Applies the terminal settings to every session, now and for new ones.
    void applyTerminalSettings(const TerminalSettings &settings);
    /// Sets whether closing the window only hides it (the tray keeps Termnix running).
    void setCloseToTray(bool hide) { m_closeToTray = hide; }
    /// Asks whether to quit when tabs have unsaved changes; the window closes for good after a yes.
    ///
    /// @return Whether Termnix may quit.
    bool confirmQuit();
    /// Saves the window's geometry and layout, and its tabs when they are to come back.
    void saveState();
    /// Opens the tabs of the last run when the settings ask for it: at once, or when Termnix is
    /// first unlocked.
    void restoreTabs();
    /// Takes over the tabs of another window, as when the interface changes its language: sessions
    /// go on, editors with unsaved changes and files being transferred move as they are, and the
    /// other tabs open anew. The other window is left without tabs.
    void adoptTabs(MainWindow &other);

Q_SIGNALS:
    /// The theme or the interface size was changed in the settings.
    void appearanceChanged();
    /// The tray icon or what closing the window does was changed in the settings.
    void trayChanged();
    /// Another language was chosen in the settings.
    void languageChanged();
    /// The window was closed for good: Termnix should quit.
    void quitRequested();

protected:
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

public:
    /// Closes the sidebar lying over the content when the person clicks elsewhere in the window.
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// Shows a host: its last used session, or its page in an unused page tab.
    void openHost(const QString &id);
    /// Shows a collection's page, or the split tab opened from it.
    void openCollection(const QString &id);
    /// Opens a session of a host; a page tab given in @p page becomes the session.
    void connectHost(const core::Host &host, QWidget *page = nullptr);
    /// Does what a double click on a host is set to do.
    void doubleClickHost(const QString &id);
    /// Opens the files of a saved host in a tab of their own.
    void openHostFiles(const QString &id);
    /// Opens sessions of every host of a collection.
    void connectCollection(const QString &id, QWidget *page = nullptr);
    /// Turns a page tab into the host's editor, or opens an editor tab for a new host.
    void editHost(const QString &id, QWidget *page = nullptr);
    /// Opens the editor of a new host, with the defaults of a collection.
    void newHost(const QString &collectionId, const core::Host &base = {});
    /// Shows the editor of a collection in a tab, the open one if there is one, or an editor of a
    /// new collection in @p parentId when @p id is empty; a page tab given in @p page becomes it.
    void editCollection(const QString &id, const QString &parentId, QWidget *page = nullptr);
    /// Returns the unused page tab, made current, or a new one.
    LaunchPage *pageTab();
    /// Returns the open page of a saved host, or nullptr.
    LaunchPage *hostPage(const QString &id) const;
    /// Opens a Files tab of an SSH host; a page tab given in @p page becomes it.
    ///
    /// @param host The host; an unsaved host is a quick connection.
    /// @param sftp The SFTP of a session's connection to use; null opens a connection of its own.
    /// @param path The remote folder shown first; empty for the home folder.
    /// @param page A page tab to replace.
    void openFiles(const core::Host &host, core::Sftp *sftp = nullptr, const QString &path = {},
                   QWidget *page = nullptr);
    /// Opens the quick connect palette; @p files opens it to choose a host's files.
    void quickConnect(bool files = false);
    /// Shows the keychain's tab, opening it when it is not open.
    void openKeychain();
    /// Shows the settings' tab, opening it at the section shown last when it is not open.
    void openSettings();

    /// Connect a tab's signals to the window.
    void wire(HostEditor *editor);
    void wire(CollectionEditor *editor);
    void wire(KeychainTab *keychain);
    void wire(FilesTab *tab);
    void wire(TerminalTab *tab);
    /// Gives the sidebar and the file lists the settings of their rows and double clicks.
    void applyListSettings();
    /// Returns what a tab needs to come back in another run as JSON text; empty for a tab that does
    /// not.
    QString describeTab(QWidget *widget) const;
    /// Opens a tab from what describeTab() returned; nothing for items that are gone.
    void openDescribed(const QString &description);
    /// Opens a tab with sessions of saved hosts, in a layout.
    void openSessions(const QJsonObject &description);

    /// Adds a tab, or puts @p widget in place of @p replace, and makes it current.
    void putTab(QWidget *widget, QWidget *replace = nullptr, bool preview = false);
    /// Closes a tab, asking first as closeTabs() does.
    void closeTab(int index);
    /// Returns whether a tab is an editor with unsaved changes, or the keychain editing one.
    static bool hasUnsavedChanges(const QWidget *tab);
    /// Locks Termnix as the person asked, after a question when collection editors have unsaved
    /// changes, which close with the lock.
    void lockByHand();
    /// Closes tabs, asking once for all of them when editors have unsaved changes, or sessions are
    /// running and the setting asks.
    void closeTabs(const QList<QWidget *> &widgets);
    /// Takes tabs away without asking; the last used of the others comes forward.
    void removeTabs(const QList<QWidget *> &widgets);
    /// Shows the menu of the tab at @p position of the tab bar: duplicate, reconnect and rename a
    /// session's tab; close it, the others, those to its right or all.
    void showTabMenu(const QPoint &position);
    /// Opens another tab with the sessions, or the files, of a tab.
    void duplicateTab(QWidget *widget);
    /// Asks for a name of a tab, kept until it closes; an empty one gives its own back.
    void renameTab(QWidget *widget);
    /// Lists every tab under the button at the end of the tab strip.
    void showTabList();
    /// Finds the tab of a widget.
    int indexOf(QWidget *widget) const;
    /// Updates a tab's title, icon and dot.
    void refreshTab(QWidget *widget);
    /// Follows the current tab: the sidebar's mark, use order, focus.
    void onCurrentChanged(int index);
    /// Collects the state of every session for the sidebar's dots.
    void refreshSessionStates();
    /// Shows the start page when no tab is open.
    void updateStartPage();
    /// Installs the window's shortcuts.
    void installShortcuts();
    /// Moves the focus to the next area of the window (1) or the previous one (-1): the sidebar,
    /// the current tab (its active terminal), the Files panel beside it, around (F6, Shift+F6).
    void cycleFocus(int step);
    /// Shows or hides the sidebar: beside the content in a wide window, over it in a narrow one.
    void setSidebarShown(bool shown);
    /// Shows or hides the sidebar from one of its two buttons. The button pressed goes out of
    /// sight, so keyboard focus it had moves to the other one.
    void toggleSidebarByButton(bool shown);
    /// Shows the tab strip's sidebar button only while the sidebar is hidden.
    void updateSidebarButton();
    /// Puts the sidebar beside the content (wide) or takes it out to lie over it (narrow), as
    /// the window's width asks.
    void placeSidebar();
    /// Sizes the sidebar lying over the content: its own width, or the whole window below
    /// OnePaneWidth.
    void layoutOverlay();
    /// Hides the sidebar lying over the content once something in it was chosen; nothing in a
    /// wide window.
    void closeOverlay();
    /// Returns a new TerminalTab wired to the window.
    TerminalTab *makeTerminalTab();
    /// Returns the tabs holding a single session, which can move into an empty pane of a split,
    /// most recently used first.
    QList<TerminalTab *> movableSessions() const;
    /// Drags the session of a tab pulled out of the tab bar, for an empty pane to take; nothing
    /// for a tab that holds no single session. The tab that was current before comes back,
    /// since its empty pane is where the session goes.
    void dragSession(int index, int previous);
    /// Shows the lock screen in place of everything, or brings the window back. Locking closes
    /// open dialogs and popups, turns the shortcuts off, and closes the sessions unless they are
    /// kept while locked. Collection editors close too, except for those with unsaved changes when
    /// nobody could be asked about them.
    void applyLock(bool locked);
    /// Returns the number of sessions connected or connecting.
    int liveSessions() const;

    core::Library *m_library;
    Settings &m_settings;
    TerminalSettings m_terminal;
    bool m_closeToTray = false;
    /// Whether Termnix is quitting: closing the window no longer asks or hides it.
    bool m_quitting = false;
    /// Whether the tabs of the last run wait for Termnix to be unlocked.
    bool m_restorePending = false;
    /// Whether the lock under way drops unsaved changes of collections, as the person agreed.
    bool m_discardOnLock = false;
    /// Whether the window is narrow: the sidebar lies over the content when shown.
    bool m_narrow = false;
    /// Whether the sidebar is shown in a wide window; kept while the window is narrow.
    bool m_wideShown = true;
    /// The sidebar's width beside the content, which it keeps over the content.
    int m_sidebarWidth = 0;
    /// The section the settings showed last; kept while Termnix runs, not saved.
    int m_settingsSection = 0;
    quint64 m_useCounter = 0;
    QHash<QWidget *, quint64> m_used;
    /// The names given to tabs.
    QHash<QWidget *, QString> m_names;
    Locker *m_locker;
    Protector *m_protector;
    QStackedWidget *m_root;
    /// The page with the sidebar and the content; a narrow window's sidebar lies on it.
    QWidget *m_main;
    QSplitter *m_splitter;
    LockScreen *m_lockScreen;
    QList<QShortcut *> m_shortcuts;
    Sidebar *m_sidebar;
    TabBar *m_tabs;
    QStackedWidget *m_stack;
    StartPage *m_start;
    /// The button in the tab strip that shows the hidden sidebar.
    QToolButton *m_sidebarButton;
    /// The button in the sidebar's header that hides it.
    QToolButton *m_sidebarHide;
    QToolButton *m_tabList;
    ui::Toast *m_toast{nullptr};
};

} // namespace app
