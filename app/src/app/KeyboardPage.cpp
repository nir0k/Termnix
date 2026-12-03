#include "app/KeyboardPage.h"

#include "app/WordMatch.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

KeyButton::KeyButton(QWidget *parent)
    : QPushButton(parent)
{
    connect(this, &QPushButton::clicked, this, [this] { setRecording(!m_recording); });
}

void KeyButton::showKeys(const QString &text)
{
    m_text = text;
    if (!m_recording) {
        setText(text);
    }
}

void KeyButton::setRecording(bool on)
{
    m_recording = on;
    setText(on ? tr("Press the new keys…") : m_text);
    ui::setStyleProperty(this, "role", on ? u"primary"_s : QString());
}

bool KeyButton::event(QEvent *event)
{
    // While recording, the keys are this button's, not the window's shortcuts'.
    if (m_recording && event->type() == QEvent::ShortcutOverride) {
        event->accept();
        return true;
    }
    return QPushButton::event(event);
}

void KeyButton::keyPressEvent(QKeyEvent *event)
{
    if (!m_recording) {
        QPushButton::keyPressEvent(event);
        return;
    }
    const int key = event->key();
    if (key == Qt::Key_Escape) {
        setRecording(false);
        return;
    }
    if (event->modifiers() == Qt::NoModifier &&
        (key == Qt::Key_Delete || key == Qt::Key_Backspace)) {
        setRecording(false);
        Q_EMIT cleared();
        return;
    }
    // A modifier alone is not a shortcut yet: the key comes next.
    if (key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Alt ||
        key == Qt::Key_Meta || key == Qt::Key_AltGr || key == Qt::Key_unknown) {
        return;
    }
    setRecording(false);
    Q_EMIT pressed(QKeySequence(
        QKeyCombination(event->modifiers() & ~Qt::KeypadModifier, static_cast<Qt::Key>(key))));
}

void KeyButton::focusOutEvent(QFocusEvent *event)
{
    if (m_recording) {
        setRecording(false);
    }
    QPushButton::focusOutEvent(event);
}

KeyboardPage::KeyboardPage(Shortcuts *shortcuts, QWidget *parent)
    : QWidget(parent)
    , m_shortcuts(shortcuts)
    , m_message(new QLabel)
    , m_search(new QLineEdit)
    , m_nothing(new QLabel(tr("Nothing found")))
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *list = new QWidget;
    auto *grid = new QGridLayout(list);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(theme.px(0.5));
    grid->setVerticalSpacing(theme.px(0.3));
    grid->setColumnStretch(0, 1);
    int row = 0;
    for (const Action action : Shortcuts::actions()) {
        auto *name = new QLabel(Shortcuts::title(action), list);
        auto *keys = new KeyButton(list);
        keys->setMinimumWidth(theme.px(10));
        auto *off = new QToolButton(list);
        off->setIcon(ui::icon(u"Close"_s));
        off->setToolTip(tr("Turn the shortcut off"));
        auto *reset = new QPushButton(tr("Reset"), list);
        reset->setFlat(true);
        grid->addWidget(name, row, 0);
        grid->addWidget(keys, row, 1);
        grid->addWidget(off, row, 2);
        grid->addWidget(reset, row, 3);
        ++row;
        m_rows.append({.action = action, .name = name, .keys = keys, .off = off, .reset = reset});
        const auto turnOff = [this, action] {
            showMessage(QString());
            m_shortcuts->turnOff(action);
        };
        connect(keys, &KeyButton::cleared, this, turnOff);
        connect(off, &QToolButton::clicked, this, turnOff);
        connect(keys, &KeyButton::pressed, this,
                [this, action](const QKeySequence &pressed) { apply(action, pressed); });
        connect(reset, &QPushButton::clicked, this, [this, action] {
            showMessage(QString());
            m_shortcuts->reset(action);
        });
    }
    auto *resetAll = new QPushButton(tr("Reset all"));
    connect(resetAll, &QPushButton::clicked, this, [this] {
        showMessage(QString());
        m_shortcuts->resetAll();
    });
    auto *intro = new QLabel(tr("Click a shortcut and press the new keys; Esc keeps the old ones, "
                                "Delete turns the shortcut off. "
                                "In a terminal, Ctrl with a letter belongs to the program (Ctrl+K, "
                                "Ctrl+N, Ctrl+B for tmux…), so the app's shortcuts use Ctrl+Shift, "
                                "as GNOME Terminal and Konsole do."));
    intro->setWordWrap(true);
    ui::setTextRole(intro, ui::TextRole::Hint);
    m_search->setObjectName(u"shortcutSearch"_s);
    m_search->setPlaceholderText(tr("Search actions and keys"));
    m_search->setClearButtonEnabled(true);
    ui::setTextRole(m_nothing, ui::TextRole::Hint);
    m_nothing->setVisible(false);
    m_message->setWordWrap(true);
    m_message->setProperty("inlineError", true);
    auto *title = new QLabel(tr("Shortcuts"));
    ui::setTextRole(title, ui::TextRole::SectionTitle);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(ui::settingsPage(
        {ui::settingsSection(title, {intro, m_search, m_message, list, m_nothing, resetAll})}));
    connect(m_search, &QLineEdit::textChanged, this, &KeyboardPage::filter);
    connect(m_shortcuts, &Shortcuts::changed, this, &KeyboardPage::refresh);
    showMessage(QString());
    refresh();
}

bool KeyboardPage::isAllowed(QKeyCombination keys)
{
    const Qt::KeyboardModifiers held = keys.keyboardModifiers();
    const bool modifier =
        held.testAnyFlags(Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    return modifier || (keys.key() >= Qt::Key_F1 && keys.key() <= Qt::Key_F12);
}

void KeyboardPage::showMessage(const QString &text)
{
    m_message->setText(text);
    m_message->setVisible(!text.isEmpty());
}

void KeyboardPage::refresh()
{
    for (const Row &row : std::as_const(m_rows)) {
        const bool off = m_shortcuts->isOff(row.action);
        row.keys->showKeys(off ? tr("Off") : m_shortcuts->text(row.action));
        row.off->setEnabled(!off);
    }
    filter();
}

void KeyboardPage::filter()
{
    const QString needle = m_search->text();
    bool found = false;
    for (const Row &row : std::as_const(m_rows)) {
        const bool shown =
            wordsMatch(needle, {Shortcuts::title(row.action), m_shortcuts->text(row.action)});
        row.name->setVisible(shown);
        row.keys->setVisible(shown);
        row.off->setVisible(shown);
        row.reset->setVisible(shown && !m_shortcuts->isDefault(row.action));
        found = found || shown;
    }
    m_nothing->setVisible(!found);
}

void KeyboardPage::apply(Action action, const QKeySequence &keys)
{
    const QKeyCombination pressed = keys[0];
    if (!isAllowed(pressed)) {
        showMessage(tr("A shortcut needs Ctrl, Alt or Super, or a function key."));
        return;
    }
    if (const std::optional<Action> other = m_shortcuts->setKeys(action, keys)) {
        showMessage(tr("%1 is used by “%2” already.")
                        .arg(keys.toString(QKeySequence::NativeText), Shortcuts::title(*other)));
        return;
    }
    // Allowed, but programs in a terminal will not get these keys any more.
    const bool sidebar = action == Action::SidebarCopy || action == Action::SidebarPaste ||
                         action == Action::SidebarDuplicate;
    const bool ctrlLetter = pressed.keyboardModifiers() == Qt::ControlModifier &&
                            pressed.key() >= Qt::Key_A && pressed.key() <= Qt::Key_Z &&
                            !Shortcuts::isPattern(action) && !sidebar;
    showMessage(ctrlLetter ? tr("In a terminal, programs use %1; they will not get it any "
                                "more.")
                                 .arg(keys.toString(QKeySequence::NativeText))
                           : QString());
}

} // namespace app
