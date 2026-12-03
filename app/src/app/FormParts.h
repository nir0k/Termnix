#pragma once

#include <QFrame>
#include <QString>

#include <utility>

class QComboBox;
class QDialog;
class QFormLayout;
class QLabel;
class QPushButton;
class QVBoxLayout;

namespace core {
class Library;
}

namespace app {

/// Creates a section of a form: a bordered card with a title and a form layout for its rows.
///
/// @param title The section title.
/// @param parent The parent widget.
/// @return The card and its form layout.
std::pair<QFrame *, QFormLayout *> formSection(const QString &title, QWidget *parent);

/// The parts of an editor shown in a tab (editorFrame()).
struct EditorFrame
{
    /// Takes the editor's sections, top to bottom.
    QVBoxLayout *sections;
    QPushButton *cancel;
    QPushButton *save;
};

/// Lays out an editor shown in a tab: its title and the sections, which scroll, over a bar that
/// does not, with the error line and, at its right end, Cancel and Save.
///
/// @param editor The editor, without a layout.
/// @param title The title.
/// @param error The error line; hidden until there is an error.
/// @return The parts for the caller to fill and connect.
EditorFrame editorFrame(QWidget *editor, const QString &title, QLabel *error);

/// Returns a list for a form that takes the width it is given: the names in it, which people
/// choose, do not widen the form.
QComboBox *formCombo(QWidget *parent);

/// Wraps a field so that it keeps its own width at the start of its row instead of stretching.
QWidget *leftAligned(QWidget *field);

/// Lays out the common parts of a small dialog: its window title as the heading, the error line,
/// the form and the buttons, Cancel and the accepting one drawn as the primary button. Cancel
/// rejects the dialog; the accepting button is connected by the caller.
///
/// @param dialog The dialog, with its window title set.
/// @param error The error line; hidden until there is an error.
/// @param form The form of the fields.
/// @param acceptText The text of the accepting button.
/// @return The accepting button.
QPushButton *dialogFrame(QDialog *dialog, QLabel *error, QFormLayout *form,
                         const QString &acceptText);

/// Shows why a form cannot be saved: the error line says it, and the field at fault gets a red
/// outline until it is changed, scrolls into view and takes the keyboard focus.
///
/// @param error The error line.
/// @param message What is wrong.
/// @param field The field at fault; null when no single field is.
void showProblem(QLabel *error, const QString &message, QWidget *field = nullptr);

/// Fills a list with the SSH hosts that can be a jump host: "None" first, then each SSH host by
/// name, except @p hostId and the hosts reached through it, which would lead in a circle.
///
/// @param combo The list; its items are replaced, each holding the host's id.
/// @param library The library of the hosts.
/// @param hostId The host the jump host is chosen for; empty for a new host or a collection.
void fillJumpHosts(QComboBox *combo, const core::Library &library, const QString &hostId);

/// Returns the glyph of a keychain key: `UsbDrive` for a key on a security key, otherwise `Key`.
QString keyGlyph(const QString &type);

/// Returns the short name of an OpenSSH key type, such as "ED25519" for `ssh-ed25519` or
/// "ED25519-SK" for a key on a security key; an unknown type is returned as it is.
QString keyTypeText(const QString &type);

/// Describes an OpenSSH certificate in one line: its key id, how long it is valid and who signed
/// it, such as "alice · valid until 31/12/2026 · signed by SHA256:…".
///
/// @param certificate The certificate (`*-cert.pub` text).
/// @return The description; "Not a certificate Termnix can read" when it cannot be read, empty
///         for an empty certificate.
QString certificateText(const QString &certificate);

} // namespace app
