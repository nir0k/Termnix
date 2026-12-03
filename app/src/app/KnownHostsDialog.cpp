#include "app/KnownHostsDialog.h"

#include "app/Confirm.h"
#include "app/FormParts.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QDateTime>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// Returns where a key belongs as the list shows it: the address, with the port when not 22.
QString placeText(const core::HostKey &key)
{
    return key.port == 22 ? key.address : key.address + u':' + QString::number(key.port);
}

/// Returns the names of the SSH hosts that connect to a key's address and port.
QStringList hostsOf(const core::Library &library, const core::HostKey &key)
{
    QStringList names;
    for (const core::Host &h : library.hosts()) {
        if (h.protocol == core::Protocol::Ssh && h.port == key.port &&
            core::hostKeyAddress(h.address) == key.address) {
            names.append(h.name);
        }
    }
    return names;
}

} // namespace

KnownHostsDialog::KnownHostsDialog(core::Library *library, QWidget *parent)
    : QDialog(parent)
    , m_library(library)
    , m_search(new QLineEdit(this))
    , m_locked(new QLabel(this))
{
    const ui::Theme &theme = *ui::Theme::current();
    setWindowTitle(tr("Known hosts"));
    setMinimumSize(theme.px(48), theme.px(28));
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(theme.px(0.6));
    auto *text = new QLabel(tr("Keys of the servers you trusted. A changed key stops the "
                               "connection with a warning; remove a key to be asked about the "
                               "server's key again."),
                            this);
    text->setWordWrap(true);
    ui::setTextRole(text, ui::TextRole::Muted);
    m_search->setPlaceholderText(tr("Search by address, host or fingerprint"));
    m_search->setClearButtonEnabled(true);
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *list = new QWidget(scroll);
    m_rows = new QVBoxLayout(list);
    m_rows->setContentsMargins(0, 0, 0, 0);
    m_rows->addStretch(1);
    scroll->setWidget(list);
    m_locked->setWordWrap(true);
    ui::setTextRole(m_locked, ui::TextRole::Hint);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    layout->addWidget(text);
    layout->addWidget(m_search);
    layout->addWidget(scroll, 1);
    layout->addWidget(m_locked);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_search, &QLineEdit::textChanged, this, &KnownHostsDialog::rebuild);
    connect(m_library, &core::Library::changed, this, &KnownHostsDialog::rebuild);
    rebuild();
}

void KnownHostsDialog::rebuild()
{
    if (m_content) {
        m_content->hide();
        m_content->deleteLater();
    }
    const ui::Theme &theme = *ui::Theme::current();
    m_content = new QWidget;
    auto *column = new QVBoxLayout(m_content);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(theme.px(0.2));
    const QString search = m_search->text().trimmed();
    const int glyph = theme.px(1.25);
    int shown = 0;
    for (const core::HostKey &key : m_library->hostKeys()) {
        const QString place = placeText(key);
        const QStringList hosts = hostsOf(*m_library, key);
        const QString fingerprint = core::hostKeyFingerprint(key);
        if (!search.isEmpty() && !place.contains(search, Qt::CaseInsensitive) &&
            !hosts.join(u'\n').contains(search, Qt::CaseInsensitive) &&
            !fingerprint.contains(search, Qt::CaseInsensitive)) {
            continue;
        }
        ++shown;
        auto *row = new QWidget(m_content);
        row->setObjectName(u"hostKeyRow"_s);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, theme.px(0.3), theme.px(0.3), theme.px(0.3));
        rowLayout->setSpacing(theme.px(0.6));
        auto *icon = new QLabel(row);
        icon->setPixmap(
            ui::icon(key.protection.isEmpty() ? u"Key"_s : u"Lock"_s).pixmap(glyph, glyph));
        if (!key.protection.isEmpty()) {
            icon->setToolTip(tr("Kept in a protected item"));
        }
        auto *texts = new QVBoxLayout;
        texts->setSpacing(0);
        QString title = place;
        if (!hosts.isEmpty()) {
            title += u" · "_s + hosts.join(u", "_s);
        }
        auto *name = new QLabel(title, row);
        name->setTextFormat(Qt::PlainText);
        name->setWordWrap(true);
        auto *detail = new QLabel(keyTypeText(key.type) + u' ' + fingerprint, row);
        detail->setTextFormat(Qt::PlainText);
        detail->setTextInteractionFlags(Qt::TextSelectableByMouse);
        ui::setTextRole(detail, ui::TextRole::Hint);
        texts->addWidget(name);
        texts->addWidget(detail);
        auto *added =
            new QLabel(tr("added %1")
                           .arg(QLocale().toString(QDateTime::fromMSecsSinceEpoch(key.added).date(),
                                                   QLocale::ShortFormat)),
                       row);
        ui::setTextRole(added, ui::TextRole::Hint);
        auto *removeButton = new QPushButton(tr("Remove"), row);
        removeButton->setFlat(true);
        rowLayout->addWidget(icon);
        rowLayout->addLayout(texts, 1);
        rowLayout->addWidget(added);
        rowLayout->addWidget(removeButton);
        column->addWidget(row);
        connect(removeButton, &QPushButton::clicked, this,
                [this, id = key.id, place] { remove(id, place); });
    }
    if (shown == 0) {
        auto *none = new QLabel(m_library->hostKeys().isEmpty() ? tr("No server keys are trusted "
                                                                     "yet.")
                                                                : tr("Nothing matches."),
                                m_content);
        ui::setTextRole(none, ui::TextRole::Muted);
        column->addWidget(none);
    }
    m_rows->insertWidget(0, m_content);
    const int locked = m_library->lockedHostKeys();
    m_locked->setText(tr("%n more keys are kept in locked protected items.", nullptr, locked));
    m_locked->setVisible(locked > 0);
}

void KnownHostsDialog::remove(const QString &id, const QString &place)
{
    if (!confirm(this,
                 {.title = tr("Remove host key"),
                  .text = tr("Remove the trusted key of %1? The next connection asks to trust "
                             "the server's key again.")
                              .arg(place),
                  .accept = tr("Remove")})) {
        return;
    }
    if (auto removed = m_library->removeHostKey(id); !removed) {
        QMessageBox::warning(this, tr("Remove host key"), removed.error().message);
    }
}

} // namespace app
