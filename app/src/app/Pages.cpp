#include "app/Pages.h"

#include "app/Pickers.h"
#include "app/Shortcuts.h"
#include "app/UnlockPage.h"
#include "core/Connector.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/TagColor.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QApplication>
#include <QDateTime>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// Puts widgets into a centred column.
QVBoxLayout *centredColumn(QWidget *page)
{
    auto *outer = new QVBoxLayout(page);
    outer->addStretch(1);
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    auto *column = new QVBoxLayout;
    column->setSpacing(ui::Theme::current()->px(0.6));
    row->addLayout(column, 0);
    row->addStretch(1);
    outer->addLayout(row);
    outer->addStretch(1);
    return column;
}

/// Draws an item's glyph on a rounded tile tinted with its colour, as the design system's page
/// glyph.
///
/// @param glyph The item icon.
/// @param colour The item's colour key; empty for the default.
/// @param size The tile's side in device-independent pixels.
QPixmap glyphTile(const QString &glyph, const QString &colour, int size)
{
    const ui::Roles &roles = ui::Theme::current()->roles();
    const QColor tint = ui::colorFromKey(colour).value_or(roles.onSurfaceVariant);
    const qreal ratio = qApp->devicePixelRatio();
    QPixmap tile(QSize(size, size) * ratio);
    tile.setDevicePixelRatio(ratio);
    tile.fill(Qt::transparent);
    QPainter painter(&tile);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(ui::mix(tint, 0.30F, roles.surface), 1));
    painter.setBrush(ui::mix(tint, 0.14F, roles.surface));
    const qreal radius = size * 0.22;
    painter.drawRoundedRect(QRectF(0.5, 0.5, size - 1.0, size - 1.0), radius, radius);
    const int icon = size / 2;
    itemIcon(glyph, colour)
        .paint(&painter, QRect((size - icon) / 2, (size - icon) / 2, icon, icon));
    return tile;
}

} // namespace

LaunchPage::LaunchPage(core::Library *library, Protector *protector, QWidget *parent)
    : QWidget(parent)
    , m_library(library)
    , m_main(new QWidget(this))
    , m_unlock(new UnlockPage(protector, this))
    , m_glyph(new QLabel(m_main))
    , m_title(new QLabel(m_main))
    , m_address(new QLabel(m_main))
    , m_collection(new QFrame(m_main))
    , m_collectionGlyph(new QLabel(m_collection))
    , m_collectionPath(new QLabel(m_collection))
    , m_description(new QLabel(m_main))
    , m_connect(new QPushButton(m_main))
    , m_edit(new QPushButton(tr("Edit"), m_main))
    , m_files(new QPushButton(tr("Files"), m_main))
    , m_openIn(new QWidget(m_main))
    , m_openInChoice(new ui::SegmentedControl(m_openIn))
    , m_hint(new QLabel(m_main))
{
    setProperty("page", true);
    setAttribute(Qt::WA_StyledBackground);
    const ui::Theme &theme = *ui::Theme::current();
    // A locked protected item shows its unlock form in place of the page.
    auto *layers = new QVBoxLayout(this);
    layers->setContentsMargins(0, 0, 0, 0);
    layers->addWidget(m_main);
    layers->addWidget(m_unlock);
    m_unlock->setVisible(false);
    QVBoxLayout *column = centredColumn(m_main);
    ui::setTextRole(m_title, ui::TextRole::PageTitle);
    ui::setTextRole(m_address, ui::TextRole::Hint);
    ui::setTextRole(m_hint, ui::TextRole::Hint);
    m_collection->setProperty("tagPill", true);
    auto *pill = new QHBoxLayout(m_collection);
    pill->setContentsMargins(theme.px(0.5), theme.px(0.1), theme.px(0.6), theme.px(0.1));
    pill->setSpacing(theme.px(0.3));
    pill->addWidget(m_collectionGlyph);
    pill->addWidget(m_collectionPath);
    auto *meta = new QHBoxLayout;
    meta->setSpacing(theme.px(0.5));
    meta->addStretch();
    meta->addWidget(m_address);
    meta->addWidget(m_collection);
    meta->addStretch();
    m_description->setWordWrap(true);
    m_description->setAlignment(Qt::AlignCenter);
    m_description->setMaximumWidth(theme.px(34));
    m_connect->setProperty("role", u"big"_s);
    m_edit->setIcon(ui::icon(u"Edit"_s));
    m_files->setIcon(ui::icon(u"Folder"_s));
    m_files->setToolTip(tr("Files over SFTP"));
    auto *actions = new QWidget(m_main);
    auto *actionsRow = new QHBoxLayout(actions);
    actionsRow->setContentsMargins(0, 0, 0, 0);
    actionsRow->addWidget(m_edit);
    actionsRow->addWidget(m_files);
    // The label of the choice is balanced by an empty space as wide on the other side, so that
    // the choice itself stays under the buttons.
    auto *openIn = new QHBoxLayout(m_openIn);
    openIn->setContentsMargins(0, 0, 0, 0);
    auto *openInLabel = new QLabel(tr("Open in"), m_openIn);
    ui::setTextRole(openInLabel, ui::TextRole::Hint);
    m_openInChoice->addOption(tr("Separate tabs"), false);
    m_openInChoice->addOption(tr("One tab, split"), true);
    auto *balance = new QWidget(m_openIn);
    balance->setFixedWidth(openInLabel->sizeHint().width());
    openIn->addWidget(openInLabel);
    openIn->addWidget(m_openInChoice);
    openIn->addWidget(balance);
    column->addWidget(m_glyph, 0, Qt::AlignHCenter);
    column->addWidget(m_title, 0, Qt::AlignHCenter);
    column->addLayout(meta);
    // The wrapped description takes the column's width, so that its height is measured for the
    // width it gets; it centres its text itself.
    column->addWidget(m_description);
    column->addSpacing(theme.px(0.5));
    for (QWidget *w : std::initializer_list<QWidget *>{m_connect, actions, m_openIn, m_hint}) {
        column->addWidget(w, 0, Qt::AlignHCenter);
    }

    connect(m_connect, &QPushButton::clicked, this, &LaunchPage::connectRequested);
    connect(m_edit, &QPushButton::clicked, this, &LaunchPage::editRequested);
    connect(m_files, &QPushButton::clicked, this, &LaunchPage::filesRequested);
    connect(m_openInChoice, &ui::SegmentedControl::changed, this, [this](const QVariant &value) {
        m_split = value.toBool();
        Q_EMIT splitChosen(m_split);
        refresh();
    });
    connect(m_library, &core::Library::changed, this, &LaunchPage::refresh);
    connect(ui::Theme::current(), &ui::Theme::changed, this, &LaunchPage::refresh);
}

void LaunchPage::showHost(const QString &id)
{
    m_hostId = id;
    m_collectionId.clear();
    refresh();
}

void LaunchPage::showCollection(const QString &id, bool split)
{
    m_collectionId = id;
    m_hostId.clear();
    m_split = split;
    m_openInChoice->setValue(split);
    refresh();
}

void LaunchPage::refresh()
{
    const ui::Theme &theme = *ui::Theme::current();
    QString lockedBy;
    if (const auto host = m_library->host(m_hostId)) {
        lockedBy = host->protection;
    } else if (const auto c = m_library->collection(m_collectionId); c && c->protection == c->id) {
        lockedBy = c->id;
    }
    const bool locked = !m_library->isUnlocked(lockedBy);
    m_main->setVisible(!locked);
    m_unlock->setVisible(locked);
    if (locked) {
        m_unlock->showItem(lockedBy);
        return;
    }
    QString glyph;
    QString colour;
    QString nameColour;
    if (const auto host = m_library->host(m_hostId)) {
        glyph = host->icon;
        colour = m_library->hostColor(*host);
        nameColour = host->color;
        m_title->setText(host->name);
        QString address = core::hostAddressText(*host, *m_library);
        if (host->protocol != core::Protocol::Serial) {
            address += host->protocol == core::Protocol::Ssh ? u" · SSH"_s : u" · Telnet"_s;
        }
        if (const auto jump = host->protocol == core::Protocol::Ssh
                                  ? m_library->host(host->jumpHostId)
                                  : std::nullopt) {
            address = tr("%1 · through %2").arg(address, jump->name);
        }
        m_address->setText(address);
        m_address->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        const auto collection = m_library->collection(host->collectionId);
        m_collection->setVisible(collection.has_value());
        if (collection) {
            // The pill takes the colour of the nearest coloured collection, as the host does.
            core::Host inCollection;
            inCollection.collectionId = collection->id;
            const QString pillColour = m_library->hostColor(inCollection);
            ui::setStyleProperty(m_collection, "tagColor", pillColour);
            const int size = theme.px(0.85);
            m_collectionGlyph->setPixmap(itemIcon(collection->icon, pillColour).pixmap(size, size));
            m_collectionPath->setText(m_library->collectionPath(collection->id));
        }
        m_description->setText(host->description);
        m_connect->setText(tr("Connect"));
        m_hint->setText(
            host->lastConnected > 0
                ? tr("Last connected %1")
                      .arg(QLocale().toString(QDateTime::fromMSecsSinceEpoch(host->lastConnected),
                                              QLocale::ShortFormat))
                : tr("Never connected"));
        m_openIn->setVisible(false);
        m_files->setVisible(host->protocol == core::Protocol::Ssh);
    } else if (const auto c = m_library->collection(m_collectionId)) {
        glyph = c->icon;
        colour = c->color;
        nameColour = c->color;
        const auto count = static_cast<int>(m_library->hostsIn(c->id).size());
        // Locked subcollections hide their hosts; Connect to all asks to unlock them first.
        const auto lockedCollections = static_cast<int>(
            std::ranges::count_if(m_library->lockedItemsIn(c->id), [this](const QString &item) {
                return m_library->collection(item).has_value();
            }));
        m_title->setText(c->name);
        const QString hosts = tr("%n hosts", nullptr, count);
        m_address->setText(c->protection == c->id ? hosts + u" · "_s + tr("Protected") : hosts);
        m_address->setFont(QFont());
        m_collection->setVisible(false);
        m_description->setText(c->description);
        m_connect->setText(tr("Connect to all (%1)").arg(count));
        m_connect->setEnabled(count > 0 || lockedCollections > 0);
        m_openIn->setVisible(true);
        m_files->setVisible(false);
        QString hint = m_split && count <= 4
                           ? tr("Up to four hosts share a tab; more open in separate tabs.")
                           : tr("Each host opens in its own tab.");
        if (!m_library->lockedItemsIn(c->id).isEmpty()) {
            hint += u' ' + tr("Locked protected items ask for their password or key first.");
        }
        if (lockedCollections > 0) {
            hint += u' ' + tr("%n locked collections are not counted.", nullptr, lockedCollections);
        }
        m_hint->setText(hint);
    } else {
        return;
    }
    m_connect->setEnabled(!m_hostId.isEmpty() || m_connect->isEnabled());
    m_connect->setIcon(ui::icon(u"Play"_s, ui::IconTone::OnPrimary));
    m_description->setVisible(!m_description->text().isEmpty());
    m_hint->setVisible(!m_hint->text().isEmpty());
    m_glyph->setPixmap(glyphTile(glyph, colour, theme.px(4.5)));
    // A record with its own colour shows its name in that colour.
    m_title->setStyleSheet(
        nameColour.isEmpty()
            ? QString()
            : u"color: %1;"_s.arg(ui::itemTextColor(nameColour, theme.roles(), false).name()));
}

StartPage::StartPage(QWidget *parent)
    : QWidget(parent)
    , m_title(new QLabel(this))
    , m_text(new QLabel(this))
    , m_quick(new QPushButton(this))
    , m_quickGlyph(new QLabel(m_quick))
    , m_newHost(new QPushButton(ui::icon(u"Add"_s), tr("New host"), this))
    , m_import(new QPushButton(ui::icon(u"Download"_s), tr("Import a Termnix export…"), this))
    , m_buttons(new QHBoxLayout)
{
    setProperty("page", true);
    setAttribute(Qt::WA_StyledBackground);
    const ui::Theme &theme = *ui::Theme::current();
    QVBoxLayout *column = centredColumn(this);
    auto *glyph = new QLabel(this);
    const int size = theme.px(2.5);
    glyph->setPixmap(ui::icon(u"Terminal"_s).pixmap(size, size));
    ui::setTextRole(m_text, ui::TextRole::Muted);
    m_text->setWordWrap(true);
    m_text->setAlignment(Qt::AlignCenter);
    // Wide enough for the sentence on one line in most languages; longer ones wrap.
    m_text->setMinimumWidth(theme.px(30));
    m_text->setMaximumWidth(theme.px(36));

    // Quick connect shows its shortcut as a key cap inside the button.
    m_quick->setProperty("role", u"primary"_s);
    auto *quick = new QHBoxLayout(m_quick);
    quick->setContentsMargins(theme.px(0.8), theme.px(0.35), theme.px(0.8), theme.px(0.35));
    quick->setSpacing(theme.px(0.4));
    auto *quickText = new QLabel(tr("Quick connect"), m_quick);
    auto *keys = new QLabel(m_quick);
    keys->setProperty("kbd", true);
    for (QLabel *label : {m_quickGlyph, quickText, keys}) {
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
        quick->addWidget(label, 0, Qt::AlignVCenter);
    }
    // The key cap shows the current keys with spaces between them, as "Ctrl Shift P".
    const auto showKeys = [this, keys, quick] {
        QString text = Shortcuts::current()->text(Action::QuickConnect);
        if (!text.endsWith(u"++")) {
            text.replace(u'+', u' ');
        }
        keys->setText(text);
        keys->setVisible(!text.isEmpty());
        m_quick->setMinimumSize(quick->sizeHint().width(), m_newHost->sizeHint().height());
    };
    showKeys();
    connect(Shortcuts::current(), &Shortcuts::changed, this, showKeys);

    m_buttons->addStretch();
    m_buttons->addWidget(m_newHost);
    m_buttons->addWidget(m_import);
    m_buttons->addStretch();
    column->addWidget(glyph, 0, Qt::AlignHCenter);
    column->addWidget(m_title, 0, Qt::AlignHCenter);
    column->addWidget(m_text);
    column->addLayout(m_buttons);
    connect(m_quick, &QPushButton::clicked, this, &StartPage::quickConnectRequested);
    connect(m_newHost, &QPushButton::clicked, this, &StartPage::newHostRequested);
    connect(m_import, &QPushButton::clicked, this, &StartPage::importRequested);
    setEmptyLibrary(false);
}

void StartPage::setEmptyLibrary(bool empty)
{
    // The welcome leads to the first host; the page without tabs to connecting.
    ui::setTextRole(m_title, empty ? ui::TextRole::PageTitle : ui::TextRole::SectionTitle);
    // Quick connect stands first, or after the two ways to fill an empty library. The buttons lie
    // between two stretches.
    m_buttons->removeWidget(m_quick);
    m_buttons->insertWidget(empty ? m_buttons->count() - 1 : 1, m_quick);
    ui::setStyleProperty(m_quick, "role", empty ? QString() : u"primary"_s);
    for (QLabel *label : m_quick->findChildren<QLabel *>()) {
        label->style()->unpolish(label);
        label->style()->polish(label);
    }
    const int size = ui::Theme::current()->px(1.0);
    m_quickGlyph->setPixmap(
        ui::icon(u"Search"_s, empty ? ui::IconTone::Idle : ui::IconTone::OnPrimary)
            .pixmap(size, size));
    m_import->setVisible(empty);
    ui::setStyleProperty(m_newHost, "role", empty ? u"primary"_s : QString());
    m_newHost->setIcon(ui::icon(u"Add"_s, empty ? ui::IconTone::OnPrimary : ui::IconTone::Idle));
    if (empty) {
        m_title->setText(tr("Welcome to Termnix"));
        m_text->setText(tr("Hosts, collections and credentials are stored on this computer, "
                           "encrypted. Nothing is synced."));
    } else {
        m_title->setText(tr("No open tabs"));
        m_text->setText(
            tr("Click a host or a collection in the sidebar, or connect to an address."));
    }
}

} // namespace app
