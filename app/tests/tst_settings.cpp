#include "app/FileList.h"
#include "app/Pickers.h"
#include "app/Settings.h"
#include "app/WordMatch.h"
#include "ui/Palette.h"
#include "ui/Theme.h"

#include <QEvent>
#include <QFile>
#include <QStandardPaths>
#include <QTest>
#include <QWidget>

using namespace Qt::StringLiterals;

/// Tests of the settings kept on the device, and of small texts and choices the interface makes.
class TestSettings : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }

    void init()
    {
        for (const auto place :
             {QStandardPaths::GenericConfigLocation, QStandardPaths::GenericStateLocation}) {
            for (const auto &name : {u"/termnix/settings.ini"_s, u"/termnix/state.ini"_s}) {
                QFile::remove(QStandardPaths::writableLocation(place) + name);
            }
        }
    }

    /// Nothing changes for a person who has set nothing.
    void defaults()
    {
        const Settings settings;
        QCOMPARE(Settings::current(), &settings);
        const TerminalSettings t = settings.terminal();
        QCOMPARE(t.lineSpacing, 100);
        QCOMPARE(t.padding, 8);
        QCOMPARE(t.opacity, 100);
        QCOMPARE(t.rightClick, RightClick::Menu);
        const ConnectionSettings c = settings.connection();
        QCOMPARE(c.keepAlive, 0);
        QCOMPARE(c.timeout, 15);
        QCOMPARE(c.attempts, 3);
        QCOMPARE(c.retryAfter, 5);
        QVERIFY(c.user.isEmpty());
        QCOMPARE(settings.files().conflict, Conflict::Ask);
        QVERIFY(!settings.highContrast() && !settings.compactLists() && !settings.restoreTabs());
        QVERIFY(settings.accent().isEmpty());
        QCOMPARE(settings.doubleClick(), DoubleClick::Connect);
    }

    /// What is set is kept.
    void kept()
    {
        {
            Settings settings;
            TerminalSettings t = settings.terminal();
            t.lineSpacing = 120;
            t.padding = 0;
            t.opacity = 85;
            t.rightClick = RightClick::CopyOrPaste;
            settings.setTerminal(t);
            settings.setConnection({.keepAlive = 30,
                                    .timeout = 40,
                                    .attempts = 0,
                                    .retryAfter = 9,
                                    .user = u"admin"_s});
            settings.setFiles(
                {.downloads = u"/srv/in"_s, .showHidden = true, .conflict = Conflict::Skip});
            settings.setHighContrast(true);
            settings.setAccent(u"#AA3300"_s);
            settings.setCompactLists(true);
            settings.setRestoreTabs(true);
            settings.setOpenTabs({u"{\"type\":\"settings\"}"_s});
            settings.setDoubleClick(DoubleClick::Files);
        }
        const Settings settings;
        QCOMPARE(settings.terminal().lineSpacing, 120);
        QCOMPARE(settings.terminal().padding, 0);
        QCOMPARE(settings.terminal().opacity, 85);
        QCOMPARE(settings.terminal().rightClick, RightClick::CopyOrPaste);
        QCOMPARE(settings.connection().keepAlive, 30);
        QCOMPARE(settings.connection().timeout, 40);
        QCOMPARE(settings.connection().attempts, 0);
        QCOMPARE(settings.connection().retryAfter, 9);
        QCOMPARE(settings.connection().user, u"admin"_s);
        QCOMPARE(settings.files().downloads, u"/srv/in"_s);
        QVERIFY(settings.files().showHidden);
        QCOMPARE(settings.files().conflict, Conflict::Skip);
        QVERIFY(settings.highContrast() && settings.compactLists() && settings.restoreTabs());
        QCOMPARE(settings.accent(), u"#aa3300"_s);
        QCOMPARE(settings.openTabs(), QStringList{u"{\"type\":\"settings\"}"_s});
        QCOMPARE(settings.doubleClick(), DoubleClick::Files);
    }

    /// Values a person wrote into the file by hand stay within bounds.
    void bounded()
    {
        {
            QSettings file(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
                               u"/termnix/settings.ini"_s,
                           QSettings::IniFormat);
            file.setValue(u"terminal/opacity"_s, 0);
            file.setValue(u"terminal/lineSpacing"_s, 9000);
            file.setValue(u"terminal/rightClick"_s, u"unknown"_s);
            file.setValue(u"connection/timeout"_s, -4);
            file.setValue(u"appearance/accent"_s, u"no colour"_s);
        }
        const Settings settings;
        QCOMPARE(settings.terminal().opacity, 30);
        QCOMPARE(settings.terminal().lineSpacing, 200);
        QCOMPARE(settings.terminal().rightClick, RightClick::Menu);
        QCOMPARE(settings.connection().timeout, 1);
        QVERIFY(settings.accent().isEmpty());
    }

    /// A search finds words in any case and order, whatever parts them.
    void words()
    {
        QVERIFY(app::wordsMatch(u""_s, {u"web-01"_s}));
        QVERIFY(app::wordsMatch(u"WEB 01"_s, {u"web-01"_s}));
        QVERIFY(app::wordsMatch(u"prod web"_s, {u"web-01"_s, u"Work / Production"_s}));
        QVERIFY(!app::wordsMatch(u"web 02"_s, {u"web-01"_s}));
    }

    /// Small sizes are counted in bytes in the right number.
    void sizes()
    {
        QVERIFY(app::sizeText(70).contains(u"70"_s));
        QVERIFY(app::sizeText(0).contains(u"0"_s));
        QVERIFY(app::sizeText(2048).contains(u"2"_s));
        QVERIFY(app::sizeText(1023) != app::sizeText(1024));
    }

    /// An item saved with the glyph VPN had before shows as VPN; an unknown one keeps its name.
    void iconNames()
    {
        QCOMPARE(app::itemIconLabel(u"Security"_s), u"VPN"_s);
        QCOMPARE(app::itemIconLabel(u"Kubernetes"_s), u"Kubernetes"_s);
        QCOMPARE(app::itemIconLabel(u"Unknown"_s), u"Unknown"_s);
        for (const auto &glyph : {u"Security"_s, u"Docker"_s, u"Nas"_s, u"Windows"_s}) {
            QVERIFY(!app::itemIcon(glyph, QString()).pixmap(16, 16).isNull());
        }
    }

    /// A change of the theme styles each widget a few times, however deep it lies in others: once
    /// for each of its parents would make it slow.
    void themeChangeIsCheap()
    {
        /// Counts how often it is told that its style changed.
        class Counter : public QWidget
        {
        public:
            using QWidget::QWidget;
            int changes = 0;

        protected:
            /// Counts the event.
            void changeEvent(QEvent *event) override
            {
                changes += event->type() == QEvent::StyleChange ? 1 : 0;
                QWidget::changeEvent(event);
            }
        };
        ui::Theme theme;
        theme.setTheme(ui::PaletteId::GitHub, false);
        theme.apply();
        QWidget window;
        QWidget *inner = &window;
        for (int i = 0; i < 12; ++i) {
            inner = new QWidget(inner);
        }
        auto *counter = new Counter(inner);
        window.show();
        counter->changes = 0;
        theme.setTheme(ui::PaletteId::GitHub, true);
        QVERIFY2(counter->changes > 0 && counter->changes <= 3,
                 qPrintable(QString::number(counter->changes)));
        qApp->setStyleSheet(QString());
    }

    /// Whatever accent is chosen, and with high contrast, texts stay readable in every theme.
    void readableThemes()
    {
        for (const ui::PaletteId id : ui::allPalettes()) {
            for (const bool dark : {false, true}) {
                const ui::Roles base = ui::roles(id, dark);
                for (const auto &accent :
                     {u"#ffff00"_s, u"#000000"_s, u"#ffffff"_s, u"#cc3366"_s}) {
                    const ui::Roles r = ui::withAccent(base, QColor(accent));
                    QVERIFY(ui::contrast(r.primary, r.surface) >= ui::TextContrast);
                    QVERIFY(ui::contrast(r.onPrimary, r.primary) >= ui::TextContrast);
                    QVERIFY(ui::contrast(r.onPrimaryContainer, r.primaryContainer) >=
                            ui::TextContrast);
                }
                QCOMPARE(ui::withAccent(base, QColor()).primary, base.primary);
                const ui::Roles high = ui::withHighContrast(base);
                QVERIFY(ui::contrast(high.onSurfaceVariant, high.surface) >= ui::StrongContrast);
                QVERIFY(ui::contrast(high.outline, high.surface) >= ui::TextContrast);
                QVERIFY(ui::contrast(high.error, high.surface) >= ui::StrongContrast);
                QVERIFY(ui::contrast(high.onPrimary, high.primary) >= ui::TextContrast);
            }
        }
    }
};

QTEST_MAIN(TestSettings)
#include "tst_settings.moc"
