#include "core/SerialConnection.h"

#include <QSignalSpy>
#include <QTest>

#include <array>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>

/// A serial console over a pseudo-terminal: the test plays the device on the master side.
class TestSerial : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init()
    {
        m_master = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
        QVERIFY(m_master >= 0);
        QVERIFY(grantpt(m_master) == 0);
        QVERIFY(unlockpt(m_master) == 0);
        m_device = QString::fromLocal8Bit(ptsname(m_master));
    }

    void cleanup()
    {
        if (m_master >= 0) {
            ::close(m_master);
        }
        m_master = -1;
    }

    /// The device's output arrives; typed Enter becomes the configured line ending.
    void exchangesData()
    {
        core::SerialSettings settings;
        settings.device = m_device;
        settings.baudRate = 115200;
        settings.enter = "\r\n";
        core::SerialConnection serial(settings);
        QByteArray received;
        connect(&serial, &core::Connection::received, this,
                [&](const QByteArray &bytes) { received += bytes; });
        serial.open();
        QCOMPARE(serial.state(), core::Connection::State::Connected);

        const QByteArray boot = "esp32> ";
        QCOMPARE(::write(m_master, boot.constData(), static_cast<size_t>(boot.size())),
                 static_cast<ssize_t>(boot.size()));
        QTRY_VERIFY_WITH_TIMEOUT(received.contains(boot), 3000);

        serial.write("help\r");
        QByteArray fromApp;
        const auto readMaster = [&] {
            std::array<char, 64> buf{};
            const ssize_t n = ::read(m_master, buf.data(), buf.size());
            if (n > 0) {
                fromApp.append(buf.data(), static_cast<qsizetype>(n));
            }
            return fromApp.contains("help\r\n");
        };
        QVERIFY2(QTest::qWaitFor(readMaster, 3000), fromApp.constData());
        serial.close();
        QCOMPARE(serial.state(), core::Connection::State::Closed);
    }

    /// A device that does not exist fails to open with a message.
    void missingDevice()
    {
        core::SerialSettings settings;
        settings.device = QStringLiteral("/dev/ttyTERMNIX-missing");
        core::SerialConnection serial(settings);
        QSignalSpy spy(&serial, &core::Connection::stateChanged);
        serial.open();
        QCOMPARE(serial.state(), core::Connection::State::Failed);
        QVERIFY(!spy.last().at(1).toString().isEmpty());
    }

private:
    int m_master = -1;
    QString m_device;
};

QTEST_GUILESS_MAIN(TestSerial)
#include "tst_serial.moc"
