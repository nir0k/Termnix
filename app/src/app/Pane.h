#pragma once

#include "app/Settings.h"
#include "core/Connection.h"
#include "core/Model.h"
#include "core/Recoder.h"
#include "terminal/TerminalView.h"
#include "ui/Icons.h"

#include <QTimer>
#include <QWidget>

#include <memory>

class QLabel;
class QLineEdit;
class QPainter;
class QPushButton;
class QFrame;
class QToolButton;

namespace core {
class Library;
class SshConnection;
} // namespace core

namespace app {

/// One session: a terminal view wired to the connection of a host, with a header used inside a
/// split, a bar for messages ("Connecting…", "Touch your security key", a lost connection) and
/// reconnection after a lost connection.
///
/// Typed input is not sent by the pane itself: input() carries it to the tab, which sends it to
/// this pane or, with "Type in all panes", to every pane.
class Pane : public QWidget
{
    Q_OBJECT

public:
    /// The state of the session, as dots and headers show it.
    enum class State { Connecting, Waiting, Connected, Lost, Closed, Failed };

    /// Creates the pane and opens the connection.
    ///
    /// @param host The host; an unsaved host (empty id) is a quick connection.
    /// @param library The library holding the host's credentials and trusted host keys.
    Pane(core::Host host, core::Library *library, QWidget *parent = nullptr);
    ~Pane() override;

    Pane(const Pane &) = delete;
    Pane &operator=(const Pane &) = delete;

    const core::Host &host() const { return m_host; }
    terminal::TerminalView *view() const { return m_view; }
    State state() const { return m_state; }
    /// Returns the session's SSH connection, which also carries its SFTP; null for Telnet and
    /// serial sessions. Reconnecting makes a new one (connectionChanged()).
    core::SshConnection *sshConnection() const;

    /// Shows the header with the host's name and the maximise and close buttons (in a split).
    void setHeaderVisible(bool visible);
    /// Highlights the pane as the active one of a split.
    void setActive(bool active);
    /// Shows the maximise button as restore (true) or maximise.
    void setMaximized(bool maximized);
    /// Applies the terminal settings.
    void applySettings(const TerminalSettings &settings);

    /// Sends bytes to the connection.
    void write(const QByteArray &bytes);
    /// Opens the connection again, with the host as it is saved now.
    void reconnect();
    /// Opens the connection again and asks for the host's password in the terminal, whatever is
    /// saved.
    void enterPassword();
    /// Closes the connection; no reconnection follows.
    void disconnectSession();
    /// Changes the baud rate of a serial session: the open port at once and the reconnections
    /// of this session; the host's saved settings stay as they are.
    void setBaudRate(int rate);
    /// Sends a break on a serial session's line; nothing for other sessions or a closed port.
    void sendBreak();
    /// Returns whether an SSH session sends keep-alives.
    bool keepAlive() const { return m_keepAlive > 0; }
    /// Returns the seconds without data before a keep-alive of the session; 0 while it is off.
    int keepAliveInterval() const { return m_keepAlive; }
    /// Turns the keep-alive of an SSH session on or off until the session is closed: a lost
    /// connection that is opened again keeps the choice, a session closed and opened anew takes
    /// the host's saved setting. Turned on, it uses the host's interval, or DefaultKeepAlive when
    /// the host has it off.
    void setKeepAlive(bool on);

    /// Opens the find bar above the terminal, or gives it the focus.
    void showFind();
    /// Goes to the next match, back into the history, or to the previous one; opens the find
    /// bar when it has no text to find.
    void findNext(bool backwards);
    /// Closes the find bar; the highlights go and the terminal takes the focus.
    void closeFind();
    /// Erases the terminal's scrollback.
    void clearScrollback();
    /// Resets the terminal, as when a program left it in a strange state.
    void resetTerminal();

Q_SIGNALS:
    /// Typed input of this pane, for the tab to send.
    void input(const QByteArray &bytes);
    void stateChanged();
    /// A new connection replaced the old one, as when reconnecting.
    void connectionChanged();
    /// The pane's terminal got the focus.
    void focused();
    void closeRequested();
    void maximizeRequested();
    /// The program rang the bell.
    void bellRang();
    /// The person asked to unlock the protected item (a host or a collection) that keeps a jump
    /// host locked; the pane connects by itself once it is unlocked.
    void unlockRequested(const QString &itemId);
    /// The person asked to edit the saved host, whose connection failed.
    void editRequested(const QString &hostId);

public:
    bool eventFilter(QObject *watched, QEvent *event) override;

protected:
    void changeEvent(QEvent *event) override;

private:
    /// Shows the texts of the pane's buttons in the language now in use.
    void retranslate();
    /// Makes and opens the connection.
    void open();
    /// Opens the connection again.
    ///
    /// @param askPassword Whether the host's password is asked for, whatever is saved.
    void connectAgain(bool askPassword);
    /// Takes the host as it is saved now, for a session that starts anew.
    void refreshHost();
    /// Returns the credentials the host signs in with: its identity's or its own.
    core::Credentials credentials() const;
    /// Builds the bar for messages, hidden.
    void buildBar();
    /// Follows the connection's state.
    void onState(core::Connection::State state, const QString &message);
    /// Shows a message bar, with an action when @p action is not empty.
    void showBar(const QString &text, const QString &kind = QStringLiteral("info"),
                 const QString &action = {});
    /// Answers a connection's prompt: a host key in a dialog, noted in the terminal once trusted;
    /// a password, passphrase, PIN or a server's question in the terminal, answered when Enter is
    /// pressed there.
    void answer(const core::Prompt &prompt, core::PromptReply reply);
    /// Takes what is typed in the terminal: the answer to a sign-in question while one waits,
    /// otherwise input for the session (input()).
    void onTyped(const QByteArray &bytes);
    /// Gives the terminal the colours of the host or its collections, or those of the settings.
    void applyScheme();
    /// Asks whether to paste text of several lines.
    bool confirmPaste(const QString &text);
    /// Ends the sign-in question waiting in the terminal and gives its answer; no value cancels.
    /// Nothing happens when none waits.
    void endPrompt(std::optional<QString> answer);
    /// Updates the header's dot.
    void updateHeader();
    /// Builds the find bar, hidden.
    QFrame *buildFindBar();
    /// Shows how many matches there are and which one is selected.
    void updateFindCount();

    core::Host m_host;
    core::Library *m_library;
    std::unique_ptr<core::Connection> m_connection;
    terminal::TerminalView *m_view;
    QWidget *m_header;
    QLabel *m_dot;
    QToolButton *m_maximize;
    QFrame *m_bar;
    QLabel *m_barText;
    QPushButton *m_barAction;
    /// Offered in the bar after a refused sign-in: asking for the password, and the host's editor.
    QPushButton *m_barPassword;
    QPushButton *m_barEdit;
    QLabel *m_name;
    QLabel *m_address;
    QFrame *m_findBar = nullptr;
    QLineEdit *m_findText = nullptr;
    QLabel *m_findCount = nullptr;
    State m_state = State::Connecting;
    /// The scheme of the settings, and the one the host or its collections have.
    QString m_scheme;
    QString m_hostScheme;
    /// Converts the session's text between the host's encoding and the terminal's UTF-8.
    core::Recoder m_recoder{QString()};
    /// The locked protected item that keeps a jump host from being used; empty when none.
    QString m_lockedItem;
    bool m_wasConnected = false;
    /// Whether the pane fills its tab (TerminalTab maximises it); shown by the maximise button.
    bool m_maximized = false;
    bool m_closing = false;
    int m_attempts = 0;
    /// Whether the session asks for the host's password, whatever is saved.
    bool m_askPassword = false;
    /// The session's keep-alive interval in seconds; 0 while it is off.
    int m_keepAlive = 0;
    /// A sign-in question asked in the terminal, waiting for Enter.
    struct TerminalPrompt
    {
        /// Whether typed characters show, as for a username; secrets do not.
        bool echo = false;
        QString typed;
        core::PromptReply reply;
    };
    std::optional<TerminalPrompt> m_prompt;
    QTimer m_retry;
};

/// Returns the colour of a state's mark, which stands out on the tab strip, the panels and the
/// selected row of a surface.
QColor stateColor(Pane::State state, ui::IconSurface surface = ui::IconSurface::Content);
/// Draws the mark of a state into @p rect. Its shape differs as well as its colour: a disc while
/// connected, a ring while connecting or waiting, a triangle for a lost connection, a cross for a
/// failed one and a dash for a closed one.
void drawState(QPainter &painter, const QRectF &rect, Pane::State state,
               ui::IconSurface surface = ui::IconSurface::Content);
/// Returns a round dot of a colour, @p size pixels wide, as a pixmap.
QPixmap dotPixmap(const QColor &color, int size);

} // namespace app
