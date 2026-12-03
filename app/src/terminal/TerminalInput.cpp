// Input of TerminalView: keys, input methods, focus, mouse and wheel turned into bytes for the
// remote side, and text selection.

#include "terminal/KeyMap.h"
#include "terminal/TerminalView.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QScrollBar>

#include <algorithm>
#include <array>

namespace terminal {

namespace {

/// The keys of application shortcuts that are not Ctrl+Shift combinations.
QList<QKeyCombination> &reservedShortcuts()
{
    static QList<QKeyCombination> keys;
    return keys;
}

/// The keys that copy and paste in the terminal.
std::pair<QKeyCombination, QKeyCombination> &copyPasteKeys()
{
    static std::pair keys{QKeyCombination(Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_C),
                          QKeyCombination(Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_V)};
    return keys;
}

/// The angle of one notch of the mouse wheel, as Qt reports it.
constexpr int WheelNotch = 120;
/// Lines scrolled by one notch of the mouse wheel.
constexpr int WheelLines = 3;

/// Converts the modifiers of a Qt event.
GhosttyMods mods(Qt::KeyboardModifiers m)
{
    GhosttyMods result = 0;
    if (m & Qt::ShiftModifier) {
        result |= GHOSTTY_MODS_SHIFT;
    }
    if (m & Qt::ControlModifier) {
        result |= GHOSTTY_MODS_CTRL;
    }
    if (m & Qt::AltModifier) {
        result |= GHOSTTY_MODS_ALT;
    }
    if (m & Qt::MetaModifier) {
        result |= GHOSTTY_MODS_SUPER;
    }
    return result;
}

/// Converts a Qt mouse button; Qt::NoButton for buttons a terminal does not report.
GhosttyMouseButton mouseButton(Qt::MouseButton button)
{
    switch (button) {
    case Qt::LeftButton:
        return GHOSTTY_MOUSE_BUTTON_LEFT;
    case Qt::MiddleButton:
        return GHOSTTY_MOUSE_BUTTON_MIDDLE;
    case Qt::RightButton:
        return GHOSTTY_MOUSE_BUTTON_RIGHT;
    default:
        return GHOSTTY_MOUSE_BUTTON_UNKNOWN;
    }
}

/// Returns the button held during a motion: left, middle, then right; none when no button is
/// held.
Qt::MouseButton heldButton(Qt::MouseButtons buttons)
{
    for (const Qt::MouseButton b : {Qt::LeftButton, Qt::MiddleButton, Qt::RightButton}) {
        if (buttons & b) {
            return b;
        }
    }
    return Qt::NoButton;
}

} // namespace

// Keyboard -----------------------------------------------------------------------------------

void TerminalView::setCopyPasteKeys(QKeyCombination copy, QKeyCombination paste)
{
    copyPasteKeys() = {copy, paste};
}

void TerminalView::setReservedShortcuts(const QList<QKeyCombination> &keys)
{
    reservedShortcuts() = keys;
}

bool TerminalView::event(QEvent *event)
{
    if (event->type() == QEvent::Paint) {
        // The margins around the viewport.
        QPainter painter(this);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(rect(), backdrop(m_scheme.background));
        return true;
    }
    if (event->type() == QEvent::ShortcutOverride) {
        // The terminal takes every key except the Ctrl+Shift combinations, which belong to
        // the application's shortcuts.
        auto *key = static_cast<QKeyEvent *>(event);
        const auto both = Qt::ControlModifier | Qt::ShiftModifier;
        const QKeyCombination combination(key->modifiers() & ~Qt::KeypadModifier,
                                          static_cast<Qt::Key>(key->key()));
        if ((key->modifiers() & both) != both && !reservedShortcuts().contains(combination)) {
            event->accept();
            return true;
        }
    }
    if (event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab) {
            keyPressEvent(key);
            return true;
        }
    }
    return QAbstractScrollArea::event(event);
}

void TerminalView::keyPressEvent(QKeyEvent *event)
{
    const QKeyCombination pressed(event->modifiers() & ~Qt::KeypadModifier,
                                  static_cast<Qt::Key>(event->key()));
    if (pressed == copyPasteKeys().first) {
        copy();
        return;
    }
    if (pressed == copyPasteKeys().second) {
        paste();
        return;
    }
    if (event->modifiers() == Qt::ShiftModifier &&
        (event->key() == Qt::Key_PageUp || event->key() == Qt::Key_PageDown)) {
        GhosttyTerminalScrollViewport scroll{};
        scroll.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_DELTA;
        scroll.value.delta = event->key() == Qt::Key_PageUp ? -m_rows : m_rows;
        ghostty_terminal_scroll_viewport(m_terminal, scroll);
        updateScrollBar();
        viewport()->update();
        return;
    }
    if (event->key() == Qt::Key_Control) {
        updateLinkCursor(viewport()->mapFromGlobal(QCursor::pos()), Qt::ControlModifier);
    }
    scrollToBottom();
    sendKey(*event, event->isAutoRepeat() ? GHOSTTY_KEY_ACTION_REPEAT : GHOSTTY_KEY_ACTION_PRESS);
    restartBlink();
}

void TerminalView::keyReleaseEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Control) {
        updateLinkCursor({}, Qt::NoModifier);
    }
    if (!event->isAutoRepeat()) {
        sendKey(*event, GHOSTTY_KEY_ACTION_RELEASE);
    }
}

void TerminalView::sendKey(const QKeyEvent &event, GhosttyKeyAction action)
{
    const KeyInput input = keyInput(event);
    if (input.key == GHOSTTY_KEY_UNIDENTIFIED && input.utf8.isEmpty()) {
        return;
    }
    ghostty_key_encoder_set_from_terminal(m_keyEncoder, m_terminal);
    ghostty_key_event_set_action(m_keyEvent, action);
    ghostty_key_event_set_key(m_keyEvent, input.key);
    ghostty_key_event_set_mods(m_keyEvent, input.mods);
    ghostty_key_event_set_consumed_mods(m_keyEvent, input.consumedMods);
    ghostty_key_event_set_unshifted_codepoint(m_keyEvent, input.unshiftedCodepoint);
    ghostty_key_event_set_utf8(
        m_keyEvent, GhosttyString{reinterpret_cast<const uint8_t *>(input.utf8.constData()),
                                  static_cast<size_t>(input.utf8.size())});
    std::array<uint8_t, 128> buf{};
    size_t written = 0;
    if (ghostty_key_encoder_encode(m_keyEncoder, m_keyEvent, buf.data(), buf.size(), &written) ==
            GHOSTTY_SUCCESS &&
        written > 0) {
        Q_EMIT dataToSend(QByteArray(reinterpret_cast<const char *>(buf.data()),
                                     static_cast<qsizetype>(written)));
    }
}

void TerminalView::sendText(const QString &text)
{
    if (text.isEmpty()) {
        return;
    }
    scrollToBottom();
    Q_EMIT dataToSend(text.toUtf8());
}

void TerminalView::inputMethodEvent(QInputMethodEvent *event)
{
    sendText(event->commitString());
    m_preedit = event->preeditString();
    viewport()->update();
    event->accept();
}

QVariant TerminalView::inputMethodQuery(Qt::InputMethodQuery query) const
{
    switch (query) {
    case Qt::ImEnabled:
        return true;
    case Qt::ImFont:
        return m_font;
    case Qt::ImCursorRectangle: {
        uint16_t x = 0;
        uint16_t y = 0;
        ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_CURSOR_X, &x);
        ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_CURSOR_Y, &y);
        return QRect(x * m_setup.cellWidth, y * m_setup.cellHeight, m_setup.cellWidth,
                     m_setup.cellHeight)
            .translated(viewport()->pos());
    }
    default:
        return QAbstractScrollArea::inputMethodQuery(query);
    }
}

void TerminalView::focusInEvent(QFocusEvent *event)
{
    QAbstractScrollArea::focusInEvent(event);
    if (modeOn(GHOSTTY_MODE_FOCUS_EVENT)) {
        std::array<uint8_t, 8> buf{};
        size_t written = 0;
        if (ghostty_focus_encode(GHOSTTY_FOCUS_GAINED, buf.data(), buf.size(), &written) ==
            GHOSTTY_SUCCESS) {
            Q_EMIT reportToSend(QByteArray(reinterpret_cast<const char *>(buf.data()),
                                           static_cast<qsizetype>(written)));
        }
    }
    restartBlink();
}

void TerminalView::focusOutEvent(QFocusEvent *event)
{
    QAbstractScrollArea::focusOutEvent(event);
    if (modeOn(GHOSTTY_MODE_FOCUS_EVENT)) {
        std::array<uint8_t, 8> buf{};
        size_t written = 0;
        if (ghostty_focus_encode(GHOSTTY_FOCUS_LOST, buf.data(), buf.size(), &written) ==
            GHOSTTY_SUCCESS) {
            Q_EMIT reportToSend(QByteArray(reinterpret_cast<const char *>(buf.data()),
                                           static_cast<qsizetype>(written)));
        }
    }
    restartBlink();
}

// Mouse --------------------------------------------------------------------------------------

bool TerminalView::reportMouse(const QMouseEvent &event, GhosttyMouseAction action)
{
    bool tracking = false;
    ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &tracking);
    if (!tracking || (event.modifiers() & Qt::ShiftModifier)) {
        return false;
    }
    ghostty_mouse_encoder_set_from_terminal(m_mouseEncoder, m_terminal);
    GhosttyMouseEncoderSize size{};
    size.size = sizeof(size);
    size.screen_width = static_cast<uint32_t>(viewport()->width());
    size.screen_height = static_cast<uint32_t>(viewport()->height());
    size.cell_width = static_cast<uint32_t>(m_setup.cellWidth);
    size.cell_height = static_cast<uint32_t>(m_setup.cellHeight);
    ghostty_mouse_encoder_set(m_mouseEncoder, GHOSTTY_MOUSE_ENCODER_OPT_SIZE, &size);

    const Qt::MouseButton qtButton =
        action == GHOSTTY_MOUSE_ACTION_MOTION ? heldButton(event.buttons()) : event.button();
    const GhosttyMouseButton button = mouseButton(qtButton);
    if (button == GHOSTTY_MOUSE_BUTTON_UNKNOWN) {
        ghostty_mouse_event_clear_button(m_mouseEvent);
    } else {
        ghostty_mouse_event_set_button(m_mouseEvent, button);
    }
    ghostty_mouse_event_set_action(m_mouseEvent, action);
    ghostty_mouse_event_set_mods(m_mouseEvent, mods(event.modifiers()));
    ghostty_mouse_event_set_position(
        m_mouseEvent, GhosttyMousePosition{.x = static_cast<float>(event.position().x()),
                                           .y = static_cast<float>(event.position().y())});
    std::array<uint8_t, 64> buf{};
    size_t written = 0;
    if (ghostty_mouse_encoder_encode(m_mouseEncoder, m_mouseEvent, buf.data(), buf.size(),
                                     &written) == GHOSTTY_SUCCESS &&
        written > 0) {
        Q_EMIT reportToSend(QByteArray(reinterpret_cast<const char *>(buf.data()),
                                       static_cast<qsizetype>(written)));
    }
    return true;
}

bool TerminalView::gridRefAt(const QPointF &pos, GhosttyGridRef &ref) const
{
    const int x = std::clamp(static_cast<int>(pos.x()) / m_setup.cellWidth, 0, m_columns - 1);
    const int y = std::clamp(static_cast<int>(pos.y()) / m_setup.cellHeight, 0, m_rows - 1);
    GhosttyPoint point{};
    point.tag = GHOSTTY_POINT_TAG_VIEWPORT;
    point.value.coordinate.x = static_cast<uint16_t>(x);
    point.value.coordinate.y = static_cast<uint32_t>(y);
    return ghostty_terminal_grid_ref(m_terminal, point, &ref) == GHOSTTY_SUCCESS;
}

void TerminalView::selectionGesture(const QMouseEvent &event, GhosttySelectionGestureEventType type)
{
    GhosttyGridRef ref{};
    if (!gridRefAt(event.position(), ref)) {
        return;
    }
    GhosttySelectionGestureEvent gesture = nullptr;
    if (ghostty_selection_gesture_event_new(nullptr, &gesture, type) != GHOSTTY_SUCCESS) {
        return;
    }
    GhosttySurfacePosition pos{.x = event.position().x(), .y = event.position().y()};
    const auto timeNs = static_cast<uint64_t>(event.timestamp()) * 1'000'000U;
    GhosttySelectionGestureGeometry geometry{.columns = static_cast<uint32_t>(m_columns),
                                             .cell_width = static_cast<uint32_t>(m_setup.cellWidth),
                                             .padding_left = 0,
                                             .screen_height =
                                                 static_cast<uint32_t>(viewport()->height())};
    ghostty_selection_gesture_event_set(gesture, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &ref);
    ghostty_selection_gesture_event_set(gesture, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION,
                                        &pos);
    ghostty_selection_gesture_event_set(gesture, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_TIME_NS,
                                        &timeNs);
    ghostty_selection_gesture_event_set(gesture, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_GEOMETRY,
                                        &geometry);
    GhosttySelection selection{};
    const GhosttyResult result =
        ghostty_selection_gesture_event(m_gesture, m_terminal, gesture, &selection);
    if (result == GHOSTTY_SUCCESS) {
        ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_SELECTION, &selection);
    } else if (type == GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_PRESS) {
        ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_SELECTION, nullptr);
    }
    ghostty_selection_gesture_event_free(gesture);
    viewport()->update();
}

void TerminalView::mousePressEvent(QMouseEvent *event)
{
    setFocus(Qt::MouseFocusReason);
    // Ctrl with a click opens a link, also where a program tracks the mouse.
    if (event->button() == Qt::LeftButton && event->modifiers() == Qt::ControlModifier) {
        if (const QUrl url = linkAt(event->position()); url.isValid()) {
            Q_EMIT linkActivated(url);
            return;
        }
    }
    if (reportMouse(*event, GHOSTTY_MOUSE_ACTION_PRESS)) {
        return;
    }
    if (event->button() == Qt::LeftButton) {
        selectionGesture(*event, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_PRESS);
    } else if (event->button() == Qt::MiddleButton && m_middleClickPaste) {
        pasteText(QGuiApplication::clipboard()->text(QClipboard::Selection));
    } else if (event->button() == Qt::RightButton) {
        rightClick(*event);
    }
}

void TerminalView::rightClick(const QMouseEvent &event)
{
    const bool menu =
        m_rightButton == RightButton::Menu || event.modifiers().testFlag(Qt::ShiftModifier);
    if (menu) {
        Q_EMIT menuRequested(event.globalPosition().toPoint());
        return;
    }
    if (m_rightButton == RightButton::CopyOrPaste && !selectedText().isEmpty()) {
        copy();
        ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_SELECTION, nullptr);
        viewport()->update();
        return;
    }
    paste();
}

void TerminalView::mouseDoubleClickEvent(QMouseEvent *event)
{
    // The selection gesture counts clicks itself from their times and places.
    mousePressEvent(event);
}

void TerminalView::mouseMoveEvent(QMouseEvent *event)
{
    updateLinkCursor(event->position(), event->modifiers());
    if (reportMouse(*event, GHOSTTY_MOUSE_ACTION_MOTION)) {
        return;
    }
    if (event->buttons() & Qt::LeftButton) {
        selectionGesture(*event, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_DRAG);
    }
}

void TerminalView::mouseReleaseEvent(QMouseEvent *event)
{
    if (reportMouse(*event, GHOSTTY_MOUSE_ACTION_RELEASE)) {
        return;
    }
    if (event->button() == Qt::LeftButton) {
        selectionGesture(*event, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_RELEASE);
        const QString text = selectedText();
        if (!text.isEmpty() && m_copyOnSelect) {
            QGuiApplication::clipboard()->setText(text, QClipboard::Selection);
        }
    }
}

void TerminalView::wheelEvent(QWheelEvent *event)
{
    // Touchpads and fine wheels send parts of a notch: they add up until a notch is full. A part
    // left from the other direction is dropped.
    const int delta = event->angleDelta().y();
    if (delta == 0) {
        return;
    }
    if ((delta > 0) != (m_wheelRest > 0)) {
        m_wheelRest = 0;
    }
    m_wheelRest += delta;
    const int notches = m_wheelRest / WheelNotch;
    m_wheelRest -= notches * WheelNotch;
    event->accept();
    if (notches == 0) {
        return;
    }
    bool tracking = false;
    ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &tracking);
    GhosttyTerminalScreen screen = GHOSTTY_TERMINAL_SCREEN_PRIMARY;
    ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN, &screen);
    if (tracking && !(event->modifiers() & Qt::ShiftModifier)) {
        ghostty_mouse_encoder_set_from_terminal(m_mouseEncoder, m_terminal);
        ghostty_mouse_event_set_button(m_mouseEvent, notches > 0 ? GHOSTTY_MOUSE_BUTTON_FOUR
                                                                 : GHOSTTY_MOUSE_BUTTON_FIVE);
        ghostty_mouse_event_set_action(m_mouseEvent, GHOSTTY_MOUSE_ACTION_PRESS);
        ghostty_mouse_event_set_position(
            m_mouseEvent, GhosttyMousePosition{.x = static_cast<float>(event->position().x()),
                                               .y = static_cast<float>(event->position().y())});
        for (int i = 0; i < std::abs(notches); ++i) {
            std::array<uint8_t, 64> buf{};
            size_t written = 0;
            if (ghostty_mouse_encoder_encode(m_mouseEncoder, m_mouseEvent, buf.data(), buf.size(),
                                             &written) == GHOSTTY_SUCCESS) {
                Q_EMIT reportToSend(QByteArray(reinterpret_cast<const char *>(buf.data()),
                                               static_cast<qsizetype>(written)));
            }
        }
    } else if (screen == GHOSTTY_TERMINAL_SCREEN_ALTERNATE) {
        // Full-screen programs without mouse tracking scroll with the arrow keys.
        const bool appCursor = modeOn(GHOSTTY_MODE_CURSOR_KEYS);
        const QByteArray up = appCursor ? QByteArrayLiteral("\x1bOA") : QByteArrayLiteral("\x1b[A");
        const QByteArray down =
            appCursor ? QByteArrayLiteral("\x1bOB") : QByteArrayLiteral("\x1b[B");
        QByteArray keys;
        for (int i = 0; i < std::abs(notches) * WheelLines; ++i) {
            keys += notches > 0 ? up : down;
        }
        Q_EMIT reportToSend(keys);
    } else {
        GhosttyTerminalScrollViewport scroll{};
        scroll.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_DELTA;
        scroll.value.delta = static_cast<intptr_t>(-notches) * WheelLines;
        ghostty_terminal_scroll_viewport(m_terminal, scroll);
        updateScrollBar();
        viewport()->update();
    }
}

} // namespace terminal
