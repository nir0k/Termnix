#include "app/ScreenWatch.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>

namespace app {

namespace {

constexpr QLatin1StringView Login1("org.freedesktop.login1");

/// Returns the object path of the person's graphical session: the Display property of their
/// logind user. Asked by user rather than by process, since a Flatpak app does not run inside
/// the session's own scope.
QString displaySession(const QDBusConnection &bus)
{
    QDBusMessage get = QDBusMessage::createMethodCall(
        QString(Login1), QStringLiteral("/org/freedesktop/login1/user/self"),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    get << QStringLiteral("org.freedesktop.login1.User") << QStringLiteral("Display");
    const QDBusMessage reply = bus.call(get);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        qInfo("Screen locks are not followed: logind does not answer (%s)",
              qPrintable(reply.errorMessage()));
        return {};
    }
    // The property is a struct (session id, object path) inside a variant.
    const auto argument =
        reply.arguments().constFirst().value<QDBusVariant>().variant().value<QDBusArgument>();
    QString id;
    QDBusObjectPath path;
    argument.beginStructure();
    argument >> id >> path;
    argument.endStructure();
    return path.path();
}

} // namespace

ScreenWatch::ScreenWatch(QObject *parent)
    : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        qInfo("Screen locks are not followed: no system bus");
        return;
    }
    bus.connect(QString(Login1), QStringLiteral("/org/freedesktop/login1"),
                QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("PrepareForSleep"),
                this, SLOT(onPrepareForSleep(bool)));
    const QString session = displaySession(bus);
    if (session.isEmpty() || session == u"/") {
        return;
    }
    bus.connect(QString(Login1), session, QStringLiteral("org.freedesktop.login1.Session"),
                QStringLiteral("Lock"), this, SLOT(onLock()));
    bus.connect(QString(Login1), session, QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("PropertiesChanged"), this,
                SLOT(onPropertiesChanged(QString, QVariantMap, QStringList)));
}

void ScreenWatch::onLock()
{
    Q_EMIT locked();
}

void ScreenWatch::onPropertiesChanged(const QString & /*interface*/, const QVariantMap &changed,
                                      const QStringList & /*invalidated*/)
{
    if (changed.value(QStringLiteral("LockedHint")).toBool()) {
        Q_EMIT locked();
    }
}

void ScreenWatch::onPrepareForSleep(bool start)
{
    if (start) {
        Q_EMIT locked();
    }
}

} // namespace app
