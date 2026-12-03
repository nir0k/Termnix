// The settings' pages of how Termnix and its terminals look: Appearance and Terminal. The settings
// themselves are in SettingsTab.cpp.

#include "app/ColorField.h"
#include "app/SchemePicker.h"
#include "app/SettingsParts.h"
#include "app/SettingsTab.h"
#include "ui/Theme.h"
#include "ui/ThemePicker.h"
#include "ui/Widgets.h"

#include <QCheckBox>
#include <QFontComboBox>
#include <QLabel>
#include <QSpinBox>

using namespace Qt::StringLiterals;

namespace app {

QWidget *SettingsTab::appearancePage()
{
    ui::Theme &theme = *ui::Theme::current();
    auto *themes = new ui::ThemePicker;
    themes->setTheme(theme.palette(), theme.isDark());
    connect(themes, &ui::ThemePicker::themeChosen, this,
            [this, &theme](ui::PaletteId palette, bool dark) {
                m_settings.setTheme(palette, dark);
                theme.setTheme(palette, dark);
                Q_EMIT appearanceChanged();
            });

    auto *size = new ui::SegmentedControl;
    size->addOption(tr("Small"), 14);
    size->addOption(tr("Medium"), 16);
    size->addOption(tr("Large"), 18);
    size->setValue(m_settings.interfaceSize());
    connect(size, &ui::SegmentedControl::changed, this, [this](const QVariant &value) {
        m_settings.setInterfaceSize(value.toInt());
        Q_EMIT appearanceChanged();
    });

    auto *schemes = new SchemePicker;
    schemes->setScheme(m_settings.terminal().scheme);
    connect(schemes, &SchemePicker::schemeChosen, this, [this](const QString &id) {
        TerminalSettings t = m_settings.terminal();
        t.scheme = id;
        storeTerminal(t);
    });

    auto *compact = toggle(tr("Lower rows in the sidebar and the file lists"));
    compact->setObjectName(u"compactLists"_s);
    compact->setChecked(m_settings.compactLists());
    connect(compact, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.setCompactLists(on);
        Q_EMIT sidebarChanged();
    });

    auto *contrast = toggle(tr("High contrast"));
    contrast->setObjectName(u"highContrast"_s);
    contrast->setChecked(m_settings.highContrast());
    connect(contrast, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.setHighContrast(on);
        Q_EMIT appearanceChanged();
    });

    auto *ownAccent = toggle(tr("Own accent colour"));
    ownAccent->setObjectName(u"ownAccent"_s);
    auto *accent = new ColorField(tr("Accent colour"));
    const QColor stored(m_settings.accent());
    ownAccent->setChecked(stored.isValid());
    accent->setEnabled(stored.isValid());
    accent->setColor(stored.isValid() ? stored : theme.roles().primary);
    connect(ownAccent, &QCheckBox::toggled, this, [this, accent](bool on) {
        accent->setEnabled(on);
        m_settings.setAccent(on ? accent->color().name() : QString());
        Q_EMIT appearanceChanged();
    });
    connect(accent, &ColorField::colorChosen, this, [this](const QColor &color) {
        m_settings.setAccent(color.name());
        Q_EMIT appearanceChanged();
    });

    return ui::settingsPage(
        {ui::settingsSection(sectionTitle(tr("Interface size")), {size, compact}),
         ui::settingsSection(
             sectionTitle(tr("Theme")),
             {themes, ui::settingsRow({ownAccent, accent}), contrast,
              hint(tr("High contrast makes texts, lines and marks stand out more."))}),
         ui::settingsSection(
             sectionTitle(tr("Terminal colour scheme")),
             {schemes, hint(tr("Every terminal uses it, whatever the app theme, unless its host or "
                               "collection has colours of its own."))})});
}

QWidget *SettingsTab::terminalPage()
{
    const TerminalSettings t = m_settings.terminal();
    auto *font = new QFontComboBox;
    font->setFontFilters(QFontComboBox::MonospacedFonts);
    if (!t.fontFamily.isEmpty()) {
        font->setCurrentFont(QFont(t.fontFamily));
    }
    auto *systemFont = toggle(tr("System fixed-width font"));
    systemFont->setChecked(t.fontFamily.isEmpty());
    font->setEnabled(!t.fontFamily.isEmpty());
    auto *size = new QSpinBox;
    size->setRange(6, 48);
    size->setValue(t.fontSize);
    size->setSuffix(tr(" pt"));
    auto *cursor = new ui::SegmentedControl;
    cursor->addOption(tr("Block"), static_cast<int>(CursorShape::Block));
    cursor->addOption(tr("Bar"), static_cast<int>(CursorShape::Bar));
    cursor->addOption(tr("Underline"), static_cast<int>(CursorShape::Underline));
    cursor->setValue(static_cast<int>(t.cursor));
    auto *blink = toggle(tr("Blinking cursor"));
    blink->setChecked(t.cursorBlink);
    auto *scrollback = new QSpinBox;
    scrollback->setRange(0, 1000000);
    scrollback->setSingleStep(1000);
    scrollback->setValue(t.scrollback);
    scrollback->setSuffix(tr(" lines"));
    auto *copy = toggle(tr("Copy on select"));
    copy->setChecked(t.copyOnSelect);
    auto *middle = toggle(tr("Paste with the middle button"));
    middle->setChecked(t.middleClickPaste);
    auto *warn = toggle(tr("Warn before pasting several lines"));
    warn->setChecked(t.warnMultilinePaste);
    auto *bell = toggle(tr("Audible bell"));
    bell->setChecked(t.audibleBell);

    auto *spacing = new QSpinBox;
    spacing->setObjectName(u"lineSpacing"_s);
    spacing->setRange(80, 200);
    spacing->setSingleStep(5);
    spacing->setValue(t.lineSpacing);
    spacing->setSuffix(tr(" %"));
    auto *padding = new QSpinBox;
    padding->setObjectName(u"padding"_s);
    padding->setRange(0, 64);
    padding->setValue(t.padding);
    padding->setSuffix(tr(" px"));
    auto *opacity = new QSpinBox;
    opacity->setObjectName(u"opacity"_s);
    opacity->setRange(30, 100);
    opacity->setSingleStep(5);
    opacity->setValue(t.opacity);
    opacity->setSuffix(tr(" %"));
    auto *right = new ui::SegmentedControl;
    right->setObjectName(u"rightClick"_s);
    right->addOption(tr("Menu"), static_cast<int>(RightClick::Menu));
    right->addOption(tr("Paste"), static_cast<int>(RightClick::Paste));
    right->addOption(tr("Copy or paste"), static_cast<int>(RightClick::CopyOrPaste));
    right->setValue(static_cast<int>(t.rightClick));

    const auto change = [this](auto apply) {
        TerminalSettings s = m_settings.terminal();
        apply(s);
        storeTerminal(s);
    };
    connect(systemFont, &QCheckBox::toggled, this, [change, font](bool on) {
        font->setEnabled(!on);
        change([&](TerminalSettings &s) {
            s.fontFamily = on ? QString() : font->currentFont().family();
        });
    });
    connect(font, &QFontComboBox::currentFontChanged, this, [change](const QFont &f) {
        change([&](TerminalSettings &s) { s.fontFamily = f.family(); });
    });
    connect(size, &QSpinBox::valueChanged, this,
            [change](int v) { change([&](TerminalSettings &s) { s.fontSize = v; }); });
    connect(cursor, &ui::SegmentedControl::changed, this, [change](const QVariant &v) {
        change([&](TerminalSettings &s) { s.cursor = static_cast<CursorShape>(v.toInt()); });
    });
    connect(blink, &QCheckBox::toggled, this,
            [change](bool on) { change([&](TerminalSettings &s) { s.cursorBlink = on; }); });
    connect(scrollback, &QSpinBox::valueChanged, this,
            [change](int v) { change([&](TerminalSettings &s) { s.scrollback = v; }); });
    connect(copy, &QCheckBox::toggled, this,
            [change](bool on) { change([&](TerminalSettings &s) { s.copyOnSelect = on; }); });
    connect(middle, &QCheckBox::toggled, this,
            [change](bool on) { change([&](TerminalSettings &s) { s.middleClickPaste = on; }); });
    connect(warn, &QCheckBox::toggled, this,
            [change](bool on) { change([&](TerminalSettings &s) { s.warnMultilinePaste = on; }); });
    connect(bell, &QCheckBox::toggled, this,
            [change](bool on) { change([&](TerminalSettings &s) { s.audibleBell = on; }); });

    connect(spacing, &QSpinBox::valueChanged, this,
            [change](int v) { change([&](TerminalSettings &s) { s.lineSpacing = v; }); });
    connect(padding, &QSpinBox::valueChanged, this,
            [change](int v) { change([&](TerminalSettings &s) { s.padding = v; }); });
    connect(opacity, &QSpinBox::valueChanged, this,
            [change](int v) { change([&](TerminalSettings &s) { s.opacity = v; }); });
    connect(right, &ui::SegmentedControl::changed, this, [change](const QVariant &v) {
        change([&](TerminalSettings &s) { s.rightClick = static_cast<RightClick>(v.toInt()); });
    });

    return ui::settingsPage(
        {ui::settingsSection(sectionTitle(tr("Text and cursor")),
                             {systemFont, labelled(tr("Font"), font), labelled(tr("Size"), size),
                              labelled(tr("Cursor"), cursor), blink,
                              labelled(tr("Scrollback"), scrollback)}),
         ui::settingsSection(
             sectionTitle(tr("Layout")),
             {labelled(tr("Line spacing"), spacing), labelled(tr("Margins"), padding),
              labelled(tr("Opacity"), opacity),
              hint(tr("The desktop shows through a background below 100 %, where the desktop can "
                      "do it. Going below 100 % takes effect after a restart."))}),
         ui::settingsSection(sectionTitle(tr("Behaviour")),
                             {labelled(tr("Right button"), right),
                              hint(tr("“Copy or paste” copies a selection and pastes without one. "
                                      "Shift with the right button always opens the menu.")),
                              copy, middle, warn, bell,
                              hint(tr("Without the audible bell, a tab whose program rang shows "
                                      "its title in bold."))})});
}

void SettingsTab::storeTerminal(const TerminalSettings &terminal)
{
    m_settings.setTerminal(terminal);
    Q_EMIT terminalChanged();
}

} // namespace app
