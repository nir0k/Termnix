#include "core/HostStatus.h"

#include <QHash>
#include <QRegularExpression>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace core {

namespace {

/// The script of hostStatusCommand(), one statement per line; the lines are joined with "; ".
/// Each section begins with a line `@@name`. The `net` section has a line
/// `name|operstate|address|type|flags|physical|wireless|bridge` per interface, the `rfkill`
/// section `type|soft|hard|name` per radio, the name last as it may hold anything. The script
/// holds no single quote, backslash, exclamation mark or comment, so that it can be passed in
/// single quotes through any login shell; errors go nowhere, so that a missing file or program
/// leaves its section empty.
constexpr QLatin1StringView Script = R"sh(LC_ALL=C
export LC_ALL
echo @@uname
uname -n
uname -s
uname -r
uname -m
echo @@os
cat /etc/os-release 2>/dev/null
echo @@cpumodel
grep -m 1 -E "^(model name|Hardware|cpu model|Processor)" /proc/cpuinfo 2>/dev/null
echo @@cpus
nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null
echo @@stat
head -n 1 /proc/stat 2>/dev/null
echo @@loadavg
cat /proc/loadavg 2>/dev/null
echo @@uptime
cat /proc/uptime 2>/dev/null
echo @@meminfo
cat /proc/meminfo 2>/dev/null
echo @@df
df -PTk 2>/dev/null || df -Pk 2>/dev/null
echo @@lsblk
lsblk -P -b -o NAME,TYPE,SIZE,FSTYPE,MOUNTPOINT 2>/dev/null
echo @@net
for d in /sys/class/net/*; do [ -e "$d" ] || continue; p=0; w=0; b=0; [ -e "$d/device" ] && p=1; [ -e "$d/wireless" ] && w=1; [ -e "$d/phy80211" ] && w=1; [ -e "$d/bridge" ] && b=1; echo "${d##*/}|$(cat "$d/operstate" 2>/dev/null)|$(cat "$d/address" 2>/dev/null)|$(cat "$d/type" 2>/dev/null)|$(cat "$d/flags" 2>/dev/null)|$p|$w|$b"; done
echo @@addr
ip -o addr show 2>/dev/null
echo @@rfkill
for r in /sys/class/rfkill/rfkill*; do [ -e "$r" ] || continue; echo "$(cat "$r/type" 2>/dev/null)|$(cat "$r/soft" 2>/dev/null)|$(cat "$r/hard" 2>/dev/null)|$(cat "$r/name" 2>/dev/null)"; done
true)sh"_L1;

/// File system types that hold no files of a disk; `df` lists some of them.
constexpr std::array PseudoFilesystems = {
    "tmpfs"_L1, "devtmpfs"_L1, "squashfs"_L1, "efivarfs"_L1, "ramfs"_L1,  "proc"_L1,
    "sysfs"_L1, "devpts"_L1,   "cgroup"_L1,   "cgroup2"_L1,  "mqueue"_L1, "nsfs"_L1,
};

/// The interface types of Linux (`/sys/class/net/*/type`, ARPHRD_*) that tell a kind.
constexpr int EthernetType = 1;
constexpr int LoopbackType = 772;
/// IFF_UP of the interface flags.
constexpr uint UpFlag = 0x1;

/// Splits a line at runs of blanks.
QStringList fields(const QString &line)
{
    static const QRegularExpression blanks(u"\\s+"_s);
    return line.split(blanks, Qt::SkipEmptyParts);
}

/// Returns a value of `/etc/os-release` without its quotes.
QString unquoted(QString value)
{
    if (value.size() >= 2 && (value.front() == u'"' || value.front() == u'\'') &&
        value.back() == value.front()) {
        value = value.mid(1, value.size() - 2);
    }
    return value.replace(u"\\\""_s, u"\""_s);
}

/// Decodes the `\xHH` escapes `lsblk -P` writes for unusual characters, such as spaces.
QString lsblkDecoded(const QString &value)
{
    QByteArray out;
    const QByteArray in = value.toUtf8();
    for (qsizetype i = 0; i < in.size(); ++i) {
        bool ok = false;
        if (in.at(i) == '\\' && i + 3 < in.size() && in.at(i + 1) == 'x') {
            const int byte = in.mid(i + 2, 2).toInt(&ok, 16);
            if (ok) {
                out.append(static_cast<char>(byte));
                i += 3;
                continue;
            }
        }
        out.append(in.at(i));
    }
    return QString::fromUtf8(out);
}

/// Splits the output into its sections by their `@@name` lines.
QHash<QString, QStringList> sections(const QByteArray &output)
{
    QHash<QString, QStringList> result;
    QStringList *current = nullptr;
    for (const QString &line : QString::fromUtf8(output).split(u'\n')) {
        if (line.startsWith(u"@@"_s)) {
            current = &result[line.mid(2).trimmed()];
        } else if (current && !line.trimmed().isEmpty()) {
            current->append(line);
        }
    }
    return result;
}

/// Reads the distribution's name from `/etc/os-release`.
QString distribution(const QStringList &lines)
{
    QHash<QString, QString> values;
    for (const QString &line : lines) {
        const qsizetype eq = line.indexOf(u'=');
        if (eq > 0) {
            values.insert(line.left(eq).trimmed(), unquoted(line.mid(eq + 1).trimmed()));
        }
    }
    if (const QString pretty = values.value(u"PRETTY_NAME"_s); !pretty.isEmpty()) {
        return pretty;
    }
    return u"%1 %2"_s.arg(values.value(u"NAME"_s), values.value(u"VERSION_ID"_s)).trimmed();
}

/// Reads the CPU counters from the first line of `/proc/stat`: user, nice, system, idle,
/// iowait, irq, softirq and steal; guest time is counted in user time already.
CpuTimes cpuTimes(const QStringList &lines)
{
    CpuTimes times;
    if (lines.isEmpty()) {
        return times;
    }
    const QStringList f = fields(lines.first());
    if (f.size() < 5 || f.first() != u"cpu") {
        return times;
    }
    quint64 idle = 0;
    for (qsizetype i = 1; i < std::min<qsizetype>(f.size(), 9); ++i) {
        const quint64 value = f.at(i).toULongLong();
        times.total += value;
        if (i == 4 || i == 5) { // idle and iowait
            idle += value;
        }
    }
    times.busy = times.total - idle;
    return times;
}

/// Reads memory and swap from `/proc/meminfo`, whose values are in kibibytes.
void memory(const QStringList &lines, HostStatus &status)
{
    for (const QString &line : lines) {
        const QStringList f = fields(line);
        if (f.size() < 2) {
            continue;
        }
        const qint64 bytes = f.at(1).toLongLong() * 1024;
        const QString &key = f.first();
        if (key == u"MemTotal:") {
            status.memoryTotal = bytes;
        } else if (key == u"MemAvailable:") {
            status.memoryAvailable = bytes;
        } else if (key == u"SwapTotal:") {
            status.swapTotal = bytes;
        } else if (key == u"SwapFree:") {
            status.swapFree = bytes;
        }
    }
}

/// Reads `df -PTk` or, without file system types, `df -Pk`; leaves out pseudo file systems and
/// empty ones.
QList<Filesystem> filesystems(const QStringList &lines)
{
    QList<Filesystem> result;
    if (lines.isEmpty()) {
        return result;
    }
    const bool typed = fields(lines.first()).value(1) == u"Type";
    const qsizetype before = typed ? 6 : 5; // the fields before the mount point
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QStringList f = fields(lines.at(i));
        if (f.size() <= before) {
            continue;
        }
        Filesystem fs;
        qsizetype n = 0;
        fs.device = f.at(n++);
        fs.type = typed ? f.at(n++) : QString();
        fs.size = f.at(n++).toLongLong() * 1024;
        fs.used = f.at(n++).toLongLong() * 1024;
        fs.available = f.at(n++).toLongLong() * 1024;
        // The mount point is the rest; one with spaces was split above.
        fs.mountPoint = f.mid(before).join(u' ');
        if (fs.size > 0 &&
            std::ranges::find(PseudoFilesystems, fs.type) == PseudoFilesystems.end()) {
            result.append(fs);
        }
    }
    return result;
}

/// Reads `lsblk -P`; leaves out loop devices and empty drives.
QList<BlockDevice> disks(const QStringList &lines)
{
    static const QRegularExpression pair(uR"re((\w+)="([^"]*)")re"_s);
    QList<BlockDevice> result;
    for (const QString &line : lines) {
        QHash<QString, QString> values;
        for (const QRegularExpressionMatch &m : pair.globalMatch(line)) {
            values.insert(m.captured(1), lsblkDecoded(m.captured(2)));
        }
        BlockDevice device;
        device.name = values.value(u"NAME"_s);
        device.type = values.value(u"TYPE"_s);
        device.size = values.value(u"SIZE"_s).toLongLong();
        device.fsType = values.value(u"FSTYPE"_s);
        device.mountPoint = values.value(u"MOUNTPOINT"_s);
        if (!device.name.isEmpty() && device.type != u"loop" && device.size > 0) {
            result.append(device);
        }
    }
    return result;
}

/// Reads the interfaces from `/sys/class/net` and their addresses from `ip -o addr`.
QList<NetworkInterface> interfaces(const QStringList &net, const QStringList &addr)
{
    QList<NetworkInterface> result;
    for (const QString &line : net) {
        const QStringList f = line.split(u'|');
        if (f.size() < 8 || f.at(0).isEmpty()) {
            continue;
        }
        NetworkInterface iface;
        iface.name = f.at(0);
        const QString state = f.at(1).trimmed();
        const int type = f.at(3).trimmed().toInt();
        bool flagsOk = false;
        const uint flags = f.at(4).trimmed().toUInt(&flagsOk, 0);
        iface.physical = f.at(5) == u"1";
        if (type == LoopbackType) {
            iface.kind = NetworkInterface::Kind::Loopback;
        } else if (f.at(6) == u"1") {
            iface.kind = NetworkInterface::Kind::WiFi;
        } else if (f.at(7) == u"1") {
            iface.kind = NetworkInterface::Kind::Bridge;
        } else if (type == EthernetType) {
            iface.kind = NetworkInterface::Kind::Ethernet;
        }
        iface.enabled = flagsOk ? (flags & UpFlag) != 0 : state != u"down";
        iface.linked = iface.enabled && (state == u"up" || state == u"unknown");
        const QString mac = f.at(2).trimmed();
        if (!mac.isEmpty() && mac != u"00:00:00:00:00:00") {
            iface.mac = mac;
        }
        result.append(iface);
    }
    for (const QString &line : addr) {
        // "2: eth0    inet 172.18.0.2/16 brd 172.18.255.255 scope global eth0\ ..."
        const QStringList f = fields(line);
        if (f.size() < 4 || (f.at(2) != u"inet" && f.at(2) != u"inet6")) {
            continue;
        }
        const QString name = f.at(1).section(u'@', 0, 0);
        for (NetworkInterface &iface : result) {
            if (iface.name == name) {
                iface.addresses.append(f.at(3));
            }
        }
    }
    return result;
}

/// Reads the radios from `/sys/class/rfkill`.
QList<Radio> radios(const QStringList &lines)
{
    QList<Radio> result;
    for (const QString &line : lines) {
        const QStringList f = line.split(u'|');
        if (f.size() < 4 || f.at(0).isEmpty()) {
            continue;
        }
        Radio radio;
        radio.type = f.at(0).trimmed();
        radio.softBlocked = f.at(1).trimmed() == u"1";
        radio.hardBlocked = f.at(2).trimmed() == u"1";
        radio.name = f.mid(3).join(u'|').trimmed();
        result.append(radio);
    }
    return result;
}

} // namespace

QByteArray hostStatusCommand()
{
    QByteArray script;
    for (const QLatin1StringView line : QLatin1StringView(Script).tokenize(u'\n')) {
        if (!script.isEmpty()) {
            script += "; ";
        }
        script += QByteArrayView(line.data(), line.size());
    }
    return "sh -c '" + script + "'";
}

HostStatus parseHostStatus(const QByteArray &output)
{
    const QHash<QString, QStringList> s = sections(output);
    HostStatus status;
    const QStringList uname = s.value(u"uname"_s);
    status.hostname = uname.value(0).trimmed();
    status.system = uname.value(1).trimmed();
    status.kernel = uname.value(2).trimmed();
    status.architecture = uname.value(3).trimmed();
    status.distribution = distribution(s.value(u"os"_s));
    status.cpuModel = s.value(u"cpumodel"_s).value(0).section(u':', 1).trimmed();
    status.cpuCount = s.value(u"cpus"_s).value(0).trimmed().toInt();
    status.cpu = cpuTimes(s.value(u"stat"_s));
    const QStringList load = fields(s.value(u"loadavg"_s).value(0));
    if (load.size() >= 3) {
        status.load = {load.at(0).toDouble(), load.at(1).toDouble(), load.at(2).toDouble()};
    }
    bool ok = false;
    const double uptime = fields(s.value(u"uptime"_s).value(0)).value(0).toDouble(&ok);
    status.uptime = ok ? static_cast<qint64>(uptime) : -1;
    memory(s.value(u"meminfo"_s), status);
    status.filesystems = filesystems(s.value(u"df"_s));
    status.disks = disks(s.value(u"lsblk"_s));
    status.interfaces = interfaces(s.value(u"net"_s), s.value(u"addr"_s));
    status.radios = radios(s.value(u"rfkill"_s));
    return status;
}

double cpuUsage(const CpuTimes &before, const CpuTimes &after)
{
    if (before.total == 0 || after.total <= before.total || after.busy < before.busy) {
        return -1;
    }
    const auto busy = static_cast<double>(after.busy - before.busy);
    const auto total = static_cast<double>(after.total - before.total);
    return std::clamp(100.0 * busy / total, 0.0, 100.0);
}

} // namespace core
