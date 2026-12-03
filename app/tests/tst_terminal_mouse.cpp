#include "terminal/TerminalView.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;
using terminal::RightButton;
using terminal::TerminalView;

namespace {

/// Returns the middle of a cell of the viewport.
QPoint cell(const TerminalView &view, int column, int row)
{
    const int width = view.viewport()->width() / view.columns();
    const int height = view.viewport()->height() / view.rows();
    return {(column * width) + (width / 2), (row * height) + (height / 2)};
}

/// Returns everything a signal with one byte array carried.
QByteArray joined(const QSignalSpy &spy)
{
    QByteArray all;
    for (const QList<QVariant> &args : spy) {
        all += args.at(0).toByteArray();
    }
    return all;
}

} // namespace

/// Tests of the terminal's links, mouse buttons, margins and background.
class TestTerminalMouse : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Addresses in the text are links, without the punctuation around them; other words are not.
    void addressesInText()
    {
        TerminalView view;
        view.resize(900, 400);
        view.feed(
            "see (https://example.org/a_(b)/c?x=1), or mailto:me@example.org. file:///etc\r\n");
        QCOMPARE(view.linkAt(cell(view, 10, 0)), QUrl(u"https://example.org/a_(b)/c?x=1"_s));
        QCOMPARE(view.linkAt(cell(view, 45, 0)), QUrl(u"mailto:me@example.org"_s));
        for (const int column : {1, 4, 37, 70}) {
            QVERIFY2(!view.linkAt(cell(view, column, 0)).isValid(),
                     qPrintable(QString::number(column)));
        }
        QVERIFY(!view.linkAt(cell(view, 10, 5)).isValid());
        QVERIFY(!view.linkAt({-5, -5}).isValid());
    }

    /// An address that wraps is one link on every row it takes.
    void wrappedAddress()
    {
        TerminalView view;
        view.resize(400, 400);
        const QString address = u"https://example.org/"_s + QString(view.columns(), u'a');
        view.feed(address.toUtf8() + "\r\n");
        QCOMPARE(view.linkAt(cell(view, 3, 0)), QUrl(address));
        QCOMPARE(view.linkAt(cell(view, 3, 1)), QUrl(address));
    }

    /// A program's own link (OSC 8) opens what it names, if that is a web or mail address.
    void programLinks()
    {
        TerminalView view;
        view.resize(640, 400);
        view.feed("\x1b]8;;https://example.org/x\x1b\\docs\x1b]8;;\x1b\\ "
                  "\x1b]8;;file:///etc/passwd\x1b\\file\x1b]8;;\x1b\\\r\n");
        QCOMPARE(view.linkAt(cell(view, 1, 0)), QUrl(u"https://example.org/x"_s));
        QVERIFY(!view.linkAt(cell(view, 6, 0)).isValid());
    }

    /// Ctrl with a click opens a link, also where a program tracks the mouse; a click alone does
    /// not.
    void clickOnALink()
    {
        TerminalView view;
        view.resize(640, 400);
        view.show();
        view.feed("https://example.org\r\n");
        const QSignalSpy opened(&view, &TerminalView::linkActivated);
        QTest::mouseClick(view.viewport(), Qt::LeftButton, Qt::NoModifier, cell(view, 3, 0));
        QCOMPARE(opened.count(), 0);
        QTest::mouseClick(view.viewport(), Qt::LeftButton, Qt::ControlModifier, cell(view, 3, 0));
        QCOMPARE(opened.count(), 1);
        view.feed("\x1b[?1000h\x1b[?1006h");
        QTest::mouseClick(view.viewport(), Qt::LeftButton, Qt::ControlModifier, cell(view, 3, 0));
        QCOMPARE(opened.count(), 2);
    }

    /// Moving the mouse without a button is reported only to a program that asked for it.
    void hoverReports()
    {
        for (const auto &[mode, reported] : {std::pair{QByteArray("\x1b[?1000h"), false},
                                             {QByteArray("\x1b[?1002h"), false},
                                             {QByteArray("\x1b[?1003h"), true}}) {
            TerminalView view;
            view.resize(640, 400);
            view.show();
            view.feed(mode + "\x1b[?1006h");
            const QSignalSpy reports(&view, &TerminalView::reportToSend);
            QMouseEvent move(QEvent::MouseMove, cell(view, 5, 3),
                             view.viewport()->mapToGlobal(cell(view, 5, 3)), Qt::NoButton,
                             Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(view.viewport(), &move);
            QCOMPARE(!joined(reports).isEmpty(), reported);
        }
    }

    /// The right button does what it is set to; with Shift it always asks for the menu.
    void rightButton()
    {
        TerminalView view;
        view.resize(640, 400);
        view.show();
        view.feed("word\r\n");
        const QSignalSpy menus(&view, &TerminalView::menuRequested);
        QSignalSpy sent(&view, &TerminalView::dataToSend);
        QGuiApplication::clipboard()->setText(u"pasted"_s);
        const auto click = [&view](Qt::KeyboardModifiers modifiers) {
            QTest::mouseClick(view.viewport(), Qt::RightButton, modifiers, cell(view, 2, 2));
        };
        click(Qt::NoModifier);
        QCOMPARE(menus.count(), 1);
        QVERIFY(joined(sent).isEmpty());

        view.setRightButton(RightButton::Paste);
        click(Qt::NoModifier);
        QCOMPARE(menus.count(), 1);
        QCOMPARE(joined(sent), QByteArray("pasted"));
        click(Qt::ShiftModifier);
        QCOMPARE(menus.count(), 2);
        sent.clear();

        // A selection is copied and goes; the next click pastes it.
        view.setRightButton(RightButton::CopyOrPaste);
        view.selectAll();
        QVERIFY(!view.selectedText().isEmpty());
        click(Qt::NoModifier);
        QVERIFY(view.selectedText().isEmpty());
        QVERIFY(QGuiApplication::clipboard()->text().contains(u"word"_s));
        QVERIFY(joined(sent).isEmpty());
        QGuiApplication::clipboard()->setText(u"again"_s);
        click(Qt::NoModifier);
        QCOMPARE(joined(sent), QByteArray("again"));
    }

    /// Wider lines and margins leave room for fewer rows and columns.
    void spacingAndMargins()
    {
        TerminalView view;
        view.resize(640, 400);
        view.show();
        const int rows = view.rows();
        const int columns = view.columns();
        view.setLineSpacing(200);
        QVERIFY(view.rows() <= (rows / 2) + 1);
        view.setLineSpacing(100);
        QCOMPARE(view.rows(), rows);
        view.setPadding(60);
        QVERIFY(view.columns() < columns);
        QVERIFY(view.rows() < rows);
        view.setPadding(0);
        QVERIFY(view.columns() >= columns);
    }

    /// The background lets the desktop through only in a translucent window; text stays as it is.
    void opacity()
    {
        for (const bool translucent : {false, true}) {
            QWidget window;
            window.setAttribute(Qt::WA_TranslucentBackground, translucent);
            window.resize(640, 400);
            auto *view = new TerminalView(&window);
            view->resize(640, 400);
            view->setBackgroundOpacity(50);
            QImage image(window.size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            window.render(&image, {}, {}, QWidget::DrawChildren);
            // The margin and the text's area alike.
            for (const QPoint at : {QPoint(2, 2), QPoint(300, 200)}) {
                const int alpha = qAlpha(image.pixel(at));
                QVERIFY2(translucent ? alpha > 100 && alpha < 155 : alpha == 255,
                         qPrintable(QString::number(alpha)));
            }
        }
    }
};

QTEST_MAIN(TestTerminalMouse)
#include "tst_terminal_mouse.moc"
