// Transfers of SftpWorker: looking through folders, then sending or receiving each file with
// several requests outstanding.

#include "core/SftpWorker.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>
#include <fcntl.h>

namespace core {

namespace {

/// The number of requests a transfer keeps outstanding, so that the network stays busy.
constexpr std::size_t Depth = 16;

} // namespace

bool SftpWorker::failTransfer(Transfer &t, const QString &error)
{
    closeFile(t, false);
    qWarning("An SFTP transfer failed: %s", qPrintable(error));
    finish(t.job.id, Sftp::Outcome::Failed, error);
    return false;
}

bool SftpWorker::startTransfer(Transfer &t)
{
    const bool upload = t.job.kind == SftpJob::Kind::Upload;
    for (const QString &source : t.job.paths) {
        Item item;
        item.source = source;
        if (upload) {
            const QFileInfo info(source);
            if (!info.exists()) {
                return failTransfer(t,
                                    Sftp::tr("%1: no such file or folder.").arg(info.fileName()));
            }
            if (!info.isFile() && !info.isDir()) {
                return failTransfer(
                    t, Sftp::tr("%1: only files and folders can be sent.").arg(info.fileName()));
            }
            item.target = sftpJoined(t.job.target, info.fileName());
            item.directory = info.isDir();
            item.size = info.isDir() ? 0 : info.size();
        } else {
            const std::optional<RemoteEntry> entry = stat(source);
            if (!entry) {
                return failTransfer(t, error(source));
            }
            const QString name = sftpBaseName(source);
            if (!sftpIsEntryName(name)) {
                return failTransfer(t, Sftp::tr("%1: this name cannot be used.").arg(source));
            }
            item.target = QDir(t.job.target).filePath(name);
            item.directory = entry->directory;
            item.size = entry->directory ? 0 : entry->size;
        }
        t.items.append(item);
        t.total += item.size;
        if (item.directory) {
            t.scan.append(item);
        }
    }
    return true;
}

bool SftpWorker::scanFolder(Transfer &t)
{
    const Item folder = t.scan.takeFirst();
    // A folder is created before what it holds: its items come later in the list.
    const auto add = [&t](const Item &child) {
        t.items.append(child);
        t.total += child.size;
        if (child.directory) {
            t.scan.append(child);
        }
    };
    if (t.job.kind == SftpJob::Kind::Upload) {
        const QFileInfoList children = QDir(folder.source)
                                           .entryInfoList(QDir::AllEntries | QDir::Hidden |
                                                              QDir::System | QDir::NoDotAndDotDot,
                                                          QDir::Name);
        for (const QFileInfo &info : children) {
            // A link to a folder is left out: it may lead back into the tree.
            if (info.isSymLink() && info.isDir()) {
                continue;
            }
            // So are pipes, sockets and devices: opening one may wait forever.
            if (info.exists() && !info.isFile() && !info.isDir()) {
                qWarning("%s is not a file or a folder and is not sent",
                         qPrintable(info.filePath()));
                continue;
            }
            add({.source = info.filePath(),
                 .target = sftpJoined(folder.target, info.fileName()),
                 .directory = info.isDir(),
                 .size = info.isDir() ? 0 : info.size()});
        }
        return true;
    }
    const auto children = listFolder(folder.source);
    if (!children) {
        return failTransfer(t, error(folder.source));
    }
    for (const RemoteEntry &child : *children) {
        if (child.link && child.directory) {
            continue;
        }
        add({.source = sftpJoined(folder.source, child.name),
             .target = QDir(folder.target).filePath(child.name),
             .directory = child.directory,
             .size = child.directory ? 0 : child.size});
    }
    return true;
}

bool SftpWorker::openItem(Transfer &t)
{
    const bool upload = t.job.kind == SftpJob::Kind::Upload;
    const Item item = t.items.at(t.next);
    if (item.directory) {
        // An existing folder is merged.
        if (upload) {
            const std::optional<RemoteEntry> existing = stat(item.target);
            if (!(existing && existing->directory) &&
                sftp_mkdir(m_sftp, item.target.toUtf8().constData(), 0755) != SSH_OK) {
                return failTransfer(t, error(item.target));
            }
        } else if (!QDir().mkpath(item.target)) {
            return failTransfer(
                t, Sftp::tr("%1: the folder cannot be created.").arg(sftpBaseName(item.target)));
        }
        ++t.next;
        return true;
    }
    const bool exists = upload ? stat(item.target).has_value() : QFileInfo::exists(item.target);
    if (exists && t.job.existing == Existing::Skip) {
        t.done += item.size;
        ++t.next;
        return true;
    }
    t.local.setFileName(upload ? item.source : item.target);
    if (upload) {
        if (!t.local.open(QIODevice::ReadOnly)) {
            return failTransfer(
                t, Sftp::tr("%1: %2").arg(sftpBaseName(item.source), t.local.errorString()));
        }
        t.remote = sftp_open(m_sftp, item.target.toUtf8().constData(), O_WRONLY | O_CREAT | O_TRUNC,
                             static_cast<mode_t>(modeBits(t.local.permissions())));
    } else {
        t.remote = sftp_open(m_sftp, item.source.toUtf8().constData(), O_RDONLY, 0);
        if (t.remote && !t.local.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            const QString why = t.local.errorString();
            sftp_close(t.remote);
            t.remote = nullptr;
            return failTransfer(t, Sftp::tr("%1: %2").arg(sftpBaseName(item.target), why));
        }
    }
    if (!t.remote) {
        t.local.close();
        return failTransfer(t, error(upload ? item.target : item.source));
    }
    t.open = true;
    t.requested = 0;
    t.written = 0;
    t.eof = false;
    return true;
}

bool SftpWorker::pump(Transfer &t)
{
    const Item &item = t.items.at(t.next);
    if (t.job.kind == SftpJob::Kind::Upload) {
        while (t.inflight.size() < Depth && !t.eof) {
            const QByteArray chunk = t.local.read(m_writeSize);
            if (chunk.isEmpty()) {
                if (t.local.error() != QFileDevice::NoError) {
                    return failTransfer(t, Sftp::tr("%1: %2").arg(sftpBaseName(item.source),
                                                                  t.local.errorString()));
                }
                t.eof = true;
                break;
            }
            sftp_aio aio = nullptr;
            if (sftp_aio_begin_write(t.remote, chunk.constData(), static_cast<size_t>(chunk.size()),
                                     &aio) < 0) {
                return failTransfer(t, error(item.target));
            }
            t.inflight.emplace_back(aio, chunk.size());
            t.requested += chunk.size();
        }
    } else {
        while (t.inflight.size() < Depth && !t.eof && t.requested < item.size) {
            const qint64 length = std::min(m_readSize, item.size - t.requested);
            sftp_aio aio = nullptr;
            if (sftp_aio_begin_read(t.remote, static_cast<size_t>(length), &aio) < 0) {
                return failTransfer(t, error(item.source));
            }
            t.inflight.emplace_back(aio, length);
            t.requested += length;
        }
    }
    if (t.inflight.empty()) {
        // What is still buffered reaches the disk before the file counts as received.
        if (t.job.kind == SftpJob::Kind::Download && !t.local.flush()) {
            return failTransfer(
                t, Sftp::tr("%1: %2").arg(sftpBaseName(item.target), t.local.errorString()));
        }
        const bool closed = closeFile(t, true);
        ++t.next;
        return closed || failTransfer(t, error(item.target));
    }

    auto [aio, length] = t.inflight.front();
    t.inflight.pop_front();
    if (t.job.kind == SftpJob::Kind::Upload) {
        const ssize_t sent = sftp_aio_wait_write(&aio);
        if (sent < 0) {
            return failTransfer(t, error(item.target));
        }
        t.written += sent;
        t.done += sent;
        return true;
    }
    QByteArray buffer(length, Qt::Uninitialized);
    const ssize_t read = sftp_aio_wait_read(&aio, buffer.data(), static_cast<size_t>(length));
    if (read < 0) {
        return failTransfer(t, error(item.source));
    }
    if (read > 0 && t.local.write(buffer.constData(), read) != read) {
        return failTransfer(
            t, Sftp::tr("%1: %2").arg(sftpBaseName(item.target), t.local.errorString()));
    }
    t.written += read;
    t.done += read;
    if (read < length) {
        // The file ended early, or the server sent less than asked: the requests after this
        // one are dropped, and reading goes on from what was written.
        QByteArray scratch(m_readSize, Qt::Uninitialized);
        for (auto &[pending, pendingLength] : t.inflight) {
            sftp_aio_wait_read(&pending, scratch.data(), static_cast<size_t>(scratch.size()));
        }
        t.inflight.clear();
        if (read == 0) {
            t.eof = true;
            t.total -= item.size - t.written;
        } else {
            sftp_seek64(t.remote, static_cast<uint64_t>(t.written));
            t.requested = t.written;
        }
    }
    return true;
}

bool SftpWorker::closeFile(Transfer &t, bool keep)
{
    for (auto &[aio, length] : t.inflight) {
        sftp_aio_free(aio);
    }
    t.inflight.clear();
    if (!t.open) {
        return true;
    }
    t.open = false;
    const bool closed = sftp_close(t.remote) == SSH_OK;
    t.remote = nullptr;
    t.local.close();
    if (keep && closed) {
        return true;
    }
    // A file half written is deleted.
    const Item &item = t.items.at(t.next);
    if (t.job.kind == SftpJob::Kind::Upload) {
        sftp_unlink(m_sftp, item.target.toUtf8().constData());
    } else {
        QFile::remove(item.target);
    }
    return false;
}

} // namespace core
