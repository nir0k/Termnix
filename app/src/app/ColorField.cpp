#include "app/ColorField.h"

#include "ui/Theme.h"

#include <QColorDialog>
#include <QPainter>

namespace app {

ColorField::ColorField(const QString &title, QWidget *parent)
    : QAbstractButton(parent)
{
    setToolTip(title);
    setAccessibleName(title);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setCursor(Qt::PointingHandCursor);
    connect(this, &QAbstractButton::clicked, this, [this, title] {
        const QColor chosen = QColorDialog::getColor(m_color, this, title);
        if (chosen.isValid()) {
            setColor(chosen);
            Q_EMIT colorChosen(chosen);
        }
    });
}

void ColorField::setColor(const QColor &color)
{
    m_color = color;
    update();
}

QSize ColorField::sizeHint() const
{
    const ui::Theme &theme = *ui::Theme::current();
    return {theme.px(2.6), theme.px(1.9)};
}

void ColorField::paintEvent(QPaintEvent * /*event*/)
{
    const ui::Theme &theme = *ui::Theme::current();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setOpacity(isEnabled() ? 1.0 : 0.4);
    p.setPen(
        QPen(hasFocus() ? theme.roles().primary : theme.roles().outline, hasFocus() ? 2.0 : 1.0));
    p.setBrush(m_color);
    p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), theme.px(0.4), theme.px(0.4));
}

} // namespace app
