#include "app/FileSource.h"

#include "core/SshConnection.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace app {

namespace {} // namespace

QString FileSource::parentOf(const QString &path) const
{
    if (!isRemote()) {
        QDir dir(path);
        return dir.cdUp() ? dir.absolutePath() : path;
    }
    QString trimmed = path;
    while (trimmed.size() > 1 && trimmed.endsWith(u'/')) {
        trimmed.chop(1);
    }
    const qsizetype slash = trimmed.lastIndexOf(u'/');
    return slash <= 0 ? QStringLiteral("/") : trimmed.left(slash);
}

QString FileSource::joined(const QString &folder, const QString &name) const
{
    if (!isRemote()) {
        return QDir(folder).filePath(name);
    }
    return core::sftpJoined(folder, name);
}

void LocalSource::list(const QString &path)
{
    const QDir dir(path.isEmpty() ? QDir::homePath() : path);
    if (!dir.exists() || !dir.isReadable()) {
        Q_EMIT failed(tr("%1 cannot be opened.").arg(dir.absolutePath()));
        return;
    }
    QList<core::RemoteEntry> entries;
    const QFileInfoList infos =
        dir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                          QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &info : infos) {
        entries.append({.name = info.fileName(),
                        .size = info.isDir() ? 0 : info.size(),
                        .permissions = core::modeBits(info.permissions()),
                        .modified = info.lastModified().toSecsSinceEpoch(),
                        .directory = info.isDir(),
                        .link = info.isSymLink()});
    }
    Q_EMIT listed(dir.absolutePath(), entries);
}

void LocalSource::makeDirectory(const QString &path)
{
    if (!QDir().mkdir(path)) {
        Q_EMIT failed(tr("%1 cannot be created.").arg(QFileInfo(path).fileName()));
        return;
    }
    Q_EMIT changed();
}

void LocalSource::rename(const QString &from, const QString &to)
{
    if (!QFile::rename(from, to)) {
        Q_EMIT failed(tr("%1 cannot be renamed.").arg(QFileInfo(from).fileName()));
        return;
    }
    Q_EMIT changed();
}

void LocalSource::remove(const QStringList &paths)
{
    for (const QString &path : paths) {
        const QFileInfo info(path);
        const bool removed = info.isDir() && !info.isSymLink() ? QDir(path).removeRecursively()
                                                               : QFile::remove(path);
        if (!removed) {
            Q_EMIT failed(tr("%1 cannot be deleted.").arg(info.fileName()));
            Q_EMIT changed();
            return;
        }
    }
    Q_EMIT changed();
}

void RemoteSource::setSftp(core::Sftp *sftp)
{
    for (const QMetaObject::Connection &wire : std::as_const(m_wires)) {
        disconnect(wire);
    }
    m_wires.clear();
    m_changes.clear();
    m_listing = 0;
    m_sftp = sftp;
    if (sftp) {
        m_wires.append(connect(
            sftp, &core::Sftp::listed, this,
            [this](quint64 id, const QString &path, const QList<core::RemoteEntry> &entries) {
                if (id == m_listing) {
                    Q_EMIT listed(path, entries);
                }
            }));
        m_wires.append(
            connect(sftp, &core::Sftp::finished, this,
                    [this](quint64 id, core::Sftp::Outcome outcome, const QString &error) {
                        const bool change = m_changes.remove(id);
                        if (outcome == core::Sftp::Outcome::Failed && (change || id == m_listing)) {
                            Q_EMIT failed(error);
                        }
                        if (change) {
                            Q_EMIT changed();
                        }
                    }));
        m_wires.append(connect(sftp->connection(), &core::Connection::stateChanged, this,
                               &RemoteSource::readyChanged));
        m_wires.append(connect(sftp, &QObject::destroyed, this, &RemoteSource::readyChanged));
    }
    Q_EMIT readyChanged();
}

bool RemoteSource::isReady() const
{
    return m_sftp && m_sftp->connection()->state() == core::Connection::State::Connected;
}

void RemoteSource::list(const QString &path)
{
    if (m_sftp) {
        m_listing = m_sftp->list(path);
    }
}

void RemoteSource::makeDirectory(const QString &path)
{
    if (m_sftp) {
        track(m_sftp->makeDirectory(path));
    }
}

void RemoteSource::rename(const QString &from, const QString &to)
{
    if (m_sftp) {
        track(m_sftp->rename(from, to));
    }
}

void RemoteSource::remove(const QStringList &paths)
{
    if (m_sftp) {
        track(m_sftp->remove(paths));
    }
}

} // namespace app
