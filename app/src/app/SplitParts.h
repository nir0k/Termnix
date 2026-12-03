#pragma once

#include <QFrame>
#include <QLatin1StringView>
#include <QWidget>

#include <functional>

class QDragEnterEvent;
class QDropEvent;
class QLineEdit;
class QListWidget;
class QMimeData;

namespace core {
class Library;
}

namespace app {

class TerminalTab;

/// The layouts of a split tab, by key: `1`, `2v`, `2h`, `4`, `3`, `3b`, `3t`, `3c`.
QStringList layoutKeys();
/// Returns how many panes a layout holds.
int layoutSize(const QString &key);
/// Returns the layout that suits a number of panes: one, two side by side, three with a wide one
/// on the left, four.
QString layoutFor(int panes);

/// Returns the tree of a layout: digits are panes in order, R(…) a row, C(…) a column.
QString layoutTree(const QString &key);
/// Builds nested splitters for a layout tree.
///
/// @param tree The layout tree, see layoutTree().
/// @param places The widgets for the digits in order; missing or null ones leave their place out.
/// @param parent The parent of the new splitters.
/// @return The root: a new splitter, a single place's widget, or null for an empty tree.
QWidget *buildSplitters(const QString &tree, const QList<QWidget *> &places, QWidget *parent);

/// The data of a tab dragged out of the tab bar: its TerminalTab's address, compared only with
/// the tabs an empty pane offers, never followed.
inline constexpr QLatin1StringView SessionMime("application/x-termnix-session");

/// An empty pane of a split. It offers the sessions of the window's other single-session tabs
/// first, to move one in without reconnecting, then the recently connected hosts, to connect to one
/// in it; a search goes over both. A tab dragged from the tab bar and dropped on it moves in too.
class EmptyPane : public QWidget
{
    Q_OBJECT

public:
    /// @param library The library whose hosts it offers.
    /// @param sessions Returns the other tabs whose sessions it offers, most recently used first.
    /// @param parent The split tab.
    EmptyPane(core::Library *library, std::function<QList<TerminalTab *>()> sessions,
              QWidget *parent = nullptr);

Q_SIGNALS:
    /// A host was chosen to connect to in the pane.
    void hostChosen(const QString &hostId);
    /// Another tab's session was chosen to move into the pane; @p source is its TerminalTab.
    void sessionChosen(QWidget *source);
    void closeRequested();

protected:
    void showEvent(QShowEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    /// Lists the other tabs' sessions, then the recent hosts, or those of both that match the
    /// search.
    void fill();
    /// Returns the offered tab a drag carries; null for anything else.
    TerminalTab *draggedTab(const QMimeData *mime) const;

    core::Library *m_library;
    std::function<QList<TerminalTab *>()> m_sessions;
    QLineEdit *m_search;
    QListWidget *m_list;
};

/// The layout menu: the eight layouts as small drawings, the current one marked.
class LayoutMenu : public QFrame
{
    Q_OBJECT

public:
    LayoutMenu(const QString &current, QWidget *parent = nullptr);

Q_SIGNALS:
    void chosen(const QString &key);
};

} // namespace app
