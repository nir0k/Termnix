#include "app/Settings.h"

#include <QColor>
#include <QStandardPaths>

#include <algorithm>
#include <array>

namespace {

/// Returns the preferences file.
QString configFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
           QStringLiteral("/termnix/settings.ini");
}

/// Returns the window state file.
QString stateFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) +
           QStringLiteral("/termnix/state.ini");
}

/// Returns the stored name of a cursor shape.
QString cursorKey(CursorShape shape)
{
    switch (shape) {
    case CursorShape::Bar:
        return QStringLiteral("bar");
    case CursorShape::Underline:
        return QStringLiteral("underline");
    case CursorShape::Block:
        break;
    }
    return QStringLiteral("block");
}

/// Returns the cursor shape of a stored name; Block for one Termnix does not know.
CursorShape cursorFromKey(const QString &key)
{
    if (key == u"bar") {
        return CursorShape::Bar;
    }
    if (key == u"underline") {
        return CursorShape::Underline;
    }
    return CursorShape::Block;
}

/// The stored names of the choices kept as text; the first one is the default.
constexpr std::array RightClickKeys{"menu", "paste", "copyOrPaste"};
constexpr std::array DoubleClickKeys{"connect", "files", "edit"};
constexpr std::array ConflictKeys{"ask", "replace", "skip"};

/// Returns the stored name of a choice.
template <typename Choice, std::size_t Count>
QString keyOf(const std::array<const char *, Count> &keys, Choice choice)
{
    return QString::fromLatin1(keys.at(static_cast<std::size_t>(choice)));
}

/// Returns the choice of a stored name; the first one for a name Termnix does not know.
template <typename Choice, std::size_t Count>
Choice choiceOf(const std::array<const char *, Count> &keys, const QString &key)
{
    const auto found = std::ranges::find_if(
        keys, [&key](const char *known) { return key == QLatin1StringView(known); });
    return found == keys.end() ? Choice{} : static_cast<Choice>(found - keys.begin());
}

/// The settings in use.
Settings *currentSettings = nullptr;

} // namespace

Settings::Settings()
    : m_config(configFile(), QSettings::IniFormat)
    , m_state(stateFile(), QSettings::IniFormat)
{
    currentSettings = this;
}

Settings::~Settings()
{
    if (currentSettings == this) {
        currentSettings = nullptr;
    }
}

Settings *Settings::current()
{
    return currentSettings;
}

ConnectionSettings Settings::currentConnection()
{
    return currentSettings ? currentSettings->connection() : ConnectionSettings{};
}

FileSettings Settings::currentFiles()
{
    return currentSettings ? currentSettings->files() : FileSettings{};
}

std::optional<std::pair<ui::PaletteId, bool>> Settings::theme() const
{
    // A theme this build does not know counts as none chosen.
    return ui::themeFromKey(m_config.value(QStringLiteral("appearance/theme")).toString());
}

void Settings::setTheme(ui::PaletteId palette, bool dark)
{
    m_config.setValue(QStringLiteral("appearance/theme"), ui::themeKey(palette, dark));
}

int Settings::interfaceSize() const
{
    const int size = m_config.value(QStringLiteral("appearance/interfaceSize"), 16).toInt();
    return size == 14 || size == 18 ? size : 16;
}

void Settings::setInterfaceSize(int pixels)
{
    m_config.setValue(QStringLiteral("appearance/interfaceSize"), pixels);
}

QString Settings::language() const
{
    return m_config.value(QStringLiteral("general/language")).toString();
}

void Settings::setLanguage(const QString &language)
{
    m_config.setValue(QStringLiteral("general/language"), language);
}

bool Settings::highContrast() const
{
    return m_config.value(QStringLiteral("appearance/highContrast"), false).toBool();
}

void Settings::setHighContrast(bool on)
{
    m_config.setValue(QStringLiteral("appearance/highContrast"), on);
}

QString Settings::accent() const
{
    const QColor color(m_config.value(QStringLiteral("appearance/accent")).toString());
    return color.isValid() ? color.name() : QString();
}

void Settings::setAccent(const QString &color)
{
    m_config.setValue(QStringLiteral("appearance/accent"), color);
}

bool Settings::compactLists() const
{
    return m_config.value(QStringLiteral("appearance/compactLists"), false).toBool();
}

void Settings::setCompactLists(bool on)
{
    m_config.setValue(QStringLiteral("appearance/compactLists"), on);
}

TerminalSettings Settings::terminal() const
{
    TerminalSettings t;
    m_config.beginGroup(QStringLiteral("terminal"));
    t.scheme = m_config.value(QStringLiteral("scheme"), t.scheme).toString();
    t.fontFamily = m_config.value(QStringLiteral("fontFamily")).toString();
    t.fontSize = std::clamp(m_config.value(QStringLiteral("fontSize"), t.fontSize).toInt(), 6, 48);
    t.cursor = cursorFromKey(m_config.value(QStringLiteral("cursor")).toString());
    t.cursorBlink = m_config.value(QStringLiteral("cursorBlink"), t.cursorBlink).toBool();
    t.scrollback =
        std::clamp(m_config.value(QStringLiteral("scrollback"), t.scrollback).toInt(), 0, 1000000);
    t.copyOnSelect = m_config.value(QStringLiteral("copyOnSelect"), t.copyOnSelect).toBool();
    t.middleClickPaste =
        m_config.value(QStringLiteral("middleClickPaste"), t.middleClickPaste).toBool();
    t.warnMultilinePaste =
        m_config.value(QStringLiteral("warnMultilinePaste"), t.warnMultilinePaste).toBool();
    t.audibleBell = m_config.value(QStringLiteral("audibleBell"), t.audibleBell).toBool();
    t.lineSpacing =
        std::clamp(m_config.value(QStringLiteral("lineSpacing"), t.lineSpacing).toInt(), 80, 200);
    t.padding = std::clamp(m_config.value(QStringLiteral("padding"), t.padding).toInt(), 0, 64);
    t.opacity = std::clamp(m_config.value(QStringLiteral("opacity"), t.opacity).toInt(), 30, 100);
    t.rightClick = choiceOf<RightClick>(RightClickKeys,
                                        m_config.value(QStringLiteral("rightClick")).toString());
    m_config.endGroup();
    return t;
}

void Settings::setTerminal(const TerminalSettings &t)
{
    m_config.beginGroup(QStringLiteral("terminal"));
    m_config.setValue(QStringLiteral("scheme"), t.scheme);
    m_config.setValue(QStringLiteral("fontFamily"), t.fontFamily);
    m_config.setValue(QStringLiteral("fontSize"), t.fontSize);
    m_config.setValue(QStringLiteral("cursor"), cursorKey(t.cursor));
    m_config.setValue(QStringLiteral("cursorBlink"), t.cursorBlink);
    m_config.setValue(QStringLiteral("scrollback"), t.scrollback);
    m_config.setValue(QStringLiteral("copyOnSelect"), t.copyOnSelect);
    m_config.setValue(QStringLiteral("middleClickPaste"), t.middleClickPaste);
    m_config.setValue(QStringLiteral("warnMultilinePaste"), t.warnMultilinePaste);
    m_config.setValue(QStringLiteral("audibleBell"), t.audibleBell);
    m_config.setValue(QStringLiteral("lineSpacing"), t.lineSpacing);
    m_config.setValue(QStringLiteral("padding"), t.padding);
    m_config.setValue(QStringLiteral("opacity"), t.opacity);
    m_config.setValue(QStringLiteral("rightClick"), keyOf(RightClickKeys, t.rightClick));
    m_config.endGroup();
}

ConnectionSettings Settings::connection() const
{
    ConnectionSettings c;
    m_config.beginGroup(QStringLiteral("connection"));
    c.keepAlive =
        std::clamp(m_config.value(QStringLiteral("keepAlive"), c.keepAlive).toInt(), 0, 3600);
    c.timeout = std::clamp(m_config.value(QStringLiteral("timeout"), c.timeout).toInt(), 1, 300);
    c.attempts = std::clamp(m_config.value(QStringLiteral("attempts"), c.attempts).toInt(), 0, 100);
    c.retryAfter =
        std::clamp(m_config.value(QStringLiteral("retryAfter"), c.retryAfter).toInt(), 1, 300);
    c.user = m_config.value(QStringLiteral("user")).toString();
    m_config.endGroup();
    return c;
}

void Settings::setConnection(const ConnectionSettings &c)
{
    m_config.beginGroup(QStringLiteral("connection"));
    m_config.setValue(QStringLiteral("keepAlive"), c.keepAlive);
    m_config.setValue(QStringLiteral("timeout"), c.timeout);
    m_config.setValue(QStringLiteral("attempts"), c.attempts);
    m_config.setValue(QStringLiteral("retryAfter"), c.retryAfter);
    m_config.setValue(QStringLiteral("user"), c.user);
    m_config.endGroup();
}

FileSettings Settings::files() const
{
    FileSettings f;
    m_config.beginGroup(QStringLiteral("files"));
    f.downloads = m_config.value(QStringLiteral("downloads")).toString();
    f.showHidden = m_config.value(QStringLiteral("showHidden"), f.showHidden).toBool();
    f.conflict =
        choiceOf<Conflict>(ConflictKeys, m_config.value(QStringLiteral("conflict")).toString());
    m_config.endGroup();
    return f;
}

void Settings::setFiles(const FileSettings &f)
{
    m_config.beginGroup(QStringLiteral("files"));
    m_config.setValue(QStringLiteral("downloads"), f.downloads);
    m_config.setValue(QStringLiteral("showHidden"), f.showHidden);
    m_config.setValue(QStringLiteral("conflict"), keyOf(ConflictKeys, f.conflict));
    m_config.endGroup();
}

bool Settings::restoreTabs() const
{
    return m_config.value(QStringLiteral("general/restoreTabs"), false).toBool();
}

void Settings::setRestoreTabs(bool on)
{
    m_config.setValue(QStringLiteral("general/restoreTabs"), on);
}

DoubleClick Settings::doubleClick() const
{
    return choiceOf<DoubleClick>(DoubleClickKeys,
                                 m_config.value(QStringLiteral("general/doubleClick")).toString());
}

void Settings::setDoubleClick(DoubleClick action)
{
    m_config.setValue(QStringLiteral("general/doubleClick"), keyOf(DoubleClickKeys, action));
}

QStringList Settings::openTabs() const
{
    return m_state.value(QStringLiteral("window/tabs")).toStringList();
}

void Settings::setOpenTabs(const QStringList &tabs)
{
    m_state.setValue(QStringLiteral("window/tabs"), tabs);
}

int Settings::sidePanelWidth() const
{
    return std::max(0, m_state.value(QStringLiteral("window/sidePanel"), 0).toInt());
}

void Settings::setSidePanelWidth(int pixels)
{
    m_state.setValue(QStringLiteral("window/sidePanel"), pixels);
}

int Settings::lockAfterMinutes() const
{
    const int minutes = m_config.value(QStringLiteral("security/lockAfter"), 15).toInt();
    return minutes == 0 || minutes == 5 || minutes == 30 || minutes == 60 ? minutes : 15;
}

void Settings::setLockAfterMinutes(int minutes)
{
    m_config.setValue(QStringLiteral("security/lockAfter"), minutes);
}

bool Settings::lockWithScreen() const
{
    return m_config.value(QStringLiteral("security/lockWithScreen"), true).toBool();
}

void Settings::setLockWithScreen(bool on)
{
    m_config.setValue(QStringLiteral("security/lockWithScreen"), on);
}

bool Settings::keepSessionsLocked() const
{
    return m_config.value(QStringLiteral("security/keepSessions"), true).toBool();
}

void Settings::setKeepSessionsLocked(bool on)
{
    m_config.setValue(QStringLiteral("security/keepSessions"), on);
}

bool Settings::trayIcon() const
{
    return m_config.value(QStringLiteral("general/trayIcon"), false).toBool();
}

void Settings::setTrayIcon(bool on)
{
    m_config.setValue(QStringLiteral("general/trayIcon"), on);
}

bool Settings::closeToTray() const
{
    return m_config.value(QStringLiteral("general/closeToTray"), true).toBool();
}

void Settings::setCloseToTray(bool on)
{
    m_config.setValue(QStringLiteral("general/closeToTray"), on);
}

bool Settings::confirmCloseSession() const
{
    return m_config.value(QStringLiteral("general/confirmCloseSession"), true).toBool();
}

void Settings::setConfirmCloseSession(bool on)
{
    m_config.setValue(QStringLiteral("general/confirmCloseSession"), on);
}

QString Settings::shortcut(const QString &id) const
{
    return m_config.value(QStringLiteral("shortcuts/") + id).toString();
}

void Settings::setShortcut(const QString &id, const QString &keys)
{
    if (keys.isEmpty()) {
        m_config.remove(QStringLiteral("shortcuts/") + id);
    } else {
        m_config.setValue(QStringLiteral("shortcuts/") + id, keys);
    }
}

bool Settings::connectAllSplit() const
{
    return m_config.value(QStringLiteral("general/connectAllSplit"), false).toBool();
}

void Settings::setConnectAllSplit(bool on)
{
    m_config.setValue(QStringLiteral("general/connectAllSplit"), on);
}

QByteArray Settings::windowGeometry() const
{
    return m_state.value(QStringLiteral("window/geometry")).toByteArray();
}

void Settings::setWindowGeometry(const QByteArray &geometry)
{
    m_state.setValue(QStringLiteral("window/geometry"), geometry);
}

QByteArray Settings::splitterState() const
{
    return m_state.value(QStringLiteral("window/splitter")).toByteArray();
}

void Settings::setSplitterState(const QByteArray &state)
{
    m_state.setValue(QStringLiteral("window/splitter"), state);
}

bool Settings::sidebarVisible() const
{
    return m_state.value(QStringLiteral("window/sidebar"), true).toBool();
}

void Settings::setSidebarVisible(bool visible)
{
    m_state.setValue(QStringLiteral("window/sidebar"), visible);
}

QStringList Settings::foldedSections() const
{
    return m_state.value(QStringLiteral("window/folded")).toStringList();
}

void Settings::setFoldedSections(const QStringList &sections)
{
    m_state.setValue(QStringLiteral("window/folded"), sections);
}
