#include "terminal/TerminalView.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTest>
#include <QWheelEvent>

using terminal::TerminalView;

namespace {

/// The XKB keycode of an evdev code.
constexpr quint32 xkb(quint32 evdev)
{
    return evdev + 8;
}

/// Sends a key press with a scan code to a view and returns what the view sent.
QByteArray press(TerminalView &view, int key, Qt::KeyboardModifiers mods, const QString &text,
                 quint32 scanCode)
{
    QSignalSpy spy(&view, &TerminalView::dataToSend);
    QKeyEvent event(QEvent::KeyPress, key, mods, scanCode, 0, 0, text);
    QCoreApplication::sendEvent(&view, &event);
    QByteArray out;
    for (const QList<QVariant> &args : spy) {
        out += args.at(0).toByteArray();
    }
    return out;
}

/// Turns the mouse wheel over a view; a notch is 120.
void wheel(TerminalView &view, int angle)
{
    const QPointF at(20, 20);
    QWheelEvent event(at, view.viewport()->mapToGlobal(at), QPoint(), QPoint(0, angle),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(view.viewport(), &event);
}

} // namespace

/// Tests of the terminal view: emulation, input encoding and size.
class TestTerminal : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Text with colours and Cyrillic appears on the screen without the escape sequences.
    void feedShowsText()
    {
        TerminalView view;
        view.resize(640, 400);
        view.feed("Hello, \x1b[1;32mworld\x1b[0m!\r\n");
        view.feed(QStringLiteral("Привет, мир\r\n").toUtf8());
        const QString text = view.screenText();
        QVERIFY2(text.contains(QStringLiteral("Hello, world!")), qPrintable(text));
        QVERIFY2(text.contains(QStringLiteral("Привет, мир")), qPrintable(text));
    }

    /// A UTF-8 sequence split between two writes is decoded as one character.
    void splitUtf8()
    {
        TerminalView view;
        const QByteArray word = QStringLiteral("ёж").toUtf8();
        view.feed(word.left(1));
        view.feed(word.mid(1));
        QVERIFY(view.screenText().contains(QStringLiteral("ёж")));
    }

    /// Typed text goes out as UTF-8, also for Russian letters.
    void typingSendsText()
    {
        TerminalView view;
        QCOMPARE(press(view, Qt::Key_L, Qt::NoModifier, QStringLiteral("l"), xkb(38)),
                 QByteArray("l"));
        QCOMPARE(press(view, 0x0434, Qt::NoModifier, QStringLiteral("д"), xkb(38)),
                 QStringLiteral("д").toUtf8());
    }

    /// Ctrl+C sends ETX from the physical key, whatever layout produced the event.
    void controlKeysFollowThePhysicalKey()
    {
        TerminalView view;
        QCOMPARE(press(view, Qt::Key_C, Qt::ControlModifier, QString(QChar(3)), xkb(46)),
                 QByteArray("\x03"));
        // Russian layout: the key reports Cyrillic "es", the terminal still sends ETX.
        QCOMPARE(press(view, 0x0441, Qt::ControlModifier, QString(QChar(3)), xkb(46)),
                 QByteArray("\x03"));
    }

    /// Special keys send their sequences, following the cursor key mode.
    void specialKeys()
    {
        TerminalView view;
        QCOMPARE(press(view, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"), xkb(28)),
                 QByteArray("\r"));
        QCOMPARE(press(view, Qt::Key_Up, Qt::NoModifier, {}, xkb(103)), QByteArray("\x1b[A"));
        view.feed("\x1b[?1h"); // application cursor keys, as vim and less ask
        QCOMPARE(press(view, Qt::Key_Up, Qt::NoModifier, {}, xkb(103)), QByteArray("\x1bOA"));
        QCOMPARE(press(view, Qt::Key_F1, Qt::NoModifier, {}, xkb(59)), QByteArray("\x1bOP"));
        QCOMPARE(press(view, Qt::Key_Backspace, Qt::NoModifier, QStringLiteral("\b"), xkb(14)),
                 QByteArray("\x7f"));
    }

    /// Resizing the widget resizes the grid and reports it.
    void resizeReportsGridSize()
    {
        TerminalView view;
        QSignalSpy spy(&view, &TerminalView::gridSizeChanged);
        view.resize(800, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QVERIFY(spy.count() >= 1);
        const QList<QVariant> &last = spy.last();
        QCOMPARE(last.at(0).toInt(), view.columns());
        QCOMPARE(last.at(1).toInt(), view.rows());
        QVERIFY(view.columns() > 20);
        QVERIFY(view.rows() > 5);
    }

    /// The terminal answers a device status query through reportToSend, apart from typed input.
    void answersQueries()
    {
        TerminalView view;
        const QSignalSpy typed(&view, &TerminalView::dataToSend);
        QSignalSpy spy(&view, &TerminalView::reportToSend);
        view.feed("\x1b[6n"); // where is the cursor?
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toByteArray(), QByteArray("\x1b[1;1R"));
        QVERIFY(typed.isEmpty());
    }

    /// Focus, mouse and wheel reports are no typed input either.
    void reports()
    {
        TerminalView view;
        view.resize(640, 400);
        const QSignalSpy typed(&view, &TerminalView::dataToSend);
        const QSignalSpy reports(&view, &TerminalView::reportToSend);
        view.feed("\x1b[?1004h\x1b[?1000h\x1b[?1006h");
        QFocusEvent focus(QEvent::FocusIn);
        QCoreApplication::sendEvent(&view, &focus);
        QCOMPARE(reports.count(), 1);
        QTest::mouseClick(view.viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(20, 20));
        QCOMPARE(reports.count(), 3);
        wheel(view, 120);
        QCOMPARE(reports.count(), 4);
        // Without mouse tracking the wheel stands for arrow keys on the alternate screen.
        view.feed("\x1b[?1000l\x1b[?1049h");
        wheel(view, 120);
        QCOMPARE(reports.count(), 5);
        QCOMPARE(reports.last().at(0).toByteArray(), QByteArray("\x1b[A\x1b[A\x1b[A"));
        QVERIFY(typed.isEmpty());
    }

    /// Small turns of the wheel, as a touchpad sends them, add up to notches; turning back starts
    /// anew.
    void smallWheelTurns()
    {
        TerminalView view;
        view.resize(640, 200);
        for (int i = 0; i < 100; ++i) {
            view.feed("line\r\n");
        }
        const QScrollBar *bar = view.verticalScrollBar();
        const int bottom = bar->value();
        for (int i = 0; i < 7; ++i) {
            wheel(view, 30);
        }
        QCOMPARE(bar->value(), bottom - 3);
        wheel(view, -30);
        wheel(view, 30);
        QCOMPARE(bar->value(), bottom - 3);
        for (int i = 0; i < 3; ++i) {
            wheel(view, 30);
        }
        QCOMPARE(bar->value(), bottom - 6);
    }

    /// Text with any line break is asked about before it is pasted; text of one line is not.
    void pasteConfirmation()
    {
        TerminalView view;
        int asked = 0;
        view.setPasteConfirmation([&asked](const QString &) {
            ++asked;
            return false;
        });
        const QSignalSpy sent(&view, &TerminalView::dataToSend);
        for (const char *text : {"a\nb", "ls\r", "a\r\nb"}) {
            QGuiApplication::clipboard()->setText(QString::fromLatin1(text));
            view.paste();
        }
        QCOMPARE(asked, 3);
        QVERIFY(sent.isEmpty());
        QGuiApplication::clipboard()->setText(QStringLiteral("ls"));
        view.paste();
        QCOMPARE(asked, 3);
        QCOMPARE(sent.count(), 1);
    }

    /// The blinking setting makes the terminal's cursor blink (mode 12), as DECRQM reports.
    void cursorBlinks()
    {
        TerminalView view;
        QSignalSpy spy(&view, &TerminalView::reportToSend);
        view.setCursorBlinking(true);
        view.feed("\x1b[?12$p");
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toByteArray(), QByteArray("\x1b[?12;1$y"));
        view.setCursorBlinking(false);
        view.feed("\x1b[?12$p");
        QCOMPARE(spy.count(), 2);
        QCOMPARE(spy.at(1).at(0).toByteArray(), QByteArray("\x1b[?12;2$y"));
    }

    /// Painting the screen with styles, wide characters and the cursor does not fail.
    void paints()
    {
        TerminalView view;
        view.resize(400, 200);
        view.feed("\x1b[7minverse\x1b[0m \x1b[4munder\x1b[0m ");
        view.feed(QStringLiteral("日本 ✓\r\n").toUtf8());
        QImage image(view.size(), QImage::Format_ARGB32);
        view.render(&image);
        QVERIFY(!image.isNull());
    }

    /// The search finds text on the screen and in the scrollback, in any ASCII case, steps
    /// through the matches around both ends, highlights them, and stops when emptied.
    void search()
    {
        TerminalView view;
        view.resize(640, 200);
        view.feed("first needle\r\n");
        for (int i = 0; i < 40; ++i) {
            view.feed("filler line\r\n");
        }
        view.feed("second NEEDLE and needle\r\n");
        QSignalSpy changed(&view, &TerminalView::searchChanged);
        view.setSearchText(QStringLiteral("needle"));
        QVERIFY(changed.count() >= 1);
        QCOMPARE(view.searchMatches(), 3);
        QCOMPARE(view.searchSelected(), -1);
        QVERIFY(view.searchNext(false));
        QCOMPARE(view.searchSelected(), 0);
        QVERIFY(view.searchNext(false));
        QVERIFY(view.searchNext(false));
        QCOMPARE(view.searchSelected(), 2);
        // Past the oldest match it wraps to the newest; back from there to the oldest.
        QVERIFY(view.searchNext(false));
        QCOMPARE(view.searchSelected(), 0);
        QVERIFY(view.searchNext(true));
        QCOMPARE(view.searchSelected(), 2);
        QImage image(view.size(), QImage::Format_ARGB32);
        view.render(&image);
        QVERIFY(!image.isNull());

        // New output is found shortly after it arrives.
        view.feed("third needle\r\n");
        QTRY_COMPARE(view.searchMatches(), 4);
        view.setSearchText(QStringLiteral("nothing like it"));
        QCOMPARE(view.searchMatches(), 0);
        QVERIFY(!view.searchNext(false));
        view.setSearchText(QString());
        QCOMPARE(view.searchMatches(), 0);
    }

    /// Clearing the scrollback drops the matches in it; a reset clears the screen too.
    void clearAndReset()
    {
        TerminalView view;
        view.resize(640, 200);
        view.feed("old needle\r\n");
        for (int i = 0; i < 40; ++i) {
            view.feed("filler line\r\n");
        }
        view.feed("new needle\r\n");
        view.setSearchText(QStringLiteral("needle"));
        QCOMPARE(view.searchMatches(), 2);
        view.clearScrollback();
        QCOMPARE(view.searchMatches(), 1);
        view.reset();
        QVERIFY(!view.screenText().contains(QStringLiteral("needle")));
        QCOMPARE(view.searchMatches(), 0);
    }

    /// The right button asks for a menu, unless the program takes the mouse; with Shift it asks in
    /// any case. Select all takes the scrollback too.
    void rightButtonMenu()
    {
        TerminalView view;
        view.resize(600, 300);
        view.feed("first line\r\nlast line");
        QSignalSpy menu(&view, &TerminalView::menuRequested);
        QSignalSpy reports(&view, &TerminalView::reportToSend);
        QTest::mouseClick(view.viewport(), Qt::RightButton, {}, QPoint(20, 20));
        QCOMPARE(menu.count(), 1);
        QCOMPARE(reports.count(), 0);
        view.feed("\x1b[?1000h");
        QTest::mouseClick(view.viewport(), Qt::RightButton, {}, QPoint(20, 20));
        QCOMPARE(menu.count(), 1);
        QVERIFY(reports.count() > 0);
        QTest::mouseClick(view.viewport(), Qt::RightButton, Qt::ShiftModifier, QPoint(20, 20));
        QCOMPARE(menu.count(), 2);
        view.selectAll();
        QVERIFY(view.selectedText().contains(QStringLiteral("first line")));
        QVERIFY(view.selectedText().contains(QStringLiteral("last line")));
    }

    /// Changed copy and paste keys copy and paste; the old ones go to the program.
    void copyPasteKeys()
    {
        TerminalView view;
        TerminalView::setCopyPasteKeys(QKeyCombination(Qt::ControlModifier, Qt::Key_Insert),
                                       QKeyCombination(Qt::ShiftModifier, Qt::Key_Insert));
        view.feed("copy me\r\n");
        QGuiApplication::clipboard()->setText(QStringLiteral("pasted"));
        QVERIFY(
            press(view, Qt::Key_Insert, Qt::ShiftModifier, QString(), xkb(110)).contains("pasted"));
        TerminalView::setCopyPasteKeys(
            QKeyCombination(Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_C),
            QKeyCombination(Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_V));
        QVERIFY(press(view, Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier, QString(), xkb(47))
                    .contains("pasted"));
    }
};

QTEST_MAIN(TestTerminal)
#include "tst_terminal.moc"
