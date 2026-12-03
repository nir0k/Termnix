#pragma once

#include <QString>
#include <QStringList>

namespace app {

/// Returns whether every word of a search is in one of the texts, in any case: "web 01" finds
/// "web-01".
///
/// @param needle The words, parted by spaces; an empty search fits everything.
/// @param texts The texts of the item searched.
bool wordsMatch(const QString &needle, const QStringList &texts);

} // namespace app
