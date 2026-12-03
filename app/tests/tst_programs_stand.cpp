#include "ConnectionStand.h"
#include "ImmediatePrompter.h"
#include "core/SshConnection.h"
#include "terminal/TerminalView.h"

#include <QDir>
#include <QTest>

/// Full-screen programs over SSH in a terminal view: their screens are checked as text and, when
/// TERMNIX_TEST_SCREENSHOTS names a folder, saved as images for a person to look at.
class TestProgramsStand : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Skips everything when the stand is not used; otherwise opens a terminal on it.
    void initTestCase()
    {
        if (standHost().isEmpty()) {
            QSKIP("TERMNIX_TEST_STAND is not set");
        }
        QVERIFY2(standAnswers(), "The test stand does not answer");
        m_ssh = std::make_unique<core::SshConnection>(standSettings());
        m_ssh->setPrompter(
            immediatePrompter([](const core::Prompt &) { return QStringLiteral("yes"); }));
        m_view = std::make_unique<terminal::TerminalView>();
        m_view->resize(1000, 560);
        m_view->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_view.get()));
        connect(m_view.get(), &terminal::TerminalView::dataToSend, m_ssh.get(),
                &core::Connection::write);
        connect(m_view.get(), &terminal::TerminalView::reportToSend, m_ssh.get(),
                &core::Connection::write);
        connect(m_view.get(), &terminal::TerminalView::gridSizeChanged, m_ssh.get(),
                &core::Connection::resize);
        connect(m_ssh.get(), &core::Connection::received, m_view.get(),
                [this](const QByteArray &bytes) { m_view->feed(bytes); });
        m_ssh->resize(m_view->columns(), m_view->rows(), 0, 0);
        m_ssh->open();
        QTRY_COMPARE_WITH_TIMEOUT(m_ssh->state(), core::Connection::State::Connected, 15000);
        QVERIFY(waitFor(QStringLiteral("$")));
    }

    void cleanupTestCase()
    {
        if (m_ssh) {
            m_ssh->close();
        }
    }

    /// The shell shows Cyrillic and colours from ls.
    void shell()
    {
        type("cat README.txt; ls --color=always / | head -3\r");
        QVERIFY2(waitFor(QStringLiteral("Привет из стенда")), qPrintable(m_view->screenText()));
        snapshot(QStringLiteral("shell"));
    }

    /// htop draws its meters and process list, and quits with q.
    void htop()
    {
        type("htop\r");
        QVERIFY2(waitFor(QStringLiteral("Load average")), qPrintable(m_view->screenText()));
        QTest::qWait(800);
        snapshot(QStringLiteral("htop"));
        type("q");
        QVERIFY(backToShell(QStringLiteral("htop")));
    }

    /// vim opens a file on the alternate screen and leaves it with :q.
    void vim()
    {
        type("vim README.txt\r");
        QVERIFY2(waitFor(QStringLiteral("\"README.txt\"")), qPrintable(m_view->screenText()));
        snapshot(QStringLiteral("vim"));
        type("\x1b:q!\r");
        QVERIFY(backToShell(QStringLiteral("vim")));
    }

    /// Midnight Commander draws its panels with line-drawing characters and leaves with F10.
    void mc()
    {
        type("mc\r");
        QVERIFY2(waitFor(QStringLiteral("Left")), qPrintable(m_view->screenText()));
        QTest::qWait(800);
        snapshot(QStringLiteral("mc"));
        type("\x1b[21~"); // F10
        QVERIFY(backToShell(QStringLiteral("mc")));
    }

    /// tmux splits the window into two panes with a status line.
    void tmux()
    {
        type("tmux new-session \\; split-window -h \\; send-keys 'echo pane-two' Enter\r");
        QVERIFY2(waitFor(QStringLiteral("pane-two")), qPrintable(m_view->screenText()));
        QTest::qWait(500);
        snapshot(QStringLiteral("tmux"));
        type("\x02:kill-server\r"); // Ctrl+B : kill-server
        QVERIFY(backToShell(QStringLiteral("tmux")));
    }

private:
    /// Types bytes as the terminal would send them.
    void type(const QByteArray &bytes) { m_ssh->write(bytes); }

    /// Waits until the program has ended and the shell runs commands again: a marker computed by
    /// the shell, which the typed command itself does not contain, appears.
    bool backToShell(const QString &name)
    {
        // A program that is still closing may swallow the first marker, so it is typed again.
        for (int attempt = 0; attempt < 3; ++attempt) {
            type(QStringLiteral("echo back-$((1+1))-%1\r").arg(name).toUtf8());
            if (waitFor(QStringLiteral("back-2-") + name, 3000)) {
                return true;
            }
        }
        return false;
    }

    /// Waits until the screen shows text.
    bool waitFor(const QString &text, int ms = 10000)
    {
        return QTest::qWaitFor([&] { return m_view->screenText().contains(text); }, ms);
    }

    /// Saves the view as an image when screenshots were asked for.
    void snapshot(const QString &name)
    {
        const QString dir = qEnvironmentVariable("TERMNIX_TEST_SCREENSHOTS");
        if (dir.isEmpty()) {
            return;
        }
        QDir().mkpath(dir);
        m_view->grab().save(dir + QLatin1Char('/') + name + QStringLiteral(".png"));
    }

    std::unique_ptr<core::SshConnection> m_ssh;
    std::unique_ptr<terminal::TerminalView> m_view;
};

QTEST_MAIN(TestProgramsStand)
#include "tst_programs_stand.moc"
