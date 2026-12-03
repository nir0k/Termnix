#pragma once

#include "terminal/Schemes.h"

#include <QByteArray>
#include <QList>

namespace terminal {

/// Reads the colour schemes of a file: a Konsole scheme (`.colorscheme`), Windows Terminal JSON (a
/// scheme, or a `settings.json` with several), an iTerm2 preset (`.itermcolors`) or a base16 scheme
/// (YAML). The format is told from the content.
///
/// @param data The content of the file.
/// @param name The name of a scheme whose file holds none, such as the file's base name.
/// @return The schemes that have every colour, without ids; none when the file holds no scheme
///         Termnix can read. A cursor colour that is missing is the text's.
QList<Scheme> readSchemes(const QByteArray &data, const QString &name);

/// Returns a scheme as Windows Terminal JSON, which readSchemes() reads back.
QByteArray writeScheme(const Scheme &scheme);

} // namespace terminal
