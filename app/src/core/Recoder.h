#pragma once

#include <QByteArray>
#include <QString>
#include <QStringDecoder>
#include <QStringEncoder>

namespace core {

/// Converts a session's text between the host's character encoding and the UTF-8 the terminal
/// works in. Characters split between chunks are kept until the rest arrives; UTF-8 passes through
/// unchanged. Not safe for use from several threads at once.
class Recoder
{
public:
    /// Creates a recoder for an encoding name (see hostEncodings()); an unknown name, or one Qt
    /// cannot convert, passes text through as UTF-8.
    explicit Recoder(const QString &encoding);

    /// Returns whether text is converted; false for UTF-8 and unknown encodings.
    bool converts() const { return m_converts; }

    /// Converts what the host sent to UTF-8 for the terminal.
    QByteArray toTerminal(const QByteArray &bytes);
    /// Converts typed or pasted UTF-8 to the host's encoding; characters the encoding lacks
    /// become `?`.
    QByteArray toHost(const QByteArray &bytes);

private:
    bool m_converts = false;
    QByteArray m_name;
    QStringDecoder m_fromHost;
    QStringEncoder m_toHost;
    QStringDecoder m_fromTerminal{QStringConverter::Utf8};
};

} // namespace core
