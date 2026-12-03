#include "core/SftpWorker.h"

#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QMutexLocker>

#include <algorithm>

namespace core {

namespace {

/// The largest part read or written by one request.
constexpr qint64 MaxChunk = qint64{256} * 1024;

/// Returns an entry from SFTP attributes.
RemoteEntry entryOf(sftp_attributes a)
{
    return {.name = QString::fromUtf8(a->name ? a->name : ""),
            .size = static_cast<qint64>(a->size),
            .permissions = a->permissions & 07777U,
            .modified = static_cast<qint64>(a->mtime64 != 0 ? a->mtime64 : a->mtime),
            .directory = a->type == SSH_FILEXFER_TYPE_DIRECTORY,
            .link = a->type == SSH_FILEXFER_TYPE_SYMLINK};
}

} // namespace

QString sftpBaseName(const QString &path)
{
    QString trimmed = path;
    while (trimmed.size() > 1 && trimmed.endsWith(u'/')) {
        trimmed.chop(1);
    }
    return trimmed.mid(trimmed.lastIndexOf(u'/') + 1);
}

bool sftpIsEntryName(const QString &name)
{
    return !name.isEmpty() && name != u"." && name != u".." && !name.contains(u'/') &&
           !name.contains(QChar::Null);
}

SftpWorker::~SftpWorker()
{
    // abandon() has closed the SFTP session while the SSH session lived; nothing is left here.
    Q_ASSERT(m_sftp == nullptr);
}

bool SftpWorker::post(SftpJob job)
{
    const QMutexLocker lock(&m_mutex);
    if (m_closed) {
        return false;
    }
    m_posted.push_back(std::move(job));
    return true;
}

void SftpWorker::cancel(quint64 id)
{
    const QMutexLocker lock(&m_mutex);
    m_cancelled.insert(id);
}

bool SftpWorker::busy()
{
    const QMutexLocker lock(&m_mutex);
    return !m_posted.empty() || !m_operations.empty() || !m_transfers.empty() || m_removal ||
           m_transfer;
}

bool SftpWorker::takeCancelled(quint64 id)
{
    const QMutexLocker lock(&m_mutex);
    return m_cancelled.remove(id);
}

void SftpWorker::takePosted()
{
    std::deque<SftpJob> posted;
    {
        const QMutexLocker lock(&m_mutex);
        posted.swap(m_posted);
    }
    for (SftpJob &job : posted) {
        const bool transfer =
            job.kind == SftpJob::Kind::Upload || job.kind == SftpJob::Kind::Download;
        (transfer ? m_transfers : m_operations).push_back(std::move(job));
    }
    // Cancelled requests that have not started end at once.
    for (std::deque<SftpJob> *lane : {&m_operations, &m_transfers}) {
        std::erase_if(*lane, [this](const SftpJob &job) {
            if (takeCancelled(job.id)) {
                finish(job.id, Sftp::Outcome::Cancelled);
                return true;
            }
            return false;
        });
    }
}

void SftpWorker::step(ssh_session session)
{
    m_session = session;
    takePosted();
    if (!m_sftp && (!m_operations.empty() || !m_transfers.empty()) && !open()) {
        return;
    }
    if (m_removal || !m_operations.empty()) {
        stepOperation();
    } else if (m_transfer || !m_transfers.empty()) {
        stepTransfer();
    }
}

bool SftpWorker::open()
{
    m_sftp = sftp_new(m_session);
    if (m_sftp && sftp_init(m_sftp) == SSH_OK) {
        if (sftp_limits_t limits = sftp_limits(m_sftp)) {
            m_readSize =
                std::clamp(static_cast<qint64>(limits->max_read_length), qint64{4096}, MaxChunk);
            m_writeSize =
                std::clamp(static_cast<qint64>(limits->max_write_length), qint64{4096}, MaxChunk);
            sftp_limits_free(limits);
        }
        return true;
    }
    const QString why = Sftp::tr("The server does not offer SFTP: %1")
                            .arg(QString::fromUtf8(ssh_get_error(m_session)));
    qWarning("Opening SFTP failed: %s", ssh_get_error(m_session));
    if (m_sftp) {
        sftp_free(m_sftp);
        m_sftp = nullptr;
    }
    for (std::deque<SftpJob> *lane : {&m_operations, &m_transfers}) {
        for (const SftpJob &job : *lane) {
            finish(job.id, Sftp::Outcome::Failed, why);
        }
        lane->clear();
    }
    return false;
}

void SftpWorker::abandon(const QString &why)
{
    {
        const QMutexLocker lock(&m_mutex);
        m_closed = true;
    }
    takePosted();
    if (m_transfer) {
        closeFile(*m_transfer, false);
        finish(m_transfer->job.id, Sftp::Outcome::Failed, why);
        m_transfer.reset();
    }
    if (m_removal) {
        finish(m_removal->job.id, Sftp::Outcome::Failed, why);
        m_removal.reset();
    }
    for (std::deque<SftpJob> *lane : {&m_operations, &m_transfers}) {
        for (const SftpJob &job : *lane) {
            finish(job.id, Sftp::Outcome::Failed, why);
        }
        lane->clear();
    }
    if (m_sftp) {
        sftp_free(m_sftp);
        m_sftp = nullptr;
    }
}

QString SftpWorker::error(const QString &path) const
{
    QString text = Sftp::statusText(m_sftp ? sftp_get_error(m_sftp) : 0);
    if (text.isEmpty()) {
        text = QString::fromUtf8(ssh_get_error(m_session));
    }
    return path.isEmpty() ? text : Sftp::tr("%1: %2").arg(sftpBaseName(path), text);
}

std::optional<RemoteEntry> SftpWorker::stat(const QString &path)
{
    sftp_attributes a = sftp_stat(m_sftp, path.toUtf8().constData());
    if (!a) {
        return std::nullopt;
    }
    RemoteEntry entry = entryOf(a);
    sftp_attributes_free(a);
    return entry;
}

std::optional<QList<RemoteEntry>> SftpWorker::listFolder(const QString &path)
{
    sftp_dir dir = sftp_opendir(m_sftp, path.toUtf8().constData());
    if (!dir) {
        return std::nullopt;
    }
    QList<RemoteEntry> entries;
    while (sftp_attributes a = sftp_readdir(m_sftp, dir)) {
        RemoteEntry entry = entryOf(a);
        sftp_attributes_free(a);
        if (entry.name == u"." || entry.name == u"..") {
            continue;
        }
        if (!sftpIsEntryName(entry.name)) {
            qWarning("An entry with a name that is not allowed is left out of %s",
                     qPrintable(path));
            continue;
        }
        // A link shows as what it points to.
        if (entry.link) {
            entry.directory = stat(sftpJoined(path, entry.name)).value_or(RemoteEntry{}).directory;
        }
        entries.append(entry);
    }
    const bool complete = sftp_dir_eof(dir) != 0;
    sftp_closedir(dir);
    if (!complete) {
        return std::nullopt;
    }
    std::ranges::sort(entries, [](const RemoteEntry &a, const RemoteEntry &b) {
        if (a.directory != b.directory) {
            return a.directory;
        }
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return entries;
}

void SftpWorker::stepOperation()
{
    if (m_removal) {
        Removal &r = *m_removal;
        if (takeCancelled(r.job.id)) {
            finish(r.job.id, Sftp::Outcome::Cancelled);
            m_removal.reset();
            return;
        }
        if (r.stack.isEmpty()) {
            finish(r.job.id, Sftp::Outcome::Done);
            m_removal.reset();
            return;
        }
        // A folder is emptied first and deleted after everything in it.
        auto [path, emptied] = r.stack.takeLast();
        const QByteArray name = path.toUtf8();
        bool ok = true;
        if (emptied) {
            ok = sftp_rmdir(m_sftp, name.constData()) == SSH_OK;
        } else if (sftp_attributes a = sftp_lstat(m_sftp, name.constData())) {
            const bool folder = a->type == SSH_FILEXFER_TYPE_DIRECTORY;
            sftp_attributes_free(a);
            if (folder) {
                const auto children = listFolder(path);
                ok = children.has_value();
                r.stack.append({path, true});
                for (const RemoteEntry &child : children.value_or(QList<RemoteEntry>{})) {
                    r.stack.append({sftpJoined(path, child.name), false});
                }
            } else {
                ok = sftp_unlink(m_sftp, name.constData()) == SSH_OK;
            }
        } else {
            ok = false;
        }
        if (!ok) {
            finish(r.job.id, Sftp::Outcome::Failed, error(path));
            m_removal.reset();
        }
        return;
    }

    const SftpJob job = m_operations.front();
    m_operations.pop_front();
    switch (job.kind) {
    case SftpJob::Kind::List: {
        QString path = job.paths.value(0);
        if (path.isEmpty()) {
            char *home = sftp_canonicalize_path(m_sftp, ".");
            path = home ? QString::fromUtf8(home) : QStringLiteral("/");
            ssh_string_free_char(home);
        }
        if (const auto entries = listFolder(path)) {
            m_outlet->post([id = job.id, path, list = *entries](SshConnection *owner) {
                Q_EMIT owner->sftp()->listed(id, path, list);
            });
        } else {
            finish(job.id, Sftp::Outcome::Failed, error(QString()));
        }
        break;
    }
    case SftpJob::Kind::MakeDirectory:
        if (sftp_mkdir(m_sftp, job.paths.value(0).toUtf8().constData(), 0755) == SSH_OK) {
            finish(job.id, Sftp::Outcome::Done);
        } else {
            finish(job.id, Sftp::Outcome::Failed, error(job.paths.value(0)));
        }
        break;
    case SftpJob::Kind::Rename:
        if (sftp_rename(m_sftp, job.paths.value(0).toUtf8().constData(),
                        job.target.toUtf8().constData()) == SSH_OK) {
            finish(job.id, Sftp::Outcome::Done);
        } else {
            finish(job.id, Sftp::Outcome::Failed, error(job.paths.value(0)));
        }
        break;
    case SftpJob::Kind::Remove:
        m_removal = std::make_unique<Removal>();
        m_removal->job = job;
        for (const QString &path : job.paths) {
            m_removal->stack.prepend({path, false});
        }
        break;
    case SftpJob::Kind::Upload:
    case SftpJob::Kind::Download:
        break;
    }
}

void SftpWorker::finish(quint64 id, Sftp::Outcome outcome, const QString &error) const
{
    m_outlet->post([id, outcome, error](SshConnection *owner) {
        Q_EMIT owner->sftp()->finished(id, outcome, error);
    });
}

void SftpWorker::report(Transfer &t, bool now) const
{
    if (!now && t.reported.isValid() && t.reported.elapsed() < 150) {
        return;
    }
    t.reported.start();
    const QString name =
        t.next < t.items.size() ? sftpBaseName(t.items.at(t.next).source) : QString();
    m_outlet->post([id = t.job.id, done = t.done, total = t.total, name](SshConnection *owner) {
        Q_EMIT owner->sftp()->progressed(id, done, total, name);
    });
}

void SftpWorker::stepTransfer()
{
    if (!m_transfer) {
        m_transfer = std::make_unique<Transfer>();
        m_transfer->job = m_transfers.front();
        m_transfers.pop_front();
        if (!startTransfer(*m_transfer)) {
            m_transfer.reset();
            return;
        }
        report(*m_transfer, true);
        return;
    }
    Transfer &t = *m_transfer;
    if (takeCancelled(t.job.id)) {
        closeFile(t, false);
        finish(t.job.id, Sftp::Outcome::Cancelled);
        m_transfer.reset();
        return;
    }
    bool ok = true;
    if (!t.scan.isEmpty()) {
        ok = scanFolder(t);
    } else if (t.open) {
        ok = pump(t);
    } else if (t.next >= t.items.size()) {
        report(t, true);
        finish(t.job.id, Sftp::Outcome::Done);
        m_transfer.reset();
        return;
    } else {
        ok = openItem(t);
    }
    if (!ok) {
        m_transfer.reset();
        return;
    }
    report(t, false);
}

} // namespace core
