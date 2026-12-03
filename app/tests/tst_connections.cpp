#include "core/SshConnection.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

using core::Connection;

/// Connections without a server that answers; those to one are in tst_connections_stand.cpp.
class TestConnections : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Closing a session, or dropping it, while a server keeps it waiting takes no time, and
    /// nothing comes from it any more.
    void closesWhileConnecting()
    {
        // It accepts connections and never says a word.
        QTcpServer silent;
        QVERIFY(silent.listen(QHostAddress::LocalHost));
        core::SshSettings settings;
        settings.host = QStringLiteral("127.0.0.1");
        settings.port = silent.serverPort();
        settings.useAgent = false;
        QElapsedTimer timer;
        {
            core::SshConnection ssh(settings);
            ssh.open();
            QVERIFY(silent.waitForNewConnection(5000));
            QTRY_COMPARE(ssh.state(), Connection::State::Connecting);
            timer.start();
            ssh.close();
            QVERIFY2(timer.elapsed() < 1000, qPrintable(QString::number(timer.elapsed())));
            QCOMPARE(ssh.state(), Connection::State::Closed);
            // Opened again at once, it is another session.
            const QSignalSpy states(&ssh, &Connection::stateChanged);
            ssh.open();
            QTRY_COMPARE(ssh.state(), Connection::State::Connecting);
            // The first worker sees its server go; its failure is no longer this session's.
            delete silent.nextPendingConnection();
            QTest::qWait(300);
            QCOMPARE(ssh.state(), Connection::State::Connecting);
            QCOMPARE(states.count(), 1);
            timer.start();
        }
        QVERIFY2(timer.elapsed() < 1000, qPrintable(QString::number(timer.elapsed())));
    }
};

QTEST_MAIN(TestConnections)
#include "tst_connections.moc"
