#pragma once

// The way to the next server through a jump host, used by SshWorker; not part of the module's
// interface.

#include <QString>

#include <atomic>
#include <libssh/libssh.h>
#include <memory>
#include <thread>

namespace core {

/// A "direct-tcpip" channel of a jump host's session to the next server, carried to one end of a
/// socket pair; the session to the next server is made on the other end (socket()). A thread of
/// the tunnel's own moves the data between them until the tunnel is destroyed or either side
/// closes.
///
/// libssh has ProxyJump of its own, but it stops the jump threads of every session in the
/// process through one global flag when any session disconnects, and its errors reach only its
/// log; each tunnel here stops on its own and says why it failed.
class SshTunnel
{
public:
    /// Opens the channel and starts moving data.
    ///
    /// @param session The jump host's session, connected and signed in; the tunnel takes it over
    ///        and frees it, also when opening fails.
    /// @param host The next server's address, as the jump host resolves it.
    /// @param port The next server's port.
    /// @param error Receives libssh's reason when opening fails.
    /// @return The tunnel, or null when the channel or the socket pair cannot be opened.
    static std::unique_ptr<SshTunnel> open(ssh_session session, const QString &host, quint16 port,
                                           QString *error);

    /// Stops the thread, closes the channel and the jump host's session.
    ~SshTunnel();

    SshTunnel(const SshTunnel &) = delete;
    SshTunnel &operator=(const SshTunnel &) = delete;

    /// Returns the end of the socket pair the next session uses (SSH_OPTIONS_FD). The session
    /// that connects on it closes it when it disconnects or is freed; the tunnel never does.
    int socket() const { return m_outer; }

private:
    SshTunnel(ssh_session session, ssh_channel channel, int inner, int outer);

    /// Moves data between the channel and the inner end until stopped or either side closes,
    /// then shuts the inner end so that the next session sees the end.
    void run();

    ssh_session m_session;
    ssh_channel m_channel;
    int m_inner;
    int m_outer;
    std::atomic_bool m_stop = false;
    std::thread m_thread;
};

} // namespace core
