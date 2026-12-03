#pragma once

#include <QWidget>

class QHBoxLayout;
class QLabel;
class QLineEdit;
class QMenu;
class QToolButton;

namespace app {

class FileModel;
class FileSource;
class FileView;

/// One side of the Files views: the path bar with Up, the folders of the path and Refresh, the list
/// of a folder, and its menu (open, rename, delete, new folder, copy the path) to which the owner
/// adds its transfers. Double-clicking a folder opens it, a file is left to the owner. A click
/// beside the folders of the path bar turns it into a field to type a path in. Backspace goes up,
/// F2 renames and Delete deletes. Errors show above the list; while the source is not ready, so
/// does "Not connected".
class FileBrowser : public QWidget
{
    Q_OBJECT

public:
    /// @param source Where the entries come from; the browser does not own it.
    /// @param compact Whether only names, sizes and dates show, as in the panel beside a
    ///        terminal; otherwise permissions (remote) or types (local) show too.
    FileBrowser(FileSource *source, bool compact, QWidget *parent = nullptr);

    /// Opens a folder; empty for the home folder.
    void navigate(const QString &path);
    /// Lists the folder shown again.
    void refresh();
    /// Returns the folder shown; empty before the first listing.
    const QString &path() const { return m_path; }
    /// Returns the chosen entries' paths.
    QStringList selectedPaths() const;
    /// Returns the names in the folder shown, hidden ones too.
    QStringList names() const;
    /// Shows or hides entries whose names start with a dot.
    void setShowHidden(bool show);
    /// Asks for a name and creates a folder in the folder shown.
    void newFolder();
    /// Turns the path bar into a field to type a path in; Enter opens it, Esc and leaving the field
    /// bring the folders back.
    void editPath();
    /// Returns the path bar's row, for the owner to add buttons at its end.
    QHBoxLayout *pathTools() const { return m_tools; }
    /// Returns the list, as for tests and focus.
    FileView *view() const { return m_view; }

Q_SIGNALS:
    /// A folder was shown.
    void pathChanged(const QString &path);
    /// A file was opened: double-clicked, or chosen with Enter.
    void fileActivated(const QString &path);
    /// Other entries were chosen, or none.
    void selectionChanged();
    /// Local files or remote paths were dropped on the list.
    void dropped(const QStringList &localPaths, const QStringList &remotePaths);
    /// The menu of the chosen entries is about to show: the owner may add actions to it.
    void menuRequested(QMenu *menu, const QStringList &paths);

public:
    /// Takes the keys of the list, and the clicks and keys of the path bar.
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// Takes a key of the list: Backspace, F2 or Delete.
    ///
    /// @return Whether the key was one of them.
    bool listKey(int key);
    /// Builds the folders of the path bar and the field that takes their place, into @p bar.
    QWidget *buildPath(QWidget *bar);
    /// Rebuilds the folders of the path bar.
    void updateCrumbs();
    /// Shows the menu of the entries under the pointer.
    void openMenu(const QPoint &pos);
    /// Opens the entry of a row: a folder is entered.
    void activate(int row);
    /// Asks for a new name of an entry and renames it.
    void renameEntry(const QString &path);
    /// Deletes entries after asking.
    void removeEntries(const QStringList &paths);
    /// Shows an error above the list; empty hides it.
    void showError(const QString &error);
    /// Follows the source becoming ready or not.
    void updateReady();

    FileSource *m_source;
    FileModel *m_model;
    FileView *m_view;
    QToolButton *m_up;
    QWidget *m_crumbs;
    QLineEdit *m_pathEdit;
    QHBoxLayout *m_tools;
    QLabel *m_error;
    QString m_path;
    QString m_wanted;
};

} // namespace app
