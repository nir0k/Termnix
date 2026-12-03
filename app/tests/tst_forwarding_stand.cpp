#include "ConnectionStand.h"
#include "ImmediatePrompter.h"
#include "core/SshConnection.h"

#include <QNetworkProxy>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

using core::Connection;
using namespace Qt::StringLiterals;

namespace {

/// Returns a port on this computer that nothing listens on now.
int freePort()
{
    QTcpServer probe;
    probe.listen(QHostAddress::LocalHost);
    return probe.serverPort();
}

/// Returns a local rule from @p port on this computer to an address as the server reaches it.
core::Forward localRule(int port, const QString &host, int destPort)
{
    return {.type = core::Forward::Type::Local,
            .bindAddress = QStringLiteral("127.0.0.1"),
            .bindPort = port,
            .destHost = host,
            .destPort = destPort};
}

/// Connects a socket, through a proxy when one is given, and returns the first line the server
/// sends; empty when none came.
QByteArray firstLine(const QString &host, int port, const QNetworkProxy &proxy = {})
{
    QTcpSocket socket;
    socket.setProxy(proxy.type() == QNetworkProxy::DefaultProxy ? QNetworkProxy::NoProxy : proxy);
    socket.connectToHost(host, static_cast<quint16>(port));
    if (!socket.waitForConnected(10000)) {
        return {};
    }
    for (int i = 0; i < 100 && !socket.canReadLine(); ++i) {
        socket.waitForReadyRead(100);
    }
    return socket.readLine().trimmed();
}

/// Opens an SSH connection that trusts every host key, and waits until it is connected.
bool openTrusting(core::SshConnection &ssh)
{
    ssh.setPrompter(immediatePrompter(
        [](const core::Prompt &) -> std::optional<QString> { return QStringLiteral("yes"); }));
    ssh.open();
    return QTest::qWaitFor([&] { return ssh.state() == Connection::State::Connected; }, 20000);
}

} // namespace

/// Port forwarding against the test stand of tests/docker-compose.yaml, whose host (such as
/// 127.0.0.1) TERMNIX_TEST_STAND names.
class TestForwardingStand : public QObject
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

    /// A local forward: a port on this computer reaches the inner server through the stand.
    void forwardLocal()
    {
        core::SshSettings settings = standSettings();
        const int port = freePort();
        settings.forwards = {localRule(port, u"inner"_s, 22)};
        core::SshConnection ssh(settings);
        QSignalSpy reported(&ssh, &core::SshConnection::forwardingReported);
        QVERIFY(openTrusting(ssh));
        QTRY_COMPARE_WITH_TIMEOUT(reported.count(), 1, 10000);
        QCOMPARE(reported.first().at(0).toStringList().size(), 1);
        QVERIFY(reported.first().at(1).toStringList().isEmpty());
        // Twice: each connection is a channel of its own.
        for (int i = 0; i < 2; ++i) {
            const QByteArray banner = firstLine(u"127.0.0.1"_s, port);
            QVERIFY2(banner.startsWith("SSH-2.0-"), banner.constData());
        }
        ssh.close();
        // The port is free again once the session ends.
        QTcpServer again;
        QVERIFY(again.listen(QHostAddress::LocalHost, static_cast<quint16>(port)));
    }

    /// A remote forward: a port on the stand comes back to a server of this test, which listens on
    /// IPv4 alone; a name that also has an IPv6 address reaches it too.
    void forwardRemote_data()
    {
        QTest::addColumn<QString>("host");
        QTest::addColumn<int>("bindPort");
        QTest::newRow("address") << u"127.0.0.1"_s << 19000;
        QTest::newRow("name") << u"localhost"_s << 19001;
    }
    void forwardRemote()
    {
        QFETCH(const QString, host);
        QFETCH(const int, bindPort);
        QTcpServer target;
        QVERIFY(target.listen(QHostAddress::LocalHost));
        QByteArray received;
        connect(&target, &QTcpServer::newConnection, &target, [&] {
            QTcpSocket *peer = target.nextPendingConnection();
            connect(peer, &QTcpSocket::readyRead, peer, [&, peer] {
                received += peer->readAll();
                // The greeting's connection ends here, so that nc gives the shell back.
                if (received.endsWith("hello-remote\n")) {
                    peer->disconnectFromHost();
                }
            });
        });
        core::SshSettings settings = standSettings();
        settings.forwards = {{.type = core::Forward::Type::Remote,
                              .bindAddress = QString(),
                              .bindPort = bindPort,
                              .destHost = host,
                              .destPort = target.serverPort()}};
        core::SshConnection ssh(settings);
        QSignalSpy reported(&ssh, &core::SshConnection::forwardingReported);
        QVERIFY(openTrusting(ssh));
        QTRY_COMPARE_WITH_TIMEOUT(reported.count(), 1, 10000);
        QVERIFY2(reported.first().at(1).toStringList().isEmpty(),
                 qPrintable(reported.first().at(1).toStringList().join(u"; "_s)));
        const QByteArray nc = "nc 127.0.0.1 " + QByteArray::number(bindPort) + "\r";
        ssh.write("echo hello-remote | " + nc);
        QTRY_VERIFY_WITH_TIMEOUT(received.contains("hello-remote"), 10000);
        // Megabytes go through whole, the window and the socket holding each other back.
        const qsizetype greeting = received.size();
        ssh.write("head -c 3000000 /dev/zero | " + nc);
        QTRY_COMPARE_WITH_TIMEOUT(received.size() - greeting, qsizetype(3000000), 30000);
        ssh.close();
    }

    /// A dynamic forward: a SOCKS5 client reaches the inner server by name through the stand.
    void forwardDynamic()
    {
        core::SshSettings settings = standSettings();
        const int port = freePort();
        settings.forwards = {{.type = core::Forward::Type::Dynamic,
                              .bindAddress = QString(),
                              .bindPort = port,
                              .destHost = QString(),
                              .destPort = 0}};
        core::SshConnection ssh(settings);
        QVERIFY(openTrusting(ssh));
        const QNetworkProxy socks(QNetworkProxy::Socks5Proxy, u"127.0.0.1"_s,
                                  static_cast<quint16>(port));
        QTest::qWait(200);
        const QByteArray banner = firstLine(u"inner"_s, 22, socks);
        QVERIFY2(banner.startsWith("SSH-2.0-"), banner.constData());
        ssh.close();
    }

    /// A port already taken fails only its rule: the session goes on and says why.
    void forwardPortTaken()
    {
        QTcpServer taken;
        QVERIFY(taken.listen(QHostAddress::LocalHost));
        core::SshSettings settings = standSettings();
        settings.forwards = {localRule(taken.serverPort(), u"inner"_s, 22),
                             localRule(freePort(), u"inner"_s, 22)};
        core::SshConnection ssh(settings);
        QSignalSpy reported(&ssh, &core::SshConnection::forwardingReported);
        Recorder recorder(&ssh);
        QVERIFY(openTrusting(ssh));
        QTRY_COMPARE_WITH_TIMEOUT(reported.count(), 1, 10000);
        QCOMPARE(reported.first().at(0).toStringList().size(), 1);
        QCOMPARE(reported.first().at(1).toStringList().size(), 1);
        ssh.write("echo alive-$((40+2))\r");
        QVERIFY2(recorder.waitFor("alive-42"), recorder.text().constData());
        ssh.close();
    }

    /// Forwarding through a jump host: the rules belong to the host's own session.
    void forwardThroughJumpHost()
    {
        core::SshSettings settings = innerSettings();
        const int port = freePort();
        settings.forwards = {localRule(port, u"localhost"_s, 22)};
        core::SshConnection ssh(settings);
        QVERIFY(openTrusting(ssh));
        QTest::qWait(200);
        const QByteArray banner = firstLine(u"127.0.0.1"_s, port);
        QVERIFY2(banner.startsWith("SSH-2.0-"), banner.constData());
        ssh.close();
    }
};

QTEST_MAIN(TestForwardingStand)
#include "tst_forwarding_stand.moc"
