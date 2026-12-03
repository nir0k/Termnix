#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace core {

/// How a host is reached.
enum class Protocol { Ssh, Telnet, Serial };

/// How an SSH sign-in proves who the user is.
enum class AuthMethod { Password, Key, Certificate };

/// Returns the stored name of a protocol: `ssh`, `telnet` or `serial`.
QString protocolKey(Protocol protocol);
/// Returns the protocol of a stored name; SSH for a name Termnix does not know.
Protocol protocolFromKey(const QString &key);
/// Returns the stored name of a sign-in method: `password`, `key` or `certificate`.
QString authMethodKey(AuthMethod method);
/// Returns the sign-in method of a stored name; Password for a name Termnix does not know.
AuthMethod authMethodFromKey(const QString &key);

/// A username and one sign-in method, kept by an identity or by a host itself.
struct Credentials
{
    QString user{};
    AuthMethod method = AuthMethod::Password;
    /// The password: no value when it was not read or is not to be changed; an empty string
    /// removes it. Read with Library::password().
    std::optional<QString> password = std::nullopt;
    /// The key of the keychain used by the key and certificate methods.
    QString keyId{};
    /// The OpenSSH certificate (`*-cert.pub` text) of the certificate method.
    QString certificate{};
    /// Whether keys of the SSH agent are tried as well.
    bool useAgent = true;

    friend bool operator==(const Credentials &, const Credentials &) = default;
};

/// The line settings of a serial host.
struct SerialLine
{
    QString device{};
    int baudRate = 115200;
    int dataBits = 8;
    /// `none`, `even`, `odd`, `mark` or `space`.
    QString parity = QStringLiteral("none");
    int stopBits = 1;
    /// `none`, `hardware` or `software`.
    QString flowControl = QStringLiteral("none");
    /// What Enter sends: `crlf`, `cr` or `lf`.
    QString enter = QStringLiteral("crlf");
    bool localEcho = false;

    friend bool operator==(const SerialLine &, const SerialLine &) = default;
};

/// Returns the character encodings a host can use, UTF-8 first; the names are those
/// QStringDecoder and QStringEncoder accept.
QStringList hostEncodings();

/// A port forwarding rule of an SSH host.
struct Forward
{
    enum class Type {
        /// A port on this computer leads to an address as the server reaches it.
        Local,
        /// A port on the server leads to an address as this computer reaches it.
        Remote,
        /// A SOCKS5 proxy on this computer: each connection names its address.
        Dynamic,
    };
    Type type = Type::Local;
    /// Where it listens: on this computer for local and dynamic rules, on the server for remote
    /// ones; empty for localhost.
    QString bindAddress{};
    /// The port it listens on, 1 to 65535.
    int bindPort = 0;
    /// Where connections go; unused by dynamic rules.
    QString destHost{};
    int destPort = 0;

    friend bool operator==(const Forward &, const Forward &) = default;
};

/// Returns a rule as it is shown and logged, in OpenSSH's manner, such as
/// "L 127.0.0.1:8080 → db.internal:5432" or "D 127.0.0.1:1080 (SOCKS5)".
QString forwardText(const Forward &forward);
/// Returns forwarding rules as the JSON text the library stores.
QString forwardsToJson(const QList<Forward> &forwards);
/// Reads forwarding rules from the library's JSON text; rules it cannot read are left out.
QList<Forward> forwardsFromJson(const QString &text);

/// Returns serial settings as the JSON text the library stores.
QString serialToJson(const SerialLine &line);
/// Reads serial settings from the library's JSON text; defaults for missing values.
SerialLine serialFromJson(const QString &text);

/// A collection of hosts and other collections.
struct Collection
{
    QString id{};
    /// The parent collection; empty at the top level.
    QString parentId{};
    QString name{};
    QString description{};
    /// A tag colour key, a custom `#rrggbb` colour, or empty for the default.
    QString color{};
    /// One of the item icons.
    QString icon = QStringLiteral("Server");
    /// The order among its siblings.
    int position = 0;
    /// Whether the collection is unfolded in the sidebar.
    bool expanded = true;
    /// The identity filled in when a host is created in the collection.
    QString defaultIdentityId{};
    /// The jump host filled in when a host is created in the collection.
    QString defaultJumpHostId{};
    /// The terminal colour scheme of its hosts; empty to take the parent collection's.
    QString scheme{};
    /// The protected item that covers the collection: the collection itself when it is protected,
    /// or its nearest protected parent; empty when none. Set by the library, not saved.
    QString protection{};

    friend bool operator==(const Collection &, const Collection &) = default;
};

/// The keep-alive interval in seconds offered when it is turned on. Hosts saved or exported before
/// the interval was kept have it too.
constexpr int DefaultKeepAlive = 60;

/// A saved connection.
struct Host
{
    QString id{};
    /// The collection; empty for a host outside every collection.
    QString collectionId{};
    QString name{};
    QString description{};
    /// Its own colour, or empty to take the collection's.
    QString color{};
    QString icon = QStringLiteral("Server");
    bool favorite = false;
    int position = 0;
    Protocol protocol = Protocol::Ssh;
    QString address{};
    int port = 22;
    /// The identity it signs in with; empty when it keeps its own credentials.
    QString identityId{};
    /// Its own credentials, used when identityId is empty; Telnet uses the user and password.
    Credentials credentials;
    /// The SSH host an SSH host is reached through; empty to connect directly. A jump host may
    /// have a jump host of its own, never forming a loop.
    QString jumpHostId{};
    /// Seconds without traffic after which an SSH session sends a keep-alive; 0 for none, as new
    /// hosts have it.
    int keepAlive = 0;
    /// Typed into the shell of an SSH session once it opens; empty for none.
    QString startupCommand{};
    /// The character encoding of an SSH or Telnet session, one of hostEncodings().
    QString encoding = QStringLiteral("UTF-8");
    /// The colour scheme of its terminals, or empty to take the collection's.
    QString scheme{};
    /// The port forwarding rules of an SSH host, used by its terminal sessions.
    QList<Forward> forwards;
    SerialLine serial;
    /// When it was last connected, in milliseconds since the epoch; 0 for never.
    qint64 lastConnected = 0;
    /// The protected item that covers the host: the host itself when it is protected, or its
    /// nearest protected collection; empty when none. While it is locked, a protected host shows
    /// only its name, icon, colour, description and place. Set by the library, not saved.
    QString protection{};

    friend bool operator==(const Host &, const Host &) = default;
};

/// Reusable credentials.
struct Identity
{
    QString id{};
    QString name{};
    Credentials credentials;

    friend bool operator==(const Identity &, const Identity &) = default;
};

/// An SSH key pair kept in the keychain.
struct Key
{
    QString id{};
    QString name{};
    /// The OpenSSH key type, such as `ssh-ed25519` or `sk-ssh-ed25519@openssh.com`.
    QString type{};
    /// The public key line.
    QString publicKey{};
    /// The private key in OpenSSH format: no value when not read or not to be changed.
    std::optional<QString> privateKey = std::nullopt;
    /// The passphrase of the private key: no value when not read or not to be changed.
    std::optional<QString> passphrase = std::nullopt;
};

} // namespace core
