#include "core/Model.h"
#include "core/Recoder.h"

#include <QStringDecoder>
#include <QTest>

using namespace Qt::StringLiterals;

/// Tests of the conversion between a host's character encoding and the terminal's UTF-8.
class TestRecoder : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// UTF-8 and unknown encodings pass bytes through unchanged.
    void passesUtf8Through()
    {
        core::Recoder utf8(u"UTF-8"_s);
        QVERIFY(!utf8.converts());
        const QByteArray bytes = "\xd0\x9f\xd1\x80\xd0\xb8 \x1b[1m\xff";
        QCOMPARE(utf8.toTerminal(bytes), bytes);
        QCOMPARE(utf8.toHost(bytes), bytes);
        QVERIFY(!core::Recoder(u"no-such-encoding"_s).converts());
    }

    /// Cyrillic text in Windows-1251 and KOI8-R reaches the terminal as UTF-8 and goes back,
    /// escape sequences untouched.
    void convertsCyrillic()
    {
        if (!QStringDecoder("windows-1251").isValid()) {
            QSKIP("This Qt converts no encodings beyond UTF-8 and Latin-1");
        }
        core::Recoder cp1251(u"windows-1251"_s);
        QVERIFY(cp1251.converts());
        QCOMPARE(cp1251.toTerminal("\x1b[1m\xcf\xf0\xe8\xe2\xe5\xf2\x1b[0m"),
                 u"\x1b[1mПривет\x1b[0m"_s.toUtf8());
        QCOMPARE(cp1251.toHost(u"ls Привет\r"_s.toUtf8()),
                 QByteArray("ls \xcf\xf0\xe8\xe2\xe5\xf2\r"));
        // A character the encoding lacks becomes "?".
        QCOMPARE(cp1251.toHost(u"a€b😀c"_s.toUtf8()), QByteArray("a\x88"
                                                                 "b?c"));

        core::Recoder koi8(u"KOI8-R"_s);
        QCOMPARE(koi8.toTerminal("\xf0\xd2\xc9\xd7\xc5\xd4"), u"Привет"_s.toUtf8());
    }

    /// A multibyte character split between chunks comes out whole.
    void keepsSplitCharacters()
    {
        if (!QStringDecoder("Shift_JIS").isValid()) {
            QSKIP("This Qt converts no encodings beyond UTF-8 and Latin-1");
        }
        core::Recoder sjis(u"Shift_JIS"_s);
        // "日本" in Shift_JIS is 93 fa 96 7b.
        QByteArray out = sjis.toTerminal("\x93");
        out += sjis.toTerminal("\xfa\x96");
        out += sjis.toTerminal("{"); // 0x7b
        QCOMPARE(out, u"日本"_s.toUtf8());
        // Typed UTF-8 split between chunks too.
        const QByteArray typed = u"日"_s.toUtf8();
        QByteArray sent = sjis.toHost(typed.first(1));
        sent += sjis.toHost(typed.sliced(1));
        QCOMPARE(sent, QByteArray("\x93\xfa"));
    }

    /// Every offered encoding name is one Qt knows, when it converts encodings at all.
    void offeredEncodingsAreKnown()
    {
        if (!QStringDecoder("windows-1251").isValid()) {
            QSKIP("This Qt converts no encodings beyond UTF-8 and Latin-1");
        }
        for (const QString &name : core::hostEncodings()) {
            QVERIFY2(QStringDecoder(name.toLatin1().constData()).isValid(), qPrintable(name));
        }
    }
};

QTEST_GUILESS_MAIN(TestRecoder)
#include "tst_recoder.moc"
