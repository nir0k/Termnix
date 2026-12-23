#include "app/TerminalTab.h"

#include "app/Pickers.h"
#include "app/Shortcuts.h"
#include "app/SplitParts.h"
#include "core/Connector.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/PanelCorners.h"
#include "ui/Popups.h"
#include "ui/Theme.h"

#include <QComboBox>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QShortcut>
#include <QSplitter>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// The font sizes the zoom stays within, in points.
constexpr int MinFontSize = 6;
constexpr int MaxFontSize = 48;

} // namespace

TerminalTab::TerminalTab(core::Library *library, QWidget *parent)
    : QWidget(parent)
    , m_library(library)
    , m_header(new QWidget(this))
    , m_glyph(new QLabel(m_header))
    , m_title(new QLabel(m_header))
    , m_subtitle(new QLabel(m_header))
    , m_infoButton(new QToolButton(m_header))
    , m_filesButton(new QToolButton(m_header))
    , m_layoutButton(new QToolButton(m_header))
    , m_broadcastButton(new QToolButton(m_header))
    , m_reconnectButton(new QToolButton(m_header))
    , m_keepAliveButton(new QToolButton(m_header))
    , m_menuButton(new QToolButton(m_header))
    , m_line(new QLabel(m_header))
    , m_baud(new QComboBox(m_header))
    , m_break(new QToolButton(m_header))
    , m_broadcastBar(new QFrame(this))
    , m_body(new QVBoxLayout)
    , m_split(new QSplitter(Qt::Horizontal, this))
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_header->setProperty("sessionHeader", true);
    m_header->setAttribute(Qt::WA_StyledBackground);
    auto *head = new QHBoxLayout(m_header);
    head->setContentsMargins(theme.px(1), theme.px(0.25), theme.px(0.5), theme.px(0.25));
    head->setSpacing(theme.px(0.5));
    ui::setTextRole(m_title, ui::TextRole::Label);
    ui::setTextRole(m_subtitle, ui::TextRole::Hint);
    // The host and its address, or the collection and the number of panes of a split. Long texts
    // give way to the buttons.
    m_title->setTextFormat(Qt::PlainText);
    m_subtitle->setTextFormat(Qt::PlainText);
    for (QLabel *label : {m_title, m_subtitle}) {
        label->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
        label->setMinimumWidth(1);
    }
    head->addWidget(m_glyph);
    head->addWidget(m_title);
    head->addWidget(m_subtitle);
    // A serial session shows its line and changes its speed here.
    ui::setTextRole(m_line, ui::TextRole::Hint);
    m_line->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_baud->setToolTip(tr("Baud rate of this session"));
    m_break->setText(tr("Send break"));
    m_break->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_break->setToolTip(tr("Holds the line in the break state for a quarter of a second"));
    head->addWidget(m_line);
    head->addStretch(1);
    head->addWidget(m_baud);
    head->addWidget(m_break);
    const auto tool = [&](QToolButton *button, const QString &glyph, const QString &tip) {
        button->setIcon(ui::icon(glyph));
        button->setIconSize(QSize(theme.px(1.25), theme.px(1.25)));
        button->setToolTip(tip);
        head->addWidget(button);
    };
    tool(m_infoButton, u"Info"_s, QString());
    m_infoButton->setCheckable(true);
    tool(m_filesButton, u"Folder"_s, QString());
    m_filesButton->setCheckable(true);
    tool(m_layoutButton, u"Split"_s, tr("Split: 2, 3 or 4 panes"));
    tool(m_broadcastButton, u"Keyboard"_s, tr("Type in all panes"));
    tool(m_reconnectButton, u"Reconnect"_s, tr("Reconnect"));
    m_reconnectButton->setObjectName(u"reconnect"_s);
    tool(m_keepAliveButton, u"Pulse"_s, QString());
    m_keepAliveButton->setObjectName(u"keepAlive"_s);
    m_keepAliveButton->setCheckable(true);
    tool(m_menuButton, u"More"_s, tr("More"));
    m_broadcastButton->setCheckable(true);

    m_broadcastBar->setProperty("bannerBar", true);
    auto *bar = new QHBoxLayout(m_broadcastBar);
    bar->setContentsMargins(theme.px(1), theme.px(0.4), theme.px(1), theme.px(0.4));
    auto *barText = new QLabel(m_broadcastBar);
    barText->setObjectName(u"broadcastText"_s);
    auto *stop = new QToolButton(m_broadcastBar);
    stop->setText(tr("Stop"));
    stop->setToolButtonStyle(Qt::ToolButtonTextOnly);
    bar->addWidget(barText, 1);
    bar->addWidget(stop);
    m_broadcastBar->setVisible(false);

    layout->addWidget(m_header);
    layout->addWidget(m_broadcastBar);
    // The panes, and the Files panel beside them when it is open, parted by a gap of the window's
    // background; the panes round their bottom corners where the gap meets them.
    m_split->setProperty("panels", true);
    m_split->setChildrenCollapsible(false);
    connect(m_split, &QSplitter::splitterMoved, this, &TerminalTab::storeSideWidth);
    auto *panes = new QWidget(m_split);
    panes->setLayout(m_body);
    m_body->setContentsMargins(0, 0, 0, 0);
    new ui::PanelCorners(panes, ui::PanelCorners::BottomLeft | ui::PanelCorners::BottomRight);
    layout->addWidget(m_split, 1);

    connect(m_broadcastButton, &QToolButton::toggled, this, [this](bool on) {
        m_broadcast = on;
        refreshHeader();
    });
    connect(stop, &QToolButton::clicked, m_broadcastButton,
            [this] { m_broadcastButton->setChecked(false); });
    connect(m_layoutButton, &QToolButton::clicked, this, &TerminalTab::openLayoutMenu);
    connect(m_filesButton, &QToolButton::clicked, this, &TerminalTab::toggleFiles);
    connect(m_infoButton, &QToolButton::clicked, this, &TerminalTab::toggleInfo);
    connect(m_reconnectButton, &QToolButton::clicked, this, [this] {
        if (Pane *pane = activePane()) {
            pane->reconnect();
        }
    });
    connect(m_keepAliveButton, &QToolButton::clicked, this, [this](bool on) {
        if (Pane *pane = activePane()) {
            pane->setKeepAlive(on);
        }
    });
    connect(m_menuButton, &QToolButton::clicked, this, &TerminalTab::openMenu);
    connect(m_baud, &QComboBox::activated, this, [this](int index) {
        if (Pane *pane = activePane()) {
            pane->setBaudRate(m_baud->itemData(index).toInt());
        }
    });
    connect(m_break, &QToolButton::clicked, this, [this] {
        if (Pane *pane = activePane()) {
            pane->sendBreak();
        }
    });

    installShortcuts();
    connect(Shortcuts::current(), &Shortcuts::changed, this, &TerminalTab::installShortcuts);
    connect(Shortcuts::current(), &Shortcuts::changed, this, &TerminalTab::refreshFilesButton);

    refreshHeader();
}

void TerminalTab::installShortcuts()
{
    // The tab's own shortcuts, made again whenever the keys change; the terminal lets them
    // through (TerminalView::setReservedShortcuts).
    qDeleteAll(m_shortcuts);
    m_shortcuts.clear();
    const Shortcuts &keys = *Shortcuts::current();
    const auto add = [this](const QKeySequence &sequence, auto slot) {
        auto *s = new QShortcut(sequence, this);
        s->setContext(Qt::WidgetWithChildrenShortcut);
        connect(s, &QShortcut::activated, this, slot);
        m_shortcuts.append(s);
    };
    for (const QKeySequence &sequence : keys.keys(Action::SplitRight)) {
        add(sequence, [this] { splitRight(); });
    }
    for (const QKeySequence &sequence : keys.keys(Action::SplitDown)) {
        add(sequence, [this] { splitDown(); });
    }
    for (const QKeySequence &sequence : keys.keys(Action::MaximizePane)) {
        add(sequence, [this] { toggleMaximize(); });
    }
    // Left and up go back, right and down forward.
    for (const QKeyCombination c : keys.combinations(Action::MovePane)) {
        const bool back = c.key() == Qt::Key_Left || c.key() == Qt::Key_Up;
        add(QKeySequence(c), [this, back] { focusNext(back ? -1 : 1); });
    }
}

void TerminalTab::splitRight()
{
    if (m_slots.size() < 4) {
        setLayoutKey(m_slots.size() == 1 ? u"2v"_s
                                         : layoutFor(static_cast<int>(m_slots.size()) + 1));
    }
}

void TerminalTab::splitDown()
{
    if (m_slots.size() < 4) {
        setLayoutKey(m_slots.size() == 1 ? u"2h"_s : u"3b"_s);
    }
}

void TerminalTab::wire(Pane *pane)
{
    connect(pane, &Pane::input, this,
            [this, pane](const QByteArray &bytes) { route(pane, bytes); });
    connect(pane, &Pane::stateChanged, this, [this] {
        refreshHeader();
        Q_EMIT changed();
    });
    connect(pane, &Pane::focused, this, [this, pane] {
        for (qsizetype i = 0; i < m_slots.size(); ++i) {
            if (m_slots.at(i).pane == pane) {
                setActive(static_cast<int>(i));
            }
        }
    });
    connect(pane->view(), &terminal::TerminalView::menuRequested, this,
            [this, pane](const QPoint &position) { openTerminalMenu(pane, position); });
    connect(pane, &Pane::bellRang, this, &TerminalTab::bellRang);
    connect(pane, &Pane::unlockRequested, this, &TerminalTab::unlockRequested);
    connect(pane, &Pane::editRequested, this, &TerminalTab::editHostRequested);
    connect(pane, &Pane::maximizeRequested, this, [this, pane] {
        for (qsizetype i = 0; i < m_slots.size(); ++i) {
            if (m_slots.at(i).pane == pane) {
                setActive(static_cast<int>(i));
            }
        }
        toggleMaximize();
    });
    connect(pane, &Pane::closeRequested, this, [this, pane] {
        for (qsizetype i = 0; i < m_slots.size(); ++i) {
            if (m_slots.at(i).pane == pane) {
                removeSlot(static_cast<int>(i));
                return;
            }
        }
    });
    pane->applySettings(zoomed());
}

void TerminalTab::route(Pane *from, const QByteArray &bytes) const
{
    if (!m_broadcast) {
        from->write(bytes);
        return;
    }
    for (Pane *pane : panes()) {
        pane->write(bytes);
    }
}

void TerminalTab::setActive(int index)
{
    m_active = std::clamp(index, 0, std::max(0, static_cast<int>(m_slots.size()) - 1));
    for (qsizetype i = 0; i < m_slots.size(); ++i) {
        if (Pane *pane = m_slots.at(i).pane) {
            pane->setActive(m_slots.size() > 1 && i == m_active);
        }
    }
    refreshHeader();
    Q_EMIT changed();
}

void TerminalTab::focusNext(int step)
{
    if (m_slots.size() < 2 || m_maximized >= 0) {
        return;
    }
    const int count = static_cast<int>(m_slots.size());
    const int index = (m_active + step + count) % count;
    setActive(index);
    if (const Pane *pane = m_slots.at(index).pane) {
        pane->view()->setFocus();
    } else if (QWidget *w = m_slots.at(index).widget()) {
        w->setFocus();
    }
}

void TerminalTab::toggleMaximize()
{
    if (m_slots.size() < 2) {
        return;
    }
    m_maximized = m_maximized >= 0 ? -1 : m_active;
    rebuild();
    if (const Pane *pane = activePane()) {
        pane->view()->setFocus();
    }
}

QList<Pane *> TerminalTab::panes() const
{
    QList<Pane *> result;
    for (const Slot &slot : m_slots) {
        if (slot.pane) {
            result.append(slot.pane);
        }
    }
    return result;
}

Pane *TerminalTab::activePane() const
{
    if (m_active >= 0 && m_active < m_slots.size() && m_slots.at(m_active).pane) {
        return m_slots.at(m_active).pane;
    }
    const QList<Pane *> all = panes();
    return all.isEmpty() ? nullptr : all.first();
}

bool TerminalTab::activateHost(const QString &hostId)
{
    for (qsizetype i = 0; i < m_slots.size(); ++i) {
        if (const Pane *pane = m_slots.at(i).pane; pane && pane->host().id == hostId) {
            setActive(static_cast<int>(i));
            pane->view()->setFocus();
            return true;
        }
    }
    return false;
}

bool TerminalTab::hasRunningSession() const
{
    return std::ranges::any_of(panes(), [](Pane *p) {
        return p->state() == Pane::State::Connected || p->state() == Pane::State::Waiting;
    });
}

void TerminalTab::setCollection(const QString &id, const QString &name, const QString &icon,
                                const QString &colour)
{
    m_collectionId = id;
    m_collectionName = name;
    m_collectionIcon = icon;
    m_collectionColour = colour;
    refreshHeader();
    Q_EMIT changed();
}

void TerminalTab::applySettings(const TerminalSettings &settings)
{
    m_settings = settings;
    for (Pane *pane : panes()) {
        pane->applySettings(zoomed());
    }
    refreshHeader();
}

TerminalSettings TerminalTab::zoomed() const
{
    TerminalSettings s = m_settings;
    s.fontSize = std::clamp(m_settings.fontSize + m_zoom, MinFontSize, MaxFontSize);
    return s;
}

void TerminalTab::zoom(int step)
{
    const int size = std::clamp(m_settings.fontSize + m_zoom + step, MinFontSize, MaxFontSize);
    m_zoom = step == 0 ? 0 : size - m_settings.fontSize;
    for (Pane *pane : panes()) {
        pane->applySettings(zoomed());
    }
}

} // namespace app
