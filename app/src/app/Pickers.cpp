#include "app/Pickers.h"

#include "ui/Icons.h"
#include "ui/Popups.h"
#include "ui/TagColor.h"
#include "ui/Theme.h"

#include <QCoreApplication>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// The icons offered for hosts and collections. Their names are English in every language.
constexpr std::array ItemIcons{
    ItemIcon{"Server", "Server"},
    ItemIcon{"VirtualMachine", "Virtual machine"},
    ItemIcon{"Desktop", "Computer"},
    ItemIcon{"Terminal", "Console"},
    ItemIcon{"Folder", "Folder"},
    ItemIcon{"Linux", "Linux"},
    ItemIcon{"Windows", "Windows"},
    ItemIcon{"Docker", "Docker"},
    ItemIcon{"Kubernetes", "Kubernetes"},
    ItemIcon{"RaspberryPi", "Raspberry Pi"},
    ItemIcon{"Database", "Database"},
    ItemIcon{"Web", "Web"},
    ItemIcon{"Mail", "Mail"},
    ItemIcon{"Cloud", "Cloud"},
    ItemIcon{"Globe", "Globe"},
    ItemIcon{"Nas", "NAS"},
    ItemIcon{"HardDrive", "Hard drive"},
    ItemIcon{"Printer", "Printer"},
    ItemIcon{"Camera", "Camera"},
    ItemIcon{"Cpu", "CPU"},
    ItemIcon{"Router", "Router"},
    ItemIcon{"Switch", "Switch"},
    ItemIcon{"Wifi", "Wi-Fi"},
    ItemIcon{"Vpn", "VPN"},
    ItemIcon{"Firewall", "Firewall"},
    ItemIcon{"Shield", "Shield"},
    ItemIcon{"Tools", "Tools"},
    ItemIcon{"Rocket", "Rocket"},
};

/// Returns the name shown for a colour key: the tag colour's name or "Custom #rrggbb".
QString colourName(const QString &key)
{
    for (const ui::TagColor color : ui::allTagColors()) {
        if (ui::tagColorKey(color) == key) {
            return ui::tagColorName(color);
        }
    }
    return QCoreApplication::translate("app::ColourButton", "Custom %1").arg(key);
}

/// The icon popup lays the icons out seven to a row.
constexpr int IconColumns = 4;

/// Returns the glyph an item icon is drawn with. Items saved before VPN had a glyph of its own
/// keep the name of the shield it had, `Security`.
QString currentGlyph(const QString &glyph)
{
    return glyph == u"Security" ? u"Vpn"_s : glyph;
}

} // namespace

QString itemIconLabel(const QString &stored)
{
    QString glyph = currentGlyph(stored);
    for (const ItemIcon &icon : ItemIcons) {
        if (glyph == QLatin1StringView(icon.glyph)) {
            return QString::fromLatin1(icon.label);
        }
    }
    return glyph;
}

QIcon itemIcon(const QString &stored, const QString &colour, bool sidebar)
{
    const QString glyph = currentGlyph(stored);
    const auto surface = sidebar ? ui::IconSurface::Sidebar : ui::IconSurface::Content;
    if (const auto color = ui::colorFromKey(colour)) {
        return ui::icon(glyph, *color, surface);
    }
    return ui::icon(glyph, ui::IconTone::Idle, surface);
}

ColourButton::ColourButton(QString defaultLabel, QWidget *parent)
    : QPushButton(parent)
    , m_defaultLabel(std::move(defaultLabel))
    , m_popup(new ui::ColorPopup(ui::ColorGrid::Style::Swatch, this))
{
    connect(this, &QPushButton::clicked, this, [this] { m_popup->open(this, m_colour); });
    connect(m_popup, &ui::ColorPopup::chosen, this, [this](const QString &key) {
        setColour(key);
        Q_EMIT colourChanged(key);
    });
    connect(ui::Theme::current(), &ui::Theme::changed, this, &ColourButton::refresh);
    refresh();
}

void ColourButton::setColour(const QString &colour)
{
    m_colour = colour;
    refresh();
}

void ColourButton::refresh()
{
    const int size = ui::Theme::current()->px(1.0);
    QPixmap swatch(size * 2, size * 2);
    swatch.fill(Qt::transparent);
    QPainter p(&swatch);
    p.setRenderHint(QPainter::Antialiasing);
    const ui::Roles &roles = ui::Theme::current()->roles();
    if (const auto color = ui::colorFromKey(m_colour)) {
        p.setPen(Qt::NoPen);
        p.setBrush(ui::tagTextColor(*color, roles));
    } else {
        p.setPen(QPen(roles.onSurfaceVariant, 2));
        p.setBrush(Qt::NoBrush);
    }
    p.drawEllipse(QRectF(3, 3, (size * 2) - 6, (size * 2) - 6));
    p.end();
    setIcon(QIcon(swatch));
    setText(m_colour.isEmpty() ? m_defaultLabel : colourName(m_colour));
}

IconButton::IconButton(QWidget *parent)
    : QPushButton(parent)
{
    connect(this, &QPushButton::clicked, this, &IconButton::openPopup);
    connect(ui::Theme::current(), &ui::Theme::changed, this, &IconButton::refresh);
    refresh();
}

void IconButton::setGlyph(const QString &glyph)
{
    m_glyph = currentGlyph(glyph);
    refresh();
}

void IconButton::setColour(const QString &colour)
{
    m_colour = colour;
    refresh();
}

void IconButton::refresh()
{
    setIcon(itemIcon(m_glyph, m_colour));
    setText(itemIconLabel(m_glyph));
}

void IconButton::openPopup()
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *popup = new QFrame(this, Qt::Popup);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setProperty("popup", true);
    popup->setProperty("itemTile", true);
    auto *column = new QVBoxLayout(popup);
    const int pad = theme.px(0.5);
    column->setContentsMargins(pad, pad, pad, pad);
    column->setSpacing(pad);
    auto *search = new QLineEdit(popup);
    search->setProperty("search", true);
    search->setPlaceholderText(tr("Search icons"));
    search->setClearButtonEnabled(true);
    column->addWidget(search);
    auto *grid = new QGridLayout;
    grid->setSpacing(theme.px(0.25));
    column->addLayout(grid);
    auto *none = new QLabel(tr("Nothing found"), popup);
    ui::setTextRole(none, ui::TextRole::Hint);
    none->setVisible(false);
    column->addWidget(none);
    column->addStretch();
    QList<QToolButton *> tiles;
    for (const ItemIcon &item : ItemIcons) {
        const QString glyph = QString::fromLatin1(item.glyph);
        auto *button = new QToolButton(popup);
        button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        button->setIcon(itemIcon(glyph, m_colour));
        button->setIconSize(QSize(theme.px(1.4), theme.px(1.4)));
        button->setText(QString::fromLatin1(item.label));
        button->setCheckable(true);
        button->setChecked(glyph == m_glyph);
        connect(button, &QToolButton::clicked, this, [this, glyph, popup] {
            setGlyph(glyph);
            Q_EMIT glyphChanged(glyph);
            popup->close();
        });
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        const auto index = static_cast<int>(tiles.size());
        grid->addWidget(button, index / IconColumns, index % IconColumns);
        grid->setColumnStretch(index % IconColumns, 1);
        tiles.append(button);
    }
    // Every column is as wide as the longest name, so that no name is cut.
    int widest = 0;
    for (const QToolButton *tile : std::as_const(tiles)) {
        tile->ensurePolished();
        widest = std::max(widest, tile->sizeHint().width());
    }
    for (int i = 0; i < IconColumns; ++i) {
        grid->setColumnMinimumWidth(i, widest);
    }
    // The popup keeps its size while the search leaves fewer tiles in it. adjustSize() would cut it
    // to a part of a small screen.
    popup->ensurePolished();
    popup->setFixedSize(popup->sizeHint());
    connect(search, &QLineEdit::textChanged, popup, [grid, none, tiles](const QString &text) {
        int shown = 0;
        for (QToolButton *tile : tiles) {
            const bool fits = tile->text().contains(text.trimmed(), Qt::CaseInsensitive);
            tile->setVisible(fits);
            grid->removeWidget(tile);
            if (fits) {
                grid->addWidget(tile, shown / IconColumns, shown % IconColumns);
                ++shown;
            }
        }
        none->setVisible(shown == 0);
    });
    // Enter takes the first icon found.
    connect(search, &QLineEdit::returnPressed, popup, [search, tiles] {
        const auto first = std::ranges::find_if(
            tiles, [](const QToolButton *tile) { return tile->isVisibleTo(tile->parentWidget()); });
        if (!search->text().trimmed().isEmpty() && first != tiles.end()) {
            (*first)->click();
        }
    });
    ui::showNear(popup, this);
    search->setFocus();
}

} // namespace app
