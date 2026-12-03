#include "app/FilesTab.h"

#include "app/FileBrowser.h"
#include "app/FileSource.h"
#include "app/Pickers.h"
#include "app/Prompts.h"
#include "app/Settings.h"
#include "app/Transfers.h"
#include "core/Connector.h"
#include "core/Library.h"
#include "core/SshConnection.h"
#include "ui/Icons.h"
#include "ui/PanelCorners.h"
#include "ui/Theme.h"

#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

FilesTab::FilesTab(core::Library *library, core::Host host, core::Sftp *shared, const QString &path,
                   QWidget *parent)
    : QWidget(parent)
    , m_library(library)
    , m_host(std::move(host))
    , m_localSource(new LocalSource(this))
    , m_remoteSource(new RemoteSource(this))
    , m_queue(new TransferQueue(this))
    , m_local(new FileBrowser(m_localSource, false, this))
    , m_remote(new FileBrowser(m_remoteSource, false, this))
    , m_bar(new QFrame(this))
    , m_barText(new QLabel(m_bar))
    , m_barAction(new QPushButton(m_bar))
{
    const ui::Theme &theme = *ui::Theme::current();
    // The message bar, the two sides and the transfers are panels on the window's background,
    // parted by gaps.
    const int gap = theme.px(0.4);
    setProperty("panelGround", true);
    setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(gap);

    m_bar->setProperty("bannerBar", u"info"_s);
    auto *bar = new QHBoxLayout(m_bar);
    bar->setContentsMargins(theme.px(1), theme.px(0.4), theme.px(1), theme.px(0.4));
    m_barText->setWordWrap(true);
    // It may show what a server says.
    m_barText->setTextFormat(Qt::PlainText);
    bar->addWidget(m_barText, 1);
    bar->addWidget(m_barAction);
    new ui::PanelCorners(m_bar);

    auto *sides = new QSplitter(Qt::Horizontal, this);
    sides->setProperty("panels", true);
    sides->setChildrenCollapsible(false);
    sides->addWidget(side(m_local, ui::icon(u"Laptop"_s), tr("This computer")));
    sides->addWidget(transferButtons());
    sides->addWidget(side(
        m_remote, itemIcon(m_host.icon, m_library ? m_library->hostColor(m_host) : m_host.color),
        m_host.name));

    // Both sides are equally wide until the line between them is dragged.
    sides->setStretchFactor(0, 1);
    sides->setStretchFactor(1, 0);
    sides->setStretchFactor(2, 1);
    sides->setSizes({QWIDGETSIZE_MAX / 2, sides->widget(1)->width(), QWIDGETSIZE_MAX / 2});

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(new TransferList(m_queue, false, scroll));
    scroll->setMinimumHeight(theme.px(6));
    scroll->setMaximumHeight(theme.px(11));
    scroll->setProperty("pane", u"list"_s);
    scroll->viewport()->setAutoFillBackground(false);
    new ui::PanelCorners(scroll);

    layout->addWidget(m_bar);
    layout->addWidget(sides, 1);
    layout->addWidget(scroll);

    // Items cross between the sides: dragged over, or from their menus.
    connect(m_local, &FileBrowser::dropped, this,
            [this](const QStringList &, const QStringList &remote) { download(remote); });
    connect(m_remote, &FileBrowser::dropped, this,
            [this](const QStringList &local, const QStringList &) { upload(local); });
    connect(m_local, &FileBrowser::fileActivated, this,
            [this](const QString &file) { upload({file}); });
    connect(m_remote, &FileBrowser::fileActivated, this,
            [this](const QString &file) { download({file}); });
    connect(m_local, &FileBrowser::menuRequested, this,
            [this](QMenu *menu, const QStringList &paths) {
                if (!paths.isEmpty() && m_remoteSource->isReady()) {
                    menu->addAction(ui::icon(u"Upload"_s), tr("Upload to %1").arg(m_remote->path()),
                                    this, [this, paths] { upload(paths); });
                }
            });
    connect(
        m_remote, &FileBrowser::menuRequested, this, [this](QMenu *menu, const QStringList &paths) {
            if (!paths.isEmpty()) {
                menu->addAction(ui::icon(u"Download"_s), tr("Download to %1").arg(m_local->path()),
                                this, [this, paths] { download(paths); });
            }
        });
    connect(m_queue, &TransferQueue::completed, this, [this](bool up, const QString &target) {
        FileBrowser *browser = up ? m_remote : m_local;
        if (browser->path() == target) {
            browser->refresh();
        }
    });
    connect(m_barAction, &QPushButton::clicked, this, &FilesTab::connectOwn);

    const QString downloads = Settings::currentFiles().downloads;
    m_local->navigate(!downloads.isEmpty() && QDir(downloads).exists() ? downloads
                                                                       : QDir::homePath());
    m_remote->navigate(path);
    if (shared) {
        bind(shared);
    } else {
        connectOwn();
    }
}

FilesTab::~FilesTab()
{
    // The sources let go of the connection before it goes.
    m_remoteSource->setSftp(nullptr);
    m_queue->setSftp(nullptr);
}

void FilesTab::upload(const QStringList &paths)
{
    if (m_remoteSource->isReady() && !m_remote->path().isEmpty()) {
        m_queue->start(true, paths, m_remote->path(), m_remote->names(), window());
    }
}

void FilesTab::download(const QStringList &paths)
{
    if (!m_local->path().isEmpty()) {
        m_queue->start(false, paths, m_local->path(), m_local->names(), window());
    }
}

QWidget *FilesTab::transferButtons()
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *box = new QWidget(this);
    auto *column = new QVBoxLayout(box);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(theme.px(0.5));
    column->addStretch();
    const auto add = [&](const QString &glyph, const QString &text, const QString &tip) {
        auto *button = new QToolButton(box);
        button->setIcon(ui::icon(glyph));
        button->setText(text);
        button->setToolTip(tip);
        button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        button->setIconSize(QSize(theme.px(1.25), theme.px(1.25)));
        button->setFont(theme.font(ui::TextRole::Hint));
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        button->setEnabled(false);
        column->addWidget(button);
        return button;
    };
    auto *up = add(u"Upload"_s, tr("Upload"), tr("Upload the chosen items of this computer"));
    up->setObjectName(u"uploadButton"_s);
    auto *down = add(u"Download"_s, tr("Download"), tr("Download the chosen items of the host"));
    down->setObjectName(u"downloadButton"_s);
    column->addStretch();
    const auto refresh = [this, up, down] {
        const bool ready = m_remoteSource->isReady();
        up->setEnabled(ready && !m_local->selectedPaths().isEmpty());
        down->setEnabled(ready && !m_remote->selectedPaths().isEmpty());
    };
    for (const FileBrowser *browser : {m_local, m_remote}) {
        connect(browser, &FileBrowser::selectionChanged, box, refresh);
    }
    connect(m_remoteSource, &FileSource::readyChanged, box, refresh);
    connect(up, &QToolButton::clicked, this, [this] { upload(m_local->selectedPaths()); });
    connect(down, &QToolButton::clicked, this, [this] { download(m_remote->selectedPaths()); });
    box->setFixedWidth(box->sizeHint().width());
    return box;
}

QWidget *FilesTab::side(FileBrowser *browser, const QIcon &icon, const QString &title)
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *box = new QWidget(this);
    box->setProperty("pane", u"list"_s);
    box->setAttribute(Qt::WA_StyledBackground);
    auto *column = new QVBoxLayout(box);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    auto *header = new QWidget(box);
    header->setProperty("sessionHeader", true);
    header->setAttribute(Qt::WA_StyledBackground);
    auto *head = new QHBoxLayout(header);
    head->setContentsMargins(theme.px(0.75), theme.px(0.25), theme.px(0.5), theme.px(0.25));
    head->setSpacing(theme.px(0.4));
    auto *glyph = new QLabel(header);
    const int size = theme.px(1.0);
    const auto showGlyph = [glyph, icon, size] { glyph->setPixmap(icon.pixmap(size, size)); };
    showGlyph();
    connect(ui::Theme::current(), &ui::Theme::changed, glyph, showGlyph);
    auto *name = new QLabel(title, header);
    ui::setTextRole(name, ui::TextRole::Label);
    auto *add = new QToolButton(header);
    add->setIcon(ui::icon(u"FolderAdd"_s));
    add->setToolTip(tr("New folder"));
    auto *hidden = new QToolButton(header);
    hidden->setToolTip(tr("Show hidden files"));
    hidden->setCheckable(true);
    const bool showHidden = Settings::currentFiles().showHidden;
    hidden->setChecked(showHidden);
    hidden->setIcon(ui::icon(showHidden ? u"Show"_s : u"Hide"_s));
    head->addWidget(glyph);
    head->addWidget(name, 1);
    head->addWidget(add);
    head->addWidget(hidden);
    column->addWidget(header);
    column->addWidget(browser, 1);
    connect(add, &QToolButton::clicked, browser, &FileBrowser::newFolder);
    connect(hidden, &QToolButton::toggled, browser, [browser, hidden](bool on) {
        browser->setShowHidden(on);
        hidden->setIcon(ui::icon(on ? u"Show"_s : u"Hide"_s));
    });
    new ui::PanelCorners(box);
    return box;
}

core::Sftp *FilesTab::sharedSftp() const
{
    return m_own ? nullptr : m_sftp.data();
}

void FilesTab::connectOwn()
{
    if (!m_library) {
        return;
    }
    m_remoteSource->setSftp(nullptr);
    m_queue->setSftp(nullptr);
    // Jump hosts that cannot be used stop the connection; it never goes directly instead.
    m_blocked = core::jumpChain(m_host, *m_library).error;
    m_own = m_blocked.isEmpty()
                ? core::makeFilesConnection(m_host, *m_library,
                                            {.timeout = Settings::currentConnection().timeout})
                : nullptr;
    if (!m_own) {
        m_sftp = nullptr;
        updateState();
        return;
    }
    m_own->setPrompter([this](const core::Prompt &prompt, core::PromptReply reply) {
        askInDialog(prompt, m_library, m_host.id, this, std::move(reply));
    });
    connect(m_own.get(), &core::SshConnection::touchRequired, this, [this](bool waiting) {
        m_touch = waiting;
        updateState();
    });
    bind(m_own->sftp());
    m_own->open();
}

void FilesTab::bind(core::Sftp *sftp)
{
    m_sftp = sftp;
    m_remoteSource->setSftp(sftp);
    m_queue->setSftp(sftp);
    connect(sftp->connection(), &core::Connection::stateChanged, this,
            [this](core::Connection::State, const QString &message) {
                m_error = message;
                updateState();
            });
    connect(sftp, &QObject::destroyed, this, &FilesTab::updateState);
    updateState();
}

void FilesTab::updateState()
{
    const core::Connection *connection = m_sftp ? m_sftp->connection() : nullptr;
    const core::Connection::State state =
        connection ? connection->state() : core::Connection::State::Closed;
    QString text;
    QString kind = u"info"_s;
    QString action;
    if (!connection && !m_blocked.isEmpty()) {
        m_state = Pane::State::Failed;
        text = m_blocked;
        kind = u"true"_s;
        action = tr("Try again");
    } else {
        switch (state) {
        case core::Connection::State::Idle:
        case core::Connection::State::Connecting:
            m_state = m_touch ? Pane::State::Waiting : Pane::State::Connecting;
            text = m_touch ? tr("Touch your security key to sign in to %1.").arg(m_host.name)
                           : tr("Connecting to %1…").arg(m_host.name);
            break;
        case core::Connection::State::Connected:
            m_state = Pane::State::Connected;
            break;
        case core::Connection::State::Failed:
            m_state = Pane::State::Failed;
            text = tr("The connection failed: %1").arg(m_error);
            kind = u"true"_s;
            action = tr("Try again");
            break;
        case core::Connection::State::Closed:
            m_state = Pane::State::Closed;
            text = tr("The connection closed.");
            action = tr("Connect again");
            break;
        }
    }
    m_bar->setProperty("bannerBar", kind);
    m_bar->style()->unpolish(m_bar);
    m_bar->style()->polish(m_bar);
    m_barText->setText(text);
    m_barAction->setText(action);
    m_barAction->setVisible(!action.isEmpty());
    m_bar->setVisible(!text.isEmpty());
    Q_EMIT changed();
}

QString FilesTab::title() const
{
    return tr("%1 · Files").arg(m_host.name);
}

QIcon FilesTab::icon() const
{
    return itemIcon(m_host.icon, m_library ? m_library->hostColor(m_host) : m_host.color);
}

} // namespace app
