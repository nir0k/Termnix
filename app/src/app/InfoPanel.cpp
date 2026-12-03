#include "app/InfoPanel.h"

#include "app/FileList.h"
#include "app/InfoRows.h"
#include "app/Pane.h"
#include "core/SshConnection.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// The time between readings, and before the second one, which gives the first CPU use.
constexpr int RefreshMs = 5000;
constexpr int FirstRefreshMs = 1000;

} // namespace

InfoPanel::InfoPanel(Pane *pane, QWidget *parent)
    : QWidget(parent)
    , m_pane(pane)
    , m_updated(new QLabel(this))
    , m_notice(new ui::Notice(this))
    , m_rows(new QVBoxLayout)
{
    const ui::Theme &theme = *ui::Theme::current();
    // The Files panel's look: the same background and header.
    setProperty("filesPanel", true);
    setAttribute(Qt::WA_StyledBackground);
    setObjectName(u"infoPanel"_s);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *header = new QWidget(this);
    header->setProperty("sessionHeader", true);
    header->setAttribute(Qt::WA_StyledBackground);
    auto *head = new QHBoxLayout(header);
    head->setContentsMargins(theme.px(0.75), theme.px(0.25), theme.px(0.5), theme.px(0.25));
    head->setSpacing(theme.px(0.4));
    auto *glyph = new QLabel(header);
    const int size = theme.px(1.0);
    const auto showGlyph = [glyph, size] {
        glyph->setPixmap(ui::icon(u"Info"_s).pixmap(size, size));
    };
    showGlyph();
    connect(ui::Theme::current(), &ui::Theme::changed, glyph, showGlyph);
    auto *title = new QLabel(tr("Info & status"), header);
    ui::setTextRole(title, ui::TextRole::Label);
    ui::setTextRole(m_updated, ui::TextRole::Hint);
    auto *refreshButton = new QToolButton(header);
    refreshButton->setIcon(ui::icon(u"Refresh"_s));
    refreshButton->setToolTip(tr("Refresh now"));
    auto *close = new QToolButton(header);
    close->setIcon(ui::icon(u"Close"_s));
    close->setToolTip(tr("Close"));
    head->addWidget(glyph);
    head->addWidget(title);
    head->addWidget(m_updated, 1);
    head->addWidget(refreshButton);
    head->addWidget(close);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    auto *content = new QWidget(scroll);
    auto *column = new QVBoxLayout(content);
    column->setContentsMargins(theme.px(0.75), theme.px(0.75), theme.px(0.75), theme.px(0.75));
    column->setSpacing(theme.px(1));
    m_notice->hide();
    column->addWidget(m_notice);
    m_rows->setContentsMargins(0, 0, 0, 0);
    m_rows->setSpacing(theme.px(1.25));
    column->addLayout(m_rows);
    column->addStretch(1);
    scroll->setWidget(content);

    layout->addWidget(header);
    layout->addWidget(scroll, 1);

    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &InfoPanel::refresh);
    connect(refreshButton, &QToolButton::clicked, this, &InfoPanel::refresh);
    connect(close, &QToolButton::clicked, this, &InfoPanel::closeRequested);
    connect(pane, &Pane::connectionChanged, this, &InfoPanel::bind);
    // A reading waits for the session; it starts once the session is connected again.
    connect(pane, &Pane::stateChanged, this, [this] {
        if (m_pane && m_pane->state() == Pane::State::Connected && m_pending == 0 &&
            !m_timer.isActive()) {
            refresh();
        }
    });
    bind();
    rebuild();
    refresh();
}

void InfoPanel::bind()
{
    if (m_connection) {
        disconnect(m_connection, nullptr, this, nullptr);
    }
    m_connection = m_pane ? m_pane->sshConnection() : nullptr;
    // A reading of the old connection is not waited for.
    m_pending = 0;
    if (m_connection) {
        connect(m_connection, &core::SshConnection::commandFinished, this, &InfoPanel::onFinished);
    }
}

void InfoPanel::refresh()
{
    if (m_pending != 0) {
        return;
    }
    m_timer.stop();
    if (!m_pane || !m_connection || m_pane->state() != Pane::State::Connected) {
        // The next reading starts when the session is connected (stateChanged()).
        m_error = tr("The session is not connected.");
        rebuild();
        Q_EMIT updated();
        return;
    }
    m_pending = m_connection->runCommand(core::hostStatusCommand());
}

void InfoPanel::onFinished(quint64 id, const QByteArray &output, const QString &error)
{
    if (id != m_pending) {
        return;
    }
    m_pending = 0;
    if (error.isEmpty()) {
        core::HostStatus status = core::parseHostStatus(output);
        const bool baseline = m_status && m_status->cpu.total > 0;
        m_cpu = baseline ? core::cpuUsage(m_status->cpu, status.cpu) : -1;
        m_status = std::move(status);
        m_readAt = QDateTime::currentDateTime();
        m_error.clear();
        // The first reading only gives the CPU counters; the second, soon after, their use.
        m_timer.start(baseline || m_status->cpu.total == 0 ? RefreshMs : FirstRefreshMs);
    } else {
        m_error = error;
        m_timer.start(RefreshMs);
    }
    rebuild();
    Q_EMIT updated();
}

void InfoPanel::rebuild()
{
    // The titles that fold are made anew too: the one with the focus keeps it.
    const QWidget *focused = focusWidget();
    const QString focusedName = focused && focused->hasFocus() ? focused->objectName() : QString();
    while (const QLayoutItem *item = m_rows->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    if (m_error.isEmpty()) {
        m_notice->hide();
    } else {
        m_notice->showNotice(ui::Notice::Kind::Warning, m_error);
    }
    m_updated->setText(
        m_readAt.isValid()
            ? tr("Updated %1").arg(QLocale().toString(m_readAt.time(), QLocale::ShortFormat))
            : tr("Reading…"));
    if (!m_status) {
        return;
    }
    const core::HostStatus &s = *m_status;
    const ui::Roles &roles = ui::Theme::current()->roles();
    QVBoxLayout *rows = nullptr;

    // Info: what the host is.
    QWidget *system = section(tr("System"), &rows);
    auto *form = new QFormLayout;
    form->setContentsMargins(0, 0, 0, 0);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    const auto field = [form](const QString &name, const QString &value) {
        if (!value.trimmed().isEmpty()) {
            form->addRow(textLabel(name, ui::TextRole::Hint),
                         textLabel(value, ui::TextRole::Body, true));
        }
    };
    field(tr("Hostname"), s.hostname);
    field(tr("OS"), s.distribution.isEmpty() ? s.system : s.distribution);
    field(tr("Kernel"), u"%1 %2"_s.arg(s.system, s.kernel));
    field(tr("Architecture"), s.architecture);
    QString cpu = s.cpuModel;
    if (s.cpuCount > 0) {
        const QString count = tr("%n processor(s)", nullptr, s.cpuCount);
        cpu = cpu.isEmpty() ? count : u"%1 · %2"_s.arg(cpu, count);
    }
    field(tr("CPU"), cpu);
    if (s.uptime >= 0) {
        field(tr("Uptime"), uptimeText(s.uptime));
    }
    rows->addLayout(form);
    if (!s.system.isEmpty() && s.system != u"Linux") {
        rows->addWidget(textLabel(tr("Only part of the information is read on %1.").arg(s.system),
                                  ui::TextRole::Hint));
    }
    m_rows->addWidget(system);

    // Status: what the host is doing.
    if (s.cpu.total > 0 || s.memoryTotal > 0) {
        QWidget *usage = section(tr("Usage"), &rows);
        if (s.cpu.total > 0) {
            const QString load = s.load.size() == 3
                                     ? tr("load %1 %2 %3")
                                           .arg(QLocale().toString(s.load.at(0), 'f', 2),
                                                QLocale().toString(s.load.at(1), 'f', 2),
                                                QLocale().toString(s.load.at(2), 'f', 2))
                                     : QString();
            const QString amount =
                m_cpu < 0 ? tr("measuring…") : u"%1 %"_s.arg(QLocale().toString(m_cpu, 'f', 0));
            rows->addWidget(usageRow(tr("CPU"), load, amount, m_cpu / 100));
        }
        if (s.memoryTotal > 0 && s.memoryAvailable >= 0) {
            const qint64 used = s.memoryTotal - s.memoryAvailable;
            rows->addWidget(usageRow(tr("Memory"), QString(),
                                     tr("%1 of %2").arg(sizeText(used), sizeText(s.memoryTotal)),
                                     static_cast<double>(used) / static_cast<double>(s.memoryTotal),
                                     true));
        }
        if (s.swapTotal > 0 && s.swapFree >= 0) {
            const qint64 used = s.swapTotal - s.swapFree;
            rows->addWidget(usageRow(
                tr("Swap"), QString(), tr("%1 of %2").arg(sizeText(used), sizeText(s.swapTotal)),
                static_cast<double>(used) / static_cast<double>(s.swapTotal), true));
        }
        m_rows->addWidget(usage);
    }

    if (!s.filesystems.isEmpty()) {
        QWidget *mounts = section(tr("File systems"), &rows);
        for (const core::Filesystem &fs : s.filesystems) {
            QStringList hint{fs.device};
            if (!fs.type.isEmpty()) {
                hint.append(fs.type);
            }
            hint.append(tr("%1 free").arg(sizeText(fs.available)));
            // As df counts it: the space reserved for root is neither used nor free.
            const qint64 base = fs.used + fs.available > 0 ? fs.used + fs.available : fs.size;
            rows->addWidget(usageRow(fs.mountPoint, hint.join(u" · "_s),
                                     tr("%1 of %2").arg(sizeText(fs.used), sizeText(fs.size)),
                                     static_cast<double>(fs.used) / static_cast<double>(base),
                                     true));
        }
        m_rows->addWidget(mounts);
    }

    if (!s.disks.isEmpty()) {
        QWidget *disks = foldedSection(tr("Disks"), u"disksToggle"_s, &m_disksOpen, &rows);
        const int indent = ui::Theme::current()->px(1);
        for (const core::BlockDevice &d : s.disks) {
            QStringList parts{d.type, sizeText(d.size)};
            if (!d.fsType.isEmpty()) {
                parts.append(d.fsType);
            }
            if (!d.mountPoint.isEmpty()) {
                parts.append(d.mountPoint);
            }
            auto *row = new QWidget;
            auto *line = new QHBoxLayout(row);
            // Parts of a disk stand under it, moved in.
            line->setContentsMargins(d.type == u"disk" ? 0 : indent, 0, 0, 0);
            QLabel *name = codeLabel(d.name);
            name->setWordWrap(false);
            line->addWidget(name);
            line->addWidget(textLabel(parts.join(u" · "_s), ui::TextRole::Hint, true), 1);
            rows->addWidget(row);
        }
        m_rows->addWidget(disks);
    }

    if (!s.interfaces.isEmpty()) {
        QWidget *network = section(tr("Network"), &rows);
        // The host's own adapters first; bridges, tunnels and the like are often many.
        QVBoxLayout *physicalRows = nullptr;
        QVBoxLayout *virtualRows = nullptr;
        QWidget *physical = section(tr("Physical"), &physicalRows);
        QWidget *others =
            foldedSection(tr("Virtual"), u"virtualToggle"_s, &m_virtualOpen, &virtualRows);
        for (const core::NetworkInterface &iface : s.interfaces) {
            addInterface(iface.physical ? physicalRows : virtualRows, iface);
        }
        rows->addWidget(physical);
        rows->addWidget(others);
        // A title without adapters is left out.
        const auto physicalCount =
            std::ranges::count_if(s.interfaces, &core::NetworkInterface::physical);
        physical->setVisible(physicalCount > 0);
        others->setVisible(physicalCount < s.interfaces.size());
        m_rows->addWidget(network);
    }

    if (!s.radios.isEmpty()) {
        QWidget *radios = section(tr("Radios"), &rows);
        for (const core::Radio &radio : s.radios) {
            const bool on = !radio.hardBlocked && !radio.softBlocked;
            QString state = on ? tr("On") : tr("Off");
            if (radio.hardBlocked) {
                state = tr("Off (hardware switch)");
            }
            rows->addWidget(dotRow(on ? roles.success : roles.outline, radioTypeText(radio.type),
                                   u"%1 · %2"_s.arg(radio.name, state)));
        }
        m_rows->addWidget(radios);
    }
    if (focusedName.endsWith(u"Toggle")) {
        for (QToolButton *toggle : findChildren<QToolButton *>(focusedName)) {
            // The old one waits for its deletion.
            if (toggle != focused) {
                toggle->setFocus();
            }
        }
    }
}

} // namespace app
