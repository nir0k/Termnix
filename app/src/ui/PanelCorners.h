#pragma once

#include <QWidget>

namespace ui {

/// Rounds the corners of a panel that lies on the window's background, as the main window's
/// sidebar and content do.
///
/// The panel's children paint their own backgrounds over its corners, so a style sheet radius
/// would not show. This overlay lies over them instead and fills each corner outside the arc with
/// the window's background. It lets the mouse through, follows the panel's size and stays above
/// children added later.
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

    /// Rounds the corners of @p panel.
    ///
    /// @param panel The panel to round; the overlay becomes its child and is deleted with it.
    /// @param corners The corners to round; the others stay square, for a panel that joins
    ///        another one there.
    explicit PanelCorners(QWidget *panel, Corners corners = AllCorners);

    /// Follows the panel's size and stays above the panel's other children, also when one of
    /// them is raised.
    bool eventFilter(QObject *watched, QEvent *event) override;

protected:
    /// Fills the corners outside the rounded outline with the window's background.
    void paintEvent(QPaintEvent *event) override;

private:
    Corners m_corners;
};

} // namespace ui

Q_DECLARE_OPERATORS_FOR_FLAGS(ui::PanelCorners::Corners)
