#include "ui/ThemePicker.h"

#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QGridLayout>
#include <QPainter>
#include <QPainterPath>

#include <array>
#include <utility>

namespace ui {

namespace {

/// Returns the theme of the running application; widgets exist only after it is created.
const Theme &theme()
{
    Q_ASSERT(Theme::current() != nullptr);
    return *Theme::current();
}

/// One palette of the theme picker, painted in the palette's own colours.
class PaletteCard : public QAbstractButton
{
public:
    PaletteCard(PaletteId palette, bool dark, QWidget *parent)
        : QAbstractButton(parent)
        , m_palette(palette)
        , m_dark(dark)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override
    {
        // Header, strip and a sample card with a host, its address and a button row.
        const Theme &t = theme();
        const int title = QFontMetrics(t.font(TextRole::BodySmall)).height();
        const int hint = QFontMetrics(t.font(TextRole::Hint)).height();
        return {t.px(12), t.px(1.5 + 0.5 + 0.6 + 0.4 + 0.4 + 0.4 + 0.75 + 0.4 + 0.75 + 0.3) +
                              title + (3 * hint)};
    }

protected:
    void paintEvent(QPaintEvent * /*event*/) override
    {
        const Theme &t = theme();
        const Roles &current = t.roles();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const qreal radius = t.px(0.75);

        // The card: the selected palette is outlined in the primary colour, as on the web.
        QColor borderColor = current.outlineVariant;
        if (isChecked()) {
            borderColor = current.primary;
        } else if (underMouse()) {
            borderColor = current.outline;
        }
        QPen border(borderColor);
        border.setWidthF(isChecked() || hasFocus() ? 2.0 : 1.0);
        p.setPen(border);
        p.setBrush(current.surface);
        p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), radius, radius);

        const int pad = t.px(0.75);
        const QRect header(pad, pad, width() - (2 * pad), t.px(1.5));
        p.setPen(current.onSurface);
        p.setFont(t.font(TextRole::Label));
        // A palette with both variants is named after the variant the card shows.
        QString name = paletteName(m_palette);
        if (hasLightVariant(m_palette)) {
            name = m_dark ? QCoreApplication::translate("ui::ThemePicker", "%1 Dark").arg(name)
                          : QCoreApplication::translate("ui::ThemePicker", "%1 Light").arg(name);
        }
        p.drawText(header, Qt::AlignVCenter | Qt::AlignLeft, name);
        if (isChecked()) {
            const int size = t.px(1.1);
            ui::icon(QStringLiteral("Check"), IconTone::Primary)
                .paint(&p,
                       QRect(header.right() - size, header.center().y() - (size / 2), size, size));
        }

        const QList<Roles> variants{roles(m_palette, m_dark)};
        const int top = header.bottom() + t.px(0.5);
        const int gap = t.px(0.5);
        const int sampleWidth =
            (width() - (2 * pad) - (gap * static_cast<int>(variants.size() - 1))) /
            static_cast<int>(variants.size());
        int left = pad;
        for (const Roles &r : variants) {
            drawSample(p, QRect(left, top, sampleWidth, height() - top - pad), r);
            left += sampleWidth + gap;
        }
    }

private:
    /// Draws a small page of one variant: a strip of its main colours and a card of a host with
    /// its address, the Connect button and the marks of session states.
    void drawSample(QPainter &p, const QRect &area, const Roles &r) const
    {
        const Theme &t = theme();
        const qreal radius = t.px(0.5);
        p.setPen(r.outlineVariant);
        p.setBrush(r.background);
        p.drawRoundedRect(QRectF(area).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);

        const int pad = t.px(0.4);
        const QRect strip(area.left() + pad, area.top() + pad, area.width() - (2 * pad), t.px(0.6));
        const QList<QColor> colors{r.surface, r.background, r.primary, r.onSurface,
                                   r.success, r.warning,    r.error};
        QPainterPath clip;
        clip.addRoundedRect(QRectF(strip), strip.height() / 2.0, strip.height() / 2.0);
        p.save();
        p.setClipPath(clip);
        const qreal step = strip.width() / static_cast<qreal>(colors.size());
        for (qsizetype i = 0; i < colors.size(); ++i) {
            p.fillRect(QRectF(strip.left() + (step * static_cast<qreal>(i)), strip.top(), step + 1,
                              strip.height()),
                       colors.at(i));
        }
        p.restore();
        p.setPen(r.outlineVariant);
        p.setBrush(Qt::NoBrush);
        p.drawPath(clip);

        const QRect card(area.left() + pad, strip.bottom() + pad, area.width() - (2 * pad),
                         area.bottom() - strip.bottom() - (2 * pad));
        p.setPen(r.outlineVariant);
        p.setBrush(r.surface);
        p.drawRoundedRect(QRectF(card).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);

        const QRect inner = card.adjusted(pad, pad, -pad, -pad);
        // A host: its name with the mark of a running session, its address, the button that
        // connects and the colours of the other states.
        QFont title = t.font(TextRole::BodySmall);
        title.setWeight(QFont::DemiBold);
        p.setFont(title);
        const int line = p.fontMetrics().height();
        const int dot = t.px(0.5);
        const auto mark = [&](int x, int y, const QColor &color) {
            p.setPen(Qt::NoPen);
            p.setBrush(readable(color, r.onSurface, r.surface, MarkContrast));
            p.drawEllipse(QRect(x, y - (dot / 2), dot, dot));
        };
        mark(inner.left(), inner.top() + (line / 2), r.success);
        const int left = inner.left() + dot + t.px(0.4);
        p.setPen(r.onSurface);
        p.drawText(QRect(left, inner.top(), inner.right() - left, line), Qt::AlignLeft,
                   QStringLiteral("web-01"));
        p.setFont(t.font(TextRole::Hint));
        p.setPen(r.onSurfaceVariant);
        p.drawText(QRect(inner.left(), inner.top() + line, inner.width(), line), Qt::AlignLeft,
                   p.fontMetrics().elidedText(QStringLiteral("admin@192.0.2.10 · SSH"),
                                              Qt::ElideRight, inner.width()));

        const QString connect = QCoreApplication::translate("ui::ThemePicker", "Connect");
        const int buttonHeight = p.fontMetrics().height() + t.px(0.3);
        const QRect button(inner.left(), inner.top() + (2 * line) + t.px(0.4),
                           p.fontMetrics().horizontalAdvance(connect) + t.px(1.0), buttonHeight);
        p.setPen(Qt::NoPen);
        p.setBrush(primaryFill(r));
        p.drawRoundedRect(button, t.px(0.3), t.px(0.3));
        p.setPen(r.onPrimary);
        p.drawText(button, Qt::AlignCenter, connect);
        int x = button.right() + t.px(0.6);
        for (const QColor &color : {r.warning, r.error, r.outline}) {
            mark(x, button.center().y(), color);
            x += dot + t.px(0.4);
        }
    }

    PaletteId m_palette;
    bool m_dark;
};

/// Returns the button id of a theme in the picker: the palette and its variant.
int themeId(PaletteId palette, bool dark)
{
    return (static_cast<int>(palette) * 2) + (dark ? 1 : 0);
}

} // namespace

ThemePicker::ThemePicker(QWidget *parent)
    : QWidget(parent)
{
    // Cards side by side, two to a row: the light themes, then the dark ones.
    auto *layout = new QGridLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(theme().px(0.75));
    m_group.setExclusive(true);
    // The order in which the themes are offered.
    static constexpr std::array<std::pair<PaletteId, bool>, 6> Themes{{
        {PaletteId::GitHub, false},
        {PaletteId::Warm, false},
        {PaletteId::GitHub, true},
        {PaletteId::GitHubDimmed, true},
        {PaletteId::Warm, true},
        {PaletteId::Monokai, true},
    }};
    int index = 0;
    for (const auto &[palette, dark] : Themes) {
        auto *card = new PaletteCard(palette, dark, this);
        m_group.addButton(card, themeId(palette, dark));
        layout->addWidget(card, index / 2, index % 2);
        ++index;
    }
    connect(&m_group, &QButtonGroup::idClicked, this,
            [this](int id) { Q_EMIT themeChosen(static_cast<PaletteId>(id / 2), (id % 2) == 1); });
    connect(Theme::current(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

void ThemePicker::setTheme(PaletteId palette, bool dark)
{
    if (QAbstractButton *button = m_group.button(themeId(palette, dark))) {
        button->setChecked(true);
    }
}

} // namespace ui
