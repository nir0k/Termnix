// The settings' pages of sessions and transfers: Connection and Files. The settings themselves are
// in SettingsTab.cpp.

#include "app/SettingsParts.h"
#include "app/SettingsTab.h"
#include "core/Model.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// Creates a number field with a range and a value.
QSpinBox *number(const QString &name, int least, int most, int value)
{
    auto *box = new QSpinBox;
    box->setObjectName(name);
    box->setRange(least, most);
    box->setValue(value);
    return box;
}

} // namespace

QWidget *SettingsTab::connectionPage()
{
    const ConnectionSettings c = m_settings.connection();
    auto *user = new QLineEdit(c.user);
    user->setObjectName(u"defaultUser"_s);
    user->setPlaceholderText(tr("None"));
    user->setMinimumWidth(ui::Theme::current()->px(14));
    auto *keepAliveOn = toggle(tr("Keep-alive for new hosts"));
    keepAliveOn->setObjectName(u"keepAliveOn"_s);
    keepAliveOn->setChecked(c.keepAlive > 0);
    QSpinBox *keepAlive =
        number(u"keepAlive"_s, 5, 3600, c.keepAlive > 0 ? c.keepAlive : core::DefaultKeepAlive);
    keepAlive->setSuffix(tr(" s"));
    keepAlive->setEnabled(c.keepAlive > 0);
    QSpinBox *timeout = number(u"timeout"_s, 1, 300, c.timeout);
    timeout->setSuffix(tr(" s"));
    QSpinBox *attempts = number(u"attempts"_s, 0, 100, c.attempts);
    attempts->setSpecialValueText(tr("Never"));
    QSpinBox *retryAfter = number(u"retryAfter"_s, 1, 300, c.retryAfter);
    retryAfter->setSuffix(tr(" s"));
    retryAfter->setEnabled(c.attempts > 0);

    const auto store = [=, this] {
        keepAlive->setEnabled(keepAliveOn->isChecked());
        retryAfter->setEnabled(attempts->value() > 0);
        m_settings.setConnection({.keepAlive = keepAliveOn->isChecked() ? keepAlive->value() : 0,
                                  .timeout = timeout->value(),
                                  .attempts = attempts->value(),
                                  .retryAfter = retryAfter->value(),
                                  .user = user->text().trimmed()});
    };
    connect(user, &QLineEdit::textChanged, this, store);
    connect(keepAliveOn, &QCheckBox::toggled, this, store);
    for (const QSpinBox *box : {keepAlive, timeout, attempts, retryAfter}) {
        connect(box, &QSpinBox::valueChanged, this, store);
    }
    return ui::settingsPage(
        {ui::settingsSection(
             sectionTitle(tr("New hosts")),
             {labelled(tr("Username"), user),
              hint(tr("Filled in for new hosts, and used for addresses typed without one.")),
              ui::settingsRow({keepAliveOn, keepAlive}),
              hint(tr("Each saved host keeps its own keep-alive."))}),
         ui::settingsSection(sectionTitle(tr("Connecting")),
                             {labelled(tr("Timeout"), timeout),
                              hint(tr("How long each step of connecting may take."))}),
         ui::settingsSection(
             sectionTitle(tr("A lost connection")),
             {labelled(tr("Try again"), attempts), labelled(tr("Wait before"), retryAfter)})});
}

QWidget *SettingsTab::filesPage()
{
    const FileSettings f = m_settings.files();
    auto *folder = new QLineEdit(QDir::toNativeSeparators(f.downloads));
    folder->setObjectName(u"downloads"_s);
    folder->setPlaceholderText(tr("The desktop's downloads folder"));
    folder->setMinimumWidth(ui::Theme::current()->px(18));
    auto *choose = new QToolButton;
    choose->setIcon(ui::icon(u"Folder"_s));
    choose->setToolTip(tr("Choose a folder"));
    auto *hidden = toggle(tr("Show hidden files"));
    hidden->setObjectName(u"showHidden"_s);
    hidden->setChecked(f.showHidden);
    auto *conflict = new ui::SegmentedControl;
    conflict->setObjectName(u"conflict"_s);
    conflict->addOption(tr("Ask"), static_cast<int>(Conflict::Ask));
    conflict->addOption(tr("Replace"), static_cast<int>(Conflict::Replace));
    conflict->addOption(tr("Skip"), static_cast<int>(Conflict::Skip));
    conflict->setValue(static_cast<int>(f.conflict));

    const auto store = [=, this] {
        m_settings.setFiles({.downloads = QDir::fromNativeSeparators(folder->text().trimmed()),
                             .showHidden = hidden->isChecked(),
                             .conflict = static_cast<Conflict>(conflict->value().toInt())});
    };
    connect(folder, &QLineEdit::textChanged, this, store);
    connect(choose, &QToolButton::clicked, this, [this, folder] {
        const QString chosen =
            QFileDialog::getExistingDirectory(this, tr("Choose a folder"), folder->text());
        if (!chosen.isEmpty()) {
            folder->setText(QDir::toNativeSeparators(chosen));
        }
    });
    connect(hidden, &QCheckBox::toggled, this, store);
    connect(conflict, &ui::SegmentedControl::changed, this, store);
    return ui::settingsPage(
        {ui::settingsSection(
             sectionTitle(tr("Downloads")),
             {labelled(tr("Folder"), ui::settingsRow({folder, choose})),
              hint(tr("Files open on it on this computer's side, and downloads beside a terminal "
                      "go there."))}),
         ui::settingsSection(sectionTitle(tr("Lists")),
                             {hidden, hint(tr("Views opened from now on start so."))}),
         ui::settingsSection(sectionTitle(tr("When a file exists already")), {conflict})});
}

} // namespace app
