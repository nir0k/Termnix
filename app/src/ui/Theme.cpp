#include "ui/Theme.h"

#include "ui/StyleSheet.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QFontInfo>
#include <QPalette>
#include <QProxyStyle>
#include <QStyle>
#include <QStyleFactory>
#include <QWidget>

#include <array>
#include <cmath>

namespace ui {

namespace {

Theme *currentTheme = nullptr;

/// Fusion with a full pointer target for the toolbar overflow button, which Fusion
/// draws only 12 pixels wide.
class Style : public QProxyStyle
{
public:
    Style()
        : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion")))
    {}

    int pixelMetric(PixelMetric metric, const QStyleOption *option,
                    const QWidget *widget) const override
    {
        if (metric == PM_ToolBarExtensionExtent && currentTheme != nullptr) {
            return currentTheme->px(2.25);
        }
        return QProxyStyle::pixelMetric(metric, option, widget);
    }
};

/// Maps the colour roles to a QPalette for widgets and painting that the style sheet does not
/// reach (text selection, links, placeholders, disabled text).
QPalette paletteFor(const Roles &r)
{
    QPalette p;
    const QColor disabled = mix(r.onSurface, 0.38F, r.surface);
    p.setColor(QPalette::Window, r.surface);
    p.setColor(QPalette::WindowText, r.onSurface);
    p.setColor(QPalette::Base, r.surface);
    p.setColor(QPalette::AlternateBase, r.background);
    p.setColor(QPalette::Text, r.onSurface);
    p.setColor(QPalette::Button, r.surface);
    p.setColor(QPalette::ButtonText, r.onSurface);
    p.setColor(QPalette::BrightText, r.error);
    p.setColor(QPalette::Highlight, r.primaryContainer);
    p.setColor(QPalette::HighlightedText, r.onPrimaryContainer);
    p.setColor(QPalette::Link, r.primary);
    p.setColor(QPalette::LinkVisited, r.primary);
    p.setColor(QPalette::PlaceholderText, mix(r.onSurface, 0.6F, r.surface));
    p.setColor(QPalette::ToolTipBase, r.onSurface);
    p.setColor(QPalette::ToolTipText, r.surface);
    p.setColor(QPalette::Accent, r.primary);
    p.setColor(QPalette::Light, r.surface);
    p.setColor(QPalette::Midlight, r.outlineVariant);
    p.setColor(QPalette::Mid, r.outline);
    p.setColor(QPalette::Dark, r.outline);
    p.setColor(QPalette::Shadow, r.outline);
    for (const QPalette::ColorRole role :
         {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        p.setColor(QPalette::Disabled, role, disabled);
    }
    return p;
}

/// Returns the roles of the main window's sidebar: the palette's dark variant, with the card
/// colour as its background, so that the sidebar is a panel on the window's background in the
/// dark variant too.
Roles sidebarRolesFor(PaletteId palette)
{
    Roles r = ui::roles(palette, true);
    r.background = r.surface;
    return r;
}

} // namespace

QString themeKey(PaletteId palette, bool dark)
{
    return paletteKey(palette) + (dark ? QStringLiteral("-dark") : QStringLiteral("-light"));
}

std::optional<std::pair<PaletteId, bool>> themeFromKey(const QString &key)
{
    for (const PaletteId palette : allPalettes()) {
        for (const bool dark : {false, true}) {
            if (themeKey(palette, dark) == key && (dark || hasLightVariant(palette))) {
                return std::pair{palette, dark};
            }
        }
    }
    return std::nullopt;
}

Theme::Theme(QObject *parent)
    : QObject(parent)
    , m_roles(ui::roles(m_palette, false))
    , m_sidebarRoles(sidebarRolesFor(m_palette))
{
    Q_ASSERT_X(currentTheme == nullptr, "Theme", "only one theme may exist");
    currentTheme = this;
}

Theme::~Theme()
{
    if (currentTheme == this) {
        currentTheme = nullptr;
    }
}

Theme *Theme::current()
{
    return currentTheme;
}

void Theme::setTheme(PaletteId palette, bool dark)
{
    dark = dark || !hasLightVariant(palette);
    if (m_palette != palette || m_dark != dark) {
        m_palette = palette;
        m_dark = dark;
        apply();
    }
}

void Theme::setAdjustments(const QColor &accent, bool highContrast)
{
    if (m_accent != accent || m_highContrast != highContrast) {
        m_accent = accent;
        m_highContrast = highContrast;
        apply();
    }
}

Roles Theme::adjusted(Roles roles) const
{
    roles = withAccent(std::move(roles), m_accent);
    return m_highContrast ? withHighContrast(std::move(roles)) : roles;
}

int Theme::rem() const
{
    return QFontInfo(QApplication::font()).pixelSize();
}

int Theme::px(double rems) const
{
    return static_cast<int>(std::lround(rem() * rems));
}

QFont Theme::font(TextRole role) const
{
    QFont f = role == TextRole::Code ? QFontDatabase::systemFont(QFontDatabase::FixedFont)
                                     : QApplication::font();
    const auto size = [this](double rems) { return std::max(1, px(rems)); };
    switch (role) {
    case TextRole::PageTitle:
        f.setPixelSize(size(1.5));
        f.setWeight(QFont::Bold);
        break;
    case TextRole::SectionTitle:
        f.setPixelSize(size(1.15));
        f.setWeight(QFont::DemiBold);
        break;
    case TextRole::BodySmall:
    case TextRole::Muted:
        f.setPixelSize(size(0.92));
        break;
    case TextRole::Hint:
        f.setPixelSize(size(0.85));
        break;
    case TextRole::Label:
        f.setPixelSize(size(1.0));
        f.setWeight(QFont::Medium);
        break;
    case TextRole::LabelSmall:
        f.setPixelSize(size(0.85));
        f.setWeight(QFont::Medium);
        break;
    case TextRole::Body:
    case TextRole::Code:
        f.setPixelSize(size(1.0));
        break;
    }
    return f;
}

void Theme::apply()
{
    if (!m_installed) {
        // Fusion draws the same everywhere, so the look does not depend on the
        // desktop's widget style (sway has none).
        QApplication::setStyle(new Style);
        m_installed = true;
    }
    m_roles = adjusted(ui::roles(m_palette, m_dark));
    m_sidebarRoles = adjusted(sidebarRolesFor(m_palette));
    QApplication::setPalette(paletteFor(m_roles));
    // Replacing a style sheet makes Qt style every widget anew once for each of its parents, which
    // takes a second with the settings open. Taking the old one away first styles each only twice.
    qApp->setStyleSheet(QString());
    qApp->setStyleSheet(buildStyleSheet(m_roles, m_sidebarRoles, rem(), writeIndicatorImages()));
    Q_EMIT changed();
}

QString Theme::writeIndicatorImages()
{
    if (!m_images) {
        m_images = std::make_unique<QTemporaryDir>();
    }
    const QString color = m_roles.onPrimary.name();
    const QString arrows = m_roles.onSurfaceVariant.name();
    const QString chevrons = m_sidebarRoles.onSurfaceVariant.name();
    const QString on = m_roles.primary.name();
    const QString off = m_roles.outline.name();
    const QString paleOn = mix(m_roles.primary, 0.35F, m_roles.surface).name();
    const QString paleOff = mix(m_roles.outline, 0.35F, m_roles.surface).name();
    // Sizes in pixels: images in the style sheet are drawn at their own size.
    const int chevron = px(0.8);
    const int trackWidth = px(2.4);
    const int trackHeight = px(1.35);
    // A folder per set of colours and sizes: the style sheet caches images by path.
    const QString folder = m_images->filePath(QStringList{
        color.mid(1), arrows.mid(1), chevrons.mid(1), on.mid(1), off.mid(1), paleOn.mid(1),
        paleOff.mid(1), QString::number(chevron), QString::number(trackWidth)}
                                                  .join(u'-'));
    if (QDir(folder).exists()) {
        return folder;
    }
    QDir().mkpath(folder);
    const auto glyphIn = [](const QString &icon, const QString &tone, int size) {
        QFile file(QStringLiteral(":/icons/") + icon + QStringLiteral(".svg"));
        QByteArray svg = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        svg.replace("currentColor", tone.toLatin1());
        if (size > 0) {
            svg.replace("<svg ",
                        QStringLiteral("<svg width=\"%1\" height=\"%1\" ").arg(size).toLatin1());
        }
        return svg;
    };
    const QByteArray dash =
        QStringLiteral(
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 16 16\">"
            "<rect x=\"3.5\" y=\"7\" width=\"9\" height=\"2\" rx=\"1\" fill=\"%1\"/></svg>")
            .arg(color)
            .toUtf8();
    // A switch: a rounded track with a white knob at the start (off) or the end (on).
    const auto switchImage = [&](const QString &track, bool checked) {
        const double radius = trackHeight / 2.0;
        const double knob = radius - (trackHeight * 0.13);
        const double x = checked ? trackWidth - radius : radius;
        return QStringLiteral(
                   "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%1\" height=\"%2\" "
                   "viewBox=\"0 0 %1 %2\"><rect width=\"%1\" height=\"%2\" rx=\"%3\" "
                   "fill=\"%4\"/><circle cx=\"%5\" cy=\"%3\" r=\"%6\" fill=\"#ffffff\"/></svg>")
            .arg(trackWidth)
            .arg(trackHeight)
            .arg(radius)
            .arg(track)
            .arg(x)
            .arg(knob)
            .toUtf8();
    };
    for (const auto &[name, data] :
         {std::pair{QStringLiteral("check.svg"), glyphIn(QStringLiteral("Check"), color, 0)},
          std::pair{QStringLiteral("dash.svg"), dash},
          std::pair{QStringLiteral("chevron-down.svg"),
                    glyphIn(QStringLiteral("ChevronDown"), arrows, 0)},
          std::pair{QStringLiteral("chevron-up.svg"),
                    glyphIn(QStringLiteral("ChevronUp"), arrows, 0)},
          std::pair{QStringLiteral("sidebar-open.svg"),
                    glyphIn(QStringLiteral("ChevronDown"), chevrons, chevron)},
          std::pair{QStringLiteral("sidebar-closed.svg"),
                    glyphIn(QStringLiteral("ChevronRight"), chevrons, chevron)},
          std::pair{QStringLiteral("switch-on.svg"), switchImage(on, true)},
          std::pair{QStringLiteral("switch-off.svg"), switchImage(off, false)},
          // A switch that cannot be used is pale.
          std::pair{QStringLiteral("switch-on-disabled.svg"), switchImage(paleOn, true)},
          std::pair{QStringLiteral("switch-off-disabled.svg"), switchImage(paleOff, false)}}) {
        QFile file(folder + u'/' + name);
        if (file.open(QIODevice::WriteOnly)) {
            file.write(data);
        }
    }
    return folder;
}

void setTextRole(QWidget *widget, TextRole role)
{
    static constexpr std::array<const char *, 9> Keys{
        "pageTitle", "sectionTitle", "body",       "bodySmall", "muted",
        "hint",      "label",        "labelSmall", "code",
    };
    if (role == TextRole::Code) {
        widget->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    }
    setStyleProperty(widget, "textRole",
                     QString::fromLatin1(Keys.at(static_cast<std::size_t>(role))));
}

void setStyleProperty(QWidget *widget, const char *name, const QVariant &value)
{
    widget->setProperty(name, value);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

} // namespace ui
