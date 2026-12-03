#include "app/InfoRows.h"

#include "app/InfoPanel.h"
#include "app/Pane.h"
#include "ui/Icons.h"

#include <QFontDatabase>
#include <QHBoxLayout>
#include <QProgressBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace app {

QLabel *textLabel(const QString &text, ui::TextRole role, bool selectable)
{
    auto *label = new QLabel(text);
    ui::setTextRole(label, role);
    // What a host says of itself is text, whatever it looks like.
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    if (selectable) {
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    }
    return label;
}

QLabel *codeLabel(const QString &text)
{
    QLabel *label = textLabel(text, ui::TextRole::Body, true);
    label->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    return label;
}

QWidget *section(const QString &title, QVBoxLayout **rows)
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *box = new QWidget;
    auto *column = new QVBoxLayout(box);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(theme.px(0.4));
    column->addWidget(textLabel(title, ui::TextRole::Label));
    *rows = column;
    return box;
}

QWidget *foldedSection(const QString &title, const QString &name, bool *open, QVBoxLayout **rows)
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *box = new QWidget;
    auto *column = new QVBoxLayout(box);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(theme.px(0.4));
    auto *toggle = new QToolButton(box);
    toggle->setObjectName(name);
    toggle->setText(title);
    toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toggle->setProperty("foldTitle", true);
    column->addWidget(toggle, 0, Qt::AlignLeft);
    auto *body = new QWidget(box);
    *rows = new QVBoxLayout(body);
    (*rows)->setContentsMargins(0, 0, 0, 0);
    (*rows)->setSpacing(theme.px(0.4));
    column->addWidget(body);
    const auto show = [toggle, body, open] {
        body->setVisible(*open);
        toggle->setIcon(ui::icon(*open ? u"ChevronDown"_s : u"ChevronRight"_s));
    };
    show();
    // At the press: a reading between the press and the release replaces the button.
    QObject::connect(toggle, &QToolButton::pressed, body, [open, show] {
        *open = !*open;
        show();
    });
    return box;
}

QWidget *usageRow(const QString &name, const QString &hint, const QString &amounts, double share,
                  bool space)
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *row = new QWidget;
    auto *column = new QVBoxLayout(row);
    column->setContentsMargins(0, 0, 0, theme.px(0.2));
    column->setSpacing(theme.px(0.2));
    auto *line = new QHBoxLayout;
    line->setSpacing(theme.px(0.5));
    line->addWidget(textLabel(name, ui::TextRole::Body, true), 1);
    QLabel *value = textLabel(amounts, ui::TextRole::Hint);
    value->setWordWrap(false);
    value->setAlignment(Qt::AlignRight | Qt::AlignTop);
    line->addWidget(value, 0, Qt::AlignTop);
    column->addLayout(line);
    if (!hint.isEmpty()) {
        column->addWidget(textLabel(hint, ui::TextRole::Hint, true));
    }
    auto *bar = new QProgressBar(row);
    bar->setRange(0, 1000);
    bar->setValue(share < 0 ? 0 : static_cast<int>(std::clamp(share, 0.0, 1.0) * 1000));
    bar->setTextVisible(false);
    if (space && share >= 0.9) {
        bar->setProperty("level", u"error"_s);
    } else if (space && share >= 0.8) {
        bar->setProperty("level", u"warning"_s);
    }
    column->addWidget(bar);
    return row;
}

QString uptimeText(qint64 seconds)
{
    const qint64 minutes = seconds / 60 % 60;
    const qint64 hours = seconds / 3600 % 24;
    const qint64 days = seconds / 86400;
    if (days > 0) {
        return InfoPanel::tr("%1 d %2 h").arg(days).arg(hours);
    }
    if (hours > 0) {
        return InfoPanel::tr("%1 h %2 min").arg(hours).arg(minutes);
    }
    return InfoPanel::tr("%1 min").arg(minutes);
}

namespace {

/// Returns the kind of an interface as text, such as "Wi-Fi".
QString interfaceKindText(const core::NetworkInterface &iface)
{
    switch (iface.kind) {
    case core::NetworkInterface::Kind::Loopback:
        return InfoPanel::tr("Loopback");
    case core::NetworkInterface::Kind::Ethernet:
        return InfoPanel::tr("Ethernet");
    case core::NetworkInterface::Kind::WiFi:
        return InfoPanel::tr("Wi-Fi");
    case core::NetworkInterface::Kind::Bridge:
        return InfoPanel::tr("Bridge");
    case core::NetworkInterface::Kind::Other:
        break;
    }
    return InfoPanel::tr("Other");
}

} // namespace

QString radioTypeText(const QString &type)
{
    if (type == u"wlan") {
        return InfoPanel::tr("Wi-Fi");
    }
    if (type == u"bluetooth") {
        return InfoPanel::tr("Bluetooth");
    }
    if (type == u"wwan") {
        return InfoPanel::tr("Mobile broadband");
    }
    return type;
}

QWidget *dotRow(const QColor &colour, const QString &name, const QString &hint)
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *row = new QWidget;
    auto *line = new QHBoxLayout(row);
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(theme.px(0.4));
    auto *dot = new QLabel(row);
    dot->setPixmap(dotPixmap(colour, theme.px(0.6)));
    line->addWidget(dot);
    QLabel *title = textLabel(name, ui::TextRole::Body, true);
    title->setWordWrap(false);
    line->addWidget(title);
    line->addWidget(textLabel(hint, ui::TextRole::Hint), 1);
    return row;
}

void addInterface(QVBoxLayout *rows, const core::NetworkInterface &iface)
{
    const ui::Theme &theme = *ui::Theme::current();
    const ui::Roles &roles = theme.roles();
    QString state = InfoPanel::tr("Off");
    QColor colour = roles.outline;
    if (iface.enabled) {
        state = iface.linked ? InfoPanel::tr("Up") : InfoPanel::tr("No link");
        colour = iface.linked ? roles.success : roles.warning;
    }
    rows->addWidget(dotRow(colour, iface.name, u"%1 · %2"_s.arg(state, interfaceKindText(iface))));
    QStringList lines;
    if (!iface.mac.isEmpty()) {
        lines.append(InfoPanel::tr("MAC %1").arg(iface.mac));
    }
    lines.append(iface.addresses);
    if (!lines.isEmpty()) {
        QLabel *details = codeLabel(lines.join(u'\n'));
        details->setContentsMargins(theme.px(1), 0, 0, 0);
        rows->addWidget(details);
    }
}

} // namespace app
