// The search of Sidebar and the keys of its field and tree. The sidebar itself is in Sidebar.cpp.

#include "app/Sidebar.h"
#include "app/SidebarModel.h"
#include "app/WordMatch.h"
#include "core/Connector.h"
#include "core/Library.h"

#include <QKeyEvent>
#include <QLineEdit>
#include <QTreeView>

using namespace Qt::StringLiterals;

namespace app {

void Sidebar::setDoubleClick(DoubleClick action)
{
    if (m_doubleClick != action) {
        m_doubleClick = action;
        rebuild();
    }
}

void Sidebar::setCompact(bool compact)
{
    m_delegate->setCompact(compact);
    m_tree->doItemsLayout();
}

void Sidebar::showFound(const QString &needle)
{
    // The matching collections and hosts are listed flat.
    QStandardItem *header = makeHeader(u"results"_s, tr("Found"), false);
    m_model->appendRow(header);
    for (const core::Collection &c : m_library->collections()) {
        if (wordsMatch(needle, {c.name, c.description})) {
            header->appendRow(collectionItem(c.id));
        }
    }
    for (const core::Host &h : m_library->hosts()) {
        if (wordsMatch(needle, {h.name, h.address, core::hostUser(h, *m_library), h.description})) {
            header->appendRow(hostItem(h.id));
        }
    }
    if (header->rowCount() == 0) {
        header->setText(tr("Nothing found"));
    }
    m_tree->expandAll();
}

bool Sidebar::searchKey(int key)
{
    // The first entry below the header: of what was found, or of the tree.
    const QModelIndex first = m_model->index(0, 0, m_model->index(0, 0));
    switch (key) {
    case Qt::Key_Down:
        if (first.isValid()) {
            m_tree->setFocus(Qt::TabFocusReason);
            m_tree->setCurrentIndex(first);
        }
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (first.isValid() && !m_search->text().trimmed().isEmpty()) {
            const QString id = first.data(IdRole).toString();
            Q_EMIT(first.data(KindRole).toString() == u"host" ? hostClicked(id)
                                                              : collectionClicked(id));
        }
        return true;
    case Qt::Key_Escape:
        // With nothing to clear, the key goes on, as to a narrow window's sidebar.
        if (m_search->text().isEmpty()) {
            return false;
        }
        m_search->clear();
        return true;
    default:
        return false;
    }
}

bool Sidebar::treeKey(int key)
{
    const QModelIndex index = m_tree->currentIndex().isValid() && m_tree->hasFocus()
                                  ? m_tree->currentIndex()
                                  : markedIndex();
    const QString kind = index.data(KindRole).toString();
    const QString id = index.data(IdRole).toString();
    const bool item = kind == u"host" || kind == u"collection";
    switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (kind == u"host") {
            Q_EMIT hostActivated(id);
        } else if (kind == u"collection") {
            Q_EMIT collectionClicked(id);
        } else if (kind == u"header") {
            m_tree->setExpanded(index, !m_tree->isExpanded(index));
        }
        return true;
    case Qt::Key_F2:
        edit(index);
        return true;
    case Qt::Key_Delete:
        if (item) {
            confirmDelete(index);
        }
        return true;
    default:
        return false;
    }
}

bool Sidebar::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        const bool plain = !(key->modifiers() & ~Qt::KeypadModifier);
        if (plain && ((watched == m_search && searchKey(key->key())) ||
                      (watched == m_tree && treeKey(key->key())))) {
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace app
