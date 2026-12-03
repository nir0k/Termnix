#pragma once

#include "terminal/Schemes.h"

#include <QAbstractScrollArea>
#include <QByteArray>
#include <QFont>
#include <QTimer>
#include <QUrl>

#include <functional>
#include <ghostty/vt.h>

namespace terminal {

/// The colours, fonts and metrics the view paints with, derived from the scheme and the font.
struct PaintSetup
{
    std::array<QFont, 4> fonts; ///< Regular, bold, italic, bold italic.
    int cellWidth = 8;
    int cellHeight = 16;
    int ascent = 12;
};

/// What the right button does in a terminal, see TerminalView::setRightButton().
enum class RightButton { Menu, Paste, CopyOrPaste };

/// A terminal: libghostty-vt keeps the screen and parses what the remote side sends, the view
/// draws it, turns keys, mouse and pastes into bytes for the remote side and keeps the grid size
/// in step with the widget.
///
/// The view knows nothing about connections: feed() takes what arrives, dataToSend() carries what
/// must go out, gridSizeChanged() reports a new size for the remote pty.
class TerminalView : public QAbstractScrollArea
{
    Q_OBJECT

public:
    /// Creates an 80 × 24 terminal with the default scheme and the system fixed-width font.
    explicit TerminalView(QWidget *parent = nullptr);
    ~TerminalView() override;

    TerminalView(const TerminalView &) = delete;
    TerminalView &operator=(const TerminalView &) = delete;

    /// Returns the folder the shell last reported (OSC 7, OSC 9 or OSC 1337 CurrentDir) as a
    /// path; empty when it reported none.
    const QString &directory() const { return m_directory; }
    /// Turns what a shell reports as its folder into a path: a `file://host/path` URI is
    /// decoded, a bare path is kept; empty for anything else.
    static QString directoryFromReport(const QString &report);

    /// Sets the colours; the screen is repainted with them, cells with their own colours keep
    /// them.
    void setScheme(const Scheme &scheme);
    /// Returns the colours in use.
    const Scheme &scheme() const { return m_scheme; }

    /// Sets the font; the grid size follows the new cell size.
    void setTerminalFont(const QFont &font);

    /// Sets the height of a line in percent of the font's own; the grid size follows.
    void setLineSpacing(int percent);

    /// Sets the margin around the text in pixels; above and below the text it is half of that.
    void setPadding(int pixels);

    /// Sets how opaque the background is, in percent. It shows only in a window that is
    /// translucent itself (Qt::WA_TranslucentBackground); elsewhere the background stays opaque.
    void setBackgroundOpacity(int percent);

    /// Sets what the right button does where the program does not take it: asks for the menu,
    /// pastes the clipboard, or copies the selection, if there is one, and otherwise pastes. With
    /// Shift it always asks for the menu.
    void setRightButton(RightButton action) { m_rightButton = action; }

    /// Sets whether the cursor blinks while the view has the focus: the terminal's default cursor
    /// blinks, and the cursor takes the default style and blinking at once. Programs can still ask
    /// for a steady cursor; with blinking off, the cursor never blinks.
    void setCursorBlinking(bool blinking);

    /// Writes bytes the remote side sent: text and escape sequences.
    ///
    /// @param bytes The bytes, in any chunks; a sequence split between two calls is handled.
    void feed(QByteArrayView bytes);

    /// Sets the cursor shape programs start with; they can still change it.
    void setCursorStyle(GhosttyCursorStyle style);

    /// Sets how many lines of scrollback are kept.
    void setScrollback(int lines);

    /// Sets whether selected text is copied to the primary selection at once.
    void setCopyOnSelect(bool on) { m_copyOnSelect = on; }

    /// Sets whether the middle button pastes the primary selection.
    void setMiddleClickPaste(bool on) { m_middleClickPaste = on; }

    /// Sets the question asked before pasting text of several lines; without one such text is
    /// pasted at once.
    void setPasteConfirmation(std::function<bool(const QString &)> confirm)
    {
        m_confirmPaste = std::move(confirm);
    }

    /// Writes typed text to the remote side as if pasted, such as from "Type in all panes".
    void sendInput(const QByteArray &bytes) { Q_EMIT dataToSend(bytes); }

    /// Sets the keys the application's shortcuts use besides the Ctrl+Shift combinations, which
    /// the terminal always lets through; every other key goes to the program in the terminal.
    static void setReservedShortcuts(const QList<QKeyCombination> &keys);

    /// Returns the selected text, or an empty string when nothing is selected.
    QString selectedText() const;

    /// Selects the whole screen and the scrollback.
    void selectAll();

    /// Copies the selection to the clipboard; does nothing without a selection.
    void copy() const;

    /// Pastes the clipboard as typed input, framed as a bracketed paste when the program asked
    /// for it.
    void paste();

    /// Returns the number of columns of the grid.
    int columns() const { return m_columns; }

    /// Returns the number of rows of the grid.
    int rows() const { return m_rows; }

    /// Searches the screen and the scrollback for text: ASCII letters in any case, everything
    /// else exactly. The matches in view are highlighted, the selected one more. Empty text stops
    /// the search and its highlights.
    void setSearchText(const QString &text);
    /// Selects the next match, going back into the history, or the previous one, and scrolls
    /// to it; the search wraps around at either end.
    ///
    /// @return Whether there is a match.
    bool searchNext(bool backwards);
    /// Returns how many matches the search found.
    int searchMatches() const;
    /// Returns the selected match as an index from the newest one, or -1 when none is selected.
    int searchSelected() const;

    /// Erases the scrollback, as the program could with `ESC [3J`.
    void clearScrollback();
    /// Resets the terminal to its first state, as `ESC c` would; the screen is cleared.
    void reset();

    /// Sets the keys that copy and paste in the terminal (Ctrl+Shift+C and V by default).
    static void setCopyPasteKeys(QKeyCombination copy, QKeyCombination paste);

    /// Returns the web or mail address under a point of the viewport: the one a program linked
    /// there (OSC 8), or one in the text, also when it wraps to further rows; an empty URL without
    /// one.
    QUrl linkAt(const QPointF &pos) const;

    /// Returns the screen as plain text, the scrollback excluded; used by tests and the spike.
    QString screenText() const;

    /// Answers input methods: where the cursor is and which font is used.
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

Q_SIGNALS:
    /// Bytes the person sends to the remote side: typed keys and pastes.
    void dataToSend(const QByteArray &data);

    /// Bytes for the remote side that only the program in this terminal asked for: the terminal's
    /// answers to queries, focus and mouse reports, and the arrow keys the wheel stands for.
    void reportToSend(const QByteArray &data);

    /// The grid changed size; the remote pty should be resized to match.
    void gridSizeChanged(int columns, int rows, int widthPx, int heightPx);

    /// The program set the window title.
    void titleChanged(const QString &title);

    /// The shell reported its current folder; empty when it cleared it.
    void directoryChanged(const QString &path);

    /// The program rang the bell.
    void bell();

    /// The right button was pressed and the program does not take it: a menu is wanted at
    /// @p globalPos. Shift with the right button always asks for the menu.
    void menuRequested(const QPoint &globalPos);

    /// A link was clicked with Ctrl.
    void linkActivated(const QUrl &url);

    /// The matches of the search changed: their number or the selected one.
    void searchChanged();

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void scrollContentsBy(int dx, int dy) override;

private:
    /// Returns a colour of the background as it is painted: opaque, or as the opacity has it in a
    /// translucent window.
    QColor backdrop(QColor color) const;
    /// Does what the right button is set to do.
    void rightClick(const QMouseEvent &event);
    /// Recomputes the cell size and the fonts from the font.
    void updateMetrics();
    /// Resizes the grid to the viewport and reports a change.
    void updateGridSize();
    /// Brings the scroll bar in line with the scrollback and the viewport.
    void updateScrollBar();
    /// Sends a key event through the key encoder.
    void sendKey(const QKeyEvent &event, GhosttyKeyAction action);
    /// Sends text as typed, such as an input method commit.
    void sendText(const QString &text);
    /// Reports a mouse event to the program; returns false when the program does not track the
    /// mouse or Shift is held, so the event selects text instead.
    bool reportMouse(const QMouseEvent &event, GhosttyMouseAction action);
    /// Feeds a mouse event to the selection gesture and applies the resulting selection.
    void selectionGesture(const QMouseEvent &event, GhosttySelectionGestureEventType type);
    /// Returns the grid reference of the cell under a viewport position.
    bool gridRefAt(const QPointF &pos, GhosttyGridRef &ref) const;
    /// Returns the text of a row of the viewport, one character per cell: a space for a cell
    /// without text and for the second cell of a wide character.
    ///
    /// @param row The row.
    /// @param wraps Set to whether the next row goes on with the same line.
    QString rowText(int row, bool &wraps) const;
    /// Shows a hand over a link while Ctrl is held.
    void updateLinkCursor(const QPointF &pos, Qt::KeyboardModifiers modifiers);
    /// Scrolls the viewport to the bottom, as typing does.
    void scrollToBottom();
    /// Restarts the cursor blink so that the cursor is visible right after typing.
    void restartBlink();
    /// Gives the cursor the default style and blinking now, as a local DECSCUSR 0.
    void resetCursor();
    /// Pastes text, asking first when it has several lines and a question is set.
    void pasteText(const QString &clipboard);
    /// Reads a boolean terminal mode, such as bracketed paste.
    bool modeOn(GhosttyMode mode) const;
    /// Returns the text of the screen or the selection through a formatter.
    QString format(const GhosttySelection *selection) const;

    /// Draws one row of the render state.
    void paintRow(QPainter &painter, int y, const GhosttyRenderStateColors &colors);
    /// Draws the cursor.
    void paintCursor(QPainter &painter, const GhosttyRenderStateColors &colors);
    /// Highlights the matches of the search in view, the selected one more.
    void paintMatches(QPainter &painter);
    /// Brings the search up to date with the screen and announces the change.
    void refreshSearch();

    static void onWritePty(GhosttyTerminal /*unused*/, void *userdata, const uint8_t *data,
                           size_t len);
    static void onBell(GhosttyTerminal /*unused*/, void *userdata);
    static void onTitleChanged(GhosttyTerminal /*terminal*/, void *userdata);
    static void onDirectoryChanged(GhosttyTerminal /*terminal*/, void *userdata);

    GhosttyTerminal m_terminal = nullptr;
    GhosttyRenderState m_render = nullptr;
    GhosttyRenderStateRowIterator m_rowIterator = nullptr;
    GhosttyRenderStateRowCells m_cells = nullptr;
    GhosttyKeyEncoder m_keyEncoder = nullptr;
    GhosttyKeyEvent m_keyEvent = nullptr;
    GhosttyMouseEncoder m_mouseEncoder = nullptr;
    GhosttyMouseEvent m_mouseEvent = nullptr;
    GhosttySelectionGesture m_gesture = nullptr;
    /// The search; made when text is first searched for.
    GhosttySearch m_search = nullptr;
    /// Brings the search up to date shortly after output arrives, not on every chunk.
    QTimer m_searchTimer;

    Scheme m_scheme;
    QFont m_font;
    PaintSetup m_setup;
    QString m_directory;
    int m_lineSpacing = 100;
    int m_opacity = 100;
    RightButton m_rightButton = RightButton::Menu;
    int m_columns = 80;
    int m_rows = 24;
    bool m_blinkEnabled = true;
    bool m_blinkOn = true;
    bool m_syncingScrollBar = false;
    bool m_copyOnSelect = true;
    bool m_middleClickPaste = true;
    /// Whether the pointer is a hand, over a link with Ctrl held.
    bool m_overLink = false;
    /// The part of a wheel notch turned so far.
    int m_wheelRest = 0;
    std::function<bool(const QString &)> m_confirmPaste;
    QTimer m_blinkTimer;
    QString m_preedit;
};

} // namespace terminal
