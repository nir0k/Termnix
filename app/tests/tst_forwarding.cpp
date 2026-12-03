#include "core/Model.h"
#include "core/Socks.h"
#include "core/SshForwarding.h"

#include <QElapsedTimer>
#include <QTcpServer>
#include <QTest>

#include <arpa/inet.h>
#include <array>
#include <cerrno>
#include <netinet/in.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace Qt::StringLiterals;
using core::SocksHandshake;

/// Tests of port forwarding that need no server: the SOCKS5 handshake of dynamic rules, the rules
/// as stored and shown, and a listening socket when the system has no room for a connection.
class TestForwarding : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// A client offering no authentication gets it, then a CONNECT to a domain name is read,
    /// with the bytes it sent early kept for the connection.
    void socksDomainName()
    {
        SocksHandshake socks;
        QCOMPARE(socks.feed(QByteArray("\x05\x02\x02\x00", 4)), QByteArray("\x05\x00", 2));
        QCOMPARE(socks.state(), SocksHandshake::State::Request);
        const QByteArray request = QByteArray("\x05\x01\x00\x03\x0b", 5) + "example.org" +
                                   QByteArray("\x01\xbb", 2) + "early";
        QVERIFY(socks.feed(request).isEmpty());
        QCOMPARE(socks.state(), SocksHandshake::State::Done);
        QCOMPARE(socks.host(), u"example.org"_s);
        QCOMPARE(socks.port(), quint16(443));
        QCOMPARE(socks.rest(), QByteArray("early"));
    }

    /// Greeting and request may come in one piece or byte by byte; IPv4 and IPv6 addresses are
    /// read as text.
    void socksPiecesAndAddresses()
    {
        SocksHandshake v4;
        const QByteArray all = QByteArray("\x05\x01\x00", 3) +
                               QByteArray("\x05\x01\x00\x01\x0a\x00\x00\x05\x00\x16", 10);
        QByteArray answers;
        for (const char c : all) {
            answers += v4.feed(QByteArray(1, c));
        }
        QCOMPARE(answers, QByteArray("\x05\x00", 2));
        QCOMPARE(v4.state(), SocksHandshake::State::Done);
        QCOMPARE(v4.host(), u"10.0.0.5"_s);
        QCOMPARE(v4.port(), quint16(22));

        SocksHandshake v6;
        QByteArray request = QByteArray("\x05\x01\x00\x05\x01\x00\x04", 7);
        request += QByteArray(15, '\0') + QByteArray(1, '\x01') + QByteArray("\x00\x50", 2);
        QCOMPARE(v6.feed(request), QByteArray("\x05\x00", 2));
        QCOMPARE(v6.host(), u"::1"_s);
        QCOMPARE(v6.port(), quint16(80));
    }

    /// What is not supported is refused with the right answer: authentication only, another
    /// command, another address type, another protocol version.
    void socksRefusals()
    {
        SocksHandshake auth;
        QCOMPARE(auth.feed(QByteArray("\x05\x01\x02", 3)), QByteArray("\x05\xff", 2));
        QCOMPARE(auth.state(), SocksHandshake::State::Failed);

        SocksHandshake bind;
        bind.feed(QByteArray("\x05\x01\x00", 3));
        QCOMPARE(bind.feed(QByteArray("\x05\x02\x00\x01\x7f\x00\x00\x01\x00\x50", 10)),
                 SocksHandshake::reply(SocksHandshake::CommandNotSupported));
        QCOMPARE(bind.state(), SocksHandshake::State::Failed);

        SocksHandshake type;
        type.feed(QByteArray("\x05\x01\x00", 3));
        QCOMPARE(type.feed(QByteArray("\x05\x01\x00\x09\x00", 5)),
                 SocksHandshake::reply(SocksHandshake::AddressTypeNotSupported));

        SocksHandshake socks4;
        QVERIFY(socks4.feed(QByteArray("\x04\x01\x00\x50", 4)).isEmpty());
        QCOMPARE(socks4.state(), SocksHandshake::State::Failed);
    }

    /// Rules survive the library's JSON and are shown as OpenSSH writes them.
    void rules()
    {
        const QList<core::Forward> rules{
            {.type = core::Forward::Type::Local,
             .bindAddress = u"127.0.0.1"_s,
             .bindPort = 8080,
             .destHost = u"db.internal"_s,
             .destPort = 5432},
            {.type = core::Forward::Type::Remote,
             .bindAddress = QString(),
             .bindPort = 9000,
             .destHost = u"::1"_s,
             .destPort = 3000},
            {.type = core::Forward::Type::Dynamic,
             .bindAddress = u"0.0.0.0"_s,
             .bindPort = 1080,
             .destHost = QString(),
             .destPort = 0},
        };
        QCOMPARE(core::forwardsFromJson(core::forwardsToJson(rules)), rules);
        QVERIFY(core::forwardsToJson({}).isEmpty());
        QVERIFY(core::forwardsFromJson(QString()).isEmpty());
        QCOMPARE(core::forwardText(rules.at(0)), u"L 127.0.0.1:8080 → db.internal:5432"_s);
        QCOMPARE(core::forwardText(rules.at(1)), u"R localhost:9000 → [::1]:3000"_s);
        QCOMPARE(core::forwardText(rules.at(2)), u"D 0.0.0.0:1080 (SOCKS5)"_s);
        // A rule without a valid port is left out.
        QVERIFY(core::forwardsFromJson(uR"([{"type":"local","bindPort":0}])"_s).isEmpty());
    }

    /// Without a free descriptor for a connection the loop rests instead of turning without end,
    /// and the connection is taken once there is one.
    void noRoomForConnections()
    {
        QTcpServer probe;
        QVERIFY(probe.listen(QHostAddress::LocalHost));
        const quint16 port = probe.serverPort();
        probe.close();
        ssh_session session = ssh_new();
        ssh_event event = ssh_event_new();
        // Something to wait on beside the listening socket, as a session's loop has.
        const int wake = ::eventfd(0, EFD_CLOEXEC);
        ssh_event_add_fd(event, wake, POLLIN, [](socket_t, int, void *) { return 0; }, nullptr);
        const int client = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        rlimit limit{};
        QCOMPARE(getrlimit(RLIMIT_NOFILE, &limit), 0);
        {
            core::SshForwarding forwarding(session, event);
            const core::ForwardingReport report =
                forwarding.start({{.type = core::Forward::Type::Dynamic,
                                   .bindAddress = u"127.0.0.1"_s,
                                   .bindPort = port,
                                   .destHost = QString(),
                                   .destPort = 0}});
            QCOMPARE(report.opened.size(), 1);
            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_port = htons(port);
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            // Without blocking: the connection may be on its way still.
            QVERIFY(::connect(client, reinterpret_cast<const sockaddr *>(&address),
                              sizeof(address)) == 0 ||
                    errno == EINPROGRESS);

            // No descriptor above the last one in use.
            const int next = ::dup(client);
            ::close(next);
            const rlimit full{.rlim_cur = static_cast<rlim_t>(next), .rlim_max = limit.rlim_max};
            QCOMPARE(setrlimit(RLIMIT_NOFILE, &full), 0);
            int turns = 0;
            QElapsedTimer timer;
            for (timer.start(); timer.elapsed() < 500; ++turns) {
                ssh_event_dopoll(event, 50);
                forwarding.step();
            }
            QCOMPARE(setrlimit(RLIMIT_NOFILE, &limit), 0);
            QVERIFY2(turns < 100, qPrintable(QString::number(turns)));

            const QByteArray greeting("\x05\x01\x00", 3);
            QCOMPARE(::send(client, greeting.constData(), 3, MSG_NOSIGNAL), ssize_t(3));
            std::array<char, 8> answer{};
            ssize_t got = -1;
            for (timer.start(); got < 0 && timer.elapsed() < 5000;) {
                ssh_event_dopoll(event, 50);
                forwarding.step();
                got = ::recv(client, answer.data(), answer.size(), 0);
            }
            QCOMPARE(QByteArray(answer.data(), got), QByteArray("\x05\x00", 2));
        }
        ::close(client);
        ssh_event_remove_fd(event, wake);
        ::close(wake);
        ssh_event_free(event);
        ssh_free(session);
    }
};

QTEST_GUILESS_MAIN(TestForwarding)
#include "tst_forwarding.moc"
