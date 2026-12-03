// The sidebar's actions on its items: the context menu, copy, paste and duplicate with their
// shortcuts, deletion and dragging. The tree itself is in Sidebar.cpp.

#include "app/Confirm.h"
#include "app/Shortcuts.h"
#include "app/Sidebar.h"
#include "app/SidebarModel.h"
#include "core/Connector.h"
#include "core/Library.h"
#include "ui/Icons.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QMenu>
#include <QShortcut>
#include <QTreeView>

using namespace Qt::StringLiterals;

namespace app {

void Sidebar::showMenu(const QPoint &position)
{
    const QModelIndex index = m_tree->indexAt(position);
    const QString kind = index.data(KindRole).toString();
    const QString id = index.data(IdRole).toString();
    QMenu menu(this);
    // A protected item offers to unlock or lock it; an item outside protection, to protect it.
    const auto addProtection = [&] {
        const QString protection = m_library->protectionOf(id);
        if (protection == id && !m_library->isUnlocked(id)) {
            menu.addAction(ui::icon(u"Lock"_s), tr("Unlock…"), this, [this, kind, id] {
                Q_EMIT(kind == u"host" ? hostClicked(id) : collectionClicked(id));
            });
        } else if (protection == id) {
            menu.addAction(ui::icon(u"Lock"_s), tr("Lock"), this,
                           [this, id] { m_library->lockItem(id); });
            menu.addAction(ui::icon(u"Security"_s), tr("Protection…"), this,
                           [this, id] { Q_EMIT protectionRequested(id); });
        } else if (protection.isEmpty()) {
            menu.addAction(ui::icon(u"Lock"_s), tr("Protect…"), this,
                           [this, id] { Q_EMIT protectRequested(id); });
        }
    };
    const bool copied = (m_copiedKind == u"host" && m_library->host(m_copiedId)) ||
                        (m_copiedKind == u"collection" && m_library->collection(m_copiedId));
    auto *paste = new QAction(ui::icon(u"Paste"_s), tr("Paste"), &menu);
    paste->setShortcut(Shortcuts::current()->keys(Action::SidebarPaste).value(0));
    paste->setEnabled(copied);
    connect(paste, &QAction::triggered, this, [this, index] { this->paste(index); });
    const auto addCopyActions = [&](const QModelIndex &item) {
        QAction *copy =
            menu.addAction(ui::icon(u"Copy"_s), tr("Copy"), this, [this, item] { copyItem(item); });
        copy->setShortcut(Shortcuts::current()->keys(Action::SidebarCopy).value(0));
        menu.addAction(paste);
        QAction *twin = menu.addAction(ui::icon(u"Duplicate"_s), tr("Duplicate"), this,
                                       [this, item] { duplicate(item); });
        twin->setShortcut(Shortcuts::current()->keys(Action::SidebarDuplicate).value(0));
    };
    const auto addDelete = [&] {
        QAction *remove = menu.addAction(ui::icon(u"Delete"_s, ui::IconTone::Error), tr("Delete…"),
                                         this, [this, index] { confirmDelete(index); });
        remove->setShortcut(Qt::Key_Delete);
    };
    if (kind == u"host") {
        const std::optional<core::Host> h = m_library->host(id);
        menu.addAction(ui::icon(u"Play"_s), tr("Connect"), this,
                       [this, id] { Q_EMIT hostActivated(id); });
        const bool ssh = h && h->protocol == core::Protocol::Ssh;
        menu.addAction(ui::icon(u"Folder"_s), tr("Files"), this,
                       [this, id] { Q_EMIT filesRequested(id); })
            ->setEnabled(ssh);
        QAction *edit = menu.addAction(ui::icon(u"Edit"_s), tr("Edit"), this,
                                       [this, index] { this->edit(index); });
        edit->setShortcut(Qt::Key_F2);
        menu.addAction(ui::icon(u"Copy"_s), tr("Copy address"), this,
                       [this, id] { copyAddress(id); })
            ->setEnabled(h && m_library->isUnlocked(h->protection));
        const bool favorite = h && h->favorite;
        menu.addAction(ui::icon(favorite ? u"FavoriteFilled"_s : u"Favorite"_s),
                       favorite ? tr("Remove from favourites") : tr("Add to favourites"), this,
                       [this, id, favorite] {
                           if (auto ok = m_library->setFavorite(id, !favorite); !ok) {
                               Q_EMIT failed(ok.error().message);
                           }
                       });
        menu.addSeparator();
        addCopyActions(index);
        menu.addSeparator();
        addProtection();
        addDelete();
    } else if (kind == u"collection") {
        menu.addAction(ui::icon(u"Play"_s), tr("Connect to all"), this,
                       [this, id] { Q_EMIT connectAllRequested(id); });
        menu.addAction(ui::icon(u"Server"_s), tr("New host here"), this,
                       [this, id] { Q_EMIT newHostRequested(id); });
        menu.addAction(ui::icon(u"Folder"_s), tr("New subcollection"), this,
                       [this, id] { Q_EMIT newCollectionRequested(id); });
        QAction *edit = menu.addAction(ui::icon(u"Edit"_s), tr("Edit…"), this,
                                       [this, index] { this->edit(index); });
        edit->setShortcut(Qt::Key_F2);
        menu.addSeparator();
        addCopyActions(index);
        menu.addSeparator();
        addProtection();
        addDelete();
    } else {
        menu.addAction(ui::icon(u"Server"_s), tr("New host"), this,
                       [this] { Q_EMIT newHostRequested(QString()); });
        menu.addAction(ui::icon(u"Folder"_s), tr("New collection"), this,
                       [this] { Q_EMIT newCollectionRequested(QString()); });
        menu.addSeparator();
        menu.addAction(paste);
    }
    menu.exec(m_tree->viewport()->mapToGlobal(position));
}

void Sidebar::copyAddress(const QString &id) const
{
    if (const std::optional<core::Host> h = m_library->host(id)) {
        QGuiApplication::clipboard()->setText(core::hostAddressText(*h, *m_library));
    }
}

void Sidebar::edit(const QModelIndex &index)
{
    const QString kind = index.data(KindRole).toString();
    const QString id = index.data(IdRole).toString();
    if (kind == u"host") {
        Q_EMIT editHostRequested(id);
    } else if (kind == u"collection") {
        Q_EMIT editCollectionRequested(id);
    }
}

QModelIndex Sidebar::markedIndex() const
{
    const QModelIndexList marked = m_tree->selectionModel()->selectedIndexes();
    return marked.isEmpty() ? m_tree->currentIndex() : marked.first();
}

void Sidebar::copyItem(const QModelIndex &index)
{
    const QString kind = index.data(KindRole).toString();
    if (kind == u"host" || kind == u"collection") {
        m_copiedKind = kind;
        m_copiedId = index.data(IdRole).toString();
    }
}

void Sidebar::paste(const QModelIndex &target)
{
    // Into a collection; beside a host, in its collection; otherwise at the top level.
    QString container;
    const QString kind = target.data(KindRole).toString();
    if (kind == u"collection") {
        container = target.data(IdRole).toString();
    } else if (kind == u"host") {
        if (const auto host = m_library->host(target.data(IdRole).toString())) {
            container = host->collectionId;
        }
    }
    const bool host = m_copiedKind == u"host" && m_library->host(m_copiedId);
    if (!host && !(m_copiedKind == u"collection" && m_library->collection(m_copiedId))) {
        return;
    }
    const core::Result<QString> copy = host ? m_library->copyHost(m_copiedId, container)
                                            : m_library->copyCollection(m_copiedId, container);
    if (!copy) {
        qWarning("Pasting a copy failed: %s", qPrintable(copy.error().detail));
        Q_EMIT failed(copy.error().message.isEmpty() ? tr("The copy cannot be pasted.")
                                                     : copy.error().message);
    }
}

void Sidebar::duplicate(const QModelIndex &index)
{
    const QString kind = index.data(KindRole).toString();
    const QString id = index.data(IdRole).toString();
    const auto host = kind == u"host" ? m_library->host(id) : std::nullopt;
    const auto collection = kind == u"collection" ? m_library->collection(id) : std::nullopt;
    if (!host && !collection) {
        return;
    }
    const core::Result<QString> copy = host ? m_library->copyHost(id, host->collectionId)
                                            : m_library->copyCollection(id, collection->parentId);
    if (!copy) {
        qWarning("Duplicating failed: %s", qPrintable(copy.error().detail));
        Q_EMIT failed(copy.error().message.isEmpty() ? tr("The copy cannot be made.")
                                                     : copy.error().message);
    }
}

void Sidebar::installShortcuts()
{
    // Copy, paste and duplicate act on the tree only while it has the focus: in a terminal these
    // keys belong to the program. Made again whenever the keys change.
    qDeleteAll(m_shortcuts);
    m_shortcuts.clear();
    const auto onTree = [this](Action action, auto slot) {
        for (const QKeySequence &keys : Shortcuts::current()->keys(action)) {
            auto *shortcut = new QShortcut(keys, m_tree, nullptr, nullptr, Qt::WidgetShortcut);
            connect(shortcut, &QShortcut::activated, this, slot);
            m_shortcuts.append(shortcut);
        }
    };
    onTree(Action::SidebarCopy, [this] { copyItem(markedIndex()); });
    onTree(Action::SidebarPaste, [this] { paste(markedIndex()); });
    onTree(Action::SidebarDuplicate, [this] { duplicate(markedIndex()); });
}

void Sidebar::confirmDelete(const QModelIndex &index)
{
    const QString kind = index.data(KindRole).toString();
    const QString id = index.data(IdRole).toString();
    const QString name = index.data().toString();
    // Hosts that are left and went through a deleted host connect directly from then on.
    QStringList deleted{id};
    if (kind != u"host") {
        deleted.clear();
        for (const core::Host &h : m_library->hostsIn(id)) {
            deleted.append(h.id);
        }
    }
    QStringList through;
    for (const core::Host &h : m_library->hosts()) {
        if (!deleted.contains(h.id) && deleted.contains(h.jumpHostId)) {
            through.append(h.name);
        }
    }
    // Collections that fill a deleted host in as the jump host of new hosts lose it too; a
    // deleted collection and its subcollections go anyway.
    QStringList goneCollections;
    if (kind != u"host") {
        goneCollections.append(id);
        for (qsizetype i = 0; i < goneCollections.size(); ++i) {
            for (const core::Collection &c : m_library->collections()) {
                if (c.parentId == goneCollections.at(i)) {
                    goneCollections.append(c.id);
                }
            }
        }
    }
    QStringList defaults;
    for (const core::Collection &c : m_library->collections()) {
        if (!goneCollections.contains(c.id) && deleted.contains(c.defaultJumpHostId)) {
            defaults.append(c.name);
        }
    }
    QString text;
    QString title;
    if (kind == u"host") {
        title = tr("Delete host");
        text = tr("Delete the host “%1” with its own credentials?").arg(name);
    } else {
        const auto count = static_cast<int>(deleted.size());
        title = tr("Delete collection");
        text = count == 0 ? tr("Delete the collection “%1”?").arg(name)
                          : tr("Delete the collection “%1” with its subcollections and %n hosts?",
                               nullptr, count)
                                .arg(name);
    }

    QStringList notes;
    if (!through.isEmpty()) {
        notes.append(tr("Used as the jump host of %n hosts: %1. They will connect directly.",
                        nullptr, static_cast<int>(through.size()))
                         .arg(through.join(u", "_s)));
    }
    if (!defaults.isEmpty()) {
        notes.append(tr("The default jump host of %n collections: %1. Their new hosts will "
                        "connect directly.",
                        nullptr, static_cast<int>(defaults.size()))
                         .arg(defaults.join(u", "_s)));
    }
    if (!confirm(this, {.title = title,
                        .text = text,
                        .accept = tr("Delete"),
                        .detail = notes.join(u"\n\n"_s),
                        .warning = true})) {
        return;
    }
    const core::Result<void> ok =
        kind == u"host" ? m_library->removeHost(id) : m_library->removeCollection(id);
    if (!ok) {
        Q_EMIT failed(ok.error().message);
    }
}

void Sidebar::drop(const QString &kind, const QString &id, const QString &targetKind,
                   const QString &targetId, const QString &beforeId)
{
    const QString container = targetKind == u"collection" ? targetId : QString();
    const core::Result<void> result = kind == u"host"
                                          ? m_library->moveHost(id, container, beforeId)
                                          : m_library->moveCollection(id, container, beforeId);
    if (!result && !result.error().message.isEmpty()) {
        Q_EMIT failed(result.error().message);
    }
}

} // namespace app
