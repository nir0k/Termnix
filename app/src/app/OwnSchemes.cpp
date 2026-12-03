#include "app/OwnSchemes.h"

#include "terminal/SchemeFiles.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// The largest file read as a scheme; Windows Terminal's settings with many schemes stay well
/// below.
constexpr qint64 MaxFileSize = qint64{4} * 1024 * 1024;
/// What the ids of own schemes begin with, so that they never meet a built-in one's.
constexpr QStringView IdPrefix = u"own-";

/// The schemes in use.
OwnSchemes *currentSchemes = nullptr;

/// Returns a name no scheme has yet: @p wanted itself, or with a number.
QString unusedName(const QString &wanted)
{
    QStringList taken;
    for (const QString &id : terminal::schemeIds()) {
        taken.append(terminal::scheme(id).name);
    }
    QString name = wanted;
    for (int n = 2; taken.contains(name); ++n) {
        name = u"%1 %2"_s.arg(wanted).arg(n);
    }
    return name;
}

} // namespace

OwnSchemes::OwnSchemes(QObject *parent)
    : QObject(parent)
    , m_folder(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
               u"/termnix/schemes"_s)
{
    currentSchemes = this;
    load();
}

OwnSchemes::~OwnSchemes()
{
    if (currentSchemes == this) {
        currentSchemes = nullptr;
        terminal::setOwnSchemes({});
    }
}

OwnSchemes *OwnSchemes::current()
{
    return currentSchemes;
}

void OwnSchemes::load()
{
    QList<terminal::Scheme> schemes;
    const QFileInfoList files =
        QDir(m_folder).entryInfoList({IdPrefix.toString() + u"*.json"_s}, QDir::Files);
    for (const QFileInfo &info : files) {
        QFile file(info.filePath());
        if (info.size() > MaxFileSize || !file.open(QIODevice::ReadOnly)) {
            qWarning("Reading the colour scheme %s failed", qPrintable(info.fileName()));
            continue;
        }
        QList<terminal::Scheme> read =
            terminal::readSchemes(file.readAll(), info.completeBaseName());
        if (read.isEmpty()) {
            qWarning("The colour scheme %s cannot be read", qPrintable(info.fileName()));
            continue;
        }
        read.first().id = info.completeBaseName();
        schemes.append(read.first());
    }
    std::ranges::sort(schemes, [](const terminal::Scheme &a, const terminal::Scheme &b) {
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
    terminal::setOwnSchemes(schemes);
}

core::Result<QString> OwnSchemes::save(terminal::Scheme scheme)
{
    if (scheme.id.isEmpty()) {
        scheme.id = IdPrefix + QUuid::createUuid().toString(QUuid::WithoutBraces);
    } else if (!scheme.id.startsWith(IdPrefix) || !terminal::schemeExists(scheme.id)) {
        return core::fail(u"the scheme %1 is not an own one"_s.arg(scheme.id));
    }
    const QString path = QDir(m_folder).filePath(scheme.id + u".json"_s);
    QSaveFile file(path);
    if (!QDir().mkpath(m_folder) || !file.open(QIODevice::WriteOnly) ||
        file.write(terminal::writeScheme(scheme)) < 0 || !file.commit()) {
        return core::fail(u"writing %1 failed: %2"_s.arg(path, file.errorString()),
                          tr("The colour scheme cannot be saved: %1").arg(file.errorString()));
    }
    load();
    Q_EMIT changed();
    return scheme.id;
}

core::Result<void> OwnSchemes::remove(const QString &id)
{
    if (!id.startsWith(IdPrefix) || !terminal::schemeExists(id)) {
        return core::fail(u"the scheme %1 is not an own one"_s.arg(id));
    }
    QFile file(QDir(m_folder).filePath(id + u".json"_s));
    if (!file.remove()) {
        return core::fail(u"deleting %1 failed: %2"_s.arg(file.fileName(), file.errorString()),
                          tr("The colour scheme cannot be deleted: %1").arg(file.errorString()));
    }
    load();
    Q_EMIT changed();
    return {};
}

core::Result<QStringList> OwnSchemes::import(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaxFileSize) {
        return core::fail(u"reading %1 failed: %2"_s.arg(path, file.errorString()),
                          tr("The file cannot be read."));
    }
    const QList<terminal::Scheme> schemes =
        terminal::readSchemes(file.readAll(), QFileInfo(path).completeBaseName());
    if (schemes.isEmpty()) {
        return core::fail(u"%1 holds no colour scheme"_s.arg(path),
                          tr("The file holds no colour scheme of Konsole, Windows Terminal, "
                             "iTerm2 or base16."));
    }
    QStringList ids;
    for (terminal::Scheme scheme : schemes) {
        scheme.name = unusedName(scheme.name.trimmed());
        const core::Result<QString> id = save(scheme);
        if (!id) {
            return std::unexpected(id.error());
        }
        ids.append(*id);
    }
    return ids;
}

} // namespace app
