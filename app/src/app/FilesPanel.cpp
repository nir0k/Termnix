#include "app/FilesPanel.h"

#include "app/FileBrowser.h"
#include "app/FileSource.h"
#include "app/Pane.h"
#include "app/Settings.h"
#include "app/Shortcuts.h"
#include "app/Transfers.h"
#include "core/SshConnection.h"
#include "terminal/TerminalView.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QStandardPaths>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

FilesPanel::FilesPanel(Pane *pane, QWidget *parent)
    : QWidget(parent)
    , m_pane(pane)
    , m_source(new RemoteSource(this))
    , m_queue(new TransferQueue(this))
    , m_browser(new FileBrowser(m_source, true, this))
    , m_follow(new QToolButton(this))
    , m_drop(new QLabel(this))
{
    const ui::Theme &theme = *ui::Theme::current();
    setProperty("filesPanel", true);
    setAttribute(Qt::WA_StyledBackground);
    setObjectName(u"filesPanel"_s);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *header = new QWidget(this);
    header->setProperty("sessionHeader", true);
    header->setAttribute(Qt::WA_StyledBackground);
    auto *head = new QHBoxLayout(header);
    head->setContentsMargins(theme.px(0.75), theme.px(0.25), theme.px(0.5), theme.px(0.25));
    head->setSpacing(theme.px(0.4));
    auto *glyph = new QLabel(header);
    const int size = theme.px(1.0);
    const auto showGlyph = [glyph, size] {
        glyph->setPixmap(ui::icon(u"Folder"_s).pixmap(size, size));
    };
    showGlyph();
    connect(ui::Theme::current(), &ui::Theme::changed, glyph, showGlyph);
    auto *title = new QLabel(tr("Files"), header);
    ui::setTextRole(title, ui::TextRole::Label);
    auto *hint = new QLabel(tr("same connection"), header);
    ui::setTextRole(hint, ui::TextRole::Hint);
    m_follow->setIcon(ui::icon(u"Link"_s));
    m_follow->setCheckable(true);
    auto *tab = new QToolButton(header);
    tab->setIcon(ui::icon(u"OpenExternal"_s));
    tab->setToolTip(tr("Open in a tab"));
    auto *close = new QToolButton(header);
    close->setIcon(ui::icon(u"Close"_s));
    Shortcuts::bindToolTip(close, tr("Close"), Action::FilesPanel);
    head->addWidget(glyph);
    head->addWidget(title);
    head->addWidget(hint, 1);
    head->addWidget(m_follow);
    head->addWidget(tab);
    head->addWidget(close);

    auto *uploadButton = new QToolButton(this);
    uploadButton->setIcon(ui::icon(u"Upload"_s));
    uploadButton->setToolTip(tr("Upload files"));
    auto *more = new QToolButton(this);
    more->setIcon(ui::icon(u"More"_s));
    more->setToolTip(tr("More"));
    more->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(more);
    menu->addAction(ui::icon(u"FolderAdd"_s), tr("New folder…"), m_browser,
                    &FileBrowser::newFolder);
    menu->addAction(ui::icon(u"Folder"_s), tr("Go to folder…"), m_browser, &FileBrowser::editPath);
    QAction *hidden = menu->addAction(tr("Show hidden files"));
    hidden->setCheckable(true);
    hidden->setChecked(Settings::currentFiles().showHidden);
    more->setMenu(menu);
    m_browser->pathTools()->addWidget(uploadButton);
    m_browser->pathTools()->addWidget(more);

    m_drop->setProperty("dropHint", true);
    m_drop->setFrameShape(QFrame::StyledPanel);
    m_drop->setAlignment(Qt::AlignCenter);
    m_drop->setWordWrap(true);
    m_drop->setTextFormat(Qt::PlainText);
    ui::setTextRole(m_drop, ui::TextRole::Hint);
    auto *dropRow = new QHBoxLayout;
    dropRow->setContentsMargins(theme.px(0.75), theme.px(0.5), theme.px(0.75), theme.px(0.5));
    dropRow->addWidget(m_drop);

    layout->addWidget(header);
    layout->addWidget(m_browser, 1);
    layout->addLayout(dropRow);
    layout->addWidget(new TransferList(m_queue, true, this));

    connect(close, &QToolButton::clicked, this, &FilesPanel::closeRequested);
    connect(tab, &QToolButton::clicked, this,
            [this] { Q_EMIT openInTabRequested(m_browser->path()); });
    connect(uploadButton, &QToolButton::clicked, this, [this] {
        const QStringList files =
            QFileDialog::getOpenFileNames(this, tr("Upload files"), QDir::homePath());
        upload(files);
    });
    connect(hidden, &QAction::toggled, m_browser, &FileBrowser::setShowHidden);
    connect(m_browser, &FileBrowser::pathChanged, this, [this](const QString &path) {
        m_drop->setText(tr("Drop files here to upload to %1").arg(path));
    });
    connect(m_browser, &FileBrowser::dropped, this,
            [this](const QStringList &local, const QStringList &) { upload(local); });
    connect(m_browser, &FileBrowser::fileActivated, this,
            [this](const QString &path) { downloadTo({path}); });
    connect(m_browser, &FileBrowser::menuRequested, this,
            [this](QMenu *entryMenu, const QStringList &paths) {
                if (!paths.isEmpty()) {
                    entryMenu->addAction(ui::icon(u"Download"_s), tr("Download to…"), this,
                                         [this, paths] { downloadTo(paths); });
                }
            });
    connect(m_queue, &TransferQueue::completed, this, [this](bool up, const QString &target) {
        if (up && target == m_browser->path()) {
            m_browser->refresh();
        }
    });
    connect(m_follow, &QToolButton::toggled, this, [this](bool on) {
        if (on && m_pane && !m_pane->view()->directory().isEmpty()) {
            m_browser->navigate(m_pane->view()->directory());
        }
    });
    connect(pane, &Pane::connectionChanged, this, &FilesPanel::bind);
    connect(pane->view(), &terminal::TerminalView::directoryChanged, this,
            [this](const QString &path) {
                updateFollow();
                if (m_follow->isChecked() && !path.isEmpty()) {
                    m_browser->navigate(path);
                }
            });
    updateFollow();
    // The panel opens where the terminal is, when the shell says so, or at home.
    m_browser->navigate(pane->view()->directory());
    bind();
}

void FilesPanel::bind()
{
    const core::SshConnection *connection = m_pane ? m_pane->sshConnection() : nullptr;
    core::Sftp *sftp = connection ? connection->sftp() : nullptr;
    m_source->setSftp(sftp);
    m_queue->setSftp(sftp);
}

void FilesPanel::updateFollow()
{
    const bool known = m_pane && !m_pane->view()->directory().isEmpty();
    m_follow->setEnabled(known);
    m_follow->setToolTip(known ? tr("Follow the terminal's folder")
                               : tr("Follow the terminal's folder: the shell does not report its "
                                    "folder (OSC 7). fish and many zsh setups do; bash does with "
                                    "a prompt that sends it."));
}

void FilesPanel::upload(const QStringList &paths)
{
    if (!paths.isEmpty() && !m_browser->path().isEmpty()) {
        m_queue->start(true, paths, m_browser->path(), m_browser->names(), window());
    }
}

void FilesPanel::downloadTo(const QStringList &paths)
{
    QString start = Settings::currentFiles().downloads;
    if (start.isEmpty() || !QDir(start).exists()) {
        start = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    }
    const QString folder = QFileDialog::getExistingDirectory(
        this, tr("Download to"), start.isEmpty() ? QDir::homePath() : start);
    if (!folder.isEmpty()) {
        m_queue->start(
            false, paths, folder,
            QDir(folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
            window());
    }
}

} // namespace app
