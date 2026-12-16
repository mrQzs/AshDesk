#pragma once

#include "desktop_options.h"

#include <QDateTime>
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

class DeviceBook;

inline constexpr qsizetype kMaxGroupNameLength = 20;
inline constexpr int kMaxDeviceAliasLen = 64;   // 自定义名字、标签：UTF-16 单元，按字形边界截（capAtGrapheme）
inline constexpr qsizetype kMaxDeviceGroups = 64;
inline constexpr qsizetype kMaxRecentTransient = 12;
inline constexpr int kRevokeTimeoutMs = 10000;

// 截到 maxUnits 个 UTF-16 单元以内的最后一个字形边界：表情、国旗、ZWJ 组合表情不截开（按单元截会留下半个）
QString capAtGrapheme(const QString &text, qsizetype maxUnits);

struct PairedState {
    QString id;              // 32-char hex dev_id (engine devices.dpapi)
    QString engineName;      // self-reported machine name in engine store
    uint8_t permsMask = 0;   // 8-bit permission mask (D3-01)
    qint64 pairedAt = 0;
    bool temp = false;
    qint64 expiresUnix = 0;  // D7-01 (0 = never expires)
    bool skipTotp = false;   // A4-02 / D7-01

    bool operator==(const PairedState &other) const {
        return id == other.id && engineName == other.engineName && permsMask == other.permsMask &&
               pairedAt == other.pairedAt && temp == other.temp && expiresUnix == other.expiresUnix &&
               skipTotp == other.skipTotp;
    }
    bool operator!=(const PairedState &other) const { return !(*this == other); }
};

struct DeviceRecord {
    QString key;             // "482113905" | "192.168.1.23:44100" | "[2001:db8::1]:44100" | "dev:<32hex>"
    QString connectTarget;   // 9-digit code or canonical endpoint; empty for pure inbound "dev:<32hex>"
    QString customName;      // user alias; falls back to remoteName -> paired.engineName -> displayId()
    QString remoteName;      // peer machine name from LAN discovery / direct probe / session
    QString group;           // D-4 single group per device; "" = ungrouped
    bool favorite = false;
    bool addedManually = false;
    qint64 lastConnectedAt = 0;
    qint64 lastSeenOnlineAt = 0; // shared with H5-01

    QString pairedId;        // bound 32-char hex dev_id (optional)

    // Reserved for Batch 09 D6-01 (Wake-on-LAN); only read/written by D6-01
    QString macAddress;
    QString broadcastAddr;
    bool peerWakeAllowed = false;

    // D1-02 cloud sync tracking metadata
    enum DirtyBit : uint8_t {
        kDirtyName = 1u << 0,
        kDirtyGroup = 1u << 1,
        kDirtyFavorite = 1u << 2,
        kDirtyWake = 1u << 3,
        kDirtyPresence = 1u << 4,
    };
    struct SyncBaseSnapshot {
        QString customName;
        QString group;
        bool favorite = false;
        QString macAddress;
        QString broadcastAddr;
        bool peerWakeAllowed = false;
    };
    qint64 updatedAt = 0;
    quint64 syncVersion = 0;
    quint32 syncKeyEpoch = 0;
    uint8_t dirtyMask = 0;
    QString pendingMutationId;
    bool readOnlyHigherSchema = false;
    QByteArray rawRemoteJson;
    SyncBaseSnapshot syncBase;

    // Runtime overlay from engine devices.dpapi (never written to QSettings)
    std::optional<PairedState> paired;

    void markDirty(uint8_t bits, qint64 nowMs = QDateTime::currentMSecsSinceEpoch());
    void clearSyncDirty();
    SyncBaseSnapshot currentSyncFields() const {
        return {customName, group, favorite, macAddress, broadcastAddr, peerWakeAllowed};
    }

    bool isInboundOnly() const { return connectTarget.isEmpty() && key.startsWith(QLatin1String("dev:")); }
    bool isPaired() const { return paired.has_value(); }
    bool canWake() const {
        return !connectTarget.isEmpty() && peerWakeAllowed && isValidMacAddress(macAddress);
    }
    bool hasExplicitEntry() const {
        return addedManually || favorite || lastConnectedAt > 0 || paired.has_value();
    }
    bool hasPersistentIdentity() const {
        return favorite || addedManually || !customName.isEmpty() || !group.isEmpty() || lastConnectedAt > 0 ||
               !pairedId.isEmpty();
    }
    QString displayId() const;
    QString displayName() const;
    // 最近连接（首页列表、地址栏的历史）的标题：有自定义标签用标签，没有就是设备代码或地址；
    // 只连进来过的已配对设备两样都没有（displayId 是固定的「已配对设备」），用对方的机器名
    QString labelOrId() const {
        if (!customName.isEmpty()) return customName;
        return isInboundOnly() ? displayName() : displayId();
    }
    // 标题下面那行：有标签时是设备代码或地址（只连进来过的是机器名，不知道机器名时是「已配对设备」）；没有时是对方的机器名。
    // 和标题一样（标签填的就是机器名）或不知道就空
    QString labelDetail() const;
    int gradientSlot() const;
};

struct NormalizedDeviceKey {
    bool valid = false;
    bool isCode = false;
    QString key;
    QString connectTarget;
};

// Pure key normalization implementing D-4:
// - 9-digit device codes (including spaces/hyphens/full-width digits or "<code>@<signal>") normalize to 9 digits.
// - Pure digit strings not forming a 9-digit code return valid=false (never forwarded to QUrl/decimal IPv4).
// - Direct host / host:port / bare IPv6 / [IPv6]:port normalize to lowercase host:port via parseEndpoint.
NormalizedDeviceKey normalizeDeviceKey(const QString &raw, int defaultPort = 44100);

struct AddTargetValidation {
    bool valid = false;
    bool isCode = false;
    QString key;            // "482113905" or lowercase "host:port" / "[ipv6]:port"
    QString connectTarget;  // "482113905" or "host:port" / "[ipv6]:port"
    QString defaultName;    // "482 113 905", bare host, or "[ipv6]:port"
    QString error;          // empty when valid or raw.trimmed().isEmpty()
};

// DS-24 validation for Add Device (9-digit code before endpoint/decimal-IPv4, bare IPv6, bracketed IPv6-only,
// 1..65535 port diagnostics, and explicit-entry duplicate check).
AddTargetValidation validateAddDeviceTarget(const QString &raw, int defaultPort, const DeviceBook &book);

// Search predicate ignoring whitespace and hyphens, case-insensitive across display name, custom/remote/engine names,
// canonical key, displayId, and connectTarget.
bool matchesDeviceSearch(const DeviceRecord &record, const QString &query);

struct GroupValidation {
    bool valid = false;
    bool empty = false;
    QString normalized;
    QString error;
};

struct GroupFilterState {
    enum class Kind { All, Ungrouped, Named };
    Kind kind = Kind::All;
    QString groupName;

    bool isAll() const { return kind == Kind::All; }
    bool isUngrouped() const { return kind == Kind::Ungrouped; }
    bool matches(const DeviceRecord &record) const;
    QString buttonText() const;
    void onGroupRenamed(const QString &oldName, const QString &newName);
    void onGroupDeleted(const QString &deletedName);
};

enum class BookTab {
    HomeRecent,
    HomeFavorites,
    DevicesAll,
    DevicesFavorites,
    DevicesPaired,
};

// Unified device address book implementing D-4 (one record per device, one group per device),
// engine paired-table merging with dev:<32hex> inbound fallback, 12-entry transient eviction protection,
// legacy v1/v2 migration helper, and deviceBookBackup crash-safe QSettings persistence.
class DeviceBook final : public QObject {
    Q_OBJECT
public:
    explicit DeviceBook(QObject *parent = nullptr);

    const QList<DeviceRecord> &records() const { return records_; }
    const DeviceRecord *findByKey(const QString &key) const;
    DeviceRecord *findMutableByKey(const QString &key);
    const DeviceRecord *findByPairedId(const QString &pairedId) const;
    bool containsKey(const QString &key) const;
    bool hasExplicitEntry(const QString &key) const;

    const QStringList &groups() const { return groups_; }
    int groupMemberCount(const QString &groupName) const;

    QList<DeviceRecord> query(BookTab tab, const GroupFilterState &groupFilter = {}, const QString &searchQuery = {}) const;

    // Mutations
    QString rememberConnect(const QString &rawTarget, int defaultPort, qint64 nowUnix = QDateTime::currentSecsSinceEpoch());
    QString upsertManual(const QString &rawTarget, int defaultPort, const QString &customName, const QString &group);
    QString addFromLan(const QString &code, const QString &ipPort, const QString &machineName, int defaultPort = 44100);
    bool setFavorite(const QString &key, bool favorite);
    bool renameAndGroup(const QString &key, const QString &customName, const QString &group);
    // 从最近连接里拿掉（只清时间，不标同步：时间按两边较大的合并，推上去也抹不掉别处的）
    bool clearLastConnected(const QString &key);
    bool updateOnlineState(const QString &key, bool online, const QString &remoteName,
                           qint64 nowUnix = QDateTime::currentSecsSinceEpoch());
    bool updateWakeInfo(const QString &key, bool wakeAllowed, const QString &macAddress, const QString &subnetCidr);
    bool bindPairedId(const QString &key, const QString &pairedId);
    bool clearPairedBinding(const QString &key);
    bool removeRecord(const QString &key);

    // Engine devices.dpapi overlay
    void applyEnginePaired(const QList<PairedState> &engineList);

    // D1-02 cloud sync ledger & record helpers
    struct PendingTombstone {
        QString key;
        quint64 syncVersion = 0;
        quint32 syncKeyEpoch = 0;
        qint64 updatedAt = 0;
        QString pendingMutationId;
    };

    const QString &syncedAccountId() const { return syncedAccountId_; }
    quint64 localDeviceSyncSeq() const { return localDeviceSyncSeq_; }
    quint32 localAccountCfgEpoch() const { return localAccountCfgEpoch_; }
    quint64 groupsSyncVersion() const { return groupsSyncVersion_; }
    quint32 groupsKeyEpoch() const { return groupsKeyEpoch_; }
    bool groupsDirty() const { return groupsDirty_; }
    const QString &groupsMutationId() const { return groupsMutationId_; }
    qint64 groupsUpdatedAt() const { return groupsUpdatedAt_; }
    const QStringList &baseGroups() const { return baseGroups_; }
    const QList<PendingTombstone> &pendingTombstones() const { return pendingTombstones_; }

    void setSyncCursor(quint64 seq, quint32 epoch);
    bool bindSyncedAccount(const QString &accountId);
    void resetSyncVersionOnly();
    void markGroupsSynced(const QStringList &syncedGroups, quint64 version, quint32 epoch);
    void applySyncedGroups(const QStringList &remoteGroups, quint64 version, quint32 epoch);
    void setGroupsDirtyWithNewMutation(qint64 nowMs = QDateTime::currentMSecsSinceEpoch());
    void upsertSyncedRecord(const DeviceRecord &record);
    bool removeSyncedRecord(const QString &key);
    void removePendingTombstone(const QString &key);
    void addOrUpdatePendingTombstone(const PendingTombstone &tombstone);

    // Group validation and CRUD (locates by exact name rather than mutable index)
    GroupValidation validateGroupName(const QString &draft, const QString &editingOrig = {}) const;
    bool addGroup(const QString &name, QString *errorOut = nullptr);
    bool renameGroup(const QString &oldName, const QString &newName, QString *errorOut = nullptr);
    bool deleteGroup(const QString &name);

    // Legacy v1/v2 reader (does not bump kSettingsVersion or delete legacy keys; Step 4 hooks this into upgradeSettings)
    void migrateFromLegacy(QSettings &settings, int defaultPort = 44100,
                           qint64 nowUnix = QDateTime::currentSecsSinceEpoch());

    // Backup-first persistence (writes deviceBookBackup/deviceGroupsBackup before primary, restores if primary is empty or shorter than the backup)
    bool load(QSettings &settings);
    bool save(QSettings &settings, QString *errorOut = nullptr) const;
    void clear();

signals:
    void changed();
    void groupsChanged();
    void groupRenamed(const QString &oldName, const QString &newName);
    void groupDeleted(const QString &deletedName);
    void syncMutationOccurred();

private:
    static bool isReservedUngroupedName(const QString &trimmed);
    static QString normalizePairedHex(const QString &pairedId);
    void trimTransientRecent();
    bool ensureGroupRegistered(const QString &groupName);

    QList<DeviceRecord> records_;
    QStringList groups_;
    QString syncedAccountId_;
    quint64 localDeviceSyncSeq_ = 0;
    quint32 localAccountCfgEpoch_ = 0;
    quint64 groupsSyncVersion_ = 0;
    quint32 groupsKeyEpoch_ = 0;
    bool groupsDirty_ = false;
    QString groupsMutationId_;
    qint64 groupsUpdatedAt_ = 0;
    QStringList baseGroups_;
    QList<PendingTombstone> pendingTombstones_;
};

// Fail-closed async revoke transaction coordinator (UI-D2/D4 & D1-01):
// - Rejects immediately if system service is restarting its agent (attached && serviceAgent == "0").
// - Enforces a hard timeout (default 10000 ms) so rows never stay locked indefinitely.
// - Commits removal/unbind to DeviceBook ONLY on confirmed ok=1 or error=none; fails closed on error=store/timeout.
class PairedRevokeGuard final : public QObject {
    Q_OBJECT
public:
    struct Transport {
        std::function<bool()> isServiceAttached;
        std::function<QString()> serviceAgent;
        std::function<bool()> isHostBusy;
        std::function<bool(const QString &command)> sendHostCommand;
        std::function<void(const QStringList &args, std::function<void(int exitCode, const QString &error)> done)> runHostTool;
    };

    using Callback = std::function<void(bool ok, const QString &code, const QString &message)>;

    explicit PairedRevokeGuard(DeviceBook *book, Transport transport, QObject *parent = nullptr);

    bool isRevoking(const QString &pairedId) const;
    void revokePairedAsync(const QString &recordKey, const QString &pairedId, bool removeRecordOnSuccess, Callback done,
                           int timeoutMs = kRevokeTimeoutMs);
    void onHostRevokedReply(const QString &pairedId, bool ok, const QString &error);
    void cancelAll();

signals:
    void pendingChanged(const QString &recordKey, bool busy);

private:
    struct PendingRequest {
        quint64 token = 0;
        QString recordKey;
        QString pairedId;
        bool removeOnSuccess = false;
        Callback callback;
        QTimer *timer = nullptr;
    };

    void finishRequest(quint64 token, bool ok, const QString &code, const QString &message);

    DeviceBook *book_ = nullptr;
    Transport transport_;
    quint64 nextToken_ = 1;
    QList<PendingRequest> pending_;
};

} // namespace ashdesk
