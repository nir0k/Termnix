#include "app/SecurityPage.h"

#include "app/Confirm.h"
#include "app/KnownHostsDialog.h"
#include "app/LockDialogs.h"
#include "app/Locker.h"
#include "app/Pickers.h"
#include "app/ProtectionDialog.h"
#include "app/Protector.h"
#include "app/Settings.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// Creates a label in the section title role.
QLabel *sectionTitle(const QString &text)
{
    auto *label = new QLabel(text);
    ui::setTextRole(label, ui::TextRole::SectionTitle);
    return label;
}

/// Creates a muted explanation that wraps.
QLabel *hint(const QString &text)
{
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    ui::setTextRole(label, ui::TextRole::Hint);
    return label;
}

/// Creates a switch: an on/off setting that applies at once.
QCheckBox *toggle(const QString &text)
{
    auto *box = new QCheckBox(text);
    box->setProperty("switch", true);
    return box;
}

/// Returns a date for the list of keys, or "never".
QString dateText(qint64 msecs)
{
    return msecs > 0 ? QLocale().toString(QDateTime::fromMSecsSinceEpoch(msecs).date(),
                                          QLocale::ShortFormat)
                     : SecurityPage::tr("never");
}

/// Wraps a field in a row under the switch's text, so that it lines up with it.
QWidget *indented(QWidget *field)
{
    auto *row = new QWidget;
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(ui::Theme::current()->px(3.15), 0, 0, 0);
    layout->addWidget(field);
    return row;
}

} // namespace

SecurityPage::SecurityPage(Locker *locker, Protector *protector, Settings &settings,
                           QWidget *parent)
    : QWidget(parent)
    , m_locker(locker)
    , m_protector(protector)
    , m_settings(settings)
    , m_layout(new QVBoxLayout(this))
{
    m_layout->setContentsMargins(0, 0, 0, 0);
    connect(m_locker, &Locker::changed, this, &SecurityPage::rebuild);
    connect(m_protector->library(), &core::Library::changed, this, &SecurityPage::rebuild);
    rebuild();
}

void SecurityPage::rebuild()
{
    // The old content may hold the button whose click led here: it goes later.
    if (m_content) {
        m_content->hide();
        m_content->deleteLater();
    }
    m_content = m_locker->isEnabled()
                    ? ui::settingsPage(
                          {lockSection(), keysSection(), protectedSection(), hostKeysSection()})
                    : ui::settingsPage({lockSection(), protectedSection(), hostKeysSection()});
    m_layout->addWidget(m_content);
}

QWidget *SecurityPage::lockSection()
{
    const bool on = m_locker->isEnabled();
    auto *lock = toggle(tr("Lock Termnix with a master password"));
    lock->setChecked(on);
    connect(lock, &QCheckBox::toggled, this, &SecurityPage::switchLock);
    auto *change = new QPushButton(ui::icon(u"Key"_s), tr("Change master password…"));
    change->setEnabled(on);
    connect(change, &QPushButton::clicked, this, [this] {
        PasswordDialog dialog(
            PasswordDialog::Kind::Change, PasswordDialog::Subject::Master,
            tr("Change master password"), QString(), tr("Change"),
            [this](const QString &current, const QString &next,
                   const PasswordDialog::Finish &finish) {
                m_locker->changePassword(current, next, [finish](const core::Result<void> &done) {
                    finish(done ? QString() : done.error().message);
                });
            },
            window());
        dialog.exec();
    });

    auto *after = new QComboBox;
    for (const int minutes : {5, 15, 30, 60}) {
        after->addItem(tr("%n minutes idle", nullptr, minutes), minutes);
    }
    after->addItem(tr("Never"), 0);
    after->setCurrentIndex(std::max(0, after->findData(m_settings.lockAfterMinutes())));
    connect(after, &QComboBox::currentIndexChanged, this, [this, after] {
        m_settings.setLockAfterMinutes(after->currentData().toInt());
        m_locker->applySettings();
    });
    auto *afterLabel = new QLabel(tr("Lock after"));
    ui::setTextRole(afterLabel, ui::TextRole::Label);
    auto *screen = toggle(tr("Lock when the screen locks or the computer sleeps"));
    screen->setChecked(m_settings.lockWithScreen());
    connect(screen, &QCheckBox::toggled, this,
            [this](bool value) { m_settings.setLockWithScreen(value); });
    auto *keep = toggle(tr("Keep sessions connected while locked"));
    keep->setChecked(m_settings.keepSessionsLocked());
    connect(keep, &QCheckBox::toggled, this,
            [this](bool value) { m_settings.setKeepSessionsLocked(value); });
    for (QWidget *w : std::initializer_list<QWidget *>{after, screen, keep}) {
        w->setEnabled(on);
    }
    return ui::settingsSection(
        sectionTitle(tr("App lock")),
        {lock,
         indented(hint(tr("Asked at start and after the lock below. Without it, the library's key "
                          "is kept in the system keyring."))),
         ui::settingsRow({change}), ui::settingsRow({afterLabel, after}), screen, keep,
         indented(hint(tr("Their tabs are hidden until Termnix is unlocked; when off, locking "
                          "closes them.")))});
}

QWidget *SecurityPage::keysSection()
{
    const std::optional<core::applock::Lock> lock = m_locker->lockState();
    const QList<core::applock::SecurityKey> keys =
        lock ? lock->keys : QList<core::applock::SecurityKey>();
    auto *list = new QWidget;
    auto *rows = new QVBoxLayout(list);
    rows->setContentsMargins(0, 0, 0, 0);
    const int glyph = ui::Theme::current()->px(1.25);
    for (const core::applock::SecurityKey &key : keys) {
        auto *icon = new QLabel;
        icon->setPixmap(ui::icon(u"UsbDrive"_s).pixmap(glyph, glyph));
        auto *name = new QLabel(key.name);
        auto *dates = new QLabel(
            tr("Added %1 · last used %2").arg(dateText(key.added), dateText(key.lastUsed)) +
            (key.pin ? tr(" · PIN") : QString()));
        ui::setTextRole(dates, ui::TextRole::Hint);
        auto *text = new QWidget;
        auto *textLayout = new QVBoxLayout(text);
        textLayout->setContentsMargins(0, 0, 0, 0);
        textLayout->setSpacing(0);
        textLayout->addWidget(name);
        textLayout->addWidget(dates);
        auto *rename = new QPushButton(tr("Rename"));
        auto *remove = new QPushButton(tr("Remove"));
        rename->setFlat(true);
        remove->setFlat(true);
        auto *row = new QWidget;
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->addWidget(icon);
        rowLayout->addWidget(text, 1);
        rowLayout->addWidget(rename);
        rowLayout->addWidget(remove);
        rows->addWidget(row);
        connect(rename, &QPushButton::clicked, this, [this, key] {
            bool ok = false;
            const QString newName =
                QInputDialog::getText(window(), tr("Rename security key"), tr("Name"),
                                      QLineEdit::Normal, key.name, &ok)
                    .trimmed();
            if (ok && !newName.isEmpty()) {
                if (auto renamed = m_locker->renameKey(key.id, newName); !renamed) {
                    QMessageBox::warning(window(), tr("Rename security key"),
                                         renamed.error().message);
                }
            }
        });
        connect(remove, &QPushButton::clicked, this, [this, key] {
            if (!confirm(
                    window(),
                    {.title = tr("Remove security key"),
                     .text = tr("Remove “%1”? It will no longer unlock Termnix.").arg(key.name),
                     .accept = tr("Remove")})) {
                return;
            }
            if (auto removed = m_locker->removeKey(key.id); !removed) {
                QMessageBox::warning(window(), tr("Remove security key"), removed.error().message);
            }
        });
    }
    if (keys.isEmpty()) {
        auto *none = new QLabel(tr("No security key is registered."));
        ui::setTextRole(none, ui::TextRole::Muted);
        rows->addWidget(none);
    }
    auto *add = new QPushButton(ui::icon(u"Add"_s), tr("Add security key…"));
    connect(add, &QPushButton::clicked, this, [this] {
        SecurityKeyRegisterDialog dialog(
            [this](const QString &name, bool pin,
                   const core::securitykey::Registration &registration, const QByteArray &secret) {
                core::applock::SecurityKey key;
                key.name = name;
                key.pin = pin;
                key.credentialId = registration.credentialId;
                key.hmacSalt = registration.salt;
                return m_locker->addKey(key, secret);
            },
            window());
        dialog.exec();
    });

    auto *unlockLabel = new QLabel(tr("Unlock with"));
    ui::setTextRole(unlockLabel, ui::TextRole::Label);
    auto *either = new QRadioButton(tr("The master password or a security key"));
    auto *both = new QRadioButton(tr("The master password and a security key"));
    auto *group = new QButtonGroup(list);
    group->addButton(either);
    group->addButton(both);
    const bool bothMode = lock && lock->mode == core::applock::Mode::Both;
    (bothMode ? both : either)->setChecked(true);
    both->setEnabled(!keys.isEmpty());
    connect(both, &QRadioButton::toggled, this, [this](bool on) {
        const auto mode = on ? core::applock::Mode::Both : core::applock::Mode::Either;
        if (auto set = m_locker->setMode(mode); !set) {
            QMessageBox::warning(window(), tr("Unlock with"), set.error().message);
        }
    });
    QList<QWidget *> widgets{
        hint(tr("YubiKey, Nitrokey, SoloKey and other FIDO2 keys that support hmac-secret. The "
                "key takes part in encrypting the library, so it cannot be bypassed.")),
        list,
        ui::settingsRow({add}),
        unlockLabel,
        either,
        indented(hint(tr("Either one opens Termnix."))),
        both,
        indented(hint(tr("Both are needed: a stolen password alone is not enough."))),
    };
    if (keys.size() == 1) {
        auto *notice = new ui::Notice;
        notice->showNotice(ui::Notice::Kind::Warning,
                           bothMode ? tr("Register a second key as a backup. With only one, "
                                         "losing it locks you out.")
                                    : tr("Register a second key as a backup. With only one, "
                                         "losing it leaves only the password."));
        widgets.append(notice);
    }
    auto *section = ui::settingsSection(sectionTitle(tr("Security keys")), {});
    for (QWidget *w : widgets) {
        section->layout()->addWidget(w);
    }
    return section;
}

QWidget *SecurityPage::protectedSection()
{
    const core::Library &library = *m_protector->library();
    auto *section = ui::settingsSection(sectionTitle(tr("Protected")), {});
    QLayout *rows = section->layout();
    rows->addWidget(hint(tr("Collections and hosts with a password of their own. Change it or "
                            "remove the protection here; the item's menu in the sidebar protects, "
                            "unlocks and locks.")));
    const int glyph = ui::Theme::current()->px(1.25);
    for (const core::protection::Protection &p : library.protections()) {
        const auto c = library.collection(p.id);
        const auto h = c ? std::nullopt : library.host(p.id);
        if (!c && !h) {
            continue;
        }
        const bool open = library.isUnlocked(p.id);
        auto *icon = new QLabel;
        icon->setPixmap(itemIcon(c ? c->icon : h->icon, c ? c->color : library.hostColor(*h))
                            .pixmap(glyph, glyph));
        auto *name = new QLabel(c ? library.collectionPath(p.id) : h->name);
        QString kind = c ? tr("collection") : tr("host");
        if (!p.keys.isEmpty()) {
            kind += u" · "_s +
                    tr("password or %n security keys", nullptr, static_cast<int>(p.keys.size()));
        }
        kind += u" · "_s + (open ? tr("unlocked") : tr("locked"));
        auto *details = new QLabel(kind);
        ui::setTextRole(details, ui::TextRole::Hint);
        auto *text = new QWidget;
        auto *textLayout = new QVBoxLayout(text);
        textLayout->setContentsMargins(0, 0, 0, 0);
        textLayout->setSpacing(0);
        textLayout->addWidget(name);
        textLayout->addWidget(details);
        auto *change = new QPushButton(tr("Protection…"));
        change->setFlat(true);
        change->setEnabled(open);
        change->setToolTip(open ? QString() : tr("Unlock it in the sidebar to change it."));
        auto *row = new QWidget;
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->addWidget(icon);
        rowLayout->addWidget(text, 1);
        rowLayout->addWidget(change);
        rows->addWidget(row);
        connect(change, &QPushButton::clicked, this, [this, id = p.id] {
            ProtectionDialog dialog(m_protector, id, window());
            dialog.exec();
        });
    }
    if (library.protections().isEmpty()) {
        auto *none = new QLabel(tr("Nothing is protected."));
        ui::setTextRole(none, ui::TextRole::Muted);
        rows->addWidget(none);
    }
    return section;
}

QWidget *SecurityPage::hostKeysSection()
{
    core::Library *library = m_protector->library();
    const auto count = static_cast<int>(library->hostKeys().size()) + library->lockedHostKeys();
    auto *open = new QPushButton(ui::icon(u"Security"_s), tr("Known hosts (%1)…").arg(count));
    open->setObjectName(u"knownHosts"_s);
    connect(open, &QPushButton::clicked, this, [this, library] {
        KnownHostsDialog dialog(library, window());
        dialog.exec();
    });
    return ui::settingsSection(sectionTitle(tr("Host keys")),
                               {hint(tr("Fingerprints of servers you trusted. A changed key stops "
                                        "the connection with a warning.")),
                                ui::settingsRow({open})});
}

void SecurityPage::switchLock(bool on)
{
    if (on == m_locker->isEnabled()) {
        return;
    }
    if (on) {
        PasswordDialog dialog(
            PasswordDialog::Kind::Set, PasswordDialog::Subject::Master, tr("Turn on the app lock"),
            tr("Termnix asks for the master password at start and after the lock. The library's "
               "key leaves the system keyring."),
            tr("Turn on"),
            [this](const QString &, const QString &next, const PasswordDialog::Finish &finish) {
                m_locker->enable(next, [finish](const core::Result<void> &done) {
                    finish(done ? QString() : done.error().message);
                });
            },
            window());
        dialog.exec();
    } else {
        PasswordDialog dialog(
            PasswordDialog::Kind::Confirm, PasswordDialog::Subject::Master,
            tr("Turn off the app lock"),
            tr("The library's key goes back to the system keyring, and the registered security "
               "keys are removed."),
            tr("Turn off"),
            [this](const QString &current, const QString &, const PasswordDialog::Finish &finish) {
                m_locker->disable(current, [finish](const core::Result<void> &done) {
                    finish(done ? QString() : done.error().message);
                });
            },
            window());
        dialog.exec();
    }
    // A cancelled dialog leaves the lock as it was: the switch shows it again.
    rebuild();
}

} // namespace app
