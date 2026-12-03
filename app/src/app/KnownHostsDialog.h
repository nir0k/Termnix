#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;
class QVBoxLayout;

namespace core {
class Library;
}

namespace app {

/// The trusted host keys: each key's address and port, the hosts that connect there, its type,
/// fingerprint and date, and Remove; a search narrows the list. The keys of locked protected items
/// are only counted. The dialog follows the library.
class KnownHostsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit KnownHostsDialog(core::Library *library, QWidget *parent = nullptr);

private:
    /// Builds the rows again from the library and the search.
    void rebuild();
    /// Removes a key after asking.
    void remove(const QString &id, const QString &place);

    core::Library *m_library;
    QLineEdit *m_search;
    QVBoxLayout *m_rows = nullptr;
    QLabel *m_locked;
    QWidget *m_content = nullptr;
};

} // namespace app
