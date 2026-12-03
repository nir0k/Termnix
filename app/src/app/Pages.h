#pragma once

#include <QWidget>

class QFrame;
class QHBoxLayout;
class QLabel;
class QPushButton;

namespace core {
class Library;
}
namespace ui {
class SegmentedControl;
}

namespace app {

class Protector;
class UnlockPage;

/// The page of a host or a collection that has no session open: its icon on a tinted tile and its
/// name, the address and the collection or the number of hosts, the description, a large Connect
/// button and Edit.
class LaunchPage : public QWidget
{
    Q_OBJECT

public:
    /// @param library The library.
    /// @param protector Unlocks protected items: a locked one shows its unlock form instead.
    /// @param parent The parent widget.
    LaunchPage(core::Library *library, Protector *protector, QWidget *parent = nullptr);

    /// Shows a host.
    void showHost(const QString &id);
    /// Shows a collection with the choice of how "Connect to all" opens its hosts.
    void showCollection(const QString &id, bool split);

    QString hostId() const { return m_hostId; }
    QString collectionId() const { return m_collectionId; }

    /// Shows the record again, after it changed in the library.
    void refresh();

Q_SIGNALS:
    void connectRequested();
    void editRequested();
    /// Files over SFTP of the host shown.
    void filesRequested();
    /// The collection's "Open in" choice changed: one split tab (true) or separate tabs.
    void splitChosen(bool split);

private:
    core::Library *m_library;
    QWidget *m_main;
    UnlockPage *m_unlock;
    QString m_hostId;
    QString m_collectionId;
    bool m_split = false;
    QLabel *m_glyph;
    QLabel *m_title;
    /// The address of a host, in a fixed-width font, or the number of a collection's hosts.
    QLabel *m_address;
    /// The pill of a host's collection: its glyph and path in its colour.
    QFrame *m_collection;
    QLabel *m_collectionGlyph;
    QLabel *m_collectionPath;
    QLabel *m_description;
    QPushButton *m_connect;
    QPushButton *m_edit;
    QPushButton *m_files;
    QWidget *m_openIn;
    ui::SegmentedControl *m_openInChoice;
    QLabel *m_hint;
};

/// The main area without tabs: the welcome of an empty library, or how to start.
class StartPage : public QWidget
{
    Q_OBJECT

public:
    explicit StartPage(QWidget *parent = nullptr);

    /// Shows the welcome of an empty library (true) or the page without tabs.
    void setEmptyLibrary(bool empty);

Q_SIGNALS:
    void quickConnectRequested();
    void newHostRequested();
    /// The person wants to import a Termnix export into the empty library.
    void importRequested();

private:
    QLabel *m_title;
    QLabel *m_text;
    QPushButton *m_quick;
    QLabel *m_quickGlyph;
    QPushButton *m_newHost;
    QPushButton *m_import;
    QHBoxLayout *m_buttons;
};

} // namespace app
