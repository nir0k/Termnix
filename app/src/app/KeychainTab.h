#pragma once

#include "core/Model.h"

#include <QList>
#include <QWidget>

#include <functional>

class QLabel;
class QListWidget;
class QLineEdit;
class QMenu;
class QScrollArea;
class QToolButton;

namespace core {
class Library;
}
namespace ui {
class SegmentedControl;
}

namespace app {

class IdentityEditor;

/// The keychain, opened as a tab: the identities or the keys in a list with search, and the page of
/// the chosen one. An identity's page shows its credentials and the hosts that use it and edits it
/// in place; a key's page shows its type, fingerprint and users and hands out its public key. New
/// keys are generated, imported from text or a file, or read from a security key.
class KeychainTab : public QWidget
{
    Q_OBJECT

public:
    /// What the list shows.
    enum class Kind { Identities, Keys };

    explicit KeychainTab(core::Library *library, QWidget *parent = nullptr);

    /// Shows the identities or the keys with a record chosen.
    ///
    /// @param kind The list to show.
    /// @param id The record to choose; empty or unknown chooses the first one.
    void showRecord(Kind kind, const QString &id);
    /// Returns whether an identity is being edited and its fields were changed.
    bool hasUnsavedChanges() const;

Q_SIGNALS:
    /// The person asked to see a host that uses an identity or a key.
    void hostRequested(const QString &id);
    /// A short message for the person, such as that a password was copied or an action failed.
    void notified(const QString &message);

private:
    /// Asks whether to leave an identity with unsaved changes; after a yes it is no longer edited.
    ///
    /// @return Whether something else may be shown.
    bool leaveEditor();
    /// Follows the row chosen in the list.
    void followRow();
    /// Fills the list from the library and the search, keeping the chosen record, then shows its
    /// page unless an identity is being edited.
    void rebuild();
    /// Shows the page of the chosen record, or an empty state.
    void showDetail();
    /// Puts a page into the detail area; the page shown before is deleted later, as the click
    /// that replaces it may come from one of its buttons.
    void setDetail(QWidget *page);
    /// Builds the page of an identity.
    QWidget *identityPage(const core::Identity &identity);
    /// Builds the page of a key.
    QWidget *keyPage(const core::Key &key);
    /// Builds the head of a page: the glyph, the title, one action and a menu with Delete.
    QWidget *pageHead(const QString &glyph, const QString &title, const QString &actionText,
                      const std::function<void()> &action, const std::function<void()> &remove,
                      QWidget *parent);
    /// Builds the section listing the hosts that use a record, each opening the host.
    QWidget *usersSection(const QList<core::Host> &hosts, const QString &hint, QWidget *parent);
    /// Opens the editor of an identity on the page; an identity without id is a new one.
    void editIdentity(const core::Identity &identity);
    /// Asks and deletes an identity.
    void removeIdentity(const QString &id);
    /// Asks and deletes a key.
    void removeKey(const QString &id);
    /// Asks for a new name of a key and saves it.
    void renameKey(const QString &id);
    /// Copies a key's public key line to the clipboard.
    void copyPublicKey(const core::Key &key);
    /// Saves a key's public key line as a file the person chooses.
    void savePublicKey(const core::Key &key);
    /// Copies a password to the clipboard and clears it after 30 seconds.
    void copySecret(const QString &secret);
    /// Runs a dialog that adds keys and shows the first key it added.
    void addKeys(int how);
    /// Shows the button that adds a record of the shown kind: a new identity, or a menu of the
    /// ways to add a key.
    void updateAddButton();

    core::Library *m_library;
    Kind m_kind = Kind::Identities;
    QString m_selected;
    ui::SegmentedControl *m_kindChoice;
    QLineEdit *m_search;
    QListWidget *m_list;
    QToolButton *m_add;
    QMenu *m_keyMenu;
    QScrollArea *m_detail;
    IdentityEditor *m_editor = nullptr;
    bool m_rebuilding = false;
};

} // namespace app
