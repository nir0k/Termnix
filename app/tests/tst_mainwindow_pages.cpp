#include "MainWindowTest.h"
#include "app/ForwardDialog.h"
#include "app/HostEditor.h"
#include "app/IdentityEditor.h"
#include "app/KeyDialogs.h"
#include "app/KeyImportDialog.h"
#include "app/KeychainTab.h"
#include "app/Pages.h"
#include "app/QuickConnect.h"
#include "app/TerminalTab.h"
#include "ui/Icons.h"
#include "ui/Widgets.h"

#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QSplitter>
#include <QTest>
#include <QToolButton>
#include <QTreeView>

#include <libssh/libssh.h>

using namespace Qt::StringLiterals;

/// Pages, tabs, the host editor, dialogs, the keychain, the sidebar and the settings window.
class TestPages : public MainWindowTest
{
    Q_OBJECT

private Q_SLOTS:
    /// Opens the window on an empty library, for this class and those after it.
    void initTestCase() { setUpWindow(); }

    /// An empty library greets the person.
    void emptyLibrary()
    {
        QCOMPARE(tabs()->count(), 0);
        snapshot(u"start-empty"_s);
    }

    /// Clicking hosts shows their pages in one reused tab; a collection's page reuses it too.
    void pagesReuseOneTab()
    {
        fill();
        Q_EMIT sidebar()->hostClicked(m_web1);
        QCOMPARE(tabs()->count(), 1);
        QVERIFY(tabs()->isPreview(0));
        Q_EMIT sidebar()->hostClicked(m_web2);
        QCOMPARE(tabs()->count(), 1);
        QCOMPARE(tabs()->tabText(0), u"web-02"_s);
        snapshot(u"host-page"_s);
        Q_EMIT sidebar()->collectionClicked(m_prod);
        QCOMPARE(tabs()->count(), 1);
        QCOMPARE(tabs()->tabText(0), u"Production"_s);
        snapshot(u"collection-page"_s);
    }

    /// The first click of a double click opens the host's page; the session then takes its tab.
    void doubleClickTakesThePage()
    {
        Q_EMIT sidebar()->hostClicked(m_serial);
        QCOMPARE(tabs()->count(), 1);
        Q_EMIT sidebar()->hostDoubleClicked(m_serial);
        QCOMPARE(tabs()->count(), 1);
        QVERIFY(qobject_cast<app::TerminalTab *>(currentTab()));
        QVERIFY(!tabs()->isPreview(0));
        Q_EMIT tabs()->tabCloseRequested(0);
        QCOMPARE(tabs()->count(), 0);
    }

    /// Edit turns the page tab into the editor; Cancel closes it.
    void editor()
    {
        Q_EMIT sidebar()->hostClicked(m_web2);
        auto *page = m_window->findChild<app::LaunchPage *>();
        QVERIFY(page);
        Q_EMIT page->editRequested();
        QCOMPARE(tabs()->count(), 1);
        QVERIFY(!tabs()->isPreview(0));
        QTest::qWait(50);
        snapshot(u"host-editor"_s);
        Q_EMIT sidebar()->hostClicked(m_serial);
        QCOMPARE(tabs()->count(), 2);
    }

    /// The quick connect palette.
    void palette()
    {
        for (auto *button : m_window->findChildren<QToolButton *>()) {
            if (button->toolTip().contains(u"Ctrl+Shift+P")) {
                button->click();
            }
        }
        auto *palette = m_window->findChild<app::QuickConnect *>();
        QVERIFY(palette);
        QTest::keyClicks(QApplication::focusWidget(), u"root@10.0.0.5"_s);
        snapshot(u"quick-connect"_s, palette);
        palette->close();
    }

    /// A private key on the clipboard is filled in; an encrypted one asks for its passphrase.
    void keyImport()
    {
        ssh_key generated = nullptr;
        QCOMPARE(ssh_pki_generate_key(SSH_KEYTYPE_ED25519, nullptr, &generated), SSH_OK);
        char *text = nullptr;
        QCOMPARE(ssh_pki_export_privkey_base64_format(generated, "secret words", nullptr, nullptr,
                                                      &text, SSH_FILE_FORMAT_OPENSSH),
                 SSH_OK);
        QApplication::clipboard()->setText(QString::fromUtf8(text));
        ssh_string_free_char(text);
        ssh_key_free(generated);

        app::KeyImportDialog dialog(m_library.get(), m_window.get());
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto *field = dialog.findChild<QPlainTextEdit *>();
        QVERIFY(field && field->toPlainText().startsWith(u"-----BEGIN OPENSSH PRIVATE KEY"));
        const QList<QLineEdit *> lines = dialog.findChildren<QLineEdit *>();
        QCOMPARE(lines.size(), 2);
        QLineEdit *name = lines.at(0);
        QLineEdit *passphrase = lines.at(1);
        QVERIFY(passphrase->isVisible());
        name->setText(u"work laptop"_s);
        passphrase->setText(u"wrong"_s);
        snapshot(u"key-import"_s, &dialog);
        auto *buttons = dialog.findChild<QDialogButtonBox *>();
        buttons->button(QDialogButtonBox::Save)->click();
        QVERIFY(dialog.isVisible());
        passphrase->setText(u"secret words"_s);
        buttons->button(QDialogButtonBox::Save)->click();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QCOMPARE(dialog.key().name, u"work laptop"_s);
        QVERIFY(std::ranges::any_of(m_library->keys(),
                                    [&](const core::Key &k) { return k.id == dialog.key().id; }));
        QCOMPARE(m_library->passphrase(dialog.key().id), u"secret words"_s);
        QApplication::clipboard()->clear();
    }

    /// The keychain opens once as a tab; an identity is created in place, a key is generated,
    /// and their pages list the hosts that use them.
    void keychain()
    {
        Q_EMIT sidebar()->keychainRequested();
        auto *keychain = qobject_cast<app::KeychainTab *>(currentTab());
        QVERIFY(keychain);
        const int count = tabs()->count();
        Q_EMIT sidebar()->keychainRequested();
        QCOMPARE(tabs()->count(), count);
        QVERIFY(keychainButtonActive());
        snapshot(u"keychain-empty"_s);

        // The empty state offers a new identity.
        auto *empty = keychain->findChild<ui::EmptyState *>();
        QVERIFY(empty);
        Q_EMIT empty->actionTriggered();
        auto *editor = keychain->findChild<app::IdentityEditor *>();
        QVERIFY(editor);
        const QList<QLineEdit *> fields = editor->findChildren<QLineEdit *>();
        QCOMPARE(fields.size(), 3);
        fields.at(0)->setText(u"deploy at work"_s);
        fields.at(1)->setText(u"deploy"_s);
        QTest::keyClicks(fields.at(2), u"s3cret"_s);
        snapshot(u"identity-editor"_s);
        for (QPushButton *button : editor->findChildren<QPushButton *>()) {
            if (button->property("role") == u"primary"_s) {
                button->click();
            }
        }
        QCOMPARE(m_library->identities().size(), 1);
        const QString identity = m_library->identities().at(0).id;
        QCOMPARE(m_library->password(u"identity"_s, identity), u"s3cret"_s);
        // A host of its own, so that the sessions on the stand keep their credentials.
        core::Host deploy;
        deploy.name = u"deploy-box"_s;
        deploy.icon = u"Rocket"_s;
        deploy.address = u"deploy.example"_s;
        deploy.identityId = identity;
        const QString deployId = *m_library->saveHost(deploy);
        QTest::qWait(50);
        snapshot(u"keychain-identity"_s);

        app::KeyGenDialog dialog(m_library.get(), m_window.get());
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        snapshot(u"key-generate"_s, &dialog);
        for (QPushButton *button : dialog.findChildren<QPushButton *>()) {
            if (button->property("role") == u"primary"_s) {
                button->click();
            }
        }
        QTRY_COMPARE_WITH_TIMEOUT(dialog.result(), int(QDialog::Accepted), 10000);
        QCOMPARE(dialog.key().name, u"id_ed25519"_s);
        core::Identity withKey = *m_library->identity(identity);
        withKey.credentials.method = core::AuthMethod::Key;
        withKey.credentials.keyId = dialog.key().id;
        QVERIFY(m_library->saveIdentity(withKey));
        QCOMPARE(m_library->hostsUsingKey(dialog.key().id).size(), 1);
        keychain->showRecord(app::KeychainTab::Kind::Keys, dialog.key().id);
        QTest::qWait(50);
        snapshot(u"keychain-key"_s);

        // A click on a host of the page shows the host.
        Q_EMIT keychain->hostRequested(deployId);
        QCOMPARE(tabs()->tabText(tabs()->currentIndex()), u"deploy-box"_s);
        QVERIFY(!keychainButtonActive());
    }

    /// The host editor moves its own credentials into a new identity and uses it.
    void saveAsIdentity()
    {
        Q_EMIT sidebar()->newHostRequested(QString());
        auto *editor = qobject_cast<app::HostEditor *>(currentTab());
        QVERIFY(editor);
        const QList<QLineEdit *> fields = editor->findChildren<QLineEdit *>();
        QLineEdit *address = nullptr;
        QLineEdit *password = nullptr;
        for (QLineEdit *field : fields) {
            if (field->echoMode() == QLineEdit::Password) {
                password = field;
            } else if (field->placeholderText() == app::HostEditor::tr("Address or name")) {
                address = field;
            }
        }
        QVERIFY(address && password);
        // The username is the field just before the password.
        QLineEdit *user = fields.at(fields.indexOf(password) - 1);
        address->setText(u"backup.example"_s);
        user->setText(u"backup"_s);
        QTest::keyClicks(password, u"b4ckup"_s);
        // The name dialog keeps the suggested name and is accepted.
        QString suggested;
        QTimer::singleShot(100, this, [&suggested] {
            if (auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
                suggested = dialog->textValue();
                dialog->accept();
            }
        });
        const qsizetype before = m_library->identities().size();
        for (QPushButton *button : editor->findChildren<QPushButton *>()) {
            if (button->text() == app::HostEditor::tr("Save as a new identity…")) {
                button->click();
            }
        }
        QCOMPARE(suggested, u"backup@backup.example"_s);
        QCOMPARE(m_library->identities().size(), before + 1);
        const auto identity =
            std::ranges::find(m_library->identities(), suggested, &core::Identity::name);
        QVERIFY(identity != m_library->identities().end());
        QCOMPARE(identity->credentials.user, u"backup"_s);
        QCOMPARE(m_library->password(u"identity"_s, identity->id), u"b4ckup"_s);
        QVERIFY(password->text().isEmpty());
        snapshot(u"host-editor-identity"_s);
        // The host itself was not saved: closing asks.
        whenModal<QMessageBox>([](QMessageBox *box) {
            box->button(QMessageBox::Yes)->click();
            return true;
        });
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
    }

    /// The host editor saves the jump host and the Advanced section; a host is no jump host of
    /// its own.
    void editorJumpHostAndAdvanced()
    {
        Q_EMIT sidebar()->hostClicked(m_web2);
        auto *page = m_window->findChild<app::LaunchPage *>();
        QVERIFY(page);
        Q_EMIT page->editRequested();
        auto *editor = qobject_cast<app::HostEditor *>(currentTab());
        QVERIFY(editor);
        QComboBox *jump = nullptr;
        QComboBox *encoding = nullptr;
        for (QComboBox *combo : editor->findChildren<QComboBox *>()) {
            if (combo->findData(m_web1) >= 0) {
                jump = combo;
            } else if (combo->findData(u"KOI8-R"_s) >= 0) {
                encoding = combo;
            }
        }
        QVERIFY(jump && encoding);
        QCOMPARE(jump->findData(m_web2), -1);
        jump->setCurrentIndex(jump->findData(m_web1));
        encoding->setCurrentIndex(encoding->findData(u"KOI8-R"_s));
        for (QLineEdit *field : editor->findChildren<QLineEdit *>()) {
            if (field->placeholderText() ==
                app::HostEditor::tr("Typed into the shell once it opens")) {
                field->setText(u"uptime"_s);
            }
        }
        for (QToolButton *button : editor->findChildren<QToolButton *>()) {
            if (button->text() == app::HostEditor::tr("Advanced")) {
                button->setChecked(true);
            }
        }
        // A local rule added in its dialog is listed as OpenSSH writes it.
        QTimer::singleShot(100, this, [this] {
            auto *dialog = qobject_cast<app::ForwardDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            snapshot(u"forward-dialog"_s, dialog);
            // The destination's port sits beside its address; the other port is the bind one.
            QWidget *destRow = nullptr;
            for (QLineEdit *field : dialog->findChildren<QLineEdit *>()) {
                if (field->placeholderText() == app::ForwardDialog::tr("As seen from the server")) {
                    field->setText(u"db.internal"_s);
                    destRow = field->parentWidget();
                }
            }
            QVERIFY(destRow);
            for (QSpinBox *port : dialog->findChildren<QSpinBox *>()) {
                port->setValue(port->parentWidget() == destRow ? 5432 : 15432);
            }
            for (QPushButton *button : dialog->findChildren<QPushButton *>()) {
                if (button->text() == app::ForwardDialog::tr("Save")) {
                    button->click();
                }
            }
        });
        for (QPushButton *button : editor->findChildren<QPushButton *>()) {
            if (button->text() == app::HostEditor::tr("Add…")) {
                button->click();
            }
        }
        QTest::qWait(50);
        QScrollBar *bar = editor->findChild<QScrollArea *>()->verticalScrollBar();
        bar->setValue(bar->maximum());
        snapshot(u"host-editor-advanced"_s);
        for (QPushButton *button : editor->findChildren<QPushButton *>()) {
            if (button->text() == app::HostEditor::tr("Save")) {
                button->click();
            }
        }
        core::Host saved = *m_library->host(m_web2);
        QCOMPARE(saved.jumpHostId, m_web1);
        QCOMPARE(saved.startupCommand, u"uptime"_s);
        QCOMPARE(saved.encoding, u"KOI8-R"_s);
        QCOMPARE(saved.forwards.size(), 1);
        QCOMPARE(core::forwardText(saved.forwards.first()),
                 u"L localhost:15432 → db.internal:5432"_s);
        // The later sessions connect to web-02 directly again.
        saved.jumpHostId.clear();
        saved.startupCommand.clear();
        saved.encoding = u"UTF-8"_s;
        saved.forwards.clear();
        QVERIFY(m_library->saveHost(saved));
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
    }

    /// A pasted key without a name is named after its type and fingerprint.
    void keyImportNamesTheKey()
    {
        ssh_key generated = nullptr;
        QCOMPARE(ssh_pki_generate_key(SSH_KEYTYPE_ED25519, nullptr, &generated), SSH_OK);
        char *text = nullptr;
        QCOMPARE(ssh_pki_export_privkey_base64_format(generated, nullptr, nullptr, nullptr, &text,
                                                      SSH_FILE_FORMAT_OPENSSH),
                 SSH_OK);
        QApplication::clipboard()->setText(QString::fromUtf8(text));
        ssh_string_free_char(text);
        ssh_key_free(generated);
        app::KeyImportDialog dialog(m_library.get(), m_window.get());
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QVERIFY2(dialog.key().name.startsWith(u"ED25519 "_s), qPrintable(dialog.key().name));
        QCOMPARE(dialog.key().name.size(), 16);
        QApplication::clipboard()->clear();
    }

    /// Ctrl+D duplicates the marked host beside it; Ctrl+C and Ctrl+V paste a copy into the
    /// marked collection.
    void copyPasteAndDuplicate()
    {
        auto *tree = sidebar()->findChild<QTreeView *>();
        QVERIFY(tree);
        m_window->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        tree->setFocus();
        const auto named = [this](const QString &name) {
            return std::ranges::find(m_library->hosts(), name, &core::Host::name);
        };
        const QString staging =
            std::ranges::find(m_library->collections(), u"Staging"_s, &core::Collection::name)->id;

        sidebar()->setCurrent(m_web2, QString());
        QTest::keyClick(tree, Qt::Key_D, Qt::ControlModifier);
        const auto twin =
            named(QCoreApplication::translate("core::Library", "%1 (copy)").arg(u"web-02"_s));
        QVERIFY(twin != m_library->hosts().end());
        QCOMPARE(twin->collectionId, m_prod);
        const QString twinId = twin->id;

        QTest::keyClick(tree, Qt::Key_C, Qt::ControlModifier);
        sidebar()->setCurrent(QString(), staging);
        QTest::keyClick(tree, Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(m_library->hostsIn(staging).size(), 1);
        QCOMPARE(m_library->hostsIn(staging).at(0).name, u"web-02"_s);
        snapshot(u"sidebar-copies"_s);

        // The copies go, so that the collections keep their hosts for the sessions below.
        QVERIFY(m_library->removeHost(twinId));
        QVERIFY(m_library->removeHost(m_library->hostsIn(staging).at(0).id));
    }

    /// Without tabs the window shows how to start.
    void noTabs()
    {
        while (tabs()->count() > 0) {
            Q_EMIT tabs()->tabCloseRequested(0);
        }
        snapshot(u"start-no-tabs"_s);
    }

    /// The sidebar's search finds a host by the username of the identity it signs in with.
    void searchByIdentityUser()
    {
        core::Identity identity;
        identity.name = u"Deploy"_s;
        identity.credentials.user = u"deploy-bot"_s;
        const QString identityId = *m_library->saveIdentity(identity);
        core::Host host;
        host.name = u"ci-runner"_s;
        host.address = u"ci.example"_s;
        host.identityId = identityId;
        QVERIFY(m_library->saveHost(host));
        auto *search = sidebar()->findChild<QLineEdit *>();
        auto *tree = sidebar()->findChild<QTreeView *>();
        search->setText(u"deploy-bot"_s);
        const QModelIndex found = tree->model()->index(0, 0);
        QCOMPARE(tree->model()->rowCount(found), 1);
        QCOMPARE(tree->model()->index(0, 0, found).data().toString(), u"ci-runner"_s);
        search->clear();
    }

    /// A collection's page offers separate tabs first, the choice it starts with.
    void collectionPageChoice()
    {
        Q_EMIT sidebar()->collectionClicked(m_prod);
        auto *page = qobject_cast<app::LaunchPage *>(currentTab());
        QVERIFY(page);
        auto *choice = page->findChild<ui::SegmentedControl *>();
        QVERIFY(choice);
        const QList<QToolButton *> options = choice->findChildren<QToolButton *>();
        QCOMPARE(options.constFirst()->text(), app::LaunchPage::tr("Separate tabs"));
        QVERIFY(options.constFirst()->isChecked());
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
    }

    /// The sidebar is hidden by the button in its header and shown by the one that starts the tab
    /// strip while it is hidden. Below 900 px it hides and is shown over the content until a host
    /// is chosen; below 600 px it covers the window; a wide window has it beside the content again.
    void narrowWindow()
    {
        const QSize wide = m_window->size();
        auto *show = m_window->findChild<QToolButton *>(u"showSidebar"_s);
        auto *hide = m_window->findChild<QToolButton *>(u"hideSidebar"_s);
        QVERIFY(show && hide);
        QVERIFY(sidebar()->isAncestorOf(hide));
        // The two panels and their header rows are level.
        const QWidget *strip = tabs()->parentWidget();
        QCOMPARE(sidebar()->mapTo(m_window.get(), QPoint()).y(),
                 strip->mapTo(m_window.get(), QPoint()).y());
        QCOMPARE(hide->mapTo(m_window.get(), hide->rect().center()).y(),
                 strip->mapTo(m_window.get(), strip->rect().center()).y());
        QVERIFY(hide->isVisible() && !show->isVisible());
        // The header's controls keep clear of the panel's edges.
        QVERIFY(hide->height() < strip->height());
        // The keyboard's focus follows to the button that takes over.
        hide->setFocus(Qt::TabFocusReason);
        QTest::keyClick(hide, Qt::Key_Space);
        QVERIFY(!sidebar()->isVisible());
        QVERIFY(show->isVisible() && show->hasFocus());
        snapshot(u"sidebar-hidden"_s);
        QTest::keyClick(show, Qt::Key_Space);
        QVERIFY(hide->isVisible() && !show->isVisible() && hide->hasFocus());
        // The window still keeps the width its closed tabs needed until the event loop has run.
        QTRY_VERIFY(m_window->minimumWidth() <= 760);
        m_window->resize(760, wide.height());
        QTRY_VERIFY(!sidebar()->isVisible());
        QVERIFY(show->isVisible());
        snapshot(u"narrow-hidden"_s);
        show->click();
        QVERIFY(sidebar()->isVisible() && hide->isVisible());
        QVERIFY(!show->isVisible());
        QVERIFY(!qobject_cast<QSplitter *>(sidebar()->parentWidget()));
        QVERIFY(sidebar()->width() < 600);
        snapshot(u"narrow-sidebar"_s);
        Q_EMIT sidebar()->hostClicked(m_web1);
        QVERIFY(!sidebar()->isVisible());
        QVERIFY(show->isVisible());
        m_window->resize(520, wide.height());
        QTRY_COMPARE(m_window->width(), 520);
        show->click();
        QVERIFY(sidebar()->width() > 450);
        snapshot(u"one-pane-sidebar"_s);
        // Over the whole window, the sidebar's own button puts it away.
        QVERIFY(hide->isVisible());
        QTest::mouseClick(hide, Qt::LeftButton);
        QVERIFY(!sidebar()->isVisible());
        m_window->resize(wide);
        QTRY_VERIFY(sidebar()->isVisible());
        QVERIFY(hide->isVisible() && !show->isVisible());
        QVERIFY(qobject_cast<QSplitter *>(sidebar()->parentWidget()));
        Q_EMIT tabs()->tabCloseRequested(tabs()->currentIndex());
    }
};

int runPagesTests(int argc, char **argv)
{
    TestPages tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "tst_mainwindow_pages.moc"
