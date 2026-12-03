#pragma once

#include <QKeySequence>
#include <QList>
#include <QMap>
#include <QObject>

#include <optional>

class QWidget;
class Settings;

namespace app {

/// The actions that have keyboard shortcuts.
enum class Action {
    Copy,
    Paste,
    Find,
    FindNext,
    FindPrevious,
    NewTabForHost,
    CloseTab,
    NextTab,
    PreviousTab,
    /// A pattern: its modifiers with the digits 1 to 9.
    GoToTab,
    SplitRight,
    SplitDown,
    /// A pattern: its modifiers with the arrow keys.
    MovePane,
    MaximizePane,
    ZoomIn,
    ZoomOut,
    ZoomReset,
    FullScreen,
    QuickConnect,
    NewHost,
    FilesPanel,
    OpenFiles,
    ToggleSidebar,
    SidebarCopy,
    SidebarPaste,
    SidebarDuplicate,
    Settings,
    Keychain,
    /// Locks Termnix when the app lock is on.
    Lock,
    /// The focus goes to the next area of the window: the sidebar, the tab, the Files panel.
    FocusNextArea,
    FocusPreviousArea,
};

/// The keyboard shortcuts of Termnix: each action's keys, its defaults until the person changes
/// them in Settings → Keyboard, stored in the settings. The window, its tabs, the sidebar and the
/// terminal take their keys from here and follow changed().
///
/// One object is current at a time (current()); it is made by the application, or by a test. It
/// tells the terminal (TerminalView) which keys the window's shortcuts take and which keys copy
/// and paste, now and whenever they change.
class Shortcuts : public QObject
{
    Q_OBJECT

public:
    /// Reads the changed shortcuts from the settings and becomes the current object.
    explicit Shortcuts(Settings &settings, QObject *parent = nullptr);
    ~Shortcuts() override;

    Shortcuts(const Shortcuts &) = delete;
    Shortcuts &operator=(const Shortcuts &) = delete;

    /// Returns the current object; null when none was made.
    static Shortcuts *current();

    /// Returns every action in the order Settings → Keyboard shows them.
    static QList<Action> actions();
    /// Returns an action's name in the interface language.
    static QString title(Action action);
    /// Returns whether an action is a pattern (GoToTab, MovePane): only its modifiers change.
    static bool isPattern(Action action);

    /// Returns an action's keys: one sequence once changed, its defaults (Zoom in has two), or none
    /// when it is turned off.
    /// For a pattern, the sequence of its modifiers with its first key (`1` or Left).
    QList<QKeySequence> keys(Action action) const;
    /// Returns an action's keys as Settings → Keyboard shows them, such as "Alt+1…9"; empty for an
    /// action turned off.
    QString text(Action action) const;
    /// Returns whether an action has its default keys.
    bool isDefault(Action action) const;

    /// Returns a text followed by an action's current keys in brackets, such as
    /// "Quick connect (Ctrl+Shift+P)"; the text alone while there is no current object.
    static QString withKeys(const QString &text, Action action);
    /// Gives a widget the tooltip withKeys() makes, and makes it again whenever the keys change.
    ///
    /// @param widget The widget; the connection ends with it.
    /// @param text The tooltip without the keys, in the interface language.
    /// @param action The action the widget runs.
    static void bindToolTip(QWidget *widget, const QString &text, Action action);

    /// Gives an action new keys; for a pattern, only their modifiers count.
    ///
    /// @return No value once set; the action that has any of the keys already, which is left as
    ///         it is.
    std::optional<Action> setKeys(Action action, const QKeySequence &keys);
    /// Takes an action's keys away, so that nothing but the interface runs it.
    void turnOff(Action action);
    /// Returns whether an action's keys were taken away.
    bool isOff(Action action) const;
    /// Gives an action its default keys back.
    void reset(Action action);
    /// Gives every action its default keys back.
    void resetAll();

    /// Returns every key combination an action takes; a pattern's nine or four.
    QList<QKeyCombination> combinations(Action action) const;
    /// Returns the keys of the window's shortcuts that the terminal lets through instead of
    /// sending them to the program: every action's but copying, pasting, the sidebar's own and
    /// moving between areas, which a terminal's program gets (F6 in Midnight Commander).
    QList<QKeyCombination> reserved() const;

Q_SIGNALS:
    /// An action's keys changed.
    void changed();

private:
    /// Tells the terminal the keys it lets through and the keys that copy and paste.
    void applyToTerminal() const;
    /// Stores an action's keys.
    void store(Action action, const QKeySequence &keys);

    Settings &m_settings;
    /// The changed keys, by action, empty for one turned off; actions with their defaults are
    /// absent.
    QMap<Action, QKeySequence> m_changed;
};

} // namespace app
