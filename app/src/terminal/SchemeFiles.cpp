#include "terminal/SchemeFiles.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>
#include <optional>

using namespace Qt::StringLiterals;

namespace terminal {

namespace {

/// The names of the sixteen colours in Windows Terminal's schemes.
constexpr std::array<const char *, 16> JsonNames{
    "black",      "red",          "green",       "yellow",     "blue",        "purple",
    "cyan",       "white",        "brightBlack", "brightRed",  "brightGreen", "brightYellow",
    "brightBlue", "brightPurple", "brightCyan",  "brightWhite"};

/// The base16 colours of the sixteen terminal colours, as base16's own terminal templates have
/// them.
constexpr std::array<const char *, 16> Base16Names{
    "base00", "base08", "base0B", "base0A", "base0D", "base0E", "base0C", "base05",
    "base03", "base08", "base0B", "base0A", "base0D", "base0E", "base0C", "base07"};

/// Returns a scheme once all its colours are there, with the text's colour for a missing cursor.
std::optional<Scheme> whole(Scheme scheme)
{
    if (!scheme.cursor.isValid()) {
        scheme.cursor = scheme.foreground;
    }
    const bool complete = scheme.background.isValid() && scheme.foreground.isValid() &&
                          std::ranges::all_of(scheme.ansi, &QColor::isValid);
    return complete ? std::optional(scheme) : std::nullopt;
}

/// Reads a colour written as `#rrggbb` or `rrggbb`.
QColor hexColor(QString text)
{
    text = text.trimmed();
    if (!text.startsWith(u'#')) {
        text.prepend(u'#');
    }
    return text.size() == 7 ? QColor::fromString(text) : QColor();
}

/// Removes the comments of JSON as Windows Terminal writes it, and commas before a closing
/// bracket.
QByteArray plainJson(const QByteArray &data)
{
    QByteArray out;
    bool inString = false;
    for (qsizetype i = 0; i < data.size(); ++i) {
        const char c = data.at(i);
        const char next = i + 1 < data.size() ? data.at(i + 1) : '\0';
        if (inString) {
            out += c;
            if (c == '\\' && next != '\0') {
                out += next;
                ++i;
            } else if (c == '"') {
                inString = false;
            }
        } else if (c == '/' && next == '/') {
            const qsizetype end = data.indexOf('\n', i);
            i = (end < 0 ? data.size() : end) - 1;
        } else if (c == '/' && next == '*') {
            const qsizetype end = data.indexOf("*/", i + 2);
            i = end < 0 ? data.size() : end + 1;
        } else if (c == '}' || c == ']') {
            while (!out.isEmpty() && (QByteArrayView(" \t\r\n").contains(out.back()))) {
                out.chop(1);
            }
            if (out.endsWith(',')) {
                out.chop(1);
            }
            out += c;
        } else {
            inString = c == '"';
            out += c;
        }
    }
    return out;
}

/// Reads a scheme of Windows Terminal.
std::optional<Scheme> fromJson(const QJsonObject &o, const QString &name)
{
    Scheme s;
    s.name = o.value(u"name").toString(name);
    s.background = hexColor(o.value(u"background").toString());
    s.foreground = hexColor(o.value(u"foreground").toString());
    s.cursor = hexColor(o.value(u"cursorColor").toString());
    for (std::size_t i = 0; i < JsonNames.size(); ++i) {
        s.ansi[i] = hexColor(o.value(QLatin1StringView(JsonNames[i])).toString());
    }
    return whole(s);
}

/// Reads Windows Terminal's JSON: one scheme, a list of them, or settings holding one.
QList<Scheme> readJson(const QByteArray &data, const QString &name)
{
    const QJsonDocument document = QJsonDocument::fromJson(plainJson(data));
    QJsonArray list = document.array();
    if (document.isObject()) {
        const QJsonObject o = document.object();
        list = o.contains(u"schemes") ? o.value(u"schemes").toArray() : QJsonArray{o};
    }
    QList<Scheme> schemes;
    for (const QJsonValue value : std::as_const(list)) {
        if (const auto scheme = fromJson(value.toObject(), name)) {
            schemes.append(*scheme);
        }
    }
    return schemes;
}

/// Reads a Konsole colour: `r,g,b` in decimal, or `#rrggbb`.
QColor konsoleColor(const QString &text)
{
    const QStringList parts = text.split(u',');
    if (parts.size() < 3) {
        return hexColor(text);
    }
    std::array<int, 3> rgb{};
    for (qsizetype i = 0; i < 3; ++i) {
        bool ok = false;
        const int value = parts.at(i).trimmed().toInt(&ok);
        if (!ok || value < 0 || value > 255) {
            return {};
        }
        rgb[static_cast<std::size_t>(i)] = value;
    }
    return {rgb[0], rgb[1], rgb[2]};
}

/// Reads a Konsole scheme.
QList<Scheme> readKonsole(const QString &text, const QString &name)
{
    QHash<QString, QHash<QString, QString>> groups;
    QString group;
    for (const QString &raw : text.split(u'\n')) {
        const QString line = raw.trimmed();
        if (line.startsWith(u'[') && line.endsWith(u']')) {
            group = line.mid(1, line.size() - 2);
        } else if (const qsizetype equals = line.indexOf(u'='); equals > 0) {
            groups[group].insert(line.left(equals).trimmed(), line.mid(equals + 1).trimmed());
        }
    }
    const auto color = [&groups](const QString &of) {
        return konsoleColor(groups.value(of).value(u"Color"_s));
    };
    Scheme s;
    s.name = groups.value(u"General"_s).value(u"Description"_s, name);
    s.background = color(u"Background"_s);
    s.foreground = color(u"Foreground"_s);
    for (int i = 0; i < 8; ++i) {
        const auto at = static_cast<std::size_t>(i);
        s.ansi[at] = color(u"Color%1"_s.arg(i));
        const QColor intense = color(u"Color%1Intense"_s.arg(i));
        s.ansi[at + 8] = intense.isValid() ? intense : s.ansi[at];
    }
    const std::optional<Scheme> scheme = whole(s);
    return scheme ? QList{*scheme} : QList<Scheme>{};
}

/// Reads a colour of an iTerm2 preset, whose reader is at the colour's `dict`.
QColor itermColor(QXmlStreamReader &xml)
{
    QHash<QString, double> parts;
    QString key;
    while (xml.readNextStartElement()) {
        const QString element = xml.name().toString();
        const QString value = xml.readElementText();
        if (element == u"key") {
            key = value;
        } else {
            parts.insert(key, value.toDouble());
        }
    }
    const auto part = [&parts](const QString &name) {
        return static_cast<int>(std::lround(std::clamp(parts.value(name), 0.0, 1.0) * 255));
    };
    if (!parts.contains(u"Red Component"_s) || !parts.contains(u"Green Component"_s) ||
        !parts.contains(u"Blue Component"_s)) {
        return {};
    }
    return {part(u"Red Component"_s), part(u"Green Component"_s), part(u"Blue Component"_s)};
}

/// Reads an iTerm2 preset.
QList<Scheme> readIterm(const QByteArray &data, const QString &name)
{
    QXmlStreamReader xml(data);
    QHash<QString, QColor> colors;
    if (xml.readNextStartElement() && xml.readNextStartElement()) {
        QString key;
        while (xml.readNextStartElement()) {
            if (xml.name() == u"key") {
                key = xml.readElementText();
            } else if (xml.name() == u"dict") {
                colors.insert(key, itermColor(xml));
            } else {
                xml.skipCurrentElement();
            }
        }
    }
    Scheme s;
    s.name = name;
    s.background = colors.value(u"Background Color"_s);
    s.foreground = colors.value(u"Foreground Color"_s);
    s.cursor = colors.value(u"Cursor Color"_s);
    for (std::size_t i = 0; i < s.ansi.size(); ++i) {
        s.ansi[i] = colors.value(u"Ansi %1 Color"_s.arg(i));
    }
    const std::optional<Scheme> scheme = whole(s);
    return scheme ? QList{*scheme} : QList<Scheme>{};
}

/// Reads a base16 scheme, in the flat form or with its colours under `palette`.
QList<Scheme> readBase16(const QString &text, const QString &name)
{
    static const QRegularExpression entry(
        uR"(^\s*["']?(\w+)["']?\s*:\s*["']?([^"'\r\n]*?)["']?\s*(?:\s#.*)?$)"_s);
    QHash<QString, QString> values;
    for (const QString &line : text.split(u'\n')) {
        const QRegularExpressionMatch match = entry.match(line);
        if (match.hasMatch() && !values.contains(match.captured(1).toLower())) {
            values.insert(match.captured(1).toLower(), match.captured(2));
        }
    }
    const auto color = [&values](const QString &key) {
        return hexColor(values.value(key.toLower()));
    };
    Scheme s;
    s.name = values.value(u"scheme"_s);
    // The newer form names the scheme `name`; there `scheme` may name the base16 system.
    if (values.contains(u"name"_s)) {
        s.name = values.value(u"name"_s);
    }
    if (s.name.isEmpty()) {
        s.name = name;
    }
    s.background = color(u"base00"_s);
    s.foreground = color(u"base05"_s);
    s.cursor = color(u"base05"_s);
    for (std::size_t i = 0; i < Base16Names.size(); ++i) {
        s.ansi[i] = color(QString::fromLatin1(Base16Names[i]));
    }
    const std::optional<Scheme> scheme = whole(s);
    return scheme ? QList{*scheme} : QList<Scheme>{};
}

} // namespace

QList<Scheme> readSchemes(const QByteArray &data, const QString &name)
{
    QByteArray content = data;
    if (content.startsWith("\xEF\xBB\xBF")) {
        content.remove(0, 3);
    }
    const QByteArray start = content.trimmed();
    if (start.startsWith('<')) {
        return readIterm(content, name);
    }
    const QString text = QString::fromUtf8(content);
    static const QRegularExpression konsole(uR"(^\s*\[(Background|Foreground)\]\s*$)"_s,
                                            QRegularExpression::MultilineOption);
    if (konsole.match(text).hasMatch()) {
        return readKonsole(text, name);
    }
    if (start.startsWith('{') || start.startsWith('[') || start.startsWith("//") ||
        start.startsWith("/*")) {
        return readJson(content, name);
    }
    return readBase16(text, name);
}

QByteArray writeScheme(const Scheme &scheme)
{
    QJsonObject o{{u"name"_s, scheme.name},
                  {u"background"_s, scheme.background.name()},
                  {u"foreground"_s, scheme.foreground.name()},
                  {u"cursorColor"_s, scheme.cursor.name()}};
    for (std::size_t i = 0; i < JsonNames.size(); ++i) {
        o.insert(QLatin1StringView(JsonNames[i]), scheme.ansi[i].name());
    }
    return QJsonDocument(o).toJson();
}

} // namespace terminal
