#pragma once

#include "app/Shortcuts.h"

#include <QPushButton>
#include <QWidget>

class QGridLayout;
class QLabel;
class QLineEdit;
class QToolButton;

namespace app {

/// A button that shows an action's keys and, once clicked, takes the next keys pressed as new
/// ones: modifiers with a key, or a function key alone. Esc gives up; Delete and Backspace alone
/// turn the shortcut off.
class KeyButton : public QPushButton
{
    Q_OBJECT

public:
    explicit KeyButton(QWidget *parent = nullptr);

    /// Shows keys as text while not recording.
    void showKeys(const QString &text);
    /// Returns whether the button waits for keys.
    bool isRecording() const { return m_recording; }

Q_SIGNALS:
    /// Keys were pressed while recording.
    void pressed(const QKeySequence &keys);
    /// Delete or Backspace was pressed while recording.
    void cleared();

protected:
    bool event(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    /// Starts or stops waiting for keys.
    void setRecording(bool on);

    bool m_recording = false;
    QString m_text;
};

/// Settings → Keyboard: every action with its keys, found by a search, changed by clicking them and
/// pressing new ones, turned off, reset one by one or all at once. Keys another action has are
/// refused; Ctrl with a letter is allowed with a warning, as programs in a terminal use it.
class KeyboardPage : public QWidget
{
    Q_OBJECT

public:
    explicit KeyboardPage(Shortcuts *shortcuts, QWidget *parent = nullptr);

    /// Returns whether keys can be a shortcut: Ctrl, Alt or Meta with a key, or F1 to F12 alone.
    static bool isAllowed(QKeyCombination keys);

private:
    /// Shows every action's keys and the buttons that apply to it.
    void refresh();
    /// Shows the actions whose name or keys match the search.
    void filter();
    /// Shows a message above the list, or hides it when empty.
    void showMessage(const QString &text);
    /// Gives an action the keys pressed on its button, or says why not.
    void apply(Action action, const QKeySequence &keys);

    Shortcuts *m_shortcuts;
    QLabel *m_message;
    /// One action's row: its name, its keys and the buttons that turn it off and reset it.
    struct Row
    {
        Action action;
        QLabel *name;
        KeyButton *keys;
        QToolButton *off;
        QPushButton *reset;
    };
    QLineEdit *m_search;
    QLabel *m_nothing;
    QList<Row> m_rows;
};

} // namespace app
