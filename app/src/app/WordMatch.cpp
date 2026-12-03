#include "app/WordMatch.h"

#include <algorithm>

namespace app {

bool wordsMatch(const QString &needle, const QStringList &texts)
{
    const QStringList words = needle.simplified().split(u' ', Qt::SkipEmptyParts);
    return std::ranges::all_of(words, [&texts](const QString &word) {
        return std::ranges::any_of(texts, [&word](const QString &text) {
            return text.contains(word, Qt::CaseInsensitive);
        });
    });
}

} // namespace app
