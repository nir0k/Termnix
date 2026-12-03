#include "app/SidebarModel.h"

#include "app/Pane.h"
#include "app/Pickers.h"
#include "ui/Icons.h"
#include "ui/TagColor.h"
#include "ui/Theme.h"

#include <QMimeData>
#include <QPainter>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// The drag format: "kind\nid".
const QString Mime = u"application/x-termnix-sidebar"_s;

} // namespace

QStandardItem *makeHeader(const QString &key, const QString &text, bool add)
{
    auto *item = new QStandardItem(text);
    item->setEditable(false);
    item->setSelectable(false);
    item->setDragEnabled(false);
    item->setDropEnabled(key == u"hosts");
    item->setData(u"header"_s, KindRole);
    item->setData(key, IdRole);
    item->setData(add, AddRole);
    return item;
}

QStringList SidebarModel::mimeTypes() const
{
    return {Mime};
}

Qt::DropActions SidebarModel::supportedDropActions() const
{
    return Qt::MoveAction;
}

QMimeData *SidebarModel::mimeData(const QModelIndexList &indexes) const
{
    if (indexes.isEmpty()) {
        return nullptr;
    }
    const QModelIndex index = indexes.first();
    const QString kind = index.data(KindRole).toString();
    if (kind != u"host" && kind != u"collection") {
        return nullptr;
    }
    auto *data = new QMimeData;
    data->setData(Mime, (kind + u'\n' + index.data(IdRole).toString()).toUtf8());
    return data;
}

bool SidebarModel::canDropMimeData(const QMimeData *data, Qt::DropAction /*action*/, int /*row*/,
                                   int /*column*/, const QModelIndex &parent) const
{
    if (!data->hasFormat(Mime)) {
        return false;
    }
    const QString kind = parent.data(KindRole).toString();
    return kind == u"collection" ||
           (kind == u"header" && parent.data(IdRole).toString() == u"hosts");
}

bool SidebarModel::dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                                const QModelIndex &parent)
{
    if (!canDropMimeData(data, action, row, column, parent) || !dropped) {
        return false;
    }
    const QStringList parts = QString::fromUtf8(data->data(Mime)).split(u'\n');
    if (parts.size() != 2) {
        return false;
    }
    // The entry the dragged one goes before must be of the same kind, else it goes last.
    QString before;
    if (row >= 0 && row < rowCount(parent)) {
        const QModelIndex next = index(row, 0, parent);
        if (next.data(KindRole).toString() == parts.at(0)) {
            before = next.data(IdRole).toString();
        }
    }
    dropped(parts.at(0), parts.at(1), parent.data(KindRole).toString(),
            parent.data(IdRole).toString(), before);
    return false;
}

void SidebarDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                            const QModelIndex &index) const
{
    const ui::Theme &theme = *ui::Theme::current();
    const ui::Roles &r = theme.sidebarRoles();
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const QRect rect = option.rect;
    const QString kind = index.data(KindRole).toString();
    const bool selected = (option.state & QStyle::State_Selected) != 0;
    const bool hovered = (option.state & QStyle::State_MouseOver) != 0;

    if (kind == u"header") {
        painter->setFont(theme.font(ui::TextRole::LabelSmall));
        painter->setPen(r.onSurfaceVariant);
        // Centred like the folding chevron the tree draws beside it.
        const QRect text = rect.adjusted(theme.px(0.25), 0, 0, 0);
        painter->drawText(text, Qt::AlignLeft | Qt::AlignVCenter, index.data().toString());
        painter->restore();
        return;
    }

    const qreal radius = theme.px(0.4);
    if (selected || hovered) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(selected ? r.primaryContainer
                                   : ui::mix(r.onSurface, 0.08F, r.background));
        painter->drawRoundedRect(rect.adjusted(0, 1, 0, -1), radius, radius);
    }

    const int pad = theme.px(0.4);
    const int iconSize = theme.px(1.0);
    const QRect iconRect(rect.left() + pad, rect.center().y() - (iconSize / 2), iconSize, iconSize);
    itemIcon(index.data(IconRole).toString(), index.data(ColorRole).toString(), true)
        .paint(painter, iconRect);

    int right = rect.right() - pad;
    // A host shows the state of its session as a dot; a collection the number of its hosts.
    const int state = index.data(StateRole).isValid() ? index.data(StateRole).toInt() : -1;
    if (kind == u"host" && state >= 0) {
        const int size = theme.px(0.5);
        drawState(*painter, QRect(right - size, rect.center().y() - (size / 2), size, size),
                  static_cast<Pane::State>(state), ui::IconSurface::Sidebar);
        right -= size + pad;
    }
    // A protected item shows a lock: full while locked, faint once unlocked.
    const auto lock = static_cast<SidebarLock>(index.data(LockRole).toInt());
    if (lock != SidebarLock::None) {
        const int size = theme.px(0.85);
        painter->setOpacity(lock == SidebarLock::Locked ? 1.0 : 0.45);
        ui::icon(u"Lock"_s, ui::IconTone::Idle, ui::IconSurface::Sidebar)
            .paint(painter, QRect(right - size, rect.center().y() - (size / 2), size, size));
        painter->setOpacity(1.0);
        right -= size + pad;
    }
    const int count = index.data(CountRole).toInt();
    if (kind == u"collection" && count > 0) {
        painter->setFont(theme.font(ui::TextRole::Hint));
        const QString number = QLocale().toString(count);
        const int width = painter->fontMetrics().horizontalAdvance(number);
        painter->setPen(selected ? r.onPrimaryContainer : r.onSurfaceVariant);
        painter->drawText(QRect(right - width, rect.top(), width, rect.height()),
                          Qt::AlignVCenter | Qt::AlignRight, number);
        right -= width + pad;
    }

    painter->setFont(theme.font(ui::TextRole::Body));
    const QRect textRect(iconRect.right() + pad, rect.top(), right - iconRect.right() - pad,
                         rect.height());
    const QString name = painter->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight,
                                                           textRect.width());
    painter->setPen(ui::itemTextColor(index.data(NameColorRole).toString(), r, selected));
    painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, name);

    // Telnet and serial hosts carry a small mark after the name.
    const QString protocol = index.data(ProtocolRole).toString();
    if (!protocol.isEmpty()) {
        painter->setFont(theme.font(ui::TextRole::Hint));
        const int nameWidth = QFontMetrics(theme.font(ui::TextRole::Body)).horizontalAdvance(name);
        const int width = painter->fontMetrics().horizontalAdvance(protocol) + theme.px(0.7);
        const int height = painter->fontMetrics().height();
        const QRect pill(textRect.left() + nameWidth + pad, rect.center().y() - (height / 2), width,
                         height);
        if (pill.right() < right) {
            painter->setPen(QPen(r.outline, 1));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(pill, height / 2.0, height / 2.0);
            painter->setPen(r.onSurfaceVariant);
            painter->drawText(pill, Qt::AlignCenter, protocol);
        }
    }
    painter->restore();
}

QSize SidebarDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const ui::Theme &theme = *ui::Theme::current();
    const bool header = index.data(KindRole).toString() == u"header";
    const double usual = header ? 2.0 : 1.9;
    return {option.rect.width(), theme.px(m_compact ? usual - 0.4 : usual)};
}

} // namespace app
