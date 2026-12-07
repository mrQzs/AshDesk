#pragma once

#include "account_client.h"
#include "account_session_store.h"
#include "device_book.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <functional>
#include <optional>

class QTimer;

namespace ashdesk {

inline constexpr const char *kDeviceGroupsSyncKey = "__device_groups__";

struct DecryptedDevicePayload {
    int schemaVersion = 1;
    bool higherSchema = false;
    bool deleted = false;
    QString key;
    QString connectTarget;
    QString customName;
    QString remoteName;
    QString group;
    bool favorite = false;
    qint64 lastConnectedAt = 0;
    QString macAddress;
    QString broadcastAddr;
    bool peerWakeAllowed = false;
    qint64 updatedAtMs = 0;
    QString byDeviceId;
    QString byDeviceName;
    QStringList groups;
    QByteArray rawJson;

    uint64_t version = 0;
    uint32_t keyEpoch = 0;
    uint64_t syncSeq = 0;

    DeviceRecord::SyncBaseSnapshot toSyncBase() const {
        return {customName, group, favorite, macAddress, broadcastAddr, peerWakeAllowed};
    }
};

struct DeviceSyncConflict {
    QString key;
    QString displayTarget;
    QString remoteDeviceName;
    qint64 localUpdatedAtMs = 0;
    qint64 remoteUpdatedAtMs = 0;
    bool localDeleted = false;
    bool remoteDeleted = false;
    DeviceRecord localRecord;
    QStringList localGroups;
    DecryptedDevicePayload remotePayload;
    QStringList changedFields;
};

struct RotatedDeviceSlot {
    QByteArray recordIdRaw;
    QString recordIdHex;
    bool deleted = false;
    QByteArray ciphertext;
};

struct DeviceRotationBundle {
    uint64_t baseDevSyncSeq = 0;
    uint32_t targetEpoch = 0;
    QList<RotatedDeviceSlot> entries;
};

class DeviceSyncEngine final : public QObject {
    Q_OBJECT
public:
    explicit DeviceSyncEngine(DeviceBook &book, AccountClient &client, QObject *parent = nullptr);
    ~DeviceSyncEngine() override;

    void setSettings(QSettings *settings);
    void setLocalDeviceMeta(const QString &deviceId, const QString &deviceName);
    void setSessionContext(const AccountSessionData *session, bool syncDevicesEnabled);
    void clearSessionContext();

    void scheduleDebouncedPush();
    void syncNow();
    void syncFullForRotation(const AccountSessionData &session, std::function<void(bool clean)> done);
    bool isSyncing() const { return syncing_; }

    const QList<DeviceSyncConflict> &conflicts() const { return conflicts_; }
    void resolveConflictsUseLocal(const QStringList &keys);
    void resolveConflictsUseRemote(const QStringList &keys);
    void deferConflicts();

    std::optional<DeviceRotationBundle> reencryptAllForKeyRotation(const QByteArray &newCfgKey, uint32_t newEpoch) const;

    // Deterministic wire/crypto helpers exposed for testing and X-03 rotation
    static QByteArray accountIdBytes16(const QString &accountId);
    static QByteArray computeRecordIdRaw(QByteArrayView kCfg, const QString &key);
    static QByteArray buildDeviceAad59(const QString &accountId, QByteArrayView recordIdRaw16, uint32_t keyEpoch,
                                       uint64_t targetVersion, bool deleted);
    static QByteArray padPlaintext512(const QByteArray &jsonUtf8);
    static QJsonObject serializeRecordPlaintext(const DeviceRecord &rec, const QString &deviceId,
                                                const QString &deviceName);
    static QJsonObject serializeTombstonePlaintext(const QString &key, qint64 updatedAtMs, const QString &deviceId,
                                                   const QString &deviceName);
    static QJsonObject serializeGroupsPlaintext(const QStringList &groups, qint64 updatedAtMs, const QString &deviceId,
                                                const QString &deviceName);
    static QByteArray encryptDevicePayload(QByteArrayView kCfg, const QString &accountId, QByteArrayView recordIdRaw16,
                                           uint32_t keyEpoch, uint64_t targetVersion, bool deleted,
                                           const QJsonObject &plainObj);
    static std::optional<DecryptedDevicePayload> decryptDeviceItem(QByteArrayView kCfg, const QString &accountId,
                                                                   const SyncDeviceItem &item);

signals:
    void syncStarted();
    void syncFinished(bool clean);
    void syncStatusNotice(const QString &text);
    void syncError(const QString &text);
    void autoMergedNotice(const QString &deviceDisplayName);
    void conflictsChanged();
    void epochMismatchDetected(uint32_t serverEpoch);
    void epochMismatchWithEnvelopeDetected(uint32_t serverEpoch, const QByteArray &cfgKeyEnvelope);

private:
    struct CachedTombstone {
        QString key;
        qint64 updatedAtMs = 0;
        QString byDeviceId;
        QString byDeviceName;
    };

    struct PushTask {
        enum class Kind { Record, Tombstone, Groups };
        Kind kind = Kind::Record;
        QString key;
    };

    void startPull(uint64_t sinceSeq, bool fullPull);
    void finishPull(uint64_t newSeq, bool fullPull, const QSet<QString> &seenKeys);
    void startPushQueue();
    void pushNext();
    void finishSyncCycle(bool clean);
    void scheduleBackoffRetry();
    void saveBookIfBound();

    void reconcileRemoteDevice(const SyncDeviceItem &rawItem, const DecryptedDevicePayload &remote, bool isFullPull);
    void reconcileRemoteGroups(const DecryptedDevicePayload &remote);
    void addOrReplaceConflict(DeviceSyncConflict conflict);
    void removeConflictByKey(const QString &key);
    bool hasConflictForKey(const QString &key) const;

    static QString conflictTargetLabel(const DeviceRecord *local, const DecryptedDevicePayload *remote,
                                       const QString &key);

    DeviceBook &book_;
    AccountClient &client_;
    QSettings *settings_ = nullptr;
    QString deviceId_;
    QString deviceName_;

    bool enabled_ = false;
    QString accountId_;
    QByteArray kCfg_;
    uint32_t cfgKeyEpoch_ = 0;

    bool syncing_ = false;
    bool pendingResync_ = false;
    bool pendingRotationResync_ = false;
    int backoffStep_ = 0;
    QTimer *debounceTimer_ = nullptr;
    QTimer *backoffTimer_ = nullptr;

    QList<DeviceSyncConflict> conflicts_;
    QHash<QString, CachedTombstone> cachedLiveTombstones_;
    QList<PushTask> pushQueue_;
    bool higherSchemaReadOnlyNotified_ = false;
    bool realignAttempted_ = false;
    bool bypassRollbackGateOnce_ = false;
    std::optional<bool> restoreEnabledAfterRotation_;
    QList<std::function<void(bool)>> rotationWaiters_;
};

} // namespace ashdesk
