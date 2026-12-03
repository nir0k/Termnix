#pragma once

// How the library runs its queries; used by its source files, not part of the module's interface.

#include "core/Error.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace core {

/// Runs a prepared query and turns a failure into an error.
///
/// @param q The query.
/// @param what What it does, such as `saving a host`; the error names it.
inline Result<void> run(QSqlQuery &q, const char *what)
{
    if (!q.exec()) {
        return fail(
            QStringLiteral("%1 failed: %2").arg(QLatin1StringView(what), q.lastError().text()));
    }
    return {};
}

/// Binds a value; a null string becomes an empty one, as the text columns are NOT NULL.
inline void bind(QSqlQuery &q, const QVariant &v)
{
    if (v.typeId() == QMetaType::QString && v.toString().isNull()) {
        q.addBindValue(QStringLiteral(""));
    } else {
        q.addBindValue(v);
    }
}

} // namespace core
