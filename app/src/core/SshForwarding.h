#pragma once

// The port forwarding of SshConnection, run by SshWorker; not part of the module's interface.

#include "core/Model.h"
#include "core/Socks.h"

#include <QStringList>

#include <chrono>
#include <libssh/libssh.h>
#include <memory>
#include <optional>
#include <sys/socket.h>
#include <vector>

namespace core {

/// A socket paired with an open channel, data moved both ways without waiting: what one side
/// sends reaches the other, an end on one side ends that direction on the other, and the side
/// that cannot take more holds the other back. Used by forwarded connections and jump tunnels.
///
/// libssh's connectors do the same, but close the socket themselves when the channel ends, so
/// that its owner cannot tell whether to close it again.
struct ChannelPipe
{
    /// The socket; never closed by the pipe.
    int fd = -1;
    ssh_channel channel = nullptr;
    /// Data from the channel the socket has not taken yet.
    QByteArray toLocal{};
    /// Data from the socket the channel has not taken yet.
    QByteArray toRemote{};
    bool localEof = false;
    bool shutWrite = false;

    /// Moves what can be moved now, a limited amount so that others get their turn.
    ///
    /// @return The poll events the socket should wake the loop for (POLLIN, POLLOUT, both or
    ///         none), or -1 when the pipe is over: both sides ended, or either failed.
    int pump();
};

/// What starting the forwarding rules gave, in the interface language.
struct ForwardingReport
{
    /// The rules that work (forwardText()).
    QStringList opened;
    /// The rules that do not, each with the reason.
    QStringList problems;
};

/// The port forwarding of one SSH session: listening sockets on this computer for local and dynamic
/// rules, ports on the server for remote ones, and every connection made through them, each a
/// socket paired with a channel.
///
/// It lives on the session's worker thread and works within its event loop: the sockets wake
/// the loop through the session's event, and step() does what can be done without waiting, so
/// that the terminal never waits for a forwarded connection. Not safe for use from other threads.
class SshForwarding
{
public:
    /// Prepares the forwarding of a session; nothing is opened until start().
    ///
    /// @param session The signed-in session; it must outlive this object.
    /// @param event The session's event, which the sockets are added to; it must outlive this
    ///        object.
    SshForwarding(ssh_session session, ssh_event event);
    /// Closes every listening socket and forwarded connection.
    ~SshForwarding();

    SshForwarding(const SshForwarding &) = delete;
    SshForwarding &operator=(const SshForwarding &) = delete;

    /// Opens the listening sockets and asks the server for the remote ports. The session must
    /// still be in blocking mode: the server's answers are waited for.
    ///
    /// @param rules The rules.
    /// @return The rules that work and why the others do not; a rule that fails leaves the rest
    ///         and the session working.
    ForwardingReport start(const QList<Forward> &rules);

    /// Accepts new connections and moves data, without waiting; called after each poll of the
    /// event, with the session in non-blocking mode.
    void step();

private:
    struct Link;

    /// An address a remote rule's connections go to.
    struct Address
    {
        sockaddr_storage address{};
        socklen_t length = 0;
    };

    /// A listening socket of a local or dynamic rule.
    struct Listener
    {
        Forward rule;
        int fd = -1;
        /// When it is watched again after the system had no room for a connection; no value while
        /// it is watched.
        std::optional<std::chrono::steady_clock::time_point> resume;
    };

    /// A port the server listens on for a remote rule, and where its connections go.
    struct RemotePort
    {
        Forward rule;
        int boundPort = 0;
        /// The destination's addresses, tried in turn.
        std::vector<Address> addresses;
    };

    /// Opens the listening socket of a local or dynamic rule; returns why it failed, or empty.
    QString listen(const Forward &rule);
    /// Asks the server to listen for a remote rule; returns why it failed, or empty.
    QString listenRemote(const Forward &rule);
    /// Accepts the connections waiting on the listening sockets.
    void acceptLocal();
    /// Accepts the channels the server opened for remote ports.
    void acceptRemote();
    /// Starts connecting a remote rule's connection to its next address; marks it done when none
    /// is left.
    void connectNext(Link &link);
    /// Takes a connection one step further; marks it done when it is over.
    void advance(Link &link);
    /// Sets what a connection's socket wakes the loop for (POLLIN, POLLOUT or nothing).
    void watch(Link &link, short events);
    /// Closes a connection's socket and channel.
    void close(Link &link);

    ssh_session m_session;
    ssh_event m_event;
    std::vector<Listener> m_listeners;
    std::vector<RemotePort> m_remote;
    std::vector<std::unique_ptr<Link>> m_links;
};

} // namespace core
