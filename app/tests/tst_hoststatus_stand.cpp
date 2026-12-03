#include "ConnectionStand.h"
#include "ImmediatePrompter.h"
#include "core/HostStatus.h"
#include "core/SshConnection.h"

#include <QSignalSpy>
#include <QTest>

using core::Connection;
using namespace Qt::StringLiterals;

/// The status of the test stand of tests/docker-compose.yaml, whose host TERMNIX_TEST_STAND names.
class TestHostStatusStand : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Skips everything when the stand is not used.
    void initTestCase()
    {
        if (standHost().isEmpty()) {
            QSKIP("TERMNIX_TEST_STAND is not set");
        }
        QVERIFY2(standAnswers(), "The test stand does not answer");
    }

    /// Commands run beside the shell, which keeps working, and the status of the stand is read.
    void commandsOnTheStand()
    {
        core::SshConnection ssh(standSettings());
        ssh.setPrompter(immediatePrompter(
            [](const core::Prompt &) -> std::optional<QString> { return u"yes"_s; }));
        ssh.open();
        QTRY_COMPARE_WITH_TIMEOUT(ssh.state(), Connection::State::Connected, 20000);
        QByteArray shell;
        connect(&ssh, &Connection::received, this, [&](const QByteArray &b) { shell += b; });
        QSignalSpy finished(&ssh, &core::SshConnection::commandFinished);

        const quint64 echo = ssh.runCommand("echo out; echo err >&2; exit 3");
        const quint64 status = ssh.runCommand(core::hostStatusCommand());
        ssh.write("echo shell-$((6*7))\r");
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 2, 15000);
        QTRY_VERIFY_WITH_TIMEOUT(shell.contains("shell-42"), 10000);
        for (const QList<QVariant> &args : finished) {
            QVERIFY2(args.at(2).toString().isEmpty(), qPrintable(args.at(2).toString()));
            if (args.at(0).toULongLong() == echo) {
                // Only the standard output is kept; the exit status does not fail it.
                QCOMPARE(args.at(1).toByteArray(), QByteArray("out\n"));
            } else {
                QCOMPARE(args.at(0).toULongLong(), status);
                const core::HostStatus s = core::parseHostStatus(args.at(1).toByteArray());
                QVERIFY(!s.hostname.isEmpty());
                QCOMPARE(s.system, u"Linux"_s);
                QVERIFY2(s.distribution.contains(u"Alpine"_s), qPrintable(s.distribution));
                QVERIFY(s.cpuCount > 0);
                QVERIFY(s.cpu.total > 0);
                QVERIFY(s.memoryTotal > 0);
                QVERIFY(!s.filesystems.isEmpty());
                // The container's interface is a virtual one with an address.
                const auto eth0 = std::ranges::find_if(
                    s.interfaces, [](const auto &i) { return i.name == u"eth0"; });
                QVERIFY(eth0 != s.interfaces.end());
                QVERIFY(!eth0->physical);
                QVERIFY(eth0->linked);
                QVERIFY(!eth0->addresses.isEmpty());
            }
        }

        // The keep-alive changes while the session runs, which goes on working.
        QCOMPARE(ssh.keepAlive(), 0);
        ssh.setKeepAlive(1);
        QCOMPARE(ssh.keepAlive(), 1);
        QTest::qWait(2500);
        QCOMPARE(ssh.state(), Connection::State::Connected);
        ssh.setKeepAlive(0);
        ssh.write("echo still-$((5*5))\r");
        QTRY_VERIFY_WITH_TIMEOUT(shell.contains("still-25"), 10000);

        // A command that has not finished fails when the session closes.
        finished.clear();
        const quint64 slow = ssh.runCommand("sleep 20");
        QTest::qWait(500);
        ssh.close();
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000);
        QCOMPARE(finished.at(0).at(0).toULongLong(), slow);
        QVERIFY(!finished.at(0).at(2).toString().isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestHostStatusStand)
#include "tst_hoststatus_stand.moc"
