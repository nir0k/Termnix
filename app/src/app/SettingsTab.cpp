#include "app/SettingsTab.h"

#include "app/ExchangeDialogs.h"
#include "app/KeyboardPage.h"
#include "app/Locker.h"
#include "app/Protector.h"
#include "app/SecurityPage.h"
#include "app/SettingsParts.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QStackedWidget>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

SettingsTab::SettingsTab(Settings &settings, Locker *locker, Protector *protector, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
    , m_locker(locker)
    , m_protector(protector)
    , m_sections(new QListWidget(this))
    , m_pages(new QStackedWidget(this))
{
    setProperty("page", true);
    setAttribute(Qt::WA_StyledBackground);
    const ui::Theme &theme = *ui::Theme::current();
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_sections->setProperty("pane", u"nav"_s);
    m_sections->setFrameShape(QFrame::NoFrame);
    m_sections->setFixedWidth(theme.px(13));
    m_sections->setIconSize(QSize(theme.px(1.0), theme.px(1.0)));
    layout->addWidget(m_sections);
    layout->addWidget(m_pages, 1);
    // Rows take their height from the interface size rather than from measuring the font: on some
    // desktops the font arrives a moment after the window shows, and rows measured before it
    // were too short for their text until the list was laid out again.
    const QSize row(theme.px(13), theme.px(2.1));
    const auto add = [this, row](const QString &glyph, const QString &name, QWidget *page) {
        auto *item = new QListWidgetItem(ui::icon(glyph), name);
        item->setSizeHint(row);
        m_sections->addItem(item);
        m_pages->addWidget(page);
    };
    add(u"Settings"_s, tr("General"), generalPage());
    add(u"Theme"_s, tr("Appearance"), appearancePage());
    add(u"Terminal"_s, tr("Terminal"), terminalPage());
    add(u"Link"_s, tr("Connection"), connectionPage());
    add(u"Folder"_s, tr("Files"), filesPage());
    add(u"Security"_s, tr("Security"), new SecurityPage(m_locker, m_protector, m_settings));
    add(u"Database"_s, tr("Data"), dataPage());
    add(u"Keyboard"_s, tr("Keyboard"), keyboardPage());
    add(u"Info"_s, tr("About"), aboutPage());
    connect(m_sections, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);
    connect(m_sections, &QListWidget::currentRowChanged, this, &SettingsTab::sectionChanged);
    m_sections->setCurrentRow(0);
}

void SettingsTab::showSection(int section)
{
    m_sections->setCurrentRow(std::clamp(section, 0, m_sections->count() - 1));
}

QWidget *SettingsTab::generalPage()
{
    auto *confirm = toggle(tr("Ask before closing a tab with a running session"));
    confirm->setChecked(m_settings.confirmCloseSession());
    connect(confirm, &QCheckBox::toggled, this,
            [this](bool on) { m_settings.setConfirmCloseSession(on); });

    auto *tray = toggle(tr("Show the icon in the system tray"));
    tray->setChecked(m_settings.trayIcon());
    auto *keep = new QRadioButton(tr("Keep running in the tray"));
    auto *quit = new QRadioButton(tr("Quit Termnix"));
    auto *closing = new QWidget;
    auto *closingLayout = new QVBoxLayout(closing);
    // Under the switch's text: the width of a switch and the gap after it.
    closingLayout->setContentsMargins(ui::Theme::current()->px(3.15), 0, 0, 0);
    auto *closingLabel = new QLabel(tr("When the window is closed"));
    ui::setTextRole(closingLabel, ui::TextRole::Label);
    closingLayout->addWidget(closingLabel);
    closingLayout->addWidget(keep);
    closingLayout->addWidget(
        hint(tr("Sessions stay connected; the tray icon brings the window back.")));
    closingLayout->addWidget(quit);
    (m_settings.closeToTray() ? keep : quit)->setChecked(true);
    closing->setVisible(tray->isChecked());
    connect(tray, &QCheckBox::toggled, this, [this, closing](bool on) {
        m_settings.setTrayIcon(on);
        closing->setVisible(on);
        Q_EMIT trayChanged();
    });
    connect(keep, &QRadioButton::toggled, this, [this](bool on) {
        m_settings.setCloseToTray(on);
        Q_EMIT trayChanged();
    });

    auto *language = new QComboBox;
    language->addItem(tr("System"), QString());
    language->addItem(u"English"_s, u"en"_s);
    language->addItem(u"Русский"_s, u"ru"_s);
    language->setCurrentIndex(std::max(0, language->findData(m_settings.language())));
    connect(language, &QComboBox::currentIndexChanged, this, [this, language] {
        m_settings.setLanguage(language->currentData().toString());
        Q_EMIT languageChanged();
    });

    auto *restore = toggle(tr("Open the tabs of the last run at start"));
    restore->setChecked(m_settings.restoreTabs());
    connect(restore, &QCheckBox::toggled, this, [this](bool on) { m_settings.setRestoreTabs(on); });

    auto *doubleClick = new ui::SegmentedControl;
    doubleClick->setObjectName(u"doubleClick"_s);
    doubleClick->addOption(tr("Connects"), static_cast<int>(DoubleClick::Connect));
    doubleClick->addOption(tr("Opens the files"), static_cast<int>(DoubleClick::Files));
    doubleClick->addOption(tr("Opens the editor"), static_cast<int>(DoubleClick::Edit));
    doubleClick->setValue(static_cast<int>(m_settings.doubleClick()));
    connect(doubleClick, &ui::SegmentedControl::changed, this, [this](const QVariant &value) {
        m_settings.setDoubleClick(static_cast<DoubleClick>(value.toInt()));
        Q_EMIT sidebarChanged();
    });

    return ui::settingsPage(
        {ui::settingsSection(
             sectionTitle(tr("Tabs")),
             {confirm, restore,
              hint(tr("Sessions connect again. Addresses connected to without saving them do not "
                      "come back."))}),
         ui::settingsSection(sectionTitle(tr("Double click on a host")),
                             {doubleClick, hint(tr("A host without files is connected to."))}),
         ui::settingsSection(sectionTitle(tr("System tray")), {tray, closing}),
         ui::settingsSection(sectionTitle(tr("Language")), {labelled(tr("Language"), language)})});
}

QWidget *SettingsTab::keyboardPage()
{
    return new KeyboardPage(Shortcuts::current());
}

QWidget *SettingsTab::dataPage()
{
    core::Library *library = m_protector->library();
    auto *buttons = new QWidget;
    auto *buttonsLayout = new QHBoxLayout(buttons);
    buttonsLayout->setContentsMargins(0, 0, 0, 0);
    auto *exportButton = new QPushButton(ui::icon(u"Upload"_s), tr("Export…"), buttons);
    auto *importButton = new QPushButton(ui::icon(u"Download"_s), tr("Import…"), buttons);
    buttonsLayout->addWidget(exportButton);
    buttonsLayout->addWidget(importButton);
    buttonsLayout->addStretch();
    connect(exportButton, &QPushButton::clicked, this, [this, library] {
        ExportDialog dialog(library, m_protector, this);
        dialog.exec();
    });
    connect(importButton, &QPushButton::clicked, this,
            [this, library] { importTermnixExport(library, this); });

    // How the library's key is kept now; it follows the app lock as it is turned on or off.
    auto *protection = hint(QString());
    const auto showProtection = [this, protection] {
        const std::optional<core::applock::Lock> lock =
            m_locker->isEnabled() ? m_locker->lockState() : std::nullopt;
        if (!lock) {
            protection->setText(tr("Secrets are encrypted in the library with a key kept in the "
                                   "system keyring."));
            return;
        }
        const auto keys = static_cast<int>(lock->keys.size());
        if (keys == 0) {
            protection->setText(tr("Secrets are encrypted in the library with a key that only "
                                   "the master password opens."));
        } else if (lock->mode == core::applock::Mode::Both) {
            protection->setText(tr("Secrets are encrypted in the library with a key that opens "
                                   "only with the master password and one of %n security keys.",
                                   nullptr, keys));
        } else {
            protection->setText(tr("Secrets are encrypted in the library with a key that the "
                                   "master password or one of %n security keys opens.",
                                   nullptr, keys));
        }
    };
    showProtection();
    connect(m_locker, &Locker::changed, protection, showProtection);

    auto *path = new QLabel(QDir::toNativeSeparators(library->path()));
    path->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    path->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return ui::settingsPage(
        {ui::settingsSection(sectionTitle(tr("Export and import")),
                             {buttons, hint(tr("Everything or chosen collections, with or without "
                                               "credentials, in a .termnix file."))}),
         ui::settingsSection(sectionTitle(tr("Storage")),
                             {labelled(tr("Library"), path), protection})});
}

QWidget *SettingsTab::aboutPage()
{
    auto *name = new QLabel(u"Termnix "_s + QStringLiteral(TERMNIX_VERSION));
    ui::setTextRole(name, ui::TextRole::SectionTitle);

    // What Termnix ships, with its licence; the texts are in the resources and in share/licenses.
    // Qt, OpenSSL and libsecret come with the KDE runtime.
    struct Notice
    {
        QString component;
        QString licence;
        QStringList files;
    };
    const QList<Notice> notices{
        {u"Termnix"_s, u"Apache-2.0"_s, {u"Termnix-Apache-2.0.txt"_s}},
        {u"libghostty-vt"_s, u"MIT"_s, {u"libghostty-vt-MIT.txt"_s}},
        {u"libssh"_s, u"LGPL-2.1"_s, {u"libssh-LGPL-2.1.txt"_s}},
        {u"libfido2"_s, u"BSD-2-Clause"_s, {u"libfido2-BSD-2-Clause.txt"_s}},
        {u"libcbor"_s, u"MIT"_s, {u"libcbor-MIT.txt"_s}},
        {tr("GitHub Primer colours"), u"MIT"_s, {u"GitHub-Primer-MIT.txt"_s}},
        {tr("Solarized colours"), u"MIT"_s, {u"Solarized-MIT.txt"_s}},
        {tr("Dracula colours"), u"MIT"_s, {u"Dracula-MIT.txt"_s}},
        {tr("Nord colours"), u"MIT"_s, {u"Nord-MIT.txt"_s}},
        {tr("Gruvbox colours"), u"MIT"_s, {u"Gruvbox-MIT.txt"_s}},
        {tr("One Dark and Light colours"), u"MIT"_s, {u"One-Dark-MIT.txt"_s}},
        {tr("Catppuccin colours"), u"MIT"_s, {u"Catppuccin-MIT.txt"_s}},
    };
    auto *list = new QWidget;
    auto *grid = new QGridLayout(list);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(ui::Theme::current()->px(1.0));
    grid->setColumnStretch(2, 1);
    for (qsizetype row = 0; row < notices.size(); ++row) {
        const Notice &notice = notices.at(row);
        auto *component = new QLabel(notice.component);
        ui::setTextRole(component, ui::TextRole::Label);
        auto *licence = new QLabel(notice.licence);
        ui::setTextRole(licence, ui::TextRole::Hint);
        auto *show = new QPushButton(tr("Licence"));
        show->setFlat(true);
        show->setToolTip(tr("Show the licence of %1").arg(notice.component));
        connect(show, &QPushButton::clicked, this,
                [this, notice] { showLicence(notice.component, notice.files); });
        const auto r = static_cast<int>(row);
        grid->addWidget(component, r, 0);
        grid->addWidget(licence, r, 1);
        grid->addWidget(show, r, 3);
    }
    return ui::settingsPage(
        {ui::settingsSection(
             sectionTitle(tr("About")),
             {name, hint(tr("SSH, SFTP, Telnet and serial connections. Apache-2.0."))}),
         ui::settingsSection(sectionTitle(tr("Licences")), {list})});
}

void SettingsTab::showLicence(const QString &component, const QStringList &files)
{
    QStringList texts;
    for (const QString &name : files) {
        QFile file(u":/licenses/"_s + name);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            qWarning("Reading the licence text %s failed", qPrintable(name));
            continue;
        }
        texts.append(QString::fromUtf8(file.readAll()).trimmed());
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Licence of %1").arg(component));
    const ui::Theme &theme = *ui::Theme::current();
    dialog.resize(theme.px(44), theme.px(36));
    auto *layout = new QVBoxLayout(&dialog);
    auto *text = new QPlainTextEdit(&dialog);
    text->setReadOnly(true);
    text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    text->setPlainText(texts.isEmpty() ? tr("The licence text cannot be read.")
                                       : texts.join(u"\n\n\n"_s));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    layout->addWidget(text, 1);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.exec();
}

} // namespace app
