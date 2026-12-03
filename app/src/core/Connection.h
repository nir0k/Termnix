#pragma once

#include "core/HostKeys.h"

#include <QByteArray>
#include <QObject>
#include <QString>

#include <functional>
#include <optional>

namespace core {

/// A question a connection asks the person while it connects: trusting a host key, a password,
/// a key's passphrase or PIN, a keyboard-interactive prompt.
struct Prompt
{
    enum class Kind {
        /// The server's key is not known yet: trust it? The answer is "yes" or empty; the one who
        /// answers stores a trusted key (Library::trustHostKey()).
        NewHostKey,
        /// The server's key differs from the trusted ones; the connection is refused unless the
        /// answer is "yes", which replaces them.
        ChangedHostKey,
        /// A secret: a password, a passphrase, a PIN or a one-time code.
        Secret,
        /// Text that may be shown while typed, such as a username asked by the server.
        Text,
    };
    Kind kind = Kind::Secret;
    /// The English or translated text explaining what is asked.
    QString message;
    /// Extra detail, such as the key's fingerprint.
    QString detail;
    /// The server's key, for the host key questions.
    HostKey hostKey{};
    /// The saved host whose server's key is asked about, such as a jump host on the way; empty
    /// for the host connected to.
    QString hostId{};
};

/// Gives the answer to a prompt: no value when the person cancels. Called once, on the thread of
/// the connection's object, at once or later, such as when the person presses Enter in the
/// terminal; calling it after the connection went is harmless.
using PromptReply = std::function<void(std::optional<QString>)>;

/// Asks a prompt and answers it through the reply.
using Prompter = std::function<void(const Prompt &, PromptReply)>;

/// A live connection to a host that carries terminal data: SSH, Telnet or a serial port.
///
/// open() starts connecting; received() carries what the remote side sends; write() sends
/// typed input; resize() tells the remote side the terminal's size. Every signal is emitted on
/// the thread the connection lives on.
class Connection : public QObject
{
    Q_OBJECT

public:
    /// The life of a connection. Closed is an end in order: close(), or the remote side ended the
    /// session, as when its shell exits. Failed is any other: it was not made, or it was lost.
    enum class State { Idle, Connecting, Connected, Closed, Failed };
    Q_ENUM(State)

    using QObject::QObject;

    /// Starts connecting; the state becomes Connecting, then Connected or Failed.
    virtual void open() = 0;

    /// Closes the connection; the state becomes Closed.
    virtual void close() = 0;

    /// Sends bytes to the remote side; ignored unless connected.
    virtual void write(const QByteArray &data) = 0;

    /// Tells the remote side the terminal's size; remembered and sent once connected.
    virtual void resize(int columns, int rows, int widthPx, int heightPx) = 0;

    /// Returns the current state.
    State state() const { return m_state; }

    /// Sets the function that answers prompts; without one every prompt is cancelled.
    void setPrompter(Prompter prompter) { m_prompter = std::move(prompter); }

Q_SIGNALS:
    /// Bytes from the remote side.
    void received(const QByteArray &data);

    /// The state changed; for Failed, @p message says why in the interface language.
    void stateChanged(core::Connection::State state, const QString &message);

protected:
    /// Changes the state and emits stateChanged() when it differs.
    void setState(State state, const QString &message = {})
    {
        if (state == m_state) {
            return;
        }
        m_state = state;
        Q_EMIT stateChanged(state, message);
    }

    /// Asks the prompter, or cancels at once when there is none.
    void ask(const Prompt &prompt, PromptReply reply) const
    {
        if (m_prompter) {
            m_prompter(prompt, std::move(reply));
        } else {
            reply(std::nullopt);
        }
    }

private:
    State m_state = State::Idle;
    Prompter m_prompter;
};

} // namespace core
