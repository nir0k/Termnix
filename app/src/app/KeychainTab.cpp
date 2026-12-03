#include "app/KeychainTab.h"

#include "app/Confirm.h"
#include "app/FormParts.h"
#include "app/IdentityEditor.h"
#include "app/KeyDialogs.h"
#include "app/KeyImportDialog.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QScrollArea>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>

// The keychain's list, the editor of an identity and the ways to add keys. The pages of identities
// and keys, with the actions of their buttons, are in KeychainPages.cpp.

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// The data of a list row beside its name (Qt::DisplayRole).
enum Role { IdRole = Qt::UserRole, SubtitleRole, GlyphRole };

/// The ways to add a key, offered by the add button's menu.
enum AddKey { GenerateKey, ImportKey, ImportSecurityKey };

/// Draws a keychain row: the glyph, the name, and below it a muted line about the record.
class RowDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    /// Draws the row in the theme's colours: highlighted when chosen or under the pointer.
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        const ui::Theme &theme = *ui::Theme::current();
        const ui::Roles &r = theme.roles();
        const bool selected = (option.state & QStyle::State_Selected) != 0;
        const bool hovered = (option.state & QStyle::State_MouseOver) != 0;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect rect = option.rect;
        if (selected || hovered) {
            const qreal radius = theme.px(0.4);
            painter->setPen(Qt::NoPen);
            painter->setBrush(selected ? r.primaryContainer
                                       : ui::mix(r.onSurface, 0.08F, r.surface));
            painter->drawRoundedRect(rect.adjusted(0, 1, 0, -1), radius, radius);
        }
        const int pad = theme.px(0.6);
        const int iconSize = theme.px(1.25);
        const QRect iconRect(rect.left() + pad, rect.center().y() - (iconSize / 2), iconSize,
                             iconSize);
        ui::icon(index.data(GlyphRole).toString()).paint(painter, iconRect);
        const int left = iconRect.right() + pad;
        const int width = rect.right() - pad - left;
        const QFont nameFont = theme.font(ui::TextRole::Body);
        const QFont subtitleFont = theme.font(ui::TextRole::Hint);
        const int nameHeight = QFontMetrics(nameFont).height();
        const int subtitleHeight = QFontMetrics(subtitleFont).height();
        const int top = rect.center().y() - ((nameHeight + subtitleHeight) / 2);
        painter->setFont(nameFont);
        painter->setPen(selected ? r.onPrimaryContainer : r.onSurface);
        painter->drawText(
            QRect(left, top, width, nameHeight), Qt::AlignLeft | Qt::AlignVCenter,
            painter->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, width));
        painter->setFont(subtitleFont);
        painter->setPen(selected ? r.onPrimaryContainer : r.onSurfaceVariant);
        painter->drawText(QRect(left, top + nameHeight, width, subtitleHeight),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          painter->fontMetrics().elidedText(index.data(SubtitleRole).toString(),
                                                            Qt::ElideRight, width));
        painter->restore();
    }

    /// Fits two lines of text and some room around them.
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex & /*index*/) const override
    {
        const ui::Theme &theme = *ui::Theme::current();
        const int height = QFontMetrics(theme.font(ui::TextRole::Body)).height() +
                           QFontMetrics(theme.font(ui::TextRole::Hint)).height() + theme.px(0.9);
        return {option.rect.width(), height};
    }
};

/// Returns the sign-in method of an identity in words for its row, in lower case.
QString methodText(core::AuthMethod method)
{
    switch (method) {
    case core::AuthMethod::Key:
        return KeychainTab::tr("private key");
    case core::AuthMethod::Certificate:
        return KeychainTab::tr("certificate");
    case core::AuthMethod::Password:
        break;
    }
    return KeychainTab::tr("password");
}

} // namespace

KeychainTab::KeychainTab(core::Library *library, QWidget *parent)
    : QWidget(parent)
    , m_library(library)
    , m_kindChoice(new ui::SegmentedControl(this))
    , m_search(new QLineEdit(this))
    , m_list(new QListWidget(this))
    , m_add(new QToolButton(this))
    , m_keyMenu(new QMenu(this))
    , m_detail(new QScrollArea(this))
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *splitter = new QSplitter(this);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(1);
    outer->addWidget(splitter);

    auto *listPane = new QWidget(splitter);
    listPane->setProperty("pane", u"list"_s);
    listPane->setAttribute(Qt::WA_StyledBackground);
    auto *listLayout = new QVBoxLayout(listPane);
    listLayout->setContentsMargins(theme.px(0.75), theme.px(0.75), theme.px(0.75), theme.px(0.5));
    listLayout->setSpacing(theme.px(0.6));
    auto *head = new QHBoxLayout;
    auto *glyph = new QLabel(listPane);
    const int glyphSize = theme.px(1.25);
    glyph->setPixmap(ui::icon(u"Key"_s).pixmap(glyphSize, glyphSize));
    auto *title = new QLabel(tr("Keychain"), listPane);
    ui::setTextRole(title, ui::TextRole::SectionTitle);
    m_add->setIcon(ui::icon(u"Add"_s, ui::IconTone::Primary));
    m_add->setIconSize(QSize(glyphSize, glyphSize));
    head->addWidget(glyph);
    head->addWidget(title, 1);
    head->addWidget(m_add);
    listLayout->addLayout(head);
    m_kindChoice->addOption(tr("Identities"), static_cast<int>(Kind::Identities));
    m_kindChoice->addOption(tr("Keys"), static_cast<int>(Kind::Keys));
    m_kindChoice->setValue(static_cast<int>(Kind::Identities));
    listLayout->addWidget(m_kindChoice);
    m_search->setPlaceholderText(tr("Search the keychain"));
    m_search->setProperty("search", true);
    m_search->setClearButtonEnabled(true);
    listLayout->addWidget(m_search);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setItemDelegate(new RowDelegate(m_list));
    m_list->setMouseTracking(true);
    m_list->viewport()->setAttribute(Qt::WA_Hover);
    m_list->setUniformItemSizes(true);
    listLayout->addWidget(m_list, 1);

    m_detail->setWidgetResizable(true);
    m_detail->setFrameShape(QFrame::NoFrame);
    m_detail->setProperty("page", true);
    splitter->addWidget(listPane);
    splitter->addWidget(m_detail);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({theme.px(19), theme.px(40)});

    m_keyMenu->addAction(ui::icon(u"Key"_s), tr("Generate…"), this,
                         [this] { addKeys(GenerateKey); });
    m_keyMenu->addAction(ui::icon(u"Download"_s), tr("Import…"), this,
                         [this] { addKeys(ImportKey); });
    m_keyMenu->addAction(ui::icon(u"UsbDrive"_s), tr("Import from a security key…"), this,
                         [this] { addKeys(ImportSecurityKey); });

    connect(m_add, &QToolButton::clicked, this, [this] {
        if (m_kind == Kind::Identities && leaveEditor()) {
            editIdentity(core::Identity{});
        }
    });
    connect(m_kindChoice, &ui::SegmentedControl::changed, this, [this](const QVariant &value) {
        if (leaveEditor()) {
            showRecord(static_cast<Kind>(value.toInt()), {});
        } else {
            m_kindChoice->setValue(static_cast<int>(m_kind));
        }
    });
    connect(m_search, &QLineEdit::textChanged, this, &KeychainTab::rebuild);
    connect(m_list, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
        if (m_rebuilding || !item) {
            return;
        }
        if (hasUnsavedChanges()) {
            // The list is still handling the click or the key: the question waits until it is done.
            QMetaObject::invokeMethod(this, &KeychainTab::followRow, Qt::QueuedConnection);
        } else {
            followRow();
        }
    });
    connect(m_library, &core::Library::changed, this, &KeychainTab::rebuild);
    connect(ui::Theme::current(), &ui::Theme::changed, this, [this] {
        m_list->viewport()->update();
        if (!m_editor) {
            showDetail();
        }
    });
    updateAddButton();
    rebuild();
}

void KeychainTab::showRecord(Kind kind, const QString &id)
{
    m_kind = kind;
    m_kindChoice->setValue(static_cast<int>(kind));
    m_selected = id;
    m_editor = nullptr;
    updateAddButton();
    rebuild();
}

bool KeychainTab::hasUnsavedChanges() const
{
    return m_editor && m_editor->hasUnsavedChanges();
}

bool KeychainTab::leaveEditor()
{
    if (hasUnsavedChanges() &&
        !confirm(this, {.title = tr("Unsaved changes"),
                        .text = tr("The identity has unsaved changes. Leave it without saving?"),
                        .accept = tr("Leave"),
                        .warning = true})) {
        return false;
    }
    m_editor = nullptr;
    return true;
}

void KeychainTab::followRow()
{
    const QListWidgetItem *item = m_list->currentItem();
    const QString id = item ? item->data(IdRole).toString() : QString();
    // Nothing to follow: the row went, or an earlier question has been answered.
    if (id.isEmpty() || (id == m_selected && m_editor)) {
        return;
    }
    if (leaveEditor()) {
        m_selected = id;
        showDetail();
        return;
    }
    // Back to the row of the identity that stays.
    m_rebuilding = true;
    for (int i = 0; i < m_list->count(); ++i) {
        if (m_list->item(i)->data(IdRole).toString() == m_selected) {
            m_list->setCurrentRow(i);
        }
    }
    m_rebuilding = false;
}

void KeychainTab::updateAddButton()
{
    const bool keys = m_kind == Kind::Keys;
    m_add->setMenu(keys ? m_keyMenu : nullptr);
    m_add->setPopupMode(keys ? QToolButton::InstantPopup : QToolButton::DelayedPopup);
    m_add->setToolTip(keys ? tr("Generate or import a key") : tr("New identity"));
}

void KeychainTab::rebuild()
{
    m_rebuilding = true;
    m_list->clear();
    const QString filter = m_search->text().trimmed();
    const auto matches = [&](const QStringList &texts) {
        return filter.isEmpty() || std::ranges::any_of(texts, [&](const QString &t) {
                   return t.contains(filter, Qt::CaseInsensitive);
               });
    };
    const auto addRow = [this](const QString &id, const QString &name, const QString &subtitle,
                               const QString &glyph) {
        auto *item = new QListWidgetItem(name, m_list);
        item->setData(IdRole, id);
        item->setData(SubtitleRole, subtitle);
        item->setData(GlyphRole, glyph);
        item->setToolTip(name);
    };
    if (m_kind == Kind::Identities) {
        for (const core::Identity &i : m_library->identities()) {
            if (!matches({i.name, i.credentials.user})) {
                continue;
            }
            const auto hosts = static_cast<int>(m_library->hostsUsingIdentity(i.id).size());
            QStringList parts{methodText(i.credentials.method), tr("%n hosts", nullptr, hosts)};
            if (!i.credentials.user.isEmpty()) {
                parts.prepend(i.credentials.user);
            }
            addRow(i.id, i.name, parts.join(u" · "_s), u"Profile"_s);
        }
    } else {
        for (const core::Key &k : m_library->keys()) {
            if (!matches({k.name, k.type})) {
                continue;
            }
            const auto hosts = static_cast<int>(m_library->hostsUsingKey(k.id).size());
            addRow(k.id, k.name,
                   keyTypeText(k.type) + u" · "_s +
                       (hosts > 0 ? tr("used by %n hosts", nullptr, hosts) : tr("not used")),
                   keyGlyph(k.type));
        }
    }
    m_kindChoice->setOptionText(
        static_cast<int>(Kind::Identities),
        tr("Identities %1").arg(QLocale().toString(m_library->identities().size())));
    m_kindChoice->setOptionText(static_cast<int>(Kind::Keys),
                                tr("Keys %1").arg(QLocale().toString(m_library->keys().size())));
    // The chosen record stays chosen; when it is gone, the first one is.
    int row = 0;
    for (int i = 0; i < m_list->count(); ++i) {
        if (m_list->item(i)->data(IdRole).toString() == m_selected) {
            row = i;
        }
    }
    if (m_list->count() > 0) {
        m_list->setCurrentRow(row);
        m_selected = m_list->item(row)->data(IdRole).toString();
    } else if (!filter.isEmpty()) {
        m_selected.clear();
    }
    m_rebuilding = false;
    if (!m_editor) {
        showDetail();
    }
}

void KeychainTab::setDetail(QWidget *page)
{
    if (QWidget *old = m_detail->takeWidget()) {
        old->hide();
        old->deleteLater();
    }
    m_detail->setWidget(page);
}

void KeychainTab::showDetail()
{
    if (m_kind == Kind::Identities) {
        if (const auto identity = m_library->identity(m_selected)) {
            setDetail(identityPage(*identity));
            return;
        }
    } else if (const auto key = m_library->key(m_selected)) {
        setDetail(keyPage(*key));
        return;
    }
    auto *page = new QWidget;
    page->setProperty("page", true);
    auto *layout = new QVBoxLayout(page);
    auto *empty = new ui::EmptyState(page);
    layout->addWidget(empty);
    if (!m_search->text().trimmed().isEmpty()) {
        empty->setContent(u"Search"_s, tr("Nothing found"), tr("Try another word."));
    } else if (m_kind == Kind::Identities) {
        empty->setContent(u"Profile"_s, tr("No identities yet"),
                          tr("An identity keeps a username and a way to sign in, shared by "
                             "every host that uses it."),
                          tr("New identity"));
        connect(empty, &ui::EmptyState::actionTriggered, this,
                [this] { editIdentity(core::Identity{}); });
    } else {
        empty->setContent(u"Key"_s, tr("No keys yet"),
                          tr("Generate a key, import one from its file, or read the keys stored on "
                             "a security key."),
                          tr("Generate a key"));
        connect(empty, &ui::EmptyState::actionTriggered, this, [this] { addKeys(GenerateKey); });
    }
    setDetail(page);
}

void KeychainTab::editIdentity(const core::Identity &identity)
{
    if (m_kind != Kind::Identities) {
        showRecord(Kind::Identities, identity.id);
    }
    auto *page = new QWidget;
    page->setProperty("page", true);
    auto *layout = new QVBoxLayout(page);
    const ui::Theme &theme = *ui::Theme::current();
    layout->setContentsMargins(theme.px(1.5), theme.px(1), theme.px(1.5), theme.px(1.5));
    auto *editor = new IdentityEditor(m_library, identity, page);
    layout->addWidget(editor);
    m_editor = editor;
    setDetail(page);
    connect(editor, &IdentityEditor::saved, this, [this](const QString &id) {
        m_editor = nullptr;
        m_search->clear();
        showRecord(Kind::Identities, id);
    });
    connect(editor, &IdentityEditor::cancelled, this, [this] {
        m_editor = nullptr;
        showDetail();
    });
}

void KeychainTab::addKeys(int how)
{
    QString first;
    if (how == GenerateKey) {
        KeyGenDialog dialog(m_library, this);
        if (dialog.exec() == QDialog::Accepted) {
            first = dialog.key().id;
        }
    } else if (how == ImportKey) {
        KeyImportDialog dialog(m_library, this);
        if (dialog.exec() == QDialog::Accepted) {
            first = dialog.key().id;
        }
    } else {
        SecurityKeyDialog dialog(m_library, this);
        if (dialog.exec() == QDialog::Accepted) {
            first = dialog.keyIds().value(0);
            Q_EMIT notified(
                tr("%n keys were imported.", nullptr, static_cast<int>(dialog.keyIds().size())));
        }
    }
    if (!first.isEmpty()) {
        m_search->clear();
        showRecord(Kind::Keys, first);
    }
}

} // namespace app
