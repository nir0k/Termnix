#include "app/Application.h"

#include "app/LockDialogs.h"
#include "app/Locker.h"
#include "app/MainWindow.h"
#include "app/Protector.h"
#include "app/RunAside.h"
#include "core/Crypto.h"
#include "core/Library.h"
#include "core/LibraryKey.h"

#include <QApplication>
#include <QEventLoop>
#include <QLibraryInfo>
#include <QMenu>
#include <QMessageBox>
#include <QStyleHints>
#include <QSystemTrayIcon>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// How long the keyring may take at start before a window says that Termnix waits for it.
constexpr std::chrono::seconds KeyringPatience(2);

} // namespace

Application::Application()
{
    applyLanguage(m_settings.language());
    // The first start takes GitHub in the desktop's light or dark preference; the theme stays
    // as chosen after that.
    if (!m_settings.theme()) {
        m_settings.setTheme(ui::PaletteId::GitHub,
                            QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark);
    }
    if (const auto theme = m_settings.theme()) {
        m_theme.setTheme(theme->first, theme->second);
    }
    m_theme.setAdjustments(QColor(m_settings.accent()), m_settings.highContrast());
    applyInterfaceSize(m_settings.interfaceSize());
}

Application::~Application() = default;

bool Application::start()
{
    const QString path = core::Library::defaultPath();
    const auto failed = [](const core::Error &error) {
        qCritical("Opening the library failed: %s", qPrintable(error.detail));
        QMessageBox::critical(nullptr, tr("Termnix"),
                              error.message.isEmpty() ? tr("The library cannot be opened.")
                                                      : error.message);
        return false;
    };
    // The library opens locked; its key comes from the keyring, or from the lock screen when the
    // app lock is on.
    core::Result<std::unique_ptr<core::Library>> library = core::Library::open(path, QByteArray());
    if (!library) {
        return failed(library.error());
    }
    m_library = std::move(*library);
    m_locker = std::make_unique<Locker>(m_library.get(), m_settings);
    m_protector = std::make_unique<Protector>(m_library.get());
    if (!m_locker->isEnabled()) {
        const bool fresh = m_library->isNew();
        const std::optional<core::Result<QByteArray>> answer = keyringKey(fresh);
        if (!answer) {
            return false;
        }
        const core::Result<QByteArray> &key = *answer;
        if (!key && fresh && core::keyringUnavailable(key.error())) {
            if (!offerAppLock()) {
                return false;
            }
        } else if (!key) {
            return failed(key.error());
        } else if (auto unlocked = m_library->unlock(*key); !unlocked) {
            return failed(unlocked.error());
        } else {
            m_locker->setKeyInKeyring(true);
        }
    }
    makeWindow();
    applyTerminal();
    applyTray();
    m_window->show();
    m_window->restoreTabs();
    return true;
}

void Application::makeWindow()
{
    m_window = std::make_unique<MainWindow>(m_library.get(), m_settings, m_locker.get(),
                                            m_protector.get());
    connect(m_window.get(), &MainWindow::appearanceChanged, this, [this] {
        m_theme.setAdjustments(QColor(m_settings.accent()), m_settings.highContrast());
        // The theme is applied already when a theme or its colours changed; it is not cheap.
        if (QApplication::font().pixelSize() != m_settings.interfaceSize()) {
            applyInterfaceSize(m_settings.interfaceSize());
        }
    });
    connect(m_window.get(), &MainWindow::trayChanged, this, &Application::applyTray);
    connect(m_window.get(), &MainWindow::quitRequested, this, &Application::quit);
    // Queued: the list that chose the language goes with its window.
    connect(m_window.get(), &MainWindow::languageChanged, this, &Application::changeLanguage,
            Qt::QueuedConnection);
}

void Application::changeLanguage()
{
    applyLanguage(m_settings.language());
    m_window->saveState();
    const bool maximized = m_window->isMaximized();
    const std::unique_ptr<MainWindow> before = std::move(m_window);
    makeWindow();
    m_window->adoptTabs(*before);
    applyTerminal();
    // The tray icon's menu is made anew too.
    removeTray();
    applyTray();
    if (maximized) {
        m_window->showMaximized();
    } else {
        m_window->show();
    }
    before->hide();
}

std::optional<core::Result<QByteArray>> Application::keyringKey(bool fresh)
{
    std::optional<core::Result<QByteArray>> answer;
    QEventLoop loop;
    runAside<core::Result<QByteArray>>(
        &loop, [path = m_library->path(), fresh] { return core::libraryKey(path, fresh); },
        [&answer, &loop](const core::Result<QByteArray> &key) {
            answer = key;
            loop.quit();
        });
    QMessageBox box(QMessageBox::Information, tr("Termnix"), tr("Waiting for the system keyring…"));
    box.setInformativeText(tr("Termnix opens as soon as the keyring gives the library's key. The "
                              "keyring may be asking for its password."));
    box.addButton(tr("Quit"), QMessageBox::RejectRole);
    connect(&box, &QDialog::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(KeyringPatience, &box, &QDialog::show);
    loop.exec();
    return answer;
}

void Application::applyLanguage(const QString &language)
{
    QApplication::removeTranslator(&m_qtTranslator);
    QApplication::removeTranslator(&m_appTranslator);
    const QLocale locale = language.isEmpty() ? QLocale::system() : QLocale(language);
    QLocale::setDefault(locale);
    if (m_qtTranslator.load(locale, u"qtbase"_s, u"_"_s,
                            QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
        QApplication::installTranslator(&m_qtTranslator);
    }
    if (m_appTranslator.load(locale, u"termnix"_s, u"_"_s, u":/i18n"_s)) {
        QApplication::installTranslator(&m_appTranslator);
    }
}

void Application::applyInterfaceSize(int pixels)
{
    QFont font = QApplication::font();
    font.setPixelSize(pixels);
    QApplication::setFont(font);
    m_theme.apply();
}

void Application::applyTerminal()
{
    if (m_window) {
        m_window->applyTerminalSettings(m_settings.terminal());
    }
}

void Application::applyTray()
{
    const bool on = m_settings.trayIcon() && QSystemTrayIcon::isSystemTrayAvailable();
    if (on && !m_tray) {
        m_tray = new QSystemTrayIcon(QApplication::windowIcon(), this);
        auto *menu = new QMenu;
        menu->addAction(tr("Show Termnix"), this, [this] {
            m_window->show();
            m_window->raise();
            m_window->activateWindow();
        });
        menu->addAction(tr("Quit"), this, [this] {
            if (m_window->confirmQuit()) {
                quit();
            }
        });
        m_tray->setContextMenu(menu);
        m_tray->setToolTip(u"Termnix"_s);
        connect(m_tray, &QSystemTrayIcon::activated, this,
                [this](QSystemTrayIcon::ActivationReason reason) {
                    if (reason == QSystemTrayIcon::Trigger) {
                        m_window->setVisible(!m_window->isVisible());
                    }
                });
        m_tray->show();
    } else if (!on) {
        removeTray();
    }
    m_window->setCloseToTray(on && m_settings.closeToTray());
}

void Application::removeTray()
{
    if (m_tray) {
        delete m_tray->contextMenu();
        delete m_tray;
        m_tray = nullptr;
    }
}

bool Application::offerAppLock()
{
    const QByteArray key = core::crypto::randomBytes(core::crypto::KeySize);
    if (auto begun = m_library->begin(key); !begun) {
        qCritical("Starting the library failed: %s", qPrintable(begun.error().detail));
        return false;
    }
    PasswordDialog dialog(
        PasswordDialog::Kind::Set, PasswordDialog::Subject::Master, tr("Set a master password"),
        tr("No system keyring can be reached to keep the library's key. Termnix can lock the "
           "library with a master password instead and ask for it at start."),
        tr("Turn on"),
        [this](const QString &, const QString &next, const PasswordDialog::Finish &finish) {
            m_locker->enable(next, [finish](const core::Result<void> &done) {
                finish(done ? QString() : done.error().message);
            });
        });
    return dialog.exec() == QDialog::Accepted && m_locker->isEnabled();
}

void Application::quit()
{
    if (m_window) {
        m_window->saveState();
    }
    QApplication::quit();
}

} // namespace app
