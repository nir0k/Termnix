#include "MainWindowTest.h"
#include "app/FileBrowser.h"
#include "app/FileList.h"
#include "app/FilesTab.h"
#include "app/HostEditor.h"
#include "app/KeyboardPage.h"
#include "app/Pages.h"
#include "app/Pane.h"
#include "app/Pickers.h"
#include "app/QuickConnect.h"
#include "app/SettingsTab.h"
#include "app/TerminalTab.h"
#include "terminal/Schemes.h"
#include "terminal/TerminalView.h"
#include "ui/Widgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTest>
#include <QToolButton>
#include <QTreeView>

using namespace Qt::StringLiterals;

/// What the settings change in the window, and what is found, marked and restored in it.
class TestPreferences : public MainWindowTest
{
    Q_OBJECT

private Q_SLOTS:
    /// Each test starts without tabs and leaves the settings as they were.
    void init()
    {
        m_terminal = m_settings->terminal();
        // Sessions close without a question, which has tests of its own.
        m_settings->setConfirmCloseSession(false);
    }
    void cleanup()
    {
        m_settings->setTerminal(m_terminal);
        m_settings->setConnection({});
        m_settings->setCompactLists(false);
        m_settings->setHighContrast(false);
        m_settings->setAccent({});
        m_settings->setDoubleClick(DoubleClick::Connect);
        while (tabs()->count() > 0) {
            Q_EMIT tabs()->tabCloseRequested(0);
        }
        m_settings->setConfirmCloseSession(true);
    }

    /// The pages of the settings store what is set on them.
    void settingsPages()
    {
        Q_EMIT sidebar()->settingsRequested();
        QWidget *page = currentTab();
        page->findChild<QSpinBox *>(u"lineSpacing"_s)->setValue(130);
        page->findChild<QSpinBox *>(u"padding"_s)->setValue(2);
        page->findChild<ui::SegmentedControl *>(u"rightClick"_s)
            ->changed(static_cast<int>(RightClick::Paste));
        page->findChild<QCheckBox *>(u"compactLists"_s)->setChecked(true);
        page->findChild<QCheckBox *>(u"highContrast"_s)->setChecked(true);
        page->findChild<QCheckBox *>(u"ownAccent"_s)->setChecked(true);
        page->findChild<QLineEdit *>(u"defaultUser"_s)->setText(u"admin"_s);
        page->findChild<QCheckBox *>(u"keepAliveOn"_s)->setChecked(true);
        page->findChild<QSpinBox *>(u"keepAlive"_s)->setValue(45);
        page->findChild<QSpinBox *>(u"attempts"_s)->setValue(0);
        QVERIFY(!page->findChild<QSpinBox *>(u"retryAfter"_s)->isEnabled());
        page->findChild<ui::SegmentedControl *>(u"doubleClick"_s)
            ->changed(static_cast<int>(DoubleClick::Edit));
        for (int row : {1, 2, 3, 4}) {
            page->findChild<QListWidget *>()->setCurrentRow(row);
            snapshot(u"settings-page-"_s + QString::number(row));
        }
        QCOMPARE(m_settings->terminal().lineSpacing, 130);
        QCOMPARE(m_settings->terminal().padding, 2);
        QCOMPARE(m_settings->terminal().rightClick, RightClick::Paste);
        QVERIFY(m_settings->compactLists() && m_settings->highContrast());
        QVERIFY(QColor(m_settings->accent()).isValid());
        QCOMPARE(m_settings->connection().user, u"admin"_s);
        QCOMPARE(m_settings->connection().keepAlive, 45);
        QCOMPARE(m_settings->connection().attempts, 0);
        QCOMPARE(m_settings->doubleClick(), DoubleClick::Edit);

        // A new host takes the user and the keep-alive; a double click opens the editor.
        Q_EMIT sidebar()->newHostRequested(QString());
        QVERIFY(qobject_cast<app::HostEditor *>(currentTab()));
        QVERIFY(std::ranges::any_of(currentTab()->findChildren<QLineEdit *>(),
                                    [](QLineEdit *f) { return f->text() == u"admin"_s; }));
        QVERIFY(std::ranges::any_of(currentTab()->findChildren<QSpinBox *>(),
                                    [](QSpinBox *f) { return f->value() == 45; }));
        Q_EMIT sidebar()->hostDoubleClicked(m_web2);
        auto *editor = qobject_cast<app::HostEditor *>(currentTab());
        QVERIFY(editor);
        QCOMPARE(editor->hostId(), m_web2);
    }

    /// Lower rows make the sidebar's list shorter, at once.
    void compactRows()
    {
        auto *tree = sidebar()->findChild<QTreeView *>();
        const QModelIndex row = tree->model()->index(0, 0, tree->model()->index(0, 0));
        sidebar()->setCompact(false);
        const int usual = tree->visualRect(row).height();
        sidebar()->setCompact(true);
        QVERIFY(tree->visualRect(row).height() < usual);
        sidebar()->setCompact(false);
        QCOMPARE(tree->visualRect(row).height(), usual);
    }

    /// A host's colours come before its collection's, and those before the settings'; an open
    /// session follows a change.
    void schemeOfAHost()
    {
        core::Host host = *m_library->host(m_web1);
        core::Collection collection = *m_library->collection(host.collectionId);
        Q_EMIT sidebar()->hostActivated(m_web1);
        auto *tab = qobject_cast<app::TerminalTab *>(currentTab());
        QVERIFY(tab);
        const terminal::TerminalView *view = tab->activePane()->view();
        const auto shown = [view] { return view->scheme().id; };
        QCOMPARE(shown(), m_settings->terminal().scheme);
        collection.scheme = u"nord"_s;
        QVERIFY(m_library->saveCollection(collection));
        QTRY_COMPARE(shown(), u"nord"_s);
        host.scheme = u"dracula"_s;
        QVERIFY(m_library->saveHost(host));
        QTRY_COMPARE(shown(), u"dracula"_s);
        // The settings' own scheme does not change it.
        TerminalSettings t = m_settings->terminal();
        t.scheme = u"gruvbox-light"_s;
        m_settings->setTerminal(t);
        m_window->applyTerminalSettings(t);
        QCOMPARE(shown(), u"dracula"_s);
        // A scheme that is not on this computer counts as none.
        host.scheme = u"own-gone"_s;
        collection.scheme.clear();
        QVERIFY(m_library->saveHost(host) && m_library->saveCollection(collection));
        QTRY_COMPARE(shown(), u"gruvbox-light"_s);
        host.scheme.clear();
        QVERIFY(m_library->saveHost(host));
        m_window->applyTerminalSettings(m_terminal);
        QCOMPARE(shown(), m_terminal.scheme);
    }

    /// The editor sets a host's colours, and marks the field a problem is about until it is
    /// changed.
    void editorSchemeAndProblem()
    {
        Q_EMIT sidebar()->editHostRequested(m_web2);
        QWidget *editor = currentTab();
        QPushButton *save = nullptr;
        for (QPushButton *b : editor->findChildren<QPushButton *>()) {
            save = b->text() == app::HostEditor::tr("Save") ? b : save;
        }
        QLineEdit *address = nullptr;
        const QString old = m_library->host(m_web2)->address;
        for (QLineEdit *field : editor->findChildren<QLineEdit *>()) {
            address = !address && field->text() == old ? field : address;
        }
        QVERIFY(save && address);
        address->clear();
        save->click();
        QCOMPARE(currentTab(), editor);
        QVERIFY(address->property("invalid").toBool());
        snapshot(u"editor-problem"_s);
        address->setText(old);
        QVERIFY(!address->property("invalid").toBool());
        auto *scheme = editor->findChild<QComboBox *>(u"scheme"_s);
        QVERIFY(scheme);
        scheme->setCurrentIndex(scheme->findData(u"nord"_s));
        save->click();
        QCOMPARE(m_library->host(m_web2)->scheme, u"nord"_s);
        core::Host host = *m_library->host(m_web2);
        host.scheme.clear();
        QVERIFY(m_library->saveHost(host));
    }

    /// The sidebar's search is used from the keyboard: Down and Enter take the list, Esc clears.
    void sidebarSearch()
    {
        m_window->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        auto *search = sidebar()->findChild<QLineEdit *>();
        auto *tree = sidebar()->findChild<QTreeView *>();
        search->setFocus();
        QTest::keyClicks(search, u"production absent"_s);
        QCOMPARE(tree->model()->rowCount(tree->model()->index(0, 0)), 0);
        search->clear();
        QTest::keyClicks(search, u"01 WEB"_s);
        QCOMPARE(tree->model()->rowCount(tree->model()->index(0, 0)), 1);
        QTest::keyClick(search, Qt::Key_Return);
        auto *page = qobject_cast<app::LaunchPage *>(currentTab());
        QVERIFY(page);
        QCOMPARE(page->hostId(), m_web1);
        QTest::keyClick(search, Qt::Key_Down);
        QVERIFY(tree->hasFocus());
        QTest::keyClick(tree, Qt::Key_F2);
        auto *editor = qobject_cast<app::HostEditor *>(currentTab());
        QVERIFY(editor);
        QCOMPARE(editor->hostId(), m_web1);
        search->setFocus();
        QTest::keyClick(search, Qt::Key_Escape);
        QVERIFY(search->text().isEmpty());
    }

    /// A search over the shortcuts leaves the actions that fit; Off takes an action's keys.
    void keyboardSearch()
    {
        Q_EMIT sidebar()->settingsRequested();
        currentTab()->findChild<QListWidget *>()->setCurrentRow(7);
        auto *page = currentTab()->findChild<app::KeyboardPage *>();
        QVERIFY(page);
        const auto shown = [page] {
            return std::ranges::count_if(page->findChildren<app::KeyButton *>(),
                                         [](app::KeyButton *b) { return b->isVisible(); });
        };
        auto *search = page->findChild<QLineEdit *>(u"shortcutSearch"_s);
        QCOMPARE(shown(), app::Shortcuts::actions().size());
        search->setText(app::Shortcuts::title(app::Action::Keychain));
        QCOMPARE(shown(), 1);
        search->setText(u"no such action"_s);
        QCOMPARE(shown(), 0);
        search->clear();
        const qsizetype row = app::Shortcuts::actions().indexOf(app::Action::Keychain);
        app::KeyButton *button = page->findChildren<app::KeyButton *>().at(row);
        button->click();
        QTest::keyClick(button, Qt::Key_Delete);
        QVERIFY(app::Shortcuts::current()->isOff(app::Action::Keychain));
        snapshot(u"settings-keyboard-off"_s);
        app::Shortcuts::current()->resetAll();
        QVERIFY(!app::Shortcuts::current()->isOff(app::Action::Keychain));
    }

    /// The icons are found by the words of their names.
    void iconSearch()
    {
        Q_EMIT sidebar()->editHostRequested(m_web2);
        auto *button = currentTab()->findChild<app::IconButton *>();
        button->click();
        QWidget *popup = QApplication::activePopupWidget();
        QVERIFY(popup);
        snapshot(u"icons"_s, popup);
        // Every tile shows its whole name.
        for (const QToolButton *tile : popup->findChildren<QToolButton *>()) {
            QVERIFY2(tile->text().isEmpty() || tile->width() >= tile->sizeHint().width(),
                     qPrintable(tile->text()));
        }
        const auto found = [popup] {
            QStringList names;
            for (const QToolButton *tile : popup->findChildren<QToolButton *>()) {
                // The field's own clear button has no text.
                if (tile->isVisible() && !tile->text().isEmpty()) {
                    names.append(tile->text());
                }
            }
            return names;
        };
        const qsizetype all = found().size();
        auto *search = popup->findChild<QLineEdit *>();
        search->setText(u"vpn"_s);
        QCOMPARE(found(), QStringList{u"VPN"_s});
        search->setText(u"no such icon"_s);
        QVERIFY(found().isEmpty());
        search->clear();
        QCOMPARE(found().size(), all);
        popup->close();
    }

    /// Quick connect names the collection of a host and finds by it.
    void quickConnectSearch()
    {
        app::QuickConnect palette(m_library.get(), false, m_window.get());
        auto *list = palette.findChild<QListWidget *>();
        auto *search = palette.findChild<QLineEdit *>();
        search->setText(u"production 02"_s);
        QVERIFY(list->count() > 0);
        QCOMPARE(list->item(0)->data(Qt::UserRole + 1).toString(), m_web2);
    }

    /// The tab menu duplicates a session's tab and gives it a name, which its own replaces again.
    void tabMenuOfASession()
    {
        Q_EMIT sidebar()->hostActivated(m_web1);
        QCOMPARE(tabs()->count(), 1);
        // A question about the host's key would close the menu.
        const auto settled = [this] {
            return std::ranges::all_of(m_window->findChildren<app::Pane *>(), [](app::Pane *p) {
                return p->state() != app::Pane::State::Connecting;
            });
        };
        QTRY_VERIFY(settled());
        const QString own = tabs()->tabText(0);
        chooseInTabMenu("Duplicate");
        QCOMPARE(tabs()->count(), 2);
        QCOMPARE(qobject_cast<app::TerminalTab *>(currentTab())->activePane()->host().id, m_web1);
        QTRY_VERIFY(settled());
        for (const auto &name : {u"Build & logs"_s, QString()}) {
            whenModal<QInputDialog>([name](QInputDialog *question) {
                question->setTextValue(name);
                question->accept();
                return true;
            });
            chooseInTabMenu("Rename…");
            // One ampersand is drawn for the two kept in a tab's text.
            const QString text = tabs()->tabText(0);
            QCOMPARE(name.isEmpty() ? own : name,
                     name.isEmpty() ? text : QString(text).replace(u"&&"_s, u"&"_s));
        }
        chooseInTabMenu("Close to the right");
        QCOMPARE(tabs()->count(), 1);
    }

    /// The path of a Files tab can be typed; the list is driven by keys; the buttons between the
    /// sides follow what is chosen.
    void filesTab()
    {
        Q_EMIT sidebar()->filesRequested(m_web1);
        auto *tab = qobject_cast<app::FilesTab *>(currentTab());
        QVERIFY(tab);
        m_window->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        app::FileBrowser *side = tab->localSide();
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir(u"sub"_s));
        side->navigate(dir.path());
        QTRY_COMPARE(side->path(), dir.path());
        QTRY_COMPARE(side->names(), QStringList{u"sub"_s});
        side->editPath();
        auto *field = qobject_cast<QLineEdit *>(QApplication::focusWidget());
        QVERIFY(field);
        QCOMPARE(field->text(), dir.path());
        field->setText(dir.filePath(u"sub"_s));
        QTest::keyClick(field, Qt::Key_Return);
        QTRY_COMPARE(side->path(), dir.filePath(u"sub"_s));
        QTest::keyClick(side->view(), Qt::Key_Backspace);
        QTRY_COMPARE(side->path(), dir.path());
        // Nothing is chosen, so there is nothing to send or fetch.
        QVERIFY(!tab->findChild<QAbstractButton *>(u"uploadButton"_s)->isEnabled());
        QVERIFY(!tab->findChild<QAbstractButton *>(u"downloadButton"_s)->isEnabled());
    }

    /// The tabs of a run come back in the next one, with their names; editors do not.
    void tabsComeBack()
    {
        openSomeTabs();
        m_settings->setRestoreTabs(true);
        m_window->saveState();
        const QStringList saved = m_settings->openTabs();
        QCOMPARE(saved.size(), 3);
        {
            app::MainWindow next(m_library.get(), *m_settings, m_locker.get(), m_protector.get());
            next.restoreTabs();
            auto *bar = next.findChild<app::TabBar *>();
            QCOMPARE(bar->count(), 3);
            QCOMPARE(bar->currentIndex(), 1);
            auto *stack = next.findChild<QStackedWidget *>(u"tabPages"_s);
            auto *sessions = qobject_cast<app::TerminalTab *>(stack->widget(1));
            QVERIFY(sessions);
            QCOMPARE(sessions->activePane()->host().id, m_web1);
            QVERIFY(qobject_cast<app::SettingsTab *>(stack->widget(2)));
            QVERIFY(qobject_cast<app::LaunchPage *>(stack->widget(3)));
        }
        // Turned off, nothing is kept or opened.
        m_settings->setRestoreTabs(false);
        m_window->saveState();
        QVERIFY(m_settings->openTabs().isEmpty());
        app::MainWindow plain(m_library.get(), *m_settings, m_locker.get(), m_protector.get());
        plain.restoreTabs();
        QCOMPARE(plain.findChild<app::TabBar *>()->count(), 0);
    }

    /// Another window takes the tabs over: the session is the same one, unsaved changes stay.
    void tabsMoveToAnotherWindow()
    {
        openSomeTabs();
        auto *tab = m_window->findChild<app::TerminalTab *>();
        const QPointer<app::Pane> pane = tab->activePane();
        Q_EMIT sidebar()->editHostRequested(m_web2);
        auto *editor = qobject_cast<app::HostEditor *>(currentTab());
        QVERIFY(editor);
        const auto fields = editor->findChildren<QLineEdit *>();
        fields.first()->setText(u"changed"_s);
        QVERIFY(editor->hasUnsavedChanges());
        const int count = tabs()->count();
        {
            app::MainWindow next(m_library.get(), *m_settings, m_locker.get(), m_protector.get());
            next.adoptTabs(*m_window);
            QCOMPARE(next.findChild<app::TabBar *>()->count(), count);
            QVERIFY(pane);
            QCOMPARE(pane->window(), &next);
            auto *moved = next.findChild<app::HostEditor *>();
            QCOMPARE(moved, editor);
            QVERIFY(moved->hasUnsavedChanges());
            // And back, so that the next class goes on with its window.
            auto again = std::make_unique<app::MainWindow>(m_library.get(), *m_settings,
                                                           m_locker.get(), m_protector.get());
            again->resize(m_window->size());
            again->adoptTabs(next);
            m_window = std::move(again);
        }
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
        QVERIFY(pane);
        QCOMPARE(pane->window(), m_window.get());
        QCOMPARE(tabs()->count(), count);
        // Without changes to ask about, it closes at once.
        Q_EMIT editor->cancelled();
    }

private:
    /// Opens a session, the settings (the current tab) and a host's page.
    void openSomeTabs()
    {
        Q_EMIT sidebar()->hostActivated(m_web1);
        Q_EMIT sidebar()->settingsRequested();
        Q_EMIT sidebar()->hostClicked(m_web2);
        QCOMPARE(tabs()->count(), 3);
        tabs()->setCurrentIndex(1);
    }

    /// Opens the menu of the first tab and chooses an action by its English text.
    void chooseInTabMenu(const char *action)
    {
        // The tab bar is laid out once the tabs are there.
        QTRY_VERIFY(tabs()->tabAt(tabs()->tabRect(0).center()) == 0);
        QTimer::singleShot(100, this, [this, action] {
            auto *menu = m_window->findChild<QMenu *>(u"tabMenu"_s);
            QVERIFY(menu);
            for (QAction *entry : menu->actions()) {
                if (entry->text() == app::MainWindow::tr(action)) {
                    menu->close();
                    entry->trigger();
                    return;
                }
            }
            menu->close();
            QFAIL(action);
        });
        Q_EMIT tabs()->customContextMenuRequested(tabs()->tabRect(0).center());
    }

    TerminalSettings m_terminal;
};

int runPreferencesTests(int argc, char **argv)
{
    TestPreferences tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "tst_mainwindow_preferences.moc"
