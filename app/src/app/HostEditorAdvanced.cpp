#include "app/FormParts.h"
#include "app/ForwardDialog.h"
#include "app/HostEditor.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QStringDecoder>
#include <QToolButton>
#include <QVBoxLayout>

// The host editor's folded Advanced section: keep-alive, startup command and encoding. The rest of
// the editor is in HostEditor.cpp.

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// Returns how an encoding is shown: its name and the script it is for.
QString encodingText(const QString &name)
{
    static const QHash<QString, const char *> scripts{
        {u"windows-1251"_s, QT_TRANSLATE_NOOP("app::HostEditor", "Cyrillic")},
        {u"KOI8-R"_s, QT_TRANSLATE_NOOP("app::HostEditor", "Cyrillic")},
        {u"IBM866"_s, QT_TRANSLATE_NOOP("app::HostEditor", "Cyrillic, DOS")},
        {u"ISO-8859-1"_s, QT_TRANSLATE_NOOP("app::HostEditor", "Western European")},
        {u"ISO-8859-2"_s, QT_TRANSLATE_NOOP("app::HostEditor", "Central European")},
        {u"ISO-8859-5"_s, QT_TRANSLATE_NOOP("app::HostEditor", "Cyrillic")},
        {u"windows-1252"_s, QT_TRANSLATE_NOOP("app::HostEditor", "Western European")},
        {u"Shift_JIS"_s, QT_TRANSLATE_NOOP("app::HostEditor", "Japanese")},
        {u"GB18030"_s, QT_TRANSLATE_NOOP("app::HostEditor", "Chinese")},
        {u"EUC-KR"_s, QT_TRANSLATE_NOOP("app::HostEditor", "Korean")},
    };
    const char *script = scripts.value(name);
    return script ? name + u" — " + HostEditor::tr(script) : name;
}

} // namespace

QWidget *HostEditor::buildAdvanced()
{
    const ui::Theme &theme = *ui::Theme::current();
    m_advancedSection = new QFrame(this);
    m_advancedSection->setProperty("section", true);
    auto *layout = new QVBoxLayout(m_advancedSection);
    const int pad = theme.px(1);
    layout->setContentsMargins(pad, pad, pad, pad);
    layout->setSpacing(theme.px(0.75));

    auto *head = new QHBoxLayout;
    m_advancedToggle = new QToolButton(m_advancedSection);
    m_advancedToggle->setText(tr("Advanced"));
    m_advancedToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_advancedToggle->setCheckable(true);
    m_advancedToggle->setIcon(ui::icon(u"ChevronRight"_s));
    auto *hint =
        new QLabel(tr("Port forwarding, keep-alive, startup command, encoding"), m_advancedSection);
    ui::setTextRole(hint, ui::TextRole::Hint);
    hint->setWordWrap(true);
    head->addWidget(m_advancedToggle);
    head->addWidget(hint, 1);
    layout->addLayout(head);

    m_advancedBody = new QWidget(m_advancedSection);
    m_advancedForm = new QFormLayout(m_advancedBody);
    m_advancedForm->setContentsMargins(0, 0, 0, 0);
    m_advancedForm->setHorizontalSpacing(theme.px(1));
    m_advancedForm->setVerticalSpacing(theme.px(0.6));
    m_advancedForm->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_advancedForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_advancedForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_keepAliveRow = new QWidget(m_advancedBody);
    auto *keepAliveLayout = new QHBoxLayout(m_keepAliveRow);
    keepAliveLayout->setContentsMargins(0, 0, 0, 0);
    m_keepAliveOn = new QCheckBox(tr("Send after"), m_keepAliveRow);
    m_keepAliveOn->setProperty("switch", true);
    m_keepAlive = new QSpinBox(m_keepAliveRow);
    m_keepAlive->setRange(1, 3600);
    m_keepAlive->setSuffix(tr(" s"));
    m_keepAlive->setEnabled(false);
    keepAliveLayout->addWidget(m_keepAliveOn);
    keepAliveLayout->addWidget(m_keepAlive);
    keepAliveLayout->addStretch();
    connect(m_keepAliveOn, &QCheckBox::toggled, m_keepAlive, &QWidget::setEnabled);
    m_keepAlive->setToolTip(tr("Seconds without data after which the session tells the server it "
                               "is alive, so that routers on the way keep it"));
    m_startupCommand = new QLineEdit(m_advancedBody);
    m_startupCommand->setPlaceholderText(tr("Typed into the shell once it opens"));
    m_encoding = new QComboBox(m_advancedBody);

    // The rules are listed as OpenSSH writes them; a dialog adds or changes one.
    m_forwardsRow = new QWidget(m_advancedBody);
    auto *forwardsLayout = new QVBoxLayout(m_forwardsRow);
    forwardsLayout->setContentsMargins(0, 0, 0, 0);
    forwardsLayout->setSpacing(theme.px(0.4));
    m_forwardList = new QListWidget(m_forwardsRow);
    // The application's font may be sized in pixels or in points; the list follows it.
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    if (font().pixelSize() > 0) {
        mono.setPixelSize(font().pixelSize());
    } else {
        mono.setPointSizeF(font().pointSizeF());
    }
    m_forwardList->setFont(mono);
    auto *buttons = new QHBoxLayout;
    auto *add = new QPushButton(ui::icon(u"Add"_s), tr("Add…"), m_forwardsRow);
    auto *change = new QPushButton(tr("Change…"), m_forwardsRow);
    auto *remove = new QPushButton(tr("Remove"), m_forwardsRow);
    buttons->addWidget(add);
    buttons->addWidget(change);
    buttons->addWidget(remove);
    buttons->addStretch();
    forwardsLayout->addWidget(m_forwardList);
    forwardsLayout->addLayout(buttons);
    const auto updateButtons = [this, change, remove] {
        const bool chosen = m_forwardList->currentRow() >= 0;
        change->setEnabled(chosen);
        remove->setEnabled(chosen);
    };
    connect(m_forwardList, &QListWidget::currentRowChanged, this, updateButtons);
    connect(m_forwardList, &QListWidget::itemActivated, this,
            [this] { editForward(m_forwardList->currentRow()); });
    connect(add, &QPushButton::clicked, this, [this] { editForward(-1); });
    connect(change, &QPushButton::clicked, this,
            [this] { editForward(m_forwardList->currentRow()); });
    connect(remove, &QPushButton::clicked, this, [this] {
        const int row = m_forwardList->currentRow();
        if (row >= 0) {
            m_forwards.removeAt(row);
            showForwards();
        }
    });
    updateButtons();

    m_advancedForm->addRow(tr("Port forwarding"), m_forwardsRow);
    m_advancedForm->addRow(tr("Keep-alive"), m_keepAliveRow);
    m_advancedForm->addRow(tr("Startup command"), m_startupCommand);
    m_advancedForm->addRow(tr("Encoding"), leftAligned(m_encoding));
    m_advancedBody->setVisible(false);
    layout->addWidget(m_advancedBody);

    connect(m_advancedToggle, &QToolButton::toggled, this, [this](bool open) {
        m_advancedBody->setVisible(open);
        m_advancedToggle->setIcon(ui::icon(open ? u"ChevronDown"_s : u"ChevronRight"_s));
    });
    return m_advancedSection;
}

void HostEditor::loadAdvanced()
{
    const core::Host &h = m_host;
    m_forwards = h.forwards;
    showForwards();
    m_keepAliveOn->setChecked(h.keepAlive > 0);
    m_keepAlive->setValue(h.keepAlive > 0 ? h.keepAlive : core::DefaultKeepAlive);
    m_startupCommand->setText(h.startupCommand);
    // Only the encodings this Qt can convert are offered, and the host's own in any case.
    m_encoding->clear();
    for (const QString &name : core::hostEncodings()) {
        if (name == h.encoding || QStringDecoder(name.toLatin1().constData()).isValid()) {
            m_encoding->addItem(encodingText(name), name);
        }
    }
    if (m_encoding->findData(h.encoding) < 0) {
        m_encoding->addItem(h.encoding, h.encoding);
    }
    m_encoding->setCurrentIndex(m_encoding->findData(h.encoding));
    const core::Host defaults;
    m_advancedToggle->setChecked(h.keepAlive != defaults.keepAlive || !h.startupCommand.isEmpty() ||
                                 h.encoding != defaults.encoding || !h.forwards.isEmpty());
}

void HostEditor::saveAdvanced(core::Host &host) const
{
    const bool ssh = host.protocol == core::Protocol::Ssh;
    host.jumpHostId = ssh ? m_jumpHost->currentData().toString() : QString();
    host.forwards = ssh ? m_forwards : QList<core::Forward>();
    host.keepAlive = m_keepAliveOn->isChecked() ? m_keepAlive->value() : 0;
    // Kept as typed: a leading space keeps a command out of many shells' history.
    host.startupCommand = m_startupCommand->text();
    host.encoding = m_encoding->currentData().toString();
}

void HostEditor::editForward(int index)
{
    ForwardDialog dialog(index >= 0 ? m_forwards.at(index) : core::Forward(), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    if (index >= 0) {
        m_forwards[index] = dialog.forward();
    } else {
        m_forwards.append(dialog.forward());
        index = static_cast<int>(m_forwards.size()) - 1;
    }
    showForwards();
    m_forwardList->setCurrentRow(index);
}

void HostEditor::showForwards()
{
    m_forwardList->clear();
    for (const core::Forward &f : std::as_const(m_forwards)) {
        m_forwardList->addItem(core::forwardText(f));
    }
    // As tall as its rules, up to six, so that one rule does not take a big empty box.
    const int rows = static_cast<int>(std::min<qsizetype>(m_forwards.size(), 6));
    if (rows > 0) {
        m_forwardList->setFixedHeight(m_forwardList->sizeHintForRow(0) * rows +
                                      2 * m_forwardList->frameWidth());
    }
    m_forwardList->setVisible(rows > 0);
}

} // namespace app
