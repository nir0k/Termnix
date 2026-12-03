#include "app/SchemePicker.h"

#include "app/Confirm.h"
#include "app/OwnSchemes.h"
#include "app/SchemeEditor.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QFileDialog>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// How many cards stand in a row.
constexpr int Columns = 3;

/// Returns a swatch of a scheme: its background with a stroke in its text's colour.
QIcon swatch(const terminal::Scheme &scheme)
{
    const int size = ui::Theme::current()->px(1);
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(ui::Theme::current()->roles().outline, 1));
    p.setBrush(scheme.background);
    p.drawRoundedRect(QRectF(0.5, 0.5, size - 1, size - 1), 3, 3);
    p.setPen(QPen(scheme.foreground, 2));
    p.drawLine(QPointF(size * 0.25, size * 0.5), QPointF(size * 0.75, size * 0.5));
    return pixmap;
}

} // namespace

SchemeCard::SchemeCard(terminal::Scheme scheme, QWidget *parent)
    : QAbstractButton(parent)
    , m_scheme(std::move(scheme))
{
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    showScheme(m_scheme);
}

void SchemeCard::showScheme(const terminal::Scheme &scheme)
{
    m_scheme = scheme;
    setToolTip(scheme.name);
    setAccessibleName(scheme.name);
    update();
}

QSize SchemeCard::sizeHint() const
{
    const ui::Theme &t = *ui::Theme::current();
    return {t.px(11), t.px(6.6)};
}

void SchemeCard::paintEvent(QPaintEvent * /*event*/)
{
    const ui::Theme &t = *ui::Theme::current();
    const ui::Roles &r = t.roles();
    const terminal::Scheme &s = m_scheme;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QColor edge = underMouse() ? r.outline : r.outlineVariant;
    if (isChecked()) {
        edge = r.primary;
    }
    QPen border(edge);
    border.setWidthF(isChecked() ? 2.0 : 1.0);
    p.setPen(border);
    p.setBrush(r.surface);
    p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), t.px(0.6), t.px(0.6));
    const int pad = t.px(0.4);
    const QRect sample(pad, pad, width() - (2 * pad), height() - pad - t.px(1.9));
    p.setPen(Qt::NoPen);
    p.setBrush(s.background);
    p.drawRoundedRect(sample, t.px(0.35), t.px(0.35));
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPixelSize(std::max(8, t.px(0.7)));
    p.setFont(mono);
    const int line = QFontMetrics(mono).height();
    int y = sample.top() + t.px(0.3) + QFontMetrics(mono).ascent();
    const int x = sample.left() + t.px(0.4);
    const auto run = [&](int &cx, const QString &text, const QColor &color) {
        p.setPen(color);
        p.drawText(cx, y, text);
        cx += QFontMetrics(mono).horizontalAdvance(text);
    };
    int cx = x;
    run(cx, QStringLiteral("me@host"), s.ansi[2]);
    run(cx, QStringLiteral(":"), s.foreground);
    run(cx, QStringLiteral("~/app"), s.ansi[4]);
    run(cx, QStringLiteral("$ ls"), s.foreground);
    y += line;
    cx = x;
    run(cx, QStringLiteral("src  "), s.ansi[4]);
    run(cx, QStringLiteral("run.sh  "), s.ansi[2]);
    run(cx, QStringLiteral("err.log"), s.ansi[1]);
    y += line;
    cx = x;
    run(cx, QStringLiteral("warning "), s.ansi[3]);
    run(cx, QStringLiteral("# note"), s.ansi[6]);
    p.setFont(t.font(ui::TextRole::BodySmall));
    p.setPen(r.onSurface);
    p.drawText(QRect(pad, sample.bottom() + t.px(0.2), width() - (2 * pad), t.px(1.4)),
               Qt::AlignLeft | Qt::AlignVCenter, s.name);
}

SchemePicker::SchemePicker(QWidget *parent)
    : QWidget(parent)
    , m_grid(new QGridLayout)
    , m_error(new QLabel(this))
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(theme.px(0.6));
    m_grid->setSpacing(theme.px(0.6));
    layout->addLayout(m_grid);
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(theme.px(0.5));
    auto *importButton = new QPushButton(ui::icon(u"Download"_s), tr("Import…"), this);
    auto *create = new QPushButton(ui::icon(u"Add"_s), tr("New from this one…"), this);
    m_edit = new QPushButton(ui::icon(u"Edit"_s), tr("Edit…"), this);
    m_delete = new QPushButton(ui::icon(u"Delete"_s), tr("Delete"), this);
    importButton->setToolTip(tr("Schemes of Konsole, Windows Terminal, iTerm2 and base16"));
    importButton->setObjectName(u"schemeImport"_s);
    create->setObjectName(u"schemeNew"_s);
    m_edit->setObjectName(u"schemeEdit"_s);
    m_delete->setObjectName(u"schemeDelete"_s);
    for (QPushButton *button : {importButton, create, m_edit, m_delete}) {
        buttons->addWidget(button);
    }
    buttons->addStretch();
    layout->addLayout(buttons);
    m_error->setProperty("inlineError", true);
    m_error->setWordWrap(true);
    m_error->setVisible(false);
    layout->addWidget(m_error);
    m_group.setExclusive(true);
    connect(&m_group, &QButtonGroup::idClicked, this,
            [this](int index) { choose(m_ids.value(index)); });
    connect(importButton, &QPushButton::clicked, this, &SchemePicker::importFiles);
    connect(create, &QPushButton::clicked, this, &SchemePicker::createScheme);
    connect(m_edit, &QPushButton::clicked, this, &SchemePicker::editScheme);
    connect(m_delete, &QPushButton::clicked, this, &SchemePicker::deleteScheme);
    connect(ui::Theme::current(), &ui::Theme::changed, this, qOverload<>(&QWidget::update));
    if (OwnSchemes::current()) {
        connect(OwnSchemes::current(), &OwnSchemes::changed, this, &SchemePicker::rebuild);
    } else {
        importButton->setEnabled(false);
        create->setEnabled(false);
    }
    rebuild();
}

void SchemePicker::rebuild()
{
    // The button of a card that asked for it may still be handling its click.
    for (QAbstractButton *button : m_group.buttons()) {
        m_group.removeButton(button);
        m_grid->removeWidget(button);
        button->hide();
        button->deleteLater();
    }
    m_ids = ids();
    for (qsizetype i = 0; i < m_ids.size(); ++i) {
        auto *card = new SchemeCard(terminal::scheme(m_ids.at(i)), this);
        m_group.addButton(card, static_cast<int>(i));
        m_grid->addWidget(card, static_cast<int>(i / Columns), static_cast<int>(i % Columns));
    }
    setScheme(m_scheme);
}

void SchemePicker::setScheme(const QString &id)
{
    m_scheme = terminal::schemeExists(id) ? id : terminal::defaultScheme().id;
    if (QAbstractButton *button = m_group.button(static_cast<int>(m_ids.indexOf(m_scheme)))) {
        button->setChecked(true);
    }
    updateButtons();
}

void SchemePicker::updateButtons()
{
    const bool own = !terminal::isBuiltInScheme(m_scheme);
    m_edit->setEnabled(own);
    m_delete->setEnabled(own);
    const QString why = own ? QString() : tr("Built-in schemes stay as they are.");
    m_edit->setToolTip(why);
    m_delete->setToolTip(why);
}

void SchemePicker::choose(const QString &id)
{
    showError(QString());
    setScheme(id);
    Q_EMIT schemeChosen(m_scheme);
}

void SchemePicker::showError(const QString &text)
{
    m_error->setText(text);
    m_error->setVisible(!text.isEmpty());
}

void SchemePicker::importFiles()
{
    const QStringList files = QFileDialog::getOpenFileNames(
        this, tr("Import colour schemes"), QString(),
        tr("Colour schemes (*.colorscheme *.json *.itermcolors *.yaml *.yml);;All files (*)"));
    QString imported;
    QStringList problems;
    for (const QString &file : files) {
        const core::Result<QStringList> ids = OwnSchemes::current()->import(file);
        if (ids) {
            imported = ids->constFirst();
        } else {
            qWarning("Importing a colour scheme failed: %s", qPrintable(ids.error().detail));
            problems.append(QFileInfo(file).fileName() + u": "_s + ids.error().message);
        }
    }
    if (!imported.isEmpty()) {
        choose(imported);
    }
    showError(problems.join(u'\n'));
}

void SchemePicker::createScheme()
{
    terminal::Scheme scheme = terminal::scheme(m_scheme);
    scheme.id.clear();
    scheme.name = tr("%1 (copy)").arg(scheme.name);
    SchemeEditor dialog(scheme, tr("New colour scheme"), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const core::Result<QString> id = OwnSchemes::current()->save(dialog.scheme());
    if (id) {
        choose(*id);
    } else {
        showError(id.error().message);
    }
}

void SchemePicker::editScheme()
{
    SchemeEditor dialog(terminal::scheme(m_scheme), tr("Edit the colour scheme"), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const core::Result<QString> id = OwnSchemes::current()->save(dialog.scheme());
    showError(id ? QString() : id.error().message);
}

void SchemePicker::deleteScheme()
{
    if (!confirm(this, {.title = tr("Delete the colour scheme"),
                        .text = tr("“%1” is deleted. Terminals that use it take the default one.")
                                    .arg(terminal::scheme(m_scheme).name),
                        .accept = tr("Delete"),
                        .warning = true})) {
        return;
    }
    if (const core::Result<void> removed = OwnSchemes::current()->remove(m_scheme); !removed) {
        showError(removed.error().message);
        return;
    }
    choose(terminal::defaultScheme().id);
}

QStringList SchemePicker::ids()
{
    return terminal::schemeIds();
}

void fillSchemes(QComboBox *combo, const QString &none, const QString &current)
{
    combo->clear();
    combo->addItem(none, QString());
    for (const QString &id : terminal::schemeIds()) {
        const terminal::Scheme scheme = terminal::scheme(id);
        combo->addItem(swatch(scheme), scheme.name, id);
    }
    if (combo->findData(current) < 0) {
        combo->addItem(QCoreApplication::translate("app::SchemePicker",
                                                   "A scheme that is not on this computer"),
                       current);
    }
    combo->setCurrentIndex(combo->findData(current));
}

} // namespace app
