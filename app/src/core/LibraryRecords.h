#pragma once

// The JSON records of collections and hosts sealed under a protected item, and the shells that
// protected hosts keep plain; used by LibraryStore.cpp, not part of the module's interface.

#include "core/Model.h"

#include <QJsonObject>

namespace core::records {

/// Returns a collection as the JSON object of its sealed record.
QJsonObject collectionJson(const Collection &c);

/// Reads a collection from its sealed record.
Collection collectionFrom(const QJsonObject &o);

/// Returns a host with its own password as the JSON object of its sealed record.
QJsonObject hostJson(const Host &h, const QString &password);

/// Reads a host from its sealed record; its password goes to @p password.
Host hostFrom(const QJsonObject &o, QString *password);

/// Gives @p host the fields that show from @p shell: its name, icon, colours, description, place
/// and favourite mark, which a protected host keeps plain.
void takeVisible(Host &host, const Host &shell);

/// Returns what shows of a protected host while it is locked: its name, icon, colours,
/// description and place; nothing of its connection.
Host shellOf(const Host &h);

} // namespace core::records
