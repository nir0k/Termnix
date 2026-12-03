// The functions of the data model (Model.h): stored names, JSON forms and texts of its values.

#include "core/Model.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using namespace Qt::StringLiterals;

namespace core {

namespace {

/// Returns how a rule's type is stored: `local`, `remote` or `dynamic`.
QString forwardTypeKey(Forward::Type type)
{
    switch (type) {
    case Forward::Type::Remote:
        return u"remote"_s;
    case Forward::Type::Dynamic:
        return u"dynamic"_s;
    case Forward::Type::Local:
        break;
    }
    return u"local"_s;
}

/// Returns an address with its port, in brackets when it is an IPv6 address; localhost for an
/// empty address.
QString hostPort(const QString &address, int port)
{
    const QString host = address.isEmpty() ? u"localhost"_s : address;
    return (host.contains(u':') ? u'[' + host + u']' : host) + u':' + QString::number(port);
}

} // namespace

QString forwardText(const Forward &f)
{
    switch (f.type) {
    case Forward::Type::Dynamic:
        return u"D "_s + hostPort(f.bindAddress, f.bindPort) + u" (SOCKS5)"_s;
    case Forward::Type::Remote:
        return u"R "_s + hostPort(f.bindAddress, f.bindPort) + u" → "_s +
               hostPort(f.destHost, f.destPort);
    case Forward::Type::Local:
        break;
    }
    return u"L "_s + hostPort(f.bindAddress, f.bindPort) + u" → "_s +
           hostPort(f.destHost, f.destPort);
}

QString forwardsToJson(const QList<Forward> &forwards)
{
    QJsonArray rules;
    for (const Forward &f : forwards) {
        rules.append(QJsonObject{{u"type"_s, forwardTypeKey(f.type)},
                                 {u"bind"_s, f.bindAddress},
                                 {u"bindPort"_s, f.bindPort},
                                 {u"dest"_s, f.destHost},
                                 {u"destPort"_s, f.destPort}});
    }
    return rules.isEmpty() ? QString()
                           : QString::fromUtf8(QJsonDocument(rules).toJson(QJsonDocument::Compact));
}

QList<Forward> forwardsFromJson(const QString &text)
{
    QList<Forward> forwards;
    const QJsonArray rules = QJsonDocument::fromJson(text.toUtf8()).array();
    for (const QJsonValue v : rules) {
        const QJsonObject o = v.toObject();
        Forward f;
        const QString type = o.value(u"type").toString();
        if (type == u"remote") {
            f.type = Forward::Type::Remote;
        } else if (type == u"dynamic") {
            f.type = Forward::Type::Dynamic;
        } else if (type != u"local") {
            continue;
        }
        f.bindAddress = o.value(u"bind").toString();
        f.bindPort = o.value(u"bindPort").toInt();
        f.destHost = o.value(u"dest").toString();
        f.destPort = o.value(u"destPort").toInt();
        if (f.bindPort >= 1 && f.bindPort <= 65535) {
            forwards.append(f);
        }
    }
    return forwards;
}

QStringList hostEncodings()
{
    return {u"UTF-8"_s,      u"windows-1251"_s, u"KOI8-R"_s,     u"IBM866"_s,
            u"ISO-8859-1"_s, u"ISO-8859-2"_s,   u"ISO-8859-5"_s, u"windows-1252"_s,
            u"Shift_JIS"_s,  u"GB18030"_s,      u"EUC-KR"_s};
}

SerialLine serialFromJson(const QString &text)
{
    SerialLine line;
    const QJsonObject o = QJsonDocument::fromJson(text.toUtf8()).object();
    line.device = o.value(u"device").toString();
    line.baudRate = o.value(u"baud").toInt(line.baudRate);
    line.dataBits = o.value(u"dataBits").toInt(line.dataBits);
    line.parity = o.value(u"parity").toString(line.parity);
    line.stopBits = o.value(u"stopBits").toInt(line.stopBits);
    line.flowControl = o.value(u"flow").toString(line.flowControl);
    line.enter = o.value(u"enter").toString(line.enter);
    line.localEcho = o.value(u"localEcho").toBool(line.localEcho);
    return line;
}

QString serialToJson(const SerialLine &line)
{
    const QJsonObject o{{u"device"_s, line.device},     {u"baud"_s, line.baudRate},
                        {u"dataBits"_s, line.dataBits}, {u"parity"_s, line.parity},
                        {u"stopBits"_s, line.stopBits}, {u"flow"_s, line.flowControl},
                        {u"enter"_s, line.enter},       {u"localEcho"_s, line.localEcho}};
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

QString protocolKey(Protocol protocol)
{
    switch (protocol) {
    case Protocol::Telnet:
        return QStringLiteral("telnet");
    case Protocol::Serial:
        return QStringLiteral("serial");
    case Protocol::Ssh:
        break;
    }
    return QStringLiteral("ssh");
}

Protocol protocolFromKey(const QString &key)
{
    if (key == u"telnet") {
        return Protocol::Telnet;
    }
    if (key == u"serial") {
        return Protocol::Serial;
    }
    return Protocol::Ssh;
}

QString authMethodKey(AuthMethod method)
{
    switch (method) {
    case AuthMethod::Key:
        return QStringLiteral("key");
    case AuthMethod::Certificate:
        return QStringLiteral("certificate");
    case AuthMethod::Password:
        break;
    }
    return QStringLiteral("password");
}

AuthMethod authMethodFromKey(const QString &key)
{
    if (key == u"key") {
        return AuthMethod::Key;
    }
    if (key == u"certificate") {
        return AuthMethod::Certificate;
    }
    return AuthMethod::Password;
}

} // namespace core
