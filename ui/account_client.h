#pragma once

#include "desktop_options.h"
#include "e2ee_crypto.h"
#include "settings_sync_codec.h"

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QString>
#include <cstdint>
#include <functional>
#include <optional>

namespace ashdesk {

struct AccountDevicePayload {
    QString deviceId;
    QString deviceName;
    QString deviceCode;
    QString platform;
};

struct AccountDeviceInfo {
    QString deviceId;
    QString deviceName;
    QString deviceCode;
    QString platform;
    qint64 lastSeenMs = 0;
    bool isCurrent = false;
};

enum class AccountErrorKind {
    None = 0,
    InvalidConfig,
    Network,
    Timeout,
    Tls,
    RateLimited,
    Unauthorized,
    Conflict,
    ServerUnavailable,
    BadResponse,
    ApiError,
};

struct AccountApiStatus {
    bool ok = false;
    AccountErrorKind kind = AccountErrorKind::None;
    int httpStatus = 0;
    QString errorCode;
    QString message;
    int retryAfterSec = 0;
    int remainingAttempts = -1;
};

struct AccountMetaResult {
    AccountApiStatus status;
    QString service;
    int apiVersion = 0;
    QString termsUrl;
    QString privacyUrl;
};

struct AccountSendCodeResult {
    AccountApiStatus status;
    int cooldownSec = 60;
    int ttlSec = 600;
};

struct AccountPreloginResult {
    AccountApiStatus status;
    PreloginKdfParams kdf;
};

struct AccountAuthResult {
    AccountApiStatus status;
    QString accountId;
    QString email;
    uint32_t cfgKeyEpoch = 0;
    QByteArray cfgKeyEnvelope;
    QString accessToken;
    QString refreshToken;
    QString sessionId;
};

struct AccountResetVerifyResult {
    AccountApiStatus status;
    QString resetTicket;
};

struct AccountChangePasswordResult {
    AccountApiStatus status;
    uint32_t cfgKeyEpoch = 0;
};

struct AccountDevicesResult {
    AccountApiStatus status;
    QList<AccountDeviceInfo> devices;
};

struct SyncDeviceItem {
    QByteArray recordIdRaw;
    QString recordIdHex;
    uint32_t keyEpoch = 0;
    uint64_t version = 0;
    uint64_t syncSeq = 0;
    bool deleted = false;
    qint64 updatedAtMs = 0;
    QString updatedByDevice;
    QByteArray ciphertext;
};

struct SyncDevicesPullResult {
    AccountApiStatus status;
    uint32_t cfgKeyEpoch = 0;
    QByteArray currentCfgKeyEnvelope;
    uint64_t serverSeq = 0;
    uint64_t minRetainedSeq = 0;
    bool hasMore = false;
    QList<SyncDeviceItem> items;
};

struct SyncDevicePutRequest {
    QString recordIdHex;
    uint64_t baseVersion = 0;
    QString clientMutationId;
    uint32_t keyEpoch = 0;
    bool deleted = false;
    QByteArray ciphertext;
};

struct SyncDevicePutResult {
    AccountApiStatus status;
    uint64_t version = 0;
    uint64_t syncSeq = 0;
    uint32_t currentCfgEpoch = 0;
    QByteArray currentCfgKeyEnvelope;
    std::optional<SyncDeviceItem> serverRecord;
};

struct SecretsEnvelopeResponse {
    AccountApiStatus status;
    bool configured = false;
    uint32_t secKeyEpoch = 0;
    PreloginKdfParams kdf;
    QByteArray passphraseEnvelope;
    QByteArray recoveryEnvelope;
};

struct SyncSecretItem {
    QByteArray secretIdRaw;
    QString secretIdHex;
    uint32_t keyEpoch = 0;
    uint64_t version = 0;
    uint64_t syncSeq = 0;
    bool deleted = false;
    qint64 updatedAtMs = 0;
    QString updatedByDevice;
    QByteArray ciphertext;
};

struct SecretsEnvelopePutRequest {
    uint32_t secKeyEpoch = 1;
    PreloginKdfParams kdf;
    QByteArray passphraseEnvelope;
    QByteArray recoveryEnvelope;
    QByteArray newSecProofVerifier;
    uint32_t expectedOldEpoch = 0;
    QByteArray oldSecProofKey;
    QByteArray secProofHmac;
    QList<SyncSecretItem> rotatedItems;
};

struct SecretsEnvelopePutResult {
    AccountApiStatus status;
    uint32_t secKeyEpoch = 0;
    uint32_t currentSecKeyEpoch = 0;
    bool epochMismatch = false;
};

struct SecretsPullResult {
    AccountApiStatus status;
    uint32_t secKeyEpoch = 0;
    uint64_t serverSeq = 0;
    uint64_t minRetainedSeq = 0;
    bool hasMore = false;
    QList<SyncSecretItem> items;
};

struct SyncSecretPutRequest {
    QString secretIdHex;
    uint64_t baseVersion = 0;
    QString clientMutationId;
    uint32_t keyEpoch = 0;
    bool deleted = false;
    QByteArray ciphertext;
};

struct SyncSecretPutResult {
    AccountApiStatus status;
    uint64_t version = 0;
    uint64_t syncSeq = 0;
    uint32_t currentSecEpoch = 0;
    std::optional<SyncSecretItem> serverRecord;
};

struct SyncSettingResult {
    AccountApiStatus status;
    bool notFound = false;
    uint64_t version = 0;
    uint32_t cfgKeyEpoch = 0;
    uint16_t schemaVersion = 1;
    qint64 updatedAtMs = 0;
    QString updatedByDevice;
    QString updatedByDeviceName;
    QByteArray currentCfgKeyEnvelope;
    QByteArray ciphertext;
};

struct SyncSettingPutRequest {
    uint64_t baseVersion = 0;
    QString clientMutationId;
    uint32_t cfgKeyEpoch = 0;
    uint16_t schemaVersion = 1;
    QByteArray ciphertext;
};

struct SyncSettingPutResult {
    AccountApiStatus status;
    uint64_t version = 0;
    uint32_t cfgKeyEpoch = 0;
    bool epochMismatch = false;
    QByteArray currentCfgKeyEnvelope;
    std::optional<SyncSettingResult> serverRecord;
};

struct RotateCfgKeySlotItem {
    QString recordIdHex;
    bool deleted = false;
    QByteArray ciphertext;
};

struct RotateCfgKeyRequest {
    uint32_t baseCfgEpoch = 0;
    uint64_t baseDevSyncSeq = 0;
    uint64_t baseBasicVersion = 0;
    uint64_t baseAdvancedVersion = 0;
    QByteArray newCfgKeyEnvelope;
    QByteArray basicCiphertext;
    QByteArray advancedCiphertext;
    QList<RotateCfgKeySlotItem> devices;
};

struct RotateCfgKeyResult {
    AccountApiStatus status;
    uint32_t cfgKeyEpoch = 0;
    bool staleCursor = false;
};

class AccountClient final : public QObject {
    Q_OBJECT
public:
    explicit AccountClient(QObject *parent = nullptr);

    void applyNetworkOptions(const DesktopOptions &options);
    // Supplies the outbound proxy password on demand; it is never copied into options or logs.
    void setProxyPasswordProvider(std::function<QByteArray()> provider);
    void setBaseUrl(const QString &baseUrl);
    QString baseUrl() const { return baseUrl_; }

    void setTokens(const QString &accessToken, const QString &refreshToken);
    void clearTokens();
    QString accessToken() const { return accessToken_; }
    QString refreshToken() const { return refreshToken_; }

    static QString currentPlatformTag();
    static QString localizedErrorMessage(const AccountApiStatus &status);

    void fetchMeta(std::function<void(const AccountMetaResult &)> done);
    void sendCode(const QString &email, const QString &purpose,
                  std::function<void(const AccountSendCodeResult &)> done);
    void prelogin(const QString &email, std::function<void(const AccountPreloginResult &)> done);
    void registerAccount(const QString &email, const QString &code, const PreloginKdfParams &kdf,
                         const QByteArray &authVerifier, const QByteArray &cfgKeyEnvelope, uint32_t cfgKeyEpoch,
                         const AccountDevicePayload &device, bool keepSignedIn,
                         std::function<void(const AccountAuthResult &)> done);
    void login(const QString &email, const QByteArray &authVerifier, const AccountDevicePayload &device,
               bool keepSignedIn, std::function<void(const AccountAuthResult &)> done);
    void refreshTokens(std::function<void(const AccountApiStatus &)> done);
    void logout(std::function<void(const AccountApiStatus &)> done);
    void verifyResetCode(const QString &email, const QString &code,
                         std::function<void(const AccountResetVerifyResult &)> done);
    void commitResetPassword(const QString &email, const QString &resetTicket, const PreloginKdfParams &kdf,
                             const QByteArray &authVerifier, const QByteArray &cfgKeyEnvelope,
                             const AccountDevicePayload &device, bool keepSignedIn,
                             std::function<void(const AccountAuthResult &)> done);
    void changePassword(const QByteArray &authVerifierOld, const PreloginKdfParams &kdfNew,
                        const QByteArray &authVerifierNew, const QByteArray &cfgKeyEnvelopeNew,
                        std::function<void(const AccountChangePasswordResult &)> done);
    void listDevices(std::function<void(const AccountDevicesResult &)> done);
    void removeDevice(const QString &deviceId, std::function<void(const AccountApiStatus &)> done);

    // D1-02 device sync transport
    void pullSyncDevices(uint64_t sinceSeq, int limit, std::function<void(const SyncDevicesPullResult &)> done);
    void putSyncDevice(const SyncDevicePutRequest &req, std::function<void(const SyncDevicePutResult &)> done);

    // D1-03 secrets sync transport
    void getSecretsEnvelope(std::function<void(const SecretsEnvelopeResponse &)> done);
    void putSecretsEnvelope(const SecretsEnvelopePutRequest &req,
                            std::function<void(const SecretsEnvelopePutResult &)> done);
    void pullSyncSecrets(uint64_t sinceSeq, int limit, std::function<void(const SecretsPullResult &)> done);
    void putSyncSecret(const SyncSecretPutRequest &req, std::function<void(const SyncSecretPutResult &)> done);
    void clearCloudSecrets(const QByteArray &authVerifier, std::function<void(const AccountApiStatus &)> done);

    // X-03 settings sync & key rotation transport
    void getSyncSettings(SettingsCategory category, std::function<void(const SyncSettingResult &)> done);
    void putSyncSettings(SettingsCategory category, const SyncSettingPutRequest &req,
                         std::function<void(const SyncSettingPutResult &)> done);
    void rotateCfgKey(const RotateCfgKeyRequest &req, std::function<void(const RotateCfgKeyResult &)> done);
    void probeAccountMetaWithProxy(const DesktopOptions &candidateOptions, int timeoutMs,
                                   std::function<void(bool reachable)> done);

    // Generic authenticated JSON transport shared with D1-02 / D1-03 / X-03 sync engines.
    using JsonCallback = std::function<void(const AccountApiStatus &, const QJsonObject &)>;
    void authedGetJson(const QString &path, JsonCallback done);
    void authedPostJson(const QString &path, const QJsonObject &body, JsonCallback done, int timeoutMs = 10000);
    void authedPutJson(const QString &path, const QJsonObject &body, JsonCallback done);
    void authedDeleteJson(const QString &path, const QJsonObject &body, JsonCallback done);

signals:
    void tokensUpdated(const QString &accessToken, const QString &refreshToken);
    void sessionInvalidated(const QString &reasonCode);

private:
    void connectProxyAuthentication(QNetworkAccessManager *nam);
    static QJsonObject kdfToJson(const PreloginKdfParams &kdf);
    static QJsonObject deviceToJson(const AccountDevicePayload &device);
    static AccountAuthResult parseAuthResponse(const AccountApiStatus &status, const QJsonObject &obj);

    void sendJsonRequest(const QByteArray &method, const QString &path, const QJsonObject &body, bool authenticated,
                         bool retriedAfterRefresh, int timeoutMs, JsonCallback done);
    void enqueueRefreshAndReplay(std::function<void()> retryAction, JsonCallback failCallback);
    AccountApiStatus buildStatusFromReply(int httpStatus, QNetworkReply::NetworkError netErr, const QString &errStr,
                                          bool tlsFailed, const QByteArray &rawBody, QJsonObject &parsedObj) const;

    QNetworkAccessManager nam_;
    QString baseUrl_;
    QString configError_;
    QString proxyError_;
    std::function<QByteArray()> proxyPasswordProvider_;
    bool allowInsecureTls_ = false;
    QString accessToken_;
    QString refreshToken_;
    bool refreshInFlight_ = false;
    QList<std::function<void(bool refreshed, const AccountApiStatus &refreshStatus)>> refreshWaiters_;
};

} // namespace ashdesk
