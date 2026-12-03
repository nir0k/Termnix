#pragma once

#include <QFrame>
#include <QIcon>
#include <QStringList>
#include <QTimer>

#include <functional>
#include <optional>

class QGridLayout;
class QLabel;
class QPushButton;

namespace ui {

/// Shows a sized popup at a point of the screen, moved so it stays inside the screen.
///
/// @param popup The popup window.
/// @param position The top left corner in global coordinates.
void showOnScreen(QWidget *popup, QPoint position);

/// Shows a popup below @p anchor, or above it when it would leave the window, as from the
/// formatting toolbar at the bottom of the editor.
void showNear(QWidget *popup, QWidget *anchor);

/// A transient message (snackbar): one line at the bottom of a window,
/// with Undo or another action when the operation can be reverted. One at a time; a new message
/// replaces the shown one.
class Toast : public QFrame
{
    Q_OBJECT

public:
    /// Creates the toast floating over @p host, which it follows when resized.
    explicit Toast(QWidget *host);

    /// Shows a message for a few seconds.
    ///
    /// @param text The message.
    /// @param action The action's label, such as Undo; empty for none.
    /// @param onAction Called when the action is chosen; the toast then closes.
    void showMessage(const QString &text, const QString &action = {},
                     std::function<void()> onAction = {});

    /// Follows the host's size, so the toast stays at the bottom centre.
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void place();

    QLabel *m_text;
    QPushButton *m_action;
    std::function<void()> m_onAction;
    QTimer m_hide;
};

/// A grid of colour tiles: Default, then the tag colours, each drawn as what it will look like,
/// and below them a custom colour chosen in the colour dialog. The current
/// choice is outlined.
class ColorGrid : public QWidget
{
    Q_OBJECT

public:
    /// What the tiles show.
    enum class Style {
        /// A letter in the colour, for text colour.
        Text,
        /// A letter on the colour, for highlights.
        Highlight,
        /// The colour itself, for the colour of a title.
        Swatch,
    };

    explicit ColorGrid(Style style, QWidget *parent = nullptr);

    /// Marks the current colour key; empty for Default.
    void setCurrent(const QString &key);

Q_SIGNALS:
    /// Emitted with the chosen colour key: a tag colour key, a custom colour as `#rrggbb`, or
    /// empty for Default.
    void chosen(const QString &key);

private:
    void rebuild();

    Style m_style;
    QString m_current;
    QGridLayout *m_grid;
};

/// A popup with a colour grid, opened from the editor's text colour and highlight buttons and
/// from a tag's menu in the sidebar.
class ColorPopup : public QFrame
{
    Q_OBJECT

public:
    ColorPopup(ColorGrid::Style style, QWidget *parent = nullptr);

    /// Shows the popup below @p anchor, or above it near the bottom of the window, with
    /// @p current marked.
    void open(QWidget *anchor, const QString &current);

Q_SIGNALS:
    void chosen(const QString &key);

private:
    ColorGrid *m_grid;
};

} // namespace ui
