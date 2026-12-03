// Painting of TerminalView: the render state of libghostty-vt drawn with QPainter.

#include "terminal/BoxDrawing.h"
#include "terminal/TerminalView.h"

#include <QPainter>

#include <array>
#include <utility>
#include <vector>

namespace terminal {

namespace {

/// One cell as it is drawn.
struct DrawCell
{
    QString text;
    QColor fg;
    QColor bg;
    bool hasBg = false;
    bool wide = false;
    bool spacer = false;
    bool ascii = true;
    int font = 0;
    int underline = 0;
    bool strike = false;
    bool overline = false;
};

/// Converts a libghostty-vt colour.
QColor color(const GhosttyColorRgb &c)
{
    return {c.r, c.g, c.b};
}

/// Returns whether two cells can be drawn in one run of text.
bool sameRun(const DrawCell &a, const DrawCell &b)
{
    return a.ascii && b.ascii && !a.wide && !b.wide && a.fg == b.fg && a.font == b.font &&
           a.underline == b.underline && a.strike == b.strike && a.overline == b.overline;
}

/// Draws the decorations of a run of cells.
void decorate(QPainter &p, const DrawCell &c, const QRect &r, int ascent)
{
    if (c.underline == 0 && !c.strike && !c.overline) {
        return;
    }
    p.setPen(QPen(c.fg, 1));
    if (c.underline != 0) {
        const int y = std::min(r.bottom(), r.top() + ascent + 2);
        p.drawLine(r.left(), y, r.right(), y);
        if (c.underline == 2) { // double
            p.drawLine(r.left(), y - 2, r.right(), y - 2);
        }
    }
    if (c.strike) {
        const int y = r.top() + r.height() / 2;
        p.drawLine(r.left(), y, r.right(), y);
    }
    if (c.overline) {
        p.drawLine(r.left(), r.top(), r.right(), r.top());
    }
}

} // namespace

void TerminalView::paintEvent(QPaintEvent * /*unused*/)
{
    QPainter painter(viewport());
    ghostty_render_state_update(m_render, m_terminal);

    GhosttyRenderStateColors colors = GHOSTTY_INIT_SIZED(GhosttyRenderStateColors);
    ghostty_render_state_get(m_render, GHOSTTY_RENDER_STATE_DATA_COLORS, &colors);
    // The background replaces what is there: over it, a translucent one would not show through.
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.fillRect(viewport()->rect(), backdrop(color(colors.background)));
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);

    if (ghostty_render_state_get(m_render, GHOSTTY_RENDER_STATE_DATA_ROW_ITERATOR,
                                 static_cast<void *>(&m_rowIterator)) == GHOSTTY_SUCCESS) {
        int y = 0;
        while (ghostty_render_state_row_iterator_next(m_rowIterator)) {
            if (ghostty_render_state_row_get(m_rowIterator, GHOSTTY_RENDER_STATE_ROW_DATA_CELLS,
                                             static_cast<void *>(&m_cells)) == GHOSTTY_SUCCESS) {
                paintRow(painter, y, colors);
            }
            ++y;
        }
    }
    paintMatches(painter);
    paintCursor(painter, colors);
    ghostty_render_state_clean(m_render);
}

void TerminalView::paintRow(QPainter &painter, int y, const GhosttyRenderStateColors &colors)
{
    GhosttyRenderStateRowSelection selection = GHOSTTY_INIT_SIZED(GhosttyRenderStateRowSelection);
    const bool hasSelection =
        ghostty_render_state_row_get(m_rowIterator, GHOSTTY_RENDER_STATE_ROW_DATA_SELECTION,
                                     &selection) == GHOSTTY_SUCCESS;
    const QColor defaultFg = color(colors.foreground);
    const QColor defaultBg = color(colors.background);

    std::vector<DrawCell> cells;
    cells.reserve(static_cast<std::size_t>(m_columns));
    std::array<uint32_t, 16> codepoints{};
    int x = 0;
    while (ghostty_render_state_row_cells_next(m_cells)) {
        DrawCell cell;
        GhosttyCell raw = 0;
        GhosttyCellWide wide = GHOSTTY_CELL_WIDE_NARROW;
        if (ghostty_render_state_row_cells_get(m_cells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_RAW,
                                               &raw) == GHOSTTY_SUCCESS) {
            ghostty_cell_get(raw, GHOSTTY_CELL_DATA_WIDE, &wide);
        }
        cell.wide = wide == GHOSTTY_CELL_WIDE_WIDE;
        cell.spacer =
            wide == GHOSTTY_CELL_WIDE_SPACER_TAIL || wide == GHOSTTY_CELL_WIDE_SPACER_HEAD;

        uint32_t length = 0;
        ghostty_render_state_row_cells_get(
            m_cells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_LEN, &length);
        if (length > 0) {
            GhosttyCodepointBuffer buffer{
                .ptr = codepoints.data(), .cap = codepoints.size(), .len = 0};
            ghostty_render_state_row_cells_get(
                m_cells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_BUF, &buffer);
            const auto n = static_cast<qsizetype>(std::min(buffer.len, buffer.cap));
            cell.text = QString::fromUcs4(reinterpret_cast<const char32_t *>(codepoints.data()), n);
            cell.ascii = n == 1 && codepoints[0] < 0x80;
        }

        GhosttyStyle style{};
        ghostty_style_default(&style);
        bool styled = false;
        ghostty_render_state_row_cells_get(m_cells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_HAS_STYLING,
                                           &styled);
        if (styled) {
            ghostty_render_state_row_cells_get(m_cells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_STYLE,
                                               &style);
        }
        GhosttyColorRgb c{};
        cell.fg = ghostty_render_state_row_cells_get(
                      m_cells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_FG_COLOR, &c) == GHOSTTY_SUCCESS
                      ? color(c)
                      : defaultFg;
        cell.hasBg =
            ghostty_render_state_row_cells_get(
                m_cells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_BG_COLOR, &c) == GHOSTTY_SUCCESS;
        cell.bg = cell.hasBg ? color(c) : defaultBg;

        const bool bold = (style.flags & GHOSTTY_STYLE_FLAG_BOLD) != 0;
        const bool italic = (style.flags & GHOSTTY_STYLE_FLAG_ITALIC) != 0;
        cell.font = (bold ? 1 : 0) + (italic ? 2 : 0);
        cell.underline = GHOSTTY_STYLE_UNDERLINE(style);
        cell.strike = (style.flags & GHOSTTY_STYLE_FLAG_STRIKETHROUGH) != 0;
        cell.overline = (style.flags & GHOSTTY_STYLE_FLAG_OVERLINE) != 0;

        const bool selected = hasSelection && std::cmp_greater_equal(x, selection.start_x) &&
                              std::cmp_less_equal(x, selection.end_x);
        if (((style.flags & GHOSTTY_STYLE_FLAG_INVERSE) != 0) != selected) {
            std::swap(cell.fg, cell.bg);
            cell.hasBg = true;
        }
        if ((style.flags & GHOSTTY_STYLE_FLAG_FAINT) != 0) {
            cell.fg.setAlphaF(0.55F);
        }
        if ((style.flags & GHOSTTY_STYLE_FLAG_INVISIBLE) != 0) {
            cell.text.clear();
        }
        cells.push_back(std::move(cell));
        ++x;
    }

    const int cw = m_setup.cellWidth;
    const int ch = m_setup.cellHeight;
    const int top = y * ch;

    // Backgrounds first, so that wide glyphs are not cut by the next cell's background.
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const DrawCell &cell = cells[i];
        if (cell.hasBg && !cell.spacer) {
            painter.fillRect(static_cast<int>(i) * cw, top, cw * (cell.wide ? 2 : 1), ch, cell.bg);
        }
    }

    std::size_t i = 0;
    while (i < cells.size()) {
        const DrawCell &first = cells[i];
        if (first.spacer || first.text.isEmpty()) {
            ++i;
            continue;
        }
        // A run of plain ASCII cells is drawn with one call; other cells one by one, each in its
        // own box, so that glyphs from fallback fonts cannot shift the grid.
        std::size_t end = i + 1;
        QString run = first.text;
        while (end < cells.size() && !cells[end].text.isEmpty() && sameRun(first, cells[end])) {
            run += cells[end].text;
            ++end;
        }
        const int span = first.wide ? 2 : static_cast<int>(end - i);
        const QRect box(static_cast<int>(i) * cw, top, span * cw, ch);
        painter.setFont(m_setup.fonts[static_cast<std::size_t>(first.font)]);
        painter.setPen(first.fg);
        const char32_t cp = first.text.size() == 1 ? first.text.at(0).unicode() : 0;
        if (first.ascii && !first.wide) {
            painter.drawText(box.left(), top + m_setup.ascent, run);
        } else if (!drawBoxGlyph(painter, cp, box, first.fg)) {
            painter.drawText(box, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextDontClip, first.text);
        }
        decorate(painter, first, box, m_setup.ascent);
        i = end;
    }
}

void TerminalView::paintCursor(QPainter &painter, const GhosttyRenderStateColors &colors)
{
    GhosttyRenderStateCursor cursor = GHOSTTY_INIT_SIZED(GhosttyRenderStateCursor);
    if (ghostty_render_state_get(m_render, GHOSTTY_RENDER_STATE_DATA_CURSOR, &cursor) !=
            GHOSTTY_SUCCESS ||
        !cursor.visible || !cursor.viewport_has_value) {
        return;
    }

    const int cw = m_setup.cellWidth;
    const int ch = m_setup.cellHeight;
    const QRect cell(cursor.viewport_x * cw, cursor.viewport_y * ch, cw, ch);

    // The preedit text of an input method is drawn at the cursor, underlined.
    if (!m_preedit.isEmpty()) {
        const QFontMetrics fm(m_setup.fonts[0]);
        const QRect box(cell.topLeft(), QSize(fm.horizontalAdvance(m_preedit), ch));
        painter.fillRect(box, color(colors.background));
        painter.setFont(m_setup.fonts[0]);
        painter.setPen(color(colors.foreground));
        painter.drawText(box.left(), box.top() + m_setup.ascent, m_preedit);
        painter.drawLine(box.left(), box.bottom(), box.right(), box.bottom());
        return;
    }

    const bool focused = hasFocus();
    if (focused && m_blinkEnabled && cursor.blinking && !m_blinkOn) {
        return;
    }
    const QColor c = colors.cursor_has_value ? color(colors.cursor) : m_scheme.cursor;

    if (!focused || cursor.visual_style == GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW) {
        painter.setPen(QPen(c, 1));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(cell.adjusted(0, 0, -1, -1));
        return;
    }
    switch (cursor.visual_style) {
    case GHOSTTY_CURSOR_STYLE_BAR:
        painter.fillRect(cell.left(), cell.top(), 2, ch, c);
        break;
    case GHOSTTY_CURSOR_STYLE_UNDERLINE:
        painter.fillRect(cell.left(), cell.bottom() - 1, cw, 2, c);
        break;
    default: {
        // A block shows the character under it in the background colour.
        painter.fillRect(cell, c);
        GhosttyGridRef ref{};
        GhosttyPoint point{};
        point.tag = GHOSTTY_POINT_TAG_VIEWPORT;
        point.value.coordinate.x = cursor.viewport_x;
        point.value.coordinate.y = cursor.viewport_y;
        GhosttyCell under = 0;
        uint32_t codepoint = 0;
        if (ghostty_terminal_grid_ref(m_terminal, point, &ref) == GHOSTTY_SUCCESS &&
            ghostty_grid_ref_cell(&ref, &under) == GHOSTTY_SUCCESS &&
            ghostty_cell_get(under, GHOSTTY_CELL_DATA_CODEPOINT, &codepoint) == GHOSTTY_SUCCESS &&
            codepoint > 0x20) {
            const auto cp = static_cast<char32_t>(codepoint);
            painter.setFont(m_setup.fonts[0]);
            painter.setPen(color(colors.background));
            painter.drawText(cell, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextDontClip,
                             QString::fromUcs4(&cp, 1));
        }
        break;
    }
    }
}

} // namespace terminal
