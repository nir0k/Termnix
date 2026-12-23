#include "MainWindowTest.h"
#include "app/KeyboardPage.h"
#include "app/Pane.h"
#include "app/QuickConnect.h"
#include "app/SettingsTab.h"
#include "app/SplitParts.h"
#include "app/TerminalTab.h"

#include <QClipboard>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTest>
#include <QToolButton>
#include <QTreeView>

using namespace Qt::StringLiterals;

/// The tools of a session tab: the find bar, the zoom, the session menu, and shortcuts changed
/// in Settings → Keyboard. The session is the serial host's, whose device does not exist: the
/// terminal is fed by the test.
class TestSession : public MainWindowTest
{
    Q_OBJECT

private Q_SLOTS:
    /// The find bar opens with its shortcut, counts and steps through the matches, and closes
    /// with Esc.
    void findBar()
    {
        Q_EMIT sidebar()->hostActivated(m_serial);
        m_tab = qobject_cast<app::TerminalTab *>(currentTab());
        QVERIFY(m_tab && m_tab->activePane());
        app::Pane *pane = m_tab->activePane();
        m_window->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        pane->view()->setFocus();
        pane->view()->feed("alpha needle\r\nbeta needle\r\n");
        QTest::keyClick(pane->view(), Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
        QLineEdit *field = findField(pane);
        QTRY_VERIFY(field && field->isVisible());
        QTest::keyClicks(field, u"needle"_s);
        QTRY_COMPARE(countText(pane), app::Pane::tr("%1 of %2").arg(1).arg(2));
        QTest::keyClick(field, Qt::Key_Return);
        QCOMPARE(countText(pane), app::Pane::tr("%1 of %2").arg(2).arg(2));
        QTest::keyClick(field, Qt::Key_Return, Qt::ShiftModifier);
        QCOMPARE(countText(pane), app::Pane::tr("%1 of %2").arg(1).arg(2));
        snapshot(u"terminal-find"_s);
        QTest::keyClick(field, Qt::Key_Escape);
        QVERIFY(!field->isVisible());
        QCOMPARE(pane->view()->searchMatches(), 0);
    }

    /// Zooming makes the font bigger and the grid narrower; Ctrl+0 gives the size back.
    void zoom()
    {
        app::Pane *pane = m_tab->activePane();
        const int columns = pane->view()->columns();
        QTest::keyClick(pane->view(), Qt::Key_Equal, Qt::ControlModifier);
        QTest::keyClick(pane->view(), Qt::Key_Equal, Qt::ControlModifier);
        QTRY_VERIFY(pane->view()->columns() < columns);
        QTest::keyClick(pane->view(), Qt::Key_Minus, Qt::ControlModifier);
        QTest::keyClick(pane->view(), Qt::Key_0, Qt::ControlModifier);
        QTRY_COMPARE(pane->view()->columns(), columns);
    }

    /// Quick connect takes an address with a port from 1 to 65535, or the protocol's own port;
    /// other numbers make the text no address.
    void quickConnectPorts()
    {
        const auto port = [](const QString &text, core::Protocol protocol) {
            const auto host = app::QuickConnect::parseAddress(text, protocol);
            return host ? host->port : -1;
        };
        QCOMPARE(port(u"root@host"_s, core::Protocol::Ssh), 22);
        QCOMPARE(port(u"host"_s, core::Protocol::Telnet), 23);
        QCOMPARE(port(u"host:1"_s, core::Protocol::Ssh), 1);
        QCOMPARE(port(u"[::1]:65535"_s, core::Protocol::Ssh), 65535);
        QCOMPARE(port(u"host:0"_s, core::Protocol::Ssh), -1);
        QCOMPARE(port(u"host:65536"_s, core::Protocol::Ssh), -1);
        QCOMPARE(port(u"host:99999"_s, core::Protocol::Telnet), -1);
    }

    /// The session menu copies the host's address.
    void sessionMenu()
    {
        QApplication::clipboard()->clear();
        auto *poll = new QTimer(this);
        connect(poll, &QTimer::timeout, poll, [this, poll] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!menu) {
                return;
            }
            snapshot(u"session-menu"_s);
            for (QAction *action : menu->actions()) {
                if (action->text() == app::TerminalTab::tr("Copy address")) {
                    action->trigger();
                }
            }
            menu->close();
            poll->deleteLater();
        });
        poll->start(50);
        for (QToolButton *button : m_tab->findChildren<QToolButton *>()) {
            if (button->toolTip() == app::TerminalTab::tr("More")) {
                button->click();
            }
        }
        QTRY_VERIFY(QApplication::clipboard()->text().startsWith(u"/dev/ttyUSB0"));
    }

    /// A serial session's header shows its line and changes the baud rate of this session only;
    /// The right button opens the terminal's menu; splitting from it adds a pane.
    void terminalMenu()
    {
        auto *tab = qobject_cast<app::TerminalTab *>(currentTab());
        QVERIFY(tab && tab->activePane());
        const auto openMenu = [tab]() -> QMenu * {
            QWidget *screen = tab->activePane()->view()->viewport();
            QTest::mouseClick(screen, Qt::RightButton, {}, QPoint(30, 30));
            return qobject_cast<QMenu *>(QApplication::activePopupWidget());
        };
        const auto entry = [](QMenu *menu, const QString &text) -> QAction * {
            for (QAction *a : menu->actions()) {
                if (a->text() == text) {
                    return a;
                }
            }
            return nullptr;
        };
        QPointer<QMenu> menu = openMenu();
        QVERIFY(menu);
        for (const char *text : {"Copy", "Paste", "Select all", "Find…", "Clear scrollback",
                                 "Split right", "Split down"}) {
            QVERIFY2(entry(menu, app::TerminalTab::tr(text)), text);
        }
        snapshot(u"terminal-menu"_s, menu);
        menu->close();
        QTRY_VERIFY(!menu);
    }

    /// Edit shows a host's editor that is open already, instead of a second one.
    void oneEditorPerHost()
    {
        QWidget *before = currentTab();
        Q_EMIT sidebar()->editHostRequested(m_web2);
        const QWidget *editor = currentTab();
        const int count = tabs()->count();
        tabs()->setCurrentIndex(0);
        Q_EMIT sidebar()->editHostRequested(m_web2);
        QCOMPARE(tabs()->count(), count);
        QCOMPARE(currentTab(), editor);
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
        auto *stack = m_window->findChild<QStackedWidget *>(u"tabPages"_s);
        tabs()->setCurrentIndex(stack->indexOf(before) - 1);
    }

    /// A host with a long name does not widen the editor of another: no label is cut and nothing
    /// scrolls sideways, in a small window too.
    void editorFitsLongNames()
    {
        QWidget *before = currentTab();
        const QSize size = m_window->size();
        core::Host h;
        h.name = QString(90, u'M');
        h.address = u"192.0.2.1"_s;
        const QString id = *m_library->saveHost(h);
        for (const QSize &s : {QSize(1280, 800), QSize(1024, 700)}) {
            m_window->resize(s);
            Q_EMIT sidebar()->editHostRequested(m_web2);
            QTest::qWait(50);
            const auto *scroll = currentTab()->findChild<QScrollArea *>();
            QVERIFY(scroll);
            QCOMPARE(scroll->horizontalScrollBar()->maximum(), 0);
            for (const QLabel *label : currentTab()->findChildren<QLabel *>()) {
                QVERIFY2(!label->isVisible() || label->wordWrap() ||
                             label->width() >= label->sizeHint().width(),
                         qPrintable(label->text()));
            }
            Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
        }
        QVERIFY(m_library->removeHost(id));
        m_window->resize(size);
        auto *stack = m_window->findChild<QStackedWidget *>(u"tabPages"_s);
        tabs()->setCurrentIndex(stack->indexOf(before) - 1);
    }

    /// the saved host keeps its own.
    void serialHeader()
    {
        bool line = false;
        for (QLabel *label : m_tab->findChildren<QLabel *>()) {
            line = line || (label->isVisible() && label->text() == u"/dev/ttyUSB0 · 8N1"_s);
        }
        QVERIFY(line);
        auto *baud = m_tab->findChild<QComboBox *>();
        QVERIFY(baud && baud->isVisible());
        QCOMPARE(baud->currentData().toInt(), 115200);
        const int slow = baud->findData(9600);
        QVERIFY(slow >= 0);
        Q_EMIT baud->activated(slow);
        QCOMPARE(m_tab->activePane()->host().serial.baudRate, 9600);
        QCOMPARE(m_library->host(m_serial)->serial.baudRate, 115200);
        QCOMPARE(baud->currentData().toInt(), 9600);
        // Info & status and the keep-alive belong to SSH sessions.
        for (QToolButton *button : m_tab->findChildren<QToolButton *>()) {
            QVERIFY2(!button->isVisible() || (!button->toolTip().startsWith(u"Keep-alive"_s) &&
                                              !button->toolTip().startsWith(u"Info & status"_s)),
                     qPrintable(button->toolTip()));
        }
    }

    /// F6 and Shift+F6 move the focus between the sidebar and the tab's terminal; in the
    /// terminal F6 belongs to the program.
    void focusAreas()
    {
        auto *tree = sidebar()->findChild<QTreeView *>();
        app::Pane *pane = m_tab->activePane();
        m_window->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        tree->setFocus();
        QTest::keyClick(tree, Qt::Key_F6);
        QTRY_VERIFY(pane->view()->hasFocus());
        QSignalSpy sent(pane->view(), &terminal::TerminalView::dataToSend);
        QTest::keyClick(pane->view(), Qt::Key_F6);
        QVERIFY(pane->view()->hasFocus());
        QCOMPARE(sent.count(), 1);
        QVERIFY(sent.constFirst().constFirst().toByteArray().startsWith("\x1b["));
        // Back from the sidebar there are only two areas: around to the terminal.
        tree->setFocus();
        QTest::keyClick(tree, Qt::Key_F6, Qt::ShiftModifier);
        QTRY_VERIFY(pane->view()->hasFocus());
    }

    /// The terminal's answers belong to its own session: they are not handed on as typed input,
    /// which "Type in all panes" sends to every pane.
    void answersStayInTheSession()
    {
        app::Pane *pane = m_tab->activePane();
        const QSignalSpy input(pane, &app::Pane::input);
        const QSignalSpy reports(pane->view(), &terminal::TerminalView::reportToSend);
        pane->view()->feed("\x1b[6n\x1b[c");
        QCOMPARE(reports.count(), 2);
        QVERIFY(input.isEmpty());
        pane->view()->sendInput("x");
        QCOMPARE(input.count(), 1);
    }

    /// The question before pasting several lines goes with its setting and comes back with it.
    void pasteSetting()
    {
        app::Pane *pane = m_tab->activePane();
        const QSignalSpy input(pane, &app::Pane::input);
        TerminalSettings settings = m_settings->terminal();
        QGuiApplication::clipboard()->setText(u"a\rb"_s);
        settings.warnMultilinePaste = false;
        pane->applySettings(settings);
        pane->view()->paste();
        QCOMPARE(input.count(), 1);
        settings.warnMultilinePaste = true;
        pane->applySettings(settings);
        bool asked = false;
        whenModal<QMessageBox>([&asked](QMessageBox *box) {
            asked = box->text().contains(u'2');
            box->reject();
            return true;
        });
        pane->view()->paste();
        QVERIFY(asked);
        QCOMPARE(input.count(), 1);
        pane->applySettings(m_settings->terminal());
    }

    /// Settings → Keyboard refuses keys another action has and takes free ones; the old keys
    /// stop working and the new ones work at once.
    void changedShortcut()
    {
        Q_EMIT sidebar()->settingsRequested();
        auto *settings = qobject_cast<app::SettingsTab *>(currentTab());
        QVERIFY(settings);
        auto *page = settings->findChild<app::KeyboardPage *>();
        QVERIFY(page);
        settings->findChild<QListWidget *>()->setCurrentRow(7);
        const qsizetype row = app::Shortcuts::actions().indexOf(app::Action::Find);
        app::KeyButton *button = page->findChildren<app::KeyButton *>().at(row);
        button->click();
        QVERIFY(button->isRecording());
        QTest::keyClick(button, Qt::Key_W, Qt::ControlModifier | Qt::ShiftModifier);
        bool refused = false;
        for (QLabel *label : page->findChildren<QLabel *>()) {
            refused =
                refused || label->text().contains(app::Shortcuts::title(app::Action::CloseTab));
        }
        QVERIFY(refused);
        button->click();
        QTest::keyClick(button, Qt::Key_J, Qt::ControlModifier | Qt::AltModifier);
        QCOMPARE(app::Shortcuts::current()->keys(app::Action::Find),
                 QList<QKeySequence>{QKeySequence(u"Ctrl+Alt+J"_s)});
        snapshot(u"settings-keyboard"_s);
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());

        app::Pane *pane = m_tab->activePane();
        m_window->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        pane->view()->setFocus();
        QTest::keyClick(pane->view(), Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
        QVERIFY(!findField(pane)->isVisible());
        QTest::keyClick(pane->view(), Qt::Key_J, Qt::ControlModifier | Qt::AltModifier);
        QTRY_VERIFY(findField(pane)->isVisible());
        QTest::keyClick(findField(pane), Qt::Key_Escape);
        // The tooltips name the keys as they are now.
        const QString keys = QKeySequence(u"Ctrl+Alt+J"_s).toString(QKeySequence::NativeText);
        const std::unique_ptr<QMenu> menu(m_tab->sessionMenu());
        QVERIFY(std::ranges::any_of(menu->actions(), [&keys](const QAction *a) {
            return a->text() == app::TerminalTab::tr("Find…") &&
                   a->shortcut().toString(QKeySequence::NativeText) == keys;
        }));
        app::Shortcuts::current()->resetAll();
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
    }

    /// An empty pane of a split offers the other tabs' sessions; choosing one moves it in, and
    /// its tab closes.
    void sessionIntoEmptyPane()
    {
        Q_EMIT sidebar()->hostActivated(m_serial);
        const QPointer<app::TerminalTab> single = qobject_cast<app::TerminalTab *>(currentTab());
        QVERIFY(single && single->isSingleSession());
        Q_EMIT sidebar()->hostActivated(m_web1);
        auto *split = qobject_cast<app::TerminalTab *>(currentTab());
        QVERIFY(split && split != single);
        const int before = tabs()->count();
        split->setLayoutKey(u"2v"_s);
        auto *empty = split->findChild<app::EmptyPane *>();
        QVERIFY(empty);
        auto *list = empty->findChild<QListWidget *>();
        QListWidgetItem *offered = nullptr;
        // The open tab comes first; the same host is listed again below to connect anew.
        for (int row = 0; row < list->count() && !offered; ++row) {
            if (list->item(row)->text() == single->title()) {
                offered = list->item(row);
            }
        }
        QVERIFY(offered);
        snapshot(u"split-open-tabs"_s);
        // A search keeps the open tabs first too, and leaves out those that do not match.
        auto *search = empty->findChild<QLineEdit *>();
        search->setText(single->title().toUpper());
        QCOMPARE(list->item(0)->text(), app::EmptyPane::tr("Open tabs"));
        QCOMPARE(list->item(1)->text(), single->title());
        search->setText(u"no such host"_s);
        QCOMPARE(list->count(), 0);
        search->clear();
        offered = nullptr;
        for (int row = 0; row < list->count() && !offered; ++row) {
            if (list->item(row)->text() == single->title()) {
                offered = list->item(row);
            }
        }
        QVERIFY(offered);
        Q_EMIT list->itemClicked(offered);
        // The emptied tab leaves the tab bar; it is deleted later.
        QCOMPARE(tabs()->count(), before - 1);
        QVERIFY(!single || single->panes().isEmpty());
        QCOMPARE(split->panes().size(), 2);
        QCOMPARE(split->panes().at(1)->host().id, m_serial);
        // With the stand the host may have connected by now: closing must not wait for an answer.
        const bool confirm = m_settings->confirmCloseSession();
        m_settings->setConfirmCloseSession(false);
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
        m_settings->setConfirmCloseSession(confirm);
    }

    /// A layout with fewer places gives the sessions left over tabs of their own beside the split,
    /// in order; the active one stays, and empty panes go first.
    void splitIntoTabs()
    {
        for (int i = tabs()->count(); i > 0; --i) {
            Q_EMIT tabs()->tabCloseRequested(0);
        }
        QCOMPARE(tabs()->count(), 0);
        Q_EMIT sidebar()->hostActivated(m_serial);
        auto *split = qobject_cast<app::TerminalTab *>(currentTab());
        QVERIFY(split);
        const core::Host host = *m_library->host(m_serial);
        for (const QString &name : {u"second"_s, u"third"_s}) {
            core::Host other = host;
            other.name = name;
            split->addHost(other);
        }
        // A tab after the split, which the new tabs come before.
        Q_EMIT sidebar()->settingsRequested();
        tabs()->setCurrentIndex(0);
        split->setLayoutKey(u"4"_s);
        const QList<app::Pane *> all = split->panes();
        QCOMPARE(all.size(), 3);

        // Four places to three: only the empty pane goes.
        split->setLayoutKey(u"3"_s);
        QCOMPARE(split->panes(), all);
        QCOMPARE(tabs()->count(), 2);

        // To one, with the second one active and maximised.
        Q_EMIT all.at(1)->maximizeRequested();
        QCOMPARE(split->activePane(), all.at(1));
        split->setLayoutKey(u"1"_s);
        QCOMPARE(currentTab(), split);
        QVERIFY(split->isSingleSession());
        QCOMPARE(split->panes(), QList<app::Pane *>{all.at(1)});
        QCOMPARE(tabs()->count(), 4);
        QTest::qWait(50);
        QVERIFY(all.at(1)->isVisible());
        QCOMPARE(tabs()->tabText(0), u"second"_s);
        QCOMPARE(tabs()->tabText(1), host.name);
        QCOMPARE(tabs()->tabText(2), u"third"_s);
        snapshot(u"split-into-tabs"_s);
        for (const auto &[index, pane] : {std::pair{1, all.at(0)}, std::pair{2, all.at(2)}}) {
            tabs()->setCurrentIndex(index);
            auto *own = qobject_cast<app::TerminalTab *>(currentTab());
            QVERIFY(own && own->isSingleSession());
            // The very same session, not one connected anew.
            QCOMPARE(own->activePane(), pane);
            QVERIFY(pane->isVisible());
        }
        // Closing the tab the sessions came from leaves theirs alone.
        Q_EMIT tabs()->tabCloseRequested(0);
        QCOMPARE(tabs()->count(), 3);
        QTest::qWait(50);
        QCOMPARE(tabs()->tabText(0), host.name);
        while (tabs()->count() > 0) {
            Q_EMIT tabs()->tabCloseRequested(0);
        }
    }

private:
    /// Returns the find field of a pane.
    static QLineEdit *findField(app::Pane *pane)
    {
        for (QLineEdit *field : pane->findChildren<QLineEdit *>()) {
            if (field->placeholderText() == app::Pane::tr("Find in the terminal")) {
                return field;
            }
        }
        return nullptr;
    }

    /// Returns what the find bar says about the matches.
    static QString countText(app::Pane *pane)
    {
        QLineEdit *field = findField(pane);
        for (QLabel *label : field->parentWidget()->findChildren<QLabel *>()) {
            if (!label->text().isEmpty()) {
                return label->text();
            }
        }
        return {};
    }

    app::TerminalTab *m_tab = nullptr;
};

int runSessionTests(int argc, char **argv)
{
    TestSession tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "tst_mainwindow_session.moc"
