#include "core/Sftp.h"

#include "core/SftpWorker.h"
#include "core/SshConnection.h"

#include <QMetaObject>

#include <array>
#include <utility>

namespace core {

QString sftpJoined(const QString &folder, const QString &name)
{
    return folder.endsWith(u'/') ? folder + name : folder + u'/' + name;
}

quint32 modeBits(QFileDevice::Permissions permissions)
{
    quint32 mode = 0;
    const std::array<std::pair<QFileDevice::Permission, quint32>, 9> bits{
        {{QFileDevice::ReadOwner, 0400},
         {QFileDevice::WriteOwner, 0200},
         {QFileDevice::ExeOwner, 0100},
         {QFileDevice::ReadGroup, 040},
         {QFileDevice::WriteGroup, 020},
         {QFileDevice::ExeGroup, 010},
         {QFileDevice::ReadOther, 04},
         {QFileDevice::WriteOther, 02},
         {QFileDevice::ExeOther, 01}}};
    for (const auto &[permission, bit] : bits) {
        if (permissions.testFlag(permission)) {
            mode |= bit;
        }
    }
    return mode;
}

Sftp::Sftp(SshConnection *connection)
    : QObject(connection)
    , m_connection(connection)
{}

quint64 Sftp::post(SftpJob job)
{
    job.id = ++m_next;
    const quint64 id = job.id;
    if (m_connection->state() != Connection::State::Connected || !m_connection->postSftp(job)) {
        QMetaObject::invokeMethod(
            this,
            [this, id] { Q_EMIT finished(id, Outcome::Failed, tr("The connection is not open.")); },
            Qt::QueuedConnection);
    }
    return id;
}

quint64 Sftp::list(const QString &path)
{
    return post({.id = 0,
                 .kind = SftpJob::Kind::List,
                 .paths = {path},
                 .target = {},
                 .existing = Existing::Replace});
}

quint64 Sftp::makeDirectory(const QString &path)
{
    return post({.id = 0,
                 .kind = SftpJob::Kind::MakeDirectory,
                 .paths = {path},
                 .target = {},
                 .existing = Existing::Replace});
}

quint64 Sftp::rename(const QString &from, const QString &to)
{
    return post({.id = 0,
                 .kind = SftpJob::Kind::Rename,
                 .paths = {from},
                 .target = to,
                 .existing = Existing::Replace});
}

quint64 Sftp::remove(const QStringList &paths)
{
    return post({.id = 0,
                 .kind = SftpJob::Kind::Remove,
                 .paths = paths,
                 .target = {},
                 .existing = Existing::Replace});
}

quint64 Sftp::upload(const QStringList &localPaths, const QString &remoteDir, Existing existing)
{
    return post({.id = 0,
                 .kind = SftpJob::Kind::Upload,
                 .paths = localPaths,
                 .target = remoteDir,
                 .existing = existing});
}

quint64 Sftp::download(const QStringList &remotePaths, const QString &localDir, Existing existing)
{
    return post({.id = 0,
                 .kind = SftpJob::Kind::Download,
                 .paths = remotePaths,
                 .target = localDir,
                 .existing = existing});
}

void Sftp::cancel(quint64 id)
{
    m_connection->cancelSftp(id);
}

QString Sftp::statusText(int status)
{
    switch (status) {
    case SSH_FX_NO_SUCH_FILE:
    case SSH_FX_NO_SUCH_PATH:
        return tr("No such file or folder.");
    case SSH_FX_PERMISSION_DENIED:
        return tr("Permission denied.");
    case SSH_FX_FILE_ALREADY_EXISTS:
        return tr("It exists already.");
    case SSH_FX_WRITE_PROTECT:
        return tr("The place is read-only.");
    case SSH_FX_NO_MEDIA:
        return tr("There is no medium.");
    case SSH_FX_FAILURE:
        return tr("The server refused it.");
    case SSH_FX_CONNECTION_LOST:
    case SSH_FX_NO_CONNECTION:
        return tr("The connection is lost.");
    default:
        return {};
    }
}

} // namespace core
