#include "app/UnlockPage.h"

#include "app/Confirm.h"
#include "app/Protector.h"
#include "app/SecurityKeyStep.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

UnlockPage::UnlockPage(Protector *protector, QWidget *parent)
    : QWidget(parent)
    , m_protector(protector)
    , m_title(new QLabel(this))
    , m_text(new QLabel(this))
    , m_error(new QLabel(this))
    , m_passwordPage(new QWidget(this))
    , m_password(new QLineEdit(m_passwordPage))
    , m_unlock(new QPushButton(tr("Unlock"), m_passwordPage))
    , m_useKey(new QPushButton(ui::icon(u"UsbDrive"_s), tr("Use a security key"), m_passwordPage))
    , m_key(new SecurityKeyStep(tr("Use the password instead"), this))
    , m_hint(new QLabel(tr("Stays unlocked until Termnix locks or you lock it."), this))
    , m_delete(new QPushButton(tr("Forgot the password? Delete…"), this))
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *outer = new QVBoxLayout(this);
    outer->addStretch(1);
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    auto *column = new QVBoxLayout;
    column->setSpacing(theme.px(0.6));
    row->addLayout(column);
    row->addStretch(1);
    outer->addLayout(row);
    outer->addStretch(1);

    const int width = theme.px(16);
    auto *glyph = new QLabel(this);
    const int size = theme.px(2.5);
    glyph->setPixmap(ui::icon(u"Lock"_s).pixmap(size, size));
    ui::setTextRole(m_title, ui::TextRole::SectionTitle);
    for (QLabel *label : {m_text, m_error}) {
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignCenter);
        label->setFixedWidth(theme.px(22));
    }
    ui::setTextRole(m_text, ui::TextRole::Muted);
    m_error->setProperty("inlineError", true);
    m_error->setVisible(false);

    auto *passwordLayout = new QVBoxLayout(m_passwordPage);
    passwordLayout->setContentsMargins(0, 0, 0, 0);
    passwordLayout->setSpacing(theme.px(0.6));
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(tr("Password"));
    m_unlock->setProperty("role", u"primary"_s);
    m_unlock->setIcon(ui::icon(u"Lock"_s, ui::IconTone::OnPrimary));
    passwordLayout->addWidget(m_password);
    passwordLayout->addWidget(m_unlock);
    passwordLayout->addWidget(m_useKey);
    m_passwordPage->setFixedWidth(width);
    m_key->setFixedWidth(width);
    ui::setTextRole(m_hint, ui::TextRole::Hint);
    m_delete->setFlat(true);

    column->addWidget(glyph, 0, Qt::AlignHCenter);
    column->addWidget(m_title, 0, Qt::AlignHCenter);
    column->addWidget(m_text, 0, Qt::AlignHCenter);
    column->addWidget(m_error, 0, Qt::AlignHCenter);
    column->addWidget(m_passwordPage, 0, Qt::AlignHCenter);
    column->addWidget(m_key, 0, Qt::AlignHCenter);
    column->addWidget(m_hint, 0, Qt::AlignHCenter);
    column->addWidget(m_delete, 0, Qt::AlignHCenter);

    connect(m_password, &QLineEdit::returnPressed, this, &UnlockPage::unlock);
    connect(m_unlock, &QPushButton::clicked, this, &UnlockPage::unlock);
    connect(m_useKey, &QPushButton::clicked, this, &UnlockPage::useKey);
    connect(m_key, &SecurityKeyStep::back, this, &UnlockPage::showPassword);
    connect(m_key, &SecurityKeyStep::failed, this, &UnlockPage::showError);
    connect(m_key, &SecurityKeyStep::secretRead, this,
            [this](const QString &slotId, const QByteArray &secret) {
                if (auto opened = m_protector->unlockWithKey(m_id, slotId, secret); !opened) {
                    m_key->fail(opened.error().message);
                }
            });
    connect(m_delete, &QPushButton::clicked, this, &UnlockPage::deleteItem);
}

void UnlockPage::setTemporary(const QString &hint)
{
    m_hint->setText(hint);
    m_delete->hide();
}

void UnlockPage::showItem(const QString &id)
{
    const core::Library *library = m_protector->library();
    const auto collection = library->collection(id);
    const bool isCollection = collection.has_value();
    const QString name =
        collection ? collection->name : library->host(id).value_or(core::Host{}).name;
    if (id != m_id) {
        m_password->clear();
        m_error->setVisible(false);
    }
    m_id = id;
    m_title->setText(tr("%1 is protected").arg(name));
    m_text->setText(isCollection ? tr("Enter its password to show its hosts.")
                                 : tr("Enter its password to connect to it."));
    setBusy(false);
    showPassword();
}

void UnlockPage::showPassword()
{
    m_useKey->setVisible(!m_protector->library()->protections().value(m_id).keys.isEmpty());
    m_key->setVisible(false);
    m_passwordPage->setVisible(true);
    m_password->setFocus();
}

void UnlockPage::useKey()
{
    QList<SecurityKeyStep::Candidate> candidates;
    for (const core::protection::KeySlot &slot :
         m_protector->library()->protections().value(m_id).keys) {
        candidates.append({.id = slot.id,
                           .name = slot.name,
                           .pin = slot.pin,
                           .credentialId = slot.credentialId,
                           .hmacSalt = slot.hmacSalt});
    }
    m_error->setVisible(false);
    m_passwordPage->setVisible(false);
    m_key->setVisible(true);
    m_key->start(candidates);
}

void UnlockPage::unlock()
{
    if (m_password->text().isEmpty()) {
        showError(tr("Enter the password."));
        return;
    }
    m_error->setVisible(false);
    setBusy(true);
    m_protector->unlockWithPassword(m_id, m_password->text(),
                                    [this](const core::Result<void> &done) {
                                        setBusy(false);
                                        if (!done) {
                                            showError(done.error().message);
                                            m_password->selectAll();
                                            m_password->setFocus();
                                        }
                                    });
}

void UnlockPage::deleteItem()
{
    core::Library *library = m_protector->library();
    const auto collection = library->collection(m_id);
    const auto host = collection ? std::nullopt : library->host(m_id);
    QString name;
    if (collection) {
        name = collection->name;
    } else if (host) {
        name = host->name;
    }
    const QString text =
        collection ? tr("Delete the collection “%1” with every subcollection and host it protects? "
                        "Without its password they cannot be opened again. This cannot be "
                        "undone.")
                         .arg(name)
                   : tr("Delete the host “%1” with its connection and credentials? Without its "
                        "password they cannot be opened again. This cannot be undone.")
                         .arg(name);
    if (!confirm(this, {.title = tr("Delete protected item"),
                        .text = text,
                        .accept = tr("Delete"),
                        .warning = true})) {
        return;
    }
    const core::Result<void> removed =
        collection ? library->removeCollection(m_id) : library->removeHost(m_id);
    if (!removed) {
        showError(removed.error().message.isEmpty() ? tr("It cannot be deleted.")
                                                    : removed.error().message);
    }
}

void UnlockPage::showError(const QString &message)
{
    m_error->setText(message);
    m_error->setVisible(true);
}

void UnlockPage::setBusy(bool busy)
{
    for (QWidget *w : std::initializer_list<QWidget *>{m_password, m_unlock, m_useKey, m_delete}) {
        w->setEnabled(!busy);
    }
}

bool askUnlock(Protector *protector, const QString &id, const QString &hint, const QString &giveUp,
               QWidget *parent)
{
    const core::Library *library = protector->library();
    QDialog dialog(parent);
    dialog.setWindowTitle(UnlockPage::tr("Unlock"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *page = new UnlockPage(protector, &dialog);
    page->setTemporary(hint);
    page->showItem(id);
    auto *buttons = new QDialogButtonBox(&dialog);
    // Enter in the password field unlocks; it must never press the button that gives up.
    QPushButton *skip = buttons->addButton(giveUp, QDialogButtonBox::RejectRole);
    skip->setAutoDefault(false);
    layout->addWidget(page);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(library, &core::Library::changed, &dialog, [library, id, &dialog] {
        if (library->isUnlocked(id)) {
            dialog.accept();
        }
    });
    dialog.exec();
    return library->isUnlocked(id);
}

} // namespace app
