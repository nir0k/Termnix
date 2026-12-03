#pragma once

#include "core/Sftp.h"

#include <QAbstractTableModel>
#include <QTreeView>

namespace app {

/// The MIME type of remote paths dragged out of a Files view: one absolute path per line.
inline constexpr QLatin1StringView RemotePathsMime("application/x-termnix-remote-paths");

/// The entries of one folder for a Files view: name with its glyph, size, permissions on the remote
/// side or the type on this computer, and when it was modified. Hidden entries (names starting with
/// a dot) are left out unless shown. Dragging entries out carries local files as URLs and remote
/// ones as RemotePathsMime.
class FileModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column { Name, Size, Details, Modified, ColumnCount };

    /// @param remote Whether the entries are on the remote side.
    explicit FileModel(bool remote, QObject *parent = nullptr);

    /// Shows a folder's entries.
    ///
    /// @param folder The folder's path, which dragged entries are joined to.
    /// @param entries Its entries, folders first.
    void setEntries(const QString &folder, const QList<core::RemoteEntry> &entries);
    /// Shows or hides entries whose names start with a dot.
    void setShowHidden(bool show);
    /// Sorts by a column, folders always first; entries alike in it go by name. The chosen entries
    /// stay chosen.
    void sort(int column, Qt::SortOrder order = Qt::AscendingOrder) override;
    bool showHidden() const { return m_showHidden; }
    /// Returns the entry of a row.
    const core::RemoteEntry &entry(int row) const { return m_shown.at(row); }
    /// Returns the path of an entry, joined to the folder.
    QString pathOf(const core::RemoteEntry &entry) const;
    /// Returns the names of every entry of the folder, hidden ones too.
    QStringList names() const;

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QStringList mimeTypes() const override;
    QMimeData *mimeData(const QModelIndexList &indexes) const override;
    Qt::DropActions supportedDragActions() const override { return Qt::CopyAction; }

private:
    /// Picks the shown entries from all of them and sorts them.
    void filter();
    /// Sorts the shown entries.
    void sortShown();

    bool m_remote;
    bool m_showHidden = false;
    QString m_folder;
    QList<core::RemoteEntry> m_all;
    QList<core::RemoteEntry> m_shown;
    int m_sortColumn = Name;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
};

/// The list of a Files view: rows of a FileModel, several chosen at once, dragged out, and with
/// local files or remote paths dropped on it from elsewhere. A click on a column's title sorts by
/// it. Names keep a readable width: a narrow list hides the permissions or types, then the dates.
class FileView : public QTreeView
{
    Q_OBJECT

public:
    explicit FileView(QWidget *parent = nullptr);

    /// Makes the rows lower, or as high as usual.
    void setLowRows(bool low);

    /// Leaves the permissions or types out whatever the width.
    void setCompact(bool compact);
    /// Shows the columns that leave the names a readable width.
    void fitColumns();

Q_SIGNALS:
    /// Local files or remote paths were dropped on the view.
    void dropped(const QStringList &localPaths, const QStringList &remotePaths);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    bool m_compact = false;
};

/// Returns a size as the Files views show it, such as "18.0 KB".
QString sizeText(qint64 bytes);

} // namespace app
