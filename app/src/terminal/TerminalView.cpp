#include "terminal/TerminalView.h"

#include <QClipboard>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QScrollBar>
#include <QUrl>

#include <algorithm>
#include <array>
#include <string_view>

namespace terminal {

namespace {

/// How often the cursor blinks, in milliseconds, as in most terminals.
constexpr int BlinkInterval = 530;
/// The margin around the text, in pixels.
constexpr int DefaultPadding = 8;

/// Converts a Qt colour into a libghostty-vt colour.
GhosttyColorRgb rgb(const QColor &c)
{
    return {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()),
            static_cast<uint8_t>(c.blue())};
}

} // namespace

TerminalView::TerminalView(QWidget *parent)
    : QAbstractScrollArea(parent)
{
    ghostty_terminal_new(nullptr, &m_terminal, static_cast<uint16_t>(m_columns),
                         static_cast<uint16_t>(m_rows));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_USERDATA, this);
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_WRITE_PTY,
                         reinterpret_cast<const void *>(&TerminalView::onWritePty));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_BELL,
                         reinterpret_cast<const void *>(&TerminalView::onBell));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_TITLE_CHANGED,
                         reinterpret_cast<const void *>(&TerminalView::onTitleChanged));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_PWD_CHANGED,
                         reinterpret_cast<const void *>(&TerminalView::onDirectoryChanged));

    ghostty_render_state_new(nullptr, &m_render);
    ghostty_render_state_row_iterator_new(nullptr, &m_rowIterator);
    ghostty_render_state_row_cells_new(nullptr, &m_cells);
    ghostty_key_encoder_new(nullptr, &m_keyEncoder);
    ghostty_key_event_new(nullptr, &m_keyEvent);
    ghostty_mouse_encoder_new(nullptr, &m_mouseEncoder);
    ghostty_mouse_event_new(nullptr, &m_mouseEvent);
    ghostty_selection_gesture_new(nullptr, &m_gesture);

    setFrameShape(QFrame::NoFrame);
    // A small margin in the scheme's background keeps text off the pane's edges; the view paints it
    // itself (event()).
    setPadding(DefaultPadding);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_InputMethodEnabled);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    viewport()->setCursor(Qt::IBeamCursor);
    // The pointer turns into a hand over a link without a button held.
    viewport()->setMouseTracking(true);
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);

    m_blinkTimer.setInterval(BlinkInterval);
    connect(&m_blinkTimer, &QTimer::timeout, this, [this] {
        m_blinkOn = !m_blinkOn;
        viewport()->update();
    });

    m_font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    setScheme(defaultScheme());
    updateMetrics();
}

TerminalView::~TerminalView()
{
    ghostty_selection_gesture_free(m_gesture, m_terminal);
    ghostty_mouse_event_free(m_mouseEvent);
    ghostty_mouse_encoder_free(m_mouseEncoder);
    ghostty_key_event_free(m_keyEvent);
    ghostty_key_encoder_free(m_keyEncoder);
    ghostty_render_state_row_cells_free(m_cells);
    ghostty_render_state_row_iterator_free(m_rowIterator);
    ghostty_render_state_free(m_render);
    ghostty_search_free(m_search);
    ghostty_terminal_free(m_terminal);
}

void TerminalView::setScheme(const Scheme &scheme)
{
    m_scheme = scheme;
    const GhosttyColorRgb fg = rgb(scheme.foreground);
    const GhosttyColorRgb bg = rgb(scheme.background);
    const GhosttyColorRgb cursor = rgb(scheme.cursor);
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_COLOR_FOREGROUND, &fg);
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_COLOR_BACKGROUND, &bg);
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_COLOR_CURSOR, &cursor);

    // The scheme gives the sixteen ANSI colours; the rest stay the standard xterm values.
    std::array<GhosttyColorRgb, 256> palette{};
    ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_COLOR_PALETTE_DEFAULT, palette.data());
    for (std::size_t i = 0; i < scheme.ansi.size(); ++i) {
        palette[i] = rgb(scheme.ansi[i]);
    }
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_COLOR_PALETTE, palette.data());
    update();
    viewport()->update();
}

void TerminalView::setTerminalFont(const QFont &font)
{
    m_font = font;
    updateMetrics();
    viewport()->update();
}

void TerminalView::setLineSpacing(int percent)
{
    if (m_lineSpacing != percent) {
        m_lineSpacing = percent;
        updateMetrics();
        viewport()->update();
    }
}

void TerminalView::setPadding(int pixels)
{
    setViewportMargins(pixels, pixels / 2, 0, pixels / 2);
}

void TerminalView::setBackgroundOpacity(int percent)
{
    m_opacity = percent;
    update();
    viewport()->update();
}

QColor TerminalView::backdrop(QColor color) const
{
    if (m_opacity < 100 && window()->testAttribute(Qt::WA_TranslucentBackground)) {
        color.setAlphaF(static_cast<float>(m_opacity) / 100.0F);
    }
    return color;
}

void TerminalView::setCursorBlinking(bool blinking)
{
    m_blinkEnabled = blinking;
    // The terminal's cursor is steady unless told otherwise: the setting becomes its default.
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_DEFAULT_CURSOR_BLINK, &blinking);
    resetCursor();
    restartBlink();
}

void TerminalView::resetCursor()
{
    // DECSCUSR 0, written locally: the cursor takes the default style and blinking. Programs can
    // still change them afterwards.
    constexpr std::string_view Reset = "\x1b[0 q";
    ghostty_terminal_vt_write(m_terminal, reinterpret_cast<const uint8_t *>(Reset.data()),
                              Reset.size());
}

void TerminalView::feed(QByteArrayView bytes)
{
    if (bytes.isEmpty()) {
        return;
    }
    ghostty_terminal_vt_write(m_terminal, reinterpret_cast<const uint8_t *>(bytes.data()),
                              static_cast<size_t>(bytes.size()));
    updateScrollBar();
    viewport()->update();
    if (m_search && !m_searchTimer.isActive()) {
        m_searchTimer.start();
    }
}

QString TerminalView::selectedText() const
{
    GhosttySelection selection{};
    if (ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_SELECTION, &selection) !=
        GHOSTTY_SUCCESS) {
        return {};
    }
    return format(&selection);
}

QString TerminalView::screenText() const
{
    return format(nullptr);
}

QString TerminalView::format(const GhosttySelection *selection) const
{
    GhosttyFormatter formatter = nullptr;
    if (ghostty_formatter_terminal_new(nullptr, &formatter, m_terminal) != GHOSTTY_SUCCESS) {
        return {};
    }
    GhosttyFormatterFormat emit = GHOSTTY_FORMATTER_FORMAT_PLAIN;
    bool trim = true;
    ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_EMIT, &emit);
    ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_TRIM, &trim);
    if (selection) {
        ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_SELECTION, selection);
    }
    uint8_t *buf = nullptr;
    size_t len = 0;
    QString text;
    if (ghostty_formatter_format_alloc(formatter, nullptr, &buf, &len) == GHOSTTY_SUCCESS) {
        text = QString::fromUtf8(reinterpret_cast<const char *>(buf), static_cast<qsizetype>(len));
        ghostty_free(nullptr, buf, len);
    }
    ghostty_formatter_free(formatter);
    return text;
}

void TerminalView::selectAll()
{
    GhosttySelection selection{};
    if (ghostty_terminal_select_all(m_terminal, &selection) == GHOSTTY_SUCCESS) {
        ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_SELECTION, &selection);
        viewport()->update();
    }
}

void TerminalView::copy() const
{
    const QString text = selectedText();
    if (!text.isEmpty()) {
        QGuiApplication::clipboard()->setText(text);
    }
}

void TerminalView::setCursorStyle(GhosttyCursorStyle style)
{
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_DEFAULT_CURSOR_STYLE, &style);
    resetCursor();
    viewport()->update();
}

void TerminalView::setScrollback(int lines)
{
    const auto value = static_cast<size_t>(std::max(0, lines));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_SCROLLBACK_MAX_LINES, &value);
    updateScrollBar();
}

void TerminalView::paste()
{
    pasteText(QGuiApplication::clipboard()->text());
}

void TerminalView::pasteText(const QString &clipboard)
{
    // A carriage return is what Enter sends: it ends a line as well.
    const bool lines = clipboard.contains(u'\n') || clipboard.contains(u'\r');
    if (lines && m_confirmPaste && !m_confirmPaste(clipboard)) {
        return;
    }
    QByteArray text = clipboard.toUtf8();
    if (text.isEmpty()) {
        return;
    }
    const bool bracketed = modeOn(GHOSTTY_MODE_BRACKETED_PASTE);
    // Encoding removes control characters that could end a bracketed paste early; framing adds
    // twelve bytes at most.
    QByteArray out(text.size() + 16, Qt::Uninitialized);
    size_t written = 0;
    if (ghostty_paste_encode(text.data(), static_cast<size_t>(text.size()), bracketed,
                             reinterpret_cast<uint8_t *>(out.data()),
                             static_cast<size_t>(out.size()), &written) != GHOSTTY_SUCCESS) {
        return;
    }
    out.truncate(static_cast<qsizetype>(written));
    scrollToBottom();
    Q_EMIT dataToSend(out);
}

void TerminalView::updateMetrics()
{
    const QFontMetricsF fm(m_font);
    m_setup.cellWidth = std::max(1, qCeil(fm.horizontalAdvance(QLatin1Char('M'))));
    // The space between lines is shared out above and below the text.
    const qreal lineHeight = fm.height() * m_lineSpacing / 100.0;
    m_setup.cellHeight = std::max(1, qCeil(lineHeight));
    m_setup.ascent = qRound(fm.ascent() + ((lineHeight - fm.height()) / 2));
    m_setup.fonts[0] = m_font;
    m_setup.fonts[1] = m_font;
    m_setup.fonts[1].setBold(true);
    m_setup.fonts[2] = m_font;
    m_setup.fonts[2].setItalic(true);
    m_setup.fonts[3] = m_setup.fonts[1];
    m_setup.fonts[3].setItalic(true);
    // Each glyph must advance exactly one cell: the cell is a whole number of pixels while the
    // font's advance is fractional, so runs of text would drift off the grid without this.
    for (QFont &f : m_setup.fonts) {
        f.setKerning(false);
        const qreal advance = QFontMetricsF(f).horizontalAdvance(QLatin1Char('M'));
        f.setLetterSpacing(QFont::AbsoluteSpacing, m_setup.cellWidth - advance);
    }
    verticalScrollBar()->setSingleStep(1);
    updateGridSize();
}

void TerminalView::updateGridSize()
{
    const int columns = std::max(2, viewport()->width() / m_setup.cellWidth);
    const int rows = std::max(1, viewport()->height() / m_setup.cellHeight);
    ghostty_terminal_resize(m_terminal, static_cast<uint16_t>(columns), static_cast<uint16_t>(rows),
                            static_cast<uint32_t>(m_setup.cellWidth),
                            static_cast<uint32_t>(m_setup.cellHeight));
    if (columns != m_columns || rows != m_rows) {
        m_columns = columns;
        m_rows = rows;
        Q_EMIT gridSizeChanged(columns, rows, columns * m_setup.cellWidth,
                               rows * m_setup.cellHeight);
    }
    updateScrollBar();
}

void TerminalView::updateScrollBar()
{
    GhosttyTerminalScrollbar bar{};
    if (ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_SCROLLBAR, &bar) !=
        GHOSTTY_SUCCESS) {
        return;
    }
    m_syncingScrollBar = true;
    QScrollBar *sb = verticalScrollBar();
    sb->setRange(0, static_cast<int>(bar.total > bar.len ? bar.total - bar.len : 0));
    sb->setPageStep(static_cast<int>(bar.len));
    sb->setValue(static_cast<int>(bar.offset));
    m_syncingScrollBar = false;
}

void TerminalView::scrollContentsBy(int /*dx*/, int /*dy*/)
{
    if (m_syncingScrollBar) {
        return;
    }
    GhosttyTerminalScrollViewport scroll{};
    scroll.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_ROW;
    scroll.value.row = static_cast<size_t>(verticalScrollBar()->value());
    ghostty_terminal_scroll_viewport(m_terminal, scroll);
    viewport()->update();
}

void TerminalView::scrollToBottom()
{
    GhosttyTerminalScrollViewport scroll{};
    scroll.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_BOTTOM;
    ghostty_terminal_scroll_viewport(m_terminal, scroll);
    updateScrollBar();
}

void TerminalView::restartBlink()
{
    m_blinkOn = true;
    if (m_blinkEnabled && hasFocus()) {
        m_blinkTimer.start();
    } else {
        m_blinkTimer.stop();
    }
    viewport()->update();
}

void TerminalView::resizeEvent(QResizeEvent *event)
{
    QAbstractScrollArea::resizeEvent(event);
    updateGridSize();
}

bool TerminalView::modeOn(GhosttyMode mode) const
{
    GhosttyTerminalModeConfig config{.mode = mode, .value = false};
    return ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_MODE, &config) ==
               GHOSTTY_SUCCESS &&
           config.value;
}

void TerminalView::onWritePty(GhosttyTerminal /*unused*/, void *userdata, const uint8_t *data,
                              size_t len)
{
    auto *self = static_cast<TerminalView *>(userdata);
    Q_EMIT self->reportToSend(
        QByteArray(reinterpret_cast<const char *>(data), static_cast<qsizetype>(len)));
}

void TerminalView::onBell(GhosttyTerminal /*unused*/, void *userdata)
{
    Q_EMIT static_cast<TerminalView *>(userdata)->bell();
}

void TerminalView::onTitleChanged(GhosttyTerminal terminal, void *userdata)
{
    GhosttyString title{};
    if (ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_TITLE, &title) != GHOSTTY_SUCCESS) {
        return;
    }
    Q_EMIT static_cast<TerminalView *>(userdata)->titleChanged(QString::fromUtf8(
        reinterpret_cast<const char *>(title.ptr), static_cast<qsizetype>(title.len)));
}

void TerminalView::onDirectoryChanged(GhosttyTerminal terminal, void *userdata)
{
    GhosttyString report{};
    if (ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_PWD, &report) != GHOSTTY_SUCCESS) {
        return;
    }
    auto *self = static_cast<TerminalView *>(userdata);
    self->m_directory = directoryFromReport(QString::fromUtf8(
        reinterpret_cast<const char *>(report.ptr), static_cast<qsizetype>(report.len)));
    Q_EMIT self->directoryChanged(self->m_directory);
}

QString TerminalView::directoryFromReport(const QString &report)
{
    if (report.startsWith(u'/')) {
        return report;
    }
    const QUrl url(report);
    const QString path = url.path(QUrl::FullyDecoded);
    return url.scheme() == u"file" && path.startsWith(u'/') ? path : QString();
}

} // namespace terminal
