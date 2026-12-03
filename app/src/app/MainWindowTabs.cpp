// The main window's tabs: adding, describing and closing them, and their menu. The window itself
// is in MainWindow.cpp.

#include "app/CollectionEditor.h"
#include "app/Confirm.h"
#include "app/FileBrowser.h"
#include "app/FilesTab.h"
#include "app/HostEditor.h"
#include "app/KeychainTab.h"
#include "app/Locker.h"
#include "app/MainWindow.h"
#include "app/Pages.h"
#include "app/Pickers.h"
#include "app/SettingsTab.h"
#include "app/Sidebar.h"
#include "app/TabBar.h"
#include "app/TerminalTab.h"
#include "core/Library.h"
#include "ui/Icons.h"

#include <QInputDialog>
#include <QLocale>
#include <QMenu>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QToolButton>

using namespace Qt::StringLiterals;

namespace app {

int MainWindow::indexOf(QWidget *widget) const
{
    const int index = m_stack->indexOf(widget);
    return index > 0 ? index - 1 : -1;
}

void MainWindow::putTab(QWidget *widget, QWidget *replace, bool preview)
{
    int index = replace ? indexOf(replace) : -1;
    if (index >= 0) {
        m_stack->insertWidget(index + 1, widget);
        m_stack->removeWidget(replace);
        replace->deleteLater();
        m_tabs->setTabText(index, QString());
    } else {
        m_stack->addWidget(widget);
        index = m_tabs->addTab(QString());
    }
    m_tabs->setPreview(index, preview);
    m_tabs->setState(index, -1);
    refreshTab(widget);
    m_tabs->setCurrentIndex(index);
    onCurrentChanged(index);
    updateStartPage();
}

void MainWindow::refreshTab(QWidget *widget)
{
    const int index = indexOf(widget);
    if (index < 0) {
        return;
    }
    QString title;
    QIcon icon;
    int state = -1;
    if (auto *page = qobject_cast<LaunchPage *>(widget)) {
        if (const auto h = m_library->host(page->hostId())) {
            title = h->name;
            icon = itemIcon(h->icon, m_library->hostColor(*h));
        } else if (const auto c = m_library->collection(page->collectionId())) {
            title = c->name;
            icon = itemIcon(c->icon, c->color);
        } else {
            // The host or collection was deleted: its page goes too.
            removeTabs({widget});
            return;
        }
    } else if (auto *editor = qobject_cast<HostEditor *>(widget)) {
        const auto h = m_library->host(editor->hostId());
        if (!editor->hostId().isEmpty() && (!h || !m_library->isUnlocked(h->protection))) {
            // The host was deleted or locked: its editor goes too.
            removeTabs({widget});
            return;
        }
        title = h ? tr("Edit %1").arg(h->name) : tr("New host");
        icon = ui::icon(u"Edit"_s);
    } else if (auto *form = qobject_cast<CollectionEditor *>(widget)) {
        const auto c = m_library->collection(form->collectionId());
        if (!c && !form->collectionId().isEmpty()) {
            // The collection was deleted, or is inside a locked one: its editor goes too.
            removeTabs({widget});
            return;
        }
        title = c ? tr("Edit %1").arg(c->name) : tr("New collection");
        icon = ui::icon(u"Edit"_s);
    } else if (qobject_cast<SettingsTab *>(widget)) {
        title = tr("Settings");
        icon = ui::icon(u"Settings"_s);
    } else if (qobject_cast<KeychainTab *>(widget)) {
        title = tr("Keychain");
        icon = ui::icon(u"Key"_s);
    } else if (auto *tab = qobject_cast<TerminalTab *>(widget)) {
        title = tab->title();
        icon = tab->icon();
        state = static_cast<int>(tab->state());
    } else if (auto *files = qobject_cast<FilesTab *>(widget)) {
        title = files->title();
        icon = files->icon();
        state = static_cast<int>(files->state());
    }
    title = m_names.value(widget, title);
    m_tabs->setTabText(index, title);
    m_tabs->setTabIcon(index, icon);
    m_tabs->setTabToolTip(index, title);
    m_tabs->setState(index, state);
}

void MainWindow::onCurrentChanged(int index)
{
    QWidget *widget = index >= 0 ? m_stack->widget(index + 1) : m_start;
    if (!widget) {
        return;
    }
    m_stack->setCurrentWidget(widget);
    m_used[widget] = ++m_useCounter;
    m_tabs->setAttention(index, false);
    QString hostId;
    QString collectionId;
    if (auto *page = qobject_cast<LaunchPage *>(widget)) {
        hostId = page->hostId();
        collectionId = page->collectionId();
    } else if (auto *editor = qobject_cast<HostEditor *>(widget)) {
        hostId = editor->hostId();
    } else if (auto *form = qobject_cast<CollectionEditor *>(widget)) {
        collectionId = form->collectionId();
    } else if (auto *files = qobject_cast<FilesTab *>(widget)) {
        hostId = files->host().id;
    } else if (auto *tab = qobject_cast<TerminalTab *>(widget)) {
        if (const Pane *pane = tab->activePane()) {
            hostId = pane->host().id;
            pane->view()->setFocus();
        }
    }
    m_sidebar->setCurrent(hostId, collectionId);
    m_sidebar->setKeychainActive(qobject_cast<KeychainTab *>(widget) != nullptr);
}

void MainWindow::closeTab(int index)
{
    if (QWidget *widget = index >= 0 ? m_stack->widget(index + 1) : nullptr) {
        closeTabs({widget});
    }
}

bool MainWindow::hasUnsavedChanges(const QWidget *tab)
{
    if (const auto *host = qobject_cast<const HostEditor *>(tab)) {
        return host->hasUnsavedChanges();
    }
    if (const auto *collection = qobject_cast<const CollectionEditor *>(tab)) {
        return collection->hasUnsavedChanges();
    }
    const auto *keychain = qobject_cast<const KeychainTab *>(tab);
    return keychain && keychain->hasUnsavedChanges();
}

bool MainWindow::confirmQuit()
{
    int unsaved = 0;
    for (int i = 1; i < m_stack->count(); ++i) {
        unsaved += hasUnsavedChanges(m_stack->widget(i)) ? 1 : 0;
    }
    if (unsaved > 0) {
        // Termnix may be in the tray: the question needs its window.
        show();
        raise();
        activateWindow();
        const QString text = tr("Tabs with unsaved changes: %1.").arg(QLocale().toString(unsaved));
        if (!confirm(this, {.title = tr("Quit Termnix"),
                            .text = text + u'\n' + tr("Quit without saving?"),
                            .accept = tr("Quit"),
                            .warning = true})) {
            return false;
        }
    }
    m_quitting = true;
    return true;
}

void MainWindow::lockByHand()
{
    int unsaved = 0;
    for (int i = 1; i < m_stack->count(); ++i) {
        const auto *editor = qobject_cast<const CollectionEditor *>(m_stack->widget(i));
        unsaved += editor && editor->hasUnsavedChanges() ? 1 : 0;
    }
    if (unsaved > 0) {
        const QString text =
            tr("Collections with unsaved changes: %1.").arg(QLocale().toString(unsaved));
        if (!confirm(this, {.title = tr("Lock Termnix"),
                            .text = text + u'\n' + tr("Lock without saving them?"),
                            .accept = tr("Lock"),
                            .warning = true})) {
            return;
        }
    }
    m_discardOnLock = true;
    m_locker->lockNow(Locker::Reason::Hand);
    m_discardOnLock = false;
}

void MainWindow::closeTabs(const QList<QWidget *> &widgets)
{
    // A tab may have gone while the menu was open, or goes while the question waits, as when
    // Termnix locks.
    const auto gone = [this](QWidget *w) { return indexOf(w) < 0; };
    QList<QWidget *> left = widgets;
    left.removeIf(gone);
    int running = 0;
    int unsaved = 0;
    for (const QWidget *widget : std::as_const(left)) {
        const auto *tab = qobject_cast<const TerminalTab *>(widget);
        running += tab && tab->hasRunningSession() && m_settings.confirmCloseSession() ? 1 : 0;
        unsaved += hasUnsavedChanges(widget) ? 1 : 0;
    }
    if (running + unsaved > 0) {
        QString title = tr("Close tabs");
        QStringList question;
        if (left.size() == 1) {
            title = tr("Close tab");
            const QString name = m_tabs->tabText(indexOf(left.first()));
            question.append(
                running > 0 ? tr("“%1” has a running session. Close it?").arg(name)
                            : tr("“%1” has unsaved changes. Close it without saving?").arg(name));
        } else {
            if (running > 0) {
                question.append(
                    tr("Tabs with running sessions: %1.").arg(QLocale().toString(running)));
            }
            if (unsaved > 0) {
                question.append(
                    tr("Tabs with unsaved changes: %1.").arg(QLocale().toString(unsaved)));
            }
            question.append(unsaved > 0 ? tr("Close them all without saving?")
                                        : tr("Close them all?"));
        }
        // Unsaved changes are not lost with a stray Enter.
        if (!confirm(this, {.title = title,
                            .text = question.join(u'\n'),
                            .accept = tr("Close"),
                            .warning = unsaved > 0})) {
            return;
        }
    }
    left.removeIf(gone);
    removeTabs(left);
}

void MainWindow::removeTabs(const QList<QWidget *> &widgets)
{
    if (widgets.isEmpty()) {
        return;
    }
    {
        // The tabs and their pages are out of step until each page has gone too.
        const QSignalBlocker blocker(m_tabs);
        for (QWidget *widget : widgets) {
            const int index = indexOf(widget);
            if (index < 0) {
                continue;
            }
            m_tabs->removeTab(index);
            m_stack->removeWidget(widget);
            m_used.remove(widget);
            m_names.remove(widget);
            widget->deleteLater();
        }
        // The last used tab comes forward.
        QWidget *next = nullptr;
        quint64 best = 0;
        for (int i = 1; i < m_stack->count(); ++i) {
            if (m_used.value(m_stack->widget(i)) >= best) {
                best = m_used.value(m_stack->widget(i));
                next = m_stack->widget(i);
            }
        }
        if (next) {
            m_tabs->setCurrentIndex(indexOf(next));
        }
    }
    onCurrentChanged(m_tabs->currentIndex());
    updateStartPage();
    refreshSessionStates();
}

void MainWindow::showTabMenu(const QPoint &position)
{
    QWidget *widget = m_stack->widget(m_tabs->tabAt(position) + 1);
    if (m_tabs->tabAt(position) < 0 || !widget) {
        return;
    }
    QList<QWidget *> all;
    QList<QWidget *> others;
    QList<QWidget *> right;
    for (int i = 1; i < m_stack->count(); ++i) {
        all.append(m_stack->widget(i));
        if (m_stack->widget(i) != widget) {
            others.append(m_stack->widget(i));
        }
        if (i > m_stack->indexOf(widget)) {
            right.append(m_stack->widget(i));
        }
    }
    QMenu menu(this);
    menu.setObjectName(u"tabMenu"_s);
    auto *terminal = qobject_cast<TerminalTab *>(widget);
    const auto *files = qobject_cast<FilesTab *>(widget);
    if (terminal || files) {
        const QAction *twin = menu.addAction(ui::icon(u"Duplicate"_s), tr("Duplicate"));
        connect(twin, &QAction::triggered, this, [this, widget] { duplicateTab(widget); });
        if (terminal) {
            const QAction *again = menu.addAction(ui::icon(u"Reconnect"_s), tr("Reconnect"));
            connect(again, &QAction::triggered, this, [terminal] {
                for (Pane *pane : terminal->panes()) {
                    pane->reconnect();
                }
            });
        }
        const QAction *name = menu.addAction(ui::icon(u"Edit"_s), tr("Rename…"));
        connect(name, &QAction::triggered, this, [this, widget] { renameTab(widget); });
        menu.addSeparator();
    }
    const QAction *close = menu.addAction(ui::icon(u"Close"_s), tr("Close"));
    QAction *closeOthers = menu.addAction(tr("Close others"));
    closeOthers->setEnabled(!others.isEmpty());
    QAction *closeRight = menu.addAction(tr("Close to the right"));
    closeRight->setEnabled(!right.isEmpty());
    const QAction *closeAll = menu.addAction(tr("Close all"));
    connect(closeRight, &QAction::triggered, this, [this, right] { closeTabs(right); });
    connect(close, &QAction::triggered, this, [this, widget] { closeTab(indexOf(widget)); });
    connect(closeOthers, &QAction::triggered, this, [this, others] { closeTabs(others); });
    connect(closeAll, &QAction::triggered, this, [this, all] { closeTabs(all); });
    menu.exec(m_tabs->mapToGlobal(position));
}

void MainWindow::duplicateTab(QWidget *widget)
{
    if (const auto *files = qobject_cast<FilesTab *>(widget)) {
        openFiles(files->host(), nullptr, files->remoteSide()->path());
        return;
    }
    const auto *tab = qobject_cast<TerminalTab *>(widget);
    if (!tab) {
        return;
    }
    TerminalTab *copy = makeTerminalTab();
    for (const Pane *pane : tab->panes()) {
        if (m_library->isUnlocked(pane->host().protection)) {
            copy->addHost(pane->host());
        }
    }
    if (copy->panes().isEmpty()) {
        delete copy;
        return;
    }
    if (const auto collection = m_library->collection(tab->collectionId())) {
        copy->setCollection(collection->id, collection->name, collection->icon, collection->color);
    }
    copy->setLayoutKey(tab->layoutKey());
    putTab(copy);
    refreshSessionStates();
}

void MainWindow::renameTab(QWidget *widget)
{
    bool ok = false;
    const QString name =
        QInputDialog::getText(this, tr("Rename tab"), tr("Name; empty for the host's"),
                              QLineEdit::Normal, m_tabs->tabText(indexOf(widget)), &ok)
            .trimmed();
    // The tab may have gone while the question waited.
    if (!ok || indexOf(widget) < 0) {
        return;
    }
    if (name.isEmpty()) {
        m_names.remove(widget);
    } else {
        m_names.insert(widget, name);
    }
    refreshTab(widget);
}

void MainWindow::showTabList()
{
    QMenu menu(this);
    menu.setObjectName(u"tabList"_s);
    for (int i = 0; i < m_tabs->count(); ++i) {
        // Names may hold ampersands, which a menu would take for a key.
        QAction *entry =
            menu.addAction(m_tabs->tabIcon(i), m_tabs->tabText(i).replace(u'&', u"&&"_s));
        QFont font = entry->font();
        font.setBold(i == m_tabs->currentIndex());
        entry->setFont(font);
        connect(entry, &QAction::triggered, this, [this, i] { m_tabs->setCurrentIndex(i); });
    }
    menu.exec(m_tabList->mapToGlobal(QPoint(0, m_tabList->height())));
}

} // namespace app
