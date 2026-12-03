#include "core/TelnetCodec.h"

#include <algorithm>

namespace core {

namespace {

// Commands (RFC 854).
constexpr quint8 Se = 240;
constexpr quint8 Sb = 250;
constexpr quint8 Will = 251;
constexpr quint8 Wont = 252;
constexpr quint8 Do = 253;
constexpr quint8 Dont = 254;
constexpr quint8 Iac = 255;

// Options.
constexpr quint8 Echo = 1;
constexpr quint8 SuppressGoAhead = 3;
constexpr quint8 TerminalType = 24;
constexpr quint8 Naws = 31;

// Terminal-type subnegotiation (RFC 1091).
constexpr quint8 TtypeIs = 0;
constexpr quint8 TtypeSend = 1;

/// Builds a three-byte command.
QByteArray command(quint8 verb, quint8 option)
{
    QByteArray out(3, '\0');
    out[0] = static_cast<char>(Iac);
    out[1] = static_cast<char>(verb);
    out[2] = static_cast<char>(option);
    return out;
}

/// Appends a byte to a subnegotiation body, doubling 0xFF.
void appendEscaped(QByteArray &out, quint8 byte)
{
    out.append(static_cast<char>(byte));
    if (byte == Iac) {
        out.append(static_cast<char>(Iac));
    }
}

} // namespace

TelnetCodec::Decoded TelnetCodec::decode(QByteArrayView in)
{
    Decoded out;
    for (const char ch : in) {
        const auto byte = static_cast<quint8>(ch);
        switch (m_mode) {
        case Mode::Data:
            if (byte == Iac) {
                m_mode = Mode::Iac;
            } else {
                out.data.append(ch);
            }
            break;
        case Mode::Iac:
            if (byte == Iac) {
                out.data.append(ch); // an escaped 0xFF
                m_mode = Mode::Data;
            } else if (byte == Will || byte == Wont || byte == Do || byte == Dont) {
                m_command = byte;
                m_mode = Mode::Command;
            } else if (byte == Sb) {
                m_sub.clear();
                m_mode = Mode::Sub;
            } else {
                m_mode = Mode::Data; // NOP, GA and the other two-byte commands
            }
            break;
        case Mode::Command:
            negotiate(m_command, byte, out.replies);
            m_mode = Mode::Data;
            break;
        case Mode::Sub:
            if (byte == Iac) {
                m_mode = Mode::SubIac;
            } else {
                appendSub(ch);
            }
            break;
        case Mode::SubIac:
            if (byte == Se) {
                if (m_sub.size() <= MaxSub) {
                    subnegotiate(m_sub, out.replies);
                }
                m_sub.clear();
                m_mode = Mode::Data;
            } else {
                appendSub(ch); // IAC IAC inside a subnegotiation
                m_mode = Mode::Sub;
            }
            break;
        }
    }
    return out;
}

void TelnetCodec::appendSub(char byte)
{
    if (m_sub.size() <= MaxSub) {
        m_sub.append(byte);
    }
}

void TelnetCodec::negotiate(quint8 verb, quint8 option, QByteArray &replies)
{
    switch (verb) {
    case Do:
        if (option == TerminalType || option == SuppressGoAhead) {
            replies += command(Will, option);
        } else if (option == Naws) {
            replies += command(Will, option);
            m_nawsEnabled = true;
            replies += nawsMessage();
        } else {
            replies += command(Wont, option);
        }
        break;
    case Dont:
        if (option == Naws) {
            m_nawsEnabled = false;
        }
        replies += command(Wont, option);
        break;
    case Will:
        if (option == Echo || option == SuppressGoAhead) {
            if (option == Echo) {
                m_serverEchoes = true;
            }
            replies += command(Do, option);
        } else {
            replies += command(Dont, option);
        }
        break;
    case Wont:
        if (option == Echo) {
            m_serverEchoes = false;
        }
        replies += command(Dont, option);
        break;
    default:
        break;
    }
}

void TelnetCodec::subnegotiate(const QByteArray &body, QByteArray &replies) const
{
    if (body.size() >= 2 && static_cast<quint8>(body[0]) == TerminalType &&
        static_cast<quint8>(body[1]) == TtypeSend) {
        QByteArray reply;
        reply.append(static_cast<char>(Iac));
        reply.append(static_cast<char>(Sb));
        reply.append(static_cast<char>(TerminalType));
        reply.append(static_cast<char>(TtypeIs));
        reply += m_terminalType;
        reply.append(static_cast<char>(Iac));
        reply.append(static_cast<char>(Se));
        replies += reply;
    }
}

QByteArray TelnetCodec::nawsMessage() const
{
    const auto cols = static_cast<quint16>(std::clamp(m_columns, 1, 0xFFFF));
    const auto rows = static_cast<quint16>(std::clamp(m_rows, 1, 0xFFFF));
    QByteArray out;
    out.append(static_cast<char>(Iac));
    out.append(static_cast<char>(Sb));
    out.append(static_cast<char>(Naws));
    appendEscaped(out, static_cast<quint8>(cols >> 8));
    appendEscaped(out, static_cast<quint8>(cols & 0xFF));
    appendEscaped(out, static_cast<quint8>(rows >> 8));
    appendEscaped(out, static_cast<quint8>(rows & 0xFF));
    out.append(static_cast<char>(Iac));
    out.append(static_cast<char>(Se));
    return out;
}

QByteArray TelnetCodec::windowSize(int columns, int rows)
{
    m_columns = columns;
    m_rows = rows;
    return m_nawsEnabled ? nawsMessage() : QByteArray();
}

QByteArray TelnetCodec::encode(QByteArrayView in) const
{
    QByteArray out;
    out.reserve(in.size() + 4);
    for (qsizetype i = 0; i < in.size(); ++i) {
        const char ch = in[i];
        out.append(ch);
        if (static_cast<quint8>(ch) == Iac) {
            out.append(ch);
        } else if (ch == '\r' && (i + 1 >= in.size() || in[i + 1] != '\n')) {
            out.append('\0');
        }
    }
    return out;
}

TelnetLogin::TelnetLogin(QByteArray user, QByteArray password)
    : m_user(std::move(user))
    , m_password(std::move(password))
{}

bool TelnetLogin::isDone() const
{
    return m_stopped || m_seen >= MaxBytes || m_passwordTyped ||
           ((m_user.isEmpty() || m_userTyped) && m_password.isEmpty());
}

QByteArray TelnetLogin::answer(QByteArrayView data)
{
    if (isDone()) {
        return {};
    }
    m_seen += data.size();
    // Only the end of the output can be a prompt waiting for an answer.
    constexpr qsizetype TailBytes = 64;
    m_tail.append(data);
    if (m_tail.size() > TailBytes) {
        m_tail.remove(0, m_tail.size() - TailBytes);
    }
    const QByteArray prompt = m_tail.trimmed().toLower();
    const auto endsWithAny = [&prompt](std::initializer_list<const char *> words) {
        return std::ranges::any_of(words, [&prompt](const char *w) { return prompt.endsWith(w); });
    };
    if (!m_passwordTyped && !m_password.isEmpty() && endsWithAny({"password:"})) {
        m_passwordTyped = true;
        m_tail.clear();
        return m_password + '\r';
    }
    if (!m_userTyped && !m_user.isEmpty() && endsWithAny({"login:", "username:", "user name:"})) {
        m_userTyped = true;
        m_tail.clear();
        return m_user + '\r';
    }
    return {};
}

} // namespace core
