#include "app/HostEditor.h"

#include "app/FormParts.h"
#include "app/Pickers.h"
#include "app/ProtectionDialog.h"
#include "app/SchemePicker.h"
#include "core/Library.h"
#include "core/SerialConnection.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

HostEditor::HostEditor(core::Library *library, Protector *protector, core::Host host,
                       QWidget *parent)
    : QWidget(parent)
    , m_library(library)
    , m_protector(protector)
    , m_host(std::move(host))
    , m_error(new QLabel(this))
{
    const EditorFrame frame =
        editorFrame(this, m_host.id.isEmpty() ? tr("New host") : tr("Edit host"), m_error);
    // The address comes first: it is what a host needs, and its name follows from it.
    frame.sections->addWidget(buildConnection());
    frame.sections->addWidget(buildGeneral());
    frame.sections->addWidget(buildAuthentication());
    frame.sections->addWidget(buildAdvanced());
    connect(frame.cancel, &QPushButton::clicked, this, &HostEditor::cancelled);
    connect(frame.save, &QPushButton::clicked, this, &HostEditor::save);
    load();
    m_loaded = edited(m_host);
    if (m_host.id.isEmpty()) {
        m_address->setFocus();
    }
}

QWidget *HostEditor::buildGeneral()
{
    auto [section, form] = formSection(tr("General"), this);
    m_name = new QLineEdit(section);
    m_name->setPlaceholderText(tr("web-01"));
    m_collection = formCombo(section);
    m_collection->addItem(tr("No collection"), QString());
    const bool ownProtection = m_library->protections().contains(m_host.id);
    const std::function<void(const QString &, int)> addCollections = [&](const QString &parent,
                                                                         int depth) {
        for (const core::Collection &c : m_library->collections()) {
            // A protected host does not go into a protected collection.
            if (c.parentId == parent && (!ownProtection || c.protection.isEmpty())) {
                m_collection->addItem(itemIcon(c.icon, c.color),
                                      QString(qsizetype{depth} * 3, u' ') + c.name, c.id);
                addCollections(c.id, depth + 1);
            }
        }
    };
    addCollections(QString(), 0);
    m_description = new QPlainTextEdit(section);
    m_description->setMaximumHeight(ui::Theme::current()->px(4.5));
    // Otherwise it claims the free height of a tall window, which goes to the rows below it.
    m_description->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_description->setPlaceholderText(tr("Optional; shown on the host's page"));
    m_colour = new ColourButton(tr("From the collection"), section);
    m_icon = new IconButton(section);
    m_scheme = formCombo(section);
    m_scheme->setObjectName(u"scheme"_s);
    form->addRow(tr("Name"), m_name);
    form->addRow(tr("Collection"), m_collection);
    form->addRow(tr("Description"), m_description);
    form->addRow(tr("Colour"), leftAligned(m_colour));
    form->addRow(tr("Icon"), leftAligned(m_icon));
    form->addRow(tr("Terminal colours"), m_scheme);
    form->addRow(tr("Protection"), protectionRow(m_protector, m_host.id, section));
    // The icon shows the host's colour: its own, or the chosen collection's.
    const auto updateIconColour = [this] {
        core::Host preview;
        preview.collectionId = m_collection->currentData().toString();
        preview.color = m_colour->colour();
        m_icon->setColour(m_library->hostColor(preview));
    };
    connect(m_colour, &ColourButton::colourChanged, this, updateIconColour);
    connect(m_collection, &QComboBox::currentIndexChanged, this, updateIconColour);
    return section;
}

QWidget *HostEditor::buildConnection()
{
    auto [section, form] = formSection(tr("Connection"), this);
    m_protocol = new ui::SegmentedControl(section);
    m_protocol->addOption(u"SSH"_s, static_cast<int>(core::Protocol::Ssh));
    m_protocol->addOption(u"Telnet"_s, static_cast<int>(core::Protocol::Telnet));
    m_protocol->addOption(tr("Serial"), static_cast<int>(core::Protocol::Serial));
    form->addRow(tr("Protocol"), leftAligned(m_protocol));

    // Network and serial rows share the section's form, so that their labels line up; the
    // protocol shows one set or the other.
    m_connectionForm = form;
    m_address = new QLineEdit(section);
    m_address->setPlaceholderText(tr("Address or name"));
    m_port = new QSpinBox(section);
    m_port->setRange(1, 65535);
    auto *addressRow = new QWidget(section);
    auto *addressLayout = new QHBoxLayout(addressRow);
    addressLayout->setContentsMargins(0, 0, 0, 0);
    addressLayout->addWidget(m_address, 1);
    addressLayout->addWidget(new QLabel(tr("Port"), addressRow));
    addressLayout->addWidget(m_port);
    form->addRow(tr("Address"), addressRow);
    m_networkFields = {addressRow};
    m_jumpHost = formCombo(section);
    fillJumpHosts(m_jumpHost, *m_library, m_host.id);
    m_jumpHost->setToolTip(tr("Another SSH host this one is reached through"));
    form->addRow(tr("Jump host"), m_jumpHost);

    m_device = formCombo(section);
    m_device->setEditable(true);
    auto *refresh = new QToolButton(section);
    refresh->setIcon(ui::icon(u"Refresh"_s));
    refresh->setToolTip(tr("Look for serial ports again"));
    auto *deviceRow = new QWidget(section);
    auto *deviceLayout = new QHBoxLayout(deviceRow);
    deviceLayout->setContentsMargins(0, 0, 0, 0);
    deviceLayout->addWidget(m_device, 1);
    deviceLayout->addWidget(refresh);
    m_baud = new QComboBox(section);
    m_baud->setEditable(true);
    for (const qint32 rate : core::SerialConnection::standardBaudRates()) {
        m_baud->addItem(QString::number(rate));
    }
    m_dataBits = new QComboBox(section);
    for (const int bits : {8, 7, 6, 5}) {
        m_dataBits->addItem(tr("%n data bits", nullptr, bits), bits);
    }
    m_parity = new QComboBox(section);
    m_parity->addItem(tr("No parity"), u"none"_s);
    m_parity->addItem(tr("Even"), u"even"_s);
    m_parity->addItem(tr("Odd"), u"odd"_s);
    m_parity->addItem(tr("Mark"), u"mark"_s);
    m_parity->addItem(tr("Space"), u"space"_s);
    m_stopBits = new QComboBox(section);
    m_stopBits->addItem(tr("1 stop bit"), 1);
    m_stopBits->addItem(tr("2 stop bits"), 2);
    m_flow = new QComboBox(section);
    m_flow->addItem(tr("No flow control"), u"none"_s);
    m_flow->addItem(tr("Hardware (RTS/CTS)"), u"hardware"_s);
    m_flow->addItem(tr("Software (XON/XOFF)"), u"software"_s);
    auto *line = new QWidget(section);
    auto *lineLayout = new QHBoxLayout(line);
    lineLayout->setContentsMargins(0, 0, 0, 0);
    lineLayout->addWidget(m_dataBits);
    lineLayout->addWidget(m_parity);
    lineLayout->addWidget(m_stopBits);
    lineLayout->addWidget(m_flow);
    lineLayout->addStretch();
    m_enter = new ui::SegmentedControl(section);
    m_enter->addOption(u"CR LF"_s, u"crlf"_s);
    m_enter->addOption(u"CR"_s, u"cr"_s);
    m_enter->addOption(u"LF"_s, u"lf"_s);
    m_localEcho = new QCheckBox(tr("Local echo"), section);
    QWidget *baudRow = leftAligned(m_baud);
    QWidget *enterRow = leftAligned(m_enter);
    form->addRow(tr("Device"), deviceRow);
    form->addRow(tr("Baud rate"), baudRow);
    form->addRow(tr("Line"), line);
    form->addRow(tr("Enter sends"), enterRow);
    form->addRow(QString(), m_localEcho);
    m_serialFields = {deviceRow, baudRow, line, enterRow, m_localEcho};

    connect(refresh, &QToolButton::clicked, this, &HostEditor::refreshPorts);
    connect(m_protocol, &ui::SegmentedControl::changed, this, [this](const QVariant &value) {
        const auto p = static_cast<core::Protocol>(value.toInt());
        if (p == core::Protocol::Telnet && m_port->value() == 22) {
            m_port->setValue(23);
        } else if (p == core::Protocol::Ssh && m_port->value() == 23) {
            m_port->setValue(22);
        }
        updateVisibility();
    });
    return section;
}

void HostEditor::refreshPorts()
{
    const QString current = m_device->currentText();
    m_device->clear();
    m_device->addItems(core::SerialConnection::availablePorts());
    m_device->setCurrentText(current);
}

void HostEditor::load()
{
    const core::Host &h = m_host;
    m_name->setText(h.name);
    m_collection->setCurrentIndex(std::max(0, m_collection->findData(h.collectionId)));
    m_description->setPlainText(h.description);
    m_colour->setColour(h.color);
    m_icon->setGlyph(h.icon);
    fillSchemes(m_scheme, tr("From the collection or the settings"), h.scheme);
    m_icon->setColour(m_library->hostColor(h));
    m_protocol->setValue(static_cast<int>(h.protocol));
    m_address->setText(h.address);
    m_port->setValue(h.port);
    refreshPorts();
    m_device->setCurrentText(h.serial.device);
    m_baud->setCurrentText(QString::number(h.serial.baudRate));
    m_dataBits->setCurrentIndex(std::max(0, m_dataBits->findData(h.serial.dataBits)));
    m_parity->setCurrentIndex(std::max(0, m_parity->findData(h.serial.parity)));
    m_stopBits->setCurrentIndex(std::max(0, m_stopBits->findData(h.serial.stopBits)));
    m_flow->setCurrentIndex(std::max(0, m_flow->findData(h.serial.flowControl)));
    m_enter->setValue(h.serial.enter);
    m_localEcho->setChecked(h.serial.localEcho);
    const bool identity = !h.identityId.isEmpty() && m_identity->findData(h.identityId) >= 0;
    m_useIdentity->setChecked(identity);
    m_useOwn->setChecked(!identity);
    if (identity) {
        m_identity->setCurrentIndex(m_identity->findData(h.identityId));
    }
    m_method->setValue(static_cast<int>(h.credentials.method));
    m_user->setText(h.credentials.user);
    const bool hasPassword =
        !h.id.isEmpty() && !m_library->password(u"host"_s, h.id).value_or(QString()).isEmpty();
    m_password->setPlaceholderText(hasPassword ? tr("Stored — type to replace")
                                               : tr("Asked when empty"));
    m_key->setCurrentIndex(std::max(0, m_key->findData(h.credentials.keyId)));
    m_certificate = h.credentials.certificate;
    m_certificateText->setText(m_certificate.isEmpty() ? tr("None")
                                                       : certificateText(m_certificate));
    m_agent->setChecked(h.credentials.useAgent);
    m_jumpHost->setCurrentIndex(std::max(0, m_jumpHost->findData(h.jumpHostId)));
    loadAdvanced();
    updateVisibility();
}

void HostEditor::updateVisibility()
{
    const auto protocol = static_cast<core::Protocol>(m_protocol->value().toInt());
    const auto method = static_cast<core::AuthMethod>(m_method->value().toInt());
    const bool ssh = protocol == core::Protocol::Ssh;
    for (QWidget *field : std::as_const(m_networkFields)) {
        m_connectionForm->setRowVisible(field, protocol != core::Protocol::Serial);
    }
    for (QWidget *field : std::as_const(m_serialFields)) {
        m_connectionForm->setRowVisible(field, protocol == core::Protocol::Serial);
    }
    m_connectionForm->setRowVisible(m_jumpHost, ssh);
    m_advancedSection->setVisible(protocol != core::Protocol::Serial);
    m_advancedForm->setRowVisible(m_forwardsRow, ssh);
    m_advancedForm->setRowVisible(m_keepAliveRow, ssh);
    m_advancedForm->setRowVisible(m_startupCommand, ssh);
    m_authSection->setVisible(protocol != core::Protocol::Serial);
    m_useIdentity->setVisible(ssh);
    m_identity->setVisible(ssh && m_useIdentity->isChecked());
    m_useOwn->setVisible(ssh);
    m_ownRows->setVisible(!ssh || m_useOwn->isChecked());
    m_methodRow->setVisible(ssh);
    const auto formOf = [](QWidget *w) {
        return qobject_cast<QFormLayout *>(w->parentWidget()->layout());
    };
    const auto showRow = [&](QWidget *field, bool visible) {
        if (QFormLayout *form = formOf(field)) {
            form->setRowVisible(field, visible);
        }
    };
    showRow(m_methodRow, ssh);
    showRow(m_passwordRow, !ssh || method == core::AuthMethod::Password);
    showRow(m_keyRow, ssh && method != core::AuthMethod::Password);
    showRow(m_certificateRow, ssh && method == core::AuthMethod::Certificate);
    showRow(m_agent, ssh && method != core::AuthMethod::Password);
    showRow(m_saveIdentityRow, ssh);
}

core::Host HostEditor::edited(const core::Host &base) const
{
    core::Host h = base;
    h.protocol = static_cast<core::Protocol>(m_protocol->value().toInt());
    h.address = m_address->text().trimmed();
    h.port = m_port->value();
    h.serial.device = m_device->currentText().trimmed();
    h.serial.baudRate = m_baud->currentText().toInt();
    h.serial.dataBits = m_dataBits->currentData().toInt();
    h.serial.parity = m_parity->currentData().toString();
    h.serial.stopBits = m_stopBits->currentData().toInt();
    h.serial.flowControl = m_flow->currentData().toString();
    h.serial.enter = m_enter->value().toString();
    h.serial.localEcho = m_localEcho->isChecked();
    h.name = m_name->text().trimmed();
    if (h.name.isEmpty()) {
        h.name = h.protocol == core::Protocol::Serial ? h.serial.device : h.address;
    }
    h.collectionId = m_collection->currentData().toString();
    h.description = m_description->toPlainText().trimmed();
    h.color = m_colour->colour();
    h.icon = m_icon->glyph();
    h.scheme = m_scheme->currentData().toString();
    const bool ssh = h.protocol == core::Protocol::Ssh;
    h.identityId =
        ssh && m_useIdentity->isChecked() ? m_identity->currentData().toString() : QString();
    h.credentials.method =
        ssh ? static_cast<core::AuthMethod>(m_method->value().toInt()) : core::AuthMethod::Password;
    h.credentials.user = m_user->text().trimmed();
    h.credentials.keyId = m_key->currentData().toString();
    h.credentials.certificate =
        h.credentials.method == core::AuthMethod::Certificate ? m_certificate : QString();
    h.credentials.useAgent = m_agent->isChecked();
    h.credentials.password =
        m_passwordEdited ? std::optional<QString>(m_password->text()) : std::nullopt;
    saveAdvanced(h);
    return h;
}

void HostEditor::save()
{
    // The host may have been moved, marked or connected to while the tab was open: only what was
    // changed here replaces what the library has. Saving a host deleted meanwhile fails.
    const core::Host current = m_library->host(m_host.id).value_or(m_host);
    core::Host h = edited(current);
    if (h.collectionId == m_loaded.collectionId) {
        h.collectionId = current.collectionId;
    }
    QString problem;
    QWidget *field = nullptr;
    if (h.protocol == core::Protocol::Serial && h.serial.device.isEmpty()) {
        problem = tr("Choose the serial device.");
        field = m_device;
    } else if (h.protocol != core::Protocol::Serial && h.address.isEmpty()) {
        problem = tr("Enter the address of the host.");
        field = m_address;
    } else if (h.protocol == core::Protocol::Serial && h.serial.baudRate <= 0) {
        problem = tr("Enter a baud rate.");
        field = m_baud;
    }
    if (!problem.isEmpty()) {
        showProblem(m_error, problem, field);
        return;
    }
    const core::Result<QString> id = m_library->saveHost(h);
    if (!id) {
        showProblem(m_error, id.error().message.isEmpty() ? tr("The host cannot be saved.")
                                                          : id.error().message);
        qWarning("Saving a host failed: %s", qPrintable(id.error().detail));
        return;
    }
    m_host.id = *id;
    Q_EMIT saved(*id);
}

} // namespace app
