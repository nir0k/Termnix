#pragma once

#include "core/Connection.h"
#include "core/TelnetCodec.h"

#include <QTcpSocket>
#include <QTimer>

#include <optional>

namespace core {

/// A Telnet connection over TCP.
class TelnetConnection : public Connection
{
    Q_OBJECT

public:
    /// Creates a connection to a host; nothing happens until open().
    ///
    /// @param host The host name or address.
    /// @param port The TCP port, 23 by default.
    TelnetConnection(QString host, quint16 port, QObject *parent = nullptr);

    void open() override;
    void close() override;
    void write(const QByteArray &data) override;
    void resize(int columns, int rows, int widthPx, int heightPx) override;

    /// Has the saved credentials typed at the server's login and password prompts of every
    /// connection opened from now on (TelnetLogin), within the first LoginMs after it connects.
    ///
    /// @param user The username in the host's encoding; empty for none.
    /// @param password The password in the host's encoding; empty for none.
    void setLogin(QByteArray user, QByteArray password);

    /// How long after connecting the saved credentials are still typed at a prompt.
    static constexpr int LoginMs = 30'000;

private:
    /// Reads what arrived and passes the terminal data on.
    void readSocket();

    QString m_host;
    quint16 m_port;
    QTcpSocket m_socket;
    TelnetCodec m_codec;
    QByteArray m_user;
    QByteArray m_password;
    /// The prompts of the current connection; none once there is nothing more to type.
    std::optional<TelnetLogin> m_login;
    QTimer m_loginTime;
};

} // namespace core
