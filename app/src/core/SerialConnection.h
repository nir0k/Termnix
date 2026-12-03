#pragma once

#include "core/Connection.h"

#include <QSerialPort>

namespace core {

/// The line settings of a serial port.
struct SerialSettings
{
    /// The device, such as `/dev/ttyUSB0`.
    QString device;
    qint32 baudRate = 115200;
    QSerialPort::DataBits dataBits = QSerialPort::Data8;
    QSerialPort::Parity parity = QSerialPort::NoParity;
    QSerialPort::StopBits stopBits = QSerialPort::OneStop;
    QSerialPort::FlowControl flowControl = QSerialPort::NoFlowControl;
    /// What Enter sends: "\r\n", "\r" or "\n".
    QByteArray enter = "\r\n";
    /// Whether typed input is also shown locally, for devices that do not echo.
    bool localEcho = false;
};

/// A serial console.
class SerialConnection : public Connection
{
    Q_OBJECT

public:
    /// Creates a connection with line settings; nothing happens until open().
    explicit SerialConnection(SerialSettings settings, QObject *parent = nullptr);

    void open() override;
    void close() override;
    void write(const QByteArray &data) override;
    /// Serial lines have no window size; does nothing.
    void resize(int columns, int rows, int widthPx, int heightPx) override;

    /// Changes the baud rate of the open port.
    void setBaudRate(qint32 baudRate);

    /// Sends a break for a quarter of a second.
    void sendBreak();

    /// Returns the ports present, as device paths.
    static QStringList availablePorts();
    /// Returns the usual baud rates, slowest first, as the editor and the session offer them.
    static QList<qint32> standardBaudRates();

private:
    SerialSettings m_settings;
    QSerialPort m_port;
};

} // namespace core
