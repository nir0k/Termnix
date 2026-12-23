#include "app/Sidebar.h"

#include "app/Shortcuts.h"
#include "app/SidebarModel.h"
#include "core/Connector.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/PanelCorners.h"
#include "ui/Theme.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QMenu>
#include <QStyle>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

Sidebar::Sidebar(core::Library *library, QWidget *parent)
    : QWidget(parent)
    , m_library(library)
    , m_search(new QLineEdit(this))
    , m_model(new SidebarModel(this))
    , m_delegate(new SidebarDelegate(this))
    , m_tree(new QTreeView(this))
{
    setProperty("pane", u"sidebar"_s);
    setAttribute(Qt::WA_StyledBackground);
    const ui::Theme &theme = *ui::Theme::current();
    // The footer's line runs the full width; the rest keeps a margin on both sides.
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(theme.px(0.4));
    const int side = theme.px(0.5);

    auto *header = new QWidget(this);
    header->setFixedHeight(theme.px(ui::PanelHeaderRem));
    m_header = new QHBoxLayout(header);
    m_header->setContentsMargins(side, 0, side, 0);
    m_header->setSpacing(theme.px(0.35));
    // The field shares its row with two buttons, so the hint is short and the tooltip says more.
    m_search->setPlaceholderText(tr("Search"));
    m_search->setToolTip(tr("Search hosts and collections"));
    m_search->setAccessibleName(tr("Search hosts and collections"));
    m_search->setProperty("search", true);
    m_search->setClearButtonEnabled(true);
    // The placeholder is not styled by the style sheet; it follows the sidebar's colours here.
    const auto searchColours = [this] {
        const ui::Roles &roles = ui::Theme::current()->sidebarRoles();
        QPalette palette = m_search->palette();
        palette.setColor(QPalette::PlaceholderText, roles.onSurfaceVariant);
        m_search->setPalette(palette);
    };
    searchColours();
    connect(ui::Theme::current(), &ui::Theme::changed, m_search, searchColours);
    m_add = new QToolButton(header);
    auto *add = m_add;
    add->setProperty("header", true);
    add->setIcon(ui::icon(u"Add"_s, ui::IconTone::Primary, ui::IconSurface::Sidebar));
    add->setIconSize(QSize(theme.px(1.25), theme.px(1.25)));
    add->setToolTip(tr("New host or collection"));
    add->setPopupMode(QToolButton::InstantPopup);
    auto *addMenu = new QMenu(add);
    addMenu->addAction(ui::icon(u"Server"_s), tr("New host"), this,
                       [this] { Q_EMIT newHostRequested(QString()); });
    addMenu->addAction(ui::icon(u"Folder"_s), tr("New collection"), this,
                       [this] { Q_EMIT newCollectionRequested(QString()); });
    add->setMenu(addMenu);
    m_header->addWidget(m_search, 1);
    m_header->addWidget(add);
    layout->addWidget(header);

    m_tree->setModel(m_model);
    m_tree->setHeaderHidden(true);
    m_tree->setItemDelegate(m_delegate);
    m_tree->setIndentation(theme.px(0.9));
    m_tree->setMouseTracking(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setUniformRowHeights(true);
    m_tree->setExpandsOnDoubleClick(false);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tree->setDragEnabled(true);
    m_tree->setAcceptDrops(true);
    m_tree->setDropIndicatorShown(true);
    m_tree->setDragDropMode(QAbstractItemView::DragDrop);
    m_tree->setDefaultDropAction(Qt::MoveAction);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->viewport()->setAttribute(Qt::WA_Hover);
    auto *body = new QHBoxLayout;
    body->setContentsMargins(side, 0, side, 0);
    body->addWidget(m_tree);
    layout->addLayout(body, 1);

    auto *line = new QFrame(this);
    line->setProperty("divider", true);
    layout->addWidget(line);
    auto *footer = new QHBoxLayout;
    footer->setContentsMargins(side, 0, side, side);
    auto *settings = new QToolButton(this);
    settings->setIcon(ui::icon(u"Settings"_s, ui::IconTone::Idle, ui::IconSurface::Sidebar));
    settings->setIconSize(QSize(theme.px(1.25), theme.px(1.25)));
    Shortcuts::bindToolTip(settings, tr("Settings"), Action::Settings);
    m_keychain = new QToolButton(this);
    m_keychain->setIcon(ui::icon(u"Key"_s, ui::IconTone::Idle, ui::IconSurface::Sidebar));
    m_keychain->setIconSize(QSize(theme.px(1.25), theme.px(1.25)));
    Shortcuts::bindToolTip(m_keychain, tr("Keychain"), Action::Keychain);
    footer->addWidget(settings);
    footer->addWidget(m_keychain);
    footer->addStretch();
    m_lock = new QToolButton(this);
    m_lock->setIcon(ui::icon(u"Lock"_s, ui::IconTone::Idle, ui::IconSurface::Sidebar));
    m_lock->setIconSize(QSize(theme.px(1.25), theme.px(1.25)));
    Shortcuts::bindToolTip(m_lock, tr("Lock now"), Action::Lock);
    m_lock->setVisible(false);
    footer->addWidget(m_lock);
    layout->addLayout(footer);

    m_model->dropped = [this](const QString &kind, const QString &id, const QString &targetKind,
                              const QString &targetId, const QString &beforeId) {
        drop(kind, id, targetKind, targetId, beforeId);
    };
    connect(settings, &QToolButton::clicked, this, &Sidebar::settingsRequested);
    connect(m_keychain, &QToolButton::clicked, this, &Sidebar::keychainRequested);
    connect(m_lock, &QToolButton::clicked, this, &Sidebar::lockRequested);
    connect(m_search, &QLineEdit::textChanged, this, &Sidebar::rebuild);
    connect(m_library, &core::Library::changed, this, &Sidebar::rebuild);
    m_search->installEventFilter(this);
    m_tree->installEventFilter(this);
    connect(m_tree, &QTreeView::customContextMenuRequested, this, &Sidebar::showMenu);
    installShortcuts();
    connect(Shortcuts::current(), &Shortcuts::changed, this, &Sidebar::installShortcuts);
    connect(m_tree, &QTreeView::clicked, this, [this](const QModelIndex &index) {
        const QString kind = index.data(KindRole).toString();
        const QString id = index.data(IdRole).toString();
        if (kind == u"host") {
            Q_EMIT hostClicked(id);
        } else if (kind == u"collection") {
            Q_EMIT collectionClicked(id);
        } else if (kind == u"header") {
            m_tree->setExpanded(index, !m_tree->isExpanded(index));
        }
    });
    connect(m_tree, &QTreeView::doubleClicked, this, [this](const QModelIndex &index) {
        if (index.data(KindRole).toString() == u"host") {
            Q_EMIT hostDoubleClicked(index.data(IdRole).toString());
        }
    });
    const auto folded = [this](const QModelIndex &index, bool expanded) {
        if (m_rebuilding) {
            return;
        }
        const QString kind = index.data(KindRole).toString();
        if (kind == u"collection") {
            m_library->setExpanded(index.data(IdRole).toString(), expanded);
        } else if (kind == u"header") {
            const QString key = index.data(IdRole).toString();
            m_folded.removeAll(key);
            if (!expanded) {
                m_folded.append(key);
            }
        }
    };
    connect(m_tree, &QTreeView::expanded, this,
            [folded](const QModelIndex &index) { folded(index, true); });
    connect(m_tree, &QTreeView::collapsed, this,
            [folded](const QModelIndex &index) { folded(index, false); });
    connect(ui::Theme::current(), &ui::Theme::changed, m_tree->viewport(),
            qOverload<>(&QWidget::update));
    rebuild();
}

void Sidebar::addHeaderButton(QToolButton *button)
{
    m_header->addWidget(button);
    setTabOrder(m_add, button);
}

void Sidebar::setLockAvailable(bool available)
{
    m_lock->setVisible(available);
}

void Sidebar::setKeychainActive(bool active)
{
    if (m_keychain->property("active").toBool() == active) {
        return;
    }
    m_keychain->setProperty("active", active);
    // A changed property takes effect in the style sheet only after a fresh polish.
    m_keychain->style()->unpolish(m_keychain);
    m_keychain->style()->polish(m_keychain);
}

QStringList Sidebar::foldedSections() const
{
    return m_folded;
}

void Sidebar::setFoldedSections(const QStringList &sections)
{
    m_folded = sections;
    rebuild();
}

void Sidebar::setCurrent(const QString &hostId, const QString &collectionId)
{
    m_currentHost = hostId;
    m_currentCollection = collectionId;
    m_tree->selectionModel()->clearSelection();
    const QString kind = hostId.isEmpty() ? u"collection"_s : u"host"_s;
    const QString id = hostId.isEmpty() ? collectionId : hostId;
    if (id.isEmpty()) {
        return;
    }
    // The host's entry in the tree, not its copy in Favourites.
    const QModelIndexList found =
        m_model->match(m_model->index(0, 0), IdRole, id, -1, Qt::MatchExactly | Qt::MatchRecursive);
    for (const QModelIndex &index : found) {
        if (index.data(KindRole).toString() == kind && !index.data(FavoriteCopyRole).toBool()) {
            m_tree->selectionModel()->select(index, QItemSelectionModel::Select);
            m_tree->scrollTo(index);
            break;
        }
    }
}

void Sidebar::setSessionStates(const QHash<QString, Pane::State> &states)
{
    m_states = states;
    const QModelIndexList hosts = m_model->match(m_model->index(0, 0), KindRole, u"host"_s, -1,
                                                 Qt::MatchExactly | Qt::MatchRecursive);
    for (const QModelIndex &index : hosts) {
        const QString id = index.data(IdRole).toString();
        m_model->setData(index, states.contains(id) ? static_cast<int>(states.value(id)) : -1,
                         StateRole);
    }
}

void Sidebar::rebuild()
{
    m_rebuilding = true;
    m_model->clear();
    const QString needle = m_search->text().trimmed();
    if (!needle.isEmpty()) {
        showFound(needle);
        m_rebuilding = false;
        setSessionStates(m_states);
        setCurrent(m_currentHost, m_currentCollection);
        return;
    }
    QList<const core::Host *> favorites;
    for (const core::Host &h : m_library->hosts()) {
        if (h.favorite) {
            favorites.append(&h);
        }
    }
    if (!favorites.isEmpty()) {
        QStandardItem *header = makeHeader(u"favorites"_s, tr("Favourites"), false);
        m_model->appendRow(header);
        for (const core::Host *h : favorites) {
            QStandardItem *item = hostItem(h->id);
            item->setData(true, FavoriteCopyRole);
            item->setDragEnabled(false);
            header->appendRow(item);
        }
    }
    QStandardItem *hosts = makeHeader(u"hosts"_s, tr("Hosts"), true);
    m_model->appendRow(hosts);
    for (const core::Collection &c : m_library->collections()) {
        if (c.parentId.isEmpty()) {
            addCollection(hosts, c.id);
        }
    }
    for (const core::Host &h : m_library->hosts()) {
        if (h.collectionId.isEmpty()) {
            hosts->appendRow(hostItem(h.id));
        }
    }
    // Folding: sections by the saved list, collections by the library.
    for (int row = 0; row < m_model->rowCount(); ++row) {
        const QModelIndex index = m_model->index(row, 0);
        m_tree->setExpanded(index, !m_folded.contains(index.data(IdRole).toString()));
    }
    const QModelIndexList collections = m_model->match(
        m_model->index(0, 0), KindRole, u"collection"_s, -1, Qt::MatchExactly | Qt::MatchRecursive);
    for (const QModelIndex &index : collections) {
        const auto c = m_library->collection(index.data(IdRole).toString());
        m_tree->setExpanded(index, c && c->expanded);
    }
    m_rebuilding = false;
    setSessionStates(m_states);
    setCurrent(m_currentHost, m_currentCollection);
}

QStandardItem *Sidebar::collectionItem(const QString &id) const
{
    const std::optional<core::Collection> c = m_library->collection(id);
    if (!c) {
        return nullptr;
    }
    auto *item = new QStandardItem(c->name);
    item->setData(u"collection"_s, KindRole);
    item->setData(c->id, IdRole);
    item->setData(c->icon, IconRole);
    item->setData(c->color, ColorRole);
    item->setData(c->color, NameColorRole);
    item->setData(static_cast<int>(m_library->hostsIn(c->id).size()), CountRole);
    // A locked protected collection has no contents in the library: no count, nothing to unfold.
    if (c->protection == c->id) {
        item->setData(static_cast<int>(m_library->isUnlocked(c->id) ? SidebarLock::Unlocked
                                                                    : SidebarLock::Locked),
                      LockRole);
    }
    item->setToolTip(c->description.isEmpty() ? c->name : c->description);
    item->setEditable(false);
    return item;
}

void Sidebar::addCollection(QStandardItem *parent, const QString &id)
{
    QStandardItem *item = collectionItem(id);
    if (!item) {
        return;
    }
    parent->appendRow(item);
    for (const core::Collection &child : m_library->collections()) {
        if (child.parentId == id) {
            addCollection(item, child.id);
        }
    }
    for (const core::Host &h : m_library->hosts()) {
        if (h.collectionId == id) {
            item->appendRow(hostItem(h.id));
        }
    }
}

QStandardItem *Sidebar::hostItem(const QString &id) const
{
    const std::optional<core::Host> h = m_library->host(id);
    auto *item = new QStandardItem(h ? h->name : QString());
    if (!h) {
        return item;
    }
    item->setData(u"host"_s, KindRole);
    item->setData(h->id, IdRole);
    item->setData(h->icon, IconRole);
    item->setData(m_library->hostColor(*h), ColorRole);
    item->setData(h->color, NameColorRole);
    item->setData(-1, StateRole);
    // SSH is the usual protocol; the others are named next to the host.
    if (h->protocol == core::Protocol::Telnet) {
        item->setData(u"Telnet"_s, ProtocolRole);
    } else if (h->protocol == core::Protocol::Serial) {
        item->setData(tr("Serial", "short mark after a serial host's name in the sidebar"),
                      ProtocolRole);
    }
    const bool locked = !m_library->isUnlocked(h->protection);
    if (h->protection == h->id) {
        item->setData(static_cast<int>(locked ? SidebarLock::Locked : SidebarLock::Unlocked),
                      LockRole);
    }
    const QString place = h->protocol == core::Protocol::Serial ? h->serial.device : h->address;
    QString tip = tr("%1 — click: open, double-click: connect").arg(place);
    if (locked) {
        tip = tr("Protected — click: unlock");
    } else if (m_doubleClick == DoubleClick::Files && h->protocol == core::Protocol::Ssh) {
        tip = tr("%1 — click: open, double-click: files").arg(place);
    } else if (m_doubleClick == DoubleClick::Edit) {
        tip = tr("%1 — click: open, double-click: edit").arg(place);
    }
    item->setToolTip(tip);
    item->setEditable(false);
    item->setDropEnabled(false);
    return item;
}

} // namespace app
