#include "ui/PanelCorners.h"

#include "ui/Theme.h"

#include <QChildEvent>
#include <QPainter>
#include <QPainterPath>

namespace ui {

namespace {

/// The radius of a panel's corners, in rem.
constexpr double RadiusRem = 0.6;

} // namespace

PanelCorners::PanelCorners(QWidget *panel, Corners corners, Ground ground)
    : QWidget(panel)
    , m_corners(corners)
    , m_ground(ground)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    setGeometry(panel->rect());
    panel->installEventFilter(this);
    for (QWidget *child : panel->findChildren<QWidget *>(Qt::FindDirectChildrenOnly)) {
        if (child != this) {
            child->installEventFilter(this);
        }
    }
    connect(Theme::current(), &Theme::changed, this, qOverload<>(&QWidget::update));
    raise();
}

bool PanelCorners::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentWidget()) {
        if (event->type() == QEvent::Resize) {
            setGeometry(parentWidget()->rect());
        } else if (event->type() == QEvent::ChildAdded) {
            // A stacked widget raises the page it shows, so every child is watched for that.
            QObject *child = static_cast<QChildEvent *>(event)->child();
            if (child != this && child->isWidgetType()) {
                child->installEventFilter(this);
            }
            raise();
        }
    } else if (event->type() == QEvent::ZOrderChange &&
               parentWidget()->children().constLast() != this) {
        raise();
    }
    return QWidget::eventFilter(watched, event);
}

void PanelCorners::paintEvent(QPaintEvent * /*event*/)
{
    const Theme &theme = *Theme::current();
    const auto radius = [this, &theme](Corner corner) {
        return m_corners.testFlag(corner) ? static_cast<qreal>(theme.px(RadiusRem)) : 0.0;
    };
    const qreal tl = radius(TopLeft);
    const qreal tr = radius(TopRight);
    const qreal bl = radius(BottomLeft);
    const qreal br = radius(BottomRight);
    const QRectF r(rect());
    // The outline runs clockwise from the top left; a square corner has an arc of no size.
    QPainterPath inside;
    inside.moveTo(r.left() + tl, r.top());
    inside.lineTo(r.right() - tr, r.top());
    inside.arcTo(QRectF(r.right() - (2 * tr), r.top(), 2 * tr, 2 * tr), 90, -90);
    inside.lineTo(r.right(), r.bottom() - br);
    inside.arcTo(QRectF(r.right() - (2 * br), r.bottom() - (2 * br), 2 * br, 2 * br), 0, -90);
    inside.lineTo(r.left() + bl, r.bottom());
    inside.arcTo(QRectF(r.left(), r.bottom() - (2 * bl), 2 * bl, 2 * bl), 270, -90);
    inside.lineTo(r.left(), r.top() + tl);
    inside.arcTo(QRectF(r.left(), r.top(), 2 * tl, 2 * tl), 180, -90);
    inside.closeSubpath();
    QPainterPath corners;
    corners.addRect(r);
    corners -= inside;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillPath(corners,
               m_ground == Ground::Window ? windowGround(theme.roles()) : theme.roles().background);
}

} // namespace ui
