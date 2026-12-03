#include "ConnectionStand.h"
#include "ImmediatePrompter.h"
#include "core/Sftp.h"
#include "core/SshConnection.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>
#include <tuple>

using namespace Qt::StringLiterals;

using core::Connection;
using core::Sftp;

namespace {

/// Writes a file of a size filled with a repeating pattern.
void writeFile(const QString &path, qint64 size, char seed)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QByteArray block(qsizetype{64} * 1024, Qt::Uninitialized);
    for (qsizetype i = 0; i < block.size(); ++i) {
        block[i] = static_cast<char>(seed + (i * 7) % 251);
    }
    for (qint64 left = size; left > 0; left -= block.size()) {
        file.write(block.constData(), std::min<qint64>(left, block.size()));
    }
}

/// Returns the SHA-256 of a file.
QByteArray digest(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&file);
    return hash.result();
}

} // namespace

/// SFTP against the test stand of tests/docker-compose.yaml, whose host TERMNIX_TEST_STAND names.
class TestSftpStand : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Skips everything when the stand is not used; otherwise connects to it.
    void initTestCase()
    {
        if (standHost().isEmpty()) {
            QSKIP("TERMNIX_TEST_STAND is not set");
        }
        QVERIFY2(standAnswers(), "The test stand does not answer");
        QVERIFY(m_dir.isValid());
        core::SshSettings settings = standSettings();
        settings.shell = false;
        m_ssh = std::make_unique<core::SshConnection>(settings);
        m_ssh->setPrompter(
            immediatePrompter([](const core::Prompt &) { return QStringLiteral("yes"); }));
        m_ssh->open();
        QTRY_COMPARE_WITH_TIMEOUT(m_ssh->state(), Connection::State::Connected, 15000);
        // A folder of its own on the stand, so that runs do not meet.
        const auto home = list(QString());
        QVERIFY(home.has_value());
        m_home = home->first;
        m_remote = m_home + u"/sftp-test-"_s + QString::number(QDateTime::currentMSecsSinceEpoch());
        QCOMPARE(run(sftp()->makeDirectory(m_remote)), Sftp::Outcome::Done);
    }

    void cleanupTestCase()
    {
        if (m_ssh && m_ssh->state() == Connection::State::Connected) {
            run(sftp()->remove({m_remote}));
            m_ssh->close();
        }
    }

    /// A listing of the home folder resolves its path; new folders, renames and deletion show in
    /// the listings; a missing folder fails with a reason.
    void folders()
    {
        QVERIFY(m_home.startsWith(u'/'));
        QCOMPARE(run(sftp()->makeDirectory(m_remote + u"/a"_s)), Sftp::Outcome::Done);
        QCOMPARE(run(sftp()->rename(m_remote + u"/a"_s, m_remote + u"/b"_s)), Sftp::Outcome::Done);
        auto listed = list(m_remote);
        QVERIFY(listed.has_value());
        QCOMPARE(listed->second.size(), 1);
        QCOMPARE(listed->second.constFirst().name, u"b"_s);
        QVERIFY(listed->second.constFirst().directory);
        QCOMPARE(run(sftp()->remove({m_remote + u"/b"_s})), Sftp::Outcome::Done);
        QVERIFY(list(m_remote)->second.isEmpty());

        QString error;
        QCOMPARE(run(sftp()->list(m_remote + u"/missing"_s), &error), Sftp::Outcome::Failed);
        QVERIFY(!error.isEmpty());
    }

    /// A folder with a large file and a nested one goes up and comes back the same; an existing
    /// file is skipped or replaced as asked; the folder is deleted with what it holds.
    void transfers()
    {
        const QString up = m_dir.filePath(u"up"_s);
        QVERIFY(QDir().mkpath(up + u"/tree/nested"_s));
        writeFile(up + u"/tree/big.bin"_s, 9 * 1024 * 1024 + 123, 1);
        writeFile(up + u"/tree/nested/small.txt"_s, 10, 2);
        writeFile(up + u"/tree/nested/empty"_s, 0, 3);

        QSignalSpy progress(sftp(), &Sftp::progressed);
        QCOMPARE(run(sftp()->upload({up + u"/tree"_s}, m_remote, core::Existing::Replace)),
                 Sftp::Outcome::Done);
        QVERIFY(!progress.isEmpty());
        const QList<QVariant> &last = progress.constLast();
        QCOMPARE(last.at(1).toLongLong(), last.at(2).toLongLong());
        QCOMPARE(last.at(2).toLongLong(), 9 * 1024 * 1024 + 133);

        const QString down = m_dir.filePath(u"down"_s);
        QVERIFY(QDir().mkpath(down));
        QCOMPARE(run(sftp()->download({m_remote + u"/tree"_s}, down, core::Existing::Replace)),
                 Sftp::Outcome::Done);
        for (const QString &name : {u"big.bin"_s, u"nested/small.txt"_s, u"nested/empty"_s}) {
            QCOMPARE(digest(down + u"/tree/"_s + name), digest(up + u"/tree/"_s + name));
        }

        // Skipped, the remote file stays; replaced, it changes.
        writeFile(up + u"/tree/nested/small.txt"_s, 20, 5);
        QCOMPARE(run(sftp()->upload({up + u"/tree"_s}, m_remote, core::Existing::Skip)),
                 Sftp::Outcome::Done);
        QCOMPARE(run(sftp()->download({m_remote + u"/tree/nested/small.txt"_s}, down,
                                      core::Existing::Replace)),
                 Sftp::Outcome::Done);
        QCOMPARE(QFileInfo(down + u"/small.txt"_s).size(), 10);
        QCOMPARE(run(sftp()->upload({up + u"/tree/nested/small.txt"_s},
                                    m_remote + u"/tree/nested"_s, core::Existing::Replace)),
                 Sftp::Outcome::Done);
        QCOMPARE(run(sftp()->download({m_remote + u"/tree/nested/small.txt"_s}, down,
                                      core::Existing::Replace)),
                 Sftp::Outcome::Done);
        QCOMPARE(QFileInfo(down + u"/small.txt"_s).size(), 20);

        QCOMPARE(run(sftp()->remove({m_remote + u"/tree"_s})), Sftp::Outcome::Done);
        QVERIFY(list(m_remote)->second.isEmpty());
    }

    /// A pipe is never opened: chosen itself it fails at once, inside a folder it is left out.
    void pipes()
    {
        const QString folder = m_dir.filePath(u"pipes"_s);
        QVERIFY(QDir().mkpath(folder));
        writeFile(folder + u"/plain"_s, 10, 4);
        const QString pipe = folder + u"/pipe"_s;
        QCOMPARE(::mkfifo(QFile::encodeName(pipe).constData(), 0600), 0);
        QString error;
        QCOMPARE(run(sftp()->upload({pipe}, m_remote, core::Existing::Replace), &error),
                 Sftp::Outcome::Failed);
        QVERIFY(error.contains(u"pipe"_s));
        QCOMPARE(run(sftp()->upload({folder}, m_remote, core::Existing::Replace)),
                 Sftp::Outcome::Done);
        const auto listed = list(m_remote + u"/pipes"_s);
        QVERIFY(listed.has_value());
        QCOMPARE(listed->second.size(), 1);
        QCOMPARE(listed->second.constFirst().name, u"plain"_s);
        QCOMPARE(run(sftp()->remove({m_remote + u"/pipes"_s})), Sftp::Outcome::Done);
    }

    /// A small file that does not fit on the disk fails, though its data waits in a buffer until
    /// the end.
    void fullDisk()
    {
        const QString small = m_dir.filePath(u"small"_s);
        writeFile(small, 100, 6);
        QCOMPARE(run(sftp()->upload({small}, m_remote, core::Existing::Replace)),
                 Sftp::Outcome::Done);
        const QString down = m_dir.filePath(u"full"_s);
        QVERIFY(QDir().mkpath(down));
        // Writing to this device always finds the disk full.
        QVERIFY(QFile::link(u"/dev/full"_s, down + u"/small"_s));
        QString error;
        QCOMPARE(
            run(sftp()->download({m_remote + u"/small"_s}, down, core::Existing::Replace), &error),
            Sftp::Outcome::Failed);
        QVERIFY(error.startsWith(u"small: "_s));
        QCOMPARE(run(sftp()->remove({m_remote + u"/small"_s})), Sftp::Outcome::Done);
    }

    /// A cancelled transfer stops and leaves no half-written file; one cancelled before it
    /// starts ends at once.
    void cancel()
    {
        const QString big = m_dir.filePath(u"huge.bin"_s);
        QFile file(big);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.resize(512LL * 1024 * 1024));
        file.close();

        QSignalSpy progress(sftp(), &Sftp::progressed);
        QSignalSpy finished(sftp(), &Sftp::finished);
        const quint64 id = sftp()->upload({big}, m_remote, core::Existing::Replace);
        const quint64 queued = sftp()->upload({big}, m_remote, core::Existing::Replace);
        sftp()->cancel(queued);
        QTRY_VERIFY_WITH_TIMEOUT(std::ranges::any_of(progress,
                                                     [id](const QList<QVariant> &args) {
                                                         return args.at(0).toULongLong() == id &&
                                                                args.at(1).toLongLong() > 0;
                                                     }),
                                 15000);
        sftp()->cancel(id);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 2, 15000);
        for (const QList<QVariant> &args : finished) {
            QCOMPARE(args.at(1).value<Sftp::Outcome>(), Sftp::Outcome::Cancelled);
        }
        QVERIFY(list(m_remote)->second.isEmpty());
    }

    /// Over a terminal's connection, the shell answers while a transfer runs.
    void besideTheTerminal()
    {
        core::SshConnection ssh(standSettings());
        ssh.setPrompter(
            immediatePrompter([](const core::Prompt &) { return QStringLiteral("yes"); }));
        QByteArray output;
        connect(&ssh, &Connection::received, this,
                [&output](const QByteArray &bytes) { output += bytes; });
        ssh.open();
        QTRY_COMPARE_WITH_TIMEOUT(ssh.state(), Connection::State::Connected, 15000);
        const QString big = m_dir.filePath(u"terminal.bin"_s);
        writeFile(big, qint64{64} * 1024 * 1024, 9);
        QSignalSpy finished(ssh.sftp(), &Sftp::finished);
        const quint64 id = ssh.sftp()->upload({big}, m_remote, core::Existing::Replace);
        ssh.write("echo alive-$((40+2))\r");
        QTRY_VERIFY_WITH_TIMEOUT(output.contains("alive-42"), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 60000);
        QCOMPARE(finished.constFirst().at(0).toULongLong(), id);
        QCOMPARE(finished.constFirst().at(1).value<Sftp::Outcome>(), Sftp::Outcome::Done);
        // The terminal's exit ends the connection; what waits fails.
        ssh.write("exit\r");
        QTRY_COMPARE_WITH_TIMEOUT(ssh.state(), Connection::State::Closed, 10000);
        QString error;
        QCOMPARE(run(ssh.sftp()->list(m_remote), &error, ssh.sftp()), Sftp::Outcome::Failed);
        QCOMPARE(run(sftp()->remove({m_remote + u"/terminal.bin"_s})), Sftp::Outcome::Done);
    }

private:
    Sftp *sftp() const { return m_ssh->sftp(); }

    /// Waits for a request's end; a listing that worked counts as done.
    Sftp::Outcome run(quint64 id, QString *error = nullptr, Sftp *on = nullptr)
    {
        Sftp *target = on ? on : sftp();
        std::optional<Sftp::Outcome> outcome;
        QMetaObject::Connection a =
            connect(target, &Sftp::finished, this,
                    [&](quint64 done, Sftp::Outcome result, const QString &message) {
                        if (done == id) {
                            outcome = result;
                            if (error) {
                                *error = message;
                            }
                        }
                    });
        QMetaObject::Connection b = connect(target, &Sftp::listed, this, [&](quint64 done) {
            if (done == id) {
                outcome = Sftp::Outcome::Done;
            }
        });
        std::ignore = QTest::qWaitFor([&] { return outcome.has_value(); }, 60000);
        disconnect(a);
        disconnect(b);
        return outcome.value_or(Sftp::Outcome::Failed);
    }

    /// Lists a folder; no value when it fails.
    std::optional<std::pair<QString, QList<core::RemoteEntry>>> list(const QString &path)
    {
        std::optional<std::pair<QString, QList<core::RemoteEntry>>> result;
        bool failed = false;
        const quint64 id = sftp()->list(path);
        QMetaObject::Connection a = connect(
            sftp(), &Sftp::listed, this,
            [&](quint64 done, const QString &resolved, const QList<core::RemoteEntry> &entries) {
                if (done == id) {
                    result = std::pair{resolved, entries};
                }
            });
        QMetaObject::Connection b = connect(sftp(), &Sftp::finished, this,
                                            [&](quint64 done) { failed = failed || done == id; });
        std::ignore = QTest::qWaitFor([&] { return result.has_value() || failed; }, 15000);
        disconnect(a);
        disconnect(b);
        return result;
    }

    QTemporaryDir m_dir;
    std::unique_ptr<core::SshConnection> m_ssh;
    QString m_home;
    QString m_remote;
};

QTEST_MAIN(TestSftpStand)
#include "tst_sftp_stand.moc"
