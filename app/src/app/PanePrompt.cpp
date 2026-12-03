// The sign-in questions of Pane: a host key is asked in a dialog; a password, a passphrase, a
// security key's PIN and a server's own questions are asked in the terminal, as OpenSSH asks them,
// and answered with Enter. The rest of the pane is in Pane.cpp.

#include "app/Pane.h"
#include "app/Prompts.h"

using namespace Qt::StringLiterals;

namespace app {

void Pane::answer(const core::Prompt &prompt, core::PromptReply reply)
{
    const bool hostKey = prompt.kind == core::Prompt::Kind::NewHostKey ||
                         prompt.kind == core::Prompt::Kind::ChangedHostKey;
    if (hostKey) {
        // The dialog is the pane's child: if the pane goes first, no answer comes back to it.
        askInDialog(
            prompt, m_library, m_host.id, this,
            [this, key = prompt.hostKey, reply = std::move(reply)](std::optional<QString> trusted) {
                if (trusted) {
                    // The terminal notes the trust before the server's first output, as
                    // OpenSSH does.
                    m_view->feed("\x1b[2m" +
                                 tr("Host key %1 — trusted.").arg(hostKeyText(key)).toUtf8() +
                                 "\x1b[0m\r\n");
                }
                reply(std::move(trusted));
            });
        return;
    }
    // A question still waiting is cancelled: the connection asks one at a time.
    endPrompt(std::nullopt);
    QString text;
    if (!prompt.detail.isEmpty()) {
        text += prompt.detail.trimmed() + u"\r\n"_s;
    }
    const QString question = prompt.message.trimmed();
    text += question.endsWith(u':') ? question + u' ' : question + u": "_s;
    m_view->feed(text.toUtf8());
    m_prompt = TerminalPrompt{
        .echo = prompt.kind == core::Prompt::Kind::Text, .typed = {}, .reply = std::move(reply)};
    showBar(tr("Answer in the terminal to sign in to %1; Ctrl+C cancels.").arg(m_host.name));
    if (m_view->isVisible()) {
        m_view->setFocus();
    }
}

void Pane::onTyped(const QByteArray &bytes)
{
    if (!m_prompt) {
        Q_EMIT input(bytes);
        return;
    }
    // Keys that send escape sequences (arrows, function keys) edit nothing here.
    if (bytes.startsWith('\x1b')) {
        return;
    }
    for (const QChar c : QString::fromUtf8(bytes)) {
        if (!m_prompt) {
            return;
        }
        switch (c.unicode()) {
        case u'\r':
        case u'\n': {
            // The answer leaves the pane's memory with the reply.
            QString typed = std::exchange(m_prompt->typed, QString());
            endPrompt(std::move(typed));
            break;
        }
        case 0x03: // Ctrl+C
        case 0x04: // Ctrl+D
            m_view->feed("^C");
            endPrompt(std::nullopt);
            break;
        case 0x08: // Backspace
        case 0x7f:
            if (!m_prompt->typed.isEmpty()) {
                m_prompt->typed.chop(1);
                if (m_prompt->echo) {
                    m_view->feed("\b \b");
                }
            }
            break;
        case 0x15: // Ctrl+U clears the line
            if (m_prompt->echo) {
                for (qsizetype i = 0; i < m_prompt->typed.size(); ++i) {
                    m_view->feed("\b \b");
                }
            }
            m_prompt->typed.fill(u'\0');
            m_prompt->typed.clear();
            break;
        default:
            if (c.unicode() >= 0x20) {
                m_prompt->typed.append(c);
                if (m_prompt->echo) {
                    m_view->feed(QString(c).toUtf8());
                }
            }
            break;
        }
    }
}

void Pane::endPrompt(std::optional<QString> answer)
{
    if (!m_prompt) {
        return;
    }
    const core::PromptReply reply = std::move(m_prompt->reply);
    m_prompt->typed.fill(u'\0');
    m_prompt.reset();
    m_view->feed("\r\n");
    if (m_state == State::Connecting) {
        showBar(tr("Connecting to %1…").arg(m_host.name));
    }
    if (reply) {
        reply(std::move(answer));
    }
}

} // namespace app
