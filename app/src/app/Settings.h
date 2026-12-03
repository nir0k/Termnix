#pragma once

#include "ui/Palette.h"
#include "ui/Theme.h"

#include <QByteArray>
#include <QSettings>
#include <QString>
#include <QStringList>

#include <optional>
#include <utility>

/// The shape of the terminal cursor.
enum class CursorShape { Block, Bar, Underline };

/// What the right button does in a terminal: opens the menu, pastes, or copies the selection and
/// pastes when there is none. With Shift it always opens the menu.
enum class RightClick { Menu, Paste, CopyOrPaste };

/// What a double click on a host in the sidebar does.
enum class DoubleClick { Connect, Files, Edit };

/// What a transfer does with files that exist already.
enum class Conflict { Ask, Replace, Skip };

/// The sessions' settings for reaching hosts.
struct ConnectionSettings
{
    /// The keep-alive interval in seconds of new hosts; 0 for none.
    int keepAlive = 0;
    /// The seconds each step of connecting may take.
    int timeout = 15;
    /// How often a lost connection is tried again; 0 for never.
    int attempts = 3;
    /// The seconds before each attempt.
    int retryAfter = 5;
    /// The username of new hosts and of addresses typed without one; empty for none.
    QString user;
};

/// The settings of the file views and transfers.
struct FileSettings
{
    /// Where downloads start; empty for the desktop's downloads folder.
    QString downloads;
    bool showHidden = false;
    Conflict conflict = Conflict::Ask;
};

/// The terminal settings that every terminal view follows.
struct TerminalSettings
{
    /// The colour scheme of every terminal.
    QString scheme = QStringLiteral("github-dark");
    /// The font family; empty for the system fixed-width font.
    QString fontFamily;
    /// The font size in points.
    int fontSize = 11;
    CursorShape cursor = CursorShape::Block;
    bool cursorBlink = true;
    int scrollback = 10000;
    bool copyOnSelect = true;
    bool middleClickPaste = true;
    bool warnMultilinePaste = true;
    bool audibleBell = false;
    /// The height of a line, in percent of the font's own.
    int lineSpacing = 100;
    /// The margin around the text, in pixels.
    int padding = 8;
    /// How opaque the background is, in percent.
    int opacity = 100;
    RightClick rightClick = RightClick::Menu;
};

/// Device preferences (`$XDG_CONFIG_HOME/termnix/settings.ini`) and window state
/// (`$XDG_STATE_HOME/termnix/state.ini`). The library holds hosts and credentials, not these.
class Settings
{
public:
    /// Reads the preferences and becomes the current object (current()).
    Settings();
    ~Settings();

    Settings(const Settings &) = delete;
    Settings &operator=(const Settings &) = delete;

    /// Returns the current object: the last one made; null when none is left.
    static Settings *current();
    /// Returns the connection settings of the current object, or the defaults without one.
    static ConnectionSettings currentConnection();
    /// Returns the file settings of the current object, or the defaults without one.
    static FileSettings currentFiles();

    /// The interface theme: a palette and whether its dark variant is used; no value until one
    /// was chosen or set at the first start.
    std::optional<std::pair<ui::PaletteId, bool>> theme() const;
    void setTheme(ui::PaletteId palette, bool dark);
    /// The root size of the interface in pixels: 14, 16 (default) or 18.
    int interfaceSize() const;
    void setInterfaceSize(int pixels);
    /// The interface language (`en`, `ru`), or empty to follow the system.
    QString language() const;
    void setLanguage(const QString &language);

    /// Whether the theme's colours stand out more from each other; off by default.
    bool highContrast() const;
    void setHighContrast(bool on);
    /// The interface's own accent colour as `#rrggbb`, or empty for the theme's.
    QString accent() const;
    void setAccent(const QString &color);
    /// Whether the rows of the sidebar and the file lists are lower; off by default.
    bool compactLists() const;
    void setCompactLists(bool on);

    TerminalSettings terminal() const;
    void setTerminal(const TerminalSettings &terminal);
    ConnectionSettings connection() const;
    void setConnection(const ConnectionSettings &connection);
    FileSettings files() const;
    void setFiles(const FileSettings &files);

    /// Whether the tabs open at the end come back at the next start; off by default.
    bool restoreTabs() const;
    void setRestoreTabs(bool on);
    DoubleClick doubleClick() const;
    void setDoubleClick(DoubleClick action);
    /// The tabs that were open when Termnix quit, as text the window wrote.
    QStringList openTabs() const;
    void setOpenTabs(const QStringList &tabs);
    /// The width of the panel beside a terminal in pixels; 0 when it was never changed.
    int sidePanelWidth() const;
    void setSidePanelWidth(int pixels);

    /// The idle minutes after which the app lock locks Termnix: 5, 15 (default), 30 or 60; 0 for
    /// never.
    int lockAfterMinutes() const;
    void setLockAfterMinutes(int minutes);
    /// Whether Termnix locks with the screen and when the computer sleeps; on by default.
    bool lockWithScreen() const;
    void setLockWithScreen(bool on);
    /// Whether sessions stay connected while Termnix is locked (on, the default) or close.
    bool keepSessionsLocked() const;
    void setKeepSessionsLocked(bool on);
    /// Whether Termnix shows a tray icon; off by default.
    bool trayIcon() const;
    void setTrayIcon(bool on);
    /// Whether closing the window keeps Termnix running in the tray (true, the default) or quits.
    bool closeToTray() const;
    void setCloseToTray(bool on);
    /// Whether closing a tab with a running session asks first; on by default.
    bool confirmCloseSession() const;
    void setConfirmCloseSession(bool on);
    /// A shortcut changed in Settings → Keyboard, as portable text (QKeySequence); empty for the
    /// action's default, `none` for a shortcut turned off.
    QString shortcut(const QString &id) const;
    void setShortcut(const QString &id, const QString &keys);

    /// Whether "Connect to all" opens one split tab instead of separate tabs (the default).
    bool connectAllSplit() const;
    void setConnectAllSplit(bool on);

    QByteArray windowGeometry() const;
    void setWindowGeometry(const QByteArray &geometry);
    QByteArray splitterState() const;
    void setSplitterState(const QByteArray &state);
    bool sidebarVisible() const;
    void setSidebarVisible(bool visible);
    /// The sidebar sections that are folded (`favorites`, `hosts`).
    QStringList foldedSections() const;
    void setFoldedSections(const QStringList &sections);

private:
    mutable QSettings m_config;
    QSettings m_state;
};
