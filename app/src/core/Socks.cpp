#include "core/Socks.h"

#include <QHostAddress>
#include <QtEndian>

#include <array>

namespace core {

namespace {

constexpr char Version = 0x05;
constexpr char NoAuthentication = 0x00;
constexpr char NoAcceptableMethod = static_cast<char>(0xff);
constexpr char Connect = 0x01;
constexpr char IPv4 = 0x01;
constexpr char DomainName = 0x03;
constexpr char IPv6 = 0x04;

/// Returns two bytes.
QByteArray pair(char first, char second)
{
    return QByteArray(1, first) + second;
}

/// Returns the byte at @p i as a number.
int byteAt(const QByteArray &bytes, qsizetype i)
{
    return static_cast<unsigned char>(bytes.at(i));
}

} // namespace

QByteArray SocksHandshake::reply(Reply code)
{
    // The bound address is not used by clients of a forward: all zero, as OpenSSH sends.
    const std::array<char, 10> bytes{Version, static_cast<char>(code), 0, IPv4, 0, 0, 0, 0, 0, 0};
    return {bytes.data(), bytes.size()};
}

QByteArray SocksHandshake::feed(const QByteArray &bytes)
{
    if (m_state == State::Done || m_state == State::Failed) {
        m_buffer += bytes;
        return {};
    }
    m_buffer += bytes;
    QByteArray answer;
    if (m_state == State::Greeting) {
        if (m_buffer.size() < 2) {
            return {};
        }
        const qsizetype count = byteAt(m_buffer, 1);
        if (m_buffer.at(0) != Version) {
            m_state = State::Failed;
            return {};
        }
        if (m_buffer.size() < 2 + count) {
            return {};
        }
        const bool offered = m_buffer.mid(2, count).contains(NoAuthentication);
        m_buffer.remove(0, 2 + count);
        if (!offered) {
            m_state = State::Failed;
            return pair(Version, NoAcceptableMethod);
        }
        answer = pair(Version, NoAuthentication);
        m_state = State::Request;
    }
    return answer + readRequest();
}

QByteArray SocksHandshake::readRequest()
{
    // VER CMD RSV ATYP ADDR PORT
    if (m_buffer.size() < 5) {
        return {};
    }
    if (m_buffer.at(0) != Version) {
        m_state = State::Failed;
        return reply(GeneralFailure);
    }
    const char type = m_buffer.at(3);
    qsizetype addressLength = 0;
    if (type == IPv4) {
        addressLength = 4;
    } else if (type == IPv6) {
        addressLength = 16;
    } else if (type == DomainName) {
        addressLength = 1 + byteAt(m_buffer, 4);
    } else {
        m_state = State::Failed;
        return reply(AddressTypeNotSupported);
    }
    const qsizetype length = 4 + addressLength + 2;
    if (m_buffer.size() < length) {
        return {};
    }
    if (m_buffer.at(1) != Connect) {
        m_state = State::Failed;
        return reply(CommandNotSupported);
    }
    const QByteArray address = m_buffer.mid(4, addressLength);
    if (type == IPv4) {
        m_host = QHostAddress(qFromBigEndian<quint32>(address.constData())).toString();
    } else if (type == IPv6) {
        m_host = QHostAddress(reinterpret_cast<const quint8 *>(address.constData())).toString();
    } else {
        m_host = QString::fromUtf8(address.sliced(1));
    }
    m_port = static_cast<quint16>(byteAt(m_buffer, length - 2) << 8 | byteAt(m_buffer, length - 1));
    m_buffer.remove(0, length);
    if (m_host.isEmpty() || m_port == 0) {
        m_state = State::Failed;
        return reply(HostUnreachable);
    }
    m_state = State::Done;
    return {};
}

} // namespace core
