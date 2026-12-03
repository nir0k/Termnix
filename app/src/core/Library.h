#pragma once

#include "core/Error.h"
#include "core/HostKeys.h"
#include "core/Model.h"
#include "core/Protection.h"

#include <QHash>
#include <QList>
#include <QObject>

#include <memory>

namespace core {

struct ExportData;
struct ImportSummary;

/// The library: collections, hosts, identities and keys in one SQLite database. Secrets are sealed
/// with the library key (AES-256-GCM), each bound to its record and field; everything else is
/// plain.
///
/// The lists are kept in memory without secrets; password(), privateKey() and passphrase()
/// read a secret when it is needed. Every change is written at once and announced by changed().
///
/// Trusted host keys are kept by address and port.
///
/// Protected collections and hosts keep their contents sealed with an item key of their own: the
/// subcollections and hosts of a protected collection, and the connection and credentials of a
/// protected host. Only what the tree shows stays plain: the item's name, icon, colour, description
/// and place; the host keys trusted for their hosts are sealed with them. While an item is locked
/// its contents are not in the lists; once unlocked with its key they are, and every change to them
/// is sealed again.
class Library : public QObject
{
    Q_OBJECT

public:
    ~Library() override;

    Library(const Library &) = delete;
    Library &operator=(const Library &) = delete;

    /// Opens or creates a library; one of another schema version is refused.
    ///
    /// @param path The database file.
    /// @param key The library key (crypto::KeySize bytes); empty opens the library locked, as
    ///        when the app lock is on: the lists can be read, secrets only after unlock().
    /// @return The library, or an error when the file cannot be opened, was written by another
    ///         version of Termnix or the key does not open it.
    static Result<std::unique_ptr<Library>> open(const QString &path, const QByteArray &key);

    /// Returns the default place of the library, `$XDG_DATA_HOME/termnix/library.db`.
    static QString defaultPath();
    /// Returns the library's file.
    const QString &path() const { return m_path; }

    /// Returns whether the library is locked: its key is not in memory, so secrets can be neither
    /// read nor written.
    bool isLocked() const { return m_key.isEmpty(); }
    /// Locks the library: its key and the keys of unlocked protected items are wiped from memory,
    /// and the items' contents leave the lists. Emits changed().
    void lock();
    /// Unlocks the library with its key.
    ///
    /// @return Nothing, or an error when the key does not open the library.
    Result<void> unlock(const QByteArray &key);
    /// Returns whether the library was never given a key: it was just made, or an earlier start
    /// ended before it got one.
    bool isNew() const;
    /// Gives a new library a key that nothing holds yet. The library is marked with it only when
    /// setLockData() stores the app lock; until then a start that ends early leaves it new.
    ///
    /// @param key The new library key.
    /// @return Nothing, or an error when the library has a key already or the key is unusable.
    Result<void> begin(const QByteArray &key);
    /// Resets a library whose key is lost: passwords of hosts and identities are erased, keys are
    /// deleted, the app lock goes off, and the library is unlocked with a new key. Collections,
    /// hosts and identities stay. Emits changed().
    ///
    /// @param key The new library key.
    /// @return Nothing, or an error when the library cannot be changed.
    Result<void> reset(const QByteArray &key);
    /// Returns the library key while unlocked, for the app lock to wrap it; empty when locked.
    const QByteArray &libraryKey() const { return m_key; }
    /// Returns the app lock's data; empty when the lock is off.
    QByteArray lockData() const;
    /// Stores the app lock's data, and marks a library started with begin() with its key; empty
    /// turns the lock off.
    Result<void> setLockData(const QByteArray &data);

    /// Returns the collections in their order (by parent, then position).
    const QList<Collection> &collections() const { return m_collections; }
    /// Returns the hosts in their order (by collection, then position), without secrets.
    const QList<Host> &hosts() const { return m_hosts; }
    /// Returns the identities by name, without secrets.
    const QList<Identity> &identities() const { return m_identities; }
    /// Returns the keys by name, without secrets.
    const QList<Key> &keys() const { return m_keys; }

    /// Returns a collection, or no value for an unknown id.
    std::optional<Collection> collection(const QString &id) const;
    /// Returns a host without secrets, or no value for an unknown id.
    std::optional<Host> host(const QString &id) const;
    /// Returns an identity without secrets, or no value for an unknown id.
    std::optional<Identity> identity(const QString &id) const;
    /// Returns a key without secrets, or no value for an unknown id.
    std::optional<Key> key(const QString &id) const;

    /// Returns the hosts of a collection and of its subcollections.
    QList<Host> hostsIn(const QString &collectionId) const;
    /// Returns the locked protected hosts and subcollections inside a collection, at any depth
    /// that is not itself locked, the collections first: what "Connect to all" asks to unlock.
    QStringList lockedItemsIn(const QString &collectionId) const;
    /// Returns the colour a host is drawn in: its own, or its nearest coloured collection's.
    QString hostColor(const Host &host) const;
    /// Returns the colour scheme of a host's terminals: its own, or its nearest collection's that
    /// has one; empty when none is set.
    QString hostScheme(const Host &host) const;
    /// Returns the path of a collection, such as "Work / Production".
    QString collectionPath(const QString &id) const;

    /// Saves a collection; a new one (empty id) gets an id and goes last among its siblings.
    Result<QString> saveCollection(Collection collection);
    /// Deletes a collection with its subcollections and their hosts.
    Result<void> removeCollection(const QString &id);
    /// Moves a collection into another one (or to the top level) before a sibling.
    ///
    /// @param id The collection.
    /// @param parentId The new parent; empty for the top level. A collection cannot move into
    ///        itself or its own subcollections.
    /// @param beforeId The sibling it goes before; empty for the end.
    Result<void> moveCollection(const QString &id, const QString &parentId,
                                const QString &beforeId);
    /// Remembers whether a collection is unfolded; does not emit changed().
    void setExpanded(const QString &id, bool expanded);

    /// Saves a host with its secrets (fields with a value); a new one gets an id.
    ///
    /// @return The host's id, or an error when the library or the host's protected item is locked,
    ///         the host or its collection no longer exists, or a protected host would go into a
    ///         protected collection.
    Result<QString> saveHost(Host host);
    /// Deletes a host. The hosts reached through it connect directly from then on, and
    /// collections stop offering it to new hosts; hosts in locked protected items keep pointing
    /// at it until they are unlocked and saved, and cannot connect meanwhile.
    Result<void> removeHost(const QString &id);
    /// Moves a host into a collection (empty for none) before a sibling (empty for the end).
    Result<void> moveHost(const QString &id, const QString &collectionId, const QString &beforeId);
    /// Copies a host into a collection: every field and its own password; identities and keys
    /// stay shared. The copy is no favourite and was never connected; it is named " (copy)" when
    /// the collection has a host of that name, and goes right after the original in the same
    /// collection, last in another.
    ///
    /// @param id The host.
    /// @param collectionId The collection of the copy; empty for none.
    /// @return The id of the copy, or an error when the host is unknown, its password cannot be
    ///         opened or it cannot be saved.
    Result<QString> copyHost(const QString &id, const QString &collectionId);
    /// Copies a collection with its subcollections and their hosts, as copyHost() copies each
    /// host. Everything is copied or nothing.
    ///
    /// @param id The collection.
    /// @param parentId The parent of the copy; empty for the top level. A collection cannot be
    ///        copied into itself or its own subcollections.
    /// @return The id of the copy, or an error.
    Result<QString> copyCollection(const QString &id, const QString &parentId);
    /// Imports a Termnix export: everything is added anew, nothing is merged by name, and
    /// everything goes in or nothing. Collections and hosts keep their structure, the top ones
    /// after the library's own, unprotected; identities and keys the library has already are used
    /// instead of copies; jump hosts, identities and keys missing from the export are left out of
    /// the hosts that named them. A trusted server key is left out when the library trusts another
    /// key for its server.
    ///
    /// @param data The export (see readExport()).
    /// @return What was added, or an error when the library is locked or cannot be written.
    Result<ImportSummary> importData(const ExportData &data);
    /// Returns the protections of the library, by the id of the protected item.
    const QHash<QString, protection::Protection> &protections() const { return m_protections; }
    /// Returns the protection that covers a collection or host (see Collection::protection),
    /// also for one hidden inside a locked protected collection; empty for none or an unknown id.
    QString protectionOf(const QString &id) const;
    /// Returns whether a protected item is unlocked; true for an empty id (no protection).
    bool isUnlocked(const QString &protectionId) const
    {
        return protectionId.isEmpty() || m_itemKeys.contains(protectionId);
    }
    /// Returns the key of an unlocked protected item, to change its password or keys; empty
    /// while locked.
    QByteArray itemKey(const QString &id) const { return m_itemKeys.value(id); }
    /// Protects a collection with its subcollections and hosts, or a host, with an item key; its
    /// contents are sealed with it and the item stays unlocked. An item inside a protected
    /// collection, or a collection holding a protected item, cannot be protected.
    ///
    /// @param protection The protection made by protection::create() for the item's id.
    /// @param itemKey The item key it seals.
    /// @return Nothing, or an error when the item cannot be protected or saved.
    Result<void> protect(const protection::Protection &protection, const QByteArray &itemKey);
    /// Removes the protection of an unlocked item: its contents are stored plain again.
    Result<void> unprotect(const QString &id);
    /// Stores a protection's changed password or keys.
    Result<void> updateProtection(const protection::Protection &protection);
    /// Unlocks a protected item with its key: its contents join the lists.
    ///
    /// @return Nothing, or an error when the key does not open the item's contents.
    Result<void> unlockItem(const QString &id, const QByteArray &itemKey);
    /// Locks an unlocked protected item: its key is wiped and its contents leave the lists.
    void lockItem(const QString &id);

    /// Marks a host as a favourite or not.
    Result<void> setFavorite(const QString &id, bool favorite);
    /// Notes that a host was just connected.
    void touchHost(const QString &id);

    /// Saves an identity with its secrets; a new one gets an id.
    Result<QString> saveIdentity(Identity identity);
    /// Saves a key with its secrets; a new one gets an id. Saving a known key with its secrets
    /// left without a value renames it.
    Result<QString> saveKey(Key key);
    /// Deletes an identity. The hosts that signed in with it are left with their own credentials,
    /// and collections stop offering it to new hosts. What locked protected items hold keeps naming
    /// it until they are unlocked; the name is ignored from then on. The same goes for removeKey().
    Result<void> removeIdentity(const QString &id);
    /// Deletes a key. The identities and hosts that used it are left without a key.
    Result<void> removeKey(const QString &id);

    /// Returns the trusted host keys that can be read: the plain ones and those of unlocked
    /// protected items, by address, port and type.
    const QList<HostKey> &hostKeys() const { return m_hostKeys; }
    /// Returns the readable trusted keys of an address and port.
    QList<HostKey> hostKeysFor(const QString &address, int port) const;
    /// Returns how many trusted keys are sealed in locked protected items.
    int lockedHostKeys() const { return m_lockedHostKeys; }
    /// Trusts a server's key for its address and port. A key trusted for a host in a protected
    /// item is sealed with the item's contents.
    ///
    /// @param key The server's address, port, type and key; it gets an id and the time.
    /// @param hostId The host connected to; empty for an address connected to without saving.
    /// @param replace Whether the readable keys trusted for the address and port so far are
    ///        removed, as when the person replaces a changed key.
    /// @return Nothing, or an error when the host is unknown or in a locked protected item, or
    ///         the key cannot be saved.
    Result<void> trustHostKey(HostKey key, const QString &hostId, bool replace);
    /// Removes a readable trusted key: the next connection to its address asks again.
    Result<void> removeHostKey(const QString &id);

    /// Returns the hosts that sign in with an identity.
    QList<Host> hostsUsingIdentity(const QString &id) const;
    /// Returns the identities whose key or certificate method uses a key.
    QList<Identity> identitiesUsingKey(const QString &id) const;
    /// Returns the hosts that sign in with a key: with their own credentials or through an
    /// identity.
    QList<Host> hostsUsingKey(const QString &id) const;

    /// Reads the password of a host's own credentials or of an identity.
    ///
    /// @param owner `host` or `identity`.
    /// @param id The host's or identity's id.
    /// @return The password, empty when there is none, or no value when it cannot be opened.
    std::optional<QString> password(const QString &owner, const QString &id) const;
    /// Reads a key's private key text.
    std::optional<QString> privateKey(const QString &id) const;
    /// Reads a key's passphrase; empty when it has none.
    std::optional<QString> passphrase(const QString &id) const;

Q_SIGNALS:
    /// Collections, hosts, identities, keys or host keys changed.
    void changed();

private:
    Library(QString connection, QByteArray key);

    /// Creates the tables of a new library, or brings one of an older schema to this Termnix's, all
    /// at once or not at all; refuses a newer one and one too old.
    Result<void> prepareSchema();
    /// Checks that the key opens the library, or marks a new library with it.
    Result<void> checkKey();
    /// Reloads the lists from the database and emits changed().
    void reload();
    /// Clears the identities and keys that hosts and collections name but the library no longer
    /// has: they were deleted while a protected item was locked.
    void dropUnknownReferences();
    /// Ends a transaction: commits it when all went well, rolls it back otherwise, and reloads.
    ///
    /// @param ok What the transaction's steps gave.
    /// @return The same, or an error when the commit fails.
    Result<void> finish(Result<void> ok);
    /// Empties the write-ahead log into the file after a plain record was sealed: the log still
    /// holds its plain pages, while the file overwrites them. Called outside a transaction.
    void dropPlainPages();
    /// Takes a host's own password out of m_sealedPasswords and wipes it.
    void forgetSealedPassword(const QString &hostId);
    /// Seals a secret bound to its record and field.
    QByteArray seal(const QString &aad, const QString &secret) const;
    /// Opens a sealed secret.
    std::optional<QString> unseal(const QString &aad, const QByteArray &sealed) const;
    /// Reads a sealed column of a record.
    std::optional<QString> readSecret(const QString &table, const QString &column,
                                      const QString &id) const;
    /// Gives sibling hosts positions 0, 1, … in the order of ids.
    Result<void> renumberHosts(const QStringList &ids);
    /// Gives sibling collections positions 0, 1, … in the order of ids.
    Result<void> renumberCollections(const QStringList &ids);
    /// Returns the protected collection that covers a place: the collection itself when it is
    /// protected, or its nearest protected parent; empty for none.
    QString coverOf(const QString &collectionId) const;
    /// Writes a collection where its place puts it: plain, or sealed under the protection that
    /// covers its parent. Does not reload.
    Result<void> storeCollection(const Collection &collection);
    /// Writes a host where its place puts it: plain, sealed under the protection that covers its
    /// collection, or as the plain shell and sealed details of a protected host. Does not reload.
    ///
    /// @param host The host.
    /// @param password Its own password; no value keeps the stored one.
    /// @return Nothing, or an error when the host cannot be written or is protected and its
    ///         collection is too.
    Result<void> storeHost(const Host &host, const std::optional<QString> &password);
    /// Writes the subcollections and hosts of a collection again, after its place or protection
    /// changed. Does not reload.
    Result<void> restoreSubtree(const QString &collectionId);
    /// Makes the hosts and collections that stay stop naming hosts about to be deleted as their
    /// jump host. Does not reload.
    ///
    /// @param hostIds The hosts about to be deleted.
    /// @param collectionIds The collections about to be deleted.
    Result<void> forgetJumpHosts(const QStringList &hostIds, const QStringList &collectionIds);
    /// Deletes a host's records, and its protection with everything sealed under it. Does not
    /// reload.
    Result<void> eraseHost(const QString &id);
    /// Deletes a collection's record, and its protection with everything sealed under it. Does
    /// not reload.
    Result<void> eraseCollection(const QString &id);
    /// Tells whether a collection, or one of its subcollections or hosts, is protected.
    bool holdsProtection(const QString &collectionId) const;
    /// Writes a trusted key plain, or sealed under a protected item. Does not reload.
    ///
    /// @param key The key.
    /// @param owner The unlocked protected item it goes in; empty for plain.
    Result<void> storeHostKey(const HostKey &key, const QString &owner);
    /// Seals the plain trusted keys that only the hosts of a newly protected item use under its
    /// protection. Does not reload.
    Result<void> sealHostKeys(const QString &protectionId);
    /// Reads the trusted keys: the plain ones, and the sealed ones of unlocked items; counts the
    /// sealed ones of locked items.
    void loadHostKeys();
    /// Returns a new record id: a time-ordered UUID without braces.
    static QString newId();
    /// Writes an identity with its secrets (fields with a value). Does not reload.
    Result<void> storeIdentity(const Identity &identity);
    /// Writes a key with its secrets (fields with a value). Does not reload.
    Result<void> storeKey(const Key &key);
    /// Stores a copy of a host under a name and adds it to the list. Does not reload.
    Result<QString> copyHostRecord(const Host &host, const QString &collectionId,
                                   const QString &name);
    /// Stores a copy of a collection with its contents and adds them to the lists. Does not
    /// reload.
    Result<QString> copyTree(const QString &id, const QString &parentId, const QString &name);

    QString m_connection;
    QString m_path;
    QByteArray m_key;
    QList<Collection> m_collections;
    QList<Host> m_hosts;
    QList<Identity> m_identities;
    QList<Key> m_keys;
    QHash<QString, protection::Protection> m_protections;
    /// The keys of the unlocked protected items, by item id.
    QHash<QString, QByteArray> m_itemKeys;
    QList<HostKey> m_hostKeys;
    int m_lockedHostKeys = 0;
    /// The own passwords of the hosts whose records are sealed and unlocked, by host id.
    QHash<QString, QString> m_sealedPasswords;
};

} // namespace core
