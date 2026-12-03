#pragma once

#include <QString>
#include <QtMessageHandler>

#include <optional>

namespace core {

/// The thresholds of the log, in increasing order.
enum class LogLevel { Trace, Debug, Info, Warning, Error };

/// Where the log goes and from which level.
struct LogOptions
{
    /// The folder of `termnix.log`; empty for `$XDG_STATE_HOME/termnix`.
    QString directory;
    /// The threshold of the file log; INFO by default.
    LogLevel fileLevel = LogLevel::Info;
    /// The threshold of the console log; no value turns the console log off (the default).
    std::optional<LogLevel> consoleLevel;
    /// The size at which the file is rotated, in bytes.
    qint64 maxBytes = qint64{5} * 1024 * 1024;
    /// How many rotated files are kept (`termnix.log.1` … `termnix.log.N`).
    int archives = 3;
};

/// Installs the message handler that writes Qt's log messages in the project's logfmt contract:
/// `time` (UTC, RFC 3339 with milliseconds), `level`, `source` (`<path under src>:<line>`) and
/// `msg`. Rotated files are not compressed. Messages must never contain secrets.
///
/// @param options The destinations and thresholds.
void installLog(const LogOptions &options);

/// Formats one log line without the trailing newline; exposed for tests.
///
/// @param type The Qt message type.
/// @param file The source file the message came from, or null.
/// @param line The source line.
/// @param message The message text.
/// @return The logfmt line.
QString formatLogLine(QtMsgType type, const char *file, int line, const QString &message);

} // namespace core
