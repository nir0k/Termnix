#include "app/FileList.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QHeaderView>
#include <QTest>

using namespace Qt::StringLiterals;

/// The list of a Files view: its order and its columns.
class TestFileList : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QFont font = QApplication::font();
        font.setPixelSize(16);
        QApplication::setFont(font);
        m_theme = std::make_unique<ui::Theme>();
        m_theme->apply();
    }

    void cleanupTestCase() { m_theme.reset(); }

    /// Entries are sorted by any column both ways; folders stay first and numbers in names count
    /// as numbers.
    void sorting()
    {
        app::FileModel model(true);
        model.setEntries(u"/srv"_s, entries());
        QCOMPARE(shown(model), (QStringList{u"Docs"_s, u"zoo"_s, u"file2"_s, u"file10"_s}));
        model.sort(app::FileModel::Name, Qt::DescendingOrder);
        QCOMPARE(shown(model), (QStringList{u"zoo"_s, u"Docs"_s, u"file10"_s, u"file2"_s}));
        model.sort(app::FileModel::Size, Qt::AscendingOrder);
        QCOMPARE(shown(model), (QStringList{u"Docs"_s, u"zoo"_s, u"file10"_s, u"file2"_s}));
        model.sort(app::FileModel::Modified, Qt::AscendingOrder);
        QCOMPARE(shown(model), (QStringList{u"zoo"_s, u"Docs"_s, u"file2"_s, u"file10"_s}));
        model.sort(app::FileModel::Details, Qt::DescendingOrder);
        QCOMPARE(shown(model), (QStringList{u"zoo"_s, u"Docs"_s, u"file2"_s, u"file10"_s}));
        // The order stays for the next folder and when hidden files show.
        model.sort(app::FileModel::Name, Qt::DescendingOrder);
        model.setShowHidden(true);
        QCOMPARE(shown(model).last(), u".hidden"_s);
    }

    /// A click on a column's title sorts by it; chosen entries stay chosen.
    void headerClick()
    {
        app::FileModel model(true);
        app::FileView view;
        view.setModel(&model);
        view.sortByColumn(app::FileModel::Name, Qt::AscendingOrder);
        model.setEntries(u"/srv"_s, entries());
        view.resize(900, 300);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QVERIFY(view.header()->sectionsClickable());
        view.setCurrentIndex(model.index(2, 0));
        QCOMPARE(model.entry(view.currentIndex().row()).name, u"file2"_s);
        QHeaderView *header = view.header();
        QTest::mouseClick(header->viewport(), Qt::LeftButton, {},
                          QPoint(header->sectionViewportPosition(app::FileModel::Size) + 20, 10));
        QCOMPARE(header->sortIndicatorSection(), static_cast<int>(app::FileModel::Size));
        QCOMPARE(model.entry(view.currentIndex().row()).name, u"file2"_s);
        QCOMPARE(view.selectionModel()->selectedRows().size(), 1);
    }

    /// A narrow list gives up the permissions, then the dates, never the names.
    void columns()
    {
        app::FileModel model(true);
        app::FileView view;
        view.setModel(&model);
        view.header()->setSectionResizeMode(app::FileModel::Name, QHeaderView::Stretch);
        model.setEntries(u"/srv"_s, entries());
        view.resize(900, 300);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QVERIFY(!view.isColumnHidden(app::FileModel::Details));
        QVERIFY(!view.isColumnHidden(app::FileModel::Modified));
        for (const int width : {700, 450, 300}) {
            view.resize(width, 300);
            QTest::qWait(20);
            QVERIFY(view.columnWidth(app::FileModel::Name) >= m_theme->px(9));
        }
        QVERIFY(view.isColumnHidden(app::FileModel::Details));
        QVERIFY(view.isColumnHidden(app::FileModel::Modified));
        // The panel beside a terminal never shows the permissions.
        view.setCompact(true);
        view.resize(900, 300);
        QTest::qWait(20);
        QVERIFY(view.isColumnHidden(app::FileModel::Details));
        QVERIFY(!view.isColumnHidden(app::FileModel::Modified));
    }

private:
    /// Returns sample entries in no order.
    static QList<core::RemoteEntry> entries()
    {
        return {{.name = u"file10"_s, .size = 5, .permissions = 0600, .modified = 400},
                {.name = u"zoo"_s, .permissions = 0755, .modified = 100, .directory = true},
                {.name = u"file2"_s, .size = 900, .permissions = 0644, .modified = 300},
                {.name = u".hidden"_s, .size = 1, .permissions = 0600, .modified = 50},
                {.name = u"Docs"_s, .permissions = 0700, .modified = 200, .directory = true}};
    }

    /// Returns the names in the order shown.
    static QStringList shown(const app::FileModel &model)
    {
        QStringList names;
        for (int row = 0; row < model.rowCount(); ++row) {
            names.append(model.entry(row).name);
        }
        return names;
    }

    std::unique_ptr<ui::Theme> m_theme;
};

QTEST_MAIN(TestFileList)
#include "tst_filelist.moc"
