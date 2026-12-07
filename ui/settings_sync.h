#pragma once

#include "account_client.h"
#include "account_session_store.h"
#include "desktop_options.h"
#include "settings_sync_codec.h"
#include "sync_conflict_dialog.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QTimer>
#include <cstdint>
#include <functional>
#include <optional>

namespace ashdesk {

struct SettingsSyncConflictState {
    SettingsCategory category = SettingsCategory::Basic;
    uint64_t remoteVersion = 0;
    uint32_t remoteEpoch = 0;
    QString remoteDeviceName;
    qint64 remoteUpdatedAtMs = 0;
    QJsonObject remoteJson;
    QList<SettingsSettingConflict> items;
};

class SettingsSyncEngine final : public QObject {
    Q_OBJECT
public:
    explicit SettingsSyncEngine(AccountClient &client, QObject *parent = nullptr);
    ~SettingsSyncEngine() override;

    void setSettings(QSettings *settings);
    void setOptionsAccessors(std::function<DesktopOptions()> getter,
                             std::function<void(const DesktopOptions &)> applier);
    void setProxyPasswordAvailabilityCheck(std::function<bool()> checker);

    void setSessionContext(const AccountSessionData *session, bool syncBasic, bool syncAdvanced, bool autoSync);
    void setAutoSyncEnabled(bool autoSync);
    void setCategoriesEnabled(bool syncBasic, bool syncAdvanced);
    void clearSessionContext();

    void notifyLocalOptionsChanged();
    void syncNow();
    void syncOnceForRotation(std::function<void(bool clean)> onDone);
    void retryPendingProxyPreflight();

    bool isSyncing() const { return syncing_; }
    bool hasPendingConflict() const { return activeConflict_.has_value(); }
    const std::optional<SettingsSyncConflictState> &activeConflict() const { return activeConflict_; }
    QList<SyncConflictEntry> buildConflictDialogEntries() const;

    void resolveConflictUseLocal();
    void resolveConflictUseRemote();
    void deferConflict();

    bool hasPendingKeyRotation() const;
    void setPendingKeyRotation(bool pending);
    uint64_t syncedVersion(SettingsCategory category) const;
    QByteArray encryptForRotation(SettingsCategory category, QByteArrayView newKCfg32, uint32_t newEpoch) const;
    void commitKeyRotation(const QByteArray &newKCfg32, uint32_t newEpoch);

signals:
    void syncStarted();
    void syncFinished(bool clean);
    void syncError(const QString &text);
    void syncWarningNotice(const QString &text);
    void syncStatusNotice(const QString &text);
    void conflictsChanged();
    void sessionCfgKeyUpdated(const QByteArray &newKCfg, const QByteArray &newEnvelope, uint32_t newEpoch);

private:
    struct CategoryLedger {
        uint64_t syncVersion = 0;
        uint32_t syncKeyEpoch = 0;
        bool dirty = false;
        QString pendingMutationId;
        QJsonObject baseJson;
        QJsonObject unknownFields;
        bool readOnlyHigherSchema = false;
    };

    struct PendingProxyCandidate {
        int proxyType = 0;
        QString proxyAddress;
        QString proxyUsername;
    };

    CategoryLedger &ledgerRef(SettingsCategory cat);
    const CategoryLedger &ledgerRef(SettingsCategory cat) const;
    void loadLedgersFromSettings();
    void saveLedgerToSettings(SettingsCategory cat) const;

    void startCycle(bool forceForRotation);
    void runNextCategoryPull(int stepIdx, bool forceForRotation);
    void processRemoteRecord(SettingsCategory cat, const SyncSettingResult &res, bool forceForRotation,
                             std::function<void(bool ok)> done);
    void applyRemoteCategoryToOptions(SettingsCategory cat, const QJsonObject &json,
                                      std::function<void()> onDone);
    void runProxyPreflight(const PendingProxyCandidate &candidate, std::function<void()> onDone);
    void runNextCategoryPush(int stepIdx, bool forceForRotation);
    void finishCycle(bool clean);
    bool tryAcceptEnvelopeUpgrade(uint32_t newEpoch, const QByteArray &envelope);
    QJsonObject exportCurrentCategoryJson(SettingsCategory cat) const;
    void applyOptionsSilently(const DesktopOptions &opts);

    AccountClient &client_;
    QSettings *settings_ = nullptr;
    std::function<DesktopOptions()> optionsGetter_;
    std::function<void(const DesktopOptions &)> optionsApplier_;
    std::function<bool()> proxyPasswordReady_;

    QString accountId_;
    QByteArray kCfg_;
    QByteArray cfgWrapKey_;
    uint32_t cfgKeyEpoch_ = 0;
    bool syncBasicEnabled_ = true;
    bool syncAdvancedEnabled_ = true;
    bool autoSyncEnabled_ = true;

    CategoryLedger basicLedger_;
    CategoryLedger advancedLedger_;
    std::optional<SettingsSyncConflictState> activeConflict_;
    std::optional<PendingProxyCandidate> pendingProxyCandidate_;

    bool syncing_ = false;
    bool pendingResync_ = false;
    bool pendingRotationResync_ = false;
    bool applyingRemote_ = false;
    bool epochUpgradeInFlight_ = false;
    QTimer debounceTimer_;
    QList<std::function<void(bool)>> rotationWaiters_;
};

} // namespace ashdesk
