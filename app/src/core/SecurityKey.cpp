#include "core/SecurityKey.h"

#include "core/Crypto.h"

#include <QCoreApplication>

#include <fido.h>
#include <memory>
#include <mutex>

namespace core::securitykey {

namespace {

/// The relying party Termnix registers credentials for.
constexpr const char *RelyingParty = "io.github.nir0k.Termnix";
/// The number of devices listed at most.
constexpr size_t MaxDevices = 16;
/// The size of hashes and salts libfido2 takes.
constexpr int HashSize = 32;

/// Initialises libfido2 once.
void init()
{
    static std::once_flag once;
    std::call_once(once, [] { fido_init(0); });
}

/// Closes and frees a device.
struct DeviceFree
{
    void operator()(fido_dev_t *dev) const
    {
        fido_dev_close(dev);
        fido_dev_free(&dev);
    }
};
using DevicePtr = std::unique_ptr<fido_dev_t, DeviceFree>;

/// Turns a libfido2 result into a failure.
Failure failure(int rc)
{
    Problem problem = Problem::Other;
    switch (rc) {
    case FIDO_ERR_PIN_INVALID:
        problem = Problem::WrongPin;
        break;
    case FIDO_ERR_PIN_REQUIRED:
    case FIDO_ERR_UV_INVALID:
        problem = Problem::PinNeeded;
        break;
    case FIDO_ERR_PIN_NOT_SET:
        problem = Problem::NoPin;
        break;
    case FIDO_ERR_PIN_BLOCKED:
    case FIDO_ERR_PIN_AUTH_BLOCKED:
        problem = Problem::PinBlocked;
        break;
    case FIDO_ERR_ACTION_TIMEOUT:
    case FIDO_ERR_USER_ACTION_TIMEOUT:
        problem = Problem::NoTouch;
        break;
    case FIDO_ERR_NO_CREDENTIALS:
        problem = Problem::NotThisKey;
        break;
    default:
        break;
    }
    return {.problem = problem, .detail = QString::fromUtf8(fido_strerr(rc))};
}

/// Opens a device, or tells why it cannot be opened.
std::expected<DevicePtr, Failure> openDevice(const QString &path)
{
    init();
    fido_dev_t *dev = fido_dev_new();
    const int rc = fido_dev_open(dev, path.toUtf8().constData());
    if (rc != FIDO_OK) {
        fido_dev_free(&dev);
        return std::unexpected(failure(rc));
    }
    return DevicePtr(dev);
}

/// Returns a PIN as a C string, or null for none.
const char *pinOrNull(const QByteArray &pin)
{
    return pin.isEmpty() ? nullptr : pin.constData();
}

/// Returns a byte pointer into a byte array.
const unsigned char *bytes(const QByteArray &data)
{
    return reinterpret_cast<const unsigned char *>(data.constData());
}

} // namespace

QString problemText(Problem problem)
{
    switch (problem) {
    case Problem::WrongPin:
        return QCoreApplication::translate("core::SecurityKey", "The PIN is wrong.");
    case Problem::PinNeeded:
        return QCoreApplication::translate("core::SecurityKey", "The security key needs its PIN.");
    case Problem::NoPin:
        return QCoreApplication::translate(
            "core::SecurityKey", "The security key has no PIN. Set one, or do not require it.");
    case Problem::PinBlocked:
        return QCoreApplication::translate(
            "core::SecurityKey",
            "Too many wrong PINs. Unplug the security key and plug it in again.");
    case Problem::NoTouch:
        return QCoreApplication::translate("core::SecurityKey",
                                           "The security key was not touched in time.");
    case Problem::NotThisKey:
        return QCoreApplication::translate("core::SecurityKey",
                                           "This security key is not registered with Termnix.");
    case Problem::Other:
        break;
    }
    return QCoreApplication::translate("core::SecurityKey",
                                       "The security key cannot be used. Plug it in again.");
}

QList<Device> devices()
{
    init();
    QList<Device> result;
    fido_dev_info_t *list = fido_dev_info_new(MaxDevices);
    size_t found = 0;
    if (fido_dev_info_manifest(list, MaxDevices, &found) == FIDO_OK) {
        for (size_t i = 0; i < found; ++i) {
            const fido_dev_info_t *info = fido_dev_info_ptr(list, i);
            Device device{.path = QString::fromUtf8(fido_dev_info_path(info)),
                          .product = QString::fromUtf8(fido_dev_info_product_string(info)),
                          .hasPin = false};
            if (const auto dev = openDevice(device.path)) {
                device.hasPin = fido_dev_has_pin(dev->get());
            }
            result.append(device);
        }
    }
    fido_dev_info_free(&list, MaxDevices);
    return result;
}

std::expected<Registration, Failure> registerKey(const QString &path, const QString &pin)
{
    auto dev = openDevice(path);
    if (!dev) {
        return std::unexpected(dev.error());
    }
    const QByteArray clientData = crypto::randomBytes(HashSize);
    const QByteArray userId = crypto::randomBytes(HashSize);
    const QByteArray pinBytes = pin.toUtf8();
    fido_cred_t *cred = fido_cred_new();
    fido_cred_set_type(cred, COSE_ES256);
    fido_cred_set_clientdata_hash(cred, bytes(clientData), HashSize);
    fido_cred_set_rp(cred, RelyingParty, "Termnix");
    fido_cred_set_user(cred, bytes(userId), HashSize, "termnix", "Termnix", nullptr);
    fido_cred_set_extensions(cred, FIDO_EXT_HMAC_SECRET);
    const int rc = fido_dev_make_cred(dev->get(), cred, pinOrNull(pinBytes));
    std::expected<Registration, Failure> result = std::unexpected(failure(rc));
    if (rc == FIDO_OK) {
        result = Registration{.credentialId =
                                  QByteArray(reinterpret_cast<const char *>(fido_cred_id_ptr(cred)),
                                             static_cast<qsizetype>(fido_cred_id_len(cred))),
                              .salt = crypto::randomBytes(HashSize)};
    }
    fido_cred_free(&cred);
    return result;
}

std::expected<QByteArray, Failure> secret(const QString &path, const Registration &registration,
                                          const QString &pin)
{
    auto dev = openDevice(path);
    if (!dev) {
        return std::unexpected(dev.error());
    }
    const QByteArray clientData = crypto::randomBytes(HashSize);
    const QByteArray pinBytes = pin.toUtf8();
    fido_assert_t *assertion = fido_assert_new();
    fido_assert_set_clientdata_hash(assertion, bytes(clientData), HashSize);
    fido_assert_set_rp(assertion, RelyingParty);
    fido_assert_allow_cred(assertion, bytes(registration.credentialId),
                           static_cast<size_t>(registration.credentialId.size()));
    fido_assert_set_extensions(assertion, FIDO_EXT_HMAC_SECRET);
    fido_assert_set_hmac_salt(assertion, bytes(registration.salt),
                              static_cast<size_t>(registration.salt.size()));
    fido_assert_set_up(assertion, FIDO_OPT_TRUE);
    const int rc = fido_dev_get_assert(dev->get(), assertion, pinOrNull(pinBytes));
    std::expected<QByteArray, Failure> result = std::unexpected(failure(rc));
    if (rc == FIDO_OK && fido_assert_count(assertion) > 0 &&
        fido_assert_hmac_secret_len(assertion, 0) > 0) {
        result =
            QByteArray(reinterpret_cast<const char *>(fido_assert_hmac_secret_ptr(assertion, 0)),
                       static_cast<qsizetype>(fido_assert_hmac_secret_len(assertion, 0)));
    } else if (rc == FIDO_OK) {
        result =
            std::unexpected(Failure{.problem = Problem::Other,
                                    .detail = QStringLiteral("the key returned no hmac-secret")});
    }
    fido_assert_free(&assertion);
    return result;
}

bool holds(const QString &path, const QByteArray &credentialId)
{
    auto dev = openDevice(path);
    if (!dev) {
        return false;
    }
    // A silent assertion, as OpenSSH probes keys: no touch and no PIN; the key answers only
    // whether it holds the credential.
    const QByteArray clientData = crypto::randomBytes(HashSize);
    fido_assert_t *assertion = fido_assert_new();
    fido_assert_set_clientdata_hash(assertion, bytes(clientData), HashSize);
    fido_assert_set_rp(assertion, RelyingParty);
    fido_assert_allow_cred(assertion, bytes(credentialId),
                           static_cast<size_t>(credentialId.size()));
    fido_assert_set_up(assertion, FIDO_OPT_FALSE);
    const int rc = fido_dev_get_assert(dev->get(), assertion, nullptr);
    fido_assert_free(&assertion);
    return rc == FIDO_OK;
}

std::optional<Located> locate(const QList<QByteArray> &credentialIds)
{
    for (const Device &device : devices()) {
        for (qsizetype i = 0; i < credentialIds.size(); ++i) {
            if (holds(device.path, credentialIds.at(i))) {
                return Located{.path = device.path, .index = i};
            }
        }
    }
    return std::nullopt;
}

} // namespace core::securitykey
