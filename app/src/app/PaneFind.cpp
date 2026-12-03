// The find bar of Pane and the terminal commands of the session menu. The rest of the pane is in
// Pane.cpp.

#include "app/Pane.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QToolButton>

using namespace Qt::StringLiterals;

namespace app {

QFrame *Pane::buildFindBar()
{
    const ui::Theme &theme = *ui::Theme::current();
    m_findBar = new QFrame(this);
    m_findBar->setProperty("bannerBar", u"info"_s);
    auto *layout = new QHBoxLayout(m_findBar);
    layout->setContentsMargins(theme.px(1), theme.px(0.3), theme.px(0.5), theme.px(0.3));
    layout->setSpacing(theme.px(0.4));
    m_findText = new QLineEdit(m_findBar);
    m_findText->setClearButtonEnabled(true);
    m_findText->installEventFilter(this);
    m_findCount = new QLabel(m_findBar);
    ui::setTextRole(m_findCount, ui::TextRole::Hint);
    const auto button = [&](const QString &glyph, const QString &tip) {
        auto *b = new QToolButton(m_findBar);
        b->setIcon(ui::icon(glyph));
        b->setToolTip(tip);
        layout->addWidget(b);
        return b;
    };
    layout->addWidget(m_findText, 1);
    layout->addWidget(m_findCount);
    const QToolButton *previous = button(u"ChevronDown"_s, u"previousMatch"_s);
    const QToolButton *next = button(u"ChevronUp"_s, u"nextMatch"_s);
    const QToolButton *close = button(u"Close"_s, u"closeFind"_s);
    m_findBar->setVisible(false);

    connect(m_findText, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_view->setSearchText(text);
        // Typing goes to the newest match.
        if (!text.isEmpty()) {
            m_view->searchNext(false);
        }
    });
    connect(previous, &QToolButton::clicked, this, [this] { m_view->searchNext(true); });
    connect(next, &QToolButton::clicked, this, [this] { m_view->searchNext(false); });
    connect(close, &QToolButton::clicked, this, &Pane::closeFind);
    connect(m_view, &terminal::TerminalView::searchChanged, this, &Pane::updateFindCount);
    return m_findBar;
}

void Pane::showFind()
{
    m_findBar->setVisible(true);
    m_findText->setFocus();
    m_findText->selectAll();
    updateFindCount();
}

void Pane::findNext(bool backwards)
{
    if (!m_findBar->isVisible() || m_findText->text().isEmpty()) {
        showFind();
        return;
    }
    m_view->searchNext(backwards);
}

void Pane::closeFind()
{
    m_findBar->setVisible(false);
    m_view->setSearchText(QString());
    m_view->setFocus();
}

void Pane::updateFindCount()
{
    const int total = m_view->searchMatches();
    const int selected = m_view->searchSelected();
    if (m_findText->text().isEmpty()) {
        m_findCount->clear();
    } else if (total == 0) {
        m_findCount->setText(tr("No matches"));
    } else if (selected >= 0) {
        m_findCount->setText(tr("%1 of %2").arg(selected + 1).arg(total));
    } else {
        m_findCount->setText(tr("%n matches", nullptr, total));
    }
}

void Pane::clearScrollback()
{
    m_view->clearScrollback();
}

void Pane::resetTerminal()
{
    m_view->reset();
}

} // namespace app
