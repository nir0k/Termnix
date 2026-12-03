#include "app/Shortcuts.h"

#include "app/Settings.h"
#include "terminal/TerminalView.h"

#include <QCoreApplication>
#include <QWidget>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// An action's stored name, its name for the interface and its default keys.
struct Entry
{
    Action action;
    const char *id;
    const char *title;
    QList<QKeySequence> defaults;
};

/// Every action, in the order Settings → Keyboard shows them.
const QList<Entry> &entries()
{
    static const QList<Entry> list{
        {Action::Copy, "copy", QT_TRANSLATE_NOOP("app::Shortcuts", "Copy"), {u"Ctrl+Shift+C"_s}},
        {Action::Paste, "paste", QT_TRANSLATE_NOOP("app::Shortcuts", "Paste"), {u"Ctrl+Shift+V"_s}},
        {Action::Find,
         "find",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Find in the terminal"),
         {u"Ctrl+Shift+F"_s}},
        {Action::FindNext,
         "findNext",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Find next"),
         {u"Ctrl+Shift+G"_s}},
        {Action::FindPrevious,
         "findPrevious",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Find previous"),
         {u"Ctrl+Shift+H"_s}},
        {Action::NewTabForHost,
         "newTab",
         QT_TRANSLATE_NOOP("app::Shortcuts", "New tab for this host"),
         {u"Ctrl+Shift+T"_s}},
        {Action::CloseTab,
         "closeTab",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Close tab"),
         {u"Ctrl+Shift+W"_s}},
        {Action::NextTab,
         "nextTab",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Next tab"),
         {u"Ctrl+PgDown"_s}},
        {Action::PreviousTab,
         "previousTab",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Previous tab"),
         {u"Ctrl+PgUp"_s}},
        {Action::GoToTab,
         "goToTab",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Go to tab 1…9"),
         {u"Alt+1"_s}},
        {Action::SplitRight,
         "splitRight",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Split right"),
         {u"Ctrl+("_s}},
        {Action::SplitDown,
         "splitDown",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Split down"),
         {u"Ctrl+)"_s}},
        {Action::MovePane,
         "movePane",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Move between panes"),
         {u"Alt+Left"_s}},
        {Action::MaximizePane,
         "maximizePane",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Maximise or restore a pane"),
         {u"Ctrl+Shift+X"_s}},
        {Action::ZoomIn,
         "zoomIn",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Zoom in"),
         {u"Ctrl++"_s, u"Ctrl+="_s}},
        {Action::ZoomOut,
         "zoomOut",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Zoom out"),
         {u"Ctrl+-"_s}},
        {Action::ZoomReset,
         "zoomReset",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Reset the zoom"),
         {u"Ctrl+0"_s}},
        {Action::FullScreen,
         "fullScreen",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Full screen"),
         {QKeySequence(Qt::Key_F11)}},
        {Action::QuickConnect,
         "quickConnect",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Quick connect"),
         {u"Ctrl+Shift+P"_s}},
        {Action::NewHost,
         "newHost",
         QT_TRANSLATE_NOOP("app::Shortcuts", "New host"),
         {u"Ctrl+Shift+N"_s}},
        {Action::FilesPanel,
         "files",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Files beside the terminal"),
         {u"Ctrl+Shift+E"_s}},
        {Action::OpenFiles,
         "openFiles",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Open the files of a host"),
         {u"Ctrl+Shift+K"_s}},
        {Action::ToggleSidebar,
         "sidebar",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Show or hide the sidebar"),
         {u"Ctrl+Shift+B"_s}},
        {Action::SidebarCopy,
         "sidebarCopy",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Copy a host or collection (sidebar)"),
         {u"Ctrl+C"_s}},
        {Action::SidebarPaste,
         "sidebarPaste",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Paste a host or collection (sidebar)"),
         {u"Ctrl+V"_s}},
        {Action::SidebarDuplicate,
         "sidebarDuplicate",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Duplicate a host or collection (sidebar)"),
         {u"Ctrl+D"_s}},
        {Action::Settings,
         "settings",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Settings"),
         {u"Ctrl+,"_s}},
        {Action::Keychain,
         "keychain",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Keychain"),
         {u"Ctrl+Shift+I"_s}},
        {Action::Lock,
         "lock",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Lock Termnix"),
         {u"Ctrl+Shift+L"_s}},
        {Action::FocusNextArea,
         "focusNext",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Move the focus to the next area"),
         {QKeySequence(Qt::Key_F6)}},
        {Action::FocusPreviousArea,
         "focusPrevious",
         QT_TRANSLATE_NOOP("app::Shortcuts", "Move the focus to the previous area"),
         {QKeySequence(Qt::ShiftModifier | Qt::Key_F6)}},
    };
    return list;
}

/// Returns an action's entry.
const Entry &entryOf(Action action)
{
    for (const Entry &e : entries()) {
        if (e.action == action) {
            return e;
        }
    }
    return entries().constFirst();
}

/// The stored keys of an action turned off.
constexpr QStringView Off = u"none";

/// The shortcuts in use.
Shortcuts *currentShortcuts = nullptr;

} // namespace

Shortcuts::Shortcuts(Settings &settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    for (const Entry &e : entries()) {
        const QString stored = settings.shortcut(QString::fromLatin1(e.id));
        if (stored == Off) {
            m_changed.insert(e.action, QKeySequence());
        } else if (!stored.isEmpty()) {
            m_changed.insert(e.action, QKeySequence(stored, QKeySequence::PortableText));
        }
    }
    currentShortcuts = this;
    applyToTerminal();
    connect(this, &Shortcuts::changed, this, &Shortcuts::applyToTerminal);
}

void Shortcuts::applyToTerminal() const
{
    terminal::TerminalView::setReservedShortcuts(reserved());
    terminal::TerminalView::setCopyPasteKeys(combinations(Action::Copy).value(0),
                                             combinations(Action::Paste).value(0));
}

Shortcuts::~Shortcuts()
{
    if (currentShortcuts == this) {
        currentShortcuts = nullptr;
    }
}

Shortcuts *Shortcuts::current()
{
    return currentShortcuts;
}

QList<Action> Shortcuts::actions()
{
    QList<Action> list;
    for (const Entry &e : entries()) {
        list.append(e.action);
    }
    return list;
}

QString Shortcuts::title(Action action)
{
    return QCoreApplication::translate("app::Shortcuts", entryOf(action).title);
}

bool Shortcuts::isPattern(Action action)
{
    return action == Action::GoToTab || action == Action::MovePane;
}

QList<QKeySequence> Shortcuts::keys(Action action) const
{
    const auto changed = m_changed.constFind(action);
    if (changed == m_changed.cend()) {
        return entryOf(action).defaults;
    }
    return changed->isEmpty() ? QList<QKeySequence>{} : QList<QKeySequence>{*changed};
}

QString Shortcuts::text(Action action) const
{
    if (isOff(action)) {
        return {};
    }
    if (isPattern(action)) {
        const Qt::KeyboardModifiers modifiers = keys(action).constFirst()[0].keyboardModifiers();
        const QString prefix = QKeySequence(QKeyCombination(modifiers, Qt::Key_1))
                                   .toString(QKeySequence::NativeText)
                                   .chopped(1);
        return action == Action::GoToTab
                   ? prefix + u"1…9"_s
                   : prefix + QCoreApplication::translate("app::Shortcuts", "arrows");
    }
    QStringList texts;
    for (const QKeySequence &k : keys(action)) {
        texts.append(k.toString(QKeySequence::NativeText));
    }
    return texts.join(u" · "_s);
}

bool Shortcuts::isDefault(Action action) const
{
    return !m_changed.contains(action);
}

QString Shortcuts::withKeys(const QString &text, Action action)
{
    const QString keys = currentShortcuts ? currentShortcuts->text(action) : QString();
    return keys.isEmpty() ? text : u"%1 (%2)"_s.arg(text, keys);
}

void Shortcuts::bindToolTip(QWidget *widget, const QString &text, Action action)
{
    widget->setToolTip(withKeys(text, action));
    if (currentShortcuts) {
        connect(currentShortcuts, &Shortcuts::changed, widget,
                [widget, text, action] { widget->setToolTip(withKeys(text, action)); });
    }
}

QList<QKeyCombination> Shortcuts::combinations(Action action) const
{
    QList<QKeyCombination> list;
    if (isOff(action)) {
        return list;
    }
    if (isPattern(action)) {
        const Qt::KeyboardModifiers modifiers = keys(action).constFirst()[0].keyboardModifiers();
        const QList<Qt::Key> patternKeys =
            action == Action::GoToTab
                ? QList<Qt::Key>{Qt::Key_1, Qt::Key_2, Qt::Key_3, Qt::Key_4, Qt::Key_5,
                                 Qt::Key_6, Qt::Key_7, Qt::Key_8, Qt::Key_9}
                : QList<Qt::Key>{Qt::Key_Left, Qt::Key_Right, Qt::Key_Up, Qt::Key_Down};
        for (const Qt::Key key : patternKeys) {
            list.append(QKeyCombination(modifiers, key));
        }
        return list;
    }
    for (const QKeySequence &k : keys(action)) {
        if (!k.isEmpty()) {
            list.append(k[0]);
        }
    }
    return list;
}

std::optional<Action> Shortcuts::setKeys(Action action, const QKeySequence &keys)
{
    if (keys.isEmpty()) {
        return std::nullopt;
    }
    QKeySequence wanted(keys[0]);
    if (isPattern(action)) {
        wanted = QKeySequence(QKeyCombination(
            keys[0].keyboardModifiers(), action == Action::GoToTab ? Qt::Key_1 : Qt::Key_Left));
    }
    // Checked as it would be stored, a pattern's keys too.
    const bool hadOwn = m_changed.contains(action);
    const QKeySequence before = m_changed.value(action);
    m_changed.insert(action, wanted);
    const QList<QKeyCombination> taken = combinations(action);
    if (hadOwn) {
        m_changed.insert(action, before);
    } else {
        m_changed.remove(action);
    }
    for (const Action other : actions()) {
        if (other == action) {
            continue;
        }
        for (const QKeyCombination c : combinations(other)) {
            if (taken.contains(c)) {
                return other;
            }
        }
    }
    store(action, wanted);
    return std::nullopt;
}

void Shortcuts::turnOff(Action action)
{
    m_changed.insert(action, QKeySequence());
    m_settings.setShortcut(QString::fromLatin1(entryOf(action).id), Off.toString());
    Q_EMIT changed();
}

bool Shortcuts::isOff(Action action) const
{
    const auto changed = m_changed.constFind(action);
    return changed != m_changed.cend() && changed->isEmpty();
}

void Shortcuts::reset(Action action)
{
    m_changed.remove(action);
    m_settings.setShortcut(QString::fromLatin1(entryOf(action).id), QString());
    Q_EMIT changed();
}

void Shortcuts::resetAll()
{
    for (const Entry &e : entries()) {
        m_settings.setShortcut(QString::fromLatin1(e.id), QString());
    }
    m_changed.clear();
    Q_EMIT changed();
}

QList<QKeyCombination> Shortcuts::reserved() const
{
    QList<QKeyCombination> list;
    for (const Action action : actions()) {
        if (action != Action::Copy && action != Action::Paste && action != Action::SidebarCopy &&
            action != Action::SidebarPaste && action != Action::SidebarDuplicate &&
            action != Action::FocusNextArea && action != Action::FocusPreviousArea) {
            list.append(combinations(action));
        }
    }
    return list;
}

void Shortcuts::store(Action action, const QKeySequence &keys)
{
    // Keys equal to the defaults are stored as the defaults.
    const bool defaults = QList<QKeySequence>{keys} == entryOf(action).defaults;
    if (defaults) {
        m_changed.remove(action);
    } else {
        m_changed.insert(action, keys);
    }
    m_settings.setShortcut(QString::fromLatin1(entryOf(action).id),
                           defaults ? QString() : keys.toString(QKeySequence::PortableText));
    Q_EMIT changed();
}

} // namespace app
