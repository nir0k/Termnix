#pragma once

#include "app/FilesPanel.h"
#include "app/InfoPanel.h"
#include "app/Pane.h"
#include "app/Settings.h"

#include <QPointer>
#include <QWidget>

#include <functional>

class QComboBox;
class QLabel;
class QMenu;
class QShortcut;
class QToolButton;
class QVBoxLayout;
class QFrame;
class QSplitter;

namespace core {
class Library;
class Sftp;
} // namespace core

namespace app {

/// A tab of sessions: one pane, or two to four in a split whose lines are dragged to resize them.
/// The header names the host and its address (or the collection or "Split") and holds the Files and
/// Info & status buttons of SSH sessions, Find, the layout menu and "Type in all panes"; the
/// session menu at its end holds what is done less often. The Files or the Info & status panel
/// opens beside the panes.
class TerminalTab : public QWidget
{
    Q_OBJECT

public:
    explicit TerminalTab(core::Library *library, QWidget *parent = nullptr);

    /// Adds a session of a host in the first empty pane, or in a new pane while fewer than four
    /// are open; the layout grows to fit.
    void addHost(const core::Host &host);

    /// Names the tab after a collection, as when "Connect to all" opened it.
    void setCollection(const QString &id, const QString &name, const QString &icon,
                       const QString &colour);
    QString collectionId() const { return m_collectionId; }

    /// Returns the open sessions, in pane order.
    QList<Pane *> panes() const;
    /// Returns the active pane, or null when every pane is empty.
    Pane *activePane() const;
    /// Makes the pane of a host active; returns whether the tab has one.
    bool activateHost(const QString &hostId);
    /// Returns whether a session of the tab is running.
    bool hasRunningSession() const;

    /// Returns the tab's title, icon and the state of its dot.
    QString title() const;
    QIcon icon() const;
    Pane::State state() const;

    /// Applies the terminal settings to every pane.
    void applySettings(const TerminalSettings &settings);

    /// Opens Files beside the active SSH session, or closes them (Ctrl+Shift+E).
    void toggleFiles();
    /// Opens the find bar of the active pane, or gives it the focus.
    void showFind() const;
    /// Goes to the next match of the active pane's search, back into the history, or to the
    /// previous one; opens the find bar when it has no text to find.
    void findNext(bool backwards) const;
    /// Makes the terminal font of every pane bigger (1) or smaller (-1), or gives it back the
    /// size of the settings (0). The zoom belongs to the tab and is not saved.
    void zoom(int step);
    /// Returns the Files panel; null while it is closed.
    FilesPanel *filesPanel() const { return m_files; }
    /// Returns a new session menu for the active pane, which the caller shows and deletes; null
    /// when every pane is empty.
    QMenu *sessionMenu();
    /// Opens Info & status beside the active SSH session in place of Files, or closes it.
    void toggleInfo();
    /// Returns the Info & status panel; null while it is closed.
    InfoPanel *infoPanel() const { return m_info; }

    /// Changes the layout: empty panes are added; of the panes beyond its size the empty ones go
    /// first, then sessions other than the active one, still connected (sessionsReleased()).
    void setLayoutKey(const QString &key);
    QString layoutKey() const { return m_layout; }

    /// Sets where empty panes find sessions to take in: the window's other tabs that hold a single
    /// session, most recently used first.
    void setMovableSessions(std::function<QList<TerminalTab *>()> sessions);
    /// Returns whether the tab holds one session and nothing else, so that it can move into an
    /// empty pane of another tab.
    bool isSingleSession() const;
    /// Takes the tab's only session out, still connected, for another tab; the tab is left
    /// empty and asks to close (emptied()).
    ///
    /// @return The session, without a parent; null when the tab holds no single session.
    Pane *takeSession();
    /// Takes every session out, still connected, for the tab that takes this one's place; only
    /// empty panes are left, and the tab does not ask to close.
    ///
    /// @return The sessions in pane order, without a parent.
    QList<Pane *> takeSessions();
    /// Takes a session another tab released into a new pane, still connected; for a tab that has
    /// none yet.
    void takeIn(Pane *pane);

Q_SIGNALS:
    /// The title, icon, state or panes changed.
    void changed();
    /// The layout has no place left for these sessions, in pane order: they have no parent, and
    /// each should get a tab of its own (takeIn()).
    void sessionsReleased(const QList<app::Pane *> &panes);
    /// The last pane was closed; the tab should close.
    void emptied();
    /// A pane rang the bell.
    void bellRang();
    /// The session menu asked for another tab with a session of a host.
    void hostTabRequested(const core::Host &host);
    /// The session menu asked to edit a saved host.
    void editHostRequested(const QString &hostId);
    /// A pane asked to unlock the protected item that keeps its jump host locked.
    void unlockRequested(const QString &itemId);
    /// "Open in a tab" in the Files panel: a Files tab of a host should open over the SFTP of
    /// its session, on a folder.
    void filesTabRequested(const core::Host &host, core::Sftp *sftp, const QString &path);

private:
    /// A place of the layout: a session or an empty pane.
    struct Slot
    {
        QPointer<Pane> pane;
        QPointer<QWidget> empty;
        QWidget *widget() const { return pane ? static_cast<QWidget *>(pane) : empty.data(); }
    };

    /// Creates the empty pane that offers the other tabs' sessions and hosts.
    QWidget *makeEmptyPane();
    /// Moves another tab's session into a place, which it fills without reconnecting.
    void adoptSession(int index, TerminalTab *source);
    /// Lets go of a session: it no longer reports to this tab, and has no parent.
    void release(Pane *pane);
    /// Puts a session into a place.
    void fillSlot(int index, const core::Host &host);
    /// Removes a place.
    void removeSlot(int index);
    /// Rebuilds the splitters from the layout and the places.
    void rebuild();
    /// Sends typed input to its pane or, with "Type in all panes", to every pane.
    void route(Pane *from, const QByteArray &bytes) const;
    /// Makes a place active.
    void setActive(int index);
    /// Moves the focus to the next pane in a direction (-1 back, 1 forward).
    void focusNext(int step);
    /// Maximises the active pane or restores the layout.
    void toggleMaximize();
    /// Updates the header: the title of a split and the buttons that fit the active pane.
    void refreshHeader();
    /// Makes the tab's shortcuts from the current keys.
    void installShortcuts();
    /// Returns the settings with the tab's zoom applied to the font size.
    TerminalSettings zoomed() const;
    /// Opens the session menu of the active pane under its button.
    void openMenu();
    /// Keeps the width the person gave the panel beside the panes.
    void storeSideWidth() const;
    /// Opens the menu of a pane's terminal, as its right button does.
    void openTerminalMenu(Pane *pane, const QPoint &globalPos);
    /// Adds an empty pane to the right, unless the tab has four.
    void splitRight();
    /// Adds an empty pane below, unless the tab has four.
    void splitDown();
    /// Opens the layout menu.
    void openLayoutMenu();
    /// Wires a pane's signals.
    void wire(Pane *pane);
    /// Opens the Files panel of a session.
    void openFiles(Pane *pane);
    /// Closes the Files panel.
    void closeFiles();
    /// Opens the Info & status panel of a session.
    void openInfo(Pane *pane);
    /// Closes the Info & status panel.
    void closeInfo();
    /// Adds the ground a panel beside the panes lies on, and gives it its width.
    ///
    /// @return The ground, whose layout takes the panel.
    QWidget *addSideGround();
    /// Removes the ground of a panel beside the panes, and the panel with it.
    void removeSideGround(QWidget *panel);
    /// Shows the Files button for SSH sessions, checked while the panel is open.
    void refreshFilesButton();
    /// Shows the Info & status button for an active SSH session, checked while the panel is open.
    void refreshInfoButton();
    /// Shows the Reconnect and Keep-alive buttons for the active pane, with its state.
    void refreshSessionButtons();
    /// Shows the line settings, the baud rate and Send break while the active pane is serial.
    void refreshSerial();

    core::Library *m_library;
    TerminalSettings m_settings;
    QString m_layout = QStringLiteral("1");
    QList<Slot> m_slots;
    int m_active = 0;
    int m_maximized = -1;
    bool m_broadcast = false;
    QString m_collectionId;
    QString m_collectionName;
    QString m_collectionIcon;
    QString m_collectionColour;

    QWidget *m_header;
    QLabel *m_glyph;
    QLabel *m_title;
    QLabel *m_subtitle;
    QToolButton *m_infoButton;
    QToolButton *m_filesButton;
    QToolButton *m_layoutButton;
    QToolButton *m_broadcastButton;
    QToolButton *m_reconnectButton;
    QToolButton *m_keepAliveButton;
    QToolButton *m_menuButton;
    /// The device and line settings of the active serial pane.
    QLabel *m_line;
    QComboBox *m_baud;
    QToolButton *m_break;
    QFrame *m_broadcastBar;
    QVBoxLayout *m_body;
    QSplitter *m_split;
    QPointer<FilesPanel> m_files;
    QPointer<InfoPanel> m_info;
    QWidget *m_root = nullptr;
    QList<QShortcut *> m_shortcuts;
    /// Points added to the font size of the settings, or taken from it.
    int m_zoom = 0;
    /// The other tabs whose sessions empty panes offer.
    std::function<QList<TerminalTab *>()> m_movableSessions;
};

} // namespace app
