// Searching TerminalView: the search of libghostty-vt over the screen and the scrollback, the
// highlights of its matches, and the commands of the session menu that clear the scrollback and
// reset the terminal.

#include "terminal/TerminalView.h"

#include <QPainter>

#include <vector>

namespace terminal {

namespace {

/// How long output may pile up before the search catches up with it.
constexpr int SearchDelayMs = 150;
/// The highlights of the matches: yellow under the text, orange for the selected one; both
/// show on light and dark schemes.
const QColor MatchColor(255, 214, 10, 90);
const QColor SelectedColor(255, 140, 0, 170);

/// Reads a size_t of the search; 0 when it has none.
size_t searchValue(GhosttySearch search, GhosttySearchData data)
{
    size_t value = 0;
    return ghostty_search_get(search, data, &value) == GHOSTTY_SUCCESS ? value : 0;
}

/// Returns whether two grid references point at the same cell.
bool sameCell(const GhosttyGridRef &a, const GhosttyGridRef &b)
{
    return a.node == b.node && a.x == b.x && a.y == b.y;
}

} // namespace

void TerminalView::setSearchText(const QString &text)
{
    if (text.isEmpty()) {
        if (m_search) {
            ghostty_search_set(m_search, GHOSTTY_SEARCH_OPT_NEEDLE, nullptr);
        }
        m_searchTimer.stop();
        viewport()->update();
        Q_EMIT searchChanged();
        return;
    }
    if (!m_search) {
        if (ghostty_search_new(nullptr, &m_search, m_terminal) != GHOSTTY_SUCCESS) {
            qWarning("Creating a terminal search failed");
            m_search = nullptr;
            return;
        }
        m_searchTimer.setSingleShot(true);
        m_searchTimer.setInterval(SearchDelayMs);
        connect(&m_searchTimer, &QTimer::timeout, this, &TerminalView::refreshSearch);
    }
    const QByteArray needle = text.toUtf8();
    const GhosttyString value{.ptr = reinterpret_cast<const uint8_t *>(needle.constData()),
                              .len = static_cast<size_t>(needle.size())};
    ghostty_search_set(m_search, GHOSTTY_SEARCH_OPT_NEEDLE, &value);
    refreshSearch();
}

void TerminalView::refreshSearch()
{
    if (!m_search) {
        return;
    }
    ghostty_search_run(m_search);
    viewport()->update();
    Q_EMIT searchChanged();
}

bool TerminalView::searchNext(bool backwards)
{
    if (!m_search) {
        return false;
    }
    const GhosttyResult result =
        backwards ? ghostty_search_select_prev(m_search) : ghostty_search_select_next(m_search);
    updateScrollBar();
    viewport()->update();
    Q_EMIT searchChanged();
    return result == GHOSTTY_SUCCESS;
}

int TerminalView::searchMatches() const
{
    return m_search ? static_cast<int>(searchValue(m_search, GHOSTTY_SEARCH_DATA_TOTAL_MATCHES))
                    : 0;
}

int TerminalView::searchSelected() const
{
    size_t index = 0;
    return m_search && ghostty_search_get(m_search, GHOSTTY_SEARCH_DATA_SELECTED_INDEX, &index) ==
                           GHOSTTY_SUCCESS
               ? static_cast<int>(index)
               : -1;
}

void TerminalView::paintMatches(QPainter &painter)
{
    if (!m_search) {
        return;
    }
    GhosttySelectionBuffer buffer{.ptr = nullptr, .cap = 0, .len = 0};
    if (ghostty_search_get(m_search, GHOSTTY_SEARCH_DATA_VIEWPORT_MATCHES, &buffer) !=
            GHOSTTY_OUT_OF_SPACE ||
        buffer.len == 0) {
        return;
    }
    std::vector<GhosttySelection> matches(buffer.len);
    buffer.ptr = matches.data();
    buffer.cap = matches.size();
    if (ghostty_search_get(m_search, GHOSTTY_SEARCH_DATA_VIEWPORT_MATCHES, &buffer) !=
        GHOSTTY_SUCCESS) {
        return;
    }
    GhosttySelection selected{};
    const bool hasSelected = ghostty_search_get(m_search, GHOSTTY_SEARCH_DATA_SELECTED_MATCH,
                                                &selected) == GHOSTTY_SUCCESS;
    const int w = m_setup.cellWidth;
    const int h = m_setup.cellHeight;
    for (size_t i = 0; i < buffer.len; ++i) {
        const GhosttySelection &m = matches.at(i);
        GhosttyPointCoordinate start{};
        GhosttyPointCoordinate end{};
        // Matches on pages beside the viewport do not convert; they are not in view.
        if (ghostty_terminal_point_from_grid_ref(m_terminal, &m.start, GHOSTTY_POINT_TAG_VIEWPORT,
                                                 &start) != GHOSTTY_SUCCESS ||
            ghostty_terminal_point_from_grid_ref(m_terminal, &m.end, GHOSTTY_POINT_TAG_VIEWPORT,
                                                 &end) != GHOSTTY_SUCCESS ||
            std::cmp_greater_equal(start.y, m_rows)) {
            continue;
        }
        const QColor colour =
            hasSelected && sameCell(m.start, selected.start) ? SelectedColor : MatchColor;
        // A match that wraps covers the rest of its first row, whole rows, and the start of
        // its last.
        for (uint32_t row = start.y; row <= end.y && std::cmp_less(row, m_rows); ++row) {
            const int from = row == start.y ? start.x : 0;
            const int to = row == end.y ? end.x : m_columns - 1;
            painter.fillRect(from * w, static_cast<int>(row) * h, (to - from + 1) * w, h, colour);
        }
    }
}

void TerminalView::clearScrollback()
{
    feed("\x1b[3J");
    if (m_search) {
        refreshSearch();
    }
}

void TerminalView::reset()
{
    feed("\x1b"
         "c");
    if (m_search) {
        refreshSearch();
    }
}

} // namespace terminal
