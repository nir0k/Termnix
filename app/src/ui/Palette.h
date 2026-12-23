#pragma once

#include <QColor>
#include <QString>

#include <span>

namespace ui {

/// The palettes of the theme picker, stored by their stable key: Warm, GitHub
/// and GitHub Dimmed, then Monokai (from Jotter).
enum class PaletteId { Warm, GitHub, GitHubDimmed, Monokai };

/// The colour roles of one palette variant.
struct Roles
{
    QColor primary;
    QColor onPrimary;
    QColor primaryContainer;
    QColor onPrimaryContainer;
    QColor tertiary;
    /// The page behind sections; the sidebar and dialogs use it.
    QColor background;
    /// Cards and panes: the note list and the editor.
    QColor surface;
    QColor onSurface;
    /// Secondary text, metadata and idle icons.
    QColor onSurfaceVariant;
    QColor surfaceContainerHighest;
    QColor outline;
    QColor outlineVariant;
    QColor error;
    QColor onError;
    QColor errorContainer;
    QColor onErrorContainer;
    QColor success;
    QColor warning;
    QColor info;
    bool dark = false;
    /// The KDE SyntaxHighlighting theme of code blocks, or empty for the mode's default theme.
    QString syntaxTheme;
};

/// Composites @p color at @p alpha over @p over.
///
/// @param color The colour laid on top.
/// @param alpha Its opacity, from 0 to 1.
/// @param over The opaque colour underneath.
/// @return The resulting opaque colour.
QColor mix(const QColor &color, float alpha, const QColor &over);

/// Returns the colour of the main window's ground, on which its sidebar and content lie as panels:
/// the background darkened enough for the panels, whose headers take the background itself, to
/// stand out from it without lines.
///
/// @param roles The roles of the variant being shown.
QColor windowGround(const Roles &roles);

/// The contrast that text needs on its background, and the one that icons and marks need (WCAG).
inline constexpr double TextContrast = 4.5;
inline constexpr double MarkContrast = 3.0;
/// The contrast of texts in a theme of high contrast (WCAG, enhanced).
inline constexpr double StrongContrast = 7.0;

/// Returns the WCAG contrast ratio of two opaque colours, from 1 (the same) to 21.
double contrast(const QColor &a, const QColor &b);

/// Returns a colour moved towards another one just as far as it needs to stand out from a
/// background.
///
/// @param color The colour; returned as it is when it stands out enough.
/// @param towards The colour it is mixed with, itself readable on @p background.
/// @param background What it is drawn on.
/// @param ratio The contrast wanted.
/// @return The colour, or @p towards when nothing between them is enough.
QColor readable(const QColor &color, const QColor &towards, const QColor &background,
                double ratio = TextContrast);

/// Returns every palette in the theme picker's order.
std::span<const PaletteId> allPalettes();

/// Returns the name of a palette, a proper name shown untranslated.
QString paletteName(PaletteId id);

/// Returns the stable storage key of a palette (`warm`, `github`, `github-dimmed`, `monokai`).
QString paletteKey(PaletteId id);

/// Tells whether a palette has a light variant (GitHub Dimmed and Monokai are dark only).
bool hasLightVariant(PaletteId id);

/// Returns the colour roles of a palette variant.
///
/// @param id The palette.
/// @param dark Whether the dark variant is wanted; a palette without the requested variant
///             returns the one it has.
/// @return The roles of the variant.
Roles roles(PaletteId id, bool dark);

/// Returns roles with another accent colour: the primary colour and what is filled with it, moved
/// as far as they need to be readable on the surface.
///
/// @param roles The roles.
/// @param accent The accent colour; the roles stay as they are for an invalid one.
Roles withAccent(Roles roles, const QColor &accent);

/// Returns roles whose texts, lines and marks stand out more from the surface.
Roles withHighContrast(Roles roles);

/// Returns the fill of a primary button: the primary colour, moved away from its text's colour
/// where the text would not be readable on it.
QColor primaryFill(const Roles &roles);

/// Returns the fill of a primary button under the pointer; its text stays readable.
QColor primaryHoverFill(const Roles &roles);

} // namespace ui
