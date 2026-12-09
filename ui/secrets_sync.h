#pragma once

#include "account_client.h"
#include "account_session_store.h"
#include "credential_vault.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>
#include <cstdint>
#include <functional>
#include <optional>

namespace ashdesk {

enum class SecretItemKind {
    FixedPassword = 0,
    ProxyPassword = 1,
    Psk = 2,
};

struct DecryptedSecretPayload {
    QString itemKey;
    SecretItemKind kind = SecretItemKind::FixedPassword;
    QString targetKey;
    QByteArray secret;
    QJsonObject meta;
    qint64 updatedAtMs = 0;
    bool deleted = false;
};

class SecretsSyncEngine final : public QObject {
    Q_OBJECT
public:
    explicit SecretsSyncEngine(CredentialVault &vault, AccountClient &client, QObject *parent = nullptr);

    void setSessionContext(const AccountSessionData *session, bool syncSecretsEnabled, bool autoSyncEnabled = true);
    void setAutoSyncEnabled(bool autoSyncEnabled);
    void clearSessionContext(bool purgeCloudSyncedEntries);
    void setUnlockedKey(QByteArrayView secKey32, uint32_t secKeyEpoch, bool persistToCache = true);
    void clearRuntimeKey();
    void applyCloudSecretsCleared();

    bool isUnlocked() const;
    bool isSyncEnabled() const { return syncEnabled_; }
    uint32_t secKeyEpoch() const { return secKeyEpoch_; }
    QByteArray runtimeSecKey() const { return secKey_; }
    QString accountId() const { return session_ ? session_->accountId : QString(); }
    QString accountEmail() const { return session_ ? session_->email : QString(); }

    // Async disk PSK detector/reader (e.g. runs --psk-show when psk.dpapi exists on disk without a vault entry).
    using LocalPskFetcher = std::function<void(std::function<void(bool hasDiskPsk, std::optional<QByteArray> pskRaw)> done)>;
    void setLocalPskFetcher(LocalPskFetcher fetcher);

    // Trigger interactive enable check (checks GET /api/v1/sync/secrets/envelope before toggling ON).
    void beginInteractiveEnable();
    void syncNow();

    void resolvePskConflictKeepLocal(const QByteArray &localPskRaw, uint64_t remoteVersion);
    void resolvePskConflictUseCloud(const QByteArray &cloudPskRaw, uint64_t remoteVersion);

    QList<SyncSecretItem> buildRotatedItems(QByteArrayView newSecKey32, uint32_t newEpoch) const;

    // Crypto primitives & envelope/AAD helpers exposed for unit tests and recovery rotation.
    static SecretItemKind kindFromItemKey(const QString &itemKey);
    static QString targetKeyFromItemKey(const QString &itemKey);
    static QByteArray deriveSecretIdKey(QByteArrayView secKey32);
    static QByteArray computeSecretIdRaw(QByteArrayView secKey32, const QString &itemKey);
    static QString computeSecretIdHex(QByteArrayView secKey32, const QString &itemKey);
    static QByteArray buildSecretItemAad(const QString &accountId, QByteArrayView secretIdRaw16, uint32_t secKeyEpoch,
                                         uint64_t version, bool deleted);
    static QByteArray padSecretPlaintext256(const QByteArray &jsonBytes);
    static QByteArray sealSecretEntryCiphertext(const SecretEntry &entry, bool deleted, const QString &accountId,
                                                QByteArrayView secKey32, uint32_t secKeyEpoch, uint64_t targetVersion);
    static std::optional<DecryptedSecretPayload> openAndVerifySecretItem(const SyncSecretItem &item,
                                                                         const QString &accountId,
                                                                         QByteArrayView secKey32,
                                                                         bool *antiTamperRejected = nullptr);

signals:
    void syncStarted();
    void syncFinished(bool clean);
    void syncError(const QString &text);
    void syncStatusNotice(const QString &text);

    void interactiveEnableReady();
    void setupPassphraseRequired(uint32_t currentEpoch);
    void unlockPassphraseRequired(const SecretsEnvelopeResponse &envelope, bool epochChanged);
    void cloudSecretsClearedRemote();

    void cloudProxyPasswordReceived(const QByteArray &secretUtf8);
    void cloudProxyPasswordDeleted();
    void cloudPskReceived(const QByteArray &pskRaw);
    void pskConflictDetected(const QByteArray &localPskRaw, const QByteArray &cloudPskRaw, uint64_t remoteVersion);

private:
    struct PendingPushOp {
        bool deleted = false;
        bool retriedTombstoneCas = false;
        std::optional<uint64_t> baseVersionOverride;
        SecretEntry entry;
        QString itemKey;
    };

    void runPullPage(uint64_t sinceSeq);
    void beginPushQueue();
    void pushNextOp();
    void finishSyncCycle(bool clean);
    bool applyPulledItem(const SyncSecretItem &item);

    CredentialVault &vault_;
    AccountClient &client_;
    std::optional<AccountSessionData> session_;
    bool syncEnabled_ = false;
    bool autoSyncEnabled_ = true;
    QByteArray secKey_;
    uint32_t secKeyEpoch_ = 0;

    bool syncInFlight_ = false;
    bool syncPendingAgain_ = false;
    bool enableCheckInFlight_ = false;
    bool diskHasPsk_ = false;
    std::optional<QByteArray> diskPskRaw_;
    QHash<QString, uint64_t> knownCloudVersions_;
    QHash<QString, QString> tombstoneMutationIds_;
    QList<PendingPushOp> pushQueue_;
    QTimer autoSyncDebounceTimer_;
    LocalPskFetcher localPskFetcher_;
    uint64_t sessionGeneration_ = 0;
    uint64_t syncGeneration_ = 0;
};

} // namespace ashdesk
