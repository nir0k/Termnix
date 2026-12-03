#pragma once

// The worker of SshConnection, shared by SshConnection.cpp and SshAuth.cpp; not part of the
// module's interface.

#include "core/SftpWorker.h"
#include "core/SshConnection.h"
#include "core/SshForwarding.h"
#include "core/SshOutlet.h"
#include "core/SshTunnel.h"

#include <QMetaObject>
#include <QMutexLocker>
#include <QWaitCondition>

#include <atomic>
#include <chrono>
#include <deque>
#include <libssh/callbacks.h>
#include <libssh/libssh.h>
#include <sys/eventfd.h>
#include <unistd.h>

namespace core {

/// Returns the last libssh error of a session as text.
QString sshError(ssh_session session);

/// The part of an SSH connection that runs on the worker thread: libssh is used only here.
class SshWorker
{
public:
    /// Prepares a worker; nothing happens until run().
    ///
    /// @param outlet Where it reports to.
    /// @param session The number of the session it runs (SshConnection::m_session).
    /// @param settings How to connect.
    SshWorker(std::shared_ptr<SshOutlet> outlet, quint64 session, SshSettings settings)
        : m_outlet(std::move(outlet))
        , m_session(session)
        , m_settings(std::move(settings))
        , m_sftp(m_outlet)
        , m_wake(eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC))
        , m_keepAlive(m_settings.keepAlive)
    {}

    ~SshWorker()
    {
        if (m_wake >= 0) {
            ::close(m_wake);
        }
    }

    SshWorker(const SshWorker &) = delete;
    SshWorker &operator=(const SshWorker &) = delete;

    /// Connects, signs in, opens the shell and relays data until the session ends or stop().
    void run();

    /// Queues bytes for the channel.
    void write(const QByteArray &data)
    {
        {
            const QMutexLocker lock(&m_mutex);
            m_outgoing += data;
        }
        wake();
    }

    /// Queues a pty size change.
    void resize(int columns, int rows)
    {
        {
            const QMutexLocker lock(&m_mutex);
            m_columns = columns;
            m_rows = rows;
            m_resizePending = true;
        }
        wake();
    }

    /// Queues an SFTP request for the loop.
    ///
    /// @return False when the session has ended and takes no more requests.
    bool postSftp(SftpJob job)
    {
        if (!m_sftp.post(std::move(job))) {
            return false;
        }
        wake();
        return true;
    }

    /// Cancels an SFTP request.
    void cancelSftp(quint64 id)
    {
        m_sftp.cancel(id);
        wake();
    }

    /// Queues a command to run in a channel of its own.
    ///
    /// @return False when the session has ended and takes no more commands.
    bool postCommand(quint64 id, const QByteArray &command)
    {
        {
            const QMutexLocker lock(&m_mutex);
            if (m_commandsClosed) {
                return false;
            }
            m_postedCommands.push_back(
                {.id = id, .command = command, .started = std::chrono::steady_clock::now()});
        }
        wake();
        return true;
    }

    /// Changes the keep-alive interval of the running session; 0 turns it off.
    void setKeepAlive(int seconds)
    {
        m_keepAlive = seconds;
        wake();
    }

    /// Asks the loop to end.
    void stop()
    {
        m_stop = true;
        wake();
    }

private:
    /// Wakes the event loop from another thread.
    void wake() const
    {
        const uint64_t one = 1;
        if (m_wake >= 0 && ::write(m_wake, &one, sizeof(one)) < 0) {
            return; // the counter is saturated, which still wakes the loop
        }
    }

    /// Runs @p event with the connection on its thread, unless the connection has left this
    /// worker's session by then.
    void tell(std::function<void(SshConnection *)> event) const
    {
        m_outlet->post([session = m_session, event = std::move(event)](SshConnection *owner) {
            if (owner->m_session == session) {
                event(owner);
            }
        });
    }

    /// Reports a state change on the connection's thread.
    void report(Connection::State state, const QString &message = {}) const
    {
        tell([state, message](SshConnection *owner) { owner->setState(state, message); });
    }

    /// Asks the connection's prompter and waits for the answer; gives up when the connection is
    /// stopped meanwhile, so that closing never waits for a dialog or for typing. The reply
    /// keeps what it fills alive, so an answer that comes after giving up is dropped safely.
    std::optional<QString> ask(const Prompt &prompt) const
    {
        struct Reply
        {
            QMutex mutex;
            QWaitCondition done;
            bool answered = false;
            std::optional<QString> answer;
        };
        auto reply = std::make_shared<Reply>();
        tell([reply, prompt](SshConnection *owner) {
            owner->ask(prompt, [reply](std::optional<QString> answer) {
                const QMutexLocker lock(&reply->mutex);
                reply->answer = std::move(answer);
                reply->answered = true;
                reply->done.wakeAll();
            });
        });
        const QMutexLocker lock(&reply->mutex);
        while (!reply->answered && !m_stop) {
            reply->done.wait(&reply->mutex, 100);
        }
        return reply->answered ? reply->answer : std::nullopt;
    }

    /// Connects a session to a server on the way, on @p fd when it is reached through a tunnel
    /// (-1 directly), checks its key and signs in; reports the failure and frees the session
    /// when any step fails.
    ///
    /// @return The session, or null after a failure.
    ssh_session reach(const SshEndpoint &endpoint, int fd);
    /// Checks the server's key against the trusted keys, asking when it is new or changed.
    bool verifyHost(ssh_session session, const SshEndpoint &endpoint);
    /// Tries the sign-in methods in turn.
    bool authenticate(ssh_session session, const SshEndpoint &endpoint);
    /// Signs in with the private key.
    bool authenticateWithKey(ssh_session session, const SshEndpoint &endpoint);
    /// Answers keyboard-interactive prompts.
    bool authenticateInteractive(ssh_session session, const SshEndpoint &endpoint);
    /// Relays data between the channel and the owner, and runs SFTP requests, until the session
    /// ends; without a channel (no shell), until stop().
    ///
    /// @return Whether it ended in order: by stop(), or as the server closed the shell. False when
    ///         the link to the server was lost.
    bool relay(ssh_session session, ssh_channel channel);
    /// Opens the shell on a pty; returns false after reporting the failure.
    bool openShell(ssh_session session, ssh_channel channel);
    /// Moves the commands' channels on without blocking: opens them, starts the commands,
    /// collects their output and reports those that ended. The session must be in non-blocking
    /// mode.
    void stepCommands(ssh_session session);
    /// Fails every command, waiting or running, and frees their channels, as the session ends.
    void abandonCommands(const QString &why);
    /// Reports the end of a command on the connection's thread; an empty @p error means it ran.
    void finishCommand(quint64 id, const QByteArray &output, const QString &error) const;

    /// libssh callback: data arrived on the channel.
    static int onData(ssh_session /*unused*/, ssh_channel /*unused*/, void *data, uint32_t len,
                      int /*unused*/, void *userdata);
    /// libssh callback: the wake-up counter was signalled.
    static int onWake(socket_t fd, int /*unused*/, void * /*unused*/);
    /// libssh callback: asks for the PIN of a security key.
    static int onPin(const char *prompt, char *buf, size_t len, int /*unused*/, int /*unused*/,
                     void *userdata);

    /// A command run in a channel of its own beside the shell (SshConnection::runCommand()).
    struct Command
    {
        enum class Step { Open, Exec, Read };
        quint64 id = 0;
        QByteArray command{};
        ssh_channel channel = nullptr;
        Step step = Step::Open;
        QByteArray output{};
        /// When it was posted; its time limit counts from here.
        std::chrono::steady_clock::time_point started;
    };

    std::shared_ptr<SshOutlet> m_outlet;
    quint64 m_session;
    SshSettings m_settings;
    SftpWorker m_sftp;
    int m_wake;
    std::atomic_bool m_stop = false;
    QMutex m_mutex;
    QByteArray m_outgoing;
    int m_columns = 80;
    int m_rows = 24;
    bool m_resizePending = false;
    /// Commands posted and not yet started; guarded by m_mutex.
    std::deque<Command> m_postedCommands;
    /// Set once the session has ended (abandonCommands()); guarded by m_mutex.
    bool m_commandsClosed = false;
    /// Commands under way; used only on the worker thread.
    std::deque<Command> m_commands;
    /// Seconds without traffic after which a keep-alive is sent; 0 for none.
    std::atomic_int m_keepAlive = 0;
    /// When the server last sent data or a keep-alive went out; used only on the worker thread.
    std::chrono::steady_clock::time_point m_lastTraffic;
};

} // namespace core
