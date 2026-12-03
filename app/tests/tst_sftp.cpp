#include "core/Sftp.h"
#include "core/SftpWorker.h"
#include "core/SshConnection.h"

#include <QTest>

using namespace Qt::StringLiterals;

/// SFTP without a server; transfers and listings are in tst_sftp_stand.cpp.
class TestSftp : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Once the connection has ended no request is taken: it would never be answered.
    void endedConnection()
    {
        core::SftpWorker worker(std::make_shared<core::SshOutlet>(nullptr));
        QVERIFY(worker.post({}));
        worker.abandon(u"ended"_s);
        QVERIFY(!worker.busy());
        QVERIFY(!worker.post({}));
        QVERIFY(!worker.busy());
    }

    /// A name a server sends is one entry of its folder: it never leads elsewhere.
    void entryNames()
    {
        for (const QString &name : {u"file"_s, u"..."_s, u".hidden"_s, u"a b"_s, u"a\\b"_s}) {
            QVERIFY2(core::sftpIsEntryName(name), qPrintable(name));
        }
        for (const QString &name : {QString(), u"."_s, u".."_s, u"/etc/passwd"_s, u"../up"_s,
                                    u"a/b"_s, u"a/"_s, u"a\0b"_s}) {
            QVERIFY2(!core::sftpIsEntryName(name), qPrintable(name));
        }
        // A path may end in such a name as well.
        QVERIFY(!core::sftpIsEntryName(core::sftpBaseName(u"/"_s)));
        QVERIFY(!core::sftpIsEntryName(core::sftpBaseName(u"/home/.."_s)));
        QVERIFY(core::sftpIsEntryName(core::sftpBaseName(u"/home/user/"_s)));
    }
};

QTEST_MAIN(TestSftp)
#include "tst_sftp.moc"
