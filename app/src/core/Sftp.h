#pragma once

#include <QFileDevice>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

namespace core {

class SshConnection;
struct SftpJob;

/// A file or folder of a remote folder listing.
struct RemoteEntry
{
    QString name{};
    qint64 size = 0;
    /// The permission bits, such as 0755.
    quint32 permissions = 0;
    /// When it was last modified, in seconds since the epoch.
    qint64 modified = 0;
    /// Whether it is a folder, or a link to one.
    bool directory = false;
    /// Whether it is a symbolic link.
    bool link = false;
};

/// What a transfer does with a file that already exists where it goes.
enum class Existing { Replace, Skip };

/// Returns a remote path joined with a name.
QString sftpJoined(const QString &folder, const QString &name);

/// Returns the permissions of a local file as mode bits, such as 0755.
quint32 modeBits(QFileDevice::Permissions permissions);

/// SFTP over an SSH connection, used from the interface thread.
///
/// The requests run on the connection's worker thread over the same SSH session as its terminal,
/// a short step at a time, so that the terminal stays responsive during a long transfer. Folder
/// operations (listing, new folder, rename, delete) go before transfers; transfers run one at a
/// time, in order. Each request returns an id that its signals carry. Requests made while the
/// connection is not connected fail; when the connection ends, every request still waiting
/// fails.
class Sftp : public QObject
{
    Q_OBJECT

public:
    /// How a request ended.
    enum class Outcome { Done, Failed, Cancelled };
    Q_ENUM(Outcome)

    /// Creates the SFTP side of a connection; it lives as long as the connection.
    explicit Sftp(SshConnection *connection);

    /// Returns the connection the requests go over.
    SshConnection *connection() const { return m_connection; }

    /// Lists a folder; listed() follows, or finished() with an error.
    ///
    /// @param path The folder; empty for the home folder.
    quint64 list(const QString &path);
    /// Creates a folder.
    quint64 makeDirectory(const QString &path);
    /// Renames or moves a file or folder.
    quint64 rename(const QString &from, const QString &to);
    /// Deletes files and folders, folders with everything in them.
    quint64 remove(const QStringList &paths);
    /// Uploads local files and folders, folders with everything in them, into a remote folder.
    ///
    /// @param localPaths The local files and folders.
    /// @param remoteDir The remote folder they go into.
    /// @param existing What happens to files that exist there already; folders are merged.
    quint64 upload(const QStringList &localPaths, const QString &remoteDir, Existing existing);
    /// Downloads remote files and folders, folders with everything in them, into a local folder.
    quint64 download(const QStringList &remotePaths, const QString &localDir, Existing existing);
    /// Cancels a request that has not finished; a file being written is deleted.
    void cancel(quint64 id);

    /// Returns the error text of an SFTP status code, such as "Permission denied."; empty for a
    /// code that has none of its own.
    static QString statusText(int status);

Q_SIGNALS:
    /// A folder was listed: its resolved path and its entries, folders first, then by name.
    void listed(quint64 id, const QString &path, const QList<core::RemoteEntry> &entries);
    /// A transfer moved on: bytes done of the total, and the file in progress. The total grows
    /// while folders are still being looked through.
    void progressed(quint64 id, qint64 done, qint64 total, const QString &name);
    /// A request ended; a listing that worked ends with listed() instead.
    void finished(quint64 id, core::Sftp::Outcome outcome, const QString &error);

private:
    /// Sends a request to the worker, or fails it when the connection is not connected.
    quint64 post(SftpJob job);

    SshConnection *m_connection;
    quint64 m_next = 0;
};

} // namespace core
