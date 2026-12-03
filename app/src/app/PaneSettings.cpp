// The settings of a Pane's terminal: its colours, text and mouse, and its texts in another
// language. The pane itself is in Pane.cpp.

#include "app/Confirm.h"
#include "app/Pane.h"
#include "core/Library.h"
#include "terminal/Schemes.h"

#include <QEvent>
#include <QFontDatabase>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>

#include <array>

namespace app {

void Pane::applySettings(const TerminalSettings &settings)
{
    m_scheme = settings.scheme;
    applyScheme();
    QFont font = settings.fontFamily.isEmpty() ? QFontDatabase::systemFont(QFontDatabase::FixedFont)
                                               : QFont(settings.fontFamily);
    font.setPointSize(settings.fontSize);
    m_view->setTerminalFont(font);
    m_view->setLineSpacing(settings.lineSpacing);
    m_view->setPadding(settings.padding);
    m_view->setBackgroundOpacity(settings.opacity);
    m_view->setCursorBlinking(settings.cursorBlink);
    switch (settings.cursor) {
    case CursorShape::Bar:
        m_view->setCursorStyle(GHOSTTY_CURSOR_STYLE_BAR);
        break;
    case CursorShape::Underline:
        m_view->setCursorStyle(GHOSTTY_CURSOR_STYLE_UNDERLINE);
        break;
    case CursorShape::Block:
        m_view->setCursorStyle(GHOSTTY_CURSOR_STYLE_BLOCK);
        break;
    }
    m_view->setScrollback(settings.scrollback);
    m_view->setCopyOnSelect(settings.copyOnSelect);
    m_view->setMiddleClickPaste(settings.middleClickPaste);
    switch (settings.rightClick) {
    case RightClick::Paste:
        m_view->setRightButton(terminal::RightButton::Paste);
        break;
    case RightClick::CopyOrPaste:
        m_view->setRightButton(terminal::RightButton::CopyOrPaste);
        break;
    case RightClick::Menu:
        m_view->setRightButton(terminal::RightButton::Menu);
        break;
    }
    m_view->setPasteConfirmation(settings.warnMultilinePaste
                                     ? [this](const QString &text) { return confirmPaste(text); }
                                     : std::function<bool(const QString &)>());
    updateHeader();
}

void Pane::applyScheme()
{
    // The host as it is saved now; while a locked collection hides it, the colours stay.
    QString own = m_hostScheme;
    if (m_library) {
        const std::optional<core::Host> saved = m_library->host(m_host.id);
        if (saved || m_host.id.isEmpty()) {
            own = m_library->hostScheme(saved.value_or(m_host));
        }
    }
    m_hostScheme = own;
    // A scheme this computer does not have counts as none.
    const terminal::Scheme wanted = terminal::scheme(terminal::schemeExists(own) ? own : m_scheme);
    if (wanted != m_view->scheme()) {
        m_view->setScheme(wanted);
    }
}

void Pane::retranslate()
{
    m_barPassword->setText(tr("Enter password"));
    m_barEdit->setText(tr("Edit host"));
    m_findText->setPlaceholderText(tr("Find in the terminal"));
    const std::array tips{std::pair{"closePane", tr("Close pane")},
                          std::pair{"previousMatch", tr("Previous match (Shift+Enter)")},
                          std::pair{"nextMatch", tr("Next match, further back (Enter)")},
                          std::pair{"closeFind", tr("Close (Esc)")}};
    for (const auto &[name, text] : tips) {
        if (auto *button = findChild<QToolButton *>(QString::fromLatin1(name))) {
            button->setToolTip(text);
        }
    }
    setMaximized(m_maximized);
}

void Pane::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    // The session goes on while the interface changes its language.
    if (event->type() == QEvent::LanguageChange) {
        retranslate();
    }
}

bool Pane::confirmPaste(const QString &text)
{
    const qsizetype breaks =
        text.count(u'\n') + text.count(u'\r') - text.count(QStringLiteral("\r\n"));
    return confirm(this,
                   {.title = tr("Paste several lines"),
                    .text = tr("The text has %n lines; each one may run as a command. Paste it?",
                               nullptr, static_cast<int>(breaks) + 1),
                    .accept = tr("Paste")});
}

} // namespace app
