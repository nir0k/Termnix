// Importing a Termnix export into the library. The export itself is in Exchange.cpp.

#include "core/Exchange.h"
#include "core/Library.h"

#include <QDateTime>
#include <QHash>
#include <QSqlDatabase>

#include <algorithm>

namespace core {

namespace {

/// Returns the depth of a collection among those of an export: 0 at the top.
int depthOf(const Collection &c, const QHash<QString, const Collection *> &byId)
{
    int depth = 0;
    for (const Collection *p = byId.value(c.parentId); p && depth < byId.size();
         p = byId.value(p->parentId)) {
        ++depth;
    }
    return depth;
}

} // namespace

Result<ImportSummary> Library::importData(const ExportData &data)
{
    // Secrets cannot be sealed without the key.
    if (isLocked()) {
        return fail(QStringLiteral("the library is locked"), tr("Unlock Termnix first."));
    }
    ImportSummary summary;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    const auto failed = [&](const Error &error) -> Result<ImportSummary> {
        db.rollback();
        reload();
        return std::unexpected(error);
    };

    // Keys: one with the same public key is used as it is; one without its private half is
    // dropped unless the library has it.
    QHash<QString, QString> keyIds;
    for (const Key &k : data.keys) {
        const auto same = std::ranges::find(m_keys, k.publicKey, &Key::publicKey);
        if (same != m_keys.end() && !k.publicKey.isEmpty()) {
            keyIds.insert(k.id, same->id);
            ++summary.reused;
            continue;
        }
        if (!k.privateKey || k.privateKey->isEmpty()) {
            ++summary.missingKeys;
            continue;
        }
        Key copy = k;
        copy.id = newId();
        if (auto ok = storeKey(copy); !ok) {
            return failed(ok.error());
        }
        keyIds.insert(k.id, copy.id);
        ++summary.keys;
    }

    // Identities: one that matches in every field, its password too, is used as it is.
    QHash<QString, QString> identityIds;
    for (const Identity &i : data.identities) {
        Identity copy = i;
        Credentials &c = copy.credentials;
        c.keyId = keyIds.value(c.keyId);
        const auto same = std::ranges::find_if(m_identities, [&](const Identity &other) {
            const Credentials &o = other.credentials;
            return other.name == copy.name && o.user == c.user && o.method == c.method &&
                   o.keyId == c.keyId && o.certificate == c.certificate &&
                   o.useAgent == c.useAgent &&
                   password(QStringLiteral("identity"), other.id).value_or(QString()) ==
                       c.password.value_or(QString());
        });
        if (same != m_identities.end()) {
            identityIds.insert(i.id, same->id);
            ++summary.reused;
            continue;
        }
        copy.id = newId();
        if (auto ok = storeIdentity(copy); !ok) {
            return failed(ok.error());
        }
        identityIds.insert(i.id, copy.id);
        ++summary.identities;
    }

    // Collections, parents first; the top ones go after the library's own.
    QHash<QString, const Collection *> byId;
    for (const Collection &c : data.collections) {
        byId.insert(c.id, &c);
    }
    QList<Collection> collections = data.collections;
    std::ranges::stable_sort(collections, [&](const Collection &a, const Collection &b) {
        return std::pair(depthOf(a, byId), a.position) < std::pair(depthOf(b, byId), b.position);
    });
    QHash<QString, QString> collectionIds;
    QHash<QString, Collection> stored;
    const auto topCount = [](const auto &list, auto parent) {
        return static_cast<int>(std::ranges::count_if(
            list, [&](const auto &item) { return std::invoke(parent, item).isEmpty(); }));
    };
    int topCollections = topCount(m_collections, &Collection::parentId);
    for (const Collection &c : collections) {
        Collection copy = c;
        copy.id = newId();
        copy.parentId = collectionIds.value(c.parentId);
        copy.position = copy.parentId.isEmpty() ? topCollections++ : c.position;
        copy.expanded = true;
        copy.defaultIdentityId = identityIds.value(c.defaultIdentityId);
        copy.defaultJumpHostId.clear();
        copy.protection.clear();
        if (auto ok = storeCollection(copy); !ok) {
            return failed(ok.error());
        }
        collectionIds.insert(c.id, copy.id);
        stored.insert(c.id, copy);
        ++summary.collections;
    }

    // Hosts, then their jump hosts once every host has its new id.
    QHash<QString, QString> hostIds;
    QList<Host> hosts;
    int topHosts = topCount(m_hosts, &Host::collectionId);
    for (const Host &h : data.hosts) {
        Host copy = h;
        copy.id = newId();
        copy.collectionId = collectionIds.value(h.collectionId);
        copy.position = copy.collectionId.isEmpty() ? topHosts++ : h.position;
        copy.identityId = identityIds.value(h.identityId);
        copy.credentials.keyId = keyIds.value(h.credentials.keyId);
        copy.lastConnected = 0;
        copy.protection.clear();
        hostIds.insert(h.id, copy.id);
        hosts.append(copy);
    }
    for (Host &h : hosts) {
        h.jumpHostId = hostIds.value(h.jumpHostId);
        if (auto ok = storeHost(h, h.credentials.password); !ok) {
            return failed(ok.error());
        }
        ++summary.hosts;
    }
    for (const Collection &c : collections) {
        if (!hostIds.contains(c.defaultJumpHostId)) {
            continue;
        }
        Collection copy = stored.value(c.id);
        copy.defaultJumpHostId = hostIds.value(c.defaultJumpHostId);
        if (auto ok = storeCollection(copy); !ok) {
            return failed(ok.error());
        }
    }

    // Trusted server keys the library does not have yet; they go in plain, as imported hosts
    // are not protected. A server the library trusts another key for keeps that key alone: a file
    // must not be able to silence the warning about a changed key.
    const QList<HostKey> trusted = m_hostKeys;
    for (HostKey k : data.hostKeys) {
        k.address = hostKeyAddress(k.address);
        const bool known = std::ranges::any_of(m_hostKeys, [&](const HostKey &other) {
            return other.address == k.address && other.port == k.port && other.key == k.key;
        });
        if (known || k.key.isEmpty() || k.port < 1 || k.port > 65535) {
            continue;
        }
        if (std::ranges::any_of(trusted, [&](const HostKey &other) {
                return other.address == k.address && other.port == k.port;
            })) {
            ++summary.conflictingHostKeys;
            continue;
        }
        k.id = newId();
        k.added = QDateTime::currentMSecsSinceEpoch();
        k.protection.clear();
        if (auto ok = storeHostKey(k, QString()); !ok) {
            return failed(ok.error());
        }
        m_hostKeys.append(k);
        ++summary.hostKeys;
    }

    if (!db.commit()) {
        return failed(Error{.detail = QStringLiteral("committing an import failed"),
                            .message = tr("The import cannot be saved.")});
    }
    reload();
    return summary;
}

} // namespace core
