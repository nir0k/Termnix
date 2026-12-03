#include "app/Application.h"
#include "core/Log.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>

#include <cstdio>

/// Starts Termnix: reads the command line, installs the log, opens the library and the window.
int main(int argc, char *argv[])
{
    const QApplication application(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("termnix"));
    QApplication::setApplicationName(QStringLiteral("termnix"));
    QApplication::setApplicationDisplayName(QStringLiteral("Termnix"));
    QApplication::setApplicationVersion(QStringLiteral(TERMNIX_VERSION));
    QApplication::setDesktopFileName(QStringLiteral("io.github.nir0k.Termnix"));
    QApplication::setWindowIcon(
        QIcon::fromTheme(QStringLiteral("io.github.nir0k.Termnix"),
                         QIcon(QStringLiteral(":/app/io.github.nir0k.Termnix-256.png"))));
    // Termnix quits on its own: closing the window may only hide it in the tray.
    QApplication::setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Termnix: SSH, SFTP, Telnet and serial connections."));
    parser.addHelpOption();
    // -v is the log level, so the version is -V (Qt's own version option takes -v).
    const QCommandLineOption version({QStringLiteral("V"), QStringLiteral("version")},
                                     QStringLiteral("Show the version and quit."));
    parser.addOption(version);
    const QCommandLineOption verbose(
        {QStringLiteral("v"), QStringLiteral("verbose")},
        QStringLiteral("Log to the console: -v INFO, -vv DEBUG, -vvv TRACE."));
    parser.addOption(verbose);
    parser.process(application);
    if (parser.isSet(version)) {
        std::puts("termnix " TERMNIX_VERSION);
        return 0;
    }

    core::LogOptions log;
    // -vv counts as two occurrences of the option; -vvv and more as three.
    const qsizetype level = parser.optionNames().count(QStringLiteral("v")) +
                            parser.optionNames().count(QStringLiteral("verbose"));
    if (level == 1) {
        log.consoleLevel = core::LogLevel::Info;
    } else if (level == 2) {
        log.consoleLevel = core::LogLevel::Debug;
    } else if (level >= 3) {
        log.consoleLevel = core::LogLevel::Trace;
    }
    core::installLog(log);
    qInfo("Termnix %s started", TERMNIX_VERSION);

    app::Application termnix;
    if (!termnix.start()) {
        return 1;
    }
    return QApplication::exec();
}
