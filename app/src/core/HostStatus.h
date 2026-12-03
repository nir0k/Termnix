#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace core {

/// CPU time counters of a host, summed over its processors, from one reading of `/proc/stat`.
struct CpuTimes
{
    /// Time spent working: everything but idle and waiting for input and output.
    quint64 busy = 0;
    /// All the time counted.
    quint64 total = 0;
};

/// A network interface of a host.
struct NetworkInterface
{
    /// What the interface is, as far as the host tells.
    enum class Kind { Loopback, Ethernet, WiFi, Bridge, Other };

    QString name{};
    Kind kind = Kind::Other;
    /// Whether it is a device of the machine; false for software interfaces (bridges, veth,
    /// tunnels, the loopback).
    bool physical = false;
    /// Whether it is switched on (administratively up).
    bool enabled = false;
    /// Whether it has a link: up, or a state the host cannot tell (as the loopback's).
    bool linked = false;
    /// The hardware address; empty when it has none.
    QString mac{};
    /// The IPv4 and IPv6 addresses with their prefix lengths, such as `192.168.1.5/24`.
    QStringList addresses;
};

/// A mounted file system with its use, in bytes.
struct Filesystem
{
    QString device{};
    /// The file system type; empty when the host's `df` does not tell it.
    QString type{};
    QString mountPoint{};
    qint64 size = 0;
    qint64 used = 0;
    qint64 available = 0;
};

/// A disk or a part of one (partition, LVM volume, encrypted volume), as `lsblk` lists it.
struct BlockDevice
{
    QString name{};
    /// `disk`, `part`, `lvm`, `crypt`, `raid1` and so on.
    QString type{};
    qint64 size = 0;
    QString fsType{};
    QString mountPoint{};
};

/// A radio of a host that can be switched off (Wi-Fi, Bluetooth, WWAN), from rfkill.
struct Radio
{
    /// `wlan`, `bluetooth`, `wwan` and so on.
    QString type{};
    QString name{};
    /// Switched off by software (as `rfkill block` does).
    bool softBlocked = false;
    /// Switched off by a hardware switch.
    bool hardBlocked = false;
};

/// What a host tells about itself and its state: read over SSH by hostStatusCommand() and parsed by
/// parseHostStatus(). Values a host does not tell stay empty, zero, or -1 where zero would be a
/// value.
struct HostStatus
{
    QString hostname{};
    /// The kernel's name, such as `Linux` or `Darwin`.
    QString system{};
    /// The kernel's release.
    QString kernel{};
    /// The machine's architecture, such as `x86_64` or `aarch64`.
    QString architecture{};
    /// The distribution's name and version from `/etc/os-release`, such as `Fedora Linux 44`.
    QString distribution{};
    QString cpuModel{};
    /// The number of processors online; 0 when unknown.
    int cpuCount = 0;
    /// The CPU counters; total 0 when unknown.
    CpuTimes cpu;
    /// The load averages over 1, 5 and 15 minutes; empty when unknown.
    QList<double> load;
    /// Seconds since boot; -1 when unknown.
    qint64 uptime = -1;
    /// Memory and swap in bytes; -1 when unknown.
    qint64 memoryTotal = -1;
    qint64 memoryAvailable = -1;
    qint64 swapTotal = -1;
    qint64 swapFree = -1;
    QList<Filesystem> filesystems;
    QList<BlockDevice> disks;
    QList<NetworkInterface> interfaces;
    QList<Radio> radios;
};

/// Returns the command that reads a host's status: a POSIX `sh` script that reads `/proc`,
/// `/sys`, `/etc/os-release` and runs `uname`, `df`, `ip` and `lsblk` where they exist. It
/// changes nothing on the host, and it is quoted so that any login shell (sh, bash, zsh, fish,
/// csh) hands it to `sh` unchanged. On systems other than Linux only what `uname` and `df` tell
/// is found.
QByteArray hostStatusCommand();

/// Parses the output of hostStatusCommand(). Sections that are missing or unreadable leave
/// their values empty; nothing fails.
///
/// @param output What the command wrote to its standard output.
/// @return The status found.
HostStatus parseHostStatus(const QByteArray &output);

/// Returns the share of the CPU time spent working between two readings, from 0 to 100.
///
/// @return The share in percent; -1 when the readings do not tell it (unknown, or the counters
///     went back, as after a reboot).
double cpuUsage(const CpuTimes &before, const CpuTimes &after);

} // namespace core
