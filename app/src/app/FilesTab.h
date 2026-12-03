#pragma once

#include "app/Pane.h"
#include "core/Model.h"

#include <QPointer>
#include <QWidget>

#include <memory>

class QLabel;
class QPushButton;

namespace core {
class Library;
class Sftp;
class SshConnection;
} // namespace core

namespace app {

class FileBrowser;
class LocalSource;
class RemoteSource;
class TransferQueue;

/// A Files tab: this computer and a host side by side, with the transfer queue below. Items move
/// between the sides by dragging them across, with a double click on a file, the buttons between
/// the sides or their menus; files from a file manager drop on the host's side. It uses a session's
/// connection when it was opened from one; otherwise, or once that connection has ended and the
/// person connects again, it opens a connection of its own without a terminal.
class FilesTab : public QWidget
{
    Q_OBJECT

public:
    /// @param library The library with the host's credentials and trusted host keys.
    /// @param host An SSH host; an unsaved host (empty id) is a quick connection.
    /// @param shared The SFTP of a session's connection to use; null opens a connection of its
    ///        own.
    /// @param path The remote folder to show first; empty for the home folder.
    FilesTab(core::Library *library, core::Host host, core::Sftp *shared, const QString &path,
             QWidget *parent = nullptr);
    ~FilesTab() override;

    const core::Host &host() const { return m_host; }
    /// Returns the tab's title, "web-01 · Files", and the host's icon.
    QString title() const;
    QIcon icon() const;
    /// Returns the state of the connection, as the tab's dot shows it.
    Pane::State state() const { return m_state; }
    /// Returns the sides, as for tests.
    FileBrowser *localSide() const { return m_local; }
    FileBrowser *remoteSide() const { return m_remote; }
    TransferQueue *transfers() const { return m_queue; }
    /// Returns the SFTP of a session's connection that the tab uses; null when it has its own.
    core::Sftp *sharedSftp() const;

Q_SIGNALS:
    /// The state or title changed.
    void changed();

private:
    /// Opens a connection of its own.
    void connectOwn();
    /// Uses an SFTP and follows its connection.
    void bind(core::Sftp *sftp);
    /// Updates the state and the message bar from the connection.
    void updateState();
    /// Sends items of this computer to the folder shown of the host.
    void upload(const QStringList &paths);
    /// Fetches items of the host into the folder shown of this computer.
    void download(const QStringList &paths);
    /// Builds the buttons between the sides, which act on what is chosen there.
    QWidget *transferButtons();
    /// Builds one side: its title row with New folder and hidden files, and its browser.
    QWidget *side(FileBrowser *browser, const QIcon &icon, const QString &title);

    core::Library *m_library;
    core::Host m_host;
    std::unique_ptr<core::SshConnection> m_own;
    QPointer<core::Sftp> m_sftp;
    LocalSource *m_localSource;
    RemoteSource *m_remoteSource;
    TransferQueue *m_queue;
    FileBrowser *m_local;
    FileBrowser *m_remote;
    QWidget *m_bar;
    QLabel *m_barText;
    QPushButton *m_barAction;
    /// Why the connection failed, as it said.
    QString m_error;
    /// Why the tab's own connection cannot be made, as when a jump host is locked; empty when
    /// it can.
    QString m_blocked;
    Pane::State m_state = Pane::State::Connecting;
    bool m_touch = false;
};

} // namespace app
