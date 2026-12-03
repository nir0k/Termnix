#pragma once

#include "ui/TagColor.h"

#include <QIcon>
#include <QString>

namespace ui {

/// The colour role an icon is tinted with in its normal state.
enum class IconTone {
    /// Idle icons: `onSurfaceVariant`.
    Idle,
    /// Active or meaningful icons: `primary`.
    Primary,
    /// Destructive actions: `error`.
    Error,
    /// Icons on a filled primary button: `onPrimary`.
    OnPrimary,
};

/// The surface an icon is drawn on, which decides the roles it takes its colours from.
enum class IconSurface {
    /// The content of the window and dialogs: the theme's roles.
    Content,
    /// The main window's sidebar: the sidebar roles (the palette's dark variant).
    Sidebar,
};

/// Returns a glyph of Termnix's icon manifest, tinted from the current theme.
///
/// The icon re-reads the theme whenever it is painted, so it follows palette and mode changes.
/// Disabled icons use `outline`; selected ones in item views use `onPrimaryContainer`.
///
/// @param name The glyph's name in `resources/icons/manifest.json`, such as `Search`.
/// @param tone The colour role of the normal state.
/// @param surface The surface the icon is drawn on.
/// @return The icon; a null icon for an unknown name, with a warning in debug builds.
QIcon icon(const QString &name, IconTone tone = IconTone::Idle,
           IconSurface surface = IconSurface::Content);

/// Returns a glyph drawn in a colour, as the icon of a coloured note or collection title; the
/// shade follows the current theme like the title's text.
///
/// @param name The glyph's name in the icon manifest.
/// @param color The base value of a tag colour or a custom colour (see colorFromKey()).
/// @param surface The surface the icon is drawn on.
QIcon icon(const QString &name, const QColor &color, IconSurface surface = IconSurface::Content);

} // namespace ui
