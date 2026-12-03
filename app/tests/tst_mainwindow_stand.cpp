#include "ConnectionStand.h"
#include "MainWindowTest.h"
#include "app/FileBrowser.h"
#include "app/FileList.h"
#include "app/FilesPanel.h"
#include "app/FilesTab.h"
#include "app/InfoPanel.h"
#include "app/Pages.h"
#include "app/QuickConnect.h"
#include "app/TerminalTab.h"
#include "app/Transfers.h"
#include "core/SshConnection.h"

#include <QAbstractButton>
#include <QDir>
#include <QLayout>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

using namespace Qt::StringLiterals;

/// Sessions, host keys and files of the main window on the test stand, whose host
/// TERMNIX_TEST_STAND names; its window is its own, with the sample collections and hosts.
class TestMainWindowStand : public MainWindowTest
{
    Q_OBJECT

private Q_SLOTS:
    /// Skips everything when the stand is not used; otherwise opens the window.
    void initTestCase()
    {
        if (standHost().isEmpty()) {
            QSKIP("TERMNIX_TEST_STAND is not set");
        }
        QVERIFY2(standAnswers(), "The test stand does not answer");
        setUpWindow();
        fill();
    }

    /// Sessions on the test stand: a single session, then a collection in one split tab.
    void sessionsOnTheStand()
    {
        Q_EMIT sidebar()->hostActivated(m_web1);
        auto *tab = qobject_cast<app::TerminalTab *>(currentTab());
        QVERIFY(tab);
        QTRY_COMPARE_WITH_TIMEOUT(tab->state(), app::Pane::State::Connected, 15000);
        // The trusted key is kept; the other hosts of the stand use it without asking.
        const QString stand = standHost();
        QCOMPARE(m_library->hostKeysFor(stand, 2222).size(), 1);
        tab->activePane()->write("ls --color=always /; echo Привет\r");
        QTest::qWait(800);
        snapshot(u"session"_s);

        m_settings->setConnectAllSplit(true);
        Q_EMIT sidebar()->connectAllRequested(m_prod);
        auto *split = qobject_cast<app::TerminalTab *>(currentTab());
        QVERIFY(split);
        QCOMPARE(split->panes().size(), 3);
        QTRY_VERIFY_WITH_TIMEOUT(std::ranges::all_of(split->panes(),
                                                     [](app::Pane *p) {
                                                         return p->state() ==
                                                                app::Pane::State::Connected;
                                                     }),
                                 20000);
        split->panes().at(1)->write("htop\r");
        QTest::qWait(1500);
        snapshot(u"split"_s);
        split->setLayoutKey(u"4"_s);
        QTest::qWait(300);
        snapshot(u"split-empty-pane"_s);
        split->panes().at(1)->write("q");

        // Back to one pane: the other sessions stay connected in tabs of their own, and the
        // collection shows its page again.
        const int before = tabs()->count();
        const QList<app::Pane *> all = split->panes();
        QList<const core::SshConnection *> connections;
        for (app::Pane *pane : all) {
            connections.append(pane->sshConnection());
        }
        split->setLayoutKey(u"1"_s);
        QCOMPARE(tabs()->count(), before + 2);
        QTest::qWait(300);
        for (qsizetype i = 0; i < all.size(); ++i) {
            QCOMPARE(all.at(i)->state(), app::Pane::State::Connected);
            QCOMPARE(all.at(i)->sshConnection(), connections.at(i));
        }
        Q_EMIT sidebar()->collectionClicked(m_prod);
        QVERIFY(qobject_cast<app::LaunchPage *>(currentTab()));
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
    }

    /// A host without a saved password asks for it in the terminal; the answer typed there
    /// signs in, and it never reaches the shell.
    void passwordInTheTerminal()
    {
        core::Host host = *m_library->host(m_web1);
        host.id.clear();
        host.name = u"asks-password"_s;
        host.favorite = false;
        host.credentials.password = QString();
        const QString id = *m_library->saveHost(host);
        Q_EMIT sidebar()->hostActivated(id);
        auto *tab = qobject_cast<app::TerminalTab *>(currentTab());
        QVERIFY(tab);
        app::Pane *pane = tab->activePane();
        const QString question =
            core::SshConnection::tr("Password of %1@%2").arg(host.credentials.user, host.address);
        QTRY_VERIFY_WITH_TIMEOUT(pane->view()->screenText().contains(question), 15000);
        snapshot(u"terminal-password"_s);
        pane->view()->setFocus();
        QTest::keyClicks(pane->view(), u"termnix"_s);
        QTest::keyClick(pane->view(), Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(tab->state(), app::Pane::State::Connected, 15000);
        // A secret is not shown while typed.
        QVERIFY(!pane->view()->screenText().contains(question + u": termnix"_s));
        m_settings->setConfirmCloseSession(false);
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
        QVERIFY(m_library->removeHost(id));
    }

    /// A changed host key on the stand: the warning shows both keys, and replacing the key
    /// connects and keeps only the server's key.
    void changedHostKey()
    {
        const QString stand = standHost();
        const QList<core::HostKey> trusted = m_library->hostKeysFor(stand, 2222);
        QCOMPARE(trusted.size(), 1);
        core::HostKey fake = trusted.constFirst();
        QVERIFY(m_library->removeHostKey(fake.id));
        fake.key = u"AAAAC3NzaC1lZDI1NTE5AAAAIOMqqnkVzrm0SdG6UOoqKLsabgH5C9okWi0dh2l9GKJl"_s;
        QVERIFY(m_library->trustHostKey(fake, m_web1, false));

        bool warned = false;
        QTimer replace;
        connect(&replace, &QTimer::timeout, this, [&] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box || box->icon() != QMessageBox::Warning) {
                return;
            }
            replace.stop();
            warned = true;
            snapshot(u"host-key-changed"_s, box);
            for (QAbstractButton *b : box->buttons()) {
                if (box->buttonRole(b) == QMessageBox::DestructiveRole) {
                    b->click();
                }
            }
        });
        replace.start(100);
        Q_EMIT sidebar()->hostActivated(m_web1);
        auto *tab = qobject_cast<app::TerminalTab *>(currentTab());
        QVERIFY(tab);
        QTRY_COMPARE_WITH_TIMEOUT(tab->state(), app::Pane::State::Connected, 15000);
        QVERIFY(warned);
        const QList<core::HostKey> now = m_library->hostKeysFor(stand, 2222);
        QCOMPARE(now.size(), 1);
        QCOMPARE(now.constFirst().key, trusted.constFirst().key);
    }

    /// Files beside a terminal on the stand: they open at home, follow the folder the shell
    /// reports, take an upload, and move to a Files tab over the same connection, which
    /// downloads to this computer.
    void filesBesideTheTerminal()
    {
        // The sessions of the scenarios before close without asking.
        m_settings->setConfirmCloseSession(false);
        while (tabs()->count() > 0) {
            Q_EMIT tabs()->tabCloseRequested(0);
        }
        Q_EMIT sidebar()->hostActivated(m_web1);
        auto *tab = qobject_cast<app::TerminalTab *>(currentTab());
        QVERIFY(tab);
        QTRY_COMPARE_WITH_TIMEOUT(tab->state(), app::Pane::State::Connected, 15000);
        tab->toggleFiles();
        app::FilesPanel *panel = tab->filesPanel();
        QVERIFY(panel);
        QTRY_VERIFY_WITH_TIMEOUT(panel->browser()->path().startsWith(u"/home/"), 10000);

        // The shell reports its folder as fish or a prompt with OSC 7 would.
        tab->activePane()->write("cd /tmp; printf '\\033]7;file://stand/tmp\\033\\\\'\r");
        QTRY_COMPARE_WITH_TIMEOUT(tab->activePane()->view()->directory(), u"/tmp"_s, 10000);
        QToolButton *follow = nullptr;
        for (QToolButton *b : panel->findChildren<QToolButton *>()) {
            if (b->isCheckable() &&
                b->toolTip().startsWith(app::FilesPanel::tr("Follow the terminal's folder"))) {
                follow = b;
            }
        }
        QVERIFY(follow && follow->isEnabled());
        follow->click();
        QTRY_COMPARE_WITH_TIMEOUT(panel->browser()->path(), u"/tmp"_s, 10000);

        const QString name = u"termnix-%1.txt"_s.arg(QDateTime::currentMSecsSinceEpoch());
        QFile local(m_dir.filePath(name));
        QVERIFY(local.open(QIODevice::WriteOnly));
        local.write("uploaded from Termnix\n");
        local.close();
        QVERIFY(panel->transfers()->start(true, {local.fileName()}, u"/tmp"_s,
                                          panel->browser()->names(), m_window.get()));
        QTRY_VERIFY_WITH_TIMEOUT(panel->browser()->names().contains(name), 15000);
        snapshot(u"files-panel"_s);

        for (QToolButton *b : panel->findChildren<QToolButton *>()) {
            if (b->toolTip() == app::FilesPanel::tr("Open in a tab")) {
                b->click();
            }
        }
        auto *files = qobject_cast<app::FilesTab *>(currentTab());
        QVERIFY(files);
        QVERIFY(!tab->filesPanel());
        QCOMPARE(files->state(), app::Pane::State::Connected);
        QTRY_COMPARE_WITH_TIMEOUT(files->remoteSide()->path(), u"/tmp"_s, 10000);
        const QString down = m_dir.filePath(u"down"_s);
        QVERIFY(QDir().mkpath(down));
        files->localSide()->navigate(down);
        QTRY_COMPARE_WITH_TIMEOUT(files->localSide()->path(), down, 5000);
        QVERIFY(files->transfers()->start(false, {u"/tmp/"_s + name}, down,
                                          files->localSide()->names(), m_window.get()));
        QTRY_VERIFY_WITH_TIMEOUT(files->localSide()->names().contains(name), 15000);
        QFile back(QDir(down).filePath(name));
        QVERIFY(back.open(QIODevice::ReadOnly));
        QCOMPARE(back.readAll(), QByteArray("uploaded from Termnix\n"));
        snapshot(u"files-tab"_s);
    }

    /// A session whose shell exits stays ended in its tab, with the way to connect again; nothing
    /// connects by itself.
    void exitEndsTheSession()
    {
        Q_EMIT sidebar()->hostActivated(m_web2);
        auto *tab = qobject_cast<app::TerminalTab *>(currentTab());
        QVERIFY(tab);
        QTRY_COMPARE_WITH_TIMEOUT(tab->state(), app::Pane::State::Connected, 15000);
        app::Pane *pane = tab->activePane();
        pane->write("exit\r");
        QTRY_COMPARE_WITH_TIMEOUT(pane->state(), app::Pane::State::Closed, 10000);
        QPushButton *again = nullptr;
        for (QPushButton *b : pane->findChildren<QPushButton *>()) {
            if (b->isVisible() && b->text() == app::Pane::tr("Connect again")) {
                again = b;
            }
        }
        QVERIFY(again);
        QTest::qWait(6000);
        QCOMPARE(pane->state(), app::Pane::State::Closed);
        again->click();
        QTRY_COMPARE_WITH_TIMEOUT(pane->state(), app::Pane::State::Connected, 15000);
        Q_EMIT pane->closeRequested();
    }

    /// Info & status beside the terminal reads the stand over the session's connection, in place
    /// of Files; the keep-alive of the session is turned off and on from its menu.
    void infoBesideTheTerminal()
    {
        Q_EMIT sidebar()->hostActivated(m_web1);
        auto *tab = qobject_cast<app::TerminalTab *>(currentTab());
        QVERIFY(tab);
        QTRY_COMPARE_WITH_TIMEOUT(tab->state(), app::Pane::State::Connected, 15000);
        tab->toggleFiles();
        QVERIFY(tab->filesPanel());
        tab->toggleInfo();
        QVERIFY(!tab->filesPanel());
        app::InfoPanel *panel = tab->infoPanel();
        QVERIFY(panel);
        QTRY_VERIFY_WITH_TIMEOUT(panel->status().has_value(), 15000);
        QCOMPARE(panel->status()->system, u"Linux"_s);
        QVERIFY(!panel->status()->interfaces.isEmpty());
        // The second reading, a second later, gives the CPU use.
        QTRY_VERIFY_WITH_TIMEOUT(panel->cpuUsage() >= 0, 10000);
        snapshot(u"info-panel"_s);

        app::Pane *pane = tab->activePane();
        std::unique_ptr<QMenu> menu;
        const auto entry = [tab, &menu] {
            menu.reset(tab->sessionMenu());
            return menu->findChild<QAction *>(u"keepAlive"_s);
        };
        // A new host has it off.
        QVERIFY(entry() && !entry()->isChecked());
        QCOMPARE(pane->sshConnection()->keepAlive(), 0);
        entry()->trigger();
        QVERIFY(pane->keepAlive());
        QVERIFY(entry()->isChecked());
        QCOMPARE(pane->sshConnection()->keepAlive(), core::DefaultKeepAlive);
        // The saved host keeps its own setting, and so does a tab opened for it.
        QCOMPARE(m_library->host(m_web1)->keepAlive, 0);
        QCOMPARE(pane->host().keepAlive, 0);
        // Closed and opened anew, the session takes the host's setting, as it is saved now.
        pane->disconnectSession();
        QTRY_COMPARE_WITH_TIMEOUT(pane->state(), app::Pane::State::Closed, 5000);
        pane->reconnect();
        QTRY_COMPARE_WITH_TIMEOUT(pane->state(), app::Pane::State::Connected, 15000);
        QCOMPARE(pane->sshConnection()->keepAlive(), 0);
        QVERIFY(!entry()->isChecked());

        // The disks and the virtual interfaces are folded until their titles are clicked, also
        // after the next reading.
        const auto toggle = [panel](const QString &name) {
            return panel->findChildren<QToolButton *>(name).last();
        };
        QVERIFY(panel->findChild<QToolButton *>(u"virtualToggle"_s));
        QSignalSpy readings(panel, &app::InfoPanel::updated);
        const auto bodyShown = [&] {
            QWidget *title = toggle(u"virtualToggle"_s);
            return title->parentWidget()->layout()->itemAt(1)->widget()->isVisible();
        };
        QTRY_VERIFY_WITH_TIMEOUT(panel->cpuUsage() >= 0 && readings.count() > 0, 10000);
        // A reading builds the rows anew; they show once the event loop has run.
        QTRY_VERIFY(toggle(u"virtualToggle"_s)->isVisible());
        QVERIFY(!bodyShown());
        QTest::mouseClick(toggle(u"virtualToggle"_s), Qt::LeftButton);
        QTRY_VERIFY(bodyShown());
        QTest::qWait(50);
        QScrollBar *bar = panel->findChild<QScrollArea *>()->verticalScrollBar();
        bar->setValue(bar->maximum());
        snapshot(u"info-panel-open"_s);
        readings.clear();
        QTRY_VERIFY_WITH_TIMEOUT(readings.count() > 0, 10000);
        QTRY_VERIFY(bodyShown());

        tab->toggleInfo();
        QVERIFY(!tab->infoPanel());
    }

    /// A Files tab from a host's page connects on its own, without a session; quick connect
    /// offers the files of hosts.
    void filesFromThePage()
    {
        Q_EMIT sidebar()->hostClicked(m_web2);
        auto *page = qobject_cast<app::LaunchPage *>(currentTab());
        QVERIFY(page);
        QPushButton *button = nullptr;
        for (QPushButton *b : page->findChildren<QPushButton *>()) {
            if (b->text() == app::LaunchPage::tr("Files")) {
                button = b;
            }
        }
        QVERIFY(button && button->isVisible());
        button->click();
        auto *files = qobject_cast<app::FilesTab *>(currentTab());
        QVERIFY(files);
        QTRY_COMPARE_WITH_TIMEOUT(files->state(), app::Pane::State::Connected, 15000);
        QTRY_VERIFY_WITH_TIMEOUT(files->remoteSide()->path().startsWith(u"/home/"), 10000);
        QVERIFY(tabs()->tabText(tabs()->currentIndex()).contains(u"web-02"_s));

        for (QShortcut *shortcut : m_window->findChildren<QShortcut *>()) {
            if (shortcut->key() == QKeySequence(u"Ctrl+Shift+K"_s)) {
                Q_EMIT shortcut->activated();
            }
        }
        auto *palette = m_window->findChild<app::QuickConnect *>();
        QVERIFY(palette);
        QTRY_VERIFY(palette->isVisible());
        snapshot(u"quick-connect-files"_s, palette);
        palette->close();
    }
};

int main(int argc, char **argv)
{
    return runMainWindowTests(argc, argv, {[](int count, char **values) {
                                  TestMainWindowStand tests;
                                  return QTest::qExec(&tests, count, values);
                              }});
}

#include "tst_mainwindow_stand.moc"
