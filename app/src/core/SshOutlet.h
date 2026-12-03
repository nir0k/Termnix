#pragma once

// How the worker of SshConnection reports to it; not part of the module's interface.

#include "core/SshConnection.h"

#include <QMetaObject>
#include <QMutexLocker>

#include <functional>
#include <utility>

namespace core {

/// The way from a worker's thread to the connection that started it. The worker may outlive the
/// connection, as one that still waits for a server does: what it reports then goes nowhere.
/// Safe for use from any thread.
class SshOutlet
{
public:
    explicit SshOutlet(SshConnection *owner)
        : m_owner(owner)
    {}

    /// Runs @p event with the connection, later and on the connection's thread; drops it once the
    /// connection is gone.
    void post(std::function<void(SshConnection *)> event)
    {
        const QMutexLocker lock(&m_mutex);
        if (m_owner) {
            QMetaObject::invokeMethod(
                m_owner, [owner = m_owner, event = std::move(event)] { event(owner); },
                Qt::QueuedConnection);
        }
    }

    /// Ends the reports, as the connection goes; what was posted and has not run goes with it.
    void detach()
    {
        const QMutexLocker lock(&m_mutex);
        m_owner = nullptr;
    }

private:
    QMutex m_mutex;
    SshConnection *m_owner;
};

} // namespace core
