#pragma once

// What the tests against the stand of tests/docker-compose.yaml share.

#include "core/Connection.h"
#include "core/SshConnection.h"

#include <QNetworkProxy>
#include <QTcpSocket>
#include <QTest>

/// Collects what a connection receives and waits for text in it.
class Recorder : public QObject
{
public:
    explicit Recorder(core::Connection *connection)
    {
        connect(connection, &core::Connection::received, this,
                [this](const QByteArray &bytes) { m_text += bytes; });
    }

    /// Waits until @p text arrives; returns whether it did within the time limit.
    bool waitFor(const QByteArray &text, int ms = 10000)
    {
        return QTest::qWaitFor([&] { return m_text.contains(text); }, ms);
    }

    const QByteArray &text() const { return m_text; }

private:
    QByteArray m_text;
};

/// Returns the stand's address, or an empty string when the stand is not used.
inline QString standHost()
{
    return qEnvironmentVariable("TERMNIX_TEST_STAND");
}

/// Returns whether the stand's SSH server takes connections, so that the tests fail at once, rather
/// than each after its time limit, when the stand is not running.
inline bool standAnswers()
{
    QTcpSocket socket;
    socket.setProxy(QNetworkProxy::NoProxy);
    socket.connectToHost(standHost(), 2222);
    return socket.waitForConnected(5000);
}

/// Returns the settings of the stand's SSH server, signed in to with its password.
inline core::SshSettings standSettings()
{
    core::SshSettings settings;
    settings.host = standHost();
    settings.port = 2222;
    settings.user = QStringLiteral("termnix");
    settings.password = QStringLiteral("termnix");
    settings.useAgent = false;
    return settings;
}

/// Returns the settings of the stand's inner server, reached through the stand as a jump host;
/// both sign in with the stand's password.
inline core::SshSettings innerSettings()
{
    core::SshEndpoint stand;
    stand.host = standHost();
    stand.port = 2222;
    stand.user = QStringLiteral("termnix");
    stand.password = QStringLiteral("termnix");
    stand.useAgent = false;
    stand.jumpName = QStringLiteral("stand");
    core::SshSettings settings;
    static_cast<core::SshEndpoint &>(settings) = stand;
    settings.host = QStringLiteral("inner");
    settings.port = 22;
    settings.jumpName.clear();
    settings.jumps = {stand};
    return settings;
}
