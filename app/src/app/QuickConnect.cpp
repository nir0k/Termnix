#include "app/QuickConnect.h"

#include "app/Pickers.h"
#include "app/Settings.h"
#include "app/Shortcuts.h"
#include "app/WordMatch.h"
#include "core/Connector.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QRegularExpression>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <utility>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// The kinds of entries.
enum Entry { HostEntry = 1, SshEntry, TelnetEntry, SftpEntry, NewHostEntry, FilesModeEntry };

} // namespace

QuickConnect::QuickConnect(core::Library *library, bool files, QWidget *parent)
    : QFrame(parent, Qt::Popup)
    , m_library(library)
    , m_search(new QLineEdit(this))
    , m_list(new QListWidget(this))
    , m_hint(new QLabel(this))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setProperty("popup", true);
    const ui::Theme &theme = *ui::Theme::current();
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(theme.px(0.6), theme.px(0.6), theme.px(0.6), theme.px(0.6));
    m_search->setProperty("search", true);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setProperty("popupList", true);
    // Long names lose their middle instead of widening the list.
    m_list->setTextElideMode(Qt::ElideMiddle);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    ui::setTextRole(m_hint, ui::TextRole::Hint);
    layout->addWidget(m_search);
    layout->addWidget(m_list, 1);
    layout->addWidget(m_hint);
    m_search->installEventFilter(this);
    connect(m_search, &QLineEdit::textChanged, this, &QuickConnect::fill);
    connect(m_list, &QListWidget::itemActivated, this,
            [this](QListWidgetItem *item) { activate(m_list->row(item)); });
    connect(m_list, &QListWidget::itemClicked, this,
            [this](QListWidgetItem *item) { activate(m_list->row(item)); });
    setFilesMode(files);
}

void QuickConnect::setFilesMode(bool files)
{
    m_files = files;
    m_search->setPlaceholderText(files ? tr("Open the files of a host, or type user@host:port")
                                       : tr("Search hosts, or type user@host:port"));
    m_hint->setText(files ? tr("Enter opens the files · Esc closes")
                          : tr("Enter connects · Ctrl+S saves the address as a host · Esc closes"));
    fill();
}

void QuickConnect::open(QWidget *window)
{
    const ui::Theme &theme = *ui::Theme::current();
    const int width = std::min(theme.px(38), window->width() - theme.px(2));
    resize(width, theme.px(24));
    const QPoint top = window->mapToGlobal(QPoint((window->width() - width) / 2, theme.px(3.5)));
    move(top);
    show();
    m_search->setFocus();
}

std::optional<core::Host> QuickConnect::parseAddress(const QString &text, core::Protocol protocol)
{
    static const QRegularExpression re(
        u"^(?:([^@\\s]+)@)?([A-Za-z0-9._-]+|\\[[0-9A-Fa-f:]+\\])(?::(\\d{1,5}))?$"_s);
    const QRegularExpressionMatch match = re.match(text.trimmed());
    if (!match.hasMatch()) {
        return std::nullopt;
    }
    core::Host host;
    host.protocol = protocol;
    host.credentials.user = match.captured(1);
    host.address = match.captured(2);
    const int standard = protocol == core::Protocol::Telnet ? 23 : 22;
    host.port = match.captured(3).isEmpty() ? standard : match.captured(3).toInt();
    if (host.port < 1 || host.port > 65535) {
        return std::nullopt;
    }
    host.name = host.credentials.user.isEmpty() ? host.address
                                                : host.credentials.user + u'@' + host.address;
    host.icon = u"Terminal"_s;
    return host;
}

std::optional<core::Host> QuickConnect::typedHost(const QString &text, core::Protocol protocol)
{
    std::optional<core::Host> host = parseAddress(text, protocol);
    if (host && host->credentials.user.isEmpty()) {
        host->credentials.user = Settings::currentConnection().user;
    }
    if (host && protocol == core::Protocol::Ssh) {
        host->keepAlive = Settings::currentConnection().keepAlive;
    }
    return host;
}

void QuickConnect::fill()
{
    m_list->clear();
    const QString text = m_search->text().trimmed();
    const QSize row(1, ui::Theme::current()->px(2.1));
    const auto add = [this, row](const QIcon &icon, const QString &label, int kind,
                                 const QString &value) {
        auto *item = new QListWidgetItem(icon, label, m_list);
        item->setSizeHint(row);
        item->setToolTip(label);
        item->setData(Qt::UserRole, kind);
        item->setData(Qt::UserRole + 1, value);
    };
    if (!text.isEmpty() && parseAddress(text, core::Protocol::Ssh)) {
        if (!m_files) {
            add(ui::icon(u"Terminal"_s), tr("ssh %1").arg(text), SshEntry, text);
            add(ui::icon(u"Terminal"_s), tr("telnet %1").arg(text), TelnetEntry, text);
        }
        add(ui::icon(u"Folder"_s), tr("sftp %1").arg(text), SftpEntry, text);
    }
    // The hosts connected to last come first.
    QList<core::Host> hosts = m_library->hosts();
    std::ranges::stable_sort(hosts, std::ranges::greater{}, &core::Host::lastConnected);
    for (const core::Host &h : std::as_const(hosts)) {
        if (m_files && h.protocol != core::Protocol::Ssh) {
            continue;
        }
        const QString path = m_library->collectionPath(h.collectionId);
        if (!wordsMatch(text, {h.name, h.address, core::hostUser(h, *m_library), path})) {
            continue;
        }
        add(itemIcon(h.icon, m_library->hostColor(h)),
            path.isEmpty() ? h.name : h.name + u"  ·  "_s + path, HostEntry, h.id);
    }
    // Enter takes the first host or address; with neither, nothing is chosen beforehand.
    const bool found = m_list->count() > 0;
    if (!m_files) {
        add(ui::icon(u"Folder"_s),
            tr("Open SFTP to…") + u"   "_s + Shortcuts::current()->text(Action::OpenFiles),
            FilesModeEntry, QString());
        add(ui::icon(u"Add"_s), tr("New host…"), NewHostEntry, QString());
    }
    m_list->setCurrentRow(found ? 0 : -1);
}

void QuickConnect::activate(int row)
{
    const QListWidgetItem *item = m_list->item(row);
    if (!item) {
        return;
    }
    const int kind = item->data(Qt::UserRole).toInt();
    const QString value = item->data(Qt::UserRole + 1).toString();
    if (kind == FilesModeEntry) {
        setFilesMode(true);
        m_search->setFocus();
        return;
    }
    if (kind == HostEntry) {
        if (m_files) {
            Q_EMIT filesHostChosen(value);
        } else {
            Q_EMIT hostChosen(value);
        }
    } else if (kind == SftpEntry) {
        if (const auto host = typedHost(value, core::Protocol::Ssh)) {
            Q_EMIT filesAddressChosen(*host);
        }
    } else if (kind == NewHostEntry) {
        Q_EMIT newHostRequested();
    } else if (const auto host = typedHost(value, kind == TelnetEntry ? core::Protocol::Telnet
                                                                      : core::Protocol::Ssh)) {
        Q_EMIT addressChosen(*host);
    }
    close();
}

bool QuickConnect::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_search && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        const int count = m_list->count();
        switch (key->key()) {
        case Qt::Key_Down:
            m_list->setCurrentRow(std::min(m_list->currentRow() + 1, count - 1));
            return true;
        case Qt::Key_Up:
            m_list->setCurrentRow(std::max(m_list->currentRow() - 1, 0));
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            activate(m_list->currentRow());
            return true;
        case Qt::Key_S:
            if (key->modifiers() & Qt::ControlModifier) {
                if (const auto host = typedHost(m_search->text(), core::Protocol::Ssh)) {
                    Q_EMIT saveRequested(*host);
                    close();
                }
                return true;
            }
            break;
        default:
            break;
        }
    }
    return QFrame::eventFilter(watched, event);
}

} // namespace app
