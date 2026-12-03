#pragma once

// The base of the main window tests (tst_mainwindow.cpp and tst_mainwindow_stand.cpp run them): one
// window on a library of its own, shared by the test classes in turn, and the helpers that drive
// it.

#include "app/Locker.h"
#include "app/MainWindow.h"
#include "app/OwnSchemes.h"
#include "app/Protector.h"
#include "app/Settings.h"
#include "app/Shortcuts.h"
#include "app/Sidebar.h"
#include "app/TabBar.h"
#include "core/Library.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QTemporaryDir>
#include <QTimer>
#include <QTranslator>

#include <functional>
#include <memory>

/// What the main window tests share: the window, its library and the sample items. The classes
/// run in turn on it, each going on from where the one before left it.
struct MainWindowFixture
{
    QTemporaryDir dir;
    std::unique_ptr<ui::Theme> theme;
    std::unique_ptr<Settings> settings;
    std::unique_ptr<app::Shortcuts> shortcuts;
    std::unique_ptr<app::OwnSchemes> schemes;
    std::unique_ptr<core::Library> library;
    std::unique_ptr<app::Locker> locker;
    std::unique_ptr<app::Protector> protector;
    std::unique_ptr<app::MainWindow> window;
    /// Answers host key questions by trusting, as a person would on the stand.
    QTimer trust;
    QTranslator translator;
    QString prod;
    QString web1;
    QString web2;
    QString serial;
};

/// The base of the main window test classes: the shared fixture under the names the tests use,
/// and the helpers that drive the window. With TERMNIX_TEST_SCREENSHOTS each state is saved as
/// an image; with TERMNIX_TEST_STAND sessions connect to the test stand.
class MainWindowTest : public QObject
{
    Q_OBJECT

public:
    /// Makes the shared fixture; called once before the first class runs.
    static void createFixture();
    /// Frees the shared fixture, while the application still runs.
    static void destroyFixture();

protected:
    MainWindowTest();

    /// Opens the window on an empty library; the first class's initTestCase().
    void setUpWindow();
    /// Adds the sample collections and hosts.
    void fill();
    /// Returns the window's tab bar.
    app::TabBar *tabs() const;
    /// Returns whether the sidebar highlights its keychain button.
    bool keychainButtonActive() const;
    /// Returns the window's sidebar.
    app::Sidebar *sidebar() const;
    /// Returns the widget of the current tab; null without tabs.
    QWidget *currentTab() const;
    /// Saves a window as an image when screenshots were asked for.
    void snapshot(const QString &name, QWidget *widget = nullptr);

    /// Waits for a modal window of a type to come up and hands it to @p act, which returns
    /// whether it was the one; for dialogs that a click opens and waits for. The window is
    /// handed over once it has been up for two polls in a row: acting on it while it is still
    /// being shown, before its event loop runs, would leave that loop waiting.
    template <typename T> void whenModal(std::function<bool(T *)> act)
    {
        auto *poll = new QTimer(this);
        auto seen = std::make_shared<QPointer<T>>();
        connect(poll, &QTimer::timeout, poll, [poll, seen, act = std::move(act)] {
            auto *modal = qobject_cast<T *>(QApplication::activeModalWidget());
            if (!modal || modal != *seen) {
                *seen = modal;
                return;
            }
            if (act(modal)) {
                poll->stop();
                poll->deleteLater();
            }
        });
        poll->start(50);
    }

    QTemporaryDir &m_dir;
    std::unique_ptr<ui::Theme> &m_theme;
    std::unique_ptr<Settings> &m_settings;
    std::unique_ptr<core::Library> &m_library;
    std::unique_ptr<app::Locker> &m_locker;
    std::unique_ptr<app::Protector> &m_protector;
    std::unique_ptr<app::MainWindow> &m_window;
    QTimer &m_trust;
    QTranslator &m_translator;
    QString &m_prod;
    QString &m_web1;
    QString &m_web2;
    QString &m_serial;
};

/// Runs test classes in turn on a new shared fixture, without a system keyring.
/// @param argc The number of command line arguments.
/// @param argv The command line arguments, given to each class.
/// @param classes Functions that run one class each and return its number of failures.
/// @return The number of failures of all classes.
int runMainWindowTests(int argc, char **argv, const QList<int (*)(int, char **)> &classes);

/// Run the tests of each class on the shared fixture; each returns the number of failures.
int runPagesTests(int argc, char **argv);
int runTabsTests(int argc, char **argv);
int runPreferencesTests(int argc, char **argv);
int runSessionTests(int argc, char **argv);
int runSecurityTests(int argc, char **argv);
