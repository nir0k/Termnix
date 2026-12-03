#include "app/Prompts.h"

#include "app/FormParts.h"
#include "core/Library.h"

#include <QCoreApplication>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>

using namespace Qt::StringLiterals;

// The texts keep the translation context of the session pane, where these questions first lived.

namespace app {

namespace {

/// Says that a trusted key was not saved, so that the question will come again.
void warnNotSaved(const core::Error &error, QWidget *parent)
{
    auto *box = new QMessageBox(
        QMessageBox::Warning, QCoreApplication::translate("app::Pane", "Host key"),
        QCoreApplication::translate("app::Pane", "The server's key was not saved. Termnix will ask "
                                                 "about it again at the next connection."),
        QMessageBox::Ok, parent);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setWindowModality(Qt::ApplicationModal);
    box->setTextFormat(Qt::PlainText);
    box->setInformativeText(error.message);
    box->open();
}

/// Asks whether to trust a new or changed host key; a trusted one is stored in the library
/// before the reply.
void askHostKey(const core::Prompt &prompt, core::Library *library, const QString &hostId,
                QWidget *parent, core::PromptReply reply)
{
    const core::HostKey &key = prompt.hostKey;
    const bool changed = prompt.kind == core::Prompt::Kind::ChangedHostKey;
    auto *box = new QMessageBox(changed ? QMessageBox::Warning : QMessageBox::Question,
                                QCoreApplication::translate("app::Pane", "Host key"),
                                prompt.message, QMessageBox::NoButton, parent);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setWindowModality(Qt::ApplicationModal);
    box->setTextFormat(Qt::PlainText);
    QPushButton *trust = nullptr;
    if (changed) {
        QStringList trusted;
        if (library) {
            for (const core::HostKey &k : library->hostKeysFor(key.address, key.port)) {
                trusted.append(hostKeyText(k));
            }
        }
        box->setInformativeText(
            QCoreApplication::translate("app::Pane",
                                        "Trusted: %1\nNow: %2\n\nReplace the key only if you know "
                                        "the server's key was changed.")
                .arg(trusted.join(u", "_s), hostKeyText(key)));
        trust = box->addButton(QCoreApplication::translate("app::Pane", "Replace key and connect"),
                               QMessageBox::DestructiveRole);
        box->setDefaultButton(box->addButton(QMessageBox::Cancel));
    } else {
        box->setInformativeText(
            QCoreApplication::translate(
                "app::Pane", "%1\n\nTrust it if it is the key of the server you connect to.")
                .arg(hostKeyText(key)));
        trust = box->addButton(QCoreApplication::translate("app::Pane", "Trust and connect"),
                               QMessageBox::AcceptRole);
        box->addButton(QMessageBox::Cancel);
        box->setDefaultButton(trust);
    }
    QObject::connect(box, &QDialog::finished, box,
                     [box, trust, key, library, hostId, changed, parent, reply = std::move(reply)] {
                         if (box->clickedButton() != trust) {
                             reply(std::nullopt);
                             return;
                         }
                         // The person trusts the key: the connection goes on even when it cannot be
                         // saved.
                         if (library) {
                             if (auto saved = library->trustHostKey(key, hostId, changed); !saved) {
                                 qWarning("Saving a host key failed: %s",
                                          qPrintable(saved.error().detail));
                                 warnNotSaved(saved.error(), parent);
                             }
                         }
                         reply(u"yes"_s);
                     });
    box->open();
}

/// Asks for a secret or a text in a dialog.
void askText(const core::Prompt &prompt, QWidget *parent, core::PromptReply reply)
{
    auto *dialog = new QInputDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowModality(Qt::ApplicationModal);
    dialog->setWindowTitle(QCoreApplication::translate("app::Pane", "Sign in"));
    dialog->setLabelText(prompt.detail.isEmpty() ? prompt.message
                                                 : prompt.message + u"\n\n"_s + prompt.detail);
    // The question may be the server's own.
    if (auto *label = dialog->findChild<QLabel *>()) {
        label->setTextFormat(Qt::PlainText);
    }
    dialog->setTextEchoMode(prompt.kind == core::Prompt::Kind::Secret ? QLineEdit::Password
                                                                      : QLineEdit::Normal);
    QObject::connect(
        dialog, &QDialog::finished, dialog, [dialog, reply = std::move(reply)](int result) {
            reply(result == QDialog::Accepted ? std::optional(dialog->textValue()) : std::nullopt);
        });
    dialog->open();
}

} // namespace

QString hostKeyText(const core::HostKey &key)
{
    return keyTypeText(key.type) + u' ' + core::hostKeyFingerprint(key);
}

void askInDialog(const core::Prompt &prompt, core::Library *library, const QString &hostId,
                 QWidget *parent, core::PromptReply reply)
{
    switch (prompt.kind) {
    case core::Prompt::Kind::NewHostKey:
    case core::Prompt::Kind::ChangedHostKey:
        // A jump host's key goes with the jump host, not with the host connected to.
        askHostKey(prompt, library, prompt.hostId.isEmpty() ? hostId : prompt.hostId, parent,
                   std::move(reply));
        return;
    case core::Prompt::Kind::Secret:
    case core::Prompt::Kind::Text:
        askText(prompt, parent, std::move(reply));
        return;
    }
    reply(std::nullopt);
}

} // namespace app
