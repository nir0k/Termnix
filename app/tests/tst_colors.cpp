#include "app/Pane.h"
#include "core/TagColors.h"
#include "ui/Palette.h"
#include "ui/TagColor.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QMenu>
#include <QTest>
#include <QToolTip>

#include <array>
#include <utility>

using namespace Qt::StringLiterals;

namespace {

/// The themes offered in the settings.
constexpr std::array<std::pair<ui::PaletteId, bool>, 6> Themes{{
    {ui::PaletteId::GitHub, false},
    {ui::PaletteId::Warm, false},
    {ui::PaletteId::GitHub, true},
    {ui::PaletteId::GitHubDimmed, true},
    {ui::PaletteId::Warm, true},
    {ui::PaletteId::Monokai, true},
}};

/// Returns whether a widget draws at least one pixel of a colour.
bool draws(QWidget &widget, const QColor &color)
{
    const QImage image = widget.grab().toImage();
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (image.pixelColor(x, y).rgb() == color.rgb()) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

/// Whether texts and marks stand out on what they are drawn on, in every theme.
class TestColors : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Every test starts with a theme of its own.
    void init()
    {
        QFont font = QApplication::font();
        font.setPixelSize(16);
        QApplication::setFont(font);
        m_theme = std::make_unique<ui::Theme>();
    }

    void cleanup() { m_theme.reset(); }

    /// The contrast is WCAG's: 21 between black and white, 1 of a colour with itself.
    void contrast()
    {
        QCOMPARE(qRound(ui::contrast(Qt::black, Qt::white)), 21);
        QCOMPARE(qRound(ui::contrast(Qt::red, Qt::red)), 1);
        const QColor fine(u"#111111"_s);
        QCOMPARE(ui::readable(fine, Qt::black, Qt::white), fine);
        QVERIFY(ui::contrast(ui::readable(u"#cccccc"_s, Qt::black, Qt::white), Qt::white) >= 4.5);
    }

    /// Names in any of the colours, and on the selection, are readable; so is the text of
    /// primary buttons, under the pointer too.
    void texts()
    {
        for (const auto &[palette, dark] : Themes) {
            m_theme->setTheme(palette, dark);
            m_theme->apply();
            for (const ui::Roles &r : {m_theme->roles(), m_theme->sidebarRoles()}) {
                for (const core::TagColorValue &color : core::TagColorValues) {
                    const QString key = QString::fromLatin1(color.key);
                    QVERIFY2(ui::contrast(ui::itemTextColor(key, r, false), r.surface) >= 4.5,
                             color.key);
                    QVERIFY2(ui::contrast(ui::itemTextColor(key, r, true), r.primaryContainer) >=
                                 4.4,
                             color.key);
                }
                QVERIFY(ui::contrast(ui::itemTextColor({}, r, true), r.primaryContainer) >= 4.4);
                QVERIFY(ui::contrast(r.onPrimary, ui::primaryFill(r)) >= 4.5);
                QVERIFY(ui::contrast(r.onPrimary, ui::primaryHoverFill(r)) >= 4.5);
            }
        }
    }

    /// The marks of session states stand out in the sidebar and on the tab strip, and a failed
    /// session is not marked like a lost one.
    void stateMarks()
    {
        using State = app::Pane::State;
        for (const auto &[palette, dark] : Themes) {
            m_theme->setTheme(palette, dark);
            m_theme->apply();
            for (const auto surface : {ui::IconSurface::Content, ui::IconSurface::Sidebar}) {
                const ui::Roles &r = surface == ui::IconSurface::Sidebar ? m_theme->sidebarRoles()
                                                                         : m_theme->roles();
                for (const State state : {State::Connecting, State::Waiting, State::Connected,
                                          State::Lost, State::Closed, State::Failed}) {
                    const QColor color = app::stateColor(state, surface);
                    QVERIFY(ui::contrast(color, r.background) >= ui::MarkContrast);
                    QVERIFY(ui::contrast(color, r.surface) >= ui::MarkContrast);
                }
                QVERIFY(app::stateColor(State::Failed, surface) !=
                        app::stateColor(State::Lost, surface));
            }
        }
    }

    /// The sidebar's menus and tooltips take the theme's text colours, not the sidebar's.
    void sidebarPopups()
    {
        for (const auto &[palette, dark] : Themes) {
            m_theme->setTheme(palette, dark);
            m_theme->apply();
            QWidget sidebar;
            sidebar.setProperty("pane", u"sidebar"_s);
            sidebar.resize(200, 200);
            sidebar.show();
            QVERIFY(QTest::qWaitForWindowExposed(&sidebar));
            QMenu menu(&sidebar);
            menu.addAction(u"MMMM"_s);
            menu.ensurePolished();
            menu.resize(menu.sizeHint());
            QVERIFY(draws(menu, m_theme->roles().onSurface));

            QToolTip::showText(sidebar.mapToGlobal(QPoint(20, 20)), u"MMMM"_s, &sidebar);
            QWidget *tip = nullptr;
            for (QWidget *w : QApplication::topLevelWidgets()) {
                tip = w->inherits("QTipLabel") && w->isVisible() ? w : tip;
            }
            QVERIFY(tip);
            QVERIFY(draws(*tip, m_theme->roles().surface));
            QToolTip::hideText();
            QTRY_VERIFY(!tip || !QToolTip::isVisible());
        }
    }

private:
    std::unique_ptr<ui::Theme> m_theme;
};

QTEST_MAIN(TestColors)
#include "tst_colors.moc"
