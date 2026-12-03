#pragma once

// The SFTP part of an SSH connection's worker thread; not part of the module's interface.

#include "core/Sftp.h"
#include "core/SshOutlet.h"

#include <QElapsedTimer>
#include <QFile>
#include <QMutex>
#include <QSet>

#include <deque>
#include <libssh/libssh.h>
#include <libssh/sftp.h>
#include <memory>

namespace core {

/// Returns the last part of a remote or local path.
QString sftpBaseName(const QString &path);
/// Returns whether text may be the name of an entry in a folder: one that leads out of the folder,
/// or is no name at all, is refused. Names a server sends are checked before they become paths.
bool sftpIsEntryName(const QString &name);

/// A request of Sftp, carried to the worker thread.
struct SftpJob
{
    enum class Kind { List, MakeDirectory, Rename, Remove, Upload, Download };
    quint64 id = 0;
    Kind kind = Kind::List;
    /// The paths it works on: the folder listed, the paths removed or transferred, the folder
    /// created, or the old name.
    QStringList paths;
    /// The new name, or the folder transfers go into.
    QString target{};
    Existing existing = Existing::Replace;
};

/// Runs the SFTP requests of a connection on its worker thread, a step at a time: the loop of
/// SshWorker calls step() between its terminal work while busy(). The SFTP session opens with
/// the first request. post() and cancel() may be called from any thread; the rest only from the
/// worker thread, while the SSH session is alive.
class SftpWorker
{
public:
    /// Prepares a worker that reports to the SFTP side of a connection.
    explicit SftpWorker(std::shared_ptr<SshOutlet> outlet)
        : m_outlet(std::move(outlet))
    {}
    ~SftpWorker();

    SftpWorker(const SftpWorker &) = delete;
    SftpWorker &operator=(const SftpWorker &) = delete;

    /// Queues a request.
    ///
    /// @return False after abandon(): the connection has ended and takes no more requests.
    bool post(SftpJob job);
    /// Cancels a request, queued or running.
    void cancel(quint64 id);
    /// Returns whether requests wait or run.
    bool busy();
    /// Does one short step of work: one folder operation, a folder looked through, or a part of
    /// a transfer. The session must be in blocking mode.
    void step(ssh_session session);
    /// Fails every request and closes the SFTP session, as the connection ends; post() takes no
    /// more.
    void abandon(const QString &why);

private:
    /// A file or folder a transfer goes through.
    struct Item
    {
        QString source{};
        QString target{};
        bool directory = false;
        qint64 size = 0;
    };
    /// A running transfer: the folders still to look through, the items found, the file in
    /// progress and its outstanding requests.
    struct Transfer
    {
        SftpJob job{};
        QList<Item> scan;
        QList<Item> items;
        qsizetype next = 0;
        qint64 total = 0;
        qint64 done = 0;
        bool open = false;
        sftp_file remote = nullptr;
        QFile local;
        /// The outstanding requests with the bytes each asked for.
        std::deque<std::pair<sftp_aio, qint64>> inflight;
        /// Bytes of the file asked for (download) or sent (upload), and written.
        qint64 requested = 0;
        qint64 written = 0;
        bool eof = false;
        QElapsedTimer reported;
    };
    /// A running deletion: paths still to delete, each with whether its folder was emptied.
    struct Removal
    {
        SftpJob job{};
        QList<std::pair<QString, bool>> stack;
    };

    /// Moves posted requests to the lanes and drops the cancelled ones that have not started.
    void takePosted();
    /// Opens the SFTP session; returns false after failing every request.
    bool open();
    /// Runs one step of the first folder operation.
    void stepOperation();
    /// Runs one step of the running transfer, starting the next one when none runs.
    void stepTransfer();
    /// Starts a transfer: its top-level items.
    bool startTransfer(Transfer &t);
    /// Looks through one folder of a transfer.
    bool scanFolder(Transfer &t);
    /// Creates a folder, or opens the next file of a transfer; skips existing files as asked.
    bool openItem(Transfer &t);
    /// Sends or receives a part of the open file.
    bool pump(Transfer &t);
    /// Closes the open file; @p keep false deletes what was written. Returns whether a kept
    /// file closed cleanly.
    bool closeFile(Transfer &t, bool keep);
    /// Fails a transfer: closes its file, deleting what was written, and reports the error.
    bool failTransfer(Transfer &t, const QString &error);
    /// Lists a remote folder; no value after an error.
    std::optional<QList<RemoteEntry>> listFolder(const QString &path);
    /// Reads the attributes of a remote path, following links; no value when it does not exist.
    std::optional<RemoteEntry> stat(const QString &path);
    /// Returns the last SFTP error about a path as text.
    QString error(const QString &path) const;
    /// Returns whether a request was cancelled, and forgets it.
    bool takeCancelled(quint64 id);

    /// Reports the end of a request on the interface thread.
    void finish(quint64 id, Sftp::Outcome outcome, const QString &error = {}) const;
    /// Reports a transfer's progress, at most a few times a second unless @p now.
    void report(Transfer &t, bool now) const;

    std::shared_ptr<SshOutlet> m_outlet;
    ssh_session m_session = nullptr;
    sftp_session m_sftp = nullptr;
    qint64 m_readSize = 32768;
    qint64 m_writeSize = 32768;
    QMutex m_mutex;
    /// Whether the connection has ended and no more requests are taken.
    bool m_closed = false;
    std::deque<SftpJob> m_posted;
    QSet<quint64> m_cancelled;
    std::deque<SftpJob> m_operations;
    std::deque<SftpJob> m_transfers;
    std::unique_ptr<Removal> m_removal;
    std::unique_ptr<Transfer> m_transfer;
};

} // namespace core
