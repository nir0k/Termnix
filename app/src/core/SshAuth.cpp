// Signing in of SshConnection: the host key check and the sign-in methods, run on the worker
// thread.

#include "core/KeyFile.h"
#include "core/SshWorker.h"

#include <cstring>

namespace core {

namespace {

/// Reads the server's key: its address and port as connected to, its type and public key;
/// no value when libssh cannot give it.
std::optional<HostKey> serverKey(ssh_session session, const SshEndpoint &endpoint)
{
    ssh_key key = nullptr;
    if (ssh_get_server_publickey(session, &key) != SSH_OK) {
        return std::nullopt;
    }
    char *base64 = nullptr;
    std::optional<HostKey> result;
    if (ssh_pki_export_pubkey_base64(key, &base64) == SSH_OK) {
        result = HostKey{.id = QString(),
                         .address = hostKeyAddress(endpoint.host),
                         .port = endpoint.port,
                         .type = QString::fromUtf8(ssh_key_type_to_char(ssh_key_type(key))),
                         .key = QString::fromLatin1(base64),
                         .added = 0,
                         .protection = QString()};
        ssh_string_free_char(base64);
    }
    ssh_key_free(key);
    return result;
}

} // namespace

bool SshWorker::verifyHost(ssh_session session, const SshEndpoint &endpoint)
{
    const std::optional<HostKey> server = serverKey(session, endpoint);
    if (!server) {
        report(Connection::State::Failed, sshError(session));
        return false;
    }
    const HostKeyCheck check = checkHostKey(endpoint.knownHostKeys, *server);
    if (check == HostKeyCheck::Known) {
        return true;
    }
    const bool jump = !endpoint.jumpName.isEmpty();
    Prompt prompt;
    prompt.hostKey = *server;
    prompt.hostId = jump ? endpoint.hostId : QString();
    prompt.detail = server->type + u' ' + hostKeyFingerprint(*server);
    if (check == HostKeyCheck::Changed) {
        prompt.kind = Prompt::Kind::ChangedHostKey;
        prompt.message =
            jump ? SshConnection::tr("The key of the jump host %1 (%2) has changed. Someone may be "
                                     "intercepting the connection.")
                       .arg(endpoint.jumpName, endpoint.host)
                 : SshConnection::tr(
                       "The key of %1 has changed. Someone may be intercepting the connection.")
                       .arg(endpoint.host);
        qWarning("SSH host key of %s changed", qPrintable(hostKeyPlace(*server)));
    } else {
        prompt.kind = Prompt::Kind::NewHostKey;
        prompt.message =
            jump
                ? SshConnection::tr("The key of the jump host %1 (%2) is not known yet. Trust it?")
                      .arg(endpoint.jumpName, endpoint.host)
                : SshConnection::tr("The key of %1 is not known yet. Trust it?").arg(endpoint.host);
    }
    const std::optional<QString> answer = ask(prompt);
    if (answer != QStringLiteral("yes")) {
        report(Connection::State::Failed, SshConnection::tr("The host key was not trusted."));
        return false;
    }
    return true;
}

bool SshWorker::authenticate(ssh_session session, const SshEndpoint &endpoint)
{
    if (ssh_userauth_none(session, nullptr) == SSH_AUTH_SUCCESS) {
        return true;
    }
    const auto methods = static_cast<unsigned>(ssh_userauth_list(session, nullptr));

    if ((methods & SSH_AUTH_METHOD_PUBLICKEY) && !endpoint.keyText.isEmpty() &&
        authenticateWithKey(session, endpoint)) {
        return true;
    }
    if ((methods & SSH_AUTH_METHOD_PUBLICKEY) && endpoint.useAgent &&
        ssh_userauth_agent(session, nullptr) == SSH_AUTH_SUCCESS) {
        return true;
    }
    if (methods & SSH_AUTH_METHOD_PASSWORD) {
        QString password = endpoint.password;
        if (password.isEmpty()) {
            const std::optional<QString> answer =
                ask({.kind = Prompt::Kind::Secret,
                     .message =
                         SshConnection::tr("Password of %1@%2").arg(endpoint.user, endpoint.host),
                     .detail = {}});
            if (!answer) {
                report(Connection::State::Failed, SshConnection::tr("Sign-in was cancelled."));
                return false;
            }
            password = *answer;
        }
        if (ssh_userauth_password(session, nullptr, password.toUtf8().constData()) ==
            SSH_AUTH_SUCCESS) {
            return true;
        }
    }
    if ((methods & SSH_AUTH_METHOD_INTERACTIVE) && authenticateInteractive(session, endpoint)) {
        return true;
    }

    qWarning("SSH sign-in to %s@%s failed", qPrintable(endpoint.user), qPrintable(endpoint.host));
    if (endpoint.jumpName.isEmpty()) {
        tell([](SshConnection *owner) { owner->m_signInRefused = true; });
    }
    report(Connection::State::Failed,
           endpoint.jumpName.isEmpty()
               ? SshConnection::tr("The server refused the sign-in.")
               : SshConnection::tr("The jump host %1 refused the sign-in.").arg(endpoint.jumpName));
    return false;
}

bool SshWorker::authenticateWithKey(ssh_session session, const SshEndpoint &endpoint)
{
    // The key's passphrase is asked when the keychain has none and the key needs one, never by
    // libssh itself on the terminal.
    const QByteArray text = endpoint.keyText.toUtf8();
    const auto import = [&](const QByteArray &passphrase, ssh_key *out) {
        const char *pass = passphrase.isEmpty() ? nullptr : passphrase.constData();
        return ssh_pki_import_privkey_base64(text.constData(), pass, refusePassphrasePrompt,
                                             nullptr, out);
    };
    ssh_key key = nullptr;
    int rc = import(endpoint.keyPassphrase.toUtf8(), &key);
    if (rc != SSH_OK) {
        const std::optional<QString> passphrase =
            ask({.kind = Prompt::Kind::Secret,
                 .message = SshConnection::tr("Passphrase of the key %1")
                                .arg(SshConnection::tr("from the keychain")),
                 .detail = {}});
        if (!passphrase) {
            return false;
        }
        rc = import(passphrase->toUtf8(), &key);
        if (rc != SSH_OK) {
            qWarning("Importing the private key failed");
            return false;
        }
    }
    if (!endpoint.certificate.isEmpty()) {
        // The certificate is the public half the server checks: "type base64 comment".
        ssh_key certificate = nullptr;
        const QByteArray line = endpoint.certificate.trimmed().toUtf8();
        const QList<QByteArray> parts = line.split(' ');
        if (parts.size() < 2 ||
            ssh_pki_import_cert_base64(parts.at(1).constData(),
                                       ssh_key_type_from_name(parts.at(0).constData()),
                                       &certificate) != SSH_OK ||
            ssh_pki_copy_cert_to_privkey(certificate, key) != SSH_OK) {
            qWarning("Attaching the certificate to the key failed");
        }
        ssh_key_free(certificate);
    }
    const ssh_keytypes_e type = ssh_key_type(key);
    const bool securityKey = type == SSH_KEYTYPE_SK_ED25519 || type == SSH_KEYTYPE_SK_ECDSA;
    ssh_pki_ctx context = nullptr;
    if (securityKey) {
        context = ssh_pki_ctx_new();
        ssh_pki_ctx_set_sk_pin_callback(context, &SshWorker::onPin, this);
        ssh_options_set(session, SSH_OPTIONS_PKI_CONTEXT, context);
        tell([](SshConnection *owner) { Q_EMIT owner->touchRequired(true); });
    }
    rc = ssh_userauth_publickey(session, nullptr, key);
    if (securityKey) {
        tell([](SshConnection *owner) { Q_EMIT owner->touchRequired(false); });
    }
    ssh_key_free(key);
    if (context) {
        ssh_pki_ctx_free(context);
    }
    return rc == SSH_AUTH_SUCCESS;
}

bool SshWorker::authenticateInteractive(ssh_session session, const SshEndpoint &endpoint)
{
    int rc = ssh_userauth_kbdint(session, nullptr, nullptr);
    bool passwordUsed = false;
    while (rc == SSH_AUTH_INFO) {
        const int count = ssh_userauth_kbdint_getnprompts(session);
        for (int i = 0; i < count; ++i) {
            char echo = 0;
            const QString text = QString::fromUtf8(
                ssh_userauth_kbdint_getprompt(session, static_cast<unsigned>(i), &echo));
            QString answer;
            if (!echo && count == 1 && !passwordUsed && !endpoint.password.isEmpty()) {
                answer = endpoint.password;
                passwordUsed = true;
            } else {
                const std::optional<QString> reply =
                    ask({.kind = echo ? Prompt::Kind::Text : Prompt::Kind::Secret,
                         .message = text.trimmed(),
                         .detail = QString::fromUtf8(ssh_userauth_kbdint_getinstruction(session))});
                if (!reply) {
                    return false;
                }
                answer = *reply;
            }
            ssh_userauth_kbdint_setanswer(session, static_cast<unsigned>(i),
                                          answer.toUtf8().constData());
        }
        rc = ssh_userauth_kbdint(session, nullptr, nullptr);
    }
    return rc == SSH_AUTH_SUCCESS;
}

int SshWorker::onPin(const char *prompt, char *buf, size_t len, int /*unused*/, int /*unused*/,
                     void *userdata)
{
    auto *self = static_cast<SshWorker *>(userdata);
    const std::optional<QString> pin =
        self->ask({.kind = Prompt::Kind::Secret,
                   .message = SshConnection::tr("PIN of the security key"),
                   .detail = QString::fromUtf8(prompt)});
    if (!pin) {
        return SSH_ERROR;
    }
    const QByteArray bytes = pin->toUtf8();
    if (static_cast<size_t>(bytes.size()) + 1 > len) {
        return SSH_ERROR;
    }
    std::memcpy(buf, bytes.constData(), static_cast<size_t>(bytes.size()) + 1);
    return SSH_OK;
}

} // namespace core
