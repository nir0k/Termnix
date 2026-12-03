#include "ConnectionStand.h"
#include "ImmediatePrompter.h"
#include "core/KeyFile.h"
#include "core/SshConnection.h"
#include "core/TelnetConnection.h"

#include <QFile>
#include <QSignalSpy>
#include <QTest>

#include <tuple>

using core::Connection;
using namespace Qt::StringLiterals;

/// Connections against the test stand of tests/docker-compose.yaml, whose host (such as 127.0.0.1)
/// TERMNIX_TEST_STAND names.
class TestConnectionsStand : public QObject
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

    /// A lost link is told from a shell that exits: it fails the connection.
    void sshLostLink()
    {
        core::SshSettings settings;
        settings.host = standHost();
        settings.port = 2222;
        settings.user = QStringLiteral("termnix");
        settings.password = QStringLiteral("termnix");
        settings.useAgent = false;
        core::SshConnection ssh(settings);
        ssh.setPrompter(
            immediatePrompter([](const core::Prompt &) { return QStringLiteral("yes"); }));
        ssh.open();
        QTRY_COMPARE_WITH_TIMEOUT(ssh.state(), Connection::State::Connected, 15000);
        const QSignalSpy states(&ssh, &Connection::stateChanged);
        // The shell's parent is the server's process for this connection.
        ssh.write("kill -9 $PPID\r");
        QTRY_COMPARE_WITH_TIMEOUT(ssh.state(), Connection::State::Failed, 10000);
        QVERIFY(!states.constLast().at(1).toString().isEmpty());
    }

    /// SSH with a password: a new host key is asked about, the shell runs commands and the pty
    /// has the size the terminal reported.
    void sshPassword()
    {
        core::SshSettings settings;
        settings.host = standHost();
        settings.port = 2222;
        settings.user = QStringLiteral("termnix");
        settings.password = QStringLiteral("termnix");
        settings.useAgent = false;
        core::SshConnection ssh(settings);
        int hostKeyPrompts = 0;
        ssh.setPrompter(
            immediatePrompter([&](const core::Prompt &prompt) -> std::optional<QString> {
                if (prompt.kind == core::Prompt::Kind::NewHostKey) {
                    ++hostKeyPrompts;
                    return QStringLiteral("yes");
                }
                return std::nullopt;
            }));
        Recorder recorder(&ssh);
        ssh.resize(97, 31, 0, 0);
        ssh.open();
        QTRY_COMPARE_WITH_TIMEOUT(ssh.state(), Connection::State::Connected, 15000);
        QCOMPARE(hostKeyPrompts, 1);

        ssh.write("echo ready-$((40+2)); stty size\r");
        QVERIFY2(recorder.waitFor("ready-42"), recorder.text().constData());
        QVERIFY2(recorder.waitFor("31 97"), recorder.text().constData());

        ssh.resize(120, 40, 0, 0);
        ssh.write("stty size\r");
        QVERIFY2(recorder.waitFor("40 120"), recorder.text().constData());

        ssh.write("exit\r");
        QTRY_COMPARE_WITH_TIMEOUT(ssh.state(), Connection::State::Closed, 10000);
    }

    /// SSH through a jump host: the stand reaches the inner server, which has no published port;
    /// each server's key is asked about, the jump host's naming it.
    void sshThroughJumpHost()
    {
        core::SshSettings settings = innerSettings();
        QStringList messages;
        core::SshConnection ssh(settings);
        ssh.setPrompter(
            immediatePrompter([&](const core::Prompt &prompt) -> std::optional<QString> {
                if (prompt.kind == core::Prompt::Kind::NewHostKey) {
                    messages.append(prompt.message);
                    return QStringLiteral("yes");
                }
                return std::nullopt;
            }));
        Recorder recorder(&ssh);
        ssh.open();
        QTRY_COMPARE_WITH_TIMEOUT(ssh.state(), Connection::State::Connected, 20000);
        QCOMPARE(messages.size(), 2);
        QVERIFY2(messages.at(0).contains(u"jump host stand"_s), qPrintable(messages.at(0)));
        QVERIFY2(messages.at(1).contains(u"inner"_s), qPrintable(messages.at(1)));
        ssh.write("echo on-$(hostname)\r");
        QVERIFY2(recorder.waitFor("on-inner"), recorder.text().constData());
        ssh.write("exit\r");
        QTRY_COMPARE_WITH_TIMEOUT(ssh.state(), Connection::State::Closed, 10000);
    }

    /// Two jump hosts in turn: stand, then inner, then the stand again by its inside name.
    void sshThroughTwoJumpHosts()
    {
        core::SshSettings settings = innerSettings();
        // The inner server as the second jump host: the settings' own endpoint part.
        core::SshEndpoint inner = static_cast<const core::SshEndpoint &>(settings);
        inner.jumpName = QStringLiteral("inner");
        settings.jumps.append(inner);
        settings.host = QStringLiteral("stand");
        core::SshConnection ssh(settings);
        int hostKeyPrompts = 0;
        ssh.setPrompter(
            immediatePrompter([&](const core::Prompt &prompt) -> std::optional<QString> {
                hostKeyPrompts += prompt.kind == core::Prompt::Kind::NewHostKey ? 1 : 0;
                return QStringLiteral("yes");
            }));
        Recorder recorder(&ssh);
        ssh.open();
        QTRY_COMPARE_WITH_TIMEOUT(ssh.state(), Connection::State::Connected, 30000);
        QCOMPARE(hostKeyPrompts, 3);
        ssh.write("echo ready-$((40+2))\r");
        QVERIFY2(recorder.waitFor("ready-42"), recorder.text().constData());
        ssh.close();
    }

    /// A jump host that refuses the sign-in fails the connection and says which one it was.
    void sshJumpHostRefused()
    {
        core::SshSettings settings = innerSettings();
        settings.jumps.first().password = QStringLiteral("wrong");
        core::SshConnection ssh(settings);
        ssh.setPrompter(immediatePrompter([](const core::Prompt &prompt) -> std::optional<QString> {
            if (prompt.kind == core::Prompt::Kind::NewHostKey) {
                return QStringLiteral("yes");
            }
            return std::nullopt;
        }));
        QSignalSpy states(&ssh, &Connection::stateChanged);
        ssh.open();
        QTRY_COMPARE_WITH_TIMEOUT(ssh.state(), Connection::State::Failed, 20000);
        const QString message = states.constLast().at(1).toString();
        QVERIFY2(message.contains(u"jump host stand"_s), qPrintable(message));
    }

    /// Closing one session through a jump host leaves another one through it working; libssh's
    /// own ProxyJump would stop both.
    void sshJumpSessionsAreIndependent()
    {
        const auto trustAll = [](const core::Prompt &) -> std::optional<QString> {
            return QStringLiteral("yes");
        };
        core::SshConnection first(innerSettings());
        core::SshConnection second(innerSettings());
        first.setPrompter(immediatePrompter(trustAll));
        second.setPrompter(immediatePrompter(trustAll));
        Recorder recorder(&second);
        first.open();
        second.open();
        QTRY_COMPARE_WITH_TIMEOUT(first.state(), Connection::State::Connected, 20000);
        QTRY_COMPARE_WITH_TIMEOUT(second.state(), Connection::State::Connected, 20000);
        first.close();
        QTest::qWait(500);
        second.write("echo still-$((40+2))\r");
        QVERIFY2(recorder.waitFor("still-42"), recorder.text().constData());
        QCOMPARE(second.state(), Connection::State::Connected);
        second.close();
    }

    /// SSH with a pasted private key as the keychain stores it. TERMNIX_TEST_KEY names a key file
    /// authorized on the stand (TERMNIX_AUTHORIZED_KEYS), TERMNIX_TEST_KEY_PASSPHRASE its
    /// passphrase when it has one.
    void sshPastedKey()
    {
        const QString path = qEnvironmentVariable("TERMNIX_TEST_KEY");
        if (path.isEmpty()) {
            QSKIP("TERMNIX_TEST_KEY is not set");
        }
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        // A clipboard brings indentation and Windows line ends along.
        QByteArray pasted = "  " + file.readAll() + "\n";
        pasted.replace("\n", "\r\n");
        const auto key = core::readKey(pasted, QStringLiteral("pasted"),
                                       qEnvironmentVariable("TERMNIX_TEST_KEY_PASSPHRASE"));
        QVERIFY2(key.has_value(), qPrintable(key ? QString() : key.error().detail));

        core::SshSettings settings;
        settings.host = standHost();
        settings.port = 2222;
        settings.user = QStringLiteral("termnix");
        settings.keyText = *key->privateKey;
        settings.keyPassphrase = key->passphrase.value_or(QString());
        settings.useAgent = false;
        core::SshConnection ssh(settings);
        ssh.setPrompter(immediatePrompter([](const core::Prompt &prompt) -> std::optional<QString> {
            if (prompt.kind == core::Prompt::Kind::NewHostKey) {
                return QStringLiteral("yes");
            }
            return std::nullopt;
        }));
        Recorder recorder(&ssh);
        ssh.open();
        QTRY_COMPARE_WITH_TIMEOUT(ssh.state(), Connection::State::Connected, 15000);
        ssh.write("echo key-$((40+2))\r");
        QVERIFY2(recorder.waitFor("key-42"), recorder.text().constData());
        ssh.write("exit\r");
        QTRY_COMPARE_WITH_TIMEOUT(ssh.state(), Connection::State::Closed, 10000);
    }

    /// A refused host key stops the connection.
    void sshRefusedHostKey()
    {
        core::SshSettings settings;
        settings.host = standHost();
        settings.port = 2222;
        settings.user = QStringLiteral("termnix");
        settings.password = QStringLiteral("termnix");
        core::SshConnection ssh(settings);
        ssh.setPrompter(immediatePrompter([](const core::Prompt &) { return std::nullopt; }));
        ssh.open();
        QTRY_COMPARE_WITH_TIMEOUT(ssh.state(), Connection::State::Failed, 15000);
    }

    /// Host keys: a new key is asked about with the server's key; a trusted key is not; another
    /// key of the address is a changed key, refused unless replaced; and a trusted key's type is
    /// what the server is asked for.
    void sshHostKeys()
    {
        core::SshSettings settings;
        settings.host = standHost();
        settings.port = 2222;
        settings.user = QStringLiteral("termnix");
        settings.password = QStringLiteral("termnix");
        settings.useAgent = false;
        // Connects with the trusted keys; returns the state and the host key question asked.
        const auto attempt = [&](const QList<core::HostKey> &known, bool trust) {
            settings.knownHostKeys = known;
            core::SshConnection ssh(settings);
            std::optional<core::Prompt> asked;
            ssh.setPrompter(
                immediatePrompter([&](const core::Prompt &prompt) -> std::optional<QString> {
                    if (prompt.kind == core::Prompt::Kind::Secret ||
                        prompt.kind == core::Prompt::Kind::Text) {
                        return std::nullopt;
                    }
                    asked = prompt;
                    return trust ? std::optional(QStringLiteral("yes")) : std::nullopt;
                }));
            ssh.open();
            // A connection that neither connects nor fails in time shows as Connecting.
            std::ignore = QTest::qWaitFor(
                [&] {
                    return ssh.state() == Connection::State::Connected ||
                           ssh.state() == Connection::State::Failed;
                },
                15000);
            const Connection::State state = ssh.state();
            ssh.close();
            return std::pair{state, asked};
        };

        const auto [firstState, first] = attempt({}, true);
        QCOMPARE(firstState, Connection::State::Connected);
        QVERIFY(first.has_value());
        QCOMPARE(first->kind, core::Prompt::Kind::NewHostKey);
        const core::HostKey server = first->hostKey;
        QCOMPARE(server.address, core::hostKeyAddress(standHost()));
        QCOMPARE(server.port, 2222);
        QVERIFY(!server.type.isEmpty());
        QVERIFY(core::hostKeyFingerprint(server).startsWith(u"SHA256:"));

        const auto [knownState, known] = attempt({server}, false);
        QCOMPARE(knownState, Connection::State::Connected);
        QVERIFY(!known.has_value());

        core::HostKey other = server;
        other.key = core::hostKeyFingerprint(server).mid(7) + QStringLiteral("AAAA");
        const auto [changedState, changed] = attempt({other}, false);
        QCOMPARE(changedState, Connection::State::Failed);
        QVERIFY(changed.has_value());
        QCOMPARE(changed->kind, core::Prompt::Kind::ChangedHostKey);
        QCOMPARE(changed->hostKey.key, server.key);

        // A trusted RSA key makes the server show its RSA key, rather than its first choice.
        core::HostKey rsa = server;
        rsa.type = QStringLiteral("ssh-rsa");
        const auto [rsaState, rsaAsked] = attempt({rsa}, true);
        QCOMPARE(rsaState, Connection::State::Connected);
        QVERIFY(rsaAsked.has_value());
        QCOMPARE(rsaAsked->kind, core::Prompt::Kind::ChangedHostKey);
        QCOMPARE(rsaAsked->hostKey.type, QStringLiteral("ssh-rsa"));
        const auto [rsaKnownState, rsaKnown] = attempt({rsaAsked->hostKey}, false);
        QCOMPARE(rsaKnownState, Connection::State::Connected);
        QVERIFY(!rsaKnown.has_value());
    }

    /// A wrong password fails the sign-in.
    void sshWrongPassword()
    {
        core::SshSettings settings;
        settings.host = standHost();
        settings.port = 2222;
        settings.user = QStringLiteral("termnix");
        settings.password = QStringLiteral("wrong");
        settings.useAgent = false;
        core::SshConnection ssh(settings);
        ssh.setPrompter(immediatePrompter([](const core::Prompt &prompt) -> std::optional<QString> {
            if (prompt.kind == core::Prompt::Kind::NewHostKey) {
                return QStringLiteral("yes");
            }
            return std::nullopt; // the keyboard-interactive retry is cancelled
        }));
        ssh.open();
        QTRY_COMPARE_WITH_TIMEOUT(ssh.state(), Connection::State::Failed, 20000);
    }

    /// Telnet: the login prompts are answered and the window size is negotiated.
    void telnetLogin()
    {
        core::TelnetConnection telnet(standHost(), 2323);
        Recorder recorder(&telnet);
        telnet.resize(88, 26, 0, 0);
        telnet.open();
        QTRY_COMPARE_WITH_TIMEOUT(telnet.state(), Connection::State::Connected, 10000);
        QVERIFY2(recorder.waitFor("login:"), recorder.text().constData());
        telnet.write("termnix\r");
        QVERIFY2(recorder.waitFor("assword:"), recorder.text().constData());
        telnet.write("termnix\r");
        QTest::qWait(500);
        telnet.write("echo telnet-$((2+3)); stty size\r");
        QVERIFY2(recorder.waitFor("telnet-5"), recorder.text().constData());
        QVERIFY2(recorder.waitFor("26 88"), recorder.text().constData());
        telnet.close();
        QCOMPARE(telnet.state(), Connection::State::Closed);
    }

    /// Telnet: the saved username and password are typed at the prompts by themselves, and the
    /// session goes on as typed by hand.
    void telnetSavedLogin()
    {
        core::TelnetConnection telnet(standHost(), 2323);
        telnet.setLogin("termnix", "termnix");
        Recorder recorder(&telnet);
        telnet.open();
        QTRY_COMPARE_WITH_TIMEOUT(telnet.state(), Connection::State::Connected, 10000);
        QVERIFY2(recorder.waitFor("assword:"), recorder.text().constData());
        QTest::qWait(500);
        telnet.write("echo saved-$((3+4))\r");
        QVERIFY2(recorder.waitFor("saved-7"), recorder.text().constData());
        QVERIFY2(!recorder.text().contains("incorrect"), recorder.text().constData());
        telnet.close();
    }
};

QTEST_MAIN(TestConnectionsStand)
#include "tst_connections_stand.moc"
