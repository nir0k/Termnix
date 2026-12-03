#include "ui/Popups.h"

#include "core/TagColors.h"
#include "ui/Icons.h"
#include "ui/TagColor.h"
#include "ui/Theme.h"

#include <QColorDialog>
#include <QCoreApplication>
#include <QEvent>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QToolButton>
#include <QVBoxLayout>

#include <array>
#include <span>

namespace ui {

void showNear(QWidget *popup, QWidget *anchor)
{
    popup->adjustSize();
    // The popup opens below its button, or above it when it would leave the window, as from
    // the formatting toolbar at the bottom of the editor.
    const QWidget *window = anchor->window();
    const int windowBottom = window->mapToGlobal(QPoint(0, window->height())).y();
    QPoint position = anchor->mapToGlobal(QPoint(0, anchor->height()));
    if (position.y() + popup->height() > windowBottom) {
        position.setY(anchor->mapToGlobal(QPoint()).y() - popup->height());
    }
    showOnScreen(popup, position);
}

void showOnScreen(QWidget *popup, QPoint position)
{
    if (const QScreen *screen = QGuiApplication::screenAt(position)) {
        const QRect area = screen->availableGeometry();
        position.setX(std::min(position.x(), area.right() - popup->width()));
        position.setY(std::min(position.y(), area.bottom() - popup->height()));
    }
    popup->move(position);
    popup->show();
}

namespace {

/// Messages stay this long unless replaced or acted on.
constexpr int ToastMs = 5000;

/// Colour tiles per row, as many as the largest group has.
constexpr int ColorColumns = 10;

/// The tag colours by group, a row each, so that similar ones lie side by side: greys (after
/// Default), red to brown, greens, and blue to pink.
const std::array<QList<TagColor>, 4> &colorGroups()
{
    using enum TagColor;
    static const std::array<QList<TagColor>, 4> Groups{{
        {Gray, Slate, Graphite},
        {Red, Rose, Coral, Maroon, Orange, Amber, Gold, Yellow, Beige, Brown},
        {Lime, Olive, Green, Emerald, Mint, Teal, Cyan},
        {Sky, Blue, Navy, Indigo, Violet, Lavender, Purple, Fuchsia, Pink},
    }};
    return Groups;
}

/// Draws a colour tile as what the colour does: a letter in it, a letter on it, or the colour.
QIcon colorTile(const std::optional<QColor> &color, ColorGrid::Style style, int size)
{
    const Theme &theme = *Theme::current();
    const Roles &r = theme.roles();
    QPixmap pixmap(size * 2, size * 2);
    pixmap.setDevicePixelRatio(2.0);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF tile(1, 1, size - 2, size - 2);
    const qreal radius = theme.px(0.3);
    QColor fill = r.surface;
    QColor letter = r.onSurface;
    if (color && style == ColorGrid::Style::Swatch) {
        fill = tagTextColor(*color, r);
    } else if (color && style == ColorGrid::Style::Highlight) {
        fill = tagHighlightColor(*color, r);
    } else if (color) {
        letter = tagTextColor(*color, r);
    }
    painter.setPen(QPen(color && style == ColorGrid::Style::Swatch ? fill : r.outline, 1.0));
    painter.setBrush(fill);
    painter.drawRoundedRect(tile, radius, radius);
    if (style != ColorGrid::Style::Swatch) {
        QFont font = theme.font(TextRole::Label);
        font.setWeight(QFont::Bold);
        font.setPixelSize(std::max(1, size / 2));
        painter.setFont(font);
        painter.setPen(letter);
        painter.drawText(tile, Qt::AlignCenter, QStringLiteral("A"));
    }
    return {pixmap};
}

QToolButton *pickerButton(QWidget *parent, const QIcon &icon, const QString &tip, bool checked)
{
    auto *button = new QToolButton(parent);
    button->setIcon(icon);
    button->setToolTip(tip);
    button->setAccessibleName(tip);
    button->setCheckable(true);
    button->setChecked(checked);
    button->setAutoRaise(true);
    return button;
}
} // namespace

Toast::Toast(QWidget *host)
    : QFrame(host)
    , m_text(new QLabel(this))
    , m_action(new QPushButton(this))
{
    setProperty("toast", true);
    setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QHBoxLayout(this);
    const Theme &theme = *Theme::current();
    layout->setContentsMargins(theme.px(1.0), theme.px(0.5), theme.px(0.5), theme.px(0.5));
    layout->setSpacing(theme.px(1.0));
    layout->addWidget(m_text, 1);
    layout->addWidget(m_action);
    m_action->setFlat(true);
    m_hide.setSingleShot(true);
    m_hide.setInterval(ToastMs);
    connect(&m_hide, &QTimer::timeout, this, &QWidget::hide);
    connect(m_action, &QPushButton::clicked, this, [this] {
        hide();
        if (m_onAction) {
            const auto action = std::exchange(m_onAction, {});
            action();
        }
    });
    host->installEventFilter(this);
    hide();
}

void Toast::showMessage(const QString &text, const QString &action, std::function<void()> onAction)
{
    m_text->setText(text);
    m_action->setText(action);
    m_action->setVisible(!action.isEmpty());
    m_onAction = std::move(onAction);
    adjustSize();
    place();
    show();
    raise();
    m_hide.start();
}

bool Toast::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parent() && event->type() == QEvent::Resize && isVisible()) {
        place();
    }
    return QFrame::eventFilter(watched, event);
}

void Toast::place()
{
    const auto *host = parentWidget();
    const int margin = Theme::current()->px(1.5);
    const int width = std::min(sizeHint().width(), host->width() - (2 * margin));
    resize(width, sizeHint().height());
    move((host->width() - width) / 2, host->height() - height() - margin);
}

ColorGrid::ColorGrid(Style style, QWidget *parent)
    : QWidget(parent)
    , m_style(style)
    , m_grid(new QGridLayout(this))
{
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setSpacing(Theme::current()->px(0.2));
    connect(Theme::current(), &Theme::changed, this, &ColorGrid::rebuild);
    rebuild();
}

void ColorGrid::setCurrent(const QString &key)
{
    m_current = key;
    rebuild();
}

void ColorGrid::rebuild()
{
    while (const QLayoutItem *item = m_grid->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const int size = Theme::current()->px(2.0);
    const auto add = [&](const std::optional<TagColor> &color, int row, int column) {
        const QString key = color ? tagColorKey(*color) : QString();
        const QString name =
            color ? tagColorName(*color) : QCoreApplication::translate("ui::ColorGrid", "Default");
        const auto value = color ? std::optional(tagColorValue(*color)) : std::nullopt;
        auto *button = pickerButton(this, colorTile(value, m_style, size), name, key == m_current);
        button->setProperty("tile", true);
        button->setIconSize(QSize(size, size));
        connect(button, &QToolButton::clicked, this, [this, key] { Q_EMIT chosen(key); });
        m_grid->addWidget(button, row, column);
    };
    add(std::nullopt, 0, 0);
    int row = 0;
    for (const QList<TagColor> &group : colorGroups()) {
        int column = row == 0 ? 1 : 0;
        for (const TagColor color : group) {
            add(color, row, column++);
        }
        ++row;
    }

    // Below the tiles, a custom colour from the colour dialog; while one is current, the button
    // shows it and is marked.
    const auto custom = core::customColorValue(m_current);
    const QString name = QCoreApplication::translate("ui::ColorGrid", "Custom colour…");
    auto *button = pickerButton(this,
                                custom ? colorTile(QColor::fromRgb(*custom), m_style, size)
                                       : icon(QStringLiteral("Palette")),
                                name, custom.has_value());
    button->setText(name);
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setIconSize(QSize(size, size));
    connect(button, &QToolButton::clicked, this, [this] {
        // The popup holding the grid closes first; the dialog belongs to the window under it.
        QWidget *popup = window();
        QWidget *host = popup->parentWidget() != nullptr ? popup->parentWidget()->window() : popup;
        popup->hide();
        auto *dialog = new QColorDialog(colorFromKey(m_current).value_or(QColor(Qt::white)), host);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(dialog, &QColorDialog::colorSelected, this,
                [this](const QColor &color) { Q_EMIT chosen(color.name()); });
        dialog->open();
    });
    m_grid->addWidget(button, row, 0, 1, ColorColumns, Qt::AlignLeft);
}

ColorPopup::ColorPopup(ColorGrid::Style style, QWidget *parent)
    : QFrame(parent, Qt::Popup)
    , m_grid(new ColorGrid(style, this))
{
    setProperty("popup", true);
    setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(this);
    const int pad = Theme::current()->px(0.6);
    layout->setContentsMargins(pad, pad, pad, pad);
    layout->addWidget(m_grid);
    connect(m_grid, &ColorGrid::chosen, this, [this](const QString &key) {
        hide();
        Q_EMIT chosen(key);
    });
}

void ColorPopup::open(QWidget *anchor, const QString &current)
{
    m_grid->setCurrent(current);
    showNear(this, anchor);
}

} // namespace ui
