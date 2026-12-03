#include "app/LockScreen.h"

#include "app/LockDialogs.h"
#include "app/Locker.h"
#include "app/SecurityKeyStep.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// Creates a line "— or —" between two ways to unlock.
QWidget *orLine(QWidget *parent)
{
    auto *line = new QWidget(parent);
    auto *layout = new QHBoxLayout(line);
    layout->setContentsMargins(0, 0, 0, 0);
    for (int i = 0; i < 2; ++i) {
        auto *rule = new QFrame(line);
        rule->setProperty("divider", true);
        layout->addWidget(rule, 1);
        if (i == 0) {
            auto *word = new QLabel(LockScreen::tr("or"), line);
            ui::setTextRole(word, ui::TextRole::Hint);
            layout->addWidget(word);
        }
    }
    return line;
}

} // namespace

LockScreen::LockScreen(Locker *locker, QWidget *parent)
    : QWidget(parent)
    , m_locker(locker)
    , m_reason(new QLabel(this))
    , m_error(new QLabel(this))
    , m_passwordPage(new QWidget(this))
    , m_password(new QLineEdit(m_passwordPage))
    , m_unlock(new QPushButton(tr("Unlock"), m_passwordPage))
    , m_or(orLine(m_passwordPage))
    , m_useKey(new QPushButton(ui::icon(u"UsbDrive"_s), tr("Use a security key"), m_passwordPage))
    , m_bothHint(new QLabel(tr("After the password, touch your security key."), m_passwordPage))
    , m_key(new SecurityKeyStep(tr("Use the master password instead"), this))
    , m_reset(new QPushButton(tr("Reset the library…"), this))
{
    setProperty("page", true);
    setAttribute(Qt::WA_StyledBackground);
    const ui::Theme &theme = *ui::Theme::current();
    auto *outer = new QVBoxLayout(this);
    outer->addStretch(1);
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    auto *column = new QVBoxLayout;
    column->setSpacing(theme.px(0.75));
    row->addLayout(column);
    row->addStretch(1);
    outer->addLayout(row);
    outer->addStretch(1);

    auto *logo = new QLabel(this);
    const int logoSize = theme.px(4);
    const QIcon appIcon = QApplication::windowIcon();
    logo->setPixmap((appIcon.isNull() ? ui::icon(u"Lock"_s) : appIcon).pixmap(logoSize, logoSize));
    auto *title = new QLabel(tr("Termnix is locked"), this);
    ui::setTextRole(title, ui::TextRole::PageTitle);
    ui::setTextRole(m_reason, ui::TextRole::Hint);
    m_reason->setAlignment(Qt::AlignCenter);
    m_reason->setWordWrap(true);
    const int width = theme.px(18);
    m_error->setProperty("inlineError", true);
    m_error->setWordWrap(true);
    m_error->setVisible(false);
    m_error->setFixedWidth(width);
    m_error->setAlignment(Qt::AlignCenter);

    auto *passwordLayout = new QVBoxLayout(m_passwordPage);
    passwordLayout->setContentsMargins(0, 0, 0, 0);
    passwordLayout->setSpacing(theme.px(0.6));
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(tr("Master password"));
    m_unlock->setProperty("role", u"primary"_s);
    m_unlock->setIcon(ui::icon(u"Lock"_s, ui::IconTone::OnPrimary));
    m_bothHint->setWordWrap(true);
    m_bothHint->setAlignment(Qt::AlignCenter);
    ui::setTextRole(m_bothHint, ui::TextRole::Hint);
    for (QWidget *w :
         std::initializer_list<QWidget *>{m_password, m_unlock, m_or, m_useKey, m_bothHint}) {
        passwordLayout->addWidget(w);
    }
    m_passwordPage->setFixedWidth(width);
    m_key->setFixedWidth(width);

    m_reset->setFlat(true);
    auto *forgot = new QLabel(tr("Forgot the password and lost the keys? The library can only be "
                                 "reset, deleting the saved credentials."),
                              this);
    forgot->setWordWrap(true);
    forgot->setAlignment(Qt::AlignCenter);
    forgot->setFixedWidth(theme.px(24));
    ui::setTextRole(forgot, ui::TextRole::Hint);

    column->addWidget(logo, 0, Qt::AlignHCenter);
    column->addWidget(title, 0, Qt::AlignHCenter);
    column->addWidget(m_reason, 0, Qt::AlignHCenter);
    column->addWidget(m_error, 0, Qt::AlignHCenter);
    column->addWidget(m_passwordPage, 0, Qt::AlignHCenter);
    column->addWidget(m_key, 0, Qt::AlignHCenter);
    column->addSpacing(theme.px(0.5));
    column->addWidget(forgot, 0, Qt::AlignHCenter);
    column->addWidget(m_reset, 0, Qt::AlignHCenter);

    connect(m_password, &QLineEdit::returnPressed, this, &LockScreen::unlockWithPassword);
    connect(m_unlock, &QPushButton::clicked, this, &LockScreen::unlockWithPassword);
    connect(m_useKey, &QPushButton::clicked, this, [this] {
        m_pendingPassword.clear();
        useKey();
    });
    connect(m_key, &SecurityKeyStep::back, this, &LockScreen::showPassword);
    connect(m_key, &SecurityKeyStep::failed, this, &LockScreen::showError);
    connect(m_key, &SecurityKeyStep::secretRead, this,
            [this](const QString &id, const QByteArray &secret) {
                m_error->setVisible(false);
                setBusy(true);
                m_locker->unlockWithKey(id, secret, m_pendingPassword,
                                        [this](const core::Result<void> &done) {
                                            setBusy(false);
                                            if (!done) {
                                                showError(done.error().message);
                                                showPassword();
                                            }
                                        });
            });
    connect(m_reset, &QPushButton::clicked, this, &LockScreen::resetLibrary);
}

void LockScreen::prepare(int sessions)
{
    QString reason;
    switch (m_locker->reason()) {
    case Locker::Reason::Idle:
        reason = tr("Locked after %n minutes idle.", nullptr, m_locker->idleMinutes());
        break;
    case Locker::Reason::Screen:
        reason = tr("Locked with the screen.");
        break;
    case Locker::Reason::Hand:
        reason = tr("Locked.");
        break;
    case Locker::Reason::Start:
        reason = tr("Unlock to open the library.");
        break;
    }
    if (sessions > 0) {
        reason += u' ' + tr("%n sessions are still connected.", nullptr, sessions);
    }
    m_reason->setText(reason);
    m_password->clear();
    m_pendingPassword.clear();
    m_error->setVisible(false);
    setBusy(false);
    showPassword();
}

void LockScreen::showPassword()
{
    const std::optional<core::applock::Lock> lock = m_locker->lockState();
    const bool both = lock && lock->mode == core::applock::Mode::Both;
    const bool keys = lock && !lock->keys.isEmpty();
    m_or->setVisible(keys && !both);
    m_useKey->setVisible(keys && !both);
    m_bothHint->setVisible(both);
    m_unlock->setText(both ? tr("Continue") : tr("Unlock"));
    m_key->setVisible(false);
    m_passwordPage->setVisible(true);
    m_password->setFocus();
}

void LockScreen::useKey()
{
    const std::optional<core::applock::Lock> lock = m_locker->lockState();
    if (!lock) {
        return;
    }
    QList<SecurityKeyStep::Candidate> candidates;
    for (const core::applock::SecurityKey &k : lock->keys) {
        candidates.append({.id = k.id,
                           .name = k.name,
                           .pin = k.pin,
                           .credentialId = k.credentialId,
                           .hmacSalt = k.hmacSalt});
    }
    m_error->setVisible(false);
    m_passwordPage->setVisible(false);
    m_key->setVisible(true);
    m_key->start(candidates);
}

void LockScreen::unlockWithPassword()
{
    const QString password = m_password->text();
    if (password.isEmpty()) {
        showError(tr("Enter the master password."));
        return;
    }
    const std::optional<core::applock::Lock> lock = m_locker->lockState();
    if (lock && lock->mode == core::applock::Mode::Both) {
        m_pendingPassword = password;
        useKey();
        return;
    }
    setBusy(true);
    m_locker->unlockWithPassword(password, [this](const core::Result<void> &done) {
        setBusy(false);
        if (!done) {
            showError(done.error().message);
            m_password->selectAll();
            m_password->setFocus();
        }
    });
}

void LockScreen::resetLibrary()
{
    const auto answer = QMessageBox::warning(
        this, tr("Reset the library"),
        tr("Resetting deletes the saved passwords and keys. Collections, hosts and identities "
           "stay, without their credentials. This cannot be undone. Reset the library?"),
        QMessageBox::Reset | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer != QMessageBox::Reset) {
        return;
    }
    setBusy(true);
    m_locker->reset(QString(), [this](const core::Result<void> &done) {
        setBusy(false);
        if (done) {
            return;
        }
        if (!Locker::needsNewPassword(done.error())) {
            showError(done.error().message);
            return;
        }
        // Without a keyring the new key is kept under a new master password.
        PasswordDialog dialog(
            PasswordDialog::Kind::Set, PasswordDialog::Subject::Master, tr("New master password"),
            tr("The system keyring cannot be reached, so the reset library is locked with a new "
               "master password."),
            tr("Reset"),
            [this](const QString &, const QString &next, const PasswordDialog::Finish &finish) {
                m_locker->reset(next, [finish](const core::Result<void> &reset) {
                    finish(reset ? QString() : reset.error().message);
                });
            },
            this);
        dialog.exec();
    });
}

void LockScreen::showError(const QString &message)
{
    m_error->setText(message);
    m_error->setVisible(true);
}

void LockScreen::setBusy(bool busy)
{
    for (QWidget *w : std::initializer_list<QWidget *>{m_password, m_unlock, m_useKey, m_reset}) {
        w->setEnabled(!busy);
    }
}

} // namespace app
