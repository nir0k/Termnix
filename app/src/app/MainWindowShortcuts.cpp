// The window's keyboard shortcuts, made from the current keys. The window itself is in
// MainWindow.cpp.

#include "app/FilesPanel.h"
#include "app/Locker.h"
#include "app/MainWindow.h"
#include "app/Shortcuts.h"
#include "app/Sidebar.h"
#include "app/TabBar.h"
#include "app/TerminalTab.h"

#include <QApplication>
#include <QShortcut>
#include <QStackedWidget>

using namespace Qt::StringLiterals;

namespace app {

void MainWindow::installShortcuts()
{
    // Made again whenever the keys change in Settings → Keyboard.
    qDeleteAll(m_shortcuts);
    m_shortcuts.clear();
    const Shortcuts &keys = *Shortcuts::current();
    const auto add = [this](const QKeySequence &sequence, auto slot) {
        auto *s = new QShortcut(sequence, this);
        connect(s, &QShortcut::activated, this, slot);
        m_shortcuts.append(s);
    };
    const auto on = [&](Action action, auto slot) {
        for (const QKeySequence &sequence : keys.keys(action)) {
            add(sequence, slot);
        }
    };
    const auto withTab = [this](auto act) {
        return [this, act] {
            if (auto *tab = qobject_cast<TerminalTab *>(m_stack->currentWidget())) {
                act(tab);
            }
        };
    };
    on(Action::QuickConnect, [this] { quickConnect(); });
    on(Action::OpenFiles, [this] { quickConnect(true); });
    on(Action::FilesPanel, withTab([](TerminalTab *tab) { tab->toggleFiles(); }));
    on(Action::NewHost, [this] { newHost(QString()); });
    on(Action::ToggleSidebar, [this] { setSidebarShown(!m_sidebar->isVisible()); });
    on(Action::Settings, [this] { openSettings(); });
    on(Action::Keychain, [this] { openKeychain(); });
    on(Action::Lock, [this] {
        if (m_locker->isEnabled()) {
            lockByHand();
        }
    });
    on(Action::CloseTab, [this] {
        if (m_tabs->currentIndex() >= 0) {
            closeTab(m_tabs->currentIndex());
        }
    });
    on(Action::NewTabForHost, withTab([this](TerminalTab *tab) {
           if (tab->activePane()) {
               connectHost(tab->activePane()->host());
           }
       }));
    on(Action::NextTab, [this] {
        if (m_tabs->count() > 0) {
            m_tabs->setCurrentIndex((m_tabs->currentIndex() + 1) % m_tabs->count());
        }
    });
    on(Action::PreviousTab, [this] {
        if (m_tabs->count() > 0) {
            m_tabs->setCurrentIndex((m_tabs->currentIndex() + m_tabs->count() - 1) %
                                    m_tabs->count());
        }
    });
    const QList<QKeyCombination> tabKeys = keys.combinations(Action::GoToTab);
    for (qsizetype n = 0; n < tabKeys.size(); ++n) {
        add(QKeySequence(tabKeys.at(n)), [this, n] {
            if (n < m_tabs->count()) {
                m_tabs->setCurrentIndex(static_cast<int>(n));
            }
        });
    }
    on(Action::FullScreen, [this] { setWindowState(windowState() ^ Qt::WindowFullScreen); });
    on(Action::Find, withTab([](TerminalTab *tab) { tab->showFind(); }));
    on(Action::FindNext, withTab([](TerminalTab *tab) { tab->findNext(false); }));
    on(Action::FindPrevious, withTab([](TerminalTab *tab) { tab->findNext(true); }));
    on(Action::ZoomIn, withTab([](TerminalTab *tab) { tab->zoom(1); }));
    on(Action::ZoomOut, withTab([](TerminalTab *tab) { tab->zoom(-1); }));
    on(Action::ZoomReset, withTab([](TerminalTab *tab) { tab->zoom(0); }));
    on(Action::FocusNextArea, [this] { cycleFocus(1); });
    on(Action::FocusPreviousArea, [this] { cycleFocus(-1); });
    for (QShortcut *shortcut : std::as_const(m_shortcuts)) {
        shortcut->setEnabled(!m_locker->isLocked());
    }
}

void MainWindow::cycleFocus(int step)
{
    // The areas in order; within one, the widget that takes the focus (null for the first one
    // the Tab key would reach).
    struct Area
    {
        QWidget *widget;
        QWidget *target;
    };
    QList<Area> areas;
    if (m_sidebar->isVisible()) {
        areas.append({m_sidebar, nullptr});
    }
    QWidget *current = m_stack->currentWidget();
    if (auto *tab = qobject_cast<TerminalTab *>(current)) {
        const Pane *pane = tab->activePane();
        areas.append({tab, pane ? pane->view() : nullptr});
        if (FilesPanel *files = tab->filesPanel(); files && files->isVisible()) {
            areas.append({files, nullptr});
        }
    } else if (current) {
        areas.append({current, nullptr});
    }
    if (areas.isEmpty()) {
        return;
    }
    // The innermost area holding the focus: the Files panel lies inside its tab.
    const QWidget *focus = QApplication::focusWidget();
    qsizetype at = -1;
    for (qsizetype i = 0; i < areas.size(); ++i) {
        if (focus && (areas.at(i).widget == focus || areas.at(i).widget->isAncestorOf(focus))) {
            at = i;
        }
    }
    const qsizetype count = areas.size();
    const Area &next = areas.at(at < 0 ? 0 : (at + step + count) % count);
    if (next.target) {
        next.target->setFocus(Qt::TabFocusReason);
        return;
    }
    // The first widget of the area in the focus chain that takes the focus from the keyboard.
    QWidget *w = next.widget;
    for (int guard = 0; guard < 10000; ++guard) {
        w = w->nextInFocusChain();
        if (w == next.widget) {
            break;
        }
        if (next.widget->isAncestorOf(w) && w->isVisible() && w->isEnabled() &&
            (w->focusPolicy() & Qt::TabFocus)) {
            w->setFocus(Qt::TabFocusReason);
            return;
        }
    }
}

} // namespace app
