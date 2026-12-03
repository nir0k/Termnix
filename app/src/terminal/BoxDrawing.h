#pragma once

#include <QColor>
#include <QRect>

class QPainter;

namespace terminal {

/// Draws a box-drawing or block-element character (U+2500–U+259F) as lines and rectangles that
/// fill its cell exactly, so frames such as Midnight Commander's panels join without gaps
/// whatever the font's line height. Dashed lines are drawn solid, rounded corners square.
///
/// @param painter The painter.
/// @param codepoint The character.
/// @param cell The cell's rectangle.
/// @param color The foreground colour.
/// @return Whether the character was drawn; false for any other character.
bool drawBoxGlyph(QPainter &painter, char32_t codepoint, const QRect &cell, const QColor &color);

} // namespace terminal
