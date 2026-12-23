#pragma once

#include "app/Pane.h"
#include "app/Settings.h"

#include <QHash>
#include <QWidget>

class QHBoxLayout;
class QLineEdit;
class QShortcut;
class QStandardItem;
class QToolButton;
class QTreeView;
class QModelIndex;

namespace core {
class Library;
}

namespace app {

/// The sidebar: search, Favourites and the tree of collections with their hosts, in the palette's
/// dark variant; Settings below.
///
/// It moves hosts and collections by dragging, folds collections, marks favourites and deletes
/// after a confirmation itself; opening, editing and connecting are asked of the window.
class Sidebar : public QWidget
{
    Q_OBJECT

public:
    explicit Sidebar(core::Library *library, QWidget *parent = nullptr);

    /// Puts a button of the window at the end of the header row, after the New button; the sidebar
    /// takes it over.
    void addHeaderButton(QToolButton *button);
    /// Marks the host or collection of the current tab; empty ids clear the mark.
    void setCurrent(const QString &hostId, const QString &collectionId);
    /// Highlights the keychain's button while the keychain is the current tab.
    void setKeychainActive(bool active);
    /// Shows the Lock now button, while the app lock is on.
    void setLockAvailable(bool available);
    /// Shows the state of the hosts' sessions as dots.
    void setSessionStates(const QHash<QString, Pane::State> &states);
    /// Returns and restores the folded sections (`favorites`, `hosts`).
    QStringList foldedSections() const;
    void setFoldedSections(const QStringList &sections);
    /// Sets what a double click on a host does, for the tooltips.
    void setDoubleClick(DoubleClick action);
    /// Makes the rows lower, or as high as usual.
    void setCompact(bool compact);

Q_SIGNALS:
    void hostClicked(const QString &id);
    /// The person asked to connect to a host.
    void hostActivated(const QString &id);
    void hostDoubleClicked(const QString &id);
    /// The person asked for the files of a host.
    void filesRequested(const QString &id);
    void collectionClicked(const QString &id);
    void connectAllRequested(const QString &collectionId);
    void newHostRequested(const QString &collectionId);
    void newCollectionRequested(const QString &parentId);
    void editHostRequested(const QString &id);
    void editCollectionRequested(const QString &id);
    /// The person asked to protect an item with a password.
    void protectRequested(const QString &id);
    /// The person asked to change the protection of an unlocked item.
    void protectionRequested(const QString &id);
    void settingsRequested();
    void keychainRequested();
    /// The person asked to lock Termnix now.
    void lockRequested();
    /// An operation failed, with a message for the person.
    void failed(const QString &message);

public:
    /// Takes the keys of the search field and of the tree.
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// Takes a key of the search field: Down goes to the list, Enter opens the first entry found
    /// and Esc clears the search.
    ///
    /// @return Whether the key was one of them.
    bool searchKey(int key);
    /// Takes a key of the tree for its marked entry: Enter connects to a host and opens a
    /// collection, F2 edits, Delete deletes after a question.
    ///
    /// @return Whether the key was one of them.
    bool treeKey(int key);
    /// Copies the address of a host.
    void copyAddress(const QString &id) const;
    /// Opens the editor of the host or collection of an entry.
    void edit(const QModelIndex &index);
    /// Lists the collections and hosts that fit the search.
    void showFound(const QString &needle);
    /// Rebuilds the tree from the library, keeping the mark and the folding.
    void rebuild();
    /// Adds a collection, its subcollections and hosts under a parent item.
    void addCollection(QStandardItem *parent, const QString &id);
    /// Creates a collection's item without its contents; null for one that is gone.
    QStandardItem *collectionItem(const QString &id) const;
    /// Creates a host's item.
    QStandardItem *hostItem(const QString &id) const;
    /// Shows the menu of an item.
    void showMenu(const QPoint &position);
    /// Asks and deletes a host or a collection.
    void confirmDelete(const QModelIndex &index);
    /// Makes the tree's copy, paste and duplicate shortcuts from the current keys.
    void installShortcuts();
    /// Remembers the host or collection of an entry for Paste; nothing leaves Termnix.
    void copyItem(const QModelIndex &index);
    /// Pastes a copy of the remembered host or collection where an entry is: into a collection,
    /// beside a host, or at the top level for a header or no entry.
    void paste(const QModelIndex &target);
    /// Creates a copy of the host or collection of an entry right after it.
    void duplicate(const QModelIndex &index);
    /// Returns the entry the keyboard's copy, paste and duplicate act on: the marked one.
    QModelIndex markedIndex() const;
    /// Moves a dragged host or collection.
    void drop(const QString &kind, const QString &id, const QString &targetKind,
              const QString &targetId, const QString &beforeId);

    core::Library *m_library;
    /// The header row: search and New, level with the content's tab strip.
    QHBoxLayout *m_header = nullptr;
    /// The New button, which the header's buttons follow.
    QToolButton *m_add = nullptr;
    QLineEdit *m_search;
    class SidebarModel *m_model;
    class SidebarDelegate *m_delegate;
    QTreeView *m_tree;
    QToolButton *m_keychain = nullptr;
    QToolButton *m_lock = nullptr;
    QString m_currentHost;
    QString m_currentCollection;
    QHash<QString, Pane::State> m_states;
    QStringList m_folded;
    DoubleClick m_doubleClick = DoubleClick::Connect;
    bool m_rebuilding = false;
    /// The kind (`host`, `collection`) and id of what Copy remembered.
    QString m_copiedKind;
    QString m_copiedId;
    QList<QShortcut *> m_shortcuts;
};

} // namespace app
