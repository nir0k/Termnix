#pragma once

#include <QByteArray>
#include <QString>

namespace core {

/// The server side of a SOCKS5 handshake (RFC 1928) for a dynamic forward: no authentication,
/// the CONNECT command, IPv4, IPv6 and domain name addresses. It only reads and answers bytes;
/// the caller moves them and opens the connection.
class SocksHandshake
{
public:
    enum class State {
        /// Waiting for the client's methods.
        Greeting,
        /// Waiting for the client's request.
        Request,
        /// The request is read: host() and port() say where to connect; reply() answers.
        Done,
        /// The client asked for something not supported or sent nonsense; the bytes returned by
        /// feed() tell it so, and the connection is closed.
        Failed,
    };

    /// The reply codes of RFC 1928 that a dynamic forward sends.
    enum Reply : char {
        Succeeded = 0x00,
        GeneralFailure = 0x01,
        HostUnreachable = 0x04,
        CommandNotSupported = 0x07,
        AddressTypeNotSupported = 0x08,
    };

    /// Reads bytes from the client, which may come in any pieces.
    ///
    /// @param bytes What arrived.
    /// @return What to send back to the client now; empty when nothing.
    QByteArray feed(const QByteArray &bytes);

    State state() const { return m_state; }
    /// Returns the host the client asked for: a domain name or an IP address; empty before Done.
    const QString &host() const { return m_host; }
    /// Returns the port the client asked for; 0 before Done.
    quint16 port() const { return m_port; }
    /// Returns bytes the client sent after its request, before the reply; they belong to the
    /// connection.
    const QByteArray &rest() const { return m_buffer; }

    /// Returns the reply to a read request: success or why the connection was not made.
    static QByteArray reply(Reply code);

private:
    /// Reads the request from the buffer; returns what to send back.
    QByteArray readRequest();

    State m_state = State::Greeting;
    QByteArray m_buffer;
    QString m_host;
    quint16 m_port = 0;
};

} // namespace core
