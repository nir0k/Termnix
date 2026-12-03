#include "MainWindowTest.h"
#include "app/CollectionEditor.h"
#include "app/HostEditor.h"
#include "app/IdentityEditor.h"
#include "app/KeychainTab.h"
#include "app/Pages.h"
#include "app/Pickers.h"
#include "app/SettingsTab.h"
#include "ui/Widgets.h"

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

using namespace Qt::StringLiterals;

/// The editors and the settings shown in tabs, and the menu of a tab.
class TestTabs : public MainWindowTest
{
    Q_OBJECT

private Q_SLOTS:
    /// The settings open once as a tab and show their sections.
    void settingsTab()
    {
        const int count = tabs()->count();
        Q_EMIT sidebar()->settingsRequested();
        auto *settings = qobject_cast<app::SettingsTab *>(currentTab());
        QVERIFY(settings);
        Q_EMIT sidebar()->settingsRequested();
        QCOMPARE(tabs()->count(), count + 1);
        QCOMPARE(tabs()->tabText(tabs()->currentIndex()), app::MainWindow::tr("Settings"));
        snapshot(u"settings-general"_s);
        auto *list = settings->findChild<QListWidget *>();
        QVERIFY(list);
        list->setCurrentRow(1);
        QTest::qWait(50);
        snapshot(u"settings-appearance"_s);
        list->setCurrentRow(2);
        QTest::qWait(50);
        snapshot(u"settings-terminal"_s);
        list->setCurrentRow(6);
        QTest::qWait(50);
        snapshot(u"settings-data"_s);
        // Without the app lock, the key is said to be in the keyring.
        bool keyring = false;
        for (QLabel *label : settings->findChildren<QLabel *>()) {
            keyring = keyring || label->text() == app::SettingsTab::tr(
                                                      "Secrets are encrypted in the library with "
                                                      "a key kept in the system keyring.");
        }
        QVERIFY(keyring);

        // About lists the licences; each opens its text.
        list->setCurrentRow(8);
        QPushButton *licence = nullptr;
        int licences = 0;
        for (QPushButton *b : settings->findChildren<QPushButton *>()) {
            if (b->text() == app::SettingsTab::tr("Licence")) {
                licence = licence ? licence : b;
                ++licences;
            }
        }
        QCOMPARE(licences, 12);
        QString text;
        whenModal<QDialog>([&text](QDialog *modal) {
            auto *view = modal->findChild<QPlainTextEdit *>();
            if (!view) {
                return false;
            }
            text = view->toPlainText();
            modal->reject();
            return true;
        });
        licence->click();
        QVERIFY(text.contains(u"Apache License"_s));

        // The section shown last comes back with the next tab.
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
        QCOMPARE(tabs()->count(), count);
        Q_EMIT sidebar()->settingsRequested();
        QCOMPARE(currentTab()->findChild<QListWidget *>()->currentRow(), 8);
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
    }

    /// Cancel and Save stay at the bottom right of the editor and keep their own width, also in
    /// a wide window.
    void editorButtons()
    {
        const QSize size = m_window->size();
        m_window->resize(2300, 1000);
        QTest::qWait(50);
        Q_EMIT sidebar()->hostClicked(m_web2);
        Q_EMIT m_window->findChild<app::LaunchPage *>()->editRequested();
        QTest::qWait(50);
        QWidget *editor = currentTab();
        QPushButton *save = nullptr;
        QPushButton *cancel = nullptr;
        for (QPushButton *b : editor->findChildren<QPushButton *>()) {
            save = b->text() == app::HostEditor::tr("Save") ? b : save;
            cancel = b->text() == app::HostEditor::tr("Cancel") ? b : cancel;
        }
        QVERIFY(save && cancel);
        QVERIFY(save->width() < 200 && cancel->width() < 200);
        QVERIFY(save->mapTo(editor, QPoint(0, 0)).x() > cancel->mapTo(editor, QPoint(0, 0)).x());
        QVERIFY(save->mapTo(editor, save->rect().bottomRight()).x() > editor->width() - 60);
        QVERIFY(save->mapTo(editor, save->rect().bottomRight()).y() > editor->height() - 60);
        snapshot(u"host-editor-wide"_s);
        cancel->click();
        m_window->resize(size);
        QTest::qWait(50);
    }

    /// Edit turns the collection's page into its editor, opened once; a name is needed, Save shows
    /// the page again.
    void collectionEditor()
    {
        Q_EMIT sidebar()->editCollectionRequested(m_prod);
        auto *editor = qobject_cast<app::CollectionEditor *>(currentTab());
        QVERIFY(editor);
        const int count = tabs()->count();
        Q_EMIT sidebar()->editCollectionRequested(m_prod);
        QCOMPARE(tabs()->count(), count);
        snapshot(u"collection-editor"_s);
        QPushButton *save = nullptr;
        for (QPushButton *b : editor->findChildren<QPushButton *>()) {
            save = b->text() == app::HostEditor::tr("Save") ? b : save;
        }
        QVERIFY(save);
        auto *name = editor->findChild<QLineEdit *>();
        const QString old = name->text();
        QCOMPARE(old, u"Production"_s);
        name->clear();
        save->click();
        QCOMPARE(currentTab(), editor);
        name->setText(u"Production 2"_s);
        save->click();
        QCOMPARE(m_library->collection(m_prod)->name, u"Production 2"_s);
        auto *page = qobject_cast<app::LaunchPage *>(currentTab());
        QVERIFY(page && page->collectionId() == m_prod);
        core::Collection back = *m_library->collection(m_prod);
        back.name = old;
        QVERIFY(m_library->saveCollection(back));
    }

    /// In a tall window the rows of the editors keep their height, so that each button stays beside
    /// its label; the free space is below the sections.
    void editorRowsInATallWindow()
    {
        const QSize size = m_window->size();
        m_window->resize(1280, 2400);
        for (const bool host : {false, true}) {
            if (host) {
                Q_EMIT sidebar()->editHostRequested(m_web2);
            } else {
                Q_EMIT sidebar()->editCollectionRequested(m_prod);
            }
            QTest::qWait(50);
            QWidget *editor = currentTab();
            snapshot(host ? u"host-editor-tall"_s : u"collection-editor-tall"_s);
            QList<QPushButton *> fields{editor->findChild<app::ColourButton *>(),
                                        editor->findChild<app::IconButton *>()};
            for (QPushButton *b : editor->findChildren<QPushButton *>()) {
                if (b->text() == QCoreApplication::translate("app::ProtectionDialog", "Protect…")) {
                    fields.append(b);
                }
            }
            QCOMPARE(fields.size(), 3);
            for (const QPushButton *field : std::as_const(fields)) {
                QVERIFY(field);
                QCOMPARE(field->parentWidget()->height(), field->height());
            }
            Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
        }
        m_window->resize(size);
        QTest::qWait(50);
    }

    /// The editor of a collection goes with the collection.
    void collectionEditorOfADeletedOne()
    {
        const QString id = *m_library->saveCollection({.name = u"Short-lived"_s});
        const int count = tabs()->count();
        Q_EMIT sidebar()->editCollectionRequested(id);
        QCOMPARE(tabs()->count(), count + 1);
        QVERIFY(m_library->removeCollection(id));
        QCOMPARE(tabs()->count(), count);
    }

    /// Editors with unsaved changes ask before their tabs close, once for all of them; Cancel and
    /// untouched editors do not ask.
    void unsavedChanges()
    {
        const int count = tabs()->count();
        // Untouched: no question, or this would wait forever.
        Q_EMIT sidebar()->editHostRequested(m_web1);
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
        Q_EMIT sidebar()->editCollectionRequested(m_prod);
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
        QCOMPARE(tabs()->count(), count);

        // A changed host: No keeps the tab, Cancel in the editor closes it without asking.
        Q_EMIT sidebar()->editHostRequested(m_web1);
        auto *host = qobject_cast<app::HostEditor *>(currentTab());
        QVERIFY(host && !host->hasUnsavedChanges());
        host->findChild<QLineEdit *>()->setText(u"changed"_s);
        QVERIFY(host->hasUnsavedChanges());
        int asked = 0;
        answer(QMessageBox::Cancel, &asked);
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
        QCOMPARE(asked, 1);
        QCOMPARE(currentTab(), host);

        // With a changed collection beside it: one question for both.
        Q_EMIT sidebar()->editCollectionRequested(m_prod);
        auto *collection = qobject_cast<app::CollectionEditor *>(currentTab());
        QVERIFY(collection && !collection->hasUnsavedChanges());
        collection->findChild<QLineEdit *>()->setText(u"changed"_s);
        QVERIFY(collection->hasUnsavedChanges());
        for (QPushButton *b : collection->findChildren<QPushButton *>()) {
            if (b->text() == app::HostEditor::tr("Cancel")) {
                b->click();
                break;
            }
        }
        QCOMPARE(tabs()->count(), count + 1);
        Q_EMIT sidebar()->editCollectionRequested(m_prod);
        currentTab()->findChild<QLineEdit *>()->setText(u"changed"_s);
        answer(QMessageBox::Yes, &asked);
        chooseInTabMenu(tabs()->currentIndex(), u"Close all"_s);
        QCOMPARE(asked, 2);
        QCOMPARE(tabs()->count(), 0);
        QCOMPARE(m_library->host(m_web1)->name, u"web-01"_s);
        QCOMPARE(m_library->collection(m_prod)->name, u"Production"_s);
    }

    /// An identity with unsaved changes asks before the keychain's tab closes.
    void unsavedIdentity()
    {
        Q_EMIT sidebar()->keychainRequested();
        auto *keychain = qobject_cast<app::KeychainTab *>(currentTab());
        QVERIFY(keychain && !keychain->hasUnsavedChanges());
        for (QPushButton *b : keychain->findChildren<QPushButton *>()) {
            if (b->isVisibleTo(keychain) && b->text() == app::KeychainTab::tr("Edit")) {
                b->click();
                break;
            }
        }
        auto *editor = keychain->findChild<app::IdentityEditor *>();
        QVERIFY(editor);
        QVERIFY(!keychain->hasUnsavedChanges());
        editor->findChild<QLineEdit *>()->setText(u"changed"_s);
        QVERIFY(keychain->hasUnsavedChanges());
        int asked = 0;
        answer(QMessageBox::Cancel, &asked);
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
        QCOMPARE(asked, 1);
        QCOMPARE(currentTab(), keychain);
        const int count = tabs()->count();
        answer(QMessageBox::Yes, &asked);
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
        QCOMPARE(asked, 2);
        QCOMPARE(tabs()->count(), count - 1);
        QVERIFY(std::ranges::none_of(m_library->identities(),
                                     [](const core::Identity &i) { return i.name == u"changed"; }));
    }

    /// Choosing another record, the keys or a new identity asks about an identity with unsaved
    /// changes: No keeps it and its row, Yes goes on.
    void unsavedIdentityLeft()
    {
        Q_EMIT sidebar()->keychainRequested();
        auto *keychain = qobject_cast<app::KeychainTab *>(currentTab());
        QVERIFY(keychain);
        auto *list = keychain->findChild<QListWidget *>();
        QVERIFY(list && list->count() >= 2);
        list->setCurrentRow(0);
        const auto change = [keychain] {
            for (QPushButton *b : keychain->findChildren<QPushButton *>()) {
                if (b->isVisibleTo(keychain) && b->text() == app::KeychainTab::tr("Edit")) {
                    b->click();
                    break;
                }
            }
            app::IdentityEditor *editor = keychain->findChildren<app::IdentityEditor *>().last();
            editor->findChild<QLineEdit *>()->setText(u"changed"_s);
        };
        // Clicks like a person: the row is selected as well as current.
        const auto clickRow = [list](int row) {
            QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier,
                              list->visualItemRect(list->item(row)).center());
        };
        change();
        QVERIFY(keychain->hasUnsavedChanges());
        int asked = 0;
        answer(QMessageBox::Cancel, &asked);
        clickRow(1);
        QTRY_COMPARE(asked, 1);
        QTRY_COMPARE(list->currentRow(), 0);
        QVERIFY(list->item(0)->isSelected() && !list->item(1)->isSelected());
        QVERIFY(keychain->hasUnsavedChanges());

        // The keys: No leaves the choice at the identities.
        // Beside the list; the editor has a control of its own, for the sign-in method.
        auto *kinds = list->parentWidget()->findChild<ui::SegmentedControl *>();
        QVERIFY(kinds);
        const QList<QToolButton *> options = kinds->findChildren<QToolButton *>();
        const QVariant identities = kinds->value();
        answer(QMessageBox::Cancel, &asked);
        options.at(1)->click();
        QTRY_COMPARE(asked, 2);
        QCOMPARE(kinds->value(), identities);
        QVERIFY(keychain->hasUnsavedChanges());

        answer(QMessageBox::Yes, &asked);
        clickRow(1);
        QTRY_COMPARE(asked, 3);
        QTRY_VERIFY(!keychain->hasUnsavedChanges());
        QCOMPARE(list->currentRow(), 1);

        // Unchanged, nothing asks.
        clickRow(0);
        QCOMPARE(list->currentRow(), 0);
        change();
        answer(QMessageBox::Yes, &asked);
        options.at(1)->click();
        QTRY_COMPARE(asked, 4);
        QVERIFY(kinds->value() != identities);
        QVERIFY(!keychain->hasUnsavedChanges());
        options.at(0)->click();
        QCOMPARE(asked, 4);
        QVERIFY(std::ranges::none_of(m_library->identities(),
                                     [](const core::Identity &i) { return i.name == u"changed"; }));
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
    }

    /// Closing the window quits only after a yes while a tab has unsaved changes; without them,
    /// and once agreed, it does not ask.
    void unsavedOnQuit()
    {
        Q_EMIT sidebar()->editHostRequested(m_web1);
        currentTab()->findChild<QLineEdit *>()->setText(u"changed"_s);
        QSignalSpy quits(m_window.get(), &app::MainWindow::quitRequested);
        int asked = 0;
        answer(QMessageBox::Cancel, &asked);
        QVERIFY(!m_window->close());
        QCOMPARE(asked, 1);
        QCOMPARE(quits.count(), 0);
        QVERIFY(m_window->isVisible());
        // The tray's way: hidden, the window comes back for the question.
        m_window->hide();
        answer(QMessageBox::Cancel, &asked);
        QVERIFY(!m_window->confirmQuit());
        QCOMPARE(asked, 2);
        QVERIFY(m_window->isVisible());
        answer(QMessageBox::Yes, &asked);
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
        QCOMPARE(asked, 3);
    }

    /// The buttons of the keychain's pages keep their own width in a wide window.
    void keychainButtons()
    {
        const QSize size = m_window->size();
        m_window->resize(2300, 1000);
        Q_EMIT sidebar()->keychainRequested();
        QTest::qWait(100);
        snapshot(u"keychain-wide"_s);
        int checked = 0;
        for (QPushButton *b : currentTab()->findChildren<QPushButton *>()) {
            if (b->isVisible() && (b->text() == app::KeychainTab::tr("Edit") ||
                                   b->text() == app::KeychainTab::tr("Rename"))) {
                QVERIFY2(b->width() < 250, qPrintable(QString::number(b->width())));
                ++checked;
                if (b->text() == app::KeychainTab::tr("Edit")) {
                    b->click();
                    break;
                }
            }
        }
        QVERIFY(checked > 0);
        QTest::qWait(50);
        snapshot(u"keychain-wide-editor"_s);
        for (QPushButton *b : currentTab()->findChildren<QPushButton *>()) {
            if (b->isVisible() && b->text() == app::IdentityEditor::tr("Save")) {
                QVERIFY2(b->width() < 250, qPrintable(QString::number(b->width())));
            }
        }
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
        m_window->resize(size);
        QTest::qWait(50);
    }

    /// The keep-alive of a new host is off; turned on in the editor, it starts from 60 seconds.
    void keepAliveSetting()
    {
        core::Host host;
        host.name = u"keep-alive"_s;
        host.address = u"192.0.2.1"_s;
        QCOMPARE(host.keepAlive, 0);
        const QString id = *m_library->saveHost(host);
        const auto edit = [&](bool on) {
            app::HostEditor editor(m_library.get(), m_protector.get(), *m_library->host(id));
            auto *toggle = [&]() -> QCheckBox * {
                for (QCheckBox *box : editor.findChildren<QCheckBox *>()) {
                    if (box->text() == app::HostEditor::tr("Send after")) {
                        return box;
                    }
                }
                return nullptr;
            }();
            QVERIFY(toggle && toggle->isChecked() != on);
            toggle->setChecked(on);
            for (QPushButton *b : editor.findChildren<QPushButton *>()) {
                if (b->text() == app::HostEditor::tr("Save")) {
                    b->click();
                }
            }
        };
        edit(true);
        QCOMPARE(m_library->host(id)->keepAlive, 60);
        edit(false);
        QCOMPARE(m_library->host(id)->keepAlive, 0);
        QVERIFY(m_library->removeHost(id));
    }

    /// The menu of a tab closes it, the others, or all.
    void tabMenu()
    {
        // Each opens its own tab.
        const auto openTabs = [this] {
            Q_EMIT sidebar()->newHostRequested(QString());
            Q_EMIT sidebar()->editCollectionRequested(m_prod);
            Q_EMIT sidebar()->settingsRequested();
        };
        openTabs();
        const int count = tabs()->count();
        QVERIFY(count >= 3);
        // Close: a tab in the background goes, the current one stays.
        QWidget *current = currentTab();
        chooseInTabMenu(count - 2, u"Close"_s);
        QCOMPARE(tabs()->count(), count - 1);
        QCOMPARE(currentTab(), current);
        // Close others: from a tab that is not the current one.
        const QString kept = tabs()->tabText(count - 3);
        chooseInTabMenu(count - 3, u"Close others"_s);
        QCOMPARE(tabs()->count(), 1);
        QCOMPARE(tabs()->tabText(0), kept);
        QVERIFY(qobject_cast<app::HostEditor *>(currentTab()));
        openTabs();
        chooseInTabMenu(0, u"Close all"_s);
        QCOMPARE(tabs()->count(), 0);
    }

private:
    /// Answers the next question with a button and counts it.
    void answer(QMessageBox::StandardButton choice, int *asked)
    {
        whenModal<QMessageBox>([choice, asked](QMessageBox *box) {
            ++*asked;
            box->button(choice)->click();
            return true;
        });
    }

    /// Opens the menu of a tab and chooses an action by its English text.
    void chooseInTabMenu(int index, const QString &action)
    {
        QTimer::singleShot(100, this, [this, action] {
            auto *menu = m_window->findChild<QMenu *>(u"tabMenu"_s);
            QVERIFY(menu);
            snapshot(u"tab-menu"_s, menu);
            QAction *chosen = nullptr;
            for (QAction *entry : menu->actions()) {
                if (entry->text() ==
                    QCoreApplication::translate("app::MainWindow", action.toLatin1().constData())) {
                    chosen = entry;
                }
            }
            QVERIFY(chosen);
            menu->close();
            chosen->trigger();
        });
        Q_EMIT tabs()->customContextMenuRequested(tabs()->tabRect(index).center());
    }
};

int runTabsTests(int argc, char **argv)
{
    TestTabs tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "tst_mainwindow_tabs.moc"
