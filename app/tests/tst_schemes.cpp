#include "app/OwnSchemes.h"
#include "terminal/SchemeFiles.h"

#include <QDir>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using terminal::readSchemes;
using terminal::Scheme;

namespace {

/// Returns the colour a test file gives to one of the sixteen colours.
QColor ansi(int index)
{
    return {index * 10, 100, 200 - index};
}

/// Returns a Konsole scheme.
QByteArray konsole()
{
    QByteArray text = "[General]\nDescription=Night\n[Background]\nColor=1,2,3\n"
                      "[Foreground]\nColor=250,251,252\n";
    for (int i = 0; i < 16; ++i) {
        text += u"[Color%1%2]\nColor=%3,100,%4\n"_s.arg(i % 8)
                    .arg(i < 8 ? QString() : u"Intense"_s)
                    .arg(i * 10)
                    .arg(200 - i)
                    .toUtf8();
    }
    return text;
}

/// Returns an iTerm2 preset.
QByteArray iterm()
{
    const auto color = [](const QString &name, const QColor &c) {
        return u"<key>%1</key><dict><key>Color Space</key><string>sRGB</string>"
               "<key>Red Component</key><real>%2</real><key>Green Component</key><real>%3</real>"
               "<key>Blue Component</key><real>%4</real></dict>"_s.arg(name)
                   .arg(c.red() / 255.0, 0, 'f', 9)
                   .arg(c.green() / 255.0, 0, 'f', 9)
                   .arg(c.blue() / 255.0, 0, 'f', 9);
    };
    QString text = u"<?xml version=\"1.0\"?><plist version=\"1.0\"><dict>"_s;
    for (int i = 0; i < 16; ++i) {
        text += color(u"Ansi %1 Color"_s.arg(i), ansi(i));
    }
    text += color(u"Background Color"_s, {1, 2, 3}) +
            color(u"Foreground Color"_s, {250, 251, 252}) + color(u"Cursor Color"_s, {9, 9, 9}) +
            u"</dict></plist>"_s;
    return text.toUtf8();
}

} // namespace

/// Tests of terminal colour schemes: the files they are read from and the person's own ones.
class TestSchemes : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }

    void init() { removeSchemes(); }

    /// Leaves no schemes for the other tests.
    void cleanup() { removeSchemes(); }

    /// Every built-in scheme has all its colours and an id of its own.
    void builtIn()
    {
        QSet<QString> ids;
        for (const QString &id : terminal::schemeIds()) {
            const Scheme s = terminal::scheme(id);
            QVERIFY(terminal::isBuiltInScheme(id));
            QVERIFY(s.background.isValid() && s.foreground.isValid() && s.cursor.isValid());
            QVERIFY(std::ranges::all_of(s.ansi, &QColor::isValid));
            ids.insert(id);
        }
        QCOMPARE(ids.size(), terminal::schemeIds().size());
        QVERIFY(!terminal::schemeExists(u"none"_s));
        QCOMPARE(terminal::scheme(u"none"_s).id, u"github-dark"_s);
    }

    /// Konsole and iTerm2 files give every colour.
    void konsoleAndIterm()
    {
        for (const QByteArray &data : {konsole(), iterm()}) {
            const QList<Scheme> read = readSchemes(data, u"file"_s);
            QCOMPARE(read.size(), 1);
            const Scheme &s = read.first();
            QCOMPARE(s.background, QColor(1, 2, 3));
            QCOMPARE(s.foreground, QColor(250, 251, 252));
            for (int i = 0; i < 16; ++i) {
                QCOMPARE(s.ansi[static_cast<std::size_t>(i)], ansi(i));
            }
        }
        QCOMPARE(readSchemes(konsole(), u"file"_s).first().name, u"Night"_s);
        // Konsole names no cursor: the text's colour is taken. iTerm2 names no scheme.
        QCOMPARE(readSchemes(konsole(), u"file"_s).first().cursor, QColor(250, 251, 252));
        QCOMPARE(readSchemes(iterm(), u"file"_s).first().name, u"file"_s);
    }

    /// Windows Terminal's settings give their schemes, comments and all; a lone scheme is read too
    /// and what is written is read back.
    void windowsTerminal()
    {
        Scheme first = terminal::scheme(u"nord"_s);
        first.name = u"First // not a comment"_s;
        const QByteArray one = terminal::writeScheme(first);
        const QByteArray settings =
            R"(// Settings
{ "profiles": [1, 2,], /* a
list */ "schemes": [ )" +
            one + R"(, { "name": "Broken" }, ] })";
        const QList<Scheme> read = readSchemes(settings, u"file"_s);
        QCOMPARE(read.size(), 1);
        first.id.clear();
        QVERIFY(read.first() == first);
        QVERIFY(readSchemes(one, u"file"_s).first() == first);
    }

    /// base16 schemes are read in their flat and their nested form.
    void base16()
    {
        QByteArray flat = "scheme: \"Flat\"\nauthor: \"Someone\"\n";
        QByteArray nested = "system: \"base16\"\nname: \"Nested\"\npalette:\n";
        for (int i = 0; i < 16; ++i) {
            const QByteArray key = "base0" + QByteArray::number(i, 16).toUpper();
            const QByteArray value = "0000" + QByteArray::number(i * 16, 16).rightJustified(2, '0');
            flat += key + ": \"" + value + "\" # shade\n";
            nested += "  " + key + ": \"#" + value + "\"\n";
        }
        for (const auto &[data, name] : {std::pair{flat, u"Flat"_s}, {nested, u"Nested"_s}}) {
            const QList<Scheme> read = readSchemes(data, u"file"_s);
            QCOMPARE(read.size(), 1);
            QCOMPARE(read.first().name, name);
            QCOMPARE(read.first().background, QColor(0, 0, 0));
            QCOMPARE(read.first().foreground, QColor(0, 0, 0x50));
            QCOMPARE(read.first().ansi[1], QColor(0, 0, 0x80));
            QCOMPARE(read.first().ansi[8], QColor(0, 0, 0x30));
        }
    }

    /// What holds no whole scheme gives none, whatever it is.
    void unreadable()
    {
        for (const QByteArray &data :
             {QByteArray(), QByteArray("text"), QByteArray("{"), QByteArray("[]"),
              QByteArray("<plist><dict><key>x"), QByteArray("[Background]\nColor=1,2\n"),
              konsole().replace("[Color3]", "[Colour3]"), QByteArray("base00: \"00000\"\n"),
              QByteArray("\x00\xff\xfe binary", 10), QByteArray("/* never closed")}) {
            QVERIFY(readSchemes(data, u"file"_s).isEmpty());
        }
    }

    /// Own schemes are kept across a restart, can be changed and deleted; the built-in ones cannot.
    void ownSchemes()
    {
        QString id;
        Scheme mine = terminal::scheme(u"dracula"_s);
        mine.id.clear();
        mine.name = u"Mine"_s;
        {
            app::OwnSchemes schemes;
            const QSignalSpy changed(&schemes, &app::OwnSchemes::changed);
            id = *schemes.save(mine);
            QCOMPARE(changed.count(), 1);
        }
        // Without the object there are only the built-in ones.
        QVERIFY(!terminal::schemeExists(id));
        app::OwnSchemes schemes;
        QVERIFY(terminal::schemeExists(id));
        QVERIFY(!terminal::isBuiltInScheme(id));
        mine = terminal::scheme(id);
        mine.background = QColor(u"#400000"_s);
        QCOMPARE(*schemes.save(mine), id);
        QCOMPARE(terminal::scheme(id).background, QColor(u"#400000"_s));
        QVERIFY(!schemes.save(terminal::scheme(u"nord"_s)));
        QVERIFY(!schemes.remove(u"nord"_s));
        QVERIFY(!schemes.remove(u"own-../../settings"_s));
        QVERIFY(schemes.remove(id).has_value());
        QVERIFY(!terminal::schemeExists(id));
        QCOMPARE(terminal::scheme(id).id, u"github-dark"_s);
    }

    /// Importing the same file again gives its scheme another name; a file without one says why.
    void import()
    {
        const QTemporaryDir dir;
        const auto write = [&dir](const QString &name, const QByteArray &data) {
            QFile file(dir.filePath(name));
            return file.open(QIODevice::WriteOnly) && file.write(data) == data.size()
                       ? file.fileName()
                       : QString();
        };
        app::OwnSchemes schemes;
        const QString night = write(u"night.colorscheme"_s, konsole());
        const QString first = schemes.import(night)->constFirst();
        const QString second = schemes.import(night)->constFirst();
        QCOMPARE(terminal::scheme(first).name, u"Night"_s);
        QCOMPARE(terminal::scheme(second).name, u"Night 2"_s);
        const auto bad = schemes.import(write(u"bad.yaml"_s, "nothing: here\n"));
        QVERIFY(!bad);
        QVERIFY(!bad.error().message.isEmpty());
        QVERIFY(!schemes.import(dir.filePath(u"missing"_s)));
    }

private:
    /// Deletes the person's own schemes of the test folder.
    static void removeSchemes()
    {
        QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
             u"/termnix/schemes"_s)
            .removeRecursively();
    }
};

QTEST_MAIN(TestSchemes)
#include "tst_schemes.moc"
