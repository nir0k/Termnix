#include "core/SerialConnection.h"

#include <QSerialPortInfo>
#include <QTimer>

namespace core {

namespace {

/// How long a break lasts, in milliseconds.
constexpr int BreakDuration = 250;

} // namespace

SerialConnection::SerialConnection(SerialSettings settings, QObject *parent)
    : Connection(parent)
    , m_settings(std::move(settings))
{
    connect(&m_port, &QSerialPort::readyRead, this, [this] { Q_EMIT received(m_port.readAll()); });
    connect(&m_port, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError error) {
        if (error == QSerialPort::NoError) {
            return;
        }
        qWarning("Serial port %s: %s", qPrintable(m_settings.device),
                 qPrintable(m_port.errorString()));
        if (error == QSerialPort::ResourceError && state() == State::Connected) {
            m_port.close();
            setState(State::Failed, tr("The device was disconnected."));
        } else if (state() == State::Connecting) {
            setState(State::Failed, m_port.errorString());
        }
    });
}

void SerialConnection::open()
{
    setState(State::Connecting);
    m_port.setPortName(m_settings.device);
    m_port.setBaudRate(m_settings.baudRate);
    m_port.setDataBits(m_settings.dataBits);
    m_port.setParity(m_settings.parity);
    m_port.setStopBits(m_settings.stopBits);
    m_port.setFlowControl(m_settings.flowControl);
    if (!m_port.open(QIODevice::ReadWrite)) {
        if (state() == State::Connecting) {
            setState(State::Failed, m_port.errorString());
        }
        return;
    }
    qInfo("Serial port %s opened at %d baud", qPrintable(m_settings.device), m_settings.baudRate);
    setState(State::Connected);
}

void SerialConnection::close()
{
    m_port.close();
    setState(State::Closed);
}

void SerialConnection::write(const QByteArray &data)
{
    if (state() != State::Connected) {
        return;
    }
    QByteArray out = data;
    out.replace("\r", m_settings.enter);
    m_port.write(out);
    if (m_settings.localEcho) {
        Q_EMIT received(out);
    }
}

void SerialConnection::resize(int /*columns*/, int /*rows*/, int /*widthPx*/, int /*heightPx*/) {}

void SerialConnection::setBaudRate(qint32 baudRate)
{
    m_settings.baudRate = baudRate;
    if (m_port.isOpen()) {
        m_port.setBaudRate(baudRate);
    }
}

void SerialConnection::sendBreak()
{
    if (!m_port.isOpen()) {
        return;
    }
    m_port.setBreakEnabled(true);
    QTimer::singleShot(BreakDuration, this, [this] {
        if (m_port.isOpen()) {
            m_port.setBreakEnabled(false);
        }
    });
}

QList<qint32> SerialConnection::standardBaudRates()
{
    return {1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600};
}

QStringList SerialConnection::availablePorts()
{
    QStringList ports;
    for (const QSerialPortInfo &info : QSerialPortInfo::availablePorts()) {
        ports.append(info.systemLocation());
    }
    return ports;
}

} // namespace core
