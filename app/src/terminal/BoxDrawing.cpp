#include "terminal/BoxDrawing.h"

#include <QPainter>

#include <algorithm>
#include <array>

namespace terminal {

namespace {

/// The weight of a line from the cell's centre to one of its edges.
enum Weight : quint8 { None = 0, Light = 1, Heavy = 2, Double = 3 };

/// Packs the lines towards the left, right, top and bottom edges.
constexpr quint8 lines(quint8 left, quint8 right, quint8 up, quint8 down)
{
    return static_cast<quint8>((left << 6) | (right << 4) | (up << 2) | down);
}

// clang-format off
/// U+2500–U+257F as their four lines; diagonals (U+2571–U+2573) are drawn apart.
constexpr std::array<quint8, 128> BoxLines{
    lines(1,1,0,0), lines(2,2,0,0), lines(0,0,1,1), lines(0,0,2,2), // ─ ━ │ ┃
    lines(1,1,0,0), lines(2,2,0,0), lines(0,0,1,1), lines(0,0,2,2), // ┄ ┅ ┆ ┇
    lines(1,1,0,0), lines(2,2,0,0), lines(0,0,1,1), lines(0,0,2,2), // ┈ ┉ ┊ ┋
    lines(0,1,0,1), lines(0,2,0,1), lines(0,1,0,2), lines(0,2,0,2), // ┌ ┍ ┎ ┏
    lines(1,0,0,1), lines(2,0,0,1), lines(1,0,0,2), lines(2,0,0,2), // ┐ ┑ ┒ ┓
    lines(0,1,1,0), lines(0,2,1,0), lines(0,1,2,0), lines(0,2,2,0), // └ ┕ ┖ ┗
    lines(1,0,1,0), lines(2,0,1,0), lines(1,0,2,0), lines(2,0,2,0), // ┘ ┙ ┚ ┛
    lines(0,1,1,1), lines(0,2,1,1), lines(0,1,2,1), lines(0,1,1,2), // ├ ┝ ┞ ┟
    lines(0,1,2,2), lines(0,2,2,1), lines(0,2,1,2), lines(0,2,2,2), // ┠ ┡ ┢ ┣
    lines(1,0,1,1), lines(2,0,1,1), lines(1,0,2,1), lines(1,0,1,2), // ┤ ┥ ┦ ┧
    lines(1,0,2,2), lines(2,0,2,1), lines(2,0,1,2), lines(2,0,2,2), // ┨ ┩ ┪ ┫
    lines(1,1,0,1), lines(2,1,0,1), lines(1,2,0,1), lines(2,2,0,1), // ┬ ┭ ┮ ┯
    lines(1,1,0,2), lines(2,1,0,2), lines(1,2,0,2), lines(2,2,0,2), // ┰ ┱ ┲ ┳
    lines(1,1,1,0), lines(2,1,1,0), lines(1,2,1,0), lines(2,2,1,0), // ┴ ┵ ┶ ┷
    lines(1,1,2,0), lines(2,1,2,0), lines(1,2,2,0), lines(2,2,2,0), // ┸ ┹ ┺ ┻
    lines(1,1,1,1), lines(2,1,1,1), lines(1,2,1,1), lines(2,2,1,1), // ┼ ┽ ┾ ┿
    lines(1,1,2,1), lines(1,1,1,2), lines(1,1,2,2), lines(2,1,2,1), // ╀ ╁ ╂ ╃
    lines(1,2,2,1), lines(2,1,1,2), lines(1,2,1,2), lines(2,2,2,1), // ╄ ╅ ╆ ╇
    lines(2,2,1,2), lines(2,1,2,2), lines(1,2,2,2), lines(2,2,2,2), // ╈ ╉ ╊ ╋
    lines(1,1,0,0), lines(2,2,0,0), lines(0,0,1,1), lines(0,0,2,2), // ╌ ╍ ╎ ╏
    lines(3,3,0,0), lines(0,0,3,3), lines(0,3,0,1), lines(0,1,0,3), // ═ ║ ╒ ╓
    lines(0,3,0,3), lines(3,0,0,1), lines(1,0,0,3), lines(3,0,0,3), // ╔ ╕ ╖ ╗
    lines(0,3,1,0), lines(0,1,3,0), lines(0,3,3,0), lines(3,0,1,0), // ╘ ╙ ╚ ╛
    lines(1,0,3,0), lines(3,0,3,0), lines(0,3,1,1), lines(0,1,3,3), // ╜ ╝ ╞ ╟
    lines(0,3,3,3), lines(3,0,1,1), lines(1,0,3,3), lines(3,0,3,3), // ╠ ╡ ╢ ╣
    lines(3,3,0,1), lines(1,1,0,3), lines(3,3,0,3), lines(3,3,1,0), // ╤ ╥ ╦ ╧
    lines(1,1,3,0), lines(3,3,3,0), lines(3,3,1,1), lines(1,1,3,3), // ╨ ╩ ╪ ╫
    lines(3,3,3,3), lines(0,1,0,1), lines(1,0,0,1), lines(1,0,1,0), // ╬ ╭ ╮ ╯
    lines(0,1,1,0), 0, 0, 0,                                        // ╰ ╱ ╲ ╳
    lines(1,0,0,0), lines(0,0,1,0), lines(0,1,0,0), lines(0,0,0,1), // ╴ ╵ ╶ ╷
    lines(2,0,0,0), lines(0,0,2,0), lines(0,2,0,0), lines(0,0,0,2), // ╸ ╹ ╺ ╻
    lines(1,2,0,0), lines(0,0,1,2), lines(2,1,0,0), lines(0,0,2,1), // ╼ ╽ ╾ ╿
};
// clang-format on

/// Draws the four lines of a box-drawing character.
void drawLines(QPainter &p, quint8 packed, const QRectF &r, const QColor &color)
{
    const qreal light = std::max(1.0, std::round(r.height() / 16.0));
    const qreal cx = std::floor(r.center().x());
    const qreal cy = std::floor(r.center().y());
    const qreal gap = light; // between the two strokes of a double line
    const auto weight = [&](int shift) { return static_cast<Weight>((packed >> shift) & 0x3); };
    const Weight left = weight(6);
    const Weight right = weight(4);
    const Weight up = weight(2);
    const Weight down = weight(0);

    // A horizontal segment from x0 to x1; double lines are two strokes around the centre.
    const auto horizontal = [&](qreal x0, qreal x1, Weight w) {
        if (w == Double) {
            p.fillRect(QRectF(x0, cy - gap - light, x1 - x0, light), color);
            p.fillRect(QRectF(x0, cy + gap, x1 - x0, light), color);
        } else if (w != None) {
            const qreal t = w == Heavy ? light * 2 : light;
            p.fillRect(QRectF(x0, cy - std::floor(t / 2), x1 - x0, t), color);
        }
    };
    const auto vertical = [&](qreal y0, qreal y1, Weight w) {
        if (w == Double) {
            p.fillRect(QRectF(cx - gap - light, y0, light, y1 - y0), color);
            p.fillRect(QRectF(cx + gap, y0, light, y1 - y0), color);
        } else if (w != None) {
            const qreal t = w == Heavy ? light * 2 : light;
            p.fillRect(QRectF(cx - std::floor(t / 2), y0, t, y1 - y0), color);
        }
    };
    // Lines reach a little past the centre so that corners and joins close.
    const qreal over = gap + light;
    horizontal(r.left(), cx + over, left);
    horizontal(cx - over, r.right() + 1, right);
    vertical(r.top(), cy + over, up);
    vertical(cy - over, r.bottom() + 1, down);
}

/// Draws a block element (U+2580–U+259F).
void drawBlock(QPainter &p, char32_t cp, const QRectF &r, const QColor &color)
{
    const qreal w = r.width();
    const qreal h = r.height();
    const auto fill = [&](qreal x, qreal y, qreal fw, qreal fh) {
        p.fillRect(QRectF(r.left() + x, r.top() + y, fw, fh), color);
    };
    if (cp == 0x2580) {
        fill(0, 0, w, h / 2);
    } else if (cp >= 0x2581 && cp <= 0x2588) {
        const qreal part = h * static_cast<qreal>(cp - 0x2580) / 8.0;
        fill(0, h - part, w, part);
    } else if (cp >= 0x2589 && cp <= 0x258F) {
        fill(0, 0, w * static_cast<qreal>(0x2590 - cp) / 8.0, h);
    } else if (cp == 0x2590) {
        fill(w / 2, 0, w / 2, h);
    } else if (cp >= 0x2591 && cp <= 0x2593) {
        QColor shade = color;
        shade.setAlphaF(static_cast<float>(cp - 0x2590) * 0.25F);
        p.fillRect(r, shade);
    } else if (cp == 0x2594) {
        fill(0, 0, w, h / 8);
    } else if (cp == 0x2595) {
        fill(w * 7 / 8, 0, w / 8, h);
    } else {
        // Quadrants: upper left, upper right, lower left, lower right.
        static constexpr std::array<quint8, 10> Quadrants{0b0010, 0b0001, 0b1000, 0b1011, 0b1001,
                                                          0b1110, 0b1101, 0b0100, 0b0110, 0b0111};
        const quint8 q = Quadrants.at(cp - 0x2596);
        if (q & 0b1000) {
            fill(0, 0, w / 2, h / 2);
        }
        if (q & 0b0100) {
            fill(w / 2, 0, w / 2, h / 2);
        }
        if (q & 0b0010) {
            fill(0, h / 2, w / 2, h / 2);
        }
        if (q & 0b0001) {
            fill(w / 2, h / 2, w / 2, h / 2);
        }
    }
}

} // namespace

bool drawBoxGlyph(QPainter &painter, char32_t codepoint, const QRect &cell, const QColor &color)
{
    if (codepoint < 0x2500 || codepoint > 0x259F) {
        return false;
    }
    const QRectF r(cell);
    if (codepoint >= 0x2580) {
        drawBlock(painter, codepoint, r, color);
        return true;
    }
    if (codepoint >= 0x2571 && codepoint <= 0x2573) {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(color, std::max(1.0, std::round(r.height() / 16.0))));
        if (codepoint != 0x2572) {
            painter.drawLine(r.bottomLeft(), r.topRight());
        }
        if (codepoint != 0x2571) {
            painter.drawLine(r.topLeft(), r.bottomRight());
        }
        painter.restore();
        return true;
    }
    drawLines(painter, BoxLines.at(codepoint - 0x2500), r, color);
    return true;
}

} // namespace terminal
