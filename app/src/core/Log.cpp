#include "core/Log.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QStandardPaths>

#include <cstdio>
#include <cstdlib>
#include <print>

namespace core {

namespace {

/// The state of the installed log.
struct LogState
{
    LogOptions options;
    QFile file;
    QMutex mutex;
};

LogState *state = nullptr;

/// What the log file's permissions are: it names hosts and users.
constexpr QFileDevice::Permissions OwnerOnly = QFileDevice::ReadOwner | QFileDevice::WriteOwner;

/// Maps a Qt message type to a level of the contract. qDebug is DEBUG; TRACE is not produced
/// by Qt's macros and is reserved for explicitly filtered messages.
LogLevel levelOf(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg:
        return LogLevel::Debug;
    case QtInfoMsg:
        return LogLevel::Info;
    case QtWarningMsg:
        return LogLevel::Warning;
    case QtCriticalMsg:
    case QtFatalMsg:
        return LogLevel::Error;
    }
    return LogLevel::Info;
}

/// Returns the level's name as the contract writes it.
QLatin1StringView levelName(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg:
        return QLatin1StringView("DEBUG");
    case QtInfoMsg:
        return QLatin1StringView("INFO");
    case QtWarningMsg:
        return QLatin1StringView("WARNING");
    case QtCriticalMsg:
        return QLatin1StringView("ERROR");
    case QtFatalMsg:
        return QLatin1StringView("FATAL");
    }
    return QLatin1StringView("INFO");
}

/// Shortens a source path to its part under `src/` (or its file name).
QString sourceOf(const char *file, int line)
{
    if (!file) {
        return QStringLiteral("unknown:0");
    }
    QString path = QString::fromUtf8(file);
    const qsizetype src = path.lastIndexOf(QLatin1StringView("/src/"));
    if (src >= 0) {
        path = path.mid(src + 5);
    } else {
        path = path.mid(path.lastIndexOf(QLatin1Char('/')) + 1);
    }
    return path + QLatin1Char(':') + QString::number(line);
}

/// Quotes a logfmt value, escaping backslashes, quotes and line breaks.
QString quoted(const QString &value)
{
    QString out;
    out.reserve(value.size() + 2);
    out += QLatin1Char('"');
    for (const QChar c : value) {
        switch (c.unicode()) {
        case '\\':
            out += QLatin1StringView("\\\\");
            break;
        case '"':
            out += QLatin1StringView("\\\"");
            break;
        case '\n':
            out += QLatin1StringView("\\n");
            break;
        case '\r':
            out += QLatin1StringView("\\r");
            break;
        case '\t':
            out += QLatin1StringView("\\t");
            break;
        default:
            out += c;
        }
    }
    out += QLatin1Char('"');
    return out;
}

/// Moves `termnix.log` to `termnix.log.1`, shifting older archives and dropping the oldest.
void rotate(LogState &s)
{
    const QString path = s.file.fileName();
    s.file.close();
    QFile::remove(path + QLatin1Char('.') + QString::number(s.options.archives));
    for (int i = s.options.archives - 1; i >= 1; --i) {
        QFile::rename(path + QLatin1Char('.') + QString::number(i),
                      path + QLatin1Char('.') + QString::number(i + 1));
    }
    if (s.options.archives > 0) {
        QFile::rename(path, path + QStringLiteral(".1"));
    } else {
        QFile::remove(path);
    }
    if (!s.file.open(QIODevice::Append | QIODevice::Text, OwnerOnly)) {
        std::println(stderr, "termnix: cannot reopen the log file after rotation");
    }
}

/// The Qt message handler.
void handler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    if (!state) {
        return;
    }
    const LogLevel level = levelOf(type);
    const QString line = formatLogLine(type, context.file, context.line, message);
    const QByteArray bytes = line.toUtf8() + '\n';
    {
        const QMutexLocker lock(&state->mutex);
        if (level >= state->options.fileLevel && state->file.isOpen()) {
            if (state->file.size() + bytes.size() > state->options.maxBytes) {
                rotate(*state);
            }
            state->file.write(bytes);
            state->file.flush();
        }
        if (state->options.consoleLevel && level >= *state->options.consoleLevel) {
            std::fputs(bytes.constData(), stderr);
        }
    }
    if (type == QtFatalMsg) {
        std::abort();
    }
}

} // namespace

QString formatLogLine(QtMsgType type, const char *file, int line, const QString &message)
{
    const QString time =
        QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzzZ"));
    return QStringLiteral("time=%1 level=%2 source=%3 msg=%4")
        .arg(time, levelName(type), sourceOf(file, line), quoted(message));
}

void installLog(const LogOptions &options)
{
    static LogState instance;
    state = &instance;
    state->options = options;
    QString dir = options.directory;
    if (dir.isEmpty()) {
        dir = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) +
              QStringLiteral("/termnix");
    }
    QDir().mkpath(dir, OwnerOnly | QFileDevice::ExeOwner);
    state->file.setFileName(dir + QStringLiteral("/termnix.log"));
    if (!state->file.open(QIODevice::Append | QIODevice::Text, OwnerOnly)) {
        std::println(stderr, "termnix: cannot open the log file in {}", dir.toStdString());
    } else if (!state->file.setPermissions(OwnerOnly)) {
        std::println(stderr, "termnix: cannot make the log file private");
    }
    qInstallMessageHandler(handler);
}

} // namespace core
