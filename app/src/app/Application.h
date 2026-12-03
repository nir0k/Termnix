#pragma once

#include "app/OwnSchemes.h"
#include "app/Settings.h"
#include "app/Shortcuts.h"
#include "core/Error.h"
#include "ui/Theme.h"

#include <QObject>
#include <QTranslator>

#include <memory>
#include <optional>

class QSystemTrayIcon;

namespace core {
class Library;
}

namespace app {

class Locker;
class Protector;
class MainWindow;

/// The running application: settings, theme, language, the library, the main window and the
/// tray icon.
class Application : public QObject
{
    Q_OBJECT

public:
    Application();
    ~Application() override;

    Application(const Application &) = delete;
    Application &operator=(const Application &) = delete;

    /// Opens the library, unlocks it with the key of the system keyring unless the app lock is
    /// on, and shows the window (locked when the lock is on).
    ///
    /// @return Whether Termnix can run; false after telling the person why the library cannot be
    ///         opened.
    bool start();

private:
    /// Gets the library's key from the system keyring without blocking the interface: a keyring
    /// that takes its time, as while it asks to be unlocked, brings up a window saying so.
    ///
    /// @param fresh Whether the library is new and gets a new key.
    /// @return The key or why there is none; no value when the person quits meanwhile.
    std::optional<core::Result<QByteArray>> keyringKey(bool fresh);
    /// Installs the translation of a language (`en`, `ru`, empty for the system's).
    void applyLanguage(const QString &language);
    /// Applies the interface size: the application font's pixel size.
    void applyInterfaceSize(int pixels);
    /// Applies the terminal settings to the window.
    void applyTerminal();
    /// Shows or removes the tray icon and sets what closing the window does.
    void applyTray();
    /// Removes the tray icon.
    void removeTray();
    /// Makes the window and connects it.
    void makeWindow();
    /// Shows the interface in the language now chosen, in a new window that takes over the tabs.
    void changeLanguage();
    /// Saves the state and quits.
    void quit();
    /// Gives a new library a key when no system keyring can be reached: says so and offers the app
    /// lock with a master password instead.
    ///
    /// @return Whether the library was unlocked and locked with a master password.
    bool offerAppLock();

    Settings m_settings;
    /// The keys of the shortcuts, read from the settings; made before any window.
    Shortcuts m_shortcuts{m_settings};
    OwnSchemes m_schemes;
    ui::Theme m_theme;
    QTranslator m_qtTranslator;
    QTranslator m_appTranslator;
    std::unique_ptr<core::Library> m_library;
    std::unique_ptr<Locker> m_locker;
    std::unique_ptr<Protector> m_protector;
    std::unique_ptr<MainWindow> m_window;
    QSystemTrayIcon *m_tray = nullptr;
};

} // namespace app
