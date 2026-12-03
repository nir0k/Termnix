#include "app/ExchangeDialogs.h"

#include "app/Confirm.h"
#include "app/FormParts.h"
#include "app/Pickers.h"
#include "app/RunAside.h"
#include "app/UnlockPage.h"
#include "core/Exchange.h"
#include "core/Library.h"
#include "core/Protection.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDate>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// The largest file an import reads; exports are far smaller.
constexpr qint64 MaxFileBytes = qint64{64} * 1024 * 1024;

/// Runs blocking work on a thread of its own and waits for it in a local event loop, so that
/// the windows keep drawing.
template <typename T> T waitAside(QObject *context, std::function<T()> work)
{
    QEventLoop loop;
    std::optional<T> result;
    runAside<T>(context, std::move(work), [&](T value) {
        result = std::move(value);
        loop.quit();
    });
    loop.exec();
    // The loop ends only once the result is in.
    return result.has_value() ? std::move(*result) : T{};
}

/// Makes a message bar: info or warning.
QFrame *banner(const QString &text, bool warning, QWidget *parent)
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *bar = new QFrame(parent);
    bar->setProperty("bannerBar", warning ? u"true"_s : u"info"_s);
    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(theme.px(0.75), theme.px(0.4), theme.px(0.75), theme.px(0.4));
    auto *label = new QLabel(text, bar);
    label->setWordWrap(true);
    layout->addWidget(label, 1);
    return bar;
}

/// The import of a Termnix export, with the translations of its texts.
class ImportFlow
{
    Q_DECLARE_TR_FUNCTIONS(app::ImportFlow)

public:
    /// Runs the import; see importTermnixExport().
    static void run(core::Library *library, QWidget *parent);

    /// Returns counts as text, such as "12 hosts, 5 collections, 4 identities, 3 keys".
    static QString counts(qsizetype hosts, qsizetype collections, qsizetype identities,
                          qsizetype keys, qsizetype serverKeys = 0)
    {
        QStringList parts;
        const auto add = [&](qsizetype n, const char *text) {
            if (n > 0) {
                parts.append(tr(text, nullptr, static_cast<int>(n)));
            }
        };
        add(hosts, QT_TR_N_NOOP("%n hosts"));
        add(collections, QT_TR_N_NOOP("%n collections"));
        add(identities, QT_TR_N_NOOP("%n identities"));
        add(keys, QT_TR_N_NOOP("%n keys"));
        add(serverKeys, QT_TR_N_NOOP("%n trusted server keys"));
        return parts.isEmpty() ? tr("nothing") : parts.join(u", "_s);
    }
};

} // namespace

ExportDialog::ExportDialog(core::Library *library, Protector *protector, QWidget *parent)
    : QDialog(parent)
    , m_library(library)
    , m_protector(protector)
    , m_error(new QLabel(this))
    , m_everything(new QRadioButton(tr("Everything"), this))
    , m_chosen(new QRadioButton(tr("Chosen collections"), this))
    , m_tree(new QTreeWidget(this))
    , m_summary(new QLabel(this))
    , m_lockedBox(new QFrame(this))
    , m_lockedRows(new QVBoxLayout)
    , m_credentials(new QCheckBox(tr("Include credentials"), this))
    , m_encrypt(new QCheckBox(tr("Encrypt with a password"), this))
    , m_passwordRows(new QWidget(this))
    , m_password(new QLineEdit(m_passwordRows))
    , m_repeat(new QLineEdit(m_passwordRows))
    , m_warning(banner(tr("The file will hold passwords and private keys unencrypted. Anyone who "
                          "gets it can use them."),
                       true, this))
{
    setWindowTitle(tr("Export data"));
    const ui::Theme &theme = *ui::Theme::current();
    setMinimumWidth(theme.px(36));
    auto *form = new QFormLayout;
    m_everything->setChecked(true);
    m_tree->setHeaderHidden(true);
    m_tree->setMinimumHeight(theme.px(9));
    m_tree->setIconSize(QSize(theme.px(1.0), theme.px(1.0)));
    ui::setTextRole(m_summary, ui::TextRole::Hint);
    m_summary->setWordWrap(true);

    // The locked items within the scope, each with its Unlock button.
    m_lockedBox->setProperty("bannerBar", u"info"_s);
    auto *lockedLayout = new QVBoxLayout(m_lockedBox);
    lockedLayout->setContentsMargins(theme.px(0.75), theme.px(0.5), theme.px(0.75), theme.px(0.5));
    lockedLayout->addLayout(m_lockedRows);

    auto *credentialsHint =
        new QLabel(tr("Passwords, private keys and passphrases of the exported hosts and "
                      "identities."),
                   this);
    ui::setTextRole(credentialsHint, ui::TextRole::Hint);
    credentialsHint->setWordWrap(true);
    m_encrypt->setChecked(true);
    auto *passwordForm = new QFormLayout(m_passwordRows);
    passwordForm->setContentsMargins(theme.px(1.7), 0, 0, 0);
    for (QLineEdit *field : {m_password, m_repeat}) {
        field->setEchoMode(QLineEdit::Password);
    }
    m_password->setPlaceholderText(
        tr("At least %n characters", nullptr, core::protection::MinPasswordLength));
    passwordForm->addRow(tr("Password"), m_password);
    passwordForm->addRow(tr("Repeat"), m_repeat);
    auto *info =
        banner(tr("Saved as a .termnix file. A lost password cannot be recovered."), false, this);

    form->addRow(m_everything);
    form->addRow(m_chosen);
    form->addRow(m_tree);
    form->addRow(m_summary);
    form->addRow(m_lockedBox);
    form->addRow(m_credentials);
    form->addRow(credentialsHint);
    form->addRow(m_encrypt);
    form->addRow(m_passwordRows);
    form->addRow(m_warning);
    form->addRow(info);
    m_export = dialogFrame(this, m_error, form, tr("Export…"));
    m_export->setIcon(ui::icon(u"Upload"_s, ui::IconTone::OnPrimary));

    connect(m_chosen, &QRadioButton::toggled, this, &ExportDialog::updateSummary);
    connect(m_tree, &QTreeWidget::itemChanged, this, &ExportDialog::updateSummary);
    connect(m_credentials, &QCheckBox::toggled, this, &ExportDialog::updateSummary);
    connect(m_encrypt, &QCheckBox::toggled, this, &ExportDialog::updateSummary);
    connect(m_export, &QPushButton::clicked, this, &ExportDialog::exportFile);
    connect(m_library, &core::Library::changed, this, &ExportDialog::refresh);
    connect(this, &QDialog::finished, this, &ExportDialog::relock);
    refresh();
}

void ExportDialog::refresh()
{
    if (m_unlocking) {
        return;
    }
    // The choices survive the rebuild; new collections come checked.
    QHash<QString, Qt::CheckState> states;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
        states.insert((*it)->data(0, Qt::UserRole).toString(), (*it)->checkState(0));
    }
    const QSignalBlocker blocker(m_tree);
    m_tree->clear();
    const std::function<void(QTreeWidgetItem *, const QString &)> add =
        [&](QTreeWidgetItem *parent, const QString &parentId) {
            for (const core::Collection &c : m_library->collections()) {
                if (c.parentId != parentId || !m_library->isUnlocked(c.protection)) {
                    continue;
                }
                auto *item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_tree);
                item->setText(0, c.name);
                item->setIcon(0, itemIcon(c.icon, c.color));
                item->setData(0, Qt::UserRole, c.id);
                item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
                item->setCheckState(0, states.value(c.id, Qt::Checked));
                add(item, c.id);
            }
        };
    add(nullptr, QString());
    m_tree->expandAll();
    updateSummary();
}

core::ExportScope ExportDialog::scope() const
{
    core::ExportScope scope;
    scope.everything = m_everything->isChecked();
    scope.credentials = m_credentials->isChecked();
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
        if ((*it)->checkState(0) == Qt::Checked) {
            scope.collectionIds.append((*it)->data(0, Qt::UserRole).toString());
        }
    }
    return scope;
}

void ExportDialog::updateSummary()
{
    m_tree->setVisible(m_chosen->isChecked());
    core::ExportScope counted = scope();
    counted.credentials = false;
    core::ExportNotes notes;
    const core::ExportData exported = core::gatherExport(*m_library, counted, &notes);
    QString text = ImportFlow::counts(exported.hosts.size(), exported.collections.size(),
                                      exported.identities.size(), exported.keys.size());
    if (notes.jumpHosts > 0) {
        text += u" · "_s + tr("including %n jump hosts outside the chosen collections", nullptr,
                              notes.jumpHosts);
    }
    m_summary->setText(text);

    // Rows go later: the Unlock button that led here may be among them.
    while (const QLayoutItem *item = m_lockedRows->takeAt(0)) {
        if (item->widget()) {
            item->widget()->deleteLater();
        }
        delete item;
    }
    if (!notes.lockedItems.isEmpty()) {
        auto *title = new QLabel(tr("%n protected items are locked and left out. Unlock them to "
                                    "export them.",
                                    nullptr, static_cast<int>(notes.lockedItems.size())),
                                 m_lockedBox);
        title->setWordWrap(true);
        m_lockedRows->addWidget(title);
    }
    const int size = ui::Theme::current()->px(1.0);
    for (const QString &id : std::as_const(notes.lockedItems)) {
        auto *row = new QWidget(m_lockedBox);
        auto *layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        auto *glyph = new QLabel(row);
        glyph->setPixmap(ui::icon(u"Lock"_s).pixmap(size, size));
        QString label = id;
        if (const std::optional<core::Collection> c = m_library->collection(id)) {
            label = c->name;
        } else if (const std::optional<core::Host> h = m_library->host(id)) {
            label = h->name;
        }
        auto *name = new QLabel(label, row);
        auto *button = new QPushButton(tr("Unlock…"), row);
        layout->addWidget(glyph);
        layout->addWidget(name, 1);
        layout->addWidget(button);
        m_lockedRows->addWidget(row);
        connect(button, &QPushButton::clicked, this, [this, id] { unlock(id); });
    }
    m_lockedBox->setVisible(!notes.lockedItems.isEmpty());
    m_passwordRows->setVisible(m_encrypt->isChecked());
    m_warning->setVisible(!m_encrypt->isChecked() && m_credentials->isChecked());
    adjustSize();
}

void ExportDialog::unlock(const QString &id)
{
    m_unlocking = true;
    const bool unlocked =
        askUnlock(m_protector, id,
                  tr("Stays unlocked while you export, and is locked again when the export "
                     "dialog closes."),
                  tr("Cancel"), this);
    m_unlocking = false;
    if (unlocked && !m_unlocked.contains(id)) {
        m_unlocked.append(id);
    }
    // Rebuilt from here, the rows go once this click is over.
    refresh();
}

void ExportDialog::exportFile()
{
    const core::ExportScope chosen = scope();
    const core::ExportData exported = core::gatherExport(*m_library, chosen);
    const QString password = m_encrypt->isChecked() ? m_password->text() : QString();
    QString problem;
    if (exported.hosts.isEmpty() && exported.collections.isEmpty()) {
        problem = tr("There is nothing to export.");
    } else if (m_encrypt->isChecked() && password.size() < core::protection::MinPasswordLength) {
        problem = tr("The password needs at least %n characters.", nullptr,
                     core::protection::MinPasswordLength);
    } else if (m_encrypt->isChecked() && password != m_repeat->text()) {
        problem = tr("The passwords do not match.");
    }
    m_error->setText(problem);
    m_error->setVisible(!problem.isEmpty());
    if (!problem.isEmpty()) {
        return;
    }
    const QString suggested = QDir::home().filePath(
        u"termnix-%1.termnix"_s.arg(QDate::currentDate().toString(Qt::ISODate)));
    QString path = QFileDialog::getSaveFileName(this, tr("Export data"), suggested,
                                                tr("Termnix export (*.termnix)"));
    if (path.isEmpty()) {
        return;
    }
    if (!path.endsWith(u".termnix")) {
        path += u".termnix"_s;
    }
    m_export->setEnabled(false);
    // Key derivation takes a moment.
    const auto bytes = waitAside<core::Result<QByteArray>>(
        this, [exported, password] { return core::writeExport(exported, password); });
    m_export->setEnabled(true);
    const core::Result<void> saved = bytes ? core::saveExportFile(path, *bytes)
                                           : core::Result<void>(std::unexpected(bytes.error()));
    if (!saved) {
        qWarning("Exporting failed: %s", qPrintable(saved.error().detail));
        m_error->setText(saved.error().message.isEmpty() ? tr("The export cannot be saved.")
                                                         : saved.error().message);
        m_error->setVisible(true);
        return;
    }
    qInfo("Exported %lld hosts", static_cast<long long>(exported.hosts.size()));
    QMessageBox::information(
        this, tr("Export data"),
        tr("Exported %1 to %2.")
            .arg(ImportFlow::counts(exported.hosts.size(), exported.collections.size(),
                                    exported.identities.size(), exported.keys.size()),
                 QFileInfo(path).fileName()));
    accept();
}

void ExportDialog::relock()
{
    for (const QString &id : std::as_const(m_unlocked)) {
        if (m_library->isUnlocked(id)) {
            m_library->lockItem(id);
        }
    }
    m_unlocked.clear();
}

void ImportFlow::run(core::Library *library, QWidget *parent)
{
    const QString path =
        QFileDialog::getOpenFileName(parent, tr("Import a Termnix export"), QDir::homePath(),
                                     tr("Termnix export (*.termnix);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (file.size() > MaxFileBytes || !file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(parent, tr("Import"), tr("The file cannot be read."));
        return;
    }
    const QByteArray bytes = file.readAll();
    const core::Result<bool> encrypted = core::isEncryptedExport(bytes);
    if (!encrypted) {
        QMessageBox::warning(parent, tr("Import"), encrypted.error().message);
        return;
    }
    // An encrypted file asks for its password until it opens or the person gives up.
    std::optional<core::ExportData> data;
    QString prompt = tr("Password of “%1”").arg(QFileInfo(path).fileName());
    while (!data) {
        QString password;
        if (*encrypted) {
            bool ok = false;
            password = QInputDialog::getText(parent, tr("Import"), prompt, QLineEdit::Password,
                                             QString(), &ok);
            if (!ok) {
                return;
            }
        }
        const auto read = waitAside<core::Result<core::ExportData>>(
            parent, [bytes, password] { return core::readExport(bytes, password); });
        if (read) {
            data = *read;
        } else if (*encrypted) {
            prompt = read.error().message + u"\n\n"_s +
                     tr("Password of “%1”").arg(QFileInfo(path).fileName());
        } else {
            QMessageBox::warning(parent, tr("Import"), read.error().message);
            return;
        }
    }
    const QString what = counts(data->hosts.size(), data->collections.size(),
                                data->identities.size(), data->keys.size(), data->hostKeys.size());
    if (!confirm(parent, {.title = tr("Import"),
                          .text = tr("Add %1 from “%2”? Everything is added anew, next to what the "
                                     "library holds.")
                                      .arg(what, QFileInfo(path).fileName()),
                          .accept = tr("Add")})) {
        return;
    }
    const core::Result<core::ImportSummary> summary = library->importData(*data);
    if (!summary) {
        qWarning("Importing failed: %s", qPrintable(summary.error().detail));
        QMessageBox::warning(parent, tr("Import"),
                             summary.error().message.isEmpty() ? tr("The import failed.")
                                                               : summary.error().message);
        return;
    }
    qInfo("Imported %d hosts", summary->hosts);
    QString text = tr("Added %1.")
                       .arg(counts(summary->hosts, summary->collections, summary->identities,
                                   summary->keys, summary->hostKeys));
    if (summary->reused > 0) {
        text += u' ' + tr("%n identities and keys were in the library already and are used as "
                          "they are.",
                          nullptr, summary->reused);
    }
    if (summary->conflictingHostKeys > 0) {
        text += u' ' + tr("%n trusted server keys were left out: the library trusts other keys for "
                          "their servers.",
                          nullptr, summary->conflictingHostKeys);
    }
    if (summary->missingKeys > 0) {
        text += u' ' + tr("%n keys came without their private part: the hosts that used them "
                          "need a key again.",
                          nullptr, summary->missingKeys);
    }
    QMessageBox::information(parent, tr("Import"), text);
}

void importTermnixExport(core::Library *library, QWidget *parent)
{
    ImportFlow::run(library, parent);
}

} // namespace app
