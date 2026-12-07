#pragma once

#include "account_client.h"
#include "account_session_store.h"
#include "credential_vault.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>
#include <cstdint>
#include <functional>
#include <optional>

namespace ashdesk {

struct DecryptedSecretPayload {
    QString itemKey;
    SecretEntry::Kind kind = SecretEntry::Kind::FixedPassword;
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

    void setLocalPskReader(std::function<std::optional<QByteArray>()> reader);

    // Trigger interactive enable check (checks GET /api/v1/sync/secrets/envelope before toggling ON).
    void beginInteractiveEnable();
    void syncNow();

    void resolvePskConflictKeepLocal(const QByteArray &localPskRaw, uint64_t remoteVersion);
    void resolvePskConflictUseCloud(const QByteArray &cloudPskRaw, uint64_t remoteVersion);

    QList<SyncSecretItem> buildRotatedItems(QByteArrayView newSecKey32, uint32_t newEpoch) const;

    // Crypto primitives & envelope/AAD helpers exposed for unit tests and recovery rotation.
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
    void setupPassphraseRequired();
    void unlockPassphraseRequired(const SecretsEnvelopeResponse &envelope, bool epochChanged);
    void cloudSecretsClearedRemote();

    void cloudProxyPasswordReceived(const QByteArray &secretUtf8);
    void cloudProxyPasswordDeleted();
    void cloudPskReceived(const QByteArray &pskRaw);
    void pskConflictDetected(const QByteArray &localPskRaw, const QByteArray &cloudPskRaw, uint64_t remoteVersion);

private:
    struct PendingPushOp {
        bool deleted = false;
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
    QList<PendingPushOp> pushQueue_;
    QTimer autoSyncDebounceTimer_;
    std::function<std::optional<QByteArray>()> localPskReader_;
};

} // namespace ashdesk
