#include "app/FileList.h"

#include "app/Settings.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QCollator>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDragEnterEvent>
#include <QHeaderView>
#include <QLocale>
#include <QMimeData>
#include <QTextDocument>
#include <QUrl>

#include <algorithm>
#include <compare>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// Returns the glyph of an entry: a folder, an archive, a script or program, or a file.
QString glyphOf(const core::RemoteEntry &e)
{
    if (e.directory) {
        return u"Folder"_s;
    }
    static const QStringList archives{u".zip"_s, u".gz"_s,  u".tgz"_s, u".xz"_s,
                                      u".bz2"_s, u".7z"_s,  u".zst"_s, u".tar"_s,
                                      u".rar"_s, u".deb"_s, u".rpm"_s};
    static const QStringList code{u".sh"_s,   u".py"_s,  u".js"_s,   u".ts"_s,   u".c"_s,
                                  u".cpp"_s,  u".h"_s,   u".go"_s,   u".rs"_s,   u".json"_s,
                                  u".yaml"_s, u".yml"_s, u".toml"_s, u".conf"_s, u".ini"_s};
    const QString name = e.name.toLower();
    const auto endsWithAny = [&name](const QStringList &suffixes) {
        return std::ranges::any_of(suffixes,
                                   [&name](const QString &s) { return name.endsWith(s); });
    };
    if (endsWithAny(archives)) {
        return u"FileZip"_s;
    }
    if (endsWithAny(code) || (e.permissions & 0111U) != 0) {
        return u"FileCode"_s;
    }
    return u"File"_s;
}

/// Returns permission bits as `ls -l` shows them, such as `drwxr-xr-x`.
QString permissionText(const core::RemoteEntry &e)
{
    QString text = u"-"_s;
    if (e.link) {
        text = u"l"_s;
    } else if (e.directory) {
        text = u"d"_s;
    }
    constexpr QStringView marks = u"rwx";
    for (int bit = 8; bit >= 0; --bit) {
        text += (e.permissions & (1U << static_cast<unsigned>(bit))) != 0 ? marks[(8 - bit) % 3]
                                                                          : QChar(u'-');
    }
    return text;
}

/// Returns when an entry was modified, without the year when it is this year's.
QString modifiedText(qint64 seconds)
{
    if (seconds <= 0) {
        return {};
    }
    const QDateTime when = QDateTime::fromSecsSinceEpoch(seconds);
    const bool thisYear = when.date().year() == QDate::currentDate().year();
    return QLocale().toString(when, thisYear ? u"d MMM HH:mm"_s : u"d MMM yyyy"_s);
}

} // namespace

QString sizeText(qint64 bytes)
{
    // Qt counts small sizes in "bytes" whatever the number; here the word follows it.
    if (bytes >= 0 && bytes < 1024) {
        return QCoreApplication::translate("app::FileList", "%n bytes", nullptr,
                                           static_cast<int>(bytes));
    }
    return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

FileModel::FileModel(bool remote, QObject *parent)
    : QAbstractTableModel(parent)
    , m_remote(remote)
{}

void FileModel::setEntries(const QString &folder, const QList<core::RemoteEntry> &entries)
{
    beginResetModel();
    m_folder = folder;
    m_all = entries;
    filter();
    endResetModel();
}

void FileModel::setShowHidden(bool show)
{
    beginResetModel();
    m_showHidden = show;
    filter();
    endResetModel();
}

void FileModel::filter()
{
    m_shown.clear();
    for (const core::RemoteEntry &e : std::as_const(m_all)) {
        if (m_showHidden || !e.name.startsWith(u'.')) {
            m_shown.append(e);
        }
    }
    sortShown();
}

void FileModel::sort(int column, Qt::SortOrder order)
{
    Q_EMIT layoutAboutToBeChanged({}, VerticalSortHint);
    m_sortColumn = column;
    m_sortOrder = order;
    // Names are unique in a folder, so they tell where the rows went.
    const QModelIndexList before = persistentIndexList();
    QStringList names;
    for (const QModelIndex &index : before) {
        names.append(m_shown.at(index.row()).name);
    }
    sortShown();
    QHash<QString, int> rows;
    for (qsizetype i = 0; i < m_shown.size(); ++i) {
        rows.insert(m_shown.at(i).name, static_cast<int>(i));
    }
    QModelIndexList after;
    for (qsizetype i = 0; i < before.size(); ++i) {
        after.append(index(rows.value(names.at(i)), before.at(i).column()));
    }
    changePersistentIndexList(before, after);
    Q_EMIT layoutChanged({}, VerticalSortHint);
}

void FileModel::sortShown()
{
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    const auto order = [this](const core::RemoteEntry &a, const core::RemoteEntry &b) {
        switch (m_sortColumn) {
        case Size:
            // Folders show no size.
            return a.directory ? std::strong_ordering::equal : a.size <=> b.size;
        case Details:
            return m_remote ? permissionText(a) <=> permissionText(b) : std::strong_ordering::equal;
        case Modified:
            return a.modified <=> b.modified;
        default:
            return std::strong_ordering::equal;
        }
    };
    std::ranges::stable_sort(m_shown, [&](const core::RemoteEntry &a, const core::RemoteEntry &b) {
        if (a.directory != b.directory) {
            return a.directory;
        }
        std::strong_ordering result = order(a, b);
        if (std::is_eq(result)) {
            result = collator.compare(a.name, b.name) <=> 0;
        }
        if (std::is_eq(result)) {
            result = a.name <=> b.name;
        }
        return m_sortOrder == Qt::AscendingOrder ? std::is_lt(result) : std::is_gt(result);
    });
}

QString FileModel::pathOf(const core::RemoteEntry &entry) const
{
    if (!m_remote) {
        return QDir(m_folder).filePath(entry.name);
    }
    return core::sftpJoined(m_folder, entry.name);
}

QStringList FileModel::names() const
{
    QStringList result;
    for (const core::RemoteEntry &e : m_all) {
        result.append(e.name);
    }
    return result;
}

int FileModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_shown.size());
}

int FileModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant FileModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_shown.size()) {
        return {};
    }
    const core::RemoteEntry &e = m_shown.at(index.row());
    if (role == Qt::DecorationRole && index.column() == Name) {
        return ui::icon(glyphOf(e));
    }
    if (role == Qt::TextAlignmentRole && index.column() == Size) {
        return QVariant::fromValue(Qt::AlignRight | Qt::AlignVCenter);
    }
    if (role != Qt::DisplayRole && role != Qt::ToolTipRole) {
        return {};
    }
    switch (index.column()) {
    case Name:
        // A tooltip could take the name for HTML; the server chooses it.
        return role == Qt::ToolTipRole ? Qt::convertFromPlainText(e.name) : e.name;
    case Size:
        return e.directory ? QString() : sizeText(e.size);
    case Details:
        if (m_remote) {
            return permissionText(e);
        }
        return e.directory ? tr("Folder") : tr("File");
    case Modified:
        return modifiedText(e.modified);
    default:
        return {};
    }
}

QVariant FileModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch (section) {
    case Name:
        return tr("Name");
    case Size:
        return tr("Size");
    case Details:
        return m_remote ? tr("Permissions") : tr("Type");
    case Modified:
        return tr("Modified");
    default:
        return {};
    }
}

Qt::ItemFlags FileModel::flags(const QModelIndex &index) const
{
    return index.isValid() ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled
                           : Qt::NoItemFlags;
}

QStringList FileModel::mimeTypes() const
{
    return {m_remote ? QString(RemotePathsMime) : u"text/uri-list"_s};
}

QMimeData *FileModel::mimeData(const QModelIndexList &indexes) const
{
    QStringList paths;
    for (const QModelIndex &index : indexes) {
        if (index.column() == Name) {
            paths.append(pathOf(m_shown.at(index.row())));
        }
    }
    auto *mime = new QMimeData;
    if (m_remote) {
        mime->setData(QString(RemotePathsMime), paths.join(u'\n').toUtf8());
    } else {
        QList<QUrl> urls;
        for (const QString &path : paths) {
            urls.append(QUrl::fromLocalFile(path));
        }
        mime->setUrls(urls);
    }
    return mime;
}

FileView::FileView(QWidget *parent)
    : QTreeView(parent)
{
    setRootIsDecorated(false);
    setUniformRowHeights(true);
    setItemsExpandable(false);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(false);
    setDragDropMode(QAbstractItemView::DragDrop);
    setProperty("fileView", true);
    setProperty("lowRows", Settings::current() && Settings::current()->compactLists());
    header()->setStretchLastSection(false);
    // Narrow lists hide columns, so the names need no room kept for them.
    header()->setMinimumSectionSize(ui::Theme::current()->px(2));
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setTextElideMode(Qt::ElideMiddle);
    sortByColumn(FileModel::Name, Qt::AscendingOrder);
    setSortingEnabled(true);
}

void FileView::setLowRows(bool low)
{
    ui::setStyleProperty(this, "lowRows", low);
    doItemsLayout();
}

void FileView::setCompact(bool compact)
{
    m_compact = compact;
    fitColumns();
}

void FileView::fitColumns()
{
    if (!model()) {
        return;
    }
    const auto width = [this](int column) {
        return std::max(sizeHintForColumn(column), header()->sectionSizeHint(column));
    };
    const int names = ui::Theme::current()->px(10);
    const int rest = viewport()->width() - names - width(FileModel::Size);
    const bool modified = width(FileModel::Modified) <= rest;
    setColumnHidden(FileModel::Modified, !modified);
    setColumnHidden(FileModel::Details,
                    m_compact || width(FileModel::Modified) + width(FileModel::Details) > rest);
}

void FileView::resizeEvent(QResizeEvent *event)
{
    QTreeView::resizeEvent(event);
    fitColumns();
}

void FileView::dragEnterEvent(QDragEnterEvent *event)
{
    // Entries dropped back on their own list go nowhere.
    if (event->source() != this &&
        (event->mimeData()->hasUrls() || event->mimeData()->hasFormat(QString(RemotePathsMime)))) {
        event->acceptProposedAction();
    } else {
        event->ignore();
    }
}

void FileView::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->source() != this) {
        event->acceptProposedAction();
    }
}

void FileView::dropEvent(QDropEvent *event)
{
    QStringList local;
    for (const QUrl &url : event->mimeData()->urls()) {
        if (url.isLocalFile()) {
            local.append(url.toLocalFile());
        }
    }
    QStringList remote;
    const QByteArray paths = event->mimeData()->data(QString(RemotePathsMime));
    if (!paths.isEmpty()) {
        remote = QString::fromUtf8(paths).split(u'\n', Qt::SkipEmptyParts);
    }
    event->acceptProposedAction();
    if (!local.isEmpty() || !remote.isEmpty()) {
        Q_EMIT dropped(local, remote);
    }
}

} // namespace app
