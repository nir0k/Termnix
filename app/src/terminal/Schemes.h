#pragma once

#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>

#include <array>

namespace terminal {

/// The colours of a terminal: the default background, foreground and cursor and the sixteen ANSI
/// colours (eight normal, then eight bright). The other 240 colours of the 256-colour palette stay
/// the standard xterm values.
struct Scheme
{
    /// The stable identifier that settings store, such as `github-dark`.
    QString id;
    /// The name shown in the interface; scheme names are proper names and are not translated.
    QString name;
    QColor background;
    QColor foreground;
    QColor cursor;
    std::array<QColor, 16> ansi;

    friend bool operator==(const Scheme &, const Scheme &) = default;
};

/// Returns the identifiers of every scheme in the order Settings lists them: the built-in ones,
/// then the person's own.
QStringList schemeIds();

/// Returns whether there is a scheme of an identifier.
bool schemeExists(const QString &id);

/// Returns whether a scheme is one of the built-in ones.
bool isBuiltInScheme(const QString &id);

/// Replaces the person's own schemes, which then count like the built-in ones.
void setOwnSchemes(const QList<Scheme> &schemes);

/// Returns a scheme.
///
/// @param id The scheme's identifier.
/// @return The scheme, or GitHub Dark (the default) for an identifier Termnix does not know.
Scheme scheme(const QString &id);

/// Returns the default scheme, GitHub Dark.
Scheme defaultScheme();

} // namespace terminal
