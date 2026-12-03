#include "core/Crypto.h"

#include <array>
#include <memory>
#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/kdf.h>
#include <openssl/params.h>
#include <openssl/rand.h>

namespace core::crypto {

namespace {

constexpr int NonceSize = 12;
constexpr int TagSize = 16;

/// Frees an OpenSSL cipher context.
struct CipherFree
{
    void operator()(EVP_CIPHER_CTX *ctx) const { EVP_CIPHER_CTX_free(ctx); }
};
using CipherContext = std::unique_ptr<EVP_CIPHER_CTX, CipherFree>;

/// Returns a byte pointer into a view.
const unsigned char *bytes(QByteArrayView view)
{
    return reinterpret_cast<const unsigned char *>(view.data());
}

} // namespace

QByteArray randomBytes(int size)
{
    QByteArray out(size, Qt::Uninitialized);
    if (RAND_bytes(reinterpret_cast<unsigned char *>(out.data()), size) != 1) {
        qCritical("Generating random bytes failed");
        return {};
    }
    return out;
}

std::optional<QByteArray> deriveKey(QByteArrayView password, QByteArrayView salt,
                                    const Argon2Params &params)
{
    EVP_KDF *kdf = EVP_KDF_fetch(nullptr, "ARGON2ID", nullptr);
    if (!kdf) {
        qCritical("OpenSSL has no Argon2id");
        return std::nullopt;
    }
    EVP_KDF_CTX *ctx = EVP_KDF_CTX_new(kdf);
    EVP_KDF_free(kdf);
    quint32 iterations = params.iterations;
    quint32 memory = params.memoryKiB;
    quint32 lanes = params.lanes;
    quint32 threads = 1;
    const std::array<OSSL_PARAM, 7> list{
        OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_PASSWORD,
                                          const_cast<char *>(password.data()),
                                          static_cast<size_t>(password.size())),
        OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_SALT, const_cast<char *>(salt.data()),
                                          static_cast<size_t>(salt.size())),
        OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ITER, &iterations),
        OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_MEMCOST, &memory),
        OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_LANES, &lanes),
        OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_THREADS, &threads),
        OSSL_PARAM_construct_end(),
    };
    QByteArray key(KeySize, Qt::Uninitialized);
    const bool ok = ctx && EVP_KDF_derive(ctx, reinterpret_cast<unsigned char *>(key.data()),
                                          static_cast<size_t>(key.size()), list.data()) == 1;
    EVP_KDF_CTX_free(ctx);
    if (!ok) {
        qCritical("Deriving a key with Argon2id failed");
        return std::nullopt;
    }
    return key;
}

void wipe(QByteArray &secret)
{
    // Writing to a shared string would overwrite a copy made for the writing.
    if (secret.isDetached()) {
        OPENSSL_cleanse(secret.data(), static_cast<size_t>(secret.size()));
    }
    secret.clear();
}

void wipe(QString &secret)
{
    if (secret.isDetached()) {
        OPENSSL_cleanse(secret.data(), static_cast<size_t>(secret.size()) * sizeof(QChar));
    }
    secret.clear();
}

std::optional<QByteArray> seal(QByteArrayView key, QByteArrayView plaintext, QByteArrayView aad)
{
    if (key.size() != KeySize) {
        return std::nullopt;
    }
    const QByteArray nonce = randomBytes(NonceSize);
    if (nonce.isEmpty()) {
        return std::nullopt;
    }
    const CipherContext ctx(EVP_CIPHER_CTX_new());
    QByteArray out = nonce;
    out.resize(NonceSize + plaintext.size() + TagSize);
    auto *cipher = reinterpret_cast<unsigned char *>(out.data()) + NonceSize;
    int len = 0;
    int total = 0;
    bool ok =
        ctx &&
        EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, bytes(key), bytes(nonce)) == 1 &&
        (aad.isEmpty() || EVP_EncryptUpdate(ctx.get(), nullptr, &len, bytes(aad),
                                            static_cast<int>(aad.size())) == 1) &&
        EVP_EncryptUpdate(ctx.get(), cipher, &len, bytes(plaintext),
                          static_cast<int>(plaintext.size())) == 1;
    total = len;
    ok = ok && EVP_EncryptFinal_ex(ctx.get(), cipher + total, &len) == 1;
    total += len;
    ok = ok && EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_GET_TAG, TagSize, cipher + total) == 1;
    if (!ok) {
        qCritical("AES-GCM encryption failed");
        return std::nullopt;
    }
    return out;
}

std::optional<QByteArray> open(QByteArrayView key, QByteArrayView sealed, QByteArrayView aad)
{
    if (key.size() != KeySize || sealed.size() < NonceSize + TagSize) {
        return std::nullopt;
    }
    const qsizetype cipherSize = sealed.size() - NonceSize - TagSize;
    const auto *nonce = bytes(sealed);
    const auto *cipher = nonce + NonceSize;
    QByteArray tag = sealed.sliced(NonceSize + cipherSize).toByteArray();
    QByteArray out(cipherSize, Qt::Uninitialized);
    const CipherContext ctx(EVP_CIPHER_CTX_new());
    int len = 0;
    int total = 0;
    bool ok = ctx &&
              EVP_DecryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, bytes(key), nonce) == 1 &&
              (aad.isEmpty() || EVP_DecryptUpdate(ctx.get(), nullptr, &len, bytes(aad),
                                                  static_cast<int>(aad.size())) == 1) &&
              EVP_DecryptUpdate(ctx.get(), reinterpret_cast<unsigned char *>(out.data()), &len,
                                cipher, static_cast<int>(cipherSize)) == 1;
    total = len;
    ok = ok && EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, TagSize, tag.data()) == 1 &&
         EVP_DecryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char *>(out.data()) + total,
                             &len) == 1;
    if (!ok) {
        return std::nullopt; // a wrong key or tampered data; not an error worth logging
    }
    return out;
}

} // namespace core::crypto
