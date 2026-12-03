// The places of TerminalTab: sessions added to them, empty panes that offer hosts and other tabs'
// sessions, sessions moved in from other tabs, and the layout built from the places. The rest of
// the tab is in TerminalTab.cpp.

#include "app/SplitParts.h"
#include "app/TerminalTab.h"
#include "core/Library.h"

#include <QVBoxLayout>

#include <algorithm>

namespace app {

void TerminalTab::addHost(const core::Host &host)
{
    for (qsizetype i = 0; i < m_slots.size(); ++i) {
        if (!m_slots.at(i).pane) {
            fillSlot(static_cast<int>(i), host);
            return;
        }
    }
    if (m_slots.size() >= 4) {
        return;
    }
    m_slots.append(Slot{});
    if (layoutSize(m_layout) < m_slots.size()) {
        m_layout = layoutFor(static_cast<int>(m_slots.size()));
    }
    fillSlot(static_cast<int>(m_slots.size() - 1), host);
}

void TerminalTab::fillSlot(int index, const core::Host &host)
{
    Slot &slot = m_slots[index];
    if (slot.empty) {
        slot.empty->deleteLater();
        slot.empty = nullptr;
    }
    auto *pane = new Pane(host, m_library, this);
    slot.pane = pane;
    wire(pane);
    m_active = index;
    rebuild();
    pane->view()->setFocus();
    Q_EMIT changed();
}

QWidget *TerminalTab::makeEmptyPane()
{
    // The other tabs' sessions are offered, never this tab itself.
    auto *empty = new EmptyPane(
        m_library,
        [this] {
            QList<TerminalTab *> tabs =
                m_movableSessions ? m_movableSessions() : QList<TerminalTab *>();
            tabs.removeAll(this);
            return tabs;
        },
        this);
    connect(empty, &EmptyPane::sessionChosen, this, [this, empty](QWidget *source) {
        for (qsizetype i = 0; i < m_slots.size(); ++i) {
            if (m_slots.at(i).empty == empty) {
                adoptSession(static_cast<int>(i), qobject_cast<TerminalTab *>(source));
                return;
            }
        }
    });
    connect(empty, &EmptyPane::hostChosen, this, [this, empty](const QString &hostId) {
        for (qsizetype i = 0; i < m_slots.size(); ++i) {
            if (m_slots.at(i).empty == empty) {
                if (const auto host = m_library->host(hostId)) {
                    fillSlot(static_cast<int>(i), *host);
                }
                return;
            }
        }
    });
    connect(empty, &EmptyPane::closeRequested, this, [this, empty] {
        for (qsizetype i = 0; i < m_slots.size(); ++i) {
            if (m_slots.at(i).empty == empty) {
                removeSlot(static_cast<int>(i));
                return;
            }
        }
    });
    return empty;
}

void TerminalTab::setMovableSessions(std::function<QList<TerminalTab *>()> sessions)
{
    m_movableSessions = std::move(sessions);
}

bool TerminalTab::isSingleSession() const
{
    return m_slots.size() == 1 && m_slots.constFirst().pane;
}

Pane *TerminalTab::takeSession()
{
    if (!isSingleSession()) {
        return nullptr;
    }
    Pane *pane = m_slots.constFirst().pane;
    m_slots.clear();
    release(pane);
    Q_EMIT emptied();
    return pane;
}

QList<Pane *> TerminalTab::takeSessions()
{
    const QList<Pane *> taken = panes();
    m_slots.clear();
    for (Pane *pane : taken) {
        release(pane);
    }
    return taken;
}

void TerminalTab::release(Pane *pane)
{
    if (m_files && m_files->pane() == pane) {
        closeFiles();
    }
    if (m_info && m_info->pane() == pane) {
        closeInfo();
    }
    // The pane stops reporting to this tab; its new tab wires it again.
    disconnect(pane, nullptr, this, nullptr);
    pane->hide();
    pane->setParent(nullptr);
    // A single or a maximised session is the root itself: it must not go with the old layout.
    if (m_root == pane) {
        m_root = nullptr;
    }
}

void TerminalTab::takeIn(Pane *pane)
{
    Slot slot;
    slot.pane = pane;
    m_slots.append(slot);
    pane->setParent(this);
    wire(pane);
    m_layout = layoutFor(static_cast<int>(m_slots.size()));
    m_active = static_cast<int>(m_slots.size()) - 1;
    rebuild();
    Q_EMIT changed();
}

void TerminalTab::adoptSession(int index, TerminalTab *source)
{
    if (!source || source == this || index < 0 || index >= m_slots.size()) {
        return;
    }
    Pane *pane = source->takeSession();
    if (!pane) {
        return;
    }
    Slot &slot = m_slots[index];
    if (slot.empty) {
        slot.empty->deleteLater();
        slot.empty = nullptr;
    }
    pane->setParent(this);
    slot.pane = pane;
    wire(pane);
    m_active = index;
    rebuild();
    pane->view()->setFocus();
    Q_EMIT changed();
}

void TerminalTab::removeSlot(int index)
{
    if (index < 0 || index >= m_slots.size()) {
        return;
    }
    const Slot slot = m_slots.takeAt(index);
    if (slot.widget()) {
        slot.widget()->deleteLater();
    }
    m_maximized = -1;
    if (m_slots.isEmpty()) {
        Q_EMIT emptied();
        return;
    }
    m_layout = layoutFor(static_cast<int>(m_slots.size()));
    m_active = std::min(m_active, static_cast<int>(m_slots.size()) - 1);
    rebuild();
    Q_EMIT changed();
}

void TerminalTab::setLayoutKey(const QString &key)
{
    const int size = layoutSize(key);
    const Pane *active = activePane();
    QList<Pane *> released;
    while (m_slots.size() > size) {
        // From the end: an empty pane, or else a session that is not the active one.
        auto index = m_slots.size() - 1;
        while (index >= 0 && m_slots.at(index).pane) {
            --index;
        }
        if (index < 0) {
            index = m_slots.size() - 1;
            if (m_slots.at(index).pane == active) {
                --index;
            }
        }
        const Slot slot = m_slots.takeAt(index);
        if (slot.pane) {
            release(slot.pane);
            released.prepend(slot.pane);
        } else if (slot.empty) {
            slot.empty->deleteLater();
        }
    }
    while (m_slots.size() < size) {
        Slot slot;
        slot.empty = makeEmptyPane();
        m_slots.append(slot);
    }
    m_layout = key;
    m_maximized = -1;
    m_active = std::min(m_active, size - 1);
    for (int i = 0; i < size; ++i) {
        if (active && m_slots.at(i).pane == active) {
            m_active = i;
        }
    }
    if (size == 1 && !released.isEmpty()) {
        // No longer the collection's split: its name and its place in the sidebar go.
        m_collectionId.clear();
        m_collectionName.clear();
    }
    rebuild();
    Q_EMIT changed();
    if (!released.isEmpty()) {
        Q_EMIT sessionsReleased(released);
        if (const Pane *pane = activePane()) {
            pane->view()->setFocus();
        }
    }
}

void TerminalTab::rebuild()
{
    // The places leave the old splitters before these go, so their sessions live on.
    for (const Slot &slot : std::as_const(m_slots)) {
        if (QWidget *w = slot.widget()) {
            w->setParent(this);
            w->hide();
        }
    }
    if (m_root) {
        m_body->removeWidget(m_root);
        if (std::ranges::none_of(m_slots, [this](const Slot &s) { return s.widget() == m_root; })) {
            m_root->deleteLater();
        }
        m_root = nullptr;
    }
    if (m_maximized >= 0 && m_maximized < m_slots.size()) {
        m_root = m_slots.at(m_maximized).widget();
    } else {
        QList<QWidget *> places;
        for (const Slot &slot : std::as_const(m_slots)) {
            places.append(slot.widget());
        }
        m_root = buildSplitters(layoutTree(m_layout), places, this);
    }
    if (m_root) {
        m_body->addWidget(m_root);
        m_root->show();
    }
    const bool split = m_slots.size() > 1;
    for (qsizetype i = 0; i < m_slots.size(); ++i) {
        if (Pane *pane = m_slots.at(i).pane) {
            pane->setHeaderVisible(split);
            pane->setMaximized(m_maximized == i);
        }
        if (QWidget *w = m_slots.at(i).widget(); w && (m_maximized < 0 || m_maximized == i)) {
            w->show();
        }
    }
    setActive(m_active);
}

} // namespace app
