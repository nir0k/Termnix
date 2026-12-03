#include "app/FileBrowser.h"

#include "app/Confirm.h"
#include "app/FileList.h"
#include "app/FileSource.h"
#include "app/Settings.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTextDocument>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

FileBrowser::FileBrowser(FileSource *source, bool compact, QWidget *parent)
    : QWidget(parent)
    , m_source(source)
    , m_model(new FileModel(source->isRemote(), this))
    , m_view(new FileView(this))
    , m_up(new QToolButton(this))
    , m_crumbs(new QWidget(this))
    , m_pathEdit(new QLineEdit(this))
    , m_tools(new QHBoxLayout)
    , m_error(new QLabel(this))
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *bar = new QWidget(this);
    bar->setProperty("filePathBar", true);
    bar->setAttribute(Qt::WA_StyledBackground);
    m_tools->setParent(nullptr);
    auto *barLayout = new QHBoxLayout(bar);
    barLayout->setContentsMargins(theme.px(0.5), theme.px(0.3), theme.px(0.5), theme.px(0.3));
    barLayout->setSpacing(theme.px(0.25));
    m_up->setIcon(ui::icon(u"ArrowUp"_s));
    m_up->setToolTip(tr("Up"));
    auto *refresh = new QToolButton(bar);
    refresh->setIcon(ui::icon(u"Refresh"_s));
    refresh->setToolTip(tr("Refresh"));
    barLayout->addWidget(m_up);
    barLayout->addWidget(buildPath(bar), 1);
    barLayout->addWidget(refresh);
    barLayout->addLayout(m_tools);

    m_error->setProperty("banner", u"warning"_s);
    m_error->setWordWrap(true);
    m_error->setTextFormat(Qt::PlainText);
    m_error->setVisible(false);

    m_view->setModel(m_model);
    m_view->setContextMenuPolicy(Qt::CustomContextMenu);
    m_view->setCompact(compact);
    m_view->sortByColumn(FileModel::Name, Qt::AscendingOrder);
    QHeaderView *header = m_view->header();
    header->setSectionResizeMode(FileModel::Name, QHeaderView::Stretch);
    for (const int column : {FileModel::Size, FileModel::Details, FileModel::Modified}) {
        header->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    }

    layout->addWidget(bar);
    layout->addWidget(m_error);
    layout->addWidget(m_view, 1);

    connect(m_up, &QToolButton::clicked, this, [this] {
        if (!m_path.isEmpty()) {
            navigate(m_source->parentOf(m_path));
        }
    });
    connect(refresh, &QToolButton::clicked, this, &FileBrowser::refresh);
    connect(m_view, &QTreeView::activated, this,
            [this](const QModelIndex &index) { activate(index.row()); });
    connect(m_view, &QWidget::customContextMenuRequested, this, &FileBrowser::openMenu);
    connect(m_view, &FileView::dropped, this, &FileBrowser::dropped);
    m_view->installEventFilter(this);
    connect(m_view->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            &FileBrowser::selectionChanged);
    connect(m_model, &QAbstractItemModel::modelReset, this, &FileBrowser::selectionChanged);
    m_model->setShowHidden(Settings::currentFiles().showHidden);
    connect(m_source, &FileSource::listed, this,
            [this](const QString &path, const QList<core::RemoteEntry> &entries) {
                m_path = path;
                m_model->setEntries(path, entries);
                m_view->fitColumns();
                showError(QString());
                updateCrumbs();
                Q_EMIT pathChanged(path);
            });
    connect(m_source, &FileSource::failed, this, &FileBrowser::showError);
    connect(m_source, &FileSource::changed, this, &FileBrowser::refresh);
    connect(m_source, &FileSource::readyChanged, this, &FileBrowser::updateReady);
    // The arrows between the folders are pictures: they are drawn again in another theme.
    connect(ui::Theme::current(), &ui::Theme::changed, this, &FileBrowser::updateCrumbs);
    updateCrumbs();
    updateReady();
}

QWidget *FileBrowser::buildPath(QWidget *bar)
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *stack = new QStackedWidget(bar);
    stack->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    stack->setFixedHeight(theme.px(2.1));
    m_crumbs->setProperty("crumbs", true);
    m_crumbs->setAttribute(Qt::WA_StyledBackground);
    // A long path keeps its end in view instead of widening the browser.
    auto *crumbsArea = new QScrollArea(stack);
    crumbsArea->setWidgetResizable(true);
    crumbsArea->setFrameShape(QFrame::NoFrame);
    crumbsArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    crumbsArea->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    crumbsArea->setWidget(m_crumbs);
    QScrollBar *crumbsScroll = crumbsArea->horizontalScrollBar();
    connect(crumbsScroll, &QScrollBar::rangeChanged, crumbsScroll,
            [crumbsScroll](int, int end) { crumbsScroll->setValue(end); });
    auto *crumbsLayout = new QHBoxLayout(m_crumbs);
    crumbsLayout->setContentsMargins(theme.px(0.4), 0, theme.px(0.4), 0);
    crumbsLayout->setSpacing(0);
    // A click beside the folders edits the path.
    m_crumbs->installEventFilter(this);
    m_crumbs->setToolTip(tr("Click to type a path"));
    m_crumbs->setCursor(Qt::IBeamCursor);
    ui::setTextRole(m_pathEdit, ui::TextRole::Code);
    m_pathEdit->installEventFilter(this);
    connect(m_pathEdit, &QLineEdit::returnPressed, this, [this] {
        const QString path = m_pathEdit->text().trimmed();
        m_view->setFocus();
        if (!path.isEmpty()) {
            navigate(path);
        }
    });
    stack->addWidget(crumbsArea);
    stack->addWidget(m_pathEdit);
    return stack;
}

void FileBrowser::editPath()
{
    auto *stack = qobject_cast<QStackedWidget *>(m_pathEdit->parentWidget());
    if (!stack || !m_source->isReady()) {
        return;
    }
    m_pathEdit->setText(m_path);
    stack->setCurrentWidget(m_pathEdit);
    m_pathEdit->setFocus();
    m_pathEdit->selectAll();
}

bool FileBrowser::listKey(int key)
{
    const QStringList paths = selectedPaths();
    switch (key) {
    case Qt::Key_Backspace:
        if (!m_path.isEmpty()) {
            navigate(m_source->parentOf(m_path));
        }
        return true;
    case Qt::Key_F2:
        if (paths.size() == 1) {
            renameEntry(paths.first());
        }
        return true;
    case Qt::Key_Delete:
        if (!paths.isEmpty()) {
            removeEntries(paths);
        }
        return true;
    default:
        return false;
    }
}

bool FileBrowser::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        const bool plain = !(key->modifiers() & ~Qt::KeypadModifier);
        if (watched == m_view && plain && listKey(key->key())) {
            return true;
        }
        if (watched == m_pathEdit && key->key() == Qt::Key_Escape) {
            m_view->setFocus();
            return true;
        }
    } else if (event->type() == QEvent::FocusOut && watched == m_pathEdit) {
        if (auto *stack = qobject_cast<QStackedWidget *>(m_pathEdit->parentWidget())) {
            stack->setCurrentIndex(0);
        }
    } else if (event->type() == QEvent::MouseButtonPress && watched == m_crumbs &&
               static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        editPath();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void FileBrowser::navigate(const QString &path)
{
    m_wanted = path;
    if (m_source->isReady()) {
        m_source->list(path);
    }
}

void FileBrowser::refresh()
{
    navigate(m_path.isEmpty() ? m_wanted : m_path);
}

void FileBrowser::updateReady()
{
    const bool ready = m_source->isReady();
    m_view->setEnabled(ready);
    m_up->setEnabled(ready);
    if (!ready) {
        showError(tr("Not connected."));
        return;
    }
    showError(QString());
    refresh();
}

QStringList FileBrowser::selectedPaths() const
{
    QStringList paths;
    for (const QModelIndex &index : m_view->selectionModel()->selectedRows(FileModel::Name)) {
        paths.append(m_model->pathOf(m_model->entry(index.row())));
    }
    return paths;
}

QStringList FileBrowser::names() const
{
    return m_model->names();
}

void FileBrowser::setShowHidden(bool show)
{
    m_model->setShowHidden(show);
}

void FileBrowser::updateCrumbs()
{
    QLayout *layout = m_crumbs->layout();
    while (const QLayoutItem *item = layout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    // The root, then each folder of the path; a click opens it.
    const QStringList parts = m_path.split(u'/', Qt::SkipEmptyParts);
    QString built;
    const auto addCrumb = [this, layout](const QString &text, const QString &target) {
        auto *crumb = new QToolButton(m_crumbs);
        crumb->setText(text);
        crumb->setProperty("crumb", true);
        crumb->setCursor(Qt::ArrowCursor);
        crumb->setToolTip(Qt::convertFromPlainText(target));
        crumb->setToolButtonStyle(Qt::ToolButtonTextOnly);
        ui::setTextRole(crumb, ui::TextRole::Code);
        connect(crumb, &QToolButton::clicked, this, [this, target] { navigate(target); });
        layout->addWidget(crumb);
    };
    if (!m_path.isEmpty()) {
        addCrumb(u"/"_s, u"/"_s);
    }
    for (qsizetype i = 0; i < parts.size(); ++i) {
        built += u'/' + parts.at(i);
        if (i > 0) {
            auto *chevron = new QLabel(m_crumbs);
            const int size = ui::Theme::current()->px(0.75);
            chevron->setPixmap(ui::icon(u"ChevronRight"_s).pixmap(size, size));
            layout->addWidget(chevron);
        }
        addCrumb(parts.at(i), built);
    }
    static_cast<QHBoxLayout *>(layout)->addStretch(1);
}

void FileBrowser::activate(int row)
{
    if (row < 0 || row >= m_model->rowCount()) {
        return;
    }
    const core::RemoteEntry &entry = m_model->entry(row);
    if (entry.directory) {
        navigate(m_model->pathOf(entry));
    } else {
        Q_EMIT fileActivated(m_model->pathOf(entry));
    }
}

void FileBrowser::openMenu(const QPoint &pos)
{
    const QModelIndex index = m_view->indexAt(pos);
    if (index.isValid() && !m_view->selectionModel()->isRowSelected(index.row())) {
        m_view->setCurrentIndex(index);
    }
    const QStringList paths = index.isValid() ? selectedPaths() : QStringList();
    QMenu menu(this);
    if (paths.size() == 1 && m_model->entry(index.row()).directory) {
        menu.addAction(ui::icon(u"Folder"_s), tr("Open"), this,
                       [this, path = paths.first()] { navigate(path); });
    }
    Q_EMIT menuRequested(&menu, paths);
    if (!menu.isEmpty()) {
        menu.addSeparator();
    }
    if (paths.size() == 1) {
        menu.addAction(ui::icon(u"Edit"_s), tr("Rename…"), this,
                       [this, path = paths.first()] { renameEntry(path); })
            ->setShortcut(Qt::Key_F2);
    }
    if (!paths.isEmpty()) {
        menu.addAction(ui::icon(u"Delete"_s), tr("Delete…"), this,
                       [this, paths] { removeEntries(paths); })
            ->setShortcut(Qt::Key_Delete);
        menu.addAction(ui::icon(u"Copy"_s), tr("Copy path"), this,
                       [paths] { QApplication::clipboard()->setText(paths.join(u'\n')); });
        menu.addSeparator();
    }
    menu.addAction(ui::icon(u"FolderAdd"_s), tr("New folder…"), this, &FileBrowser::newFolder);
    menu.exec(m_view->viewport()->mapToGlobal(pos));
}

void FileBrowser::newFolder()
{
    if (m_path.isEmpty()) {
        return;
    }
    bool ok = false;
    const QString name =
        QInputDialog::getText(this, tr("New folder"), tr("Name"), QLineEdit::Normal, QString(), &ok)
            .trimmed();
    if (ok && !name.isEmpty() && !name.contains(u'/')) {
        m_source->makeDirectory(m_source->joined(m_path, name));
    }
}

void FileBrowser::renameEntry(const QString &path)
{
    const QString old = path.mid(path.lastIndexOf(u'/') + 1);
    bool ok = false;
    const QString name =
        QInputDialog::getText(this, tr("Rename"), tr("New name"), QLineEdit::Normal, old, &ok)
            .trimmed();
    if (ok && !name.isEmpty() && name != old && !name.contains(u'/')) {
        m_source->rename(path, m_source->joined(m_source->parentOf(path), name));
    }
}

void FileBrowser::removeEntries(const QStringList &paths)
{
    const QString text =
        paths.size() == 1
            ? tr("Delete “%1”? A folder is deleted with everything in it. This cannot be undone.")
                  .arg(paths.first().mid(paths.first().lastIndexOf(u'/') + 1))
            : tr("Delete %n items? Folders are deleted with everything in them. This cannot be "
                 "undone.",
                 nullptr, static_cast<int>(paths.size()));
    if (confirm(
            this,
            {.title = tr("Delete files"), .text = text, .accept = tr("Delete"), .warning = true})) {
        m_source->remove(paths);
    }
}

void FileBrowser::showError(const QString &error)
{
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
}

} // namespace app
