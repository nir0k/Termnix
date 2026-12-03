#pragma once

#include "core/Connection.h"
#include "core/HostKeys.h"
#include "core/Model.h"
#include "core/Sftp.h"

#include <QMutex>
#include <QPointer>
#include <QThread>

#include <atomic>
#include <memory>

namespace core {

/// One SSH server on the way to a host: where it is and how to sign in to it.
struct SshEndpoint
{
    QString host;
    quint16 port = 22;
    QString user;
    /// The password, for password and keyboard-interactive sign-in; asked when empty.
    QString password;
    /// A private key's text from the keychain (OpenSSH, PEM; also `sk-ssh-ed25519` keys on a
    /// security key, whose PIN is asked through the prompter); empty for none.
    QString keyText;
    /// The passphrase of keyText; asked through the prompter when empty and needed.
    QString keyPassphrase;
    /// An OpenSSH certificate (`*-cert.pub` text) signed for the key; empty for none.
    QString certificate;
    /// Whether keys of the SSH agent are tried.
    bool useAgent = true;
    /// The keys trusted for the host and port; a server key that is none of them is asked about.
    QList<HostKey> knownHostKeys;
    /// The saved host this is, given with its host key questions (Prompt::hostId); empty for an
    /// address connected to without saving.
    QString hostId;
    /// The name of a jump host, shown in its questions and errors; empty for the host itself.
    QString jumpName;
};

/// How an SSH connection reaches and signs in to its host: the host itself and the jump hosts
/// on the way.
struct SshSettings : SshEndpoint
{
    /// The jump hosts, the first one reached directly and each next one through the one before;
    /// the host is reached through the last. Empty to connect directly.
    QList<SshEndpoint> jumps;
    /// Seconds without data from the server after which a keep-alive (an SSH ignore message) is
    /// sent; 0 for none.
    int keepAlive = 0;
    /// Seconds each step of reaching a server may take.
    int timeout = 15;
    /// The port forwarding rules, started once the shell runs; a connection without a shell
    /// starts none.
    QList<Forward> forwards;
    /// Whether a shell runs on a pty; without one the connection carries only SFTP, as a Files
    /// tab opened without a session does, and stays open until it is closed.
    bool shell = true;
    /// The terminal type announced for the pty.
    QByteArray terminalType = "xterm-256color";
};

/// An SSH session with a shell on a pty, run by libssh on a thread of its own.
class SshConnection : public Connection
{
    Q_OBJECT

public:
    /// Creates a connection; nothing happens until open().
    explicit SshConnection(SshSettings settings, QObject *parent = nullptr);
    ~SshConnection() override;

    SshConnection(const SshConnection &) = delete;
    SshConnection &operator=(const SshConnection &) = delete;

    void open() override;
    void close() override;
    void write(const QByteArray &data) override;
    void resize(int columns, int rows, int widthPx, int heightPx) override;

    /// Returns whether the last attempt failed because the host itself, not a jump host, refused
    /// the sign-in.
    bool signInRefused() const { return m_signInRefused; }

    /// Returns the SFTP side of the connection, over the same session; it lives as long as the
    /// connection.
    Sftp *sftp() const { return m_sftp; }

    /// Runs a command on the host in a channel of its own over the same session, beside the
    /// shell, without a pty; commandFinished() follows with its output. A command that does not
    /// end within 30 seconds, or writes more than a few megabytes, is stopped and fails. It
    /// fails at once (with commandFinished() queued) when the connection is not connected.
    ///
    /// @param command The command line, as the login shell of the account reads it.
    /// @return The id commandFinished() carries.
    quint64 runCommand(const QByteArray &command);

    /// Changes the keep-alive interval (SshSettings::keepAlive), for the running session at once
    /// and for later open() calls.
    ///
    /// @param seconds Seconds without data from the server before a keep-alive; 0 turns it off.
    void setKeepAlive(int seconds);
    /// Returns the keep-alive interval in seconds; 0 when it is off.
    int keepAlive() const { return m_settings.keepAlive; }

Q_SIGNALS:
    /// A key on a security key waits for a touch (@p waiting true), or no longer does.
    void touchRequired(bool waiting);
    /// The port forwarding rules were started once connected: @p opened work (forwardText()),
    /// @p problems say why the others do not, in the interface language.
    void forwardingReported(const QStringList &opened, const QStringList &problems);
    /// A command of runCommand() ended: its standard output, and an empty @p error when it ran
    /// (whatever its exit status), or why it did not, in the interface language.
    void commandFinished(quint64 id, const QByteArray &output, const QString &error);

private:
    friend class SshWorker;
    friend class Sftp;

    /// Stops the worker and leaves its thread to end by itself, after a short wait for a running
    /// session.
    void stopWorker();
    /// Hands an SFTP request to the worker; returns false when there is none, or its session has
    /// ended.
    bool postSftp(const SftpJob &job);
    /// Cancels an SFTP request on the worker.
    void cancelSftp(quint64 id);

    SshSettings m_settings;
    Sftp *m_sftp;
    /// What the workers report to, shared with those still ending.
    std::shared_ptr<class SshOutlet> m_outlet;
    /// The number of the session: a worker of an earlier one reports no more about it.
    quint64 m_session = 0;
    /// The current worker's thread; it deletes itself once it ends.
    QPointer<QThread> m_thread;
    bool m_signInRefused = false;
    int m_columns = 80;
    int m_rows = 24;
    /// The id of the last command of runCommand().
    quint64 m_lastCommand = 0;
    std::shared_ptr<class SshWorker> m_worker;
};

} // namespace core
