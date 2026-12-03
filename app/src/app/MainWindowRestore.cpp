// The main window's tabs across runs and windows: wiring them, describing them for the next run,
// opening them again and taking them over from another window. The window itself is in
// MainWindow.cpp.

#include "app/CollectionEditor.h"
#include "app/FileBrowser.h"
#include "app/FileList.h"
#include "app/FilesPanel.h"
#include "app/FilesTab.h"
#include "app/HostEditor.h"
#include "app/KeychainTab.h"
#include "app/Locker.h"
#include "app/MainWindow.h"
#include "app/Pages.h"
#include "app/SettingsTab.h"
#include "app/Sidebar.h"
#include "app/TabBar.h"
#include "app/TerminalTab.h"
#include "app/Transfers.h"
#include "core/Library.h"
#include "ui/Popups.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalBlocker>
#include <QStackedWidget>

using namespace Qt::StringLiterals;

namespace app {

void MainWindow::wire(HostEditor *editor)
{
    connect(editor, &HostEditor::saved, this, [this, editor](const QString &id) {
        openHost(id);
        removeTabs({editor});
    });
    connect(editor, &HostEditor::cancelled, this, [this, editor] { removeTabs({editor}); });
}

void MainWindow::wire(CollectionEditor *editor)
{
    connect(editor, &CollectionEditor::saved, this, [this, editor](const QString &id) {
        openCollection(id);
        removeTabs({editor});
    });
    connect(editor, &CollectionEditor::cancelled, this, [this, editor] { removeTabs({editor}); });
}

void MainWindow::wire(KeychainTab *keychain)
{
    connect(keychain, &KeychainTab::hostRequested, this, &MainWindow::openHost);
    connect(keychain, &KeychainTab::notified, this,
            [this](const QString &message) { m_toast->showMessage(message); });
}

void MainWindow::wire(FilesTab *tab)
{
    // Queued: a session's connection that goes as the window closes must not reach back into it.
    connect(tab, &FilesTab::changed, this, [this, tab] { refreshTab(tab); }, Qt::QueuedConnection);
}

void MainWindow::applyListSettings()
{
    m_sidebar->setDoubleClick(m_settings.doubleClick());
    m_sidebar->setCompact(m_settings.compactLists());
    for (FileView *view : findChildren<FileView *>()) {
        view->setLowRows(m_settings.compactLists());
    }
}

QString MainWindow::describeTab(QWidget *widget) const
{
    QJsonObject o;
    if (const auto *terminal = qobject_cast<TerminalTab *>(widget)) {
        QJsonArray hosts;
        for (const Pane *pane : terminal->panes()) {
            // An address connected to without saving it has nothing to come back from.
            if (!pane->host().id.isEmpty()) {
                hosts.append(pane->host().id);
            }
        }
        if (hosts.isEmpty()) {
            return {};
        }
        o = {{u"type"_s, u"sessions"_s},
             {u"hosts"_s, hosts},
             {u"layout"_s, terminal->layoutKey()},
             {u"collection"_s, terminal->collectionId()}};
    } else if (const auto *files = qobject_cast<FilesTab *>(widget)) {
        if (files->host().id.isEmpty()) {
            return {};
        }
        o = {{u"type"_s, u"files"_s},
             {u"host"_s, files->host().id},
             {u"path"_s, files->remoteSide()->path()}};
    } else if (const auto *page = qobject_cast<LaunchPage *>(widget)) {
        o = {{u"type"_s, u"page"_s},
             {u"host"_s, page->hostId()},
             {u"collection"_s, page->collectionId()}};
    } else if (qobject_cast<SettingsTab *>(widget)) {
        o = {{u"type"_s, u"settings"_s}};
    } else if (qobject_cast<KeychainTab *>(widget)) {
        o = {{u"type"_s, u"keychain"_s}};
    } else {
        // An editor would come back without what was typed in it.
        return {};
    }
    if (m_names.contains(widget)) {
        o.insert(u"name"_s, m_names.value(widget));
    }
    if (widget == m_stack->currentWidget()) {
        o.insert(u"current"_s, true);
    }
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

void MainWindow::openSessions(const QJsonObject &description)
{
    TerminalTab *tab = makeTerminalTab();
    QString locked;
    for (const QJsonValue id : description.value(u"hosts").toArray()) {
        const auto host = m_library->host(id.toString());
        if (host && m_library->isUnlocked(host->protection)) {
            tab->addHost(*host);
        } else if (host) {
            locked = host->id;
        }
    }
    if (tab->panes().isEmpty()) {
        delete tab;
        if (!locked.isEmpty()) {
            openHost(locked);
        }
        return;
    }
    const QString collectionId = description.value(u"collection").toString();
    if (const auto collection = m_library->collection(collectionId)) {
        tab->setCollection(collection->id, collection->name, collection->icon, collection->color);
    }
    // Hosts that are gone leave no empty panes behind.
    if (tab->panes().size() == description.value(u"hosts").toArray().size()) {
        tab->setLayoutKey(description.value(u"layout").toString(tab->layoutKey()));
    }
    putTab(tab);
}

void MainWindow::openDescribed(const QString &description)
{
    const QJsonObject o = QJsonDocument::fromJson(description.toUtf8()).object();
    const QString type = o.value(u"type").toString();
    const QString hostId = o.value(u"host").toString();
    const QString collectionId = o.value(u"collection").toString();
    const int before = m_tabs->count();
    if (type == u"sessions") {
        openSessions(o);
    } else if (type == u"files") {
        if (const auto host = m_library->host(hostId)) {
            openFiles(*host, nullptr, o.value(u"path").toString());
        }
    } else if (type == u"page") {
        if (m_library->host(hostId)) {
            openHost(hostId);
        } else if (m_library->collection(collectionId)) {
            openCollection(collectionId);
        }
    } else if (type == u"settings") {
        openSettings();
    } else if (type == u"keychain") {
        openKeychain();
    }
    if (m_tabs->count() > before && o.contains(u"name")) {
        QWidget *widget = m_stack->widget(m_stack->count() - 1);
        m_names.insert(widget, o.value(u"name").toString());
        refreshTab(widget);
    }
}

void MainWindow::restoreTabs()
{
    if (!m_settings.restoreTabs()) {
        return;
    }
    m_restorePending = m_locker->isLocked();
    if (m_restorePending) {
        return;
    }
    int current = -1;
    for (const QString &tab : m_settings.openTabs()) {
        openDescribed(tab);
        if (QJsonDocument::fromJson(tab.toUtf8()).object().value(u"current").toBool()) {
            current = m_tabs->currentIndex();
        }
    }
    if (current >= 0) {
        m_tabs->setCurrentIndex(current);
    }
    refreshSessionStates();
}

void MainWindow::adoptTabs(MainWindow &other)
{
    QList<QWidget *> widgets;
    for (int i = 1; i < other.m_stack->count(); ++i) {
        widgets.append(other.m_stack->widget(i));
    }
    const QWidget *current = other.m_stack->currentWidget();
    m_settingsSection = other.m_settingsSection;
    int shown = -1;
    for (QWidget *widget : std::as_const(widgets)) {
        const int before = m_tabs->count();
        const QString name = other.m_names.value(widget);
        // What cannot be opened anew without losing something moves as it is.
        const auto move = [&](auto *tab) {
            disconnect(tab, nullptr, &other, nullptr);
            other.m_stack->removeWidget(tab);
            wire(tab);
            putTab(tab);
        };
        auto *host = qobject_cast<HostEditor *>(widget);
        auto *collection = qobject_cast<CollectionEditor *>(widget);
        auto *keychain = qobject_cast<KeychainTab *>(widget);
        auto *files = qobject_cast<FilesTab *>(widget);
        auto *terminal = qobject_cast<TerminalTab *>(widget);
        const FilesPanel *panel = terminal ? terminal->filesPanel() : nullptr;
        if (panel && panel->transfers()->running() > 0) {
            move(terminal);
        } else if (terminal) {
            TerminalTab *tab = makeTerminalTab();
            const QString layout = terminal->layoutKey();
            for (Pane *pane : terminal->takeSessions()) {
                tab->takeIn(pane);
            }
            if (const auto c = m_library->collection(terminal->collectionId())) {
                tab->setCollection(c->id, c->name, c->icon, c->color);
            }
            tab->setLayoutKey(layout);
            putTab(tab);
        } else if (host && host->hasUnsavedChanges()) {
            move(host);
        } else if (host && !host->hostId().isEmpty()) {
            editHost(host->hostId());
        } else if (host) {
            newHost(QString());
        } else if (collection && collection->hasUnsavedChanges()) {
            move(collection);
        } else if (collection) {
            editCollection(collection->collectionId(), QString());
        } else if (keychain && keychain->hasUnsavedChanges()) {
            move(keychain);
        } else if (files && files->transfers()->running() > 0) {
            move(files);
        } else if (files) {
            openFiles(files->host(), files->sharedSftp(), files->remoteSide()->path());
        } else {
            openDescribed(other.describeTab(widget));
        }
        if (m_tabs->count() > before && !name.isEmpty()) {
            QWidget *opened = m_stack->widget(m_stack->count() - 1);
            m_names.insert(opened, name);
            refreshTab(opened);
        }
        if (widget == current) {
            shown = m_tabs->currentIndex();
        }
    }
    if (shown >= 0) {
        m_tabs->setCurrentIndex(shown);
    }
    refreshSessionStates();
    // Nothing is left there to ask about, or to close.
    const QSignalBlocker blocker(other.m_tabs);
    for (QWidget *widget : std::as_const(widgets)) {
        if (widget->parentWidget() == other.m_stack) {
            other.m_stack->removeWidget(widget);
            widget->setParent(&other);
            widget->hide();
        }
    }
    other.m_used.clear();
    other.m_names.clear();
}

} // namespace app
