#include "app/Confirm.h"
#include "app/FormParts.h"
#include "app/KeychainTab.h"
#include "app/Pickers.h"
#include "core/KeyFile.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

// The pages of the keychain: an identity's credentials, a key's details and the hosts that use
// them, and the actions of their buttons. The list is in KeychainTab.cpp.

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// How long a copied password stays on the clipboard.
constexpr int ClipboardMs = 30'000;

/// The dots shown for a hidden password.
constexpr QStringView HiddenPassword = u"••••••••••••";

/// Creates a page in the detail area: a column with the margins of an editor page.
std::pair<QWidget *, QVBoxLayout *> detailPage()
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *page = new QWidget;
    page->setProperty("page", true);
    auto *column = new QVBoxLayout(page);
    column->setContentsMargins(theme.px(1.5), theme.px(1), theme.px(1.5), theme.px(1.5));
    column->setSpacing(theme.px(1));
    return {page, column};
}

/// Creates a small button with an icon and a tooltip.
QToolButton *iconButton(const QString &glyph, const QString &tip, QWidget *parent)
{
    auto *button = new QToolButton(parent);
    button->setIcon(ui::icon(glyph));
    button->setToolTip(tip);
    return button;
}

/// Lays widgets out in a row of a form, left-aligned.
QWidget *row(std::initializer_list<QWidget *> widgets, QWidget *parent)
{
    auto *line = new QWidget(parent);
    auto *layout = new QHBoxLayout(line);
    layout->setContentsMargins(0, 0, 0, 0);
    for (QWidget *w : widgets) {
        w->setParent(line);
        layout->addWidget(w);
    }
    layout->addStretch();
    return line;
}

/// Creates a label whose text can be selected and copied with the mouse.
QLabel *selectable(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setWordWrap(true);
    return label;
}

/// Returns the sign-in method of credentials in words.
QString methodName(core::AuthMethod method)
{
    switch (method) {
    case core::AuthMethod::Key:
        return KeychainTab::tr("Private key");
    case core::AuthMethod::Certificate:
        return KeychainTab::tr("Certificate");
    case core::AuthMethod::Password:
        break;
    }
    return KeychainTab::tr("Password");
}

/// Names the hosts of a list for a question: the first few and how many more.
QString hostNames(const QList<core::Host> &hosts)
{
    constexpr qsizetype Shown = 5;
    QStringList names;
    for (qsizetype i = 0; i < hosts.size() && i < Shown; ++i) {
        names.append(hosts.at(i).name);
    }
    QString text = names.join(u", "_s);
    if (hosts.size() > Shown) {
        text = KeychainTab::tr("%1 and %n more", nullptr, static_cast<int>(hosts.size() - Shown))
                   .arg(text);
    }
    return text;
}

} // namespace

QWidget *KeychainTab::pageHead(const QString &glyph, const QString &title,
                               const QString &actionText, const std::function<void()> &action,
                               const std::function<void()> &remove, QWidget *parent)
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *head = new QWidget(parent);
    auto *layout = new QHBoxLayout(head);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(theme.px(0.6));
    auto *icon = new QLabel(head);
    const int size = theme.px(2);
    icon->setPixmap(ui::icon(glyph).pixmap(size, size));
    auto *name = new QLabel(title, head);
    ui::setTextRole(name, ui::TextRole::PageTitle);
    name->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *button = new QPushButton(ui::icon(u"Edit"_s), actionText, head);
    auto *more = iconButton(u"More"_s, tr("More"), head);
    more->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(more);
    menu->addAction(ui::icon(u"Delete"_s), tr("Delete…"), this, remove);
    more->setMenu(menu);
    layout->addWidget(icon);
    layout->addWidget(name, 1);
    layout->addWidget(button);
    layout->addWidget(more);
    connect(button, &QPushButton::clicked, this, action);
    return head;
}

QWidget *KeychainTab::usersSection(const QList<core::Host> &hosts, const QString &hint,
                                   QWidget *parent)
{
    auto [section, form] =
        formSection(tr("Used by %n hosts", nullptr, static_cast<int>(hosts.size())), parent);
    for (const core::Host &h : hosts) {
        auto *button = new QToolButton(section);
        button->setAutoRaise(true);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setIcon(itemIcon(h.icon, m_library->hostColor(h)));
        const QString path = m_library->collectionPath(h.collectionId);
        button->setText(path.isEmpty() ? h.name : h.name + u"  ·  "_s + path);
        button->setToolTip(tr("Show the host"));
        form->addRow(button);
        connect(button, &QToolButton::clicked, this,
                [this, id = h.id] { Q_EMIT hostRequested(id); });
    }
    if (hosts.isEmpty()) {
        auto *none = new QLabel(tr("No host uses it yet."), section);
        ui::setTextRole(none, ui::TextRole::Muted);
        form->addRow(none);
    }
    if (!hint.isEmpty()) {
        auto *label = new QLabel(hint, section);
        label->setWordWrap(true);
        ui::setTextRole(label, ui::TextRole::Hint);
        form->addRow(label);
    }
    return section;
}

QWidget *KeychainTab::identityPage(const core::Identity &identity)
{
    auto [page, column] = detailPage();
    const QString id = identity.id;
    column->addWidget(pageHead(
        u"Profile"_s, identity.name, tr("Edit"), [this, identity] { editIdentity(identity); },
        [this, id] { removeIdentity(id); }, page));

    const core::Credentials &c = identity.credentials;
    auto [section, form] = formSection(tr("Credentials"), page);
    if (c.user.isEmpty()) {
        auto *none = new QLabel(tr("Asked on connect"), section);
        ui::setTextRole(none, ui::TextRole::Muted);
        form->addRow(tr("Username"), none);
    } else {
        auto *copyUser = iconButton(u"Copy"_s, tr("Copy"), section);
        connect(copyUser, &QToolButton::clicked, this, [this, user = c.user] {
            QApplication::clipboard()->setText(user);
            Q_EMIT notified(tr("The username was copied."));
        });
        form->addRow(tr("Username"), row({selectable(c.user, section), copyUser}, section));
    }
    form->addRow(tr("Method"), new QLabel(methodName(c.method), section));
    if (c.method == core::AuthMethod::Password) {
        const QString password = m_library->password(u"identity"_s, id).value_or(QString());
        if (password.isEmpty()) {
            auto *none = new QLabel(tr("None — asked on connect"), section);
            ui::setTextRole(none, ui::TextRole::Muted);
            form->addRow(tr("Password"), none);
        } else {
            auto *text = new QLabel(HiddenPassword.toString(), section);
            ui::setTextRole(text, ui::TextRole::Code);
            auto *show = iconButton(u"Show"_s, tr("Show"), section);
            show->setCheckable(true);
            auto *copy = iconButton(u"Copy"_s, tr("Copy (cleared in 30 s)"), section);
            // The password is read again when it is shown or copied, not kept by the page.
            connect(show, &QToolButton::toggled, this, [this, id, text, show](bool shown) {
                text->setText(shown ? m_library->password(u"identity"_s, id).value_or(QString())
                                    : HiddenPassword.toString());
                text->setTextInteractionFlags(shown ? Qt::TextSelectableByMouse
                                                    : Qt::NoTextInteraction);
                show->setIcon(ui::icon(shown ? u"Hide"_s : u"Show"_s));
                show->setToolTip(shown ? tr("Hide") : tr("Show"));
            });
            connect(copy, &QToolButton::clicked, this, [this, id] {
                copySecret(m_library->password(u"identity"_s, id).value_or(QString()));
            });
            form->addRow(tr("Password"), row({text, show, copy}, section));
        }
    } else {
        if (const auto key = m_library->key(c.keyId)) {
            auto *link = new QToolButton(section);
            link->setAutoRaise(true);
            link->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            link->setIcon(ui::icon(keyGlyph(key->type)));
            link->setText(key->name);
            link->setToolTip(tr("Show the key"));
            connect(link, &QToolButton::clicked, this,
                    [this, keyId = key->id] { showRecord(Kind::Keys, keyId); });
            form->addRow(tr("Private key"), row({link}, section));
        } else {
            auto *none = new QLabel(tr("None — the key was deleted"), section);
            ui::setTextRole(none, ui::TextRole::Muted);
            form->addRow(tr("Private key"), none);
        }
        if (c.method == core::AuthMethod::Certificate) {
            form->addRow(tr("Certificate"), selectable(certificateText(c.certificate), section));
        }
        form->addRow(tr("SSH agent"),
                     new QLabel(c.useAgent ? tr("Also tried") : tr("Not used"), section));
    }
    column->addWidget(section);
    column->addWidget(usersSection(m_library->hostsUsingIdentity(id),
                                   tr("Changes to this identity apply to all of these hosts."),
                                   page));
    column->addStretch();
    for (QFrame *s : page->findChildren<QFrame *>(Qt::FindDirectChildrenOnly)) {
        s->setMaximumWidth(ui::Theme::current()->px(52));
    }
    return page;
}

QWidget *KeychainTab::keyPage(const core::Key &key)
{
    auto [page, column] = detailPage();
    const QString id = key.id;
    column->addWidget(pageHead(
        keyGlyph(key.type), key.name, tr("Rename"), [this, id] { renameKey(id); },
        [this, id] { removeKey(id); }, page));

    const bool onSecurityKey = key.type.startsWith(u"sk-");
    auto [section, form] = formSection(tr("Key"), page);
    form->addRow(tr("Type"),
                 selectable(onSecurityKey ? tr("%1 — the private key never leaves the security "
                                               "key; signing in needs a touch")
                                                .arg(keyTypeText(key.type))
                                          : keyTypeText(key.type),
                            section));
    QLabel *print = selectable(core::fingerprint(key.publicKey), section);
    ui::setTextRole(print, ui::TextRole::Code);
    form->addRow(tr("Fingerprint"), print);
    if (!onSecurityKey) {
        const bool hasPassphrase = !m_library->passphrase(id).value_or(QString()).isEmpty();
        form->addRow(
            tr("Passphrase"),
            new QLabel(hasPassphrase ? tr("Stored in the keychain") : tr("None"), section));
    }
    auto *copy = new QPushButton(ui::icon(u"Copy"_s), tr("Copy"), section);
    auto *save = new QPushButton(ui::icon(u"Download"_s), tr("Save as file…"), section);
    connect(copy, &QPushButton::clicked, this, [this, key] { copyPublicKey(key); });
    connect(save, &QPushButton::clicked, this, [this, key] { savePublicKey(key); });
    form->addRow(tr("Public key"), row({copy, save}, section));
    column->addWidget(section);

    QStringList identities;
    for (const core::Identity &i : m_library->identitiesUsingKey(id)) {
        identities.append(i.name);
    }
    column->addWidget(usersSection(
        m_library->hostsUsingKey(id),
        identities.isEmpty() ? QString()
                             : tr("Also used by the identities: %1.").arg(identities.join(u", "_s)),
        page));
    column->addStretch();
    for (QFrame *s : page->findChildren<QFrame *>(Qt::FindDirectChildrenOnly)) {
        s->setMaximumWidth(ui::Theme::current()->px(52));
    }
    return page;
}

void KeychainTab::removeIdentity(const QString &id)
{
    const auto identity = m_library->identity(id);
    if (!identity) {
        return;
    }
    const QList<core::Host> hosts = m_library->hostsUsingIdentity(id);
    const QString text =
        hosts.isEmpty()
            ? tr("Delete the identity “%1”?").arg(identity->name)
            : tr("Delete the identity “%1”? %n hosts use it and will keep only their own "
                 "credentials: %2.",
                 nullptr, static_cast<int>(hosts.size()))
                  .arg(identity->name, hostNames(hosts));
    if (!confirm(this, {.title = tr("Delete identity"), .text = text, .accept = tr("Delete")})) {
        return;
    }
    if (auto ok = m_library->removeIdentity(id); !ok) {
        qWarning("Deleting an identity failed: %s", qPrintable(ok.error().detail));
        Q_EMIT notified(tr("The identity cannot be deleted."));
    }
}

void KeychainTab::removeKey(const QString &id)
{
    const auto key = m_library->key(id);
    if (!key) {
        return;
    }
    const QList<core::Host> hosts = m_library->hostsUsingKey(id);
    const auto identities = static_cast<int>(m_library->identitiesUsingKey(id).size());
    QString text =
        tr("Delete the key “%1”? It cannot be recovered unless you have a copy.").arg(key->name);
    if (identities > 0) {
        text +=
            u' ' + tr("%n identities use it and will be left without a key.", nullptr, identities);
    }
    if (!hosts.isEmpty()) {
        text += u' ' + tr("Hosts that sign in with it: %1.").arg(hostNames(hosts));
    }
    if (!confirm(this, {.title = tr("Delete key"), .text = text, .accept = tr("Delete")})) {
        return;
    }
    if (auto ok = m_library->removeKey(id); !ok) {
        qWarning("Deleting a key failed: %s", qPrintable(ok.error().detail));
        Q_EMIT notified(tr("The key cannot be deleted."));
    }
}

void KeychainTab::renameKey(const QString &id)
{
    auto key = m_library->key(id);
    if (!key) {
        return;
    }
    bool ok = false;
    const QString name =
        QInputDialog::getText(this, tr("Rename key"), tr("Name"), QLineEdit::Normal, key->name, &ok)
            .trimmed();
    if (!ok || name.isEmpty() || name == key->name) {
        return;
    }
    key->name = name;
    if (auto saved = m_library->saveKey(*key); !saved) {
        qWarning("Renaming a key failed: %s", qPrintable(saved.error().detail));
        Q_EMIT notified(tr("The key cannot be renamed."));
    }
}

void KeychainTab::copyPublicKey(const core::Key &key)
{
    QApplication::clipboard()->setText(key.publicKey + u' ' + key.name);
    Q_EMIT notified(tr("The public key was copied."));
}

void KeychainTab::savePublicKey(const core::Key &key)
{
    static const QRegularExpression unsafe(u"[^A-Za-z0-9._-]+"_s);
    const QString suggested =
        QDir::homePath() + u"/.ssh/"_s + QString(key.name).replace(unsafe, u"_"_s) + u".pub"_s;
    const QString path = QFileDialog::getSaveFileName(this, tr("Save the public key"), suggested,
                                                      tr("Public keys (*.pub);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write((key.publicKey + u' ' + key.name + u'\n').toUtf8()) < 0 || !file.commit()) {
        qWarning("Saving a public key to %s failed: %s", qPrintable(path),
                 qPrintable(file.errorString()));
        Q_EMIT notified(tr("The public key cannot be saved there."));
        return;
    }
    Q_EMIT notified(tr("The public key was saved."));
}

void KeychainTab::copySecret(const QString &secret)
{
    QClipboard *clipboard = QApplication::clipboard();
    clipboard->setText(secret);
    // Only the copied password is cleared: something copied since then stays.
    const QByteArray digest = QCryptographicHash::hash(secret.toUtf8(), QCryptographicHash::Sha256);
    QTimer::singleShot(ClipboardMs, clipboard, [clipboard, digest] {
        if (QCryptographicHash::hash(clipboard->text().toUtf8(), QCryptographicHash::Sha256) ==
            digest) {
            clipboard->clear();
        }
    });
    Q_EMIT notified(tr("Copied. The clipboard is cleared in 30 seconds."));
}

} // namespace app
