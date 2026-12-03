// Commands run on the host in channels of their own beside the shell (SshConnection::runCommand),
// and the keep-alive changed while the session runs.

#include "core/SshWorker.h"

#include <array>

namespace core {

namespace {

/// How long a command may run before it is stopped.
constexpr std::chrono::seconds CommandTimeout(30);
/// How much output a command may write before it is stopped.
constexpr qsizetype MaxCommandOutput = qsizetype{4} * 1024 * 1024;

} // namespace

quint64 SshConnection::runCommand(const QByteArray &command)
{
    const quint64 id = ++m_lastCommand;
    if (!m_worker || state() != State::Connected || !m_worker->postCommand(id, command)) {
        QMetaObject::invokeMethod(
            this,
            [this, id] { Q_EMIT commandFinished(id, {}, tr("The session is not connected.")); },
            Qt::QueuedConnection);
    }
    return id;
}

void SshConnection::setKeepAlive(int seconds)
{
    m_settings.keepAlive = std::max(seconds, 0);
    if (m_worker) {
        m_worker->setKeepAlive(m_settings.keepAlive);
    }
}

void SshWorker::finishCommand(quint64 id, const QByteArray &output, const QString &error) const
{
    m_outlet->post([id, output, error](SshConnection *owner) {
        Q_EMIT owner->commandFinished(id, output, error);
    });
}

void SshWorker::stepCommands(ssh_session session)
{
    {
        const QMutexLocker lock(&m_mutex);
        while (!m_postedCommands.empty()) {
            Command command = std::move(m_postedCommands.front());
            m_postedCommands.pop_front();
            m_commands.push_back(std::move(command));
        }
    }
    for (auto it = m_commands.begin(); it != m_commands.end();) {
        Command &c = *it;
        QString error;
        bool done = false;
        if (!c.channel) {
            c.channel = ssh_channel_new(session);
            if (!c.channel) {
                error = sshError(session);
            }
        }
        // Each step goes on as far as it can; SSH_AGAIN waits for the server's answer, which
        // wakes the loop.
        if (error.isEmpty() && c.step == Command::Step::Open) {
            const int rc = ssh_channel_open_session(c.channel);
            if (rc == SSH_OK) {
                c.step = Command::Step::Exec;
            } else if (rc != SSH_AGAIN) {
                error = sshError(session);
            }
        }
        if (error.isEmpty() && c.step == Command::Step::Exec) {
            const int rc = ssh_channel_request_exec(c.channel, c.command.constData());
            if (rc == SSH_OK) {
                c.step = Command::Step::Read;
                // The command reads nothing: its standard input ends at once.
                if (ssh_channel_send_eof(c.channel) == SSH_ERROR) {
                    error = sshError(session);
                }
            } else if (rc != SSH_AGAIN) {
                error = sshError(session);
            }
        }
        if (error.isEmpty() && c.step == Command::Step::Read) {
            // The end of the output is seen before reading, so that everything sent before it
            // is in the channel's buffer by then.
            const bool eof = ssh_channel_is_eof(c.channel) != 0;
            std::array<char, 16384> buffer{};
            for (const int stderrStream : {0, 1}) {
                int n = 0;
                while ((n = ssh_channel_read_nonblocking(c.channel, buffer.data(), buffer.size(),
                                                         stderrStream)) > 0) {
                    if (stderrStream == 0) { // the errors of the command are not kept
                        c.output.append(buffer.data(), n);
                    }
                }
                if (n == SSH_ERROR) {
                    error = sshError(session);
                }
            }
            if (c.output.size() > MaxCommandOutput) {
                error = SshConnection::tr("The command wrote too much.");
            }
            done = eof;
        }
        if (error.isEmpty() && !done &&
            std::chrono::steady_clock::now() - c.started > CommandTimeout) {
            error = SshConnection::tr("The command did not finish in time.");
        }
        if (!error.isEmpty() || done) {
            if (!error.isEmpty()) {
                qWarning("SSH command on %s failed: %s", qPrintable(m_settings.host),
                         qPrintable(error));
            }
            finishCommand(c.id, error.isEmpty() ? c.output : QByteArray(), error);
            if (c.channel) {
                ssh_channel_close(c.channel);
                ssh_channel_free(c.channel);
            }
            it = m_commands.erase(it);
        } else {
            ++it;
        }
    }
}

void SshWorker::abandonCommands(const QString &why)
{
    std::deque<Command> posted;
    {
        const QMutexLocker lock(&m_mutex);
        m_commandsClosed = true;
        posted.swap(m_postedCommands);
    }
    for (const Command &c : posted) {
        finishCommand(c.id, {}, why);
    }
    for (const Command &c : m_commands) {
        finishCommand(c.id, {}, why);
        if (c.channel) {
            ssh_channel_free(c.channel);
        }
    }
    m_commands.clear();
}

} // namespace core
