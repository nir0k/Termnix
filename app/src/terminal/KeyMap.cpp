#include "terminal/KeyMap.h"

#include <QKeyEvent>

#include <algorithm>
#include <array>

namespace terminal {

namespace {

/// A physical key: its Linux evdev code, the libghostty-vt key and the US layout character.
struct PhysicalKey
{
    quint32 evdev;
    GhosttyKey key;
    char32_t unshifted;
};

// clang-format off
/// The keys of a standard keyboard by evdev code (linux/input-event-codes.h).
constexpr std::array PhysicalKeys{
    PhysicalKey{1, GHOSTTY_KEY_ESCAPE, 0},
    PhysicalKey{2, GHOSTTY_KEY_DIGIT_1, U'1'}, PhysicalKey{3, GHOSTTY_KEY_DIGIT_2, U'2'},
    PhysicalKey{4, GHOSTTY_KEY_DIGIT_3, U'3'}, PhysicalKey{5, GHOSTTY_KEY_DIGIT_4, U'4'},
    PhysicalKey{6, GHOSTTY_KEY_DIGIT_5, U'5'}, PhysicalKey{7, GHOSTTY_KEY_DIGIT_6, U'6'},
    PhysicalKey{8, GHOSTTY_KEY_DIGIT_7, U'7'}, PhysicalKey{9, GHOSTTY_KEY_DIGIT_8, U'8'},
    PhysicalKey{10, GHOSTTY_KEY_DIGIT_9, U'9'}, PhysicalKey{11, GHOSTTY_KEY_DIGIT_0, U'0'},
    PhysicalKey{12, GHOSTTY_KEY_MINUS, U'-'}, PhysicalKey{13, GHOSTTY_KEY_EQUAL, U'='},
    PhysicalKey{14, GHOSTTY_KEY_BACKSPACE, 0}, PhysicalKey{15, GHOSTTY_KEY_TAB, 0},
    PhysicalKey{16, GHOSTTY_KEY_Q, U'q'}, PhysicalKey{17, GHOSTTY_KEY_W, U'w'},
    PhysicalKey{18, GHOSTTY_KEY_E, U'e'}, PhysicalKey{19, GHOSTTY_KEY_R, U'r'},
    PhysicalKey{20, GHOSTTY_KEY_T, U't'}, PhysicalKey{21, GHOSTTY_KEY_Y, U'y'},
    PhysicalKey{22, GHOSTTY_KEY_U, U'u'}, PhysicalKey{23, GHOSTTY_KEY_I, U'i'},
    PhysicalKey{24, GHOSTTY_KEY_O, U'o'}, PhysicalKey{25, GHOSTTY_KEY_P, U'p'},
    PhysicalKey{26, GHOSTTY_KEY_BRACKET_LEFT, U'['}, PhysicalKey{27, GHOSTTY_KEY_BRACKET_RIGHT, U']'},
    PhysicalKey{28, GHOSTTY_KEY_ENTER, 0}, PhysicalKey{29, GHOSTTY_KEY_CONTROL_LEFT, 0},
    PhysicalKey{30, GHOSTTY_KEY_A, U'a'}, PhysicalKey{31, GHOSTTY_KEY_S, U's'},
    PhysicalKey{32, GHOSTTY_KEY_D, U'd'}, PhysicalKey{33, GHOSTTY_KEY_F, U'f'},
    PhysicalKey{34, GHOSTTY_KEY_G, U'g'}, PhysicalKey{35, GHOSTTY_KEY_H, U'h'},
    PhysicalKey{36, GHOSTTY_KEY_J, U'j'}, PhysicalKey{37, GHOSTTY_KEY_K, U'k'},
    PhysicalKey{38, GHOSTTY_KEY_L, U'l'}, PhysicalKey{39, GHOSTTY_KEY_SEMICOLON, U';'},
    PhysicalKey{40, GHOSTTY_KEY_QUOTE, U'\''}, PhysicalKey{41, GHOSTTY_KEY_BACKQUOTE, U'`'},
    PhysicalKey{42, GHOSTTY_KEY_SHIFT_LEFT, 0}, PhysicalKey{43, GHOSTTY_KEY_BACKSLASH, U'\\'},
    PhysicalKey{44, GHOSTTY_KEY_Z, U'z'}, PhysicalKey{45, GHOSTTY_KEY_X, U'x'},
    PhysicalKey{46, GHOSTTY_KEY_C, U'c'}, PhysicalKey{47, GHOSTTY_KEY_V, U'v'},
    PhysicalKey{48, GHOSTTY_KEY_B, U'b'}, PhysicalKey{49, GHOSTTY_KEY_N, U'n'},
    PhysicalKey{50, GHOSTTY_KEY_M, U'm'}, PhysicalKey{51, GHOSTTY_KEY_COMMA, U','},
    PhysicalKey{52, GHOSTTY_KEY_PERIOD, U'.'}, PhysicalKey{53, GHOSTTY_KEY_SLASH, U'/'},
    PhysicalKey{54, GHOSTTY_KEY_SHIFT_RIGHT, 0}, PhysicalKey{55, GHOSTTY_KEY_NUMPAD_MULTIPLY, U'*'},
    PhysicalKey{56, GHOSTTY_KEY_ALT_LEFT, 0}, PhysicalKey{57, GHOSTTY_KEY_SPACE, U' '},
    PhysicalKey{58, GHOSTTY_KEY_CAPS_LOCK, 0},
    PhysicalKey{59, GHOSTTY_KEY_F1, 0}, PhysicalKey{60, GHOSTTY_KEY_F2, 0},
    PhysicalKey{61, GHOSTTY_KEY_F3, 0}, PhysicalKey{62, GHOSTTY_KEY_F4, 0},
    PhysicalKey{63, GHOSTTY_KEY_F5, 0}, PhysicalKey{64, GHOSTTY_KEY_F6, 0},
    PhysicalKey{65, GHOSTTY_KEY_F7, 0}, PhysicalKey{66, GHOSTTY_KEY_F8, 0},
    PhysicalKey{67, GHOSTTY_KEY_F9, 0}, PhysicalKey{68, GHOSTTY_KEY_F10, 0},
    PhysicalKey{69, GHOSTTY_KEY_NUM_LOCK, 0},
    PhysicalKey{71, GHOSTTY_KEY_NUMPAD_7, U'7'}, PhysicalKey{72, GHOSTTY_KEY_NUMPAD_8, U'8'},
    PhysicalKey{73, GHOSTTY_KEY_NUMPAD_9, U'9'}, PhysicalKey{74, GHOSTTY_KEY_NUMPAD_SUBTRACT, U'-'},
    PhysicalKey{75, GHOSTTY_KEY_NUMPAD_4, U'4'}, PhysicalKey{76, GHOSTTY_KEY_NUMPAD_5, U'5'},
    PhysicalKey{77, GHOSTTY_KEY_NUMPAD_6, U'6'}, PhysicalKey{78, GHOSTTY_KEY_NUMPAD_ADD, U'+'},
    PhysicalKey{79, GHOSTTY_KEY_NUMPAD_1, U'1'}, PhysicalKey{80, GHOSTTY_KEY_NUMPAD_2, U'2'},
    PhysicalKey{81, GHOSTTY_KEY_NUMPAD_3, U'3'}, PhysicalKey{82, GHOSTTY_KEY_NUMPAD_0, U'0'},
    PhysicalKey{83, GHOSTTY_KEY_NUMPAD_DECIMAL, U'.'}, PhysicalKey{86, GHOSTTY_KEY_INTL_BACKSLASH, U'\\'},
    PhysicalKey{87, GHOSTTY_KEY_F11, 0}, PhysicalKey{88, GHOSTTY_KEY_F12, 0},
    PhysicalKey{96, GHOSTTY_KEY_NUMPAD_ENTER, 0}, PhysicalKey{97, GHOSTTY_KEY_CONTROL_RIGHT, 0},
    PhysicalKey{98, GHOSTTY_KEY_NUMPAD_DIVIDE, U'/'}, PhysicalKey{100, GHOSTTY_KEY_ALT_RIGHT, 0},
    PhysicalKey{102, GHOSTTY_KEY_HOME, 0}, PhysicalKey{103, GHOSTTY_KEY_ARROW_UP, 0},
    PhysicalKey{104, GHOSTTY_KEY_PAGE_UP, 0}, PhysicalKey{105, GHOSTTY_KEY_ARROW_LEFT, 0},
    PhysicalKey{106, GHOSTTY_KEY_ARROW_RIGHT, 0}, PhysicalKey{107, GHOSTTY_KEY_END, 0},
    PhysicalKey{108, GHOSTTY_KEY_ARROW_DOWN, 0}, PhysicalKey{109, GHOSTTY_KEY_PAGE_DOWN, 0},
    PhysicalKey{110, GHOSTTY_KEY_INSERT, 0}, PhysicalKey{111, GHOSTTY_KEY_DELETE, 0},
    PhysicalKey{117, GHOSTTY_KEY_NUMPAD_EQUAL, U'='}, PhysicalKey{125, GHOSTTY_KEY_META_LEFT, 0},
    PhysicalKey{126, GHOSTTY_KEY_META_RIGHT, 0}, PhysicalKey{127, GHOSTTY_KEY_CONTEXT_MENU, 0},
};

/// Keys without a scan code (tests, synthetic events), by Qt key.
struct QtKey
{
    int qt;
    GhosttyKey key;
};

constexpr std::array QtKeys{
    QtKey{Qt::Key_Escape, GHOSTTY_KEY_ESCAPE}, QtKey{Qt::Key_Tab, GHOSTTY_KEY_TAB},
    QtKey{Qt::Key_Backtab, GHOSTTY_KEY_TAB}, QtKey{Qt::Key_Backspace, GHOSTTY_KEY_BACKSPACE},
    QtKey{Qt::Key_Return, GHOSTTY_KEY_ENTER}, QtKey{Qt::Key_Enter, GHOSTTY_KEY_NUMPAD_ENTER},
    QtKey{Qt::Key_Insert, GHOSTTY_KEY_INSERT}, QtKey{Qt::Key_Delete, GHOSTTY_KEY_DELETE},
    QtKey{Qt::Key_Home, GHOSTTY_KEY_HOME}, QtKey{Qt::Key_End, GHOSTTY_KEY_END},
    QtKey{Qt::Key_Left, GHOSTTY_KEY_ARROW_LEFT}, QtKey{Qt::Key_Up, GHOSTTY_KEY_ARROW_UP},
    QtKey{Qt::Key_Right, GHOSTTY_KEY_ARROW_RIGHT}, QtKey{Qt::Key_Down, GHOSTTY_KEY_ARROW_DOWN},
    QtKey{Qt::Key_PageUp, GHOSTTY_KEY_PAGE_UP}, QtKey{Qt::Key_PageDown, GHOSTTY_KEY_PAGE_DOWN},
    QtKey{Qt::Key_Space, GHOSTTY_KEY_SPACE},
    QtKey{Qt::Key_F1, GHOSTTY_KEY_F1}, QtKey{Qt::Key_F2, GHOSTTY_KEY_F2},
    QtKey{Qt::Key_F3, GHOSTTY_KEY_F3}, QtKey{Qt::Key_F4, GHOSTTY_KEY_F4},
    QtKey{Qt::Key_F5, GHOSTTY_KEY_F5}, QtKey{Qt::Key_F6, GHOSTTY_KEY_F6},
    QtKey{Qt::Key_F7, GHOSTTY_KEY_F7}, QtKey{Qt::Key_F8, GHOSTTY_KEY_F8},
    QtKey{Qt::Key_F9, GHOSTTY_KEY_F9}, QtKey{Qt::Key_F10, GHOSTTY_KEY_F10},
    QtKey{Qt::Key_F11, GHOSTTY_KEY_F11}, QtKey{Qt::Key_F12, GHOSTTY_KEY_F12},
};
// clang-format on

/// The XKB keycode of an evdev code: XKB keycodes are evdev codes shifted by eight.
constexpr quint32 XkbOffset = 8;

/// Finds a key by the event's scan code, then by its Qt key; letters and digits of the Qt key
/// map to their keys too.
PhysicalKey physicalKey(const QKeyEvent &event)
{
    const quint32 scan = event.nativeScanCode();
    if (scan > XkbOffset) {
        for (const PhysicalKey &k : PhysicalKeys) {
            if (k.evdev == scan - XkbOffset) {
                return k;
            }
        }
    }
    const int qt = event.key();
    for (const QtKey &k : QtKeys) {
        if (k.qt == qt) {
            return {0, k.key, qt == Qt::Key_Space ? U' ' : U'\0'};
        }
    }
    if (qt >= Qt::Key_A && qt <= Qt::Key_Z) {
        const auto offset = static_cast<char32_t>(qt - Qt::Key_A);
        return {0, static_cast<GhosttyKey>(GHOSTTY_KEY_A + static_cast<int>(offset)),
                U'a' + offset};
    }
    if (qt >= Qt::Key_0 && qt <= Qt::Key_9) {
        const auto offset = static_cast<char32_t>(qt - Qt::Key_0);
        const auto key =
            qt == Qt::Key_0
                ? GHOSTTY_KEY_DIGIT_0
                : static_cast<GhosttyKey>(GHOSTTY_KEY_DIGIT_1 + static_cast<int>(offset) - 1);
        return {0, key, U'0' + offset};
    }
    return {0, GHOSTTY_KEY_UNIDENTIFIED, 0};
}

/// Returns whether text is something to type rather than a control character.
bool printable(const QString &text)
{
    return !text.isEmpty() && std::ranges::all_of(text, [](QChar c) {
        return c.unicode() >= 0x20 && c.unicode() != 0x7f;
    });
}

} // namespace

KeyInput keyInput(const QKeyEvent &event)
{
    KeyInput input;
    const PhysicalKey physical = physicalKey(event);
    input.key = physical.key;
    input.unshiftedCodepoint = physical.unshifted;

    const Qt::KeyboardModifiers m = event.modifiers();
    if (m & Qt::ShiftModifier) {
        input.mods |= GHOSTTY_MODS_SHIFT;
    }
    if (m & Qt::ControlModifier) {
        input.mods |= GHOSTTY_MODS_CTRL;
    }
    if (m & Qt::AltModifier) {
        input.mods |= GHOSTTY_MODS_ALT;
    }
    if (m & Qt::MetaModifier) {
        input.mods |= GHOSTTY_MODS_SUPER;
    }

    // Ctrl and Alt combinations are encoded from the key; only plain typing carries text.
    const QString text = event.text();
    if (printable(text) && !(m & (Qt::ControlModifier | Qt::AltModifier))) {
        input.utf8 = text.toUtf8();
        if (m & Qt::ShiftModifier) {
            input.consumedMods |= GHOSTTY_MODS_SHIFT;
        }
    }
    return input;
}

} // namespace terminal
