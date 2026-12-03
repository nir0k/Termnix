// The marks of session states: their colours and shapes.

#include "app/Pane.h"
#include "ui/Palette.h"
#include "ui/Theme.h"

#include <QPainter>
#include <QPixmap>

#include <algorithm>

namespace app {

QPixmap dotPixmap(const QColor &color, int size)
{
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawEllipse(QRectF(1, 1, size - 2, size - 2));
    return pixmap;
}

QColor stateColor(Pane::State state, ui::IconSurface surface)
{
    const ui::Theme &theme = *ui::Theme::current();
    const ui::Roles &r = surface == ui::IconSurface::Sidebar ? theme.sidebarRoles() : theme.roles();
    QColor color = r.outline;
    switch (state) {
    case Pane::State::Connected:
        color = r.success;
        break;
    case Pane::State::Lost:
        color = r.warning;
        break;
    case Pane::State::Failed:
        color = r.error;
        break;
    case Pane::State::Connecting:
    case Pane::State::Waiting:
    case Pane::State::Closed:
        break;
    }
    // Marks lie on the tab strip, on panels and on the highlighted row or pane header.
    for (const QColor &background : {r.background, r.surface, r.primaryContainer}) {
        color = ui::readable(color, r.onSurface, background, ui::MarkContrast);
    }
    return color;
}

void drawState(QPainter &painter, const QRectF &rect, Pane::State state, ui::IconSurface surface)
{
    const QColor color = stateColor(state, surface);
    const qreal line = std::max(1.5, rect.width() * 0.2);
    const QRectF inner = rect.adjusted(line / 2, line / 2, -line / 2, -line / 2);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    switch (state) {
    case Pane::State::Connected:
        painter.drawEllipse(rect);
        break;
    case Pane::State::Lost:
        painter.drawPolygon(
            QPolygonF({{rect.center().x(), rect.top()}, rect.bottomRight(), rect.bottomLeft()}));
        break;
    case Pane::State::Failed:
        painter.setPen(QPen(color, line, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(inner.topLeft(), inner.bottomRight());
        painter.drawLine(inner.topRight(), inner.bottomLeft());
        break;
    case Pane::State::Connecting:
    case Pane::State::Waiting:
        painter.setPen(QPen(color, line));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(inner);
        break;
    case Pane::State::Closed:
        painter.setPen(QPen(color, line, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(inner.left(), rect.center().y()),
                         QPointF(inner.right(), rect.center().y()));
        break;
    }
    painter.restore();
}

} // namespace app
