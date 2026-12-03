#include "MainWindowTest.h"
#include "app/CollectionEditor.h"
#include "app/ExchangeDialogs.h"
#include "app/HostEditor.h"
#include "app/KnownHostsDialog.h"
#include "app/LockScreen.h"
#include "app/Pages.h"
#include "app/Pane.h"
#include "app/Prompts.h"
#include "app/SettingsTab.h"
#include "app/UnlockPage.h"
#include "core/Exchange.h"
#include "core/Protection.h"
#include "ui/Widgets.h"

#include <QFileDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QTest>
#include <QTreeView>

using namespace Qt::StringLiterals;

/// Known host keys, the app lock, a protected collection with the export dialog, then the window in
/// the dark theme.
class TestSecurity : public MainWindowTest
{
    Q_OBJECT

private Q_SLOTS:
    /// The list of trusted host keys: found by the search, and removed after asking.
    void knownHosts()
    {
        core::HostKey key;
        key.address = u"backup.example.test"_s;
        key.port = 2200;
        key.type = u"ssh-ed25519"_s;
        key.key = u"AAAAC3NzaC1lZDI1NTE5AAAAIOMqqnkVzrm0SdG6UOoqKLsabgH5C9okWi0dh2l9GKJl"_s;
        QVERIFY(m_library->trustHostKey(key, QString(), false));

        Q_EMIT sidebar()->settingsRequested();
        auto *settings = qobject_cast<app::SettingsTab *>(currentTab());
        QVERIFY(settings);
        auto *open = settings->findChild<QPushButton *>(u"knownHosts"_s);
        QVERIFY(open);
        QVERIFY(open->text().contains(QString::number(m_library->hostKeys().size())));
        settings->findChild<QListWidget *>()->setCurrentRow(5);
        for (QScrollArea *area : settings->findChildren<QScrollArea *>()) {
            if (area->isAncestorOf(open)) {
                area->ensureWidgetVisible(open);
            }
        }
        snapshot(u"settings-host-keys"_s);
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());

        app::KnownHostsDialog dialog(m_library.get(), m_window.get());
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        const auto rows = [&dialog] {
            QList<QWidget *> visible;
            for (QWidget *row : dialog.findChildren<QWidget *>(u"hostKeyRow"_s)) {
                if (row->isVisible()) {
                    visible.append(row);
                }
            }
            return visible;
        };
        QTRY_COMPARE(rows().size(), static_cast<int>(m_library->hostKeys().size()));
        snapshot(u"known-hosts"_s, &dialog);
        dialog.findChild<QLineEdit *>()->setText(u"BACKUP.example"_s);
        QTRY_COMPARE(rows().size(), 1);

        QTimer::singleShot(200, this, [] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                box->button(QMessageBox::Yes)->click();
            }
        });
        QPushButton *remove = nullptr;
        for (QPushButton *b : rows().constFirst()->findChildren<QPushButton *>()) {
            remove = b;
        }
        QVERIFY(remove);
        remove->click();
        QVERIFY(m_library->hostKeysFor(u"backup.example.test"_s, 2200).isEmpty());
        QTRY_COMPARE(rows().size(), 0);
    }

    /// A host changed elsewhere while its editor is open keeps those changes: saving replaces only
    /// what was changed in the editor.
    void editorKeepsOtherChanges()
    {
        core::Host host;
        host.collectionId = m_prod;
        host.name = u"edited"_s;
        host.address = u"192.0.2.2"_s;
        const QString id = *m_library->saveHost(host);
        app::HostEditor editor(m_library.get(), m_protector.get(), *m_library->host(id));
        QVERIFY(m_library->setFavorite(id, true));
        QVERIFY(m_library->moveHost(id, QString(), QString()));
        m_library->touchHost(id);
        for (QLineEdit *field : editor.findChildren<QLineEdit *>()) {
            if (field->placeholderText() == app::HostEditor::tr("Address or name")) {
                field->setText(u"192.0.2.3"_s);
            }
        }
        QVERIFY(clickSave(&editor));
        const core::Host saved = *m_library->host(id);
        QCOMPARE(saved.address, u"192.0.2.3"_s);
        QVERIFY(saved.favorite);
        QVERIFY(saved.collectionId.isEmpty());
        QVERIFY(saved.lastConnected > 0);

        // Deleted meanwhile, it stays deleted.
        QVERIFY(m_library->removeHost(id));
        QVERIFY(clickSave(&editor));
        QVERIFY(!m_library->host(id));
    }

    /// The editor of a host closes when the host is locked or deleted.
    void editorCloses()
    {
        core::Host host;
        host.name = u"closing"_s;
        host.address = u"192.0.2.2"_s;
        const QString id = *m_library->saveHost(host);
        const auto edit = [this, &id] {
            Q_EMIT sidebar()->hostClicked(id);
            Q_EMIT m_window->findChild<app::LaunchPage *>()->editRequested();
            return qobject_cast<app::HostEditor *>(currentTab()) != nullptr;
        };
        auto [protection, key] = *core::protection::create(
            id, u"closing-pass"_s, {.iterations = 1, .memoryKiB = 64, .lanes = 1});
        QVERIFY(m_library->protect(protection, key));
        QVERIFY(edit());
        m_library->lockItem(id);
        QVERIFY(!qobject_cast<app::HostEditor *>(currentTab()));
        QVERIFY(m_library->unlockItem(id, key));
        QTRY_VERIFY(m_window->findChildren<app::HostEditor *>().isEmpty());
        QVERIFY(edit());
        QVERIFY(m_library->removeHost(id));
        QVERIFY(!qobject_cast<app::HostEditor *>(currentTab()));
        QTRY_VERIFY(m_window->findChildren<app::HostEditor *>().isEmpty());
    }

    /// A trusted server key that cannot be saved does not stop the connection, and the person is
    /// told.
    void hostKeyNotSaved()
    {
        core::Prompt prompt;
        prompt.kind = core::Prompt::Kind::NewHostKey;
        prompt.message = u"A new key"_s;
        prompt.hostKey = {
            .address = u"192.0.2.9"_s, .port = 22, .type = u"ssh-ed25519"_s, .key = u"AAAA"_s};
        std::optional<QString> answer;
        app::askInDialog(prompt, m_library.get(), u"no such host"_s, m_window.get(),
                         [&answer](const std::optional<QString> &reply) { answer = reply; });
        auto *question = m_window->findChild<QMessageBox *>();
        QVERIFY(question);
        question->defaultButton()->click();
        QCOMPARE(answer, u"yes"_s);
        QVERIFY(m_library->hostKeysFor(u"192.0.2.9"_s, 22).isEmpty());
        QMessageBox *warning = nullptr;
        for (QMessageBox *box : m_window->findChildren<QMessageBox *>()) {
            warning = box->icon() == QMessageBox::Warning ? box : warning;
        }
        QVERIFY(warning);
        QCOMPARE(warning->text(),
                 app::Pane::tr("The server's key was not saved. Termnix will ask about it again at "
                               "the next connection."));
        QVERIFY(!warning->informativeText().isEmpty());
        warning->button(QMessageBox::Ok)->click();
        QTRY_VERIFY(m_window->findChildren<QMessageBox *>().isEmpty());
    }

    /// The app lock stays off while the system keyring may still hold the library's key.
    void appLockNeedsTheKeyring()
    {
        m_locker->setKeyInKeyring(true);
        std::optional<core::Result<void>> outcome;
        m_locker->enable(u"correct horse"_s,
                         [&outcome](const core::Result<void> &done) { outcome = done; });
        QTRY_VERIFY_WITH_TIMEOUT(outcome.has_value(), 20000);
        QVERIFY(!outcome->has_value());
        QVERIFY(!outcome->error().message.isEmpty());
        QVERIFY(!m_locker->isEnabled());
        m_locker->lockNow(app::Locker::Reason::Hand);
        QVERIFY(!m_library->isLocked());
        m_locker->setKeyInKeyring(false);
    }

    /// The app lock: turned on, the window shows the lock screen and its shortcuts stop; a wrong
    /// password is refused and the right one brings the window back.
    void appLock()
    {
        QVERIFY(!m_locker->isEnabled());
        bool enabled = false;
        m_locker->enable(u"correct horse"_s, [&enabled](const core::Result<void> &done) {
            QVERIFY2(done.has_value(), qPrintable(done ? QString() : done.error().detail));
            enabled = true;
        });
        QTRY_VERIFY_WITH_TIMEOUT(enabled, 20000);
        QVERIFY(m_locker->isEnabled());

        Q_EMIT sidebar()->editCollectionRequested(m_prod);
        QVERIFY(qobject_cast<app::CollectionEditor *>(currentTab()));
        Q_EMIT sidebar()->settingsRequested();
        auto *settings = qobject_cast<app::SettingsTab *>(currentTab());
        QVERIFY(settings);
        settings->findChild<QListWidget *>()->setCurrentRow(5);
        QTest::qWait(50);
        snapshot(u"settings-security"_s);

        // Locked by hand with unsaved changes of a collection, Termnix asks: No keeps it open.
        tabs()->setCurrentIndex(tabs()->count() - 2);
        auto *editor = qobject_cast<app::CollectionEditor *>(currentTab());
        QVERIFY(editor);
        editor->findChild<QLineEdit *>()->setText(u"changed"_s);
        int asked = 0;
        const auto answer = [this, &asked](QMessageBox::StandardButton choice) {
            whenModal<QMessageBox>([choice, &asked](QMessageBox *box) {
                ++asked;
                box->button(choice)->click();
                return true;
            });
        };
        answer(QMessageBox::Cancel);
        Q_EMIT sidebar()->lockRequested();
        QCOMPARE(asked, 1);
        QVERIFY(!m_library->isLocked());

        // A lock by itself asks nobody and keeps the changes behind the lock screen.
        const int allTabs = tabs()->count();
        m_locker->lockNow(app::Locker::Reason::Idle);
        QVERIFY(m_library->isLocked());
        QCOMPARE(asked, 1);
        QCOMPARE(tabs()->count(), allTabs);
        QVERIFY(!editor->isVisible());
        unlock();
        QCOMPARE(currentTab(), editor);
        QVERIFY(editor->hasUnsavedChanges());

        const int tabCount = allTabs - 1;
        answer(QMessageBox::Yes);
        Q_EMIT sidebar()->lockRequested();
        QCOMPARE(asked, 2);
        QVERIFY(m_library->isLocked());
        QVERIFY(!settings->isVisible());
        auto *screen = m_window->findChild<app::LockScreen *>();
        QVERIFY(screen && screen->isVisible());
        // The collection's editor closes with the lock; the other tabs wait behind it.
        QCOMPARE(tabs()->count(), tabCount);
        snapshot(u"locked"_s);

        // The window's shortcuts do nothing while locked.
        QTest::keyClick(m_window.get(), Qt::Key_N, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(tabs()->count(), tabCount);

        QLineEdit *password = nullptr;
        for (QLineEdit *field : screen->findChildren<QLineEdit *>()) {
            if (field->placeholderText() == app::LockScreen::tr("Master password")) {
                password = field;
            }
        }
        QVERIFY(password);
        password->setText(u"wrong horse"_s);
        QTest::keyClick(password, Qt::Key_Return);
        QTest::qWait(50);
        QTRY_VERIFY_WITH_TIMEOUT(password->isEnabled(), 20000);
        QVERIFY(m_library->isLocked());
        snapshot(u"locked-wrong"_s);
        password->setText(u"correct horse"_s);
        QTest::keyClick(password, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(!m_library->isLocked(), 20000);
        QVERIFY(!screen->isVisible());

        // The library opens with the key the lock keeps; the lock goes off for the next tests.
        m_library->setLockData(QByteArray()).value();
        Q_EMIT m_locker->changed();
    }

    /// A protected collection: locked, its hosts leave the sidebar and its page asks for the
    /// password; the password brings them back.
    void protectedCollection()
    {
        bool protectedDone = false;
        m_protector->protect(
            m_prod, u"prod-only-pass"_s, [&protectedDone](const core::Result<void> &done) {
                QVERIFY2(done.has_value(), qPrintable(done ? QString() : done.error().detail));
                protectedDone = true;
            });
        QTRY_VERIFY_WITH_TIMEOUT(protectedDone, 20000);
        QCOMPARE(m_library->host(m_web1)->protection, m_prod);
        m_library->lockItem(m_prod);
        QVERIFY(!m_library->host(m_web1).has_value());
        auto *tree = sidebar()->findChild<QTreeView *>();
        QVERIFY(tree->model()
                    ->match(tree->model()->index(0, 0), Qt::DisplayRole, u"web-01"_s, -1,
                            Qt::MatchExactly | Qt::MatchRecursive)
                    .isEmpty());

        exportWithLockedCollection();
        connectAllUnlocks();

        Q_EMIT sidebar()->collectionClicked(m_prod);
        auto *unlock = currentTab()->findChild<app::UnlockPage *>();
        QVERIFY(unlock && unlock->isVisible());
        snapshot(u"collection-locked"_s);
        QLineEdit *password = nullptr;
        for (QLineEdit *field : unlock->findChildren<QLineEdit *>()) {
            if (field->placeholderText() == app::UnlockPage::tr("Password")) {
                password = field;
            }
        }
        QVERIFY(password);
        password->setText(u"prod-only-pass"_s);
        QTest::keyClick(password, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(m_library->host(m_web1).has_value(), 20000);
        QVERIFY(!unlock->isVisible());
        snapshot(u"collection-unlocked"_s);

        // The protection goes, so that the sessions below find the hosts as before.
        QVERIFY(m_library->unprotect(m_prod));
        QVERIFY(m_library->protections().isEmpty());
    }

    /// The same window in the dark theme.
    void darkTheme()
    {
        m_theme->setTheme(ui::PaletteId::GitHub, true);
        QTest::qWait(100);
        Q_EMIT sidebar()->hostClicked(m_web2);
        snapshot(u"dark"_s);
        m_theme->setTheme(ui::PaletteId::GitHub, false);
    }

private:
    /// The export dialog names the locked collection, unlocks it for the export, writes an
    /// encrypted file, and locks the collection again when it closes.
    void exportWithLockedCollection()
    {
        app::ExportDialog dialog(m_library.get(), m_protector.get(), m_window.get());
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        const auto button = [&dialog](const QString &text) -> QPushButton * {
            for (QPushButton *b : dialog.findChildren<QPushButton *>()) {
                if (b->text() == text && b->isVisible()) {
                    return b;
                }
            }
            return nullptr;
        };
        QPushButton *unlock = button(app::ExportDialog::tr("Unlock…"));
        QVERIFY(unlock);
        snapshot(u"export-locked"_s, &dialog);
        whenModal<QDialog>([](QDialog *modal) {
            auto *page = modal->findChild<app::UnlockPage *>();
            if (!page) {
                return false;
            }
            for (QLineEdit *field : page->findChildren<QLineEdit *>()) {
                if (field->placeholderText() == app::UnlockPage::tr("Password")) {
                    field->setText(u"prod-only-pass"_s);
                    QTest::keyClick(field, Qt::Key_Return);
                }
            }
            return true;
        });
        unlock->click();
        QVERIFY(m_library->isUnlocked(m_prod));
        QTest::qWait(50);
        QVERIFY(!button(app::ExportDialog::tr("Unlock…")));

        for (QLineEdit *field : dialog.findChildren<QLineEdit *>()) {
            if (field->echoMode() == QLineEdit::Password) {
                field->setText(u"export-pass"_s);
            }
        }
        snapshot(u"export-dialog"_s, &dialog);
        // The file goes into the test's folder, never the suggested one in the real home.
        const QString path = m_dir.filePath(u"all.termnix"_s);
        // The suggested name is taken; the message after the export comes after the key
        // derivation.
        whenModal<QFileDialog>([this, path](QFileDialog *files) {
            auto *name = files->findChild<QLineEdit *>(u"fileNameEdit"_s);
            if (!name) {
                return false;
            }
            name->setText(path);
            whenModal<QMessageBox>([](QMessageBox *box) {
                box->accept();
                return true;
            });
            static_cast<QDialog *>(files)->accept();
            return true;
        });
        button(app::ExportDialog::tr("Export…"))->click();
        QTRY_VERIFY_WITH_TIMEOUT(dialog.result() == QDialog::Accepted, 20000);
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const core::Result<core::ExportData> read =
            core::readExport(file.readAll(), u"export-pass"_s);
        QVERIFY2(read.has_value(), qPrintable(read ? QString() : read.error().detail));
        QVERIFY(std::ranges::any_of(read->hosts,
                                    [](const core::Host &h) { return h.name == u"web-01"; }));
        // Unlocked only for the export: locked again.
        QVERIFY(!m_library->isUnlocked(m_prod));
    }

    /// "Connect to all" asks to unlock a locked collection inside; skipped, its hosts stay out,
    /// unlocked, they connect too.
    void connectAllUnlocks()
    {
        const QString work = m_library->collection(m_prod)->parentId;
        QCOMPARE(m_library->lockedItemsIn(work), QStringList{m_prod});
        // Separate tabs, whatever the tests before chose.
        const bool split = m_settings->connectAllSplit();
        m_settings->setConnectAllSplit(false);
        const int before = tabs()->count();
        bool asked = false;
        whenModal<QDialog>([&asked](QDialog *modal) {
            if (!modal->findChild<app::UnlockPage *>()) {
                return false;
            }
            asked = true;
            for (QPushButton *b : modal->findChildren<QPushButton *>()) {
                if (b->text() == app::MainWindow::tr("Skip")) {
                    b->click();
                }
            }
            return true;
        });
        Q_EMIT sidebar()->connectAllRequested(work);
        QVERIFY(asked);
        QCOMPARE(tabs()->count(), before);

        whenModal<QDialog>([](QDialog *modal) {
            auto *page = modal->findChild<app::UnlockPage *>();
            if (!page) {
                return false;
            }
            for (QLineEdit *field : page->findChildren<QLineEdit *>()) {
                if (field->placeholderText() == app::UnlockPage::tr("Password")) {
                    field->setText(u"prod-only-pass"_s);
                    QTest::keyClick(field, Qt::Key_Return);
                }
            }
            return true;
        });
        Q_EMIT sidebar()->connectAllRequested(work);
        QVERIFY(m_library->isUnlocked(m_prod));
        // web-01, web-02 and db-primary, each in its own tab.
        QCOMPARE(tabs()->count(), before + 3);
        while (tabs()->count() > before) {
            Q_EMIT tabs()->tabCloseRequested(tabs()->count() - 1);
        }
        m_library->lockItem(m_prod);
        m_settings->setConnectAllSplit(split);
    }

    /// Types the master password on the lock screen and waits until Termnix is unlocked.
    void unlock()
    {
        auto *screen = m_window->findChild<app::LockScreen *>();
        for (QLineEdit *field : screen->findChildren<QLineEdit *>()) {
            if (field->placeholderText() == app::LockScreen::tr("Master password")) {
                field->setText(u"correct horse"_s);
                QTest::keyClick(field, Qt::Key_Return);
            }
        }
        QTRY_VERIFY_WITH_TIMEOUT(!m_library->isLocked(), 20000);
    }

private:
    /// Clicks Save in an editor; returns whether there was the button.
    static bool clickSave(QWidget *editor)
    {
        for (QPushButton *b : editor->findChildren<QPushButton *>()) {
            if (b->text() == app::HostEditor::tr("Save")) {
                b->click();
                return true;
            }
        }
        return false;
    }
};

int runSecurityTests(int argc, char **argv)
{
    TestSecurity tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "tst_mainwindow_security.moc"
