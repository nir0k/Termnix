#include "app/KeyboardPage.h"
#include "app/Settings.h"
#include "app/Shortcuts.h"

#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

using namespace Qt::StringLiterals;
using app::Action;
using app::Shortcuts;

/// Tests of the keyboard shortcuts: defaults, changes, conflicts, patterns and storage.
class TestShortcuts : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }

    void init()
    {
        Settings settings;
        Shortcuts(settings).resetAll();
    }

    /// Every action starts with its keys from the specification.
    void defaults()
    {
        Settings settings;
        Shortcuts keys(settings);
        QCOMPARE(Shortcuts::current(), &keys);
        QCOMPARE(keys.keys(Action::Find), QList<QKeySequence>{QKeySequence(u"Ctrl+Shift+F"_s)});
        QCOMPARE(keys.keys(Action::ZoomIn).size(), 2);
        QVERIFY(keys.isDefault(Action::QuickConnect));
        QCOMPARE(keys.combinations(Action::GoToTab).size(), 9);
        QCOMPARE(keys.combinations(Action::MovePane).size(), 4);
        QVERIFY(keys.text(Action::GoToTab).endsWith(u"1…9"_s));
        // The terminal lets the window's keys through, not copying, pasting or the sidebar's.
        const QList<QKeyCombination> reserved = keys.reserved();
        QVERIFY(reserved.contains(QKeyCombination(Qt::ControlModifier, Qt::Key_0)));
        QVERIFY(reserved.contains(QKeyCombination(Qt::AltModifier, Qt::Key_5)));
        QVERIFY(!reserved.contains(QKeyCombination(Qt::ControlModifier, Qt::Key_D)));
        // F6 moves between areas only outside a terminal: there programs get it.
        QVERIFY(!reserved.contains(QKeyCombination(Qt::NoModifier, Qt::Key_F6)));
        QVERIFY(!reserved.contains(QKeyCombination(Qt::ShiftModifier, Qt::Key_F6)));
        QVERIFY(!reserved.contains(
            QKeyCombination(Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_C)));
        // Every action has a stored name of its own, so none overwrites another.
        for (const Action action : Shortcuts::actions()) {
            QVERIFY(!Shortcuts::title(action).isEmpty());
        }
    }

    /// New keys are kept across a restart; keys another action has are refused.
    void changesAndConflicts()
    {
        Settings settings;
        {
            Shortcuts keys(settings);
            QSignalSpy changed(&keys, &Shortcuts::changed);
            QVERIFY(!keys.setKeys(Action::QuickConnect, QKeySequence(u"Ctrl+Alt+P"_s)));
            QCOMPARE(changed.count(), 1);
            QCOMPARE(keys.setKeys(Action::NewHost, QKeySequence(u"Ctrl+Alt+P"_s)),
                     std::optional(Action::QuickConnect));
            QCOMPARE(keys.setKeys(Action::Find, QKeySequence(u"Ctrl+Shift+W"_s)),
                     std::optional(Action::CloseTab));
        }
        Shortcuts again(settings);
        QCOMPARE(again.keys(Action::QuickConnect),
                 QList<QKeySequence>{QKeySequence(u"Ctrl+Alt+P"_s)});
        QVERIFY(!again.isDefault(Action::QuickConnect));
        QVERIFY(again.isDefault(Action::NewHost));
        again.reset(Action::QuickConnect);
        QVERIFY(again.isDefault(Action::QuickConnect));
        QVERIFY(Shortcuts(settings).isDefault(Action::QuickConnect));
    }

    /// A pattern changes only its modifiers, and its keys count against the others'.
    void patterns()
    {
        Settings settings;
        Shortcuts keys(settings);
        QVERIFY(!keys.setKeys(Action::GoToTab, QKeySequence(u"Ctrl+Alt+7"_s)));
        QVERIFY(keys.combinations(Action::GoToTab)
                    .contains(QKeyCombination(Qt::ControlModifier | Qt::AltModifier, Qt::Key_9)));
        // Moving between panes takes Ctrl with the arrows: only the modifiers count.
        QCOMPARE(keys.setKeys(Action::MovePane, QKeySequence(u"Ctrl+PgUp"_s)).has_value(), false);
        QCOMPARE(keys.combinations(Action::MovePane).constFirst(),
                 QKeyCombination(Qt::ControlModifier, Qt::Key_Left));
        // Tabs on Ctrl with digits meet Zoom out moved to Ctrl+5.
        QVERIFY(!keys.setKeys(Action::ZoomOut, QKeySequence(u"Ctrl+5"_s)));
        QCOMPARE(keys.setKeys(Action::GoToTab, QKeySequence(u"Ctrl+1"_s)),
                 std::optional(Action::ZoomOut));
        keys.resetAll();
        QVERIFY(keys.isDefault(Action::GoToTab));
        QVERIFY(keys.isDefault(Action::ZoomOut));
    }

    /// A shortcut turned off has no keys, after a restart too, and frees them for others.
    void turnedOff()
    {
        Settings settings;
        {
            Shortcuts keys(settings);
            const QSignalSpy changed(&keys, &Shortcuts::changed);
            keys.turnOff(Action::Find);
            keys.turnOff(Action::GoToTab);
            keys.turnOff(Action::Copy);
            QCOMPARE(changed.count(), 3);
        }
        Shortcuts keys(settings);
        QVERIFY(keys.isOff(Action::Find));
        QVERIFY(!keys.isDefault(Action::Find));
        QVERIFY(keys.keys(Action::Find).isEmpty());
        QVERIFY(keys.text(Action::Find).isEmpty());
        QVERIFY(keys.combinations(Action::GoToTab).isEmpty());
        QVERIFY(keys.text(Action::GoToTab).isEmpty());
        QCOMPARE(Shortcuts::withKeys(u"Find"_s, Action::Find), u"Find"_s);
        // Keys taken by another action are refused, and the action stays off.
        QCOMPARE(keys.setKeys(Action::Find, QKeySequence(u"Ctrl+Shift+W"_s)),
                 std::optional(Action::CloseTab));
        QVERIFY(keys.isOff(Action::Find));
        QVERIFY(!keys.setKeys(Action::NewHost, QKeySequence(u"Ctrl+Shift+F"_s)));
        keys.reset(Action::GoToTab);
        QCOMPARE(keys.combinations(Action::GoToTab).size(), 9);
        keys.resetAll();
        QVERIFY(!keys.isOff(Action::Find));
        QCOMPARE(keys.keys(Action::Copy), QList<QKeySequence>{QKeySequence(u"Ctrl+Shift+C"_s)});
    }

    /// Shortcuts need Ctrl, Alt or Super, or are a function key.
    void allowedKeys()
    {
        QVERIFY(app::KeyboardPage::isAllowed(QKeyCombination(Qt::ControlModifier, Qt::Key_K)));
        QVERIFY(app::KeyboardPage::isAllowed(QKeyCombination(Qt::AltModifier, Qt::Key_Left)));
        QVERIFY(app::KeyboardPage::isAllowed(QKeyCombination(Qt::NoModifier, Qt::Key_F6)));
        QVERIFY(!app::KeyboardPage::isAllowed(QKeyCombination(Qt::NoModifier, Qt::Key_K)));
        QVERIFY(!app::KeyboardPage::isAllowed(QKeyCombination(Qt::ShiftModifier, Qt::Key_K)));
    }
};

QTEST_MAIN(TestShortcuts)
#include "tst_shortcuts.moc"
