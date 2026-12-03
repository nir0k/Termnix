#pragma once

#include <QByteArray>

#include <ghostty/vt.h>

class QKeyEvent;

namespace terminal {

/// A key event translated for libghostty-vt's key encoder.
struct KeyInput
{
    /// The physical key, independent of the keyboard layout; GHOSTTY_KEY_UNIDENTIFIED when the
    /// key has no terminal meaning of its own (the text is then sent as it is).
    GhosttyKey key = GHOSTTY_KEY_UNIDENTIFIED;
    /// The modifiers held.
    GhosttyMods mods = 0;
    /// The modifiers the layout used to produce the text, such as Shift for an upper-case letter.
    GhosttyMods consumedMods = 0;
    /// The character the key gives on a US layout without modifiers; 0 for keys without one. The
    /// legacy encoding needs it so that Ctrl+C sends ETX whatever layout is active.
    uint32_t unshiftedCodepoint = 0;
    /// The text the key produced, as UTF-8; empty for control combinations and special keys.
    QByteArray utf8;
};

/// Translates a Qt key event. The physical key comes from the native scan code (XKB keycodes on
/// Wayland and X11), so shortcuts keep working with non-Latin layouts such as Russian; events
/// without a scan code fall back to the Qt key.
///
/// @param event The key press or release.
/// @return The translated key.
KeyInput keyInput(const QKeyEvent &event);

} // namespace terminal
