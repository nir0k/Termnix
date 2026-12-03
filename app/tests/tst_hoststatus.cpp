#include "core/HostStatus.h"
#include "core/SshConnection.h"

#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;

namespace {

/// The output of hostStatusCommand() on a Linux laptop: a Wi-Fi card, a wired card without a
/// cable, a bridge of containers, the loopback, a disk with partitions and two radios.
constexpr QByteArrayView LinuxOutput = R"out(@@uname
laptop
Linux
6.17.4-200.fc44.x86_64
x86_64
@@os
NAME="Fedora Linux"
VERSION_ID=44
PRETTY_NAME="Fedora Linux 44 (Workstation Edition)"
@@cpumodel
model name	: AMD Ryzen 7 7840U w/ Radeon  780M Graphics
@@cpus
16
@@stat
cpu  1000 50 400 8000 100 20 30 0 0 0
@@loadavg
0.52 0.40 0.31 2/1234 56789
@@uptime
370815.25 5800000.10
@@meminfo
MemTotal:       32000000 kB
MemFree:         1000000 kB
MemAvailable:   20000000 kB
SwapTotal:       8000000 kB
SwapFree:        6000000 kB
@@df
Filesystem     Type     1024-blocks      Used Available Capacity Mounted on
/dev/nvme0n1p3 btrfs      999000000 400000000 590000000      41% /
devtmpfs       devtmpfs        4096         0      4096       0% /dev
tmpfs          tmpfs       16000000     10000  15990000       1% /dev/shm
/dev/nvme0n1p2 ext4          999320    300000    630000      33% /boot
/dev/sdb1      vfat        62000000  12000000  50000000      20% /run/media/me/USB Stick
@@lsblk
NAME="loop0" TYPE="loop" SIZE="1000" FSTYPE="squashfs" MOUNTPOINT="/snap/core"
NAME="nvme0n1" TYPE="disk" SIZE="1024209543168" FSTYPE="" MOUNTPOINT=""
NAME="nvme0n1p1" TYPE="part" SIZE="629145600" FSTYPE="vfat" MOUNTPOINT="/boot/efi"
NAME="nvme0n1p3" TYPE="part" SIZE="1022505451520" FSTYPE="btrfs" MOUNTPOINT="/"
NAME="sdb1" TYPE="part" SIZE="63000000000" FSTYPE="vfat" MOUNTPOINT="/run/media/me/USB\x20Stick"
NAME="sr0" TYPE="rom" SIZE="0" FSTYPE="" MOUNTPOINT=""
@@net
docker0|down|02:42:ac:11:00:01|1|0x1003|0|0|1
enp3s0|down|8c:16:45:00:00:01|1|0x1003|1|0|0
lo|unknown|00:00:00:00:00:00|772|0x9|0|0|0
wg0|unknown||65534|0x91|0|0|0
wlp1s0|up|a4:c3:f0:00:00:02|1|0x1003|1|1|0
@@addr
1: lo    inet 127.0.0.1/8 scope host lo\       valid_lft forever preferred_lft forever
1: lo    inet6 ::1/128 scope host noprefixroute \       valid_lft forever preferred_lft forever
3: wlp1s0    inet 192.168.1.23/24 brd 192.168.1.255 scope global dynamic wlp1s0\       valid_lft 80000sec
3: wlp1s0    inet6 fe80::1/64 scope link \       valid_lft forever preferred_lft forever
4: docker0    inet 172.17.0.1/16 brd 172.17.255.255 scope global docker0\       valid_lft forever
@@rfkill
bluetooth|0|0|hci0
wlan|1|0|phy0
)out";

} // namespace

/// The status of a host read over SSH: the command, its parsing and, with the test stand of
/// tests/docker-compose.yaml, commands run beside a shell and the keep-alive changed on a running
/// session.
class TestHostStatus : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// The script passes through any login shell in single quotes: it holds no character that
    /// ends the quotes or that fish or csh would read inside them.
    void commandIsQuotable()
    {
        const QByteArray command = core::hostStatusCommand();
        QVERIFY(command.startsWith("sh -c '"));
        QVERIFY(command.endsWith('\''));
        const QByteArray script = command.mid(7, command.size() - 8);
        QVERIFY(!script.contains('\''));
        QVERIFY(!script.contains('\\'));
        QVERIFY(!script.contains('!'));
        QVERIFY(!script.contains('\n'));
    }

    /// What a Linux host tells: its system, use, file systems, disks, interfaces and radios.
    void linuxHost()
    {
        const core::HostStatus s = core::parseHostStatus(LinuxOutput.toByteArray());
        QCOMPARE(s.hostname, u"laptop"_s);
        QCOMPARE(s.system, u"Linux"_s);
        QCOMPARE(s.kernel, u"6.17.4-200.fc44.x86_64"_s);
        QCOMPARE(s.architecture, u"x86_64"_s);
        QCOMPARE(s.distribution, u"Fedora Linux 44 (Workstation Edition)"_s);
        QCOMPARE(s.cpuModel, u"AMD Ryzen 7 7840U w/ Radeon  780M Graphics"_s);
        QCOMPARE(s.cpuCount, 16);
        QCOMPARE(s.cpu.total, quint64{9600});
        QCOMPARE(s.cpu.busy, quint64{1500});
        QCOMPARE(s.load, (QList<double>{0.52, 0.40, 0.31}));
        QCOMPARE(s.uptime, qint64{370815});
        QCOMPARE(s.memoryTotal, qint64{32000000} * 1024);
        QCOMPARE(s.memoryAvailable, qint64{20000000} * 1024);
        QCOMPARE(s.swapTotal, qint64{8000000} * 1024);
        QCOMPARE(s.swapFree, qint64{6000000} * 1024);

        // tmpfs and devtmpfs hold no disk's files; a mount point may have spaces.
        QCOMPARE(s.filesystems.size(), 3);
        QCOMPARE(s.filesystems.at(0).mountPoint, u"/"_s);
        QCOMPARE(s.filesystems.at(0).type, u"btrfs"_s);
        QCOMPARE(s.filesystems.at(0).device, u"/dev/nvme0n1p3"_s);
        QCOMPARE(s.filesystems.at(0).size, qint64{999000000} * 1024);
        QCOMPARE(s.filesystems.at(0).used, qint64{400000000} * 1024);
        QCOMPARE(s.filesystems.at(0).available, qint64{590000000} * 1024);
        QCOMPARE(s.filesystems.at(2).mountPoint, u"/run/media/me/USB Stick"_s);

        // Loop devices and empty drives are left out; escapes are decoded.
        QCOMPARE(s.disks.size(), 4);
        QCOMPARE(s.disks.at(0).name, u"nvme0n1"_s);
        QCOMPARE(s.disks.at(0).type, u"disk"_s);
        QCOMPARE(s.disks.at(0).size, qint64{1024209543168});
        QCOMPARE(s.disks.at(1).fsType, u"vfat"_s);
        QCOMPARE(s.disks.at(1).mountPoint, u"/boot/efi"_s);
        QCOMPARE(s.disks.at(3).mountPoint, u"/run/media/me/USB Stick"_s);

        QCOMPARE(s.interfaces.size(), 5);
        using Kind = core::NetworkInterface::Kind;
        const core::NetworkInterface &docker = s.interfaces.at(0);
        QCOMPARE(docker.kind, Kind::Bridge);
        QVERIFY(!docker.physical);
        QVERIFY(docker.enabled);
        QVERIFY(!docker.linked);
        QCOMPARE(docker.addresses, QStringList{u"172.17.0.1/16"_s});
        const core::NetworkInterface &wired = s.interfaces.at(1);
        QCOMPARE(wired.kind, Kind::Ethernet);
        QVERIFY(wired.physical);
        QVERIFY(!wired.linked);
        QCOMPARE(wired.mac, u"8c:16:45:00:00:01"_s);
        QVERIFY(wired.addresses.isEmpty());
        // The loopback's state is "unknown" while it works; its zero address is no MAC.
        const core::NetworkInterface &lo = s.interfaces.at(2);
        QCOMPARE(lo.kind, Kind::Loopback);
        QVERIFY(lo.linked);
        QVERIFY(lo.mac.isEmpty());
        QCOMPARE(lo.addresses, (QStringList{u"127.0.0.1/8"_s, u"::1/128"_s}));
        const core::NetworkInterface &tunnel = s.interfaces.at(3);
        QCOMPARE(tunnel.kind, Kind::Other);
        QVERIFY(!tunnel.physical);
        QVERIFY(tunnel.linked);
        const core::NetworkInterface &wifi = s.interfaces.at(4);
        QCOMPARE(wifi.kind, Kind::WiFi);
        QVERIFY(wifi.physical);
        QVERIFY(wifi.linked);
        QCOMPARE(wifi.addresses, (QStringList{u"192.168.1.23/24"_s, u"fe80::1/64"_s}));

        QCOMPARE(s.radios.size(), 2);
        QCOMPARE(s.radios.at(0).type, u"bluetooth"_s);
        QCOMPARE(s.radios.at(0).name, u"hci0"_s);
        QVERIFY(!s.radios.at(0).softBlocked);
        QCOMPARE(s.radios.at(1).type, u"wlan"_s);
        QVERIFY(s.radios.at(1).softBlocked);
        QVERIFY(!s.radios.at(1).hardBlocked);
    }

    /// An interface switched off is neither enabled nor linked, whatever its state says.
    void interfaceSwitchedOff()
    {
        const core::HostStatus s =
            core::parseHostStatus("@@net\neth1|down|52:54:00:12:34:56|1|0x1002|1|0|0\n");
        QCOMPARE(s.interfaces.size(), 1);
        QVERIFY(!s.interfaces.at(0).enabled);
        QVERIFY(!s.interfaces.at(0).linked);
    }

    /// A `df` without file system types, as `df -Pk` of other systems writes.
    void untypedDf()
    {
        const core::HostStatus s = core::parseHostStatus(
            "@@df\nFilesystem 1024-blocks Used Available Capacity Mounted on\n"
            "/dev/disk3s1 488245288 300000000 150000000 67% /System/Volumes/Data\n");
        QCOMPARE(s.filesystems.size(), 1);
        QVERIFY(s.filesystems.at(0).type.isEmpty());
        QCOMPARE(s.filesystems.at(0).mountPoint, u"/System/Volumes/Data"_s);
        QCOMPARE(s.filesystems.at(0).used, qint64{300000000} * 1024);
    }

    /// A host other than Linux tells only what uname tells; the rest stays unknown.
    void otherSystem()
    {
        const core::HostStatus s = core::parseHostStatus(
            "@@uname\nmac\nDarwin\n25.1.0\narm64\n@@os\n@@cpumodel\n@@cpus\n10\n@@stat\n"
            "@@loadavg\n@@uptime\n@@meminfo\n@@net\n@@addr\n@@rfkill\n");
        QCOMPARE(s.system, u"Darwin"_s);
        QCOMPARE(s.architecture, u"arm64"_s);
        QVERIFY(s.distribution.isEmpty());
        QCOMPARE(s.cpuCount, 10);
        QCOMPARE(s.cpu.total, quint64{0});
        QVERIFY(s.load.isEmpty());
        QCOMPARE(s.uptime, qint64{-1});
        QCOMPARE(s.memoryTotal, qint64{-1});
        QVERIFY(s.interfaces.isEmpty());
    }

    /// Nothing at all, as from a host without sh, gives an empty status.
    void emptyOutput()
    {
        const core::HostStatus s = core::parseHostStatus({});
        QVERIFY(s.hostname.isEmpty());
        QCOMPARE(s.memoryTotal, qint64{-1});
        QVERIFY(s.filesystems.isEmpty());
    }

    /// The CPU use between two readings; unknown before the first and after a reboot.
    void cpuUsage()
    {
        QCOMPARE(core::cpuUsage({.busy = 100, .total = 1000}, {.busy = 350, .total = 2000}), 25.0);
        QCOMPARE(core::cpuUsage({}, {.busy = 350, .total = 2000}), -1.0);
        QCOMPARE(core::cpuUsage({.busy = 100, .total = 1000}, {.busy = 100, .total = 1000}), -1.0);
        QCOMPARE(core::cpuUsage({.busy = 900, .total = 9000}, {.busy = 10, .total = 100}), -1.0);
    }

    /// A command without a connection fails at once, after the call returns.
    void commandWithoutConnection()
    {
        core::SshConnection ssh(core::SshSettings{});
        QSignalSpy finished(&ssh, &core::SshConnection::commandFinished);
        const quint64 id = ssh.runCommand("true");
        QCOMPARE(finished.size(), 0);
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished.at(0).at(0).toULongLong(), id);
        QVERIFY(finished.at(0).at(1).toByteArray().isEmpty());
        QVERIFY(!finished.at(0).at(2).toString().isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestHostStatus)
#include "tst_hoststatus.moc"
