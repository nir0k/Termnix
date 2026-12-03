#include "core/SshForwarding.h"

#include "core/SshConnection.h"

#include <QtLogging>

#include <array>
#include <cerrno>
#include <cstring>
#include <netdb.h>
#include <poll.h>
#include <unistd.h>

namespace core {

namespace {

/// How much one connection moves in one step, so that a busy one never holds up the terminal.
constexpr qsizetype StepBytes = qsizetype{256} * 1024;
/// How long a listening socket rests when the system has no room for another connection.
constexpr std::chrono::seconds AcceptPause(1);
/// The size of one read.
constexpr size_t Chunk = size_t{32} * 1024;

/// Wakes the session's loop; the work is done in step().
int onSocket(socket_t /*fd*/, int /*revents*/, void * /*userdata*/)
{
    return 0;
}

/// Returns the text of an errno value.
QString systemError(int error)
{
    return QString::fromLocal8Bit(std::strerror(error));
}

/// Tells whether an accept() failed for want of descriptors or memory: the connection stays in the
/// queue, and the socket would wake the loop for it at once, again and again.
bool outOfRoom(int error)
{
    return error == EMFILE || error == ENFILE || error == ENOBUFS || error == ENOMEM;
}

/// Returns an address to listen on or connect to: localhost for an empty one.
QByteArray addressOrLocal(const QString &address)
{
    return address.isEmpty() ? QByteArrayLiteral("localhost") : address.toUtf8();
}

/// Resolves an address and port for a stream socket; the result is freed with freeaddrinfo().
addrinfo *resolve(const QByteArray &host, int port, bool passive, QString *error)
{
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICSERV | (passive ? AI_PASSIVE : 0);
    addrinfo *result = nullptr;
    const int rc =
        getaddrinfo(host.constData(), QByteArray::number(port).constData(), &hints, &result);
    if (rc != 0) {
        *error = QString::fromLocal8Bit(gai_strerror(rc));
        return nullptr;
    }
    return result;
}

} // namespace

/// One forwarded connection: a socket on this computer paired with a channel of the session.
struct SshForwarding::Link
{
    enum class Stage {
        /// A dynamic rule's client is telling where to connect.
        Socks,
        /// The channel to the destination is being opened.
        Opening,
        /// A remote rule's socket is connecting to the destination.
        Connecting,
        /// Data moves both ways.
        Active,
    };
    Stage stage = Stage::Opening;
    /// The socket and, once opened, the channel.
    ChannelPipe pipe;
    /// Where the channel goes, while Opening.
    QByteArray host;
    quint16 port = 0;
    /// The addresses not tried yet, the next one last, while Connecting.
    std::vector<Address> addresses;
    /// The client's address, which the server may log.
    QByteArray origin = QByteArrayLiteral("127.0.0.1");
    int originPort = 0;
    bool dynamic = false;
    SocksHandshake socks;
    short events = 0;
    bool done = false;
};

SshForwarding::SshForwarding(ssh_session session, ssh_event event)
    : m_session(session)
    , m_event(event)
{}

SshForwarding::~SshForwarding()
{
    for (const auto &link : m_links) {
        close(*link);
    }
    for (const Listener &l : m_listeners) {
        if (!l.resume) {
            ssh_event_remove_fd(m_event, l.fd);
        }
        ::close(l.fd);
    }
    // The server stops listening on the remote ports when the session ends.
}

ForwardingReport SshForwarding::start(const QList<Forward> &rules)
{
    ForwardingReport report;
    for (const Forward &rule : rules) {
        const QString error =
            rule.type == Forward::Type::Remote ? listenRemote(rule) : listen(rule);
        if (error.isEmpty()) {
            qInfo("Port forward %s opened", qPrintable(forwardText(rule)));
            report.opened.append(forwardText(rule));
        } else {
            qWarning("Port forward %s failed: %s", qPrintable(forwardText(rule)),
                     qPrintable(error));
            report.problems.append(
                SshConnection::tr("%1 cannot be opened: %2").arg(forwardText(rule), error));
        }
    }
    return report;
}

QString SshForwarding::listen(const Forward &rule)
{
    QString error;
    const QByteArray host =
        rule.bindAddress.isEmpty() ? QByteArrayLiteral("127.0.0.1") : rule.bindAddress.toUtf8();
    addrinfo *found = resolve(host, rule.bindPort, true, &error);
    if (!found) {
        return error;
    }
    // The first address that can be listened on is used; one may lack its address family here.
    int fd = -1;
    int saved = 0;
    for (const addrinfo *a = found; a && fd < 0; a = a->ai_next) {
        fd = ::socket(a->ai_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        const int on = 1;
        bool ok = fd >= 0;
        ok = ok && ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on)) == 0;
        ok = ok && ::bind(fd, a->ai_addr, a->ai_addrlen) == 0;
        ok = ok && ::listen(fd, SOMAXCONN) == 0;
        if (!ok) {
            saved = errno;
            if (fd >= 0) {
                ::close(fd);
            }
            fd = -1;
        }
    }
    freeaddrinfo(found);
    if (fd < 0) {
        return systemError(saved);
    }
    ssh_event_add_fd(m_event, fd, POLLIN, &onSocket, nullptr);
    m_listeners.push_back({.rule = rule, .fd = fd, .resume = std::nullopt});
    return {};
}

QString SshForwarding::listenRemote(const Forward &rule)
{
    // Where the connections go is resolved once, so that accepting them never waits for DNS.
    QString error;
    addrinfo *found = resolve(addressOrLocal(rule.destHost), rule.destPort, false, &error);
    if (!found) {
        return error;
    }
    RemotePort remote{.rule = rule, .boundPort = 0, .addresses = {}};
    for (const addrinfo *a = found; a; a = a->ai_next) {
        Address &address = remote.addresses.emplace_back();
        std::memcpy(&address.address, a->ai_addr, a->ai_addrlen);
        address.length = a->ai_addrlen;
    }
    freeaddrinfo(found);
    // "localhost" for an empty address, as OpenSSH asks: the server's loopback.
    if (ssh_channel_listen_forward(m_session, addressOrLocal(rule.bindAddress).constData(),
                                   rule.bindPort, &remote.boundPort) != SSH_OK) {
        return QString::fromUtf8(ssh_get_error(m_session));
    }
    if (remote.boundPort == 0) {
        remote.boundPort = rule.bindPort;
    }
    m_remote.push_back(remote);
    return {};
}

void SshForwarding::step()
{
    acceptLocal();
    acceptRemote();
    for (const auto &link : m_links) {
        advance(*link);
    }
    std::erase_if(m_links, [this](const std::unique_ptr<Link> &link) {
        if (link->done) {
            close(*link);
        }
        return link->done;
    });
}

void SshForwarding::acceptLocal()
{
    for (Listener &l : m_listeners) {
        if (l.resume) {
            if (std::chrono::steady_clock::now() < *l.resume) {
                continue;
            }
            l.resume.reset();
            ssh_event_add_fd(m_event, l.fd, POLLIN, &onSocket, nullptr);
        }
        while (true) {
            sockaddr_storage peer{};
            socklen_t length = sizeof(peer);
            const int fd = ::accept4(l.fd, reinterpret_cast<sockaddr *>(&peer), &length,
                                     SOCK_NONBLOCK | SOCK_CLOEXEC);
            if (fd < 0) {
                if (outOfRoom(errno)) {
                    qWarning("Port forward %s cannot take a connection now: %s",
                             qPrintable(forwardText(l.rule)), std::strerror(errno));
                    ssh_event_remove_fd(m_event, l.fd);
                    l.resume = std::chrono::steady_clock::now() + AcceptPause;
                }
                break;
            }
            auto link = std::make_unique<Link>();
            link->pipe.fd = fd;
            std::array<char, NI_MAXHOST> host{};
            std::array<char, NI_MAXSERV> service{};
            if (getnameinfo(reinterpret_cast<sockaddr *>(&peer), length, host.data(), host.size(),
                            service.data(), service.size(), NI_NUMERICHOST | NI_NUMERICSERV) == 0) {
                link->origin = host.data();
                link->originPort = QByteArray(service.data()).toInt();
            }
            if (l.rule.type == Forward::Type::Dynamic) {
                link->stage = Link::Stage::Socks;
                link->dynamic = true;
            } else {
                link->host = addressOrLocal(l.rule.destHost);
                link->port = static_cast<quint16>(l.rule.destPort);
            }
            m_links.push_back(std::move(link));
        }
    }
}

void SshForwarding::acceptRemote()
{
    if (m_remote.empty()) {
        return;
    }
    while (true) {
        int port = 0;
        ssh_channel channel = ssh_channel_open_forward_port(m_session, 0, &port, nullptr, nullptr);
        if (!channel) {
            return;
        }
        const auto remote = std::ranges::find(m_remote, port, &RemotePort::boundPort);
        if (remote == m_remote.end()) {
            qWarning("A forwarded connection to the server's port %d is refused", port);
            ssh_channel_close(channel);
            ssh_channel_free(channel);
            continue;
        }
        auto link = std::make_unique<Link>();
        link->pipe.channel = channel;
        link->addresses.assign(remote->addresses.rbegin(), remote->addresses.rend());
        connectNext(*link);
        m_links.push_back(std::move(link));
    }
}

void SshForwarding::connectNext(Link &link)
{
    while (!link.addresses.empty()) {
        if (link.pipe.fd >= 0) {
            watch(link, 0);
            ::close(link.pipe.fd);
        }
        const Address next = link.addresses.back();
        link.addresses.pop_back();
        link.pipe.fd =
            ::socket(next.address.ss_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        const int rc =
            link.pipe.fd < 0
                ? -1
                : ::connect(link.pipe.fd, reinterpret_cast<const sockaddr *>(&next.address),
                            next.length);
        if (rc == 0 || errno == EINPROGRESS) {
            link.stage = rc == 0 ? Link::Stage::Active : Link::Stage::Connecting;
            watch(link, POLLOUT);
            return;
        }
        qWarning("A forwarded connection was not made: %s", std::strerror(errno));
    }
    link.done = true;
}

void SshForwarding::advance(Link &link)
{
    if (link.stage == Link::Stage::Socks) {
        std::array<char, 512> buffer{};
        const ssize_t r = ::recv(link.pipe.fd, buffer.data(), buffer.size(), MSG_DONTWAIT);
        if (r == 0 || (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
            link.done = true;
            return;
        }
        if (r > 0) {
            const QByteArray answer = link.socks.feed(QByteArray(buffer.data(), r));
            if (!answer.isEmpty()) {
                ::send(link.pipe.fd, answer.constData(), static_cast<size_t>(answer.size()),
                       MSG_DONTWAIT | MSG_NOSIGNAL);
            }
            if (link.socks.state() == SocksHandshake::State::Failed) {
                link.done = true;
                return;
            }
            if (link.socks.state() == SocksHandshake::State::Done) {
                link.host = link.socks.host().toUtf8();
                link.port = link.socks.port();
                link.pipe.toRemote = link.socks.rest();
                link.stage = Link::Stage::Opening;
            }
        }
        if (link.stage == Link::Stage::Socks) {
            watch(link, POLLIN);
            return;
        }
    }
    if (link.stage == Link::Stage::Opening) {
        // The socket waits, unread, while the server answers.
        watch(link, 0);
        if (!link.pipe.channel) {
            link.pipe.channel = ssh_channel_new(m_session);
        }
        const int rc =
            link.pipe.channel
                ? ssh_channel_open_forward(link.pipe.channel, link.host.constData(), link.port,
                                           link.origin.constData(), link.originPort)
                : SSH_ERROR;
        if (rc == SSH_AGAIN) {
            return;
        }
        if (rc != SSH_OK) {
            qInfo("A forwarded connection to %s:%u was refused: %s", link.host.constData(),
                  link.port, ssh_get_error(m_session));
            if (link.dynamic) {
                const QByteArray reply = SocksHandshake::reply(SocksHandshake::HostUnreachable);
                ::send(link.pipe.fd, reply.constData(), static_cast<size_t>(reply.size()),
                       MSG_DONTWAIT | MSG_NOSIGNAL);
            }
            link.done = true;
            return;
        }
        if (link.dynamic) {
            const QByteArray reply = SocksHandshake::reply(SocksHandshake::Succeeded);
            ::send(link.pipe.fd, reply.constData(), static_cast<size_t>(reply.size()),
                   MSG_DONTWAIT | MSG_NOSIGNAL);
        }
        link.stage = Link::Stage::Active;
    }
    if (link.stage == Link::Stage::Connecting) {
        pollfd p{.fd = link.pipe.fd, .events = POLLOUT, .revents = 0};
        if (::poll(&p, 1, 0) <= 0) {
            watch(link, POLLOUT);
            return;
        }
        int error = 0;
        socklen_t length = sizeof(error);
        ::getsockopt(link.pipe.fd, SOL_SOCKET, SO_ERROR, &error, &length);
        if (error != 0) {
            qWarning("A forwarded connection was not made: %s", std::strerror(error));
            connectNext(link);
            return;
        }
        link.stage = Link::Stage::Active;
    }
    const int events = link.pipe.pump();
    link.done = events < 0;
    watch(link, static_cast<short>(std::max(events, 0)));
}

int ChannelPipe::pump()
{
    std::array<char, Chunk> buffer{};
    // From the channel to the socket, while the socket takes it.
    for (qsizetype moved = 0; moved < StepBytes;) {
        if (toLocal.isEmpty()) {
            const int n = ssh_channel_read_nonblocking(channel, buffer.data(),
                                                       static_cast<uint32_t>(buffer.size()), 0);
            if (n == SSH_ERROR) {
                return -1;
            }
            if (n <= 0) {
                break;
            }
            toLocal = QByteArray(buffer.data(), n);
        }
        const ssize_t w = ::send(fd, toLocal.constData(), static_cast<size_t>(toLocal.size()),
                                 MSG_DONTWAIT | MSG_NOSIGNAL);
        if (w < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
            return -1;
        }
        if (w <= 0) {
            break;
        }
        toLocal.remove(0, w);
        moved += w;
        if (!toLocal.isEmpty()) {
            break;
        }
    }
    if (toLocal.isEmpty() && !shutWrite && ssh_channel_is_eof(channel)) {
        ::shutdown(fd, SHUT_WR);
        shutWrite = true;
    }

    // From the socket to the channel, as far as the channel's window allows.
    for (qsizetype moved = 0; moved < StepBytes;) {
        const uint32_t window = ssh_channel_window_size(channel);
        if (window == 0) {
            break;
        }
        if (toRemote.isEmpty()) {
            if (localEof) {
                break;
            }
            const ssize_t r =
                ::recv(fd, buffer.data(), std::min<size_t>(window, buffer.size()), MSG_DONTWAIT);
            if (r == 0) {
                localEof = true;
                ssh_channel_send_eof(channel);
                break;
            }
            if (r < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK) {
                    return -1;
                }
                break;
            }
            toRemote = QByteArray(buffer.data(), r);
        }
        const auto size = static_cast<uint32_t>(std::min<qsizetype>(toRemote.size(), window));
        const int w = ssh_channel_write(channel, toRemote.constData(), size);
        if (w == SSH_ERROR) {
            return -1;
        }
        if (w <= 0) {
            break;
        }
        toRemote.remove(0, w);
        moved += w;
    }

    if (ssh_channel_is_closed(channel) || (localEof && shutWrite)) {
        return -1;
    }
    // Reading waits while the channel has no room; writing, while the socket has none.
    const bool canRead = !localEof && toRemote.isEmpty() && ssh_channel_window_size(channel) > 0;
    return (canRead ? POLLIN : 0) | (toLocal.isEmpty() ? 0 : POLLOUT);
}

void SshForwarding::watch(Link &link, short events)
{
    if (link.events == events) {
        return;
    }
    if (link.events != 0) {
        ssh_event_remove_fd(m_event, link.pipe.fd);
    }
    if (events != 0) {
        ssh_event_add_fd(m_event, link.pipe.fd, events, &onSocket, nullptr);
    }
    link.events = events;
}

void SshForwarding::close(Link &link)
{
    watch(link, 0);
    if (link.pipe.channel) {
        ssh_channel_close(link.pipe.channel);
        ssh_channel_free(link.pipe.channel);
        link.pipe.channel = nullptr;
    }
    if (link.pipe.fd >= 0) {
        ::close(link.pipe.fd);
        link.pipe.fd = -1;
    }
}

} // namespace core
