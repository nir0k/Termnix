#pragma once

#include <QWidget>

namespace ui {

/// The height of the header row of the main window's panels, in rem: the tab strip of the content
/// and the search row of the sidebar, so that the two are level.
inline constexpr double PanelHeaderRem = 2.5;

/// Rounds the corners of a panel that lies on the window's background, as the main window's
/// sidebar and content do.
///
/// The panel's children paint their own backgrounds over its corners, so a style sheet radius
/// would not show. This overlay lies over them instead and fills each corner outside the arc with
/// the colour of the ground around the panel. It lets the mouse through, follows the panel's
/// size and stays above children added later.
class PanelCorners : public QWidget
{
    Q_OBJECT

public:
    /// A corner of the panel.
    enum Corner {
        TopLeft = 0x1,
        TopRight = 0x2,
        BottomLeft = 0x4,
        BottomRight = 0x8,
        AllCorners = TopLeft | TopRight | BottomLeft | BottomRight,
    };
    Q_DECLARE_FLAGS(Corners, Corner)

    /// What a panel lies on: the ground of the main window around its sidebar and content, or the
    /// background inside a tab.
    enum class Ground {
        Window,
        Tab,
    };

    /// Rounds the corners of @p panel.
    ///
    /// @param panel The panel to round; the overlay becomes its child and is deleted with it.
    /// @param corners The corners to round; the others stay square, for a panel that joins
    ///        another one there.
    /// @param ground What the panel lies on; the corners take its colour.
    explicit PanelCorners(QWidget *panel, Corners corners = AllCorners,
                          Ground ground = Ground::Tab);

    /// Follows the panel's size and stays above the panel's other children, also when one of
    /// them is raised.
    bool eventFilter(QObject *watched, QEvent *event) override;

protected:
    /// Fills the corners outside the rounded outline with the colour of the ground.
    void paintEvent(QPaintEvent *event) override;

private:
    Corners m_corners;
    Ground m_ground;
};

} // namespace ui

Q_DECLARE_OPERATORS_FOR_FLAGS(ui::PanelCorners::Corners)
