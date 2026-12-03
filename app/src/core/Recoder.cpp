#include "core/Recoder.h"

#include <QtLogging>

namespace core {

Recoder::Recoder(const QString &encoding)
{
    if (encoding.isEmpty() || encoding.compare(u"UTF-8", Qt::CaseInsensitive) == 0) {
        return;
    }
    m_name = encoding.toLatin1();
    m_fromHost = QStringDecoder(m_name.constData());
    m_toHost = QStringEncoder(m_name.constData(), QStringConverter::Flag::Stateless);
    m_converts = m_fromHost.isValid() && m_toHost.isValid();
    if (!m_converts) {
        qWarning("The encoding %s cannot be converted; UTF-8 is used", m_name.constData());
    }
}

QByteArray Recoder::toTerminal(const QByteArray &bytes)
{
    return m_converts ? QString(m_fromHost(bytes)).toUtf8() : bytes;
}

QByteArray Recoder::toHost(const QByteArray &bytes)
{
    if (!m_converts) {
        return bytes;
    }
    const QString text = m_fromTerminal(bytes);
    QByteArray out;
    out.reserve(text.size());
    // Each character on its own, so that one the encoding lacks becomes "?" alone (ICU would
    // put its own substitute in). An encoder keeps its error once it had one, even after
    // resetState(), so a new one takes over after each.
    for (qsizetype i = 0; i < text.size(); ++i) {
        const qsizetype n = text.at(i).isHighSurrogate() && i + 1 < text.size() ? 2 : 1;
        const QByteArray encoded = m_toHost(QStringView(text).sliced(i, n));
        if (m_toHost.hasError()) {
            out += '?';
            m_toHost = QStringEncoder(m_name.constData(), QStringConverter::Flag::Stateless);
        } else {
            out += encoded;
        }
        i += n - 1;
    }
    return out;
}

} // namespace core
