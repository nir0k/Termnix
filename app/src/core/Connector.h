#pragma once

#include "core/Connection.h"
#include "core/Model.h"

#include <memory>

namespace core {

class Library;
class SshConnection;

/// The jump hosts an SSH host is reached through, or why they cannot be used.
struct JumpChain
{
    /// The jump hosts, the first one reached directly; empty for a direct connection.
    QList<Host> hosts;
    /// Why the host cannot be reached, in the interface language; empty when it can.
    QString error;
    /// The locked protected item (a host or a collection) to unlock before connecting; empty
    /// when none is in the way.
    QString lockedItem;
};

/// Follows a host's jump hosts: each one's own jump host in turn.
///
/// @param host The host; a Telnet or serial host has none.
/// @param library The library that holds the jump hosts.
/// @return The chain; with an error when a jump host is gone, is not an SSH host, leads back
///         to a host already on the way, or is locked.
JumpChain jumpChain(const Host &host, const Library &library);

/// How a connection is made, beside what its host says.
struct ConnectOptions
{
    /// Seconds each step of reaching an SSH server may take.
    int timeout = 15;
    /// Whether the password of the host itself is asked for, whatever the library keeps.
    bool askPassword = false;
};

/// Makes the connection of a host: SSH, Telnet or serial, with the credentials of its identity
/// or its own read from the library, reached through its jump hosts. The connection is not
/// opened.
///
/// @param host The host.
/// @param library The library that holds the host's secrets, identity, key, jump hosts and
///        trusted host keys.
/// @param options How it is made.
/// @return The connection; null for an SSH host whose jump hosts cannot be used (see
///         jumpChain()), which is never connected to directly instead.
std::unique_ptr<Connection> makeConnection(const Host &host, const Library &library,
                                           const ConnectOptions &options = {});

/// Makes an SSH connection of a host that carries only SFTP, without a shell, for a Files tab
/// opened without a session. The connection is not opened.
///
/// @param host An SSH host.
/// @param library The library that holds the host's secrets, identity, key, jump hosts and
///        trusted host keys.
/// @param options How it is made.
/// @return The connection; null when the host's jump hosts cannot be used.
std::unique_ptr<SshConnection> makeFilesConnection(const Host &host, const Library &library,
                                                   const ConnectOptions &options = {});

/// Returns the username a host signs in with: its identity's when it uses one, else its own.
QString hostUser(const Host &host, const Library &library);

/// Returns the address shown for a host: `user@address[:port]` or the serial device and line.
QString hostAddressText(const Host &host, const Library &library);

} // namespace core
