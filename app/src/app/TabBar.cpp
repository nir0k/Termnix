#include "app/TabBar.h"

#include "app/Pane.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// The widest a tab grows, in rem.
constexpr double MaxTabRem = 14;
/// The narrowest a tab with a long title gets, in rem.
constexpr double MinTabRem = 10;
/// The room above a tab's rounded top, in rem.
constexpr double TopRem = 0.3;
/// The width of the flare at each bottom corner of the current tab, inside the tab, in rem.
constexpr double FlareRem = 0.45;
/// The room between the flare and a tab's content, in rem.
constexpr double PadRem = 0.6;

} // namespace

TabBar::TabBar(QWidget *parent)
    : QTabBar(parent)
{
    // Tabs get the design system's close button in tabInserted instead of the style's.
    setTabsClosable(false);
    setMovable(true);
    setDocumentMode(true);
    setExpanding(false);
    setUsesScrollButtons(true);
    setElideMode(Qt::ElideRight);
    setDrawBase(false);
    setMouseTracking(true);
    connect(ui::Theme::current(), &ui::Theme::changed, this, [this] {
        for (int i = 0; i < count(); ++i) {
            if (auto *close = qobject_cast<QToolButton *>(tabButton(i, QTabBar::RightSide))) {
                close->setIcon(ui::icon(u"Close"_s));
            }
        }
        update();
    });
}

QVariant TabBar::extra(int index, const char *key) const
{
    return tabData(index).toMap().value(QLatin1StringView(key));
}

void TabBar::setExtra(int index, const char *key, const QVariant &value)
{
    QVariantMap map = tabData(index).toMap();
    map.insert(QLatin1StringView(key), value);
    setTabData(index, map);
    update();
}

void TabBar::setPreview(int index, bool preview)
{
    setExtra(index, "preview", preview);
}

bool TabBar::isPreview(int index) const
{
    return extra(index, "preview").toBool();
}

void TabBar::setState(int index, int state)
{
    setExtra(index, "state", state);
}

void TabBar::setAttention(int index, bool attention)
{
    setExtra(index, "attention", attention);
}

QSize TabBar::tabSizeHint(int index) const
{
    const ui::Theme &t = *ui::Theme::current();
    QFont const font = t.font(ui::TextRole::BodySmall);
    const int text = QFontMetrics(font).horizontalAdvance(tabText(index));
    const bool dot = extra(index, "state").isValid() && extra(index, "state").toInt() >= 0;
    const int width =
        (2 * t.px(FlareRem)) + t.px(PadRem) + (dot ? t.px(0.85) : 0) + t.px(1.4) + text + t.px(2.0);
    return {std::min(width, t.px(MaxTabRem)), t.px(2.5)};
}

QSize TabBar::minimumTabSizeHint(int index) const
{
    const ui::Theme &t = *ui::Theme::current();
    return {std::min(tabSizeHint(index).width(), t.px(MinTabRem)), t.px(2.5)};
}

QPainterPath TabBar::currentShape(const QRect &rect) const
{
    // Rounded at the top, it flares out at the bottom into the content below, as browser tabs do.
    // The flares stay inside the tab, so that nothing is cut off at the bar's ends.
    const ui::Theme &t = *ui::Theme::current();
    const qreal flare = t.px(FlareRem);
    const qreal top = rect.top() + t.px(TopRem);
    const qreal bottom = height();
    const qreal outerLeft = rect.left();
    const qreal outerRight = rect.right() + 1;
    const qreal left = outerLeft + flare;
    const qreal right = outerRight - flare;
    const qreal radius = t.px(0.6);
    QPainterPath path;
    path.moveTo(outerLeft, bottom);
    path.quadTo(left, bottom, left, bottom - flare);
    path.lineTo(left, top + radius);
    path.quadTo(left, top, left + radius, top);
    path.lineTo(right - radius, top);
    path.quadTo(right, top, right, top + radius);
    path.lineTo(right, bottom - flare);
    path.quadTo(right, bottom, outerRight, bottom);
    return path;
}

QPainterPath TabBar::plateShape(int index) const
{
    // Next to the current tab the plate reaches halfway under its flare, so that the gap between
    // the two is half the flare; the current tab is drawn over the overlap.
    const ui::Theme &t = *ui::Theme::current();
    const QRect rect = tabRect(index);
    const qreal reach = t.px(FlareRem) / 2.0;
    const qreal top = rect.top() + t.px(TopRem);
    const qreal bottom = height();
    const qreal left = rect.left() - (index == currentIndex() + 1 ? reach : 0);
    const qreal right =
        rect.right() + (index == currentIndex() - 1 ? reach : 0); // the last column is the seam
    const qreal radius = t.px(0.6);
    QPainterPath path;
    path.moveTo(left, bottom);
    path.lineTo(left, top + radius);
    path.quadTo(left, top, left + radius, top);
    path.lineTo(right - radius, top);
    path.quadTo(right, top, right, top + radius);
    path.lineTo(right, bottom);
    path.closeSubpath();
    return path;
}

int TabBar::contentCentre(const QRect &rect) const
{
    return rect.center().y() + (ui::Theme::current()->px(TopRem) / 2);
}

void TabBar::paintEvent(QPaintEvent * /*event*/)
{
    const ui::Theme &t = *ui::Theme::current();
    const ui::Roles &r = t.roles();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const int current = currentIndex();
    // The other tabs take the strip's colour; only the one under the pointer shows its plate.
    if (m_hovered >= 0 && m_hovered != current && tabRect(m_hovered).isValid()) {
        p.setPen(Qt::NoPen);
        p.setBrush(ui::mix(r.onSurface, 0.12F, r.background));
        p.drawPath(plateShape(m_hovered));
    }
    if (current >= 0 && tabRect(current).isValid()) {
        QPainterPath shape = currentShape(tabRect(current));
        shape.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(r.surface);
        p.drawPath(shape);
    }

    for (int i = 0; i < count(); ++i) {
        const QRect rect = tabRect(i);
        if (!rect.isValid()) {
            continue;
        }
        int x = rect.left() + t.px(FlareRem) + t.px(PadRem);
        const int cy = contentCentre(rect);
        const QVariant state = extra(i, "state");
        if (state.isValid() && state.toInt() >= 0) {
            const int size = t.px(0.5);
            drawState(p, QRect(x, cy - (size / 2), size, size),
                      static_cast<Pane::State>(state.toInt()));
            x += size + t.px(0.35);
        }
        const int iconSize = t.px(1.0);
        tabIcon(i).paint(&p, QRect(x, cy - (iconSize / 2), iconSize, iconSize));
        x += iconSize + t.px(0.4);
        QFont font = t.font(ui::TextRole::BodySmall);
        font.setItalic(isPreview(i));
        font.setWeight(extra(i, "attention").toBool() ? QFont::Bold : QFont::Normal);
        p.setFont(font);
        p.setPen(i == current ? r.onSurface : r.onSurfaceVariant);
        const int right = rect.right() - t.px(FlareRem) - t.px(1.6);
        const int textTop = rect.top() + t.px(TopRem);
        p.drawText(QRect(x, textTop, right - x, rect.bottom() + 1 - textTop),
                   Qt::AlignVCenter | Qt::AlignLeft,
                   p.fontMetrics().elidedText(tabText(i), Qt::ElideRight, right - x));
    }
}

void TabBar::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_pressed = tabAt(event->position().toPoint());
        m_pressedAt = event->position();
        m_beforePress = currentIndex();
    }
    QTabBar::mousePressEvent(event);
}

void TabBar::mouseMoveEvent(QMouseEvent *event)
{
    setHovered(tabAt(event->position().toPoint()));
    // A tab pulled well below the bar leaves it: the bar's own move ends where it began, and
    // the window drags the tab's session instead.
    const int below = ui::Theme::current()->px(1.5);
    if (m_pressed >= 0 && (event->buttons() & Qt::LeftButton) &&
        event->position().y() > height() + below) {
        m_pressed = -1;
        QMouseEvent release(QEvent::MouseButtonRelease, m_pressedAt, event->globalPosition(),
                            Qt::LeftButton, Qt::NoButton, event->modifiers());
        QTabBar::mouseReleaseEvent(&release);
        // The pressed tab became current; the bar may have moved it on the way.
        const int index = currentIndex();
        Q_EMIT tabDragRequested(index, m_beforePress == index ? -1 : m_beforePress);
        return;
    }
    QTabBar::mouseMoveEvent(event);
}

void TabBar::leaveEvent(QEvent *event)
{
    setHovered(-1);
    QTabBar::leaveEvent(event);
}

void TabBar::setHovered(int index)
{
    if (index != m_hovered) {
        m_hovered = index;
        update();
    }
}

void TabBar::tabLayoutChange()
{
    QTabBar::tabLayoutChange();
    for (int i = 0; i < count(); ++i) {
        placeButton(i);
    }
}

void TabBar::placeButton(int index)
{
    // The close button sits inside the tab's shape, clear of its flare and below its top margin.
    QWidget *close = tabButton(index, QTabBar::RightSide);
    if (!close) {
        return;
    }
    const QRect rect = tabRect(index);
    const ui::Theme &t = *ui::Theme::current();
    const QPoint wanted(rect.right() + 1 - t.px(FlareRem) - t.px(0.35) - close->width(),
                        contentCentre(rect) - (close->height() / 2));
    if (close->pos() != wanted) {
        close->move(wanted);
    }
}

bool TabBar::eventFilter(QObject *watched, QEvent *event)
{
    // QTabBar puts the buttons back in its own place when the current tab changes or a tab
    // moves; they go to theirs again.
    if (event->type() == QEvent::Move) {
        for (int i = 0; i < count(); ++i) {
            if (tabButton(i, QTabBar::RightSide) == watched) {
                placeButton(i);
                break;
            }
        }
    }
    return QTabBar::eventFilter(watched, event);
}

void TabBar::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_pressed = -1;
    }
    // The middle button closes a tab, as in browsers.
    if (event->button() == Qt::MiddleButton) {
        const int index = tabAt(event->position().toPoint());
        if (index >= 0) {
            Q_EMIT tabCloseRequested(index);
            return;
        }
    }
    QTabBar::mouseReleaseEvent(event);
}

void TabBar::tabInserted(int index)
{
    QTabBar::tabInserted(index);
    const ui::Theme &t = *ui::Theme::current();
    auto *close = new QToolButton(this);
    close->setProperty("tabClose", true);
    close->setIcon(ui::icon(u"Close"_s));
    close->setIconSize(QSize(t.px(0.85), t.px(0.85)));
    close->setToolTip(tr("Close tab"));
    close->setFocusPolicy(Qt::NoFocus);
    close->installEventFilter(this);
    connect(close, &QToolButton::clicked, this, [this, close] {
        for (int i = 0; i < count(); ++i) {
            if (tabButton(i, QTabBar::RightSide) == close) {
                Q_EMIT tabCloseRequested(i);
                return;
            }
        }
    });
    setTabButton(index, QTabBar::RightSide, close);
}

QSize TabBar::minimumSizeHint() const
{
    const QSize standard = QTabBar::minimumSizeHint();
    return {std::min(standard.width(), sizeHint().width()), standard.height()};
}

} // namespace app
