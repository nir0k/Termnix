#pragma once

#include <QStandardItemModel>
#include <QStyledItemDelegate>

#include <functional>

namespace app {

/// The data of the sidebar's entries.
enum SidebarRole {
    /// `header`, `collection` or `host`.
    KindRole = Qt::UserRole + 1,
    /// The record's id, or the section's key for a header.
    IdRole,
    /// The number of hosts of a collection.
    CountRole,
    /// The glyph.
    IconRole,
    /// The colour of the glyph: the item's, or the collection's for a host.
    ColorRole,
    /// The colour of the name: the item's own colour only.
    NameColorRole,
    /// The state of a host's session as Pane::State, or -1 for none.
    StateRole,
    /// The protocol mark of a host: empty for SSH.
    ProtocolRole,
    /// Whether a header offers + after its name.
    AddRole,
    /// Whether a host entry is the copy in Favourites.
    FavoriteCopyRole,
    /// The protection of a protected collection or host itself, as SidebarLock.
    LockRole,
};

/// How a protected item shows in the sidebar.
enum class SidebarLock { None, Locked, Unlocked };

/// Creates a section header that folds its entries.
QStandardItem *makeHeader(const QString &key, const QString &text, bool add);

/// The entries of the sidebar, taking drops of hosts and collections. Drops only ask for the
/// change; the tree is rebuilt from the library afterwards.
class SidebarModel : public QStandardItemModel
{
public:
    using QStandardItemModel::QStandardItemModel;

    /// Called on a drop: the dragged kind and id, the target container's kind (`collection` or
    /// `header`) and id, and the entry it goes before (empty for the end).
    std::function<void(const QString &, const QString &, const QString &, const QString &,
                       const QString &)>
        dropped;

    QStringList mimeTypes() const override;
    Qt::DropActions supportedDropActions() const override;
    QMimeData *mimeData(const QModelIndexList &indexes) const override;
    bool canDropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                         const QModelIndex &parent) const override;
    bool dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                      const QModelIndex &parent) override;
};

/// Draws a sidebar entry: glyph, name, protocol mark, count or session dot; a section header in
/// the muted label style with an optional +.
class SidebarDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

    /// Makes the rows lower, or as high as usual.
    void setCompact(bool compact) { m_compact = compact; }

private:
    bool m_compact = false;
};

} // namespace app
