#pragma once

#include <QPainterPath>
#include <QTabBar>

namespace app {

/// The tabs of the main window, drawn as browser tabs: the current tab rounded at the top, on the
/// surface colour, flaring into the content below; the other tabs in the strip's colour, showing a
/// plate only under the pointer; no lines. A dot shows a session's state, then the host's icon, and
/// the title in italics while a page tab is unused.
class TabBar : public QTabBar
{
    Q_OBJECT

public:
    explicit TabBar(QWidget *parent = nullptr);

    /// Marks a tab as unused (italic title): the next page opened reuses it.
    void setPreview(int index, bool preview);
    bool isPreview(int index) const;
    /// Sets the state dot of a tab as Pane::State, or -1 for none.
    void setState(int index, int state);
    /// Marks a tab whose session rang the bell while it was not current.
    void setAttention(int index, bool attention);

Q_SIGNALS:
    /// A tab was dragged down out of the bar, as onto an empty pane of a split; the bar's own
    /// move of the tab has ended. @p previous is the tab that was current before the press,
    /// which the drag is meant for; -1 for none.
    void tabDragRequested(int index, int previous);

protected:
    void paintEvent(QPaintEvent *event) override;
    QSize tabSizeHint(int index) const override;
    QSize minimumTabSizeHint(int index) const override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    /// Gives a new tab its close button.
    void tabInserted(int index) override;
    /// Follows the tab under the pointer for its highlight.
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    /// Puts the close buttons in the middle of the tabs' shapes.
    void tabLayoutChange() override;

public:
    /// Keeps a close button in its place when QTabBar moves it.
    bool eventFilter(QObject *watched, QEvent *event) override;
    /// Is no wider than the tabs, so that a button after the bar stays next to the last tab.
    QSize minimumSizeHint() const override;

private:
    /// Reads a value of a tab's extra data.
    QVariant extra(int index, const char *key) const;
    /// Writes a value of a tab's extra data.
    void setExtra(int index, const char *key, const QVariant &value);
    /// Returns the outline of the current tab: up its sides and around its rounded top, from
    /// the flare on one side to the flare on the other.
    QPainterPath currentShape(const QRect &rect) const;
    /// Returns the plate of another tab: rounded at the top, square at the bottom, with a seam on
    /// its right, reaching halfway under the flare of the current tab next to it.
    QPainterPath plateShape(int index) const;
    /// Returns the vertical middle of a tab's content, below the room above its top.
    int contentCentre(const QRect &rect) const;
    /// Puts a tab's close button inside the tab's shape.
    void placeButton(int index);
    /// Highlights the tab under the pointer; -1 for none.
    void setHovered(int index);

    int m_hovered = -1;
    /// The tab pressed with the left button, and where; -1 while none is.
    int m_pressed = -1;
    QPointF m_pressedAt;
    /// The current tab before the press made the pressed one current.
    int m_beforePress = -1;
};

} // namespace app
