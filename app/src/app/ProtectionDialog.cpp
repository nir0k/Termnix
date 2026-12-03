#include "app/ProtectionDialog.h"

#include "app/Confirm.h"
#include "app/LockDialogs.h"
#include "app/Protector.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QDateTime>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// Returns the name of a collection or host.
QString itemName(const core::Library &library, const QString &id)
{
    if (const auto c = library.collection(id)) {
        return c->name;
    }
    return library.host(id).value_or(core::Host{}).name;
}

} // namespace

void protectItem(Protector *protector, const QString &id, QWidget *parent)
{
    const bool collection = protector->library()->collection(id).has_value();
    PasswordDialog dialog(
        PasswordDialog::Kind::Set, PasswordDialog::Subject::Item,
        ProtectionDialog::tr("Protect “%1”").arg(itemName(*protector->library(), id)),
        collection ? ProtectionDialog::tr("The collection's subcollections and hosts are "
                                          "encrypted with its own password and hidden until it "
                                          "is unlocked.")
                   : ProtectionDialog::tr("The host's connection and credentials are encrypted "
                                          "with its own password; it asks for it before it "
                                          "connects."),
        ProtectionDialog::tr("Protect"),
        [protector, id](const QString &, const QString &next,
                        const PasswordDialog::Finish &finish) {
            protector->protect(id, next, [finish](const core::Result<void> &done) {
                finish(done ? QString() : done.error().message);
            });
        },
        parent);
    dialog.exec();
}

QWidget *protectionRow(Protector *protector, const QString &id, QWidget *parent)
{
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *status = new QLabel(row);
    status->setWordWrap(true);
    auto *button = new QPushButton(row);
    layout->addWidget(status, 1);
    layout->addWidget(button, 0, Qt::AlignTop);
    const auto refresh = [protector, id, status, button] {
        const core::Library &library = *protector->library();
        const QString protection = library.protectionOf(id);
        button->setVisible(true);
        if (id.isEmpty()) {
            status->setText(ProtectionDialog::tr("Off. Save it first to protect it."));
            button->setVisible(false);
        } else if (!protection.isEmpty() && protection != id) {
            status->setText(ProtectionDialog::tr("Protected by the collection “%1”.")
                                .arg(library.collectionPath(protection)));
            button->setVisible(false);
        } else if (protection == id) {
            const auto keys = static_cast<int>(library.protections().value(id).keys.size());
            status->setText(keys > 0 ? ProtectionDialog::tr("A password of its own, or %n security "
                                                            "keys.",
                                                            nullptr, keys)
                                     : ProtectionDialog::tr("A password of its own."));
            button->setText(ProtectionDialog::tr("Protection…"));
            button->setEnabled(library.isUnlocked(id));
        } else {
            status->setText(ProtectionDialog::tr("Off."));
            button->setText(ProtectionDialog::tr("Protect…"));
            button->setEnabled(true);
        }
    };
    refresh();
    QObject::connect(protector->library(), &core::Library::changed, row, refresh);
    QObject::connect(button, &QPushButton::clicked, row, [protector, id, row] {
        if (protector->library()->protections().contains(id)) {
            ProtectionDialog dialog(protector, id, row->window());
            dialog.exec();
        } else {
            protectItem(protector, id, row->window());
        }
    });
    return row;
}

ProtectionDialog::ProtectionDialog(Protector *protector, const QString &id, QWidget *parent)
    : QDialog(parent)
    , m_protector(protector)
    , m_id(id)
    , m_layout(new QVBoxLayout(this))
{
    setWindowTitle(tr("Protection of “%1”").arg(itemName(*protector->library(), id)));
    setMinimumWidth(ui::Theme::current()->px(32));
    m_layout->setSpacing(ui::Theme::current()->px(0.75));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(protector->library(), &core::Library::changed, this, &ProtectionDialog::rebuild);
    rebuild();
}

void ProtectionDialog::rebuild()
{
    const core::Library *library = m_protector->library();
    // The protection is gone, or the item locked: the dialog has nothing left to show.
    if (!library->protections().contains(m_id) || !library->isUnlocked(m_id)) {
        accept();
        return;
    }
    if (m_content) {
        m_content->hide();
        m_content->deleteLater();
    }
    const ui::Theme &theme = *ui::Theme::current();
    m_content = new QWidget(this);
    auto *column = new QVBoxLayout(m_content);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(theme.px(0.6));
    auto *title = new QLabel(windowTitle(), m_content);
    ui::setTextRole(title, ui::TextRole::SectionTitle);
    auto *text = new QLabel(tr("Protected with a password of its own. It cannot be recovered or "
                               "reset, not even with the master password."),
                            m_content);
    text->setWordWrap(true);
    ui::setTextRole(text, ui::TextRole::Muted);
    auto *change = new QPushButton(ui::icon(u"Key"_s), tr("Change password…"), m_content);
    column->addWidget(title);
    column->addWidget(text);
    column->addWidget(change, 0, Qt::AlignLeft);

    auto *keysTitle = new QLabel(tr("Security keys that also unlock it"), m_content);
    ui::setTextRole(keysTitle, ui::TextRole::Label);
    column->addSpacing(theme.px(0.4));
    column->addWidget(keysTitle);
    const int glyph = theme.px(1.25);
    const QList<core::protection::KeySlot> keys = library->protections().value(m_id).keys;
    for (const core::protection::KeySlot &slot : keys) {
        auto *row = new QWidget(m_content);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        auto *icon = new QLabel(row);
        icon->setPixmap(ui::icon(u"UsbDrive"_s).pixmap(glyph, glyph));
        auto *name = new QLabel(slot.name, row);
        auto *added = new QLabel(
            tr("added %1")
                .arg(QLocale().toString(QDateTime::fromMSecsSinceEpoch(slot.added).date(),
                                        QLocale::ShortFormat)),
            row);
        ui::setTextRole(added, ui::TextRole::Hint);
        auto *remove = new QPushButton(tr("Remove"), row);
        remove->setFlat(true);
        rowLayout->addWidget(icon);
        rowLayout->addWidget(name);
        rowLayout->addWidget(added, 1);
        rowLayout->addWidget(remove);
        column->addWidget(row);
        connect(remove, &QPushButton::clicked, this, [this, slot] {
            if (!confirm(this,
                         {.title = tr("Remove security key"),
                          .text = tr("Remove “%1”? It will no longer unlock it.").arg(slot.name),
                          .accept = tr("Remove")})) {
                return;
            }
            if (auto removed = m_protector->removeKey(m_id, slot.id); !removed) {
                QMessageBox::warning(this, tr("Remove security key"), removed.error().message);
            }
        });
    }
    if (keys.isEmpty()) {
        auto *none = new QLabel(tr("None."), m_content);
        ui::setTextRole(none, ui::TextRole::Muted);
        column->addWidget(none);
    }
    auto *add = new QPushButton(ui::icon(u"Add"_s), tr("Add security key…"), m_content);
    column->addWidget(add, 0, Qt::AlignLeft);

    auto *remove = new QPushButton(tr("Remove protection…"), m_content);
    remove->setProperty("role", u"danger"_s);
    column->addSpacing(theme.px(0.4));
    column->addWidget(remove, 0, Qt::AlignLeft);
    m_layout->insertWidget(0, m_content);

    connect(change, &QPushButton::clicked, this, &ProtectionDialog::changePassword);
    connect(add, &QPushButton::clicked, this, &ProtectionDialog::addKey);
    connect(remove, &QPushButton::clicked, this, &ProtectionDialog::unprotect);
}

void ProtectionDialog::changePassword()
{
    PasswordDialog dialog(
        PasswordDialog::Kind::Set, PasswordDialog::Subject::Item, tr("Change password"), QString(),
        tr("Change"),
        [this](const QString &, const QString &next, const PasswordDialog::Finish &finish) {
            m_protector->changePassword(m_id, next, [finish](const core::Result<void> &done) {
                finish(done ? QString() : done.error().message);
            });
        },
        this);
    dialog.exec();
}

void ProtectionDialog::addKey()
{
    SecurityKeyRegisterDialog dialog(
        [this](const QString &name, bool pin, const core::securitykey::Registration &registration,
               const QByteArray &secret) {
            core::protection::KeySlot slot;
            slot.name = name;
            slot.pin = pin;
            slot.credentialId = registration.credentialId;
            slot.hmacSalt = registration.salt;
            return m_protector->addKey(m_id, slot, secret);
        },
        this);
    dialog.exec();
}

void ProtectionDialog::unprotect()
{
    if (!confirm(this, {.title = tr("Remove protection"),
                        .text = tr("Remove the protection? Its contents are stored like any other "
                                   "and shown without a password."),
                        .accept = tr("Remove")})) {
        return;
    }
    if (auto removed = m_protector->library()->unprotect(m_id); !removed) {
        QMessageBox::warning(this, tr("Remove protection"), removed.error().message);
    }
}

} // namespace app
