#include "core/TelnetConnection.h"

namespace core {

TelnetConnection::TelnetConnection(QString host, quint16 port, QObject *parent)
    : Connection(parent)
    , m_host(std::move(host))
    , m_port(port)
{
    m_loginTime.setSingleShot(true);
    m_loginTime.setInterval(LoginMs);
    connect(&m_loginTime, &QTimer::timeout, this, [this] { m_login.reset(); });
    connect(&m_socket, &QTcpSocket::connected, this, [this] {
        qInfo("Telnet connected to %s:%u", qPrintable(m_host), m_port);
        if (!m_user.isEmpty() || !m_password.isEmpty()) {
            m_login.emplace(m_user, m_password);
            m_loginTime.start();
        }
        setState(State::Connected);
    });
    connect(&m_socket, &QTcpSocket::readyRead, this, &TelnetConnection::readSocket);
    connect(&m_socket, &QTcpSocket::disconnected, this, [this] {
        qInfo("Telnet connection to %s:%u closed", qPrintable(m_host), m_port);
        setState(State::Closed);
    });
    connect(&m_socket, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        if (state() == State::Connected &&
            m_socket.error() == QAbstractSocket::RemoteHostClosedError) {
            return; // reported as disconnected()
        }
        qWarning("Telnet connection to %s:%u failed: %s", qPrintable(m_host), m_port,
                 qPrintable(m_socket.errorString()));
        setState(State::Failed, m_socket.errorString());
    });
}

void TelnetConnection::setLogin(QByteArray user, QByteArray password)
{
    m_user = std::move(user);
    m_password = std::move(password);
}

void TelnetConnection::open()
{
    setState(State::Connecting);
    m_socket.connectToHost(m_host, m_port);
}

void TelnetConnection::close()
{
    m_login.reset();
    m_loginTime.stop();
    m_socket.disconnectFromHost();
    setState(State::Closed);
}

void TelnetConnection::write(const QByteArray &data)
{
    if (state() == State::Connected) {
        m_socket.write(m_codec.encode(data));
    }
}

void TelnetConnection::resize(int columns, int rows, int /*widthPx*/, int /*heightPx*/)
{
    const QByteArray message = m_codec.windowSize(columns, rows);
    if (!message.isEmpty() && state() == State::Connected) {
        m_socket.write(message);
    }
}

void TelnetConnection::readSocket()
{
    const TelnetCodec::Decoded decoded = m_codec.decode(m_socket.readAll());
    if (!decoded.replies.isEmpty()) {
        m_socket.write(decoded.replies);
    }
    if (!decoded.data.isEmpty()) {
        Q_EMIT received(decoded.data);
    }
    // The prompt shows first; the saved answer follows as if typed.
    if (m_login && !decoded.data.isEmpty()) {
        const QByteArray typed = m_login->answer(decoded.data);
        if (!typed.isEmpty()) {
            qInfo("Telnet: typed a saved credential at the server's prompt on %s",
                  qPrintable(m_host));
            m_socket.write(m_codec.encode(typed));
        }
        if (m_login->isDone()) {
            m_login.reset();
            m_loginTime.stop();
        }
    }
}

} // namespace core
