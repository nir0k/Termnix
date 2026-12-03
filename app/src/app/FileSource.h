#pragma once

#include "core/Sftp.h"

#include <QObject>
#include <QPointer>
#include <QSet>

namespace app {

/// Where a Files view's entries come from: this computer, or a host over SFTP. Listings and
/// changes report back through signals, at once on this computer and later on a host.
class FileSource : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    /// Returns whether the entries are on a host.
    virtual bool isRemote() const = 0;
    /// Returns whether requests can be made: always on this computer, while connected on a host.
    virtual bool isReady() const = 0;
    /// Lists a folder; empty for the home folder.
    virtual void list(const QString &path) = 0;
    /// Creates a folder.
    virtual void makeDirectory(const QString &path) = 0;
    /// Renames a file or folder.
    virtual void rename(const QString &from, const QString &to) = 0;
    /// Deletes files and folders, folders with what they hold.
    virtual void remove(const QStringList &paths) = 0;

    /// Returns the parent folder of a path; the path itself for the root.
    QString parentOf(const QString &path) const;
    /// Returns a path joined with a name.
    QString joined(const QString &folder, const QString &name) const;

Q_SIGNALS:
    /// A folder was listed, with its resolved path.
    void listed(const QString &path, const QList<core::RemoteEntry> &entries);
    /// A request failed.
    void failed(const QString &error);
    /// A change was made: the folder shown should be listed again.
    void changed();
    /// isReady() changed.
    void readyChanged();
};

/// The files of this computer.
class LocalSource : public FileSource
{
    Q_OBJECT

public:
    using FileSource::FileSource;

    bool isRemote() const override { return false; }
    bool isReady() const override { return true; }
    void list(const QString &path) override;
    void makeDirectory(const QString &path) override;
    void rename(const QString &from, const QString &to) override;
    void remove(const QStringList &paths) override;
};

/// The files of a host over the SFTP of a connection, which may go away or be replaced.
class RemoteSource : public FileSource
{
    Q_OBJECT

public:
    using FileSource::FileSource;

    /// Uses the SFTP of another connection; null for none.
    void setSftp(core::Sftp *sftp);
    core::Sftp *sftp() const { return m_sftp; }

    bool isRemote() const override { return true; }
    bool isReady() const override;
    void list(const QString &path) override;
    void makeDirectory(const QString &path) override;
    void rename(const QString &from, const QString &to) override;
    void remove(const QStringList &paths) override;

private:
    /// Notes a change request, to announce its end.
    void track(quint64 id) { m_changes.insert(id); }

    QPointer<core::Sftp> m_sftp;
    QList<QMetaObject::Connection> m_wires;
    quint64 m_listing = 0;
    QSet<quint64> m_changes;
};

} // namespace app
