// The links of TerminalView: addresses a program linked or wrote as text, opened with Ctrl and a
// click.

#include "terminal/TerminalView.h"

#include <QRegularExpression>

#include <array>

using namespace Qt::StringLiterals;

namespace terminal {

namespace {

/// The most rows a wrapped address is looked for in, above and below the row clicked.
constexpr int MaxWrappedRows = 8;

/// Returns an address as a URL when it is of a kind that is safe to open: a web or mail address.
QUrl safeUrl(const QString &address)
{
    const QUrl url(address, QUrl::StrictMode);
    const QString scheme = url.scheme().toLower();
    const bool web = (scheme == u"http" || scheme == u"https") && !url.host().isEmpty();
    return web || scheme == u"mailto" ? url : QUrl();
}

/// Takes off the end of an address what belongs to the sentence around it: punctuation, and closing
/// brackets without their opening ones.
QString withoutTail(QString address)
{
    while (!address.isEmpty()) {
        const QChar last = address.back();
        const bool bracket = (last == u')' && address.count(u')') > address.count(u'(')) ||
                             (last == u']' && address.count(u']') > address.count(u'['));
        if (!bracket && !u".,;:!?'\"*"_s.contains(last)) {
            break;
        }
        address.chop(1);
    }
    return address;
}

} // namespace

QString TerminalView::rowText(int row, bool &wraps) const
{
    QString text;
    wraps = false;
    for (int column = 0; column < m_columns; ++column) {
        GhosttyPoint point{};
        point.tag = GHOSTTY_POINT_TAG_VIEWPORT;
        point.value.coordinate.x = static_cast<uint16_t>(column);
        point.value.coordinate.y = static_cast<uint32_t>(row);
        GhosttyGridRef ref{};
        if (ghostty_terminal_grid_ref(m_terminal, point, &ref) != GHOSTTY_SUCCESS) {
            return text;
        }
        if (column == 0) {
            GhosttyRow raw = 0;
            if (ghostty_grid_ref_row(&ref, &raw) == GHOSTTY_SUCCESS) {
                ghostty_row_get(raw, GHOSTTY_ROW_DATA_WRAP, &wraps);
            }
        }
        // Addresses are plain text: one UTF-16 unit per cell is enough to find them.
        std::array<uint32_t, 8> codepoints{};
        size_t length = 0;
        const bool read = ghostty_grid_ref_graphemes(&ref, codepoints.data(), codepoints.size(),
                                                     &length) == GHOSTTY_SUCCESS;
        const bool plain = read && length == 1 && codepoints[0] >= 0x20 && codepoints[0] < 0xD800;
        text += plain ? QChar(static_cast<char16_t>(codepoints[0])) : u' ';
    }
    return text;
}

QUrl TerminalView::linkAt(const QPointF &pos) const
{
    GhosttyGridRef ref{};
    if (pos.x() < 0 || pos.y() < 0 || !gridRefAt(pos, ref)) {
        return {};
    }
    std::array<uint8_t, 2048> linked{};
    size_t length = 0;
    if (ghostty_grid_ref_hyperlink_uri(&ref, linked.data(), linked.size(), &length) ==
            GHOSTTY_SUCCESS &&
        length > 0) {
        return safeUrl(QString::fromUtf8(reinterpret_cast<const char *>(linked.data()),
                                         static_cast<qsizetype>(length)));
    }
    const int column = static_cast<int>(pos.x()) / m_setup.cellWidth;
    const int row = static_cast<int>(pos.y()) / m_setup.cellHeight;
    if (column >= m_columns || row >= m_rows) {
        return {};
    }
    // The whole line, which may wrap over several rows, and where the click is in it.
    bool wraps = false;
    QString line = rowText(row, wraps);
    qsizetype at = column;
    for (int next = row + 1; wraps && next < m_rows && next <= row + MaxWrappedRows; ++next) {
        line += rowText(next, wraps);
    }
    for (int before = row - 1; before >= 0 && before >= row - MaxWrappedRows; --before) {
        const QString text = rowText(before, wraps);
        if (!wraps) {
            break;
        }
        line.prepend(text);
        at += text.size();
    }
    static const QRegularExpression Address(u"(?:https?://|mailto:)[^\\s<>\"`{}|\\\\^]+"_s,
                                            QRegularExpression::CaseInsensitiveOption);
    for (auto match = Address.globalMatch(line); match.hasNext();) {
        const QRegularExpressionMatch found = match.next();
        const QString address = withoutTail(found.captured());
        if (at >= found.capturedStart() && at < found.capturedStart() + address.size()) {
            return safeUrl(address);
        }
    }
    return {};
}

void TerminalView::updateLinkCursor(const QPointF &pos, Qt::KeyboardModifiers modifiers)
{
    const bool over = modifiers == Qt::ControlModifier && linkAt(pos).isValid();
    if (over != m_overLink) {
        m_overLink = over;
        viewport()->setCursor(over ? Qt::PointingHandCursor : Qt::IBeamCursor);
    }
}

} // namespace terminal
