#pragma once

#include "core/Connection.h"

#include <QString>

class QWidget;

namespace core {
class Library;
}

namespace app {

/// Asks a connection's question in a dialog: trusting a new or changed host key, showing its
/// fingerprint and, for a changed one, the trusted ones; or a secret or text asked while signing
/// in. The dialog does not wait in a loop of its own: the answer comes through the reply when it
/// closes, and a trusted host key is stored in the library first. A dialog whose parent goes closes
/// without answering.
///
/// @param prompt The question.
/// @param library The library the host key goes in; may be null.
/// @param hostId The host connected to; empty for an address connected to without saving.
/// @param parent The parent window of the dialog.
/// @param reply Gets "yes" for a trusted host key or the typed text; no value when the person
///        cancels.
void askInDialog(const core::Prompt &prompt, core::Library *library, const QString &hostId,
                 QWidget *parent, core::PromptReply reply);

/// Returns the type and fingerprint of a host key as shown, such as `ED25519 SHA256:…`.
QString hostKeyText(const core::HostKey &key);

} // namespace app
