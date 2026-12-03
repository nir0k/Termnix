#include "app/ForwardDialog.h"

#include "app/FormParts.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// Returns whether an address to listen on is reached only from this computer.
bool isLoopback(const QString &address)
{
    return address.isEmpty() || address.compare(u"localhost", Qt::CaseInsensitive) == 0 ||
           QHostAddress(address).isLoopback();
}

/// Makes a port field.
QSpinBox *portField(QWidget *parent)
{
    auto *port = new QSpinBox(parent);
    port->setRange(1, 65535);
    return port;
}

} // namespace

ForwardDialog::ForwardDialog(const core::Forward &forward, QWidget *parent)
    : QDialog(parent)
    , m_error(new QLabel(this))
    , m_type(new ui::SegmentedControl(this))
    , m_bindAddress(new QLineEdit(this))
    , m_bindPort(portField(this))
    , m_destRow(new QWidget(this))
    , m_destHost(new QLineEdit(m_destRow))
    , m_destPort(portField(m_destRow))
    , m_hint(new QLabel(this))
{
    setWindowTitle(forward.bindPort == 0 ? tr("Add a port forward") : tr("Change a port forward"));
    setMinimumWidth(ui::Theme::current()->px(34));
    m_form = new QFormLayout;
    m_type->addOption(tr("Local"), static_cast<int>(core::Forward::Type::Local));
    m_type->addOption(tr("Remote"), static_cast<int>(core::Forward::Type::Remote));
    m_type->addOption(tr("Dynamic (SOCKS5)"), static_cast<int>(core::Forward::Type::Dynamic));

    auto *bindRow = new QWidget(this);
    auto *bindLayout = new QHBoxLayout(bindRow);
    bindLayout->setContentsMargins(0, 0, 0, 0);
    bindLayout->addWidget(m_bindAddress, 1);
    bindLayout->addWidget(new QLabel(tr("Port"), bindRow));
    bindLayout->addWidget(m_bindPort);
    auto *destLayout = new QHBoxLayout(m_destRow);
    destLayout->setContentsMargins(0, 0, 0, 0);
    destLayout->addWidget(m_destHost, 1);
    destLayout->addWidget(new QLabel(tr("Port"), m_destRow));
    destLayout->addWidget(m_destPort);
    m_hint->setWordWrap(true);
    ui::setTextRole(m_hint, ui::TextRole::Hint);

    m_form->addRow(tr("Type"), leftAligned(m_type));
    m_form->addRow(tr("Listen on"), bindRow);
    m_form->addRow(tr("Destination"), m_destRow);
    m_form->addRow(QString(), m_hint);
    const QPushButton *save = dialogFrame(this, m_error, m_form, tr("Save"));

    m_type->setValue(static_cast<int>(forward.type));
    m_bindAddress->setText(forward.bindAddress);
    m_bindPort->setValue(forward.bindPort == 0 ? 8080 : forward.bindPort);
    m_destHost->setText(forward.destHost);
    m_destPort->setValue(forward.destPort == 0 ? 80 : forward.destPort);
    updateFields();

    connect(m_type, &ui::SegmentedControl::changed, this, &ForwardDialog::updateFields);
    connect(m_bindAddress, &QLineEdit::textChanged, this, &ForwardDialog::updateFields);
    connect(save, &QPushButton::clicked, this, &ForwardDialog::accept);
}

core::Forward ForwardDialog::forward() const
{
    core::Forward f;
    f.type = static_cast<core::Forward::Type>(m_type->value().toInt());
    f.bindAddress = m_bindAddress->text().trimmed();
    f.bindPort = m_bindPort->value();
    if (f.type != core::Forward::Type::Dynamic) {
        f.destHost = m_destHost->text().trimmed();
        f.destPort = m_destPort->value();
    }
    return f;
}

void ForwardDialog::updateFields()
{
    const auto type = static_cast<core::Forward::Type>(m_type->value().toInt());
    m_form->setRowVisible(m_destRow, type != core::Forward::Type::Dynamic);
    const bool open = !isLoopback(m_bindAddress->text().trimmed());
    switch (type) {
    case core::Forward::Type::Local:
        m_bindAddress->setPlaceholderText(tr("localhost on this computer"));
        m_destHost->setPlaceholderText(tr("As seen from the server"));
        m_hint->setText(open ? tr("Reachable from other computers. Connections to the port go "
                                  "through the server to the destination.")
                             : tr("Connections to the port on this computer go through the server "
                                  "to the destination."));
        break;
    case core::Forward::Type::Remote:
        m_bindAddress->setPlaceholderText(tr("localhost on the server"));
        m_destHost->setPlaceholderText(tr("As seen from this computer"));
        m_hint->setText(tr("Connections to the port on the server come back to the destination "
                           "from this computer. Other computers reach the port only when the "
                           "server allows it (GatewayPorts)."));
        break;
    case core::Forward::Type::Dynamic:
        m_bindAddress->setPlaceholderText(tr("localhost on this computer"));
        m_hint->setText(open ? tr("Reachable from other computers. A SOCKS5 proxy: programs set "
                                  "to use it reach any address through the server.")
                             : tr("A SOCKS5 proxy: programs set to use it reach any address "
                                  "through the server."));
        break;
    }
}

void ForwardDialog::accept()
{
    const core::Forward f = forward();
    if (f.type != core::Forward::Type::Dynamic && f.destHost.isEmpty()) {
        showProblem(m_error, tr("Enter the destination's address."), m_destHost);
        return;
    }
    QDialog::accept();
}

} // namespace app
