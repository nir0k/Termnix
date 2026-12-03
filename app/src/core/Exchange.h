#pragma once

#include "core/Crypto.h"
#include "core/Error.h"
#include "core/HostKeys.h"
#include "core/Model.h"

#include <QList>
#include <QStringList>

namespace core {

class Library;

/// What a Termnix export holds, gathered from the library or read from a file. Ids are those of the
/// library it came from; an import gives everything new ones. Passwords, private keys and
/// passphrases have a value only when the export includes credentials; keys without them keep their
/// public half.
struct ExportData
{
    QList<Collection> collections;
    QList<Host> hosts;
    QList<Identity> identities;
    QList<Key> keys;
    /// The trusted keys of the exported hosts' servers.
    QList<HostKey> hostKeys;
};

/// What to export.
struct ExportScope
{
    /// Everything readable: every collection and host, also those outside collections. When
    /// false, only the chosen collections with their subcollections and hosts.
    bool everything = true;
    QStringList collectionIds;
    /// Whether passwords, private keys and passphrases go along.
    bool credentials = false;
};

/// What gathering an export added beyond the chosen collections, and what it had to leave out.
struct ExportNotes
{
    /// Jump hosts outside the chosen collections that the exported hosts need, added with the
    /// collections on their way.
    int jumpHosts = 0;
    /// The locked protected collections and hosts within the scope, which are left out.
    QStringList lockedItems;
};

/// What an import added, and what it found in the library already.
struct ImportSummary
{
    int collections = 0;
    int hosts = 0;
    int identities = 0;
    int keys = 0;
    int hostKeys = 0;
    /// Trusted server keys left out, as the library trusts another key for their server.
    int conflictingHostKeys = 0;
    /// Identities and keys the library had already, used instead of copies.
    int reused = 0;
    /// Keys the file had without their private half and the library did not have: the hosts
    /// and identities that used them are left without a key.
    int missingKeys = 0;
};

/// Gathers an export from the readable parts of the library: locked protected items stay out.
/// Along with the hosts go their jump hosts, the identities they and their collections use, the
/// keys of both, and the trusted keys of their servers. Protection does not go along: the file
/// is protected by its own password.
///
/// @param library The library.
/// @param scope What to export.
/// @param notes Receives what was added and left out; may be null.
/// @return What the file will hold.
ExportData gatherExport(const Library &library, const ExportScope &scope,
                        ExportNotes *notes = nullptr);

/// Writes an export as the bytes of a `.termnix` file: JSON, its content encrypted with
/// AES-256-GCM under a key derived from the password with Argon2id, or plain without a password.
/// Derivation takes a moment; call it off the interface thread.
///
/// @param data What the file holds.
/// @param password The password; empty for an unencrypted file.
/// @param params The cost of Argon2id; the defaults suit real files.
/// @return The bytes, or an error when encryption fails.
Result<QByteArray> writeExport(const ExportData &data, const QString &password,
                               const crypto::Argon2Params &params = {});

/// Tells whether file bytes are an encrypted export.
///
/// @return Whether a password is needed, or an error when the bytes are not a Termnix export or
///         come from a newer Termnix.
Result<bool> isEncryptedExport(const QByteArray &file);

/// Reads an export from file bytes. Derivation takes a moment; call it off the interface thread.
///
/// @param file The bytes.
/// @param password The password of an encrypted export; ignored for a plain one.
/// @return What the file holds, or an error when it is not a Termnix export, comes from a newer
///         Termnix, the password is wrong or the content is damaged.
Result<ExportData> readExport(const QByteArray &file, const QString &password);

/// Saves the bytes of an export, readable and writable by its owner only, replacing the file.
///
/// @return Nothing, or an error when the file cannot be written; an existing file is then left as
///         it was.
Result<void> saveExportFile(const QString &path, const QByteArray &bytes);

} // namespace core
