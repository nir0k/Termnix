#pragma once

#include "core/Model.h"

#include <QFrame>

class QLabel;
class QLineEdit;
class QListWidget;

namespace core {
class Library;
}

namespace app {

/// The quick connect palette: searches hosts and takes `user@host[:port]` to connect over SSH or
/// Telnet without saving; Ctrl+S saves the address as a host instead. "Open SFTP to…" turns it to
/// choosing an SSH host, or typing an address, whose files open in a Files tab.
class QuickConnect : public QFrame
{
    Q_OBJECT

public:
    /// @param files Whether it opens to choose a host's files rather than to connect.
    QuickConnect(core::Library *library, bool files, QWidget *parent);

    /// Shows the palette near the top of @p window with the search field focused.
    void open(QWidget *window);

    /// Parses `[user@]host[:port]`; no value for text that is not an address, or
    /// whose port is not one from 1 to 65535.
    static std::optional<core::Host> parseAddress(const QString &text, core::Protocol protocol);

Q_SIGNALS:
    void hostChosen(const QString &id);
    /// A connection without a saved host.
    void addressChosen(const core::Host &host);
    /// The address should be saved as a host (Ctrl+S).
    void saveRequested(const core::Host &host);
    void newHostRequested();
    /// The files of a saved host should open.
    void filesHostChosen(const QString &id);
    /// The files of an address should open without saving it.
    void filesAddressChosen(const core::Host &host);

public:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// Parses a typed address as parseAddress() and fills in the username and the keep-alive that
    /// the settings give new hosts.
    static std::optional<core::Host> typedHost(const QString &text, core::Protocol protocol);
    /// Lists the entries for the typed text: hosts connected to last first.
    void fill();
    /// Acts on an entry.
    void activate(int row);
    /// Switches to choosing a host's files.
    void setFilesMode(bool files);

    core::Library *m_library;
    QLineEdit *m_search;
    QListWidget *m_list;
    QLabel *m_hint;
    bool m_files = false;
};

} // namespace app
