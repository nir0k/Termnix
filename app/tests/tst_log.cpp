#include "core/Log.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>

/// Tests of the log: the line format and the files.
class TestLog : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// A line has exactly time, level, source and msg, in this order.
    void format()
    {
        const QString line = core::formatLogLine(QtInfoMsg, "/home/u/termnix/app/src/core/Ssh.cpp",
                                                 42, QStringLiteral("SSH session opened"));
        static const QRegularExpression re(QString::fromLatin1(
            "^time=\\d{4}-\\d\\d-\\d\\dT\\d\\d:\\d\\d:\\d\\d\\.\\d{3}Z level=INFO "
            "source=core/Ssh\\.cpp:42 msg=\"SSH session opened\"$"));
        QVERIFY2(re.match(line).hasMatch(), qPrintable(line));
    }

    /// Quotes, backslashes and line breaks in the message are escaped.
    void escaping()
    {
        const QString line =
            core::formatLogLine(QtWarningMsg, "main.cpp", 1, QStringLiteral("a \"b\"\\c\nd"));
        QVERIFY(line.endsWith(QString::fromLatin1("msg=\"a \\\"b\\\"\\\\c\\nd\"")));
        QVERIFY(line.contains(QStringLiteral("level=WARNING source=main.cpp:1 ")));
    }

    /// Critical messages are ERROR; a missing file still gives a source field.
    void levels()
    {
        QVERIFY(core::formatLogLine(QtCriticalMsg, nullptr, 0, {})
                    .contains(QStringLiteral("level=ERROR source=unknown:0")));
        QVERIFY(core::formatLogLine(QtDebugMsg, "x.cpp", 3, {})
                    .contains(QStringLiteral("level=DEBUG")));
    }

    /// Only its owner reads the log, an existing one included, and its archives.
    void isPrivate()
    {
        const QTemporaryDir dir;
        const QString folder = dir.filePath(QStringLiteral("state"));
        QVERIFY(QDir().mkpath(folder));
        const QString path = folder + QStringLiteral("/termnix.log");
        QFile old(path);
        QVERIFY(old.open(QIODevice::WriteOnly));
        old.close();
        QVERIFY(old.setPermissions(old.permissions() | QFileDevice::ReadOther));
        core::LogOptions options;
        options.directory = folder;
        options.maxBytes = 200;
        core::installLog(options);
        for (int i = 0; i < 3; ++i) {
            qInfo("A line long enough to fill the file after one more, so that it is rotated: %d",
                  i);
        }
        qInstallMessageHandler(nullptr);
        for (const QString &name : {path, path + QStringLiteral(".1")}) {
            QVERIFY2(QFileInfo::exists(name), qPrintable(name));
            QCOMPARE(QFile::permissions(name) & (QFileDevice::ReadGroup | QFileDevice::WriteGroup |
                                                 QFileDevice::ReadOther | QFileDevice::WriteOther),
                     QFileDevice::Permissions());
        }
    }
};

QTEST_GUILESS_MAIN(TestLog)
#include "tst_log.moc"
