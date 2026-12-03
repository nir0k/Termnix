#include "app/SplitParts.h"

#include "app/Pickers.h"
#include "app/Shortcuts.h"
#include "app/TerminalTab.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QPainter>
#include <QSplitter>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// The role of a list entry that holds another tab's session.
constexpr int SessionRole = Qt::UserRole + 1;
/// How many recently connected hosts an empty pane lists.
constexpr qsizetype RecentHosts = 8;

/// The layouts as trees: digits are panes in order, R(…) a row, C(…) a column.
const QList<std::pair<QString, QString>> &layouts()
{
    static const QList<std::pair<QString, QString>> list{
        {u"1"_s, u"0"_s},
        {u"2v"_s, u"R(0,1)"_s},
        {u"2h"_s, u"C(0,1)"_s},
        {u"4"_s, u"C(R(0,1),R(2,3))"_s},
        {u"3"_s, u"R(0,C(1,2))"_s},
        {u"3b"_s, u"C(R(0,1),2)"_s},
        {u"3t"_s, u"C(0,R(1,2))"_s},
        {u"3c"_s, u"R(0,1,2)"_s},
    };
    return list;
}

} // namespace

QString layoutTree(const QString &key)
{
    for (const auto &[k, tree] : layouts()) {
        if (k == key) {
            return tree;
        }
    }
    return u"0"_s;
}

QStringList layoutKeys()
{
    QStringList keys;
    for (const auto &layout : layouts()) {
        keys.append(layout.first);
    }
    return keys;
}

int layoutSize(const QString &key)
{
    return static_cast<int>(
        std::ranges::count_if(layoutTree(key), [](QChar c) { return c.isDigit(); }));
}

QString layoutFor(int panes)
{
    switch (panes) {
    case 2:
        return u"2v"_s;
    case 3:
        return u"3"_s;
    case 4:
        return u"4"_s;
    default:
        return u"1"_s;
    }
}

namespace {

/// Builds a subtree of buildSplitters(); `next` is the place the next digit takes.
QWidget *buildTree(const QString &tree, const QList<QWidget *> &places, int &next, QWidget *parent)
{
    // A digit is the next place; R(…) and C(…) are splitters of their comma-separated parts.
    if (tree.isEmpty()) {
        return nullptr;
    }
    if (tree.at(0).isDigit()) {
        const int index = next++;
        return index < places.size() ? places.at(index) : nullptr;
    }
    auto *splitter = new QSplitter(tree.at(0) == u'R' ? Qt::Horizontal : Qt::Vertical, parent);
    splitter->setProperty("panes", true);
    splitter->setChildrenCollapsible(false);
    const QString inner = tree.mid(2, tree.size() - 3);
    int depth = 0;
    qsizetype start = 0;
    for (qsizetype i = 0; i <= inner.size(); ++i) {
        const QChar c = i < inner.size() ? inner.at(i) : u',';
        if (c == u'(') {
            ++depth;
        } else if (c == u')') {
            --depth;
        } else if (c == u',' && depth == 0) {
            if (QWidget *part = buildTree(inner.mid(start, i - start), places, next, parent)) {
                splitter->addWidget(part);
            }
            start = i + 1;
        }
    }
    // Parts start equal and grow equally; sizes are proportions until the splitter is laid out.
    for (int i = 0; i < splitter->count(); ++i) {
        splitter->setStretchFactor(i, 1);
    }
    splitter->setSizes(QList<int>(splitter->count(), 1000));
    return splitter;
}

} // namespace

QWidget *buildSplitters(const QString &tree, const QList<QWidget *> &places, QWidget *parent)
{
    int next = 0;
    return buildTree(tree, places, next, parent);
}

namespace {

/// Draws a layout tree into a rectangle as outlined boxes.
void drawTree(QPainter &p, const QString &tree, const QRectF &r, qreal gap)
{
    if (tree.isEmpty()) {
        return;
    }
    if (tree.at(0).isDigit()) {
        p.drawRoundedRect(r.adjusted(0.75, 0.75, -0.75, -0.75), 2, 2);
        return;
    }
    const bool row = tree.at(0) == u'R';
    QStringList parts;
    const QString inner = tree.mid(2, tree.size() - 3);
    int depth = 0;
    qsizetype start = 0;
    for (qsizetype i = 0; i <= inner.size(); ++i) {
        const QChar c = i < inner.size() ? inner.at(i) : u',';
        if (c == u'(') {
            ++depth;
        } else if (c == u')') {
            --depth;
        } else if (c == u',' && depth == 0) {
            parts.append(inner.mid(start, i - start));
            start = i + 1;
        }
    }
    const auto n = static_cast<qreal>(parts.size());
    const qreal step = ((row ? r.width() : r.height()) - (gap * (n - 1))) / n;
    for (qsizetype i = 0; i < parts.size(); ++i) {
        const qreal offset = static_cast<qreal>(i) * (step + gap);
        const QRectF part = row ? QRectF(r.left() + offset, r.top(), step, r.height())
                                : QRectF(r.left(), r.top() + offset, r.width(), step);
        drawTree(p, parts.at(i), part, gap);
    }
}

/// A button showing a layout as a drawing.
class LayoutButton : public QToolButton
{
public:
    LayoutButton(QString key, QWidget *parent)
        : QToolButton(parent)
        , m_key(std::move(key))
    {
        setCheckable(true);
        const ui::Theme &t = *ui::Theme::current();
        setFixedSize(t.px(3.6), t.px(2.6));
    }

    const QString &key() const { return m_key; }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QToolButton::paintEvent(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const ui::Roles &r = ui::Theme::current()->roles();
        const QColor line = isChecked() ? r.primary : r.onSurfaceVariant;
        p.setPen(QPen(line, 1.5));
        p.setBrush(isChecked() ? ui::mix(r.primary, 0.18F, r.surface) : Qt::transparent);
        const int pad = ui::Theme::current()->px(0.35);
        drawTree(p, layoutTree(m_key), QRectF(rect()).adjusted(pad, pad, -pad, -pad), 3);
    }

private:
    QString m_key;
};

/// Readable names of the layouts, for tooltips.
QString layoutName(const QString &key)
{
    if (key == u"1") {
        return EmptyPane::tr("One pane");
    }
    if (key == u"2v") {
        return EmptyPane::tr("Two side by side");
    }
    if (key == u"2h") {
        return EmptyPane::tr("Two stacked");
    }
    if (key == u"4") {
        return EmptyPane::tr("Four, 2 × 2");
    }
    if (key == u"3") {
        return EmptyPane::tr("Wide left, two on the right");
    }
    if (key == u"3b") {
        return EmptyPane::tr("Two on top, wide below");
    }
    if (key == u"3t") {
        return EmptyPane::tr("Wide on top, two below");
    }
    return EmptyPane::tr("Three columns");
}

} // namespace

EmptyPane::EmptyPane(core::Library *library, std::function<QList<TerminalTab *>()> sessions,
                     QWidget *parent)
    : QWidget(parent)
    , m_library(library)
    , m_sessions(std::move(sessions))
    , m_search(new QLineEdit(this))
    , m_list(new QListWidget(this))
{
    setProperty("page", true);
    setAttribute(Qt::WA_StyledBackground);
    setAcceptDrops(true);
    const ui::Theme &t = *ui::Theme::current();
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(t.px(0.5), t.px(0.25), t.px(0.25), t.px(0.5));
    auto *top = new QHBoxLayout;
    auto *close = new QToolButton(this);
    close->setIcon(ui::icon(u"Close"_s));
    close->setToolTip(tr("Close pane"));
    auto *label = new QLabel(tr("Empty pane"), this);
    ui::setTextRole(label, ui::TextRole::Muted);
    top->addWidget(label, 1);
    top->addWidget(close);
    outer->addLayout(top);
    auto *column = new QVBoxLayout;
    column->setSpacing(t.px(0.5));
    auto *title = new QLabel(tr("Choose a session or a host for this pane"), this);
    ui::setTextRole(title, ui::TextRole::SectionTitle);
    auto *hint = new QLabel(tr("A tab dragged down from the tab bar moves in too."), this);
    ui::setTextRole(hint, ui::TextRole::Hint);
    m_search->setPlaceholderText(tr("Search open tabs and hosts"));
    m_search->setProperty("search", true);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setProperty("popupList", true);
    column->addStretch();
    column->addWidget(title, 0, Qt::AlignHCenter);
    column->addWidget(hint, 0, Qt::AlignHCenter);
    column->addWidget(m_search);
    column->addWidget(m_list, 1);
    column->addStretch();
    auto *center = new QHBoxLayout;
    center->addStretch();
    center->addLayout(column, 3);
    center->addStretch();
    outer->addLayout(center, 1);

    const auto choose = [this](const QListWidgetItem *item) {
        const QVariant tab = item->data(SessionRole);
        if (tab.isValid()) {
            // The tab may have gone since the list was made: only one still offered moves in.
            const auto *wanted = static_cast<const void *>(tab.value<void *>());
            for (TerminalTab *candidate : m_sessions ? m_sessions() : QList<TerminalTab *>()) {
                if (candidate == wanted) {
                    Q_EMIT sessionChosen(candidate);
                    return;
                }
            }
            fill();
        } else if (const QString id = item->data(Qt::UserRole).toString(); !id.isEmpty()) {
            Q_EMIT hostChosen(id);
        }
    };
    connect(close, &QToolButton::clicked, this, &EmptyPane::closeRequested);
    connect(m_search, &QLineEdit::textChanged, this, &EmptyPane::fill);
    connect(m_list, &QListWidget::itemActivated, this, choose);
    connect(m_list, &QListWidget::itemClicked, this, choose);
    fill();
}

void EmptyPane::showEvent(QShowEvent *event)
{
    // Tabs open and close while the pane waits; it lists them as they are when it shows.
    QWidget::showEvent(event);
    fill();
}

void EmptyPane::fill()
{
    m_list->clear();
    if (!m_library) {
        return;
    }
    const auto heading = [this](const QString &text) {
        auto *item = new QListWidgetItem(text, m_list);
        item->setFlags(Qt::NoItemFlags);
        item->setFont(ui::Theme::current()->font(ui::TextRole::LabelSmall));
    };
    const QString needle = m_search->text().trimmed();
    QList<TerminalTab *> tabs = m_sessions ? m_sessions() : QList<TerminalTab *>();
    tabs.removeIf([&needle](TerminalTab *tab) {
        const Pane *pane = tab->activePane();
        return !tab->title().contains(needle, Qt::CaseInsensitive) &&
               !(pane && pane->host().address.contains(needle, Qt::CaseInsensitive));
    });
    if (!tabs.isEmpty()) {
        heading(tr("Open tabs"));
        for (TerminalTab *tab : tabs) {
            auto *item = new QListWidgetItem(tab->icon(), tab->title(), m_list);
            item->setData(SessionRole, QVariant::fromValue(static_cast<void *>(tab)));
            item->setToolTip(tr("Moves the session here, still connected"));
        }
    }
    QList<core::Host> hosts;
    for (const core::Host &h : m_library->hosts()) {
        if (needle.isEmpty() ? h.lastConnected > 0
                             : h.name.contains(needle, Qt::CaseInsensitive) ||
                                   h.address.contains(needle, Qt::CaseInsensitive)) {
            hosts.append(h);
        }
    }
    // Without a search, the hosts connected to last; with none yet, every host.
    if (needle.isEmpty()) {
        std::ranges::sort(hosts, std::greater{}, &core::Host::lastConnected);
        if (hosts.size() > RecentHosts) {
            hosts.resize(RecentHosts);
        }
        if (hosts.isEmpty()) {
            hosts = m_library->hosts();
        }
    }
    if (!hosts.isEmpty()) {
        const bool recent = needle.isEmpty() && hosts.constFirst().lastConnected > 0;
        heading(recent ? tr("Recent hosts") : tr("Hosts"));
    }
    for (const core::Host &h : std::as_const(hosts)) {
        auto *item = new QListWidgetItem(itemIcon(h.icon, m_library->hostColor(h)), h.name, m_list);
        item->setData(Qt::UserRole, h.id);
        item->setToolTip(m_library->collectionPath(h.collectionId));
    }
    // The first entry that can be chosen is current, for Enter in the list.
    for (int row = 0; row < m_list->count(); ++row) {
        if (m_list->item(row)->flags() != Qt::NoItemFlags) {
            m_list->setCurrentRow(row);
            break;
        }
    }
}

TerminalTab *EmptyPane::draggedTab(const QMimeData *mime) const
{
    if (!mime || !mime->hasFormat(SessionMime) || !m_sessions) {
        return nullptr;
    }
    bool ok = false;
    const quintptr address = mime->data(SessionMime).toULongLong(&ok);
    if (!ok) {
        return nullptr;
    }
    for (TerminalTab *tab : m_sessions()) {
        if (reinterpret_cast<quintptr>(tab) == address) {
            return tab;
        }
    }
    return nullptr;
}

void EmptyPane::dragEnterEvent(QDragEnterEvent *event)
{
    if (draggedTab(event->mimeData())) {
        event->acceptProposedAction();
    }
}

void EmptyPane::dropEvent(QDropEvent *event)
{
    if (TerminalTab *tab = draggedTab(event->mimeData())) {
        event->acceptProposedAction();
        Q_EMIT sessionChosen(tab);
    }
}

LayoutMenu::LayoutMenu(const QString &current, QWidget *parent)
    : QFrame(parent, Qt::Popup)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setProperty("popup", true);
    const ui::Theme &t = *ui::Theme::current();
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(t.px(0.75), t.px(0.6), t.px(0.75), t.px(0.6));
    auto *title = new QLabel(tr("Layout"), this);
    ui::setTextRole(title, ui::TextRole::Hint);
    layout->addWidget(title);
    auto *grid = new QGridLayout;
    grid->setSpacing(t.px(0.4));
    const QStringList keys = layoutKeys();
    for (qsizetype i = 0; i < keys.size(); ++i) {
        auto *button = new LayoutButton(keys.at(i), this);
        button->setChecked(keys.at(i) == current);
        button->setToolTip(layoutName(keys.at(i)));
        connect(button, &QToolButton::clicked, this, [this, key = keys.at(i)] {
            Q_EMIT chosen(key);
            close();
        });
        grid->addWidget(button, static_cast<int>(i / 4), static_cast<int>(i % 4));
    }
    layout->addLayout(grid);
    const Shortcuts &shortcuts = *Shortcuts::current();
    auto *hint =
        new QLabel(tr("Split right %1 · down %2")
                       .arg(shortcuts.text(Action::SplitRight), shortcuts.text(Action::SplitDown)),
                   this);
    ui::setTextRole(hint, ui::TextRole::Hint);
    layout->addWidget(hint);
}

} // namespace app
