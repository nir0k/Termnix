#pragma once

#include <QPointer>
#include <QWidget>

class QFrame;
class QLabel;
class QToolButton;

namespace app {

class FileBrowser;
class Pane;
class RemoteSource;
class TransferQueue;

/// Files beside a terminal: the remote files of a session's host over the session's own SSH
/// connection, without signing in again. It can follow the terminal's folder when the shell reports
/// it, uploads files dropped on it or chosen, downloads chosen entries to a local folder, shows the
/// transfer in progress, and moves to a Files tab. It follows the pane's connection when the pane
/// reconnects.
class FilesPanel : public QWidget
{
    Q_OBJECT

public:
    /// @param pane The SSH session whose files show.
    FilesPanel(Pane *pane, QWidget *parent = nullptr);

    /// Returns the session; null once it is gone.
    Pane *pane() const { return m_pane; }
    /// Returns the list, as for tests and focus.
    FileBrowser *browser() const { return m_browser; }
    /// Returns the transfers, as for tests.
    TransferQueue *transfers() const { return m_queue; }

Q_SIGNALS:
    void closeRequested();
    /// "Open in a tab": a Files tab should open on this folder over the same connection.
    void openInTabRequested(const QString &path);

private:
    /// Uses the pane's current connection.
    void bind();
    /// Enables "Follow the terminal's folder" when the shell reports its folder.
    void updateFollow();
    /// Uploads local files into the folder shown.
    void upload(const QStringList &paths);
    /// Asks for a local folder and downloads remote entries into it.
    void downloadTo(const QStringList &paths);

    QPointer<Pane> m_pane;
    RemoteSource *m_source;
    TransferQueue *m_queue;
    FileBrowser *m_browser;
    QToolButton *m_follow;
    QLabel *m_drop;
};

} // namespace app
