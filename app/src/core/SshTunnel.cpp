#include "core/SshTunnel.h"

#include "core/SshForwarding.h"

#include <QtLogging>

#include <array>
#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>

namespace core {

namespace {

/// Wakes the tunnel's loop; the pipe does the work.
int onSocket(socket_t /*fd*/, int /*revents*/, void * /*userdata*/)
{
    return 0;
}

} // namespace

std::unique_ptr<SshTunnel> SshTunnel::open(ssh_session session, const QString &host, quint16 port,
                                           QString *error)
{
    const auto fail = [&](ssh_channel channel, const QString &reason = {}) {
        *error = reason.isEmpty() ? QString::fromUtf8(ssh_get_error(session)) : reason;
        if (channel) {
            ssh_channel_free(channel);
        }
        ssh_disconnect(session);
        ssh_free(session);
        return nullptr;
    };
    ssh_channel channel = ssh_channel_new(session);
    // The origin is only what the jump host logs; OpenSSH sends the same.
    if (!channel || ssh_channel_open_forward(channel, host.toUtf8().constData(), port, "127.0.0.1",
                                             0) != SSH_OK) {
        return fail(channel);
    }
    std::array<int, 2> pair{-1, -1};
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair.data()) != 0) {
        return fail(channel, QString::fromLocal8Bit(strerror(errno)));
    }
    return std::unique_ptr<SshTunnel>(new SshTunnel(session, channel, pair[0], pair[1]));
}

SshTunnel::SshTunnel(ssh_session session, ssh_channel channel, int inner, int outer)
    : m_session(session)
    , m_channel(channel)
    , m_inner(inner)
    , m_outer(outer)
{
    // From here on only the thread uses the session, until it is joined.
    m_thread = std::thread([this] { run(); });
}

SshTunnel::~SshTunnel()
{
    m_stop = true;
    m_thread.join();
    ssh_channel_close(m_channel);
    ssh_channel_free(m_channel);
    ssh_disconnect(m_session);
    ssh_free(m_session);
    ::close(m_inner);
}

void SshTunnel::run()
{
    // The pipe moves the data; the socket wakes the loop only for what the pipe can do.
    ssh_set_blocking(m_session, 0);
    ssh_event event = ssh_event_new();
    ssh_event_add_session(event, m_session);
    ChannelPipe pipe{.fd = m_inner, .channel = m_channel};
    int watched = 0;
    // The wait is short so that stopping never takes long.
    while (!m_stop) {
        const int events = pipe.pump();
        if (events < 0) {
            break;
        }
        if (events != watched) {
            if (watched != 0) {
                ssh_event_remove_fd(event, m_inner);
            }
            if (events != 0) {
                ssh_event_add_fd(event, m_inner, static_cast<short>(events), &onSocket, nullptr);
            }
            watched = events;
        }
        if (ssh_event_dopoll(event, 200) == SSH_ERROR) {
            qWarning("SSH jump tunnel failed: %s", ssh_get_error(m_session));
            break;
        }
    }
    if (watched != 0) {
        ssh_event_remove_fd(event, m_inner);
    }
    ssh_event_remove_session(event, m_session);
    ssh_event_free(event);
    ::shutdown(m_inner, SHUT_RDWR);
}

} // namespace core
