// Copies of hosts and collections: copy and paste, and duplicates, in the sidebar.

#include "core/Library.h"

#include <QCoreApplication>
#include <QSqlDatabase>

#include <algorithm>

namespace core {

namespace {

/// Returns @p name, or "name (copy)", "name (copy 2)", … when one of @p taken has it already.
QString unusedName(const QString &name, const QStringList &taken)
{
    if (!taken.contains(name)) {
        return name;
    }
    QString candidate = QCoreApplication::translate("core::Library", "%1 (copy)").arg(name);
    for (int n = 2; taken.contains(candidate); ++n) {
        candidate = QCoreApplication::translate("core::Library", "%1 (copy %2)").arg(name).arg(n);
    }
    return candidate;
}

/// Returns the ids of siblings in order, with @p copy moved right after @p original.
QStringList placedAfter(QStringList siblings, const QString &copy, const QString &original)
{
    siblings.removeAll(copy);
    siblings.insert(siblings.indexOf(original) + 1, copy);
    return siblings;
}

} // namespace

Result<QString> Library::copyHostRecord(const Host &host, const QString &collectionId,
                                        const QString &name)
{
    Host copy = host;
    copy.id = newId();
    copy.position =
        static_cast<int>(std::ranges::count(m_hosts, collectionId, &Host::collectionId));
    copy.collectionId = collectionId;
    copy.name = name;
    copy.favorite = false;
    copy.lastConnected = 0;
    copy.credentials.password = password(QStringLiteral("host"), host.id);
    if (!copy.credentials.password) {
        return fail(QStringLiteral("the password of host %1 cannot be opened").arg(host.id),
                    tr("The host's password cannot be read."));
    }
    if (auto ok = storeHost(copy, copy.credentials.password); !ok) {
        return std::unexpected(ok.error());
    }
    copy.credentials.password.reset();
    m_hosts.append(copy);
    return copy.id;
}

Result<QString> Library::copyTree(const QString &id, const QString &parentId, const QString &name)
{
    const std::optional<Collection> original = collection(id);
    if (!original) {
        return fail(QStringLiteral("copying unknown collection %1").arg(id));
    }
    // The contents are listed first: every copy joins the lists.
    QList<Host> hosts;
    std::ranges::copy_if(m_hosts, std::back_inserter(hosts),
                         [&](const Host &h) { return h.collectionId == id; });
    QStringList subcollections;
    for (const Collection &c : m_collections) {
        if (c.parentId == id) {
            subcollections.append(c.id);
        }
    }
    Collection copy = *original;
    copy.id = newId();
    copy.position =
        static_cast<int>(std::ranges::count(m_collections, parentId, &Collection::parentId));
    copy.parentId = parentId;
    copy.name = name;
    if (auto ok = storeCollection(copy); !ok) {
        return std::unexpected(ok.error());
    }
    m_collections.append(copy);
    for (const Host &h : hosts) {
        if (Result<QString> host = copyHostRecord(h, copy.id, h.name); !host) {
            return host;
        }
    }
    for (const QString &sub : subcollections) {
        const std::optional<Collection> c = collection(sub);
        if (Result<QString> tree = copyTree(sub, copy.id, c ? c->name : QString()); !tree) {
            return tree;
        }
    }
    return copy.id;
}

Result<QString> Library::copyHost(const QString &id, const QString &collectionId)
{
    const std::optional<Host> original = host(id);
    if (!original) {
        return fail(QStringLiteral("copying unknown host %1").arg(id));
    }
    if (m_protections.contains(id)) {
        return fail(QStringLiteral("a protected host cannot be copied"),
                    tr("A protected item cannot be copied."));
    }
    QStringList taken;
    for (const Host &h : m_hosts) {
        if (h.collectionId == collectionId) {
            taken.append(h.name);
        }
    }
    QSqlDatabase::database(m_connection).transaction();
    Result<QString> copy =
        copyHostRecord(*original, collectionId, unusedName(original->name, taken));
    Result<void> ok;
    if (!copy) {
        ok = std::unexpected(copy.error());
    } else if (original->collectionId == collectionId) {
        QStringList siblings;
        for (const Host &h : m_hosts) {
            if (h.collectionId == collectionId) {
                siblings.append(h.id);
            }
        }
        ok = renumberHosts(placedAfter(siblings, *copy, id));
    }
    ok = finish(ok);
    return ok ? copy : std::unexpected(ok.error());
}

Result<QString> Library::copyCollection(const QString &id, const QString &parentId)
{
    const std::optional<Collection> original = collection(id);
    if (!original) {
        return fail(QStringLiteral("copying unknown collection %1").arg(id));
    }
    // A protected collection, or one holding a protected item, would lose or need its password.
    if (holdsProtection(id)) {
        return fail(QStringLiteral("a protected collection cannot be copied"),
                    tr("A protected item cannot be copied."));
    }
    for (QString p = parentId; !p.isEmpty();) {
        if (p == id) {
            return fail(QStringLiteral("a collection cannot be copied into itself"),
                        tr("A collection cannot be pasted into itself."));
        }
        const std::optional<Collection> c = collection(p);
        p = c ? c->parentId : QString();
    }
    QStringList taken;
    for (const Collection &c : m_collections) {
        if (c.parentId == parentId) {
            taken.append(c.name);
        }
    }
    QSqlDatabase::database(m_connection).transaction();
    Result<QString> copy = copyTree(id, parentId, unusedName(original->name, taken));
    Result<void> ok;
    if (!copy) {
        ok = std::unexpected(copy.error());
    } else if (original->parentId == parentId) {
        QStringList siblings;
        for (const Collection &c : m_collections) {
            if (c.parentId == parentId) {
                siblings.append(c.id);
            }
        }
        ok = renumberCollections(placedAfter(siblings, *copy, id));
    }
    ok = finish(ok);
    return ok ? copy : std::unexpected(ok.error());
}

} // namespace core
