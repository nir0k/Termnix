#pragma once

#include "app/Settings.h"

#include <QWidget>

class QListWidget;
class QStackedWidget;

namespace app {

class Locker;
class Protector;

/// The settings window: a section list and the section's content. Every value applies at once;
/// there is no OK or Apply.
class SettingsTab : public QWidget
{
    Q_OBJECT

public:
    /// @param settings The device preferences.
    /// @param locker The app lock, shown in the Security section.
    /// @param protector The protected items, listed in the Security section.
    /// @param parent The parent window.
    SettingsTab(Settings &settings, Locker *locker, Protector *protector,
                QWidget *parent = nullptr);

    /// Shows a section: its row in the section list, 0 for General.
    void showSection(int section);

Q_SIGNALS:
    /// The theme, its accent or contrast, or the interface size changed.
    void appearanceChanged();
    /// A terminal setting changed.
    void terminalChanged();
    /// The tray icon or what closing the window does changed.
    void trayChanged();
    /// The language changed.
    void languageChanged();
    /// What a double click in the sidebar does, or the height of the rows, changed.
    void sidebarChanged();
    /// Another section was shown; its row in the section list.
    void sectionChanged(int section);

private:
    QWidget *generalPage();
    QWidget *appearancePage();
    QWidget *terminalPage();
    QWidget *connectionPage();
    QWidget *filesPage();
    QWidget *keyboardPage();
    /// Export, import, and where the library is kept.
    QWidget *dataPage();
    /// The version and the licences of Termnix and of everything it ships.
    QWidget *aboutPage();
    /// Shows licence texts from the resources in a dialog.
    ///
    /// @param component The name of what the licence covers, for the title.
    /// @param files The texts' file names under `:/licenses`, shown one after another.
    void showLicence(const QString &component, const QStringList &files);
    /// Stores changed terminal settings and announces them.
    void storeTerminal(const TerminalSettings &terminal);

    Settings &m_settings;
    Locker *m_locker;
    Protector *m_protector;
    QListWidget *m_sections;
    QStackedWidget *m_pages;
};

} // namespace app
