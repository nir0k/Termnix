#include "core/TelnetCodec.h"

#include <QTest>

using core::TelnetCodec;

namespace {

/// Builds bytes from a list of values.
QByteArray bytes(std::initializer_list<int> values)
{
    QByteArray out;
    for (int v : values) {
        out.append(static_cast<char>(v));
    }
    return out;
}

constexpr int Iac = 255;
constexpr int Will = 251;
constexpr int Wont = 252;
constexpr int Do = 253;
constexpr int Dont = 254;
constexpr int Sb = 250;
constexpr int Se = 240;

} // namespace

/// Tests of the Telnet protocol codec.
class TestTelnet : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Plain data passes through; an escaped 0xFF becomes one byte.
    void dataPassesThrough()
    {
        TelnetCodec codec;
        const auto out = codec.decode(QByteArray("login: ") + bytes({Iac, Iac}));
        QCOMPARE(out.data, QByteArray("login: ") + bytes({255}));
        QVERIFY(out.replies.isEmpty());
    }

    /// Supported options are accepted, others refused, and the server's echo is noted.
    void negotiation()
    {
        TelnetCodec codec;
        const auto out =
            codec.decode(bytes({Iac, Do, 24, Iac, Do, 39, Iac, Will, 1, Iac, Will, 5}));
        QCOMPARE(out.replies, bytes({Iac, Will, 24, Iac, Wont, 39, Iac, Do, 1, Iac, Dont, 5}));
        QVERIFY(codec.serverEchoes());
        QVERIFY(out.data.isEmpty());
    }

    /// The terminal type is sent when asked for.
    void terminalType()
    {
        TelnetCodec codec;
        codec.setTerminalType("xterm-256color");
        const auto out = codec.decode(bytes({Iac, Sb, 24, 1, Iac, Se}));
        QCOMPARE(out.replies,
                 bytes({Iac, Sb, 24, 0}) + QByteArray("xterm-256color") + bytes({Iac, Se}));
    }

    /// The window size is reported once the server asks for it, and again on resize.
    void windowSize()
    {
        TelnetCodec codec;
        QVERIFY(codec.windowSize(100, 30).isEmpty());
        const auto out = codec.decode(bytes({Iac, Do, 31}));
        QCOMPARE(out.replies, bytes({Iac, Will, 31, Iac, Sb, 31, 0, 100, 0, 30, Iac, Se}));
        QCOMPARE(codec.windowSize(255, 24), bytes({Iac, Sb, 31, 0, 255, 255, 0, 24, Iac, Se}));
    }

    /// A command split between two reads is handled when the rest arrives.
    void splitCommand()
    {
        TelnetCodec codec;
        auto first = codec.decode(QByteArray("ab") + bytes({Iac}));
        QCOMPARE(first.data, QByteArray("ab"));
        auto second = codec.decode(bytes({Do}) + bytes({24}) + QByteArray("cd"));
        QCOMPARE(second.data, QByteArray("cd"));
        QCOMPARE(second.replies, bytes({Iac, Will, 24}));
    }

    /// Typed input doubles 0xFF and sends CR NUL for a lone carriage return.
    void encode()
    {
        TelnetCodec codec;
        QCOMPARE(codec.encode(QByteArray("ls\r")), QByteArray("ls\r", 3) + bytes({0}));
        QCOMPARE(codec.encode(QByteArray("a\r\nb")), QByteArray("a\r\nb"));
        QCOMPARE(codec.encode(bytes({255})), bytes({255, 255}));
    }

    /// The saved username and password are typed once each, at their prompts, even when a
    /// prompt arrives in pieces; later prompts are left to the person.
    void loginPrompts()
    {
        core::TelnetLogin login("termnix", "secret");
        QVERIFY(login.answer(QByteArray("Ubuntu 24.04\r\n")).isEmpty());
        QVERIFY(login.answer(QByteArray("stand lo")).isEmpty());
        QCOMPARE(login.answer(QByteArray("gin: ")), QByteArray("termnix\r"));
        QVERIFY(!login.isDone());
        QCOMPARE(login.answer(QByteArray("termnix\r\nPassword: ")), QByteArray("secret\r"));
        QVERIFY(login.isDone());
        QVERIFY(login.answer(QByteArray("Login incorrect\r\nlogin: ")).isEmpty());
    }

    /// Prompts are found in any case and as "Username:"; a missing password is left to the
    /// person, and a missing username leaves the login prompt alone.
    void loginPartial()
    {
        core::TelnetLogin userOnly("admin", QByteArray());
        QCOMPARE(userOnly.answer(QByteArray("User Name: ")), QByteArray("admin\r"));
        QVERIFY(userOnly.isDone());

        core::TelnetLogin passwordOnly(QByteArray(), "secret");
        QVERIFY(passwordOnly.answer(QByteArray("login: ")).isEmpty());
        QCOMPARE(passwordOnly.answer(QByteArray("PASSWORD:")), QByteArray("secret\r"));
    }

    /// A subnegotiation too long to be one is skipped, and what follows it is read as usual.
    void longSubnegotiation()
    {
        core::TelnetCodec codec;
        const QByteArray ask("\xff\xfa\x18\x01", 4);
        const QByteArray end("\xff\xf0", 2);
        QVERIFY(!codec.decode(ask + end).replies.isEmpty());
        core::TelnetCodec::Decoded out = codec.decode(ask);
        for (int i = 0; i < 64; ++i) {
            out = codec.decode(QByteArray(qsizetype{64} * 1024, 'x'));
            QVERIFY(out.data.isEmpty() && out.replies.isEmpty());
        }
        out = codec.decode(end + "text");
        QVERIFY(out.replies.isEmpty());
        QCOMPARE(out.data, QByteArray("text"));
        QVERIFY(!codec.decode(ask + end).replies.isEmpty());
    }

    /// Nothing is typed once the start of the session has passed or the login was stopped.
    void loginLimits()
    {
        core::TelnetLogin late("termnix", "secret");
        QVERIFY(late.answer(QByteArray(core::TelnetLogin::MaxBytes, 'x')).isEmpty());
        QVERIFY(late.isDone());
        QVERIFY(late.answer(QByteArray("login: ")).isEmpty());

        core::TelnetLogin stopped("termnix", "secret");
        stopped.stop();
        QVERIFY(stopped.answer(QByteArray("login: ")).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestTelnet)
#include "tst_telnet.moc"
