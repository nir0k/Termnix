#include "core/SshWorker.h"

#include <optional>
#include <poll.h>
#include <vector>

namespace core {

namespace {

/// The longest wait, in milliseconds, for a running session to end.
constexpr unsigned long StopMs = 2000;

} // namespace

QString sshError(ssh_session session)
{
    return QString::fromUtf8(ssh_get_error(session));
}

ssh_session SshWorker::reach(const SshEndpoint &endpoint, int fd)
{
    ssh_session session = ssh_new();
    const QByteArray host = endpoint.host.toUtf8();
    const QByteArray user = endpoint.user.toUtf8();
    const QByteArray preferred =
        "^" + preferredHostKeyAlgorithms(endpoint.knownHostKeys).toLatin1();
    const unsigned int port = endpoint.port;
    const long timeout = m_settings.timeout;
    const int noConfig = 0;
    ssh_options_set(session, SSH_OPTIONS_HOST, host.constData());
    ssh_options_set(session, SSH_OPTIONS_PORT, &port);
    ssh_options_set(session, SSH_OPTIONS_USER, user.constData());
    ssh_options_set(session, SSH_OPTIONS_TIMEOUT, &timeout);
    ssh_options_set(session, SSH_OPTIONS_PROCESS_CONFIG, &noConfig);
    // Termnix keeps the trusted keys itself (verifyHost()); the files of OpenSSH must not change
    // which key the server is asked for.
    ssh_options_set(session, SSH_OPTIONS_KNOWNHOSTS, "/dev/null");
    ssh_options_set(session, SSH_OPTIONS_GLOBAL_KNOWNHOSTS, "/dev/null");
    if (preferred.size() > 1) {
        ssh_options_set(session, SSH_OPTIONS_HOSTKEYS, preferred.constData());
    }
    if (fd >= 0) {
        // The session owns the tunnel's end from here: freeing it closes the socket.
        const socket_t socket = fd;
        ssh_options_set(session, SSH_OPTIONS_FD, &socket);
    }

    if (ssh_connect(session) != SSH_OK) {
        qWarning("SSH connection to %s:%u failed: %s", host.constData(), port,
                 qPrintable(sshError(session)));
        report(Connection::State::Failed,
               endpoint.jumpName.isEmpty()
                   ? sshError(session)
                   : SshConnection::tr("The jump host %1 cannot be reached: %2")
                         .arg(endpoint.jumpName, sshError(session)));
        ssh_free(session);
        return nullptr;
    }
    // Closed while it connected: nothing is asked and no credentials are sent.
    if (m_stop || !verifyHost(session, endpoint) || !authenticate(session, endpoint)) {
        ssh_disconnect(session);
        ssh_free(session);
        return nullptr;
    }
    return session;
}

void SshWorker::run()
{
    report(Connection::State::Connecting);
    const QByteArray host = m_settings.host.toUtf8();
    const QByteArray user = m_settings.user.toUtf8();
    const unsigned int port = m_settings.port;
    // Each jump host's session carries a tunnel to the next server; the host's session is made
    // on the last tunnel's socket.
    std::vector<std::unique_ptr<SshTunnel>> tunnels;
    const auto closeTunnels = [&tunnels] {
        while (!tunnels.empty()) {
            tunnels.pop_back();
        }
    };
    int fd = -1;
    for (qsizetype i = 0; i < m_settings.jumps.size(); ++i) {
        const SshEndpoint &jump = m_settings.jumps.at(i);
        const SshEndpoint &next =
            i + 1 < m_settings.jumps.size() ? m_settings.jumps.at(i + 1) : m_settings;
        ssh_session session = m_stop ? nullptr : reach(jump, fd);
        QString error;
        std::unique_ptr<SshTunnel> tunnel =
            session ? SshTunnel::open(session, next.host, next.port, &error) : nullptr;
        if (session && !tunnel) {
            qWarning("SSH tunnel through %s to %s:%u failed: %s", qPrintable(jump.host),
                     qPrintable(next.host), next.port, qPrintable(error));
            report(Connection::State::Failed,
                   SshConnection::tr("The jump host %1 cannot reach %2: %3")
                       .arg(jump.jumpName, next.host, error));
        }
        if (!tunnel) {
            m_sftp.abandon(SshConnection::tr("The connection failed."));
            abandonCommands(SshConnection::tr("The connection failed."));
            closeTunnels();
            return;
        }
        fd = tunnel->socket();
        tunnels.push_back(std::move(tunnel));
    }

    ssh_session session = m_stop ? nullptr : reach(m_settings, fd);
    bool ok = session != nullptr;
    ssh_channel channel = ok && m_settings.shell ? ssh_channel_new(session) : nullptr;
    if (ok && m_settings.shell) {
        ok = openShell(session, channel);
    }
    if (!ok) {
        m_sftp.abandon(SshConnection::tr("The connection failed."));
        abandonCommands(SshConnection::tr("The connection failed."));
        if (channel) {
            ssh_channel_free(channel);
        }
        if (session) {
            ssh_disconnect(session);
            ssh_free(session);
        }
        closeTunnels();
        return;
    }
    qInfo("SSH session to %s@%s:%u opened%s", user.constData(), host.constData(), port,
          tunnels.empty() ? "" : " through jump hosts");
    report(Connection::State::Connected);
    const bool inOrder = relay(session, channel);

    // SFTP requests and commands still waiting fail before the session goes.
    m_sftp.abandon(SshConnection::tr("The connection closed."));
    abandonCommands(SshConnection::tr("The connection closed."));
    if (channel) {
        ssh_channel_close(channel);
        ssh_channel_free(channel);
    }
    ssh_disconnect(session);
    ssh_free(session);
    closeTunnels();
    qInfo("SSH session to %s:%u %s", host.constData(), port, inOrder ? "closed" : "lost");
    if (inOrder) {
        report(Connection::State::Closed);
    } else {
        report(Connection::State::Failed, SshConnection::tr("The connection was lost."));
    }
}

bool SshWorker::openShell(ssh_session session, ssh_channel channel)
{
    int columns = 0;
    int rows = 0;
    {
        const QMutexLocker lock(&m_mutex);
        columns = m_columns;
        rows = m_rows;
        m_resizePending = false;
    }
    if (ssh_channel_open_session(channel) != SSH_OK ||
        ssh_channel_request_pty_size(channel, m_settings.terminalType.constData(), columns, rows) !=
            SSH_OK ||
        ssh_channel_request_shell(channel) != SSH_OK) {
        qWarning("SSH shell on %s failed: %s", qPrintable(m_settings.host),
                 qPrintable(sshError(session)));
        report(Connection::State::Failed, sshError(session));
        return false;
    }
    return true;
}

int SshWorker::onData(ssh_session /*unused*/, ssh_channel /*unused*/, void *data, uint32_t len,
                      int /*unused*/, void *userdata)
{
    auto *self = static_cast<SshWorker *>(userdata);
    self->m_lastTraffic = std::chrono::steady_clock::now();
    self->tell([bytes = QByteArray(static_cast<const char *>(data), static_cast<qsizetype>(len))](
                   SshConnection *owner) { Q_EMIT owner->received(bytes); });
    return static_cast<int>(len);
}

int SshWorker::onWake(socket_t fd, int /*unused*/, void * /*unused*/)
{
    uint64_t value = 0;
    if (::read(fd, &value, sizeof(value)) < 0) {
        return 0; // nothing to read: woken by data on the session
    }
    return 0;
}

bool SshWorker::relay(ssh_session session, ssh_channel channel)
{
    ssh_channel_callbacks_struct callbacks{};
    callbacks.userdata = this;
    callbacks.channel_data_function = &SshWorker::onData;
    ssh_callbacks_init(&callbacks);
    if (channel) {
        ssh_set_channel_callbacks(channel, &callbacks);
    }

    ssh_event event = ssh_event_new();
    ssh_event_add_session(event, session);
    ssh_event_add_fd(event, m_wake, POLLIN, &SshWorker::onWake, nullptr);
    // Port forwarding starts while the session still waits for the server's answers.
    std::optional<SshForwarding> forwarding;
    if (channel && !m_settings.forwards.isEmpty()) {
        forwarding.emplace(session, event);
        const ForwardingReport started = forwarding->start(m_settings.forwards);
        tell([started](SshConnection *owner) {
            Q_EMIT owner->forwardingReported(started.opened, started.problems);
        });
    }
    ssh_set_blocking(session, 0);

    QByteArray pending;
    m_lastTraffic = std::chrono::steady_clock::now();
    while (!m_stop && ssh_is_connected(session) &&
           (!channel || (!ssh_channel_is_closed(channel) && !ssh_channel_is_eof(channel)))) {
        // While SFTP has work the loop only looks for data and goes on with it.
        const bool sftp = m_sftp.busy();
        if (ssh_event_dopoll(event, sftp ? 0 : 1000) == SSH_ERROR) {
            qWarning("SSH session to %s failed: %s", qPrintable(m_settings.host),
                     qPrintable(sshError(session)));
            break;
        }
        int columns = 0;
        int rows = 0;
        bool resize = false;
        {
            const QMutexLocker lock(&m_mutex);
            pending += m_outgoing;
            m_outgoing.clear();
            resize = m_resizePending;
            m_resizePending = false;
            columns = m_columns;
            rows = m_rows;
        }
        if (resize && channel) {
            ssh_channel_change_pty_size(channel, columns, rows);
        }
        if (!pending.isEmpty() && channel) {
            const int written = ssh_channel_write(channel, pending.constData(),
                                                  static_cast<uint32_t>(pending.size()));
            if (written == SSH_ERROR) {
                break;
            }
            pending.remove(0, written); // the rest waits for the channel window to open
        }
        // A quiet session sends an ignored message, so that routers on the way keep it and a
        // dead link shows as a write error; SFTP at work does so already. libssh has no client
        // keep-alive request of OpenSSH's kind. The interval may change while the session runs.
        const std::chrono::seconds keepAlive(m_keepAlive.load());
        if (keepAlive.count() > 0 && !sftp &&
            std::chrono::steady_clock::now() - m_lastTraffic >= keepAlive) {
            ssh_send_ignore(session, "");
            m_lastTraffic = std::chrono::steady_clock::now();
        }
        if (sftp) {
            // SFTP works in blocking mode; one step keeps the terminal waiting only briefly.
            ssh_set_blocking(session, 1);
            m_sftp.step(session);
            ssh_set_blocking(session, 0);
        }
        if (forwarding) {
            forwarding->step();
        }
        stepCommands(session);
    }
    // A shell that exits ends its channel; a lost link ends the session without that.
    const bool inOrder =
        m_stop || (channel && (ssh_channel_is_eof(channel) ||
                               (ssh_channel_is_closed(channel) && ssh_is_connected(session))));
    forwarding.reset();
    // The callbacks live on this stack: data arriving later, while SFTP or the channel closes,
    // must not reach them.
    if (channel) {
        ssh_remove_channel_callbacks(channel, &callbacks);
    }
    ssh_event_remove_fd(event, m_wake);
    ssh_event_remove_session(event, session);
    ssh_event_free(event);
    ssh_set_blocking(session, 1);
    return inOrder;
}

SshConnection::SshConnection(SshSettings settings, QObject *parent)
    : Connection(parent)
    , m_settings(std::move(settings))
    , m_sftp(new Sftp(this))
    , m_outlet(std::make_shared<SshOutlet>(this))
{}

bool SshConnection::postSftp(const SftpJob &job)
{
    return m_worker && m_worker->postSftp(job);
}

void SshConnection::cancelSftp(quint64 id)
{
    if (m_worker) {
        m_worker->cancelSftp(id);
    }
}

SshConnection::~SshConnection()
{
    stopWorker();
    m_outlet->detach();
}

void SshConnection::open()
{
    stopWorker();
    m_signInRefused = false;
    m_worker = std::make_shared<SshWorker>(m_outlet, m_session, m_settings);
    m_worker->resize(m_columns, m_rows);
    m_thread = QThread::create([worker = m_worker] { worker->run(); });
    connect(m_thread, &QThread::finished, m_thread, &QObject::deleteLater);
    m_thread->start();
}

void SshConnection::close()
{
    stopWorker();
    setState(State::Closed);
}

void SshConnection::stopWorker()
{
    if (!m_worker) {
        return;
    }
    // From here the worker's reports about the session no longer count.
    ++m_session;
    m_worker->stop();
    // A running session ends at once, its forwarded ports free and its half-sent files deleted:
    // that is worth a short wait. A worker held up by a server that does not answer is left to
    // end by itself; it keeps itself alive and frees everything it has.
    if (m_thread && state() == State::Connected) {
        m_thread->wait(StopMs);
    }
    m_thread.clear();
    m_worker.reset();
}

void SshConnection::write(const QByteArray &data)
{
    if (m_worker && state() == State::Connected) {
        m_worker->write(data);
    }
}

void SshConnection::resize(int columns, int rows, int /*widthPx*/, int /*heightPx*/)
{
    m_columns = columns;
    m_rows = rows;
    if (m_worker) {
        m_worker->resize(columns, rows);
    }
}

} // namespace core
