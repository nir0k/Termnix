#pragma once

#include <QByteArray>

#include <utility>

namespace core {

/// The Telnet protocol without the socket (RFC 854 and the options a terminal needs): separates
/// terminal data from commands, answers option negotiation and frames outgoing data.
///
/// Termnix offers terminal type (RFC 1091), window size (RFC 1073) and suppress go-ahead
/// (RFC 858) and lets the server echo (RFC 857); every other option is refused.
class TelnetCodec
{
public:
    /// The result of decoding bytes from the server.
    struct Decoded
    {
        /// Terminal data for the terminal view.
        QByteArray data;
        /// Replies to send back to the server right away.
        QByteArray replies;
    };

    /// Sets the terminal type announced to the server, such as `xterm-256color`.
    void setTerminalType(const QByteArray &type) { m_terminalType = type; }

    /// Decodes bytes received from the server; commands split between calls are kept until the
    /// rest arrives.
    Decoded decode(QByteArrayView in);

    /// Frames typed input: 0xFF is doubled and a carriage return not followed by a line feed
    /// becomes CR NUL, as RFC 854 asks.
    QByteArray encode(QByteArrayView in) const;

    /// Remembers the window size and returns the subnegotiation that reports it, or nothing
    /// while the server has not asked for the size.
    QByteArray windowSize(int columns, int rows);

    /// Returns whether the server echoes typed input.
    bool serverEchoes() const { return m_serverEchoes; }

private:
    /// Handles a complete negotiation command and appends the reply.
    void negotiate(quint8 verb, quint8 option, QByteArray &replies);
    /// Handles a complete subnegotiation and appends the reply.
    void subnegotiate(const QByteArray &body, QByteArray &replies) const;
    /// Builds the window-size subnegotiation.
    QByteArray nawsMessage() const;

    /// The longest subnegotiation taken; a longer one is skipped. Those handled are a byte long.
    static constexpr qsizetype MaxSub = qsizetype{4} * 1024;

    /// Adds a byte to the subnegotiation, up to one more than MaxSub, which marks it as too long.
    void appendSub(char byte);

    enum class Mode { Data, Iac, Command, Sub, SubIac };
    Mode m_mode = Mode::Data;
    quint8 m_command = 0;
    QByteArray m_sub;
    QByteArray m_terminalType = "xterm-256color";
    bool m_nawsEnabled = false;
    bool m_serverEchoes = false;
    int m_columns = 80;
    int m_rows = 24;
};

/// Types a host's saved username and password at a Telnet server's login and password prompts. Each
/// is typed once per connection, only at the start of the session: it stops looking once the
/// password is typed or after the first MaxBytes of output.
class TelnetLogin
{
public:
    /// How much of the server's output it looks at before it stops.
    static constexpr qsizetype MaxBytes = qsizetype{16} * 1024;

    /// @param user The username in the host's encoding; empty leaves the login prompt to the
    ///        person.
    /// @param password The password in the host's encoding; empty leaves the password prompt to
    ///        the person.
    TelnetLogin(QByteArray user, QByteArray password);

    /// Looks at terminal data from the server for a prompt.
    ///
    /// @param data Terminal data, with Telnet commands already taken out.
    /// @return What to type in answer, ending with a carriage return; empty for nothing.
    QByteArray answer(QByteArrayView data);

    /// Returns whether it has nothing more to type.
    bool isDone() const;

    /// Stops looking for prompts, as when the person has had time to sign in by hand.
    void stop() { m_stopped = true; }

private:
    QByteArray m_user;
    QByteArray m_password;
    /// The end of the output since the last answer, where a prompt would be.
    QByteArray m_tail;
    qsizetype m_seen = 0;
    bool m_userTyped = false;
    bool m_passwordTyped = false;
    bool m_stopped = false;
};

} // namespace core
