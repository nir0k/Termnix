#pragma once

#include "core/Sftp.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QWidget>

class QVBoxLayout;
class QLabel;
class QPushButton;

namespace app {

/// A transfer as the Files views show it.
struct Transfer
{
    enum class State { Running, Done, Failed, Cancelled };
    quint64 id = 0;
    bool upload = true;
    /// What is transferred: a file or folder's name, or "3 items".
    QString name{};
    /// The folder it goes into.
    QString target{};
    qint64 done = 0;
    qint64 total = 0;
    State state = State::Running;
    QString error{};
    /// Bytes per second, smoothed.
    double speed = 0;
    qint64 sampleDone = 0;
    QElapsedTimer sample;
};

/// The transfers of a Files view over the SFTP of a connection: starting them, after asking about
/// files that exist already, their progress and speed, cancelling them and clearing the finished
/// ones. When the connection goes, running transfers fail.
class TransferQueue : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    /// Uses the SFTP of another connection; running transfers of the old one fail.
    void setSftp(core::Sftp *sftp);
    core::Sftp *sftp() const { return m_sftp; }

    /// Starts a transfer, asking first what to do when items of the same names exist there.
    ///
    /// @param upload Whether local items go to the host; otherwise remote items come here.
    /// @param sources The items' paths.
    /// @param targetDir The folder they go into.
    /// @param existing The names in that folder.
    /// @param parent The parent window of the question.
    /// @return Whether it started; false when cancelled or not connected.
    bool start(bool upload, const QStringList &sources, const QString &targetDir,
               const QStringList &existing, QWidget *parent);
    /// Cancels a running transfer.
    void cancel(quint64 id);
    /// Forgets the finished transfers.
    void clearFinished();

    const QList<Transfer> &transfers() const { return m_transfers; }
    /// Returns how many transfers run.
    int running() const;

Q_SIGNALS:
    /// A transfer started, moved on or ended.
    void changed();
    /// A transfer ended well: the folder it went into should be listed again.
    void completed(bool upload, const QString &targetDir);

private:
    /// Ends the running transfers with an error.
    void failRunning(const QString &error);

    QPointer<core::Sftp> m_sftp;
    QList<QMetaObject::Connection> m_wires;
    QList<Transfer> m_transfers;
};

/// The list of a TransferQueue: each transfer with its progress, speed and time left, and Cancel;
/// with a header that counts them and clears the finished ones. Compact, as in the panel beside a
/// terminal, it shows only what runs or the last failure, without the header.
class TransferList : public QWidget
{
    Q_OBJECT

public:
    TransferList(TransferQueue *queue, bool compact, QWidget *parent = nullptr);

private:
    /// Builds the rows again.
    void rebuild();

    TransferQueue *m_queue;
    bool m_compact;
    QLabel *m_count = nullptr;
    QPushButton *m_clear = nullptr;
    QVBoxLayout *m_rows;
    QWidget *m_content = nullptr;
};

} // namespace app
