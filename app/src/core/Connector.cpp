#include "core/Connector.h"

#include "core/Library.h"
#include "core/Recoder.h"
#include "core/SerialConnection.h"
#include "core/SshConnection.h"
#include "core/TelnetConnection.h"

#include <QCoreApplication>

namespace core {

namespace {

/// Returns the credentials a host signs in with: its identity's or its own.
std::pair<QString, Credentials> credentialsOf(const Host &host, const Library &library)
{
    if (!host.identityId.isEmpty()) {
        if (const std::optional<Identity> identity = library.identity(host.identityId)) {
            return {QStringLiteral("identity"), identity->credentials};
        }
    }
    return {QStringLiteral("host"), host.credentials};
}

/// Converts the stored serial line settings to Qt's.
SerialSettings serialSettings(const SerialLine &line)
{
    SerialSettings s;
    s.device = line.device;
    s.baudRate = line.baudRate;
    s.dataBits = static_cast<QSerialPort::DataBits>(std::clamp(line.dataBits, 5, 8));
    if (line.parity == u"even") {
        s.parity = QSerialPort::EvenParity;
    } else if (line.parity == u"odd") {
        s.parity = QSerialPort::OddParity;
    } else if (line.parity == u"mark") {
        s.parity = QSerialPort::MarkParity;
    } else if (line.parity == u"space") {
        s.parity = QSerialPort::SpaceParity;
    }
    s.stopBits = line.stopBits == 2 ? QSerialPort::TwoStop : QSerialPort::OneStop;
    if (line.flowControl == u"hardware") {
        s.flowControl = QSerialPort::HardwareControl;
    } else if (line.flowControl == u"software") {
        s.flowControl = QSerialPort::SoftwareControl;
    }
    if (line.enter == u"cr") {
        s.enter = QByteArray("\r");
    } else if (line.enter == u"lf") {
        s.enter = QByteArray("\n");
    } else {
        s.enter = QByteArray("\r\n");
    }
    s.localEcho = line.localEcho;
    return s;
}

/// Returns how an SSH server on the way is signed in to, with its secrets read from the library.
SshEndpoint sshEndpoint(const Host &host, const Library &library)
{
    const auto [owner, credentials] = credentialsOf(host, library);
    const QString ownerId = owner == u"identity" ? host.identityId : host.id;
    SshEndpoint e;
    e.host = host.address;
    e.port = static_cast<quint16>(host.port);
    e.user = credentials.user;
    // The agent belongs to the key methods; a password sign-in does not try its keys first.
    e.useAgent = credentials.useAgent && credentials.method != AuthMethod::Password;
    e.knownHostKeys = library.hostKeysFor(host.address, host.port);
    e.hostId = host.id;
    if (credentials.method == AuthMethod::Password) {
        e.password = library.password(owner, ownerId).value_or(QString());
    } else if (!credentials.keyId.isEmpty()) {
        e.keyText = library.privateKey(credentials.keyId).value_or(QString());
        e.keyPassphrase = library.passphrase(credentials.keyId).value_or(QString());
        if (credentials.method == AuthMethod::Certificate) {
            e.certificate = credentials.certificate;
        }
    }
    return e;
}

/// Returns how an SSH host is reached and signed in to, through its jump hosts; no value when
/// they cannot be used.
std::optional<SshSettings> sshSettings(const Host &host, const Library &library,
                                       const ConnectOptions &options)
{
    const JumpChain chain = jumpChain(host, library);
    if (!chain.error.isEmpty()) {
        qWarning("The jump hosts of a host cannot be used; it is not connected to");
        return std::nullopt;
    }
    SshSettings s;
    static_cast<SshEndpoint &>(s) = sshEndpoint(host, library);
    if (options.askPassword) {
        s.password.clear();
    }
    s.timeout = options.timeout;
    s.keepAlive = host.keepAlive;
    s.forwards = host.forwards;
    for (const Host &jump : chain.hosts) {
        SshEndpoint e = sshEndpoint(jump, library);
        e.jumpName = jump.name;
        s.jumps.append(e);
    }
    return s;
}

} // namespace

JumpChain jumpChain(const Host &host, const Library &library)
{
    JumpChain chain;
    if (host.protocol != Protocol::Ssh) {
        return chain;
    }
    QStringList seen{host.id};
    for (QString id = host.jumpHostId; !id.isEmpty();) {
        const std::optional<Host> jump = library.host(id);
        const QString cover = library.protectionOf(id);
        if (!library.isUnlocked(cover)) {
            // A locked jump host shows only its name; one in a locked collection, nothing.
            chain.lockedItem = cover;
            if (jump) {
                chain.error =
                    QCoreApplication::translate("core::Connector", "The jump host %1 is locked.")
                        .arg(jump->name);
            } else {
                const std::optional<Collection> c = library.collection(cover);
                chain.error =
                    QCoreApplication::translate("core::Connector",
                                                "The jump host is in the locked collection %1.")
                        .arg(c ? c->name : QString());
            }
            return chain;
        }
        if (!jump) {
            chain.error = QCoreApplication::translate("core::Connector",
                                                      "The jump host of %1 no longer exists.")
                              .arg(host.name);
            return chain;
        }
        if (jump->protocol != Protocol::Ssh) {
            chain.error = QCoreApplication::translate("core::Connector",
                                                      "The jump host %1 is not an SSH host.")
                              .arg(jump->name);
            return chain;
        }
        if (seen.contains(id)) {
            chain.error = QCoreApplication::translate("core::Connector",
                                                      "The jump hosts of %1 lead in a circle.")
                              .arg(host.name);
            return chain;
        }
        seen.append(id);
        chain.hosts.prepend(*jump);
        id = jump->jumpHostId;
    }
    return chain;
}

std::unique_ptr<Connection> makeConnection(const Host &host, const Library &library,
                                           const ConnectOptions &options)
{
    switch (host.protocol) {
    case Protocol::Serial:
        return std::make_unique<SerialConnection>(serialSettings(host.serial));
    case Protocol::Telnet: {
        auto telnet =
            std::make_unique<TelnetConnection>(host.address, static_cast<quint16>(host.port));
        // The host's own username and password are typed at the server's prompts, in its
        // encoding; Telnet hosts have no identity.
        Recoder recoder(host.encoding);
        telnet->setLogin(
            recoder.toHost(host.credentials.user.toUtf8()),
            recoder.toHost(
                library.password(QStringLiteral("host"), host.id).value_or(QString()).toUtf8()));
        return telnet;
    }
    case Protocol::Ssh:
        break;
    }
    std::optional<SshSettings> s = sshSettings(host, library, options);
    return s ? std::make_unique<SshConnection>(*s) : nullptr;
}

std::unique_ptr<SshConnection> makeFilesConnection(const Host &host, const Library &library,
                                                   const ConnectOptions &options)
{
    std::optional<SshSettings> s = sshSettings(host, library, options);
    if (!s) {
        return nullptr;
    }
    // Only terminal sessions forward ports: a Files tab would hold the same ones.
    s->shell = false;
    s->forwards.clear();
    return std::make_unique<SshConnection>(*s);
}

QString hostUser(const Host &host, const Library &library)
{
    return credentialsOf(host, library).second.user;
}

QString hostAddressText(const Host &host, const Library &library)
{
    if (host.protocol == Protocol::Serial) {
        return QStringLiteral("%1 · %2").arg(host.serial.device).arg(host.serial.baudRate);
    }
    const QString user = hostUser(host, library);
    const int standard = host.protocol == Protocol::Telnet ? 23 : 22;
    QString text = user.isEmpty() ? host.address : user + u'@' + host.address;
    if (host.port != standard) {
        text += u':' + QString::number(host.port);
    }
    return text;
}

} // namespace core
