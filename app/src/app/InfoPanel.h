#pragma once

#include "core/HostStatus.h"

#include <QDateTime>
#include <QPointer>
#include <QTimer>
#include <QWidget>

#include <optional>

class QLabel;
class QVBoxLayout;

namespace core {
class SshConnection;
} // namespace core

namespace ui {
class Notice;
} // namespace ui

namespace app {

class Pane;

/// Info and status beside a terminal: what the host of an SSH session is (hostname, distribution,
/// kernel, architecture, network interfaces with their addresses) and its state (CPU, memory, file
/// systems, disks, links and radios). They are read over the session's own SSH connection with a
/// command that changes nothing on the host, every few seconds while the panel is open; the panel
/// follows the pane's connection when it reconnects.
class InfoPanel : public QWidget
{
    Q_OBJECT

public:
    /// @param pane The SSH session whose host is shown; the first reading starts at once.
    InfoPanel(Pane *pane, QWidget *parent = nullptr);

    /// Returns the session; null once it is gone.
    Pane *pane() const { return m_pane; }
    /// Returns the last status read; no value before the first reading.
    const std::optional<core::HostStatus> &status() const { return m_status; }
    /// Returns the CPU use between the last two readings, in percent; -1 while unknown.
    double cpuUsage() const { return m_cpu; }

    /// Reads the status again now, unless a reading is under way.
    void refresh();

Q_SIGNALS:
    void closeRequested();
    /// A reading ended, with a new status or with an error.
    void updated();

private:
    /// Uses the pane's current connection.
    void bind();
    /// Takes the output of a reading.
    void onFinished(quint64 id, const QByteArray &output, const QString &error);
    /// Shows the last status and the error, if any.
    void rebuild();

    QPointer<Pane> m_pane;
    QPointer<core::SshConnection> m_connection;
    /// The id of the reading under way; 0 when none is.
    quint64 m_pending = 0;
    std::optional<core::HostStatus> m_status;
    double m_cpu = -1;
    QString m_error;
    QDateTime m_readAt;
    /// Starts the next reading.
    QTimer m_timer;
    QLabel *m_updated;
    ui::Notice *m_notice;
    /// Whether the sections that fold are open; they start folded.
    bool m_disksOpen = false;
    bool m_virtualOpen = false;
    QVBoxLayout *m_rows;
};

} // namespace app
