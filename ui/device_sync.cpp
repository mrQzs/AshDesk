#include "device_sync.h"

#include "e2ee_crypto.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <cstring>
#include <utility>

namespace ashdesk {
namespace {

constexpr int kDebounceMs = 1000;
constexpr int kBackoffDelaysMs[] = {2000, 5000, 15000, 60000};
constexpr int kPullPageLimit = 256;

bool sameWake(const DeviceRecord::SyncBaseSnapshot &a, const DeviceRecord::SyncBaseSnapshot &b) {
    return a.macAddress == b.macAddress && a.broadcastAddr == b.broadcastAddr &&
           a.peerWakeAllowed == b.peerWakeAllowed;
}

bool sameAllUserFields(const DeviceRecord::SyncBaseSnapshot &a, const DeviceRecord::SyncBaseSnapshot &b) {
    return a.customName == b.customName && a.group == b.group && a.favorite == b.favorite && sameWake(a, b);
}

QString effectiveByDeviceName(const DecryptedDevicePayload &remote) {
    if (!remote.byDeviceName.trimmed().isEmpty()) return remote.byDeviceName.trimmed();
    return DeviceSyncEngine::tr("另一台设备");
}

} // namespace

DeviceSyncEngine::DeviceSyncEngine(DeviceBook &book, AccountClient &client, QObject *parent)
    : QObject(parent), book_(book), client_(client) {
    debounceTimer_ = new QTimer(this);
    debounceTimer_->setSingleShot(true);
    debounceTimer_->setInterval(kDebounceMs);
    connect(debounceTimer_, &QTimer::timeout, this, &DeviceSyncEngine::syncNow);

    backoffTimer_ = new QTimer(this);
    backoffTimer_->setSingleShot(true);
    connect(backoffTimer_, &QTimer::timeout, this, &DeviceSyncEngine::syncNow);

    connect(&book_, &DeviceBook::syncMutationOccurred, this, &DeviceSyncEngine::scheduleDebouncedPush);
}

DeviceSyncEngine::~DeviceSyncEngine() { secureWipe(kCfg_); }

void DeviceSyncEngine::setSettings(QSettings *settings) { settings_ = settings; }

void DeviceSyncEngine::setLocalDeviceMeta(const QString &deviceId, const QString &deviceName) {
    deviceId_ = deviceId.trimmed();
    deviceName_ = deviceName.trimmed();
    if (deviceName_.isEmpty()) deviceName_ = QHostInfo::localHostName();
    if (deviceName_.isEmpty()) deviceName_ = QStringLiteral("AshDesk");
}

void DeviceSyncEngine::setSessionContext(const AccountSessionData *session, bool syncDevicesEnabled) {
    if (!session || session->accountId.isEmpty() || session->cachedCfgKey.size() != kAccountKeyBytes ||
        !syncDevicesEnabled) {
        clearSessionContext();
        return;
    }

    const bool accountChanged = (accountId_ != session->accountId);
    accountId_ = session->accountId;
    kCfg_ = session->cachedCfgKey;
    cfgKeyEpoch_ = session->cfgKeyEpoch;
    enabled_ = true;

    if (accountChanged) {
        conflicts_.clear();
        cachedLiveTombstones_.clear();
        emit conflictsChanged();
    }
    book_.bindSyncedAccount(accountId_);
    saveBookIfBound();
}

void DeviceSyncEngine::clearSessionContext() {
    std::optional<bool> savedRestoreEnabled;
    const auto waiters = std::exchange(rotationWaiters_, {});
    if (restoreEnabledAfterRotation_.has_value()) {
        savedRestoreEnabled = restoreEnabledAfterRotation_;
        restoreEnabledAfterRotation_.reset();
    }
    enabled_ = false;
    accountId_.clear();
    secureWipe(kCfg_);
    cfgKeyEpoch_ = 0;
    syncing_ = false;
    pendingResync_ = false;
    pendingRotationResync_ = false;
    backoffStep_ = 0;
    realignAttempted_ = false;
    bypassRollbackGateOnce_ = false;
    debounceTimer_->stop();
    backoffTimer_->stop();
    pushQueue_.clear();
    cachedLiveTombstones_.clear();
    if (!conflicts_.isEmpty()) {
        conflicts_.clear();
        emit conflictsChanged();
    }
    (void)savedRestoreEnabled;
    for (const auto &w : waiters) {
        if (w) w(false);
    }
}

void DeviceSyncEngine::scheduleDebouncedPush() {
    if (!enabled_) return;
    debounceTimer_->start();
}

void DeviceSyncEngine::syncNow() {
    if (!enabled_ || kCfg_.size() != kAccountKeyBytes) return;
    if (syncing_) {
        pendingResync_ = true;
        return;
    }
    debounceTimer_->stop();
    backoffTimer_->stop();
    syncing_ = true;
    higherSchemaReadOnlyNotified_ = false;
    realignAttempted_ = false;
    bypassRollbackGateOnce_ = false;
    emit syncStarted();

    const bool forceFull = (book_.localAccountCfgEpoch() != 0 && cfgKeyEpoch_ > book_.localAccountCfgEpoch()) ||
                           book_.localDeviceSyncSeq() == 0;
    const uint64_t startSeq = forceFull ? 0 : book_.localDeviceSyncSeq();
    startPull(startSeq, forceFull);
}

void DeviceSyncEngine::syncFullForRotation(const AccountSessionData &session, std::function<void(bool clean)> done) {
    if (session.accountId.isEmpty() || session.cachedCfgKey.size() != kAccountKeyBytes) {
        if (done) done(false);
        return;
    }
    if (!enabled_) {
        restoreEnabledAfterRotation_ = false;
        accountId_ = session.accountId;
        kCfg_ = session.cachedCfgKey;
        cfgKeyEpoch_ = session.cfgKeyEpoch;
        enabled_ = true;
        book_.bindSyncedAccount(accountId_);
    }
    if (done) rotationWaiters_.append(std::move(done));
    if (syncing_) {
        pendingRotationResync_ = true;
        return;
    }
    debounceTimer_->stop();
    backoffTimer_->stop();
    syncing_ = true;
    higherSchemaReadOnlyNotified_ = false;
    realignAttempted_ = false;
    bypassRollbackGateOnce_ = false;
    emit syncStarted();
    startPull(0, true);
}

void DeviceSyncEngine::startPull(uint64_t sinceSeq, bool fullPull) {
    if (!enabled_) {
        finishSyncCycle(false);
        return;
    }
    const auto seenKeys = std::make_shared<QSet<QString>>();
    const auto maxSeq = std::make_shared<uint64_t>(sinceSeq);

    auto fetchHolder = std::make_shared<std::function<void(uint64_t, bool)>>();
    QPointer<DeviceSyncEngine> self(this);

    *fetchHolder = [this, self, seenKeys, maxSeq, fetchHolder](uint64_t cursor, bool isFull) {
        client_.pullSyncDevices(cursor, kPullPageLimit,
                                [this, self, cursor, isFull, seenKeys, maxSeq,
                                 fetchHolder](const SyncDevicesPullResult &res) {
                                    if (!self || !enabled_) return;

                                    if (!res.status.ok) {
                                        if (res.status.httpStatus == 410 ||
                                            res.status.errorCode == QLatin1String("cursor_expired")) {
                                            seenKeys->clear();
                                            *maxSeq = 0;
                                            cachedLiveTombstones_.clear();
                                            (*fetchHolder)(0, true);
                                            return;
                                        }
                                        emit syncError(AccountClient::localizedErrorMessage(res.status));
                                        if (res.status.kind == AccountErrorKind::Network ||
                                            res.status.kind == AccountErrorKind::Timeout ||
                                            res.status.kind == AccountErrorKind::ServerUnavailable) {
                                            scheduleBackoffRetry();
                                        }
                                        finishSyncCycle(false);
                                        return;
                                    }

                                    if (res.cfgKeyEpoch > cfgKeyEpoch_ && res.cfgKeyEpoch > 0) {
                                        if (!res.currentCfgKeyEnvelope.isEmpty()) {
                                            emit epochMismatchWithEnvelopeDetected(res.cfgKeyEpoch,
                                                                                   res.currentCfgKeyEnvelope);
                                        }
                                        emit epochMismatchDetected(res.cfgKeyEpoch);
                                        finishSyncCycle(false);
                                        return;
                                    }

                                    *maxSeq = std::max(*maxSeq, res.serverSeq);
                                    for (const SyncDeviceItem &item : res.items) {
                                        *maxSeq = std::max(*maxSeq, item.syncSeq);
                                        if (item.keyEpoch != cfgKeyEpoch_) {
                                            emit syncError(tr("云端设备数据校验失败，未覆盖本机列表"));
                                            finishSyncCycle(false);
                                            return;
                                        }
                                        const std::optional<DecryptedDevicePayload> dec =
                                            decryptDeviceItem(kCfg_, accountId_, item);
                                        if (!dec.has_value()) {
                                            emit syncError(tr("云端设备数据校验失败，未覆盖本机列表"));
                                            finishSyncCycle(false);
                                            return;
                                        }
                                        if (dec->higherSchema && !higherSchemaReadOnlyNotified_) {
                                            higherSchemaReadOnlyNotified_ = true;
                                            emit syncStatusNotice(
                                                tr("有新版本 AshDesk 同步的设备记录，升级客户端后才能编辑"));
                                        }
                                        if (dec->key == QLatin1String(kDeviceGroupsSyncKey)) {
                                            reconcileRemoteGroups(*dec);
                                            continue;
                                        }
                                        seenKeys->insert(dec->key);
                                        if (dec->deleted) {
                                            cachedLiveTombstones_.insert(
                                                dec->key,
                                                {dec->key, dec->updatedAtMs, dec->byDeviceId, dec->byDeviceName});
                                        } else {
                                            cachedLiveTombstones_.remove(dec->key);
                                        }
                                        reconcileRemoteDevice(item, *dec, isFull);
                                    }

                                    if (res.hasMore && !res.items.isEmpty() && res.items.constLast().syncSeq > cursor) {
                                        (*fetchHolder)(res.items.constLast().syncSeq, isFull);
                                    } else {
                                        finishPull(*maxSeq, isFull, *seenKeys);
                                    }
                                });
    };

    if (fullPull) cachedLiveTombstones_.clear();
    (*fetchHolder)(sinceSeq, fullPull);
}

void DeviceSyncEngine::finishPull(uint64_t newSeq, bool fullPull, const QSet<QString> &seenKeys) {
    const bool realignReset = bypassRollbackGateOnce_;
    bypassRollbackGateOnce_ = false;
    if (fullPull) {
        const QList<DeviceRecord> currentRecords = book_.records();
        for (const DeviceRecord &rec : currentRecords) {
            if (rec.isInboundOnly() || rec.connectTarget.isEmpty()) continue;
            if (rec.syncVersion == 0) continue;
            if (seenKeys.contains(rec.key)) continue;

            if (rec.dirtyMask == 0) {
                book_.removeSyncedRecord(rec.key);
            } else if (realignReset) {
                if (DeviceRecord *mut = book_.findMutableByKey(rec.key)) {
                    mut->syncVersion = 0;
                    mut->syncBase = {};
                }
            } else {
                DecryptedDevicePayload tombstoneRemote;
                tombstoneRemote.key = rec.key;
                tombstoneRemote.deleted = true;
                tombstoneRemote.version = 0;
                tombstoneRemote.keyEpoch = cfgKeyEpoch_;

                DeviceSyncConflict conflict;
                conflict.key = rec.key;
                conflict.displayTarget = conflictTargetLabel(&rec, nullptr, rec.key);
                conflict.remoteDeviceName = DeviceSyncEngine::tr("另一台设备");
                conflict.localUpdatedAtMs = rec.updatedAt;
                conflict.remoteDeleted = true;
                conflict.localRecord = rec;
                conflict.remotePayload = tombstoneRemote;
                conflict.changedFields = {QStringLiteral("delete")};
                addOrReplaceConflict(std::move(conflict));
            }
        }
        if (realignReset) {
            const QList<DeviceBook::PendingTombstone> pending = book_.pendingTombstones();
            for (const DeviceBook::PendingTombstone &t : pending) {
                if (!seenKeys.contains(t.key)) book_.removePendingTombstone(t.key);
            }
        }
    }

    book_.setSyncCursor(std::max<quint64>(book_.localDeviceSyncSeq(), newSeq), cfgKeyEpoch_);
    saveBookIfBound();
    startPushQueue();
}

void DeviceSyncEngine::reconcileRemoteDevice(const SyncDeviceItem &rawItem, const DecryptedDevicePayload &remote,
                                             bool) {
    Q_UNUSED(rawItem);
    // S2: same-epoch anti-rollback monotonicity gate (suspended during 400 invalid_version backup realignment)
    DeviceRecord *existing = book_.findMutableByKey(remote.key);
    if (!bypassRollbackGateOnce_ && existing && remote.keyEpoch == book_.localAccountCfgEpoch() &&
        existing->syncKeyEpoch == remote.keyEpoch && remote.version <= existing->syncVersion) {
        return;
    }

    // Check if we have a pending tombstone for this key
    bool hasPendingTombstone = false;
    DeviceBook::PendingTombstone localTombstone;
    for (const DeviceBook::PendingTombstone &t : book_.pendingTombstones()) {
        if (t.key == remote.key) {
            hasPendingTombstone = true;
            localTombstone = t;
            break;
        }
    }

    if (hasPendingTombstone) {
        if (!bypassRollbackGateOnce_ && remote.keyEpoch == book_.localAccountCfgEpoch() &&
            localTombstone.syncKeyEpoch == remote.keyEpoch && remote.version <= localTombstone.syncVersion) {
            return;
        }
        if (remote.deleted) {
            // Dual delete convergence
            book_.removePendingTombstone(remote.key);
            removeConflictByKey(remote.key);
            return;
        }
        DeviceSyncConflict conflict;
        conflict.key = remote.key;
        conflict.displayTarget = conflictTargetLabel(nullptr, &remote, remote.key);
        conflict.remoteDeviceName = effectiveByDeviceName(remote);
        conflict.localUpdatedAtMs = localTombstone.updatedAt;
        conflict.remoteUpdatedAtMs = remote.updatedAtMs;
        conflict.localDeleted = true;
        conflict.remotePayload = remote;
        conflict.changedFields = {QStringLiteral("delete")};
        addOrReplaceConflict(std::move(conflict));
        return;
    }

    if (!existing) {
        if (remote.deleted) return;
        DeviceRecord inserted;
        inserted.key = remote.key;
        inserted.connectTarget = remote.connectTarget.isEmpty() ? remote.key : remote.connectTarget;
        inserted.customName = remote.customName;
        inserted.remoteName = remote.remoteName;
        inserted.group = remote.group;
        inserted.favorite = remote.favorite;
        inserted.addedManually = true;
        inserted.lastConnectedAt = remote.lastConnectedAt;
        inserted.macAddress = remote.macAddress;
        inserted.broadcastAddr = remote.broadcastAddr;
        inserted.peerWakeAllowed = remote.peerWakeAllowed;
        inserted.updatedAt = remote.updatedAtMs;
        inserted.syncVersion = remote.version;
        inserted.syncKeyEpoch = remote.keyEpoch;
        inserted.readOnlyHigherSchema = remote.higherSchema;
        inserted.rawRemoteJson = remote.higherSchema ? remote.rawJson : QByteArray();
        inserted.syncBase = remote.toSyncBase();
        book_.upsertSyncedRecord(inserted);
        removeConflictByKey(remote.key);
        return;
    }

    // R7: unsynced local record (syncVersion == 0) encountering cloud item or tombstone
    if (existing->syncVersion == 0) {
        if (!remote.deleted && sameAllUserFields(existing->currentSyncFields(), remote.toSyncBase())) {
            DeviceRecord aligned = *existing;
            aligned.lastConnectedAt = std::max(aligned.lastConnectedAt, remote.lastConnectedAt);
            if (!remote.remoteName.isEmpty() && aligned.remoteName.isEmpty()) aligned.remoteName = remote.remoteName;
            aligned.syncVersion = remote.version;
            aligned.syncKeyEpoch = remote.keyEpoch;
            aligned.readOnlyHigherSchema = remote.higherSchema;
            aligned.rawRemoteJson = remote.higherSchema ? remote.rawJson : QByteArray();
            aligned.clearSyncDirty();
            book_.upsertSyncedRecord(aligned);
            removeConflictByKey(remote.key);
            return;
        }
        DeviceSyncConflict conflict;
        conflict.key = remote.key;
        conflict.displayTarget = conflictTargetLabel(existing, &remote, remote.key);
        conflict.remoteDeviceName = effectiveByDeviceName(remote);
        conflict.localUpdatedAtMs = existing->updatedAt;
        conflict.remoteUpdatedAtMs = remote.updatedAtMs;
        conflict.remoteDeleted = remote.deleted;
        conflict.localRecord = *existing;
        conflict.remotePayload = remote;
        if (remote.deleted) {
            conflict.changedFields = {QStringLiteral("delete")};
        } else {
            if (existing->customName != remote.customName) conflict.changedFields << QStringLiteral("name");
            if (existing->group != remote.group) conflict.changedFields << QStringLiteral("group");
            if (existing->favorite != remote.favorite) conflict.changedFields << QStringLiteral("favorite");
            if (!sameWake(existing->currentSyncFields(), remote.toSyncBase())) {
                conflict.changedFields << QStringLiteral("wake");
            }
        }
        addOrReplaceConflict(std::move(conflict));
        return;
    }

    // Clean synced record (dirtyMask == 0)
    if (existing->dirtyMask == 0) {
        if (remote.deleted) {
            book_.removeSyncedRecord(remote.key);
            removeConflictByKey(remote.key);
            return;
        }
        DeviceRecord updated = *existing;
        updated.customName = remote.customName;
        if (!remote.remoteName.isEmpty()) updated.remoteName = remote.remoteName;
        updated.group = remote.group;
        updated.favorite = remote.favorite;
        updated.lastConnectedAt = std::max(updated.lastConnectedAt, remote.lastConnectedAt);
        updated.macAddress = remote.macAddress;
        updated.broadcastAddr = remote.broadcastAddr;
        updated.peerWakeAllowed = remote.peerWakeAllowed;
        updated.updatedAt = remote.updatedAtMs;
        updated.syncVersion = remote.version;
        updated.syncKeyEpoch = remote.keyEpoch;
        updated.readOnlyHigherSchema = remote.higherSchema;
        updated.rawRemoteJson = remote.higherSchema ? remote.rawJson : QByteArray();
        updated.clearSyncDirty();
        book_.upsertSyncedRecord(updated);
        removeConflictByKey(remote.key);
        return;
    }

    // Local dirty record vs remote delete -> always conflict (R3)
    if (remote.deleted) {
        DeviceSyncConflict conflict;
        conflict.key = remote.key;
        conflict.displayTarget = conflictTargetLabel(existing, &remote, remote.key);
        conflict.remoteDeviceName = effectiveByDeviceName(remote);
        conflict.localUpdatedAtMs = existing->updatedAt;
        conflict.remoteUpdatedAtMs = remote.updatedAtMs;
        conflict.remoteDeleted = true;
        conflict.localRecord = *existing;
        conflict.remotePayload = remote;
        conflict.changedFields = {QStringLiteral("delete")};
        addOrReplaceConflict(std::move(conflict));
        return;
    }

    // Three-way merge against existing->syncBase (handles both same-epoch & M2 cross-epoch!)
    const DeviceRecord::SyncBaseSnapshot &base = existing->syncBase;
    const DeviceRecord::SyncBaseSnapshot local = existing->currentSyncFields();
    const DeviceRecord::SyncBaseSnapshot rem = remote.toSyncBase();

    const bool localNameChanged = (local.customName != base.customName) || (existing->dirtyMask & DeviceRecord::kDirtyName);
    const bool remoteNameChanged = (rem.customName != base.customName);
    const bool localGroupChanged = (local.group != base.group) || (existing->dirtyMask & DeviceRecord::kDirtyGroup);
    const bool remoteGroupChanged = (rem.group != base.group);
    const bool localFavChanged = (local.favorite != base.favorite) || (existing->dirtyMask & DeviceRecord::kDirtyFavorite);
    const bool remoteFavChanged = (rem.favorite != base.favorite);
    const bool localWakeChanged = !sameWake(local, base) || (existing->dirtyMask & DeviceRecord::kDirtyWake);
    const bool remoteWakeChanged = !sameWake(rem, base);

    QStringList overlapping;
    if (localNameChanged && remoteNameChanged && local.customName != rem.customName) {
        overlapping << QStringLiteral("name");
    }
    if (localGroupChanged && remoteGroupChanged && local.group != rem.group) {
        overlapping << QStringLiteral("group");
    }
    if (localFavChanged && remoteFavChanged && local.favorite != rem.favorite) {
        overlapping << QStringLiteral("favorite");
    }
    if (localWakeChanged && remoteWakeChanged && !sameWake(local, rem)) {
        overlapping << QStringLiteral("wake");
    }

    if (!overlapping.isEmpty()) {
        DeviceSyncConflict conflict;
        conflict.key = remote.key;
        conflict.displayTarget = conflictTargetLabel(existing, &remote, remote.key);
        conflict.remoteDeviceName = effectiveByDeviceName(remote);
        conflict.localUpdatedAtMs = existing->updatedAt;
        conflict.remoteUpdatedAtMs = remote.updatedAtMs;
        conflict.localRecord = *existing;
        conflict.remotePayload = remote;
        conflict.changedFields = overlapping;
        addOrReplaceConflict(std::move(conflict));
        return;
    }

    // P-D102-1=A: Lossless 3-way merge of non-overlapping fields
    DeviceRecord merged = *existing;
    merged.customName = localNameChanged ? local.customName : rem.customName;
    merged.group = localGroupChanged ? local.group : rem.group;
    merged.favorite = localFavChanged ? local.favorite : rem.favorite;
    if (!localWakeChanged) {
        merged.macAddress = rem.macAddress;
        merged.broadcastAddr = rem.broadcastAddr;
        merged.peerWakeAllowed = rem.peerWakeAllowed;
    }
    if (!remote.remoteName.isEmpty() && merged.remoteName.isEmpty()) merged.remoteName = remote.remoteName;
    merged.lastConnectedAt = std::max(merged.lastConnectedAt, remote.lastConnectedAt);
    merged.syncVersion = remote.version;
    merged.syncKeyEpoch = remote.keyEpoch;
    merged.syncBase = rem;
    merged.readOnlyHigherSchema = remote.higherSchema;
    merged.rawRemoteJson = remote.higherSchema ? remote.rawJson : QByteArray();

    uint8_t newDirty = 0;
    if (merged.customName != rem.customName) newDirty |= DeviceRecord::kDirtyName;
    if (merged.group != rem.group) newDirty |= DeviceRecord::kDirtyGroup;
    if (merged.favorite != rem.favorite) newDirty |= DeviceRecord::kDirtyFavorite;
    if (!sameWake(merged.currentSyncFields(), rem)) newDirty |= DeviceRecord::kDirtyWake;
    merged.dirtyMask = newDirty;
    if (newDirty == 0) {
        merged.pendingMutationId.clear();
    } else if (merged.pendingMutationId.isEmpty() || merged.syncVersion != existing->syncVersion) {
        merged.pendingMutationId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }

    book_.upsertSyncedRecord(merged);
    removeConflictByKey(remote.key);
    if (newDirty != 0 && (remoteNameChanged || remoteGroupChanged || remoteFavChanged || remoteWakeChanged)) {
        emit autoMergedNotice(tr("已合并两台电脑对「%1」的不同修改").arg(merged.displayName()));
    }
}

void DeviceSyncEngine::reconcileRemoteGroups(const DecryptedDevicePayload &remote) {
    if (remote.deleted) return;
    if (remote.keyEpoch == book_.groupsKeyEpoch() && remote.version <= book_.groupsSyncVersion()) return;

    if (!book_.groupsDirty()) {
        book_.applySyncedGroups(remote.groups, remote.version, remote.keyEpoch);
        return;
    }

    // Union merge with deletions tracking against baseGroups
    const QStringList base = book_.baseGroups();
    const QStringList local = book_.groups();
    QStringList merged;
    for (const QString &g : remote.groups) {
        if (!merged.contains(g) && merged.size() < kMaxDeviceGroups) merged.append(g);
    }
    for (const QString &g : local) {
        if (!base.contains(g) && !merged.contains(g) && merged.size() < kMaxDeviceGroups) {
            merged.append(g);
        }
    }
    book_.applySyncedGroups(merged, remote.version, remote.keyEpoch);
    if (merged != remote.groups) {
        book_.setGroupsDirtyWithNewMutation();
    }
}

void DeviceSyncEngine::startPushQueue() {
    pushQueue_.clear();
    for (const DeviceRecord &rec : book_.records()) {
        if (rec.isInboundOnly() || rec.connectTarget.isEmpty() || rec.readOnlyHigherSchema) continue;
        if (hasConflictForKey(rec.key)) continue;
        if (rec.syncVersion == 0 || rec.dirtyMask != 0) {
            if (rec.pendingMutationId.isEmpty()) {
                if (DeviceRecord *mut = book_.findMutableByKey(rec.key)) {
                    mut->markDirty(DeviceRecord::kDirtyPresence);
                }
            }
            pushQueue_.append({PushTask::Kind::Record, rec.key});
        }
    }
    for (const DeviceBook::PendingTombstone &t : book_.pendingTombstones()) {
        if (!hasConflictForKey(t.key)) {
            pushQueue_.append({PushTask::Kind::Tombstone, t.key});
        }
    }
    if ((book_.groupsDirty() || (book_.groupsSyncVersion() == 0 && !book_.groups().isEmpty())) &&
        !hasConflictForKey(QString::fromLatin1(kDeviceGroupsSyncKey))) {
        if (book_.groupsMutationId().isEmpty()) book_.setGroupsDirtyWithNewMutation();
        pushQueue_.append({PushTask::Kind::Groups, QString::fromLatin1(kDeviceGroupsSyncKey)});
    }
    pushNext();
}

void DeviceSyncEngine::pushNext() {
    if (!enabled_) {
        finishSyncCycle(false);
        return;
    }
    if (pushQueue_.isEmpty()) {
        backoffStep_ = 0;
        saveBookIfBound();
        finishSyncCycle(conflicts_.isEmpty());
        return;
    }

    const PushTask task = pushQueue_.takeFirst();
    if (hasConflictForKey(task.key)) {
        pushNext();
        return;
    }

    SyncDevicePutRequest req;
    req.keyEpoch = cfgKeyEpoch_;

    if (task.kind == PushTask::Kind::Record) {
        DeviceRecord *rec = book_.findMutableByKey(task.key);
        if (!rec || rec->isInboundOnly() || rec->connectTarget.isEmpty() ||
            (rec->syncVersion > 0 && rec->dirtyMask == 0)) {
            pushNext();
            return;
        }
        if (rec->pendingMutationId.isEmpty()) rec->markDirty(DeviceRecord::kDirtyPresence);
        const QByteArray recIdRaw = computeRecordIdRaw(kCfg_, rec->key);
        req.recordIdHex = QString::fromLatin1(recIdRaw.toHex());
        req.baseVersion = rec->syncVersion;
        req.clientMutationId = rec->pendingMutationId;
        req.deleted = false;
        req.ciphertext = encryptDevicePayload(kCfg_, accountId_, recIdRaw, cfgKeyEpoch_, req.baseVersion + 1, false,
                                              serializeRecordPlaintext(*rec, deviceId_, deviceName_));
    } else if (task.kind == PushTask::Kind::Tombstone) {
        bool found = false;
        DeviceBook::PendingTombstone tomb;
        for (const auto &t : book_.pendingTombstones()) {
            if (t.key == task.key) {
                tomb = t;
                found = true;
                break;
            }
        }
        if (!found) {
            pushNext();
            return;
        }
        const QByteArray recIdRaw = computeRecordIdRaw(kCfg_, tomb.key);
        req.recordIdHex = QString::fromLatin1(recIdRaw.toHex());
        req.baseVersion = tomb.syncVersion;
        req.clientMutationId =
            tomb.pendingMutationId.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces)
                                             : tomb.pendingMutationId;
        req.deleted = true;
        req.ciphertext = encryptDevicePayload(
            kCfg_, accountId_, recIdRaw, cfgKeyEpoch_, req.baseVersion + 1, true,
            serializeTombstonePlaintext(tomb.key, tomb.updatedAt, deviceId_, deviceName_));
    } else {
        const QString gKey = QString::fromLatin1(kDeviceGroupsSyncKey);
        const QByteArray recIdRaw = computeRecordIdRaw(kCfg_, gKey);
        req.recordIdHex = QString::fromLatin1(recIdRaw.toHex());
        req.baseVersion = book_.groupsSyncVersion();
        req.clientMutationId = book_.groupsMutationId();
        req.deleted = false;
        req.ciphertext = encryptDevicePayload(
            kCfg_, accountId_, recIdRaw, cfgKeyEpoch_, req.baseVersion + 1, false,
            serializeGroupsPlaintext(book_.groups(), book_.groupsUpdatedAt(), deviceId_, deviceName_));
    }

    QPointer<DeviceSyncEngine> self(this);
    client_.putSyncDevice(req, [this, self, task](const SyncDevicePutResult &res) {
        if (!self || !enabled_) return;

        if (res.status.ok) {
            if (task.kind == PushTask::Kind::Record) {
                if (DeviceRecord *rec = book_.findMutableByKey(task.key)) {
                    rec->syncVersion = res.version;
                    rec->syncKeyEpoch = cfgKeyEpoch_;
                    rec->clearSyncDirty();
                }
            } else if (task.kind == PushTask::Kind::Tombstone) {
                book_.removePendingTombstone(task.key);
                cachedLiveTombstones_.insert(
                    task.key, {task.key, QDateTime::currentMSecsSinceEpoch(), deviceId_, deviceName_});
            } else {
                book_.markGroupsSynced(book_.groups(), res.version, cfgKeyEpoch_);
            }
            if (res.syncSeq > book_.localDeviceSyncSeq()) {
                book_.setSyncCursor(res.syncSeq, cfgKeyEpoch_);
            }
            saveBookIfBound();
            pushNext();
            return;
        }

        if (res.status.httpStatus == 409) {
            if (res.status.errorCode == QLatin1String("epoch_mismatch")) {
                if (!res.currentCfgKeyEnvelope.isEmpty()) {
                    emit epochMismatchWithEnvelopeDetected(res.currentCfgEpoch, res.currentCfgKeyEnvelope);
                }
                emit epochMismatchDetected(res.currentCfgEpoch);
                finishSyncCycle(false);
                return;
            }
            if (res.status.errorCode == QLatin1String("quota_exceeded")) {
                emit syncError(tr("云端同步的设备数量已达上限（512 台）"));
                finishSyncCycle(false);
                return;
            }
            if (res.serverRecord.has_value()) {
                const std::optional<DecryptedDevicePayload> dec =
                    decryptDeviceItem(kCfg_, accountId_, *res.serverRecord);
                if (!dec.has_value()) {
                    emit syncError(tr("云端设备数据校验失败，未覆盖本机列表"));
                    finishSyncCycle(false);
                    return;
                }
                if (task.kind == PushTask::Kind::Groups) {
                    reconcileRemoteGroups(*dec);
                    if (book_.groupsDirty()) pushQueue_.prepend(task);
                } else {
                    if (dec->deleted) {
                        cachedLiveTombstones_.insert(
                            dec->key, {dec->key, dec->updatedAtMs, dec->byDeviceId, dec->byDeviceName});
                    }
                    reconcileRemoteDevice(*res.serverRecord, *dec, false);
                    if (!hasConflictForKey(task.key)) {
                        if (const DeviceRecord *after = book_.findByKey(task.key);
                            after && after->dirtyMask != 0) {
                            pushQueue_.prepend(task);
                        }
                    }
                }
                saveBookIfBound();
            }
            pushNext();
            return;
        }

        if (res.status.httpStatus == 400 && res.status.errorCode == QLatin1String("invalid_version")) {
            if (!realignAttempted_) {
                realignAttempted_ = true;
                bypassRollbackGateOnce_ = true;
                book_.setSyncCursor(0, cfgKeyEpoch_);
                saveBookIfBound();
                emit syncStatusNotice(tr("同步校验异常，正在重新对齐列表"));
                startPull(0, true);
                return;
            }
            emit syncError(AccountClient::localizedErrorMessage(res.status));
            finishSyncCycle(false);
            return;
        }

        emit syncError(AccountClient::localizedErrorMessage(res.status));
        if (res.status.kind == AccountErrorKind::Network || res.status.kind == AccountErrorKind::Timeout ||
            res.status.kind == AccountErrorKind::ServerUnavailable) {
            scheduleBackoffRetry();
        }
        finishSyncCycle(false);
    });
}

void DeviceSyncEngine::finishSyncCycle(bool clean) {
    syncing_ = false;
    emit syncFinished(clean);
    if (pendingRotationResync_) {
        pendingRotationResync_ = false;
        pendingResync_ = false;
        debounceTimer_->stop();
        backoffTimer_->stop();
        syncing_ = true;
        higherSchemaReadOnlyNotified_ = false;
        realignAttempted_ = false;
        bypassRollbackGateOnce_ = false;
        emit syncStarted();
        startPull(0, true);
        return;
    }
    if (pendingResync_) {
        pendingResync_ = false;
        syncNow();
        return;
    }
    const auto waiters = std::exchange(rotationWaiters_, {});
    if (restoreEnabledAfterRotation_.has_value()) {
        const bool keepEnabled = *restoreEnabledAfterRotation_;
        restoreEnabledAfterRotation_.reset();
        if (!keepEnabled) {
            enabled_ = false;
        }
    }
    for (const auto &w : waiters) {
        if (w) w(clean);
    }
}

void DeviceSyncEngine::scheduleBackoffRetry() {
    if (!enabled_) return;
    const int idx = std::clamp<int>(backoffStep_, 0, int(std::size(kBackoffDelaysMs)) - 1);
    backoffTimer_->start(kBackoffDelaysMs[idx]);
    if (backoffStep_ + 1 < int(std::size(kBackoffDelaysMs))) ++backoffStep_;
}

void DeviceSyncEngine::saveBookIfBound() {
    if (settings_) book_.save(*settings_);
}

void DeviceSyncEngine::resolveConflictsUseLocal(const QStringList &keys) {
    for (const QString &key : keys) {
        for (qsizetype i = 0; i < conflicts_.size(); ++i) {
            if (conflicts_[i].key != key) continue;
            const DeviceSyncConflict c = conflicts_.takeAt(i);
            if (c.localDeleted) {
                DeviceBook::PendingTombstone tomb;
                tomb.key = key;
                tomb.syncVersion = c.remotePayload.version;
                tomb.syncKeyEpoch = c.remotePayload.keyEpoch;
                tomb.updatedAt = QDateTime::currentMSecsSinceEpoch();
                tomb.pendingMutationId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                book_.addOrUpdatePendingTombstone(tomb);
            } else if (DeviceRecord *rec = book_.findMutableByKey(key)) {
                rec->syncVersion = c.remotePayload.version;
                rec->syncKeyEpoch = cfgKeyEpoch_;
                if (!c.remotePayload.deleted) {
                    rec->syncBase = c.remotePayload.toSyncBase();
                } else {
                    rec->syncBase = {};
                }
                rec->pendingMutationId.clear();
                rec->markDirty(DeviceRecord::kDirtyName | DeviceRecord::kDirtyGroup | DeviceRecord::kDirtyFavorite |
                               DeviceRecord::kDirtyWake | DeviceRecord::kDirtyPresence);
            }
            break;
        }
    }
    emit conflictsChanged();
    saveBookIfBound();
    syncNow();
}

void DeviceSyncEngine::resolveConflictsUseRemote(const QStringList &keys) {
    for (const QString &key : keys) {
        for (qsizetype i = 0; i < conflicts_.size(); ++i) {
            if (conflicts_[i].key != key) continue;
            const DeviceSyncConflict c = conflicts_.takeAt(i);
            book_.removePendingTombstone(key);
            if (c.remotePayload.deleted) {
                book_.removeSyncedRecord(key);
            } else {
                DeviceRecord updated = c.localRecord;
                updated.key = key;
                updated.connectTarget =
                    c.remotePayload.connectTarget.isEmpty() ? key : c.remotePayload.connectTarget;
                updated.customName = c.remotePayload.customName;
                if (!c.remotePayload.remoteName.isEmpty()) updated.remoteName = c.remotePayload.remoteName;
                updated.group = c.remotePayload.group;
                updated.favorite = c.remotePayload.favorite;
                updated.addedManually = true;
                updated.lastConnectedAt = std::max(updated.lastConnectedAt, c.remotePayload.lastConnectedAt);
                updated.macAddress = c.remotePayload.macAddress;
                updated.broadcastAddr = c.remotePayload.broadcastAddr;
                updated.peerWakeAllowed = c.remotePayload.peerWakeAllowed;
                updated.updatedAt = c.remotePayload.updatedAtMs;
                updated.syncVersion = c.remotePayload.version;
                updated.syncKeyEpoch = c.remotePayload.keyEpoch;
                updated.readOnlyHigherSchema = c.remotePayload.higherSchema;
                updated.rawRemoteJson = c.remotePayload.higherSchema ? c.remotePayload.rawJson : QByteArray();
                updated.clearSyncDirty();
                book_.upsertSyncedRecord(updated);
            }
            break;
        }
    }
    emit conflictsChanged();
    saveBookIfBound();
}

void DeviceSyncEngine::deferConflicts() { emit conflictsChanged(); }

std::optional<DeviceRotationBundle> DeviceSyncEngine::reencryptAllForKeyRotation(const QByteArray &newCfgKey,
                                                                                uint32_t newEpoch) const {
    if (newCfgKey.size() != kAccountKeyBytes || accountId_.isEmpty()) return std::nullopt;
    DeviceRotationBundle bundle;
    bundle.baseDevSyncSeq = book_.localDeviceSyncSeq();
    bundle.targetEpoch = newEpoch;

    QSet<QString> emittedKeys;
    for (const DeviceRecord &rec : book_.records()) {
        if (rec.isInboundOnly() || rec.connectTarget.isEmpty()) continue;
        if (!rec.hasExplicitEntry() && rec.syncVersion == 0) continue;
        const QByteArray recIdRaw = computeRecordIdRaw(newCfgKey, rec.key);
        const QByteArray ct = encryptDevicePayload(newCfgKey, accountId_, recIdRaw, newEpoch, 1, false,
                                                   serializeRecordPlaintext(rec, deviceId_, deviceName_));
        if (ct.isEmpty()) return std::nullopt;
        bundle.entries.append({recIdRaw, QString::fromLatin1(recIdRaw.toHex()), false, ct});
        emittedKeys.insert(rec.key);
    }

    // M2: re-encrypt live non-expired tombstones so offline devices never keep ghost records across rotation
    for (const CachedTombstone &tomb : std::as_const(cachedLiveTombstones_)) {
        if (emittedKeys.contains(tomb.key)) continue;
        const QByteArray recIdRaw = computeRecordIdRaw(newCfgKey, tomb.key);
        const QByteArray ct =
            encryptDevicePayload(newCfgKey, accountId_, recIdRaw, newEpoch, 1, true,
                                 serializeTombstonePlaintext(tomb.key, tomb.updatedAtMs,
                                                             tomb.byDeviceId.isEmpty() ? deviceId_ : tomb.byDeviceId,
                                                             tomb.byDeviceName.isEmpty() ? deviceName_ : tomb.byDeviceName));
        if (ct.isEmpty()) return std::nullopt;
        bundle.entries.append({recIdRaw, QString::fromLatin1(recIdRaw.toHex()), true, ct});
        emittedKeys.insert(tomb.key);
    }

    if (!book_.groups().isEmpty() || book_.groupsSyncVersion() > 0) {
        const QString gKey = QString::fromLatin1(kDeviceGroupsSyncKey);
        const QByteArray recIdRaw = computeRecordIdRaw(newCfgKey, gKey);
        const QByteArray ct = encryptDevicePayload(
            newCfgKey, accountId_, recIdRaw, newEpoch, 1, false,
            serializeGroupsPlaintext(book_.groups(), book_.groupsUpdatedAt(), deviceId_, deviceName_));
        if (ct.isEmpty()) return std::nullopt;
        bundle.entries.append({recIdRaw, QString::fromLatin1(recIdRaw.toHex()), false, ct});
    }

    return bundle;
}

void DeviceSyncEngine::addOrReplaceConflict(DeviceSyncConflict conflict) {
    for (qsizetype i = 0; i < conflicts_.size(); ++i) {
        if (conflicts_[i].key == conflict.key) {
            conflicts_[i] = std::move(conflict);
            emit conflictsChanged();
            return;
        }
    }
    conflicts_.append(std::move(conflict));
    emit conflictsChanged();
}

void DeviceSyncEngine::removeConflictByKey(const QString &key) {
    for (qsizetype i = conflicts_.size() - 1; i >= 0; --i) {
        if (conflicts_[i].key == key) {
            conflicts_.removeAt(i);
            emit conflictsChanged();
            return;
        }
    }
}

bool DeviceSyncEngine::hasConflictForKey(const QString &key) const {
    for (const DeviceSyncConflict &c : conflicts_) {
        if (c.key == key) return true;
    }
    return false;
}

QString DeviceSyncEngine::conflictTargetLabel(const DeviceRecord *local, const DecryptedDevicePayload *remote,
                                              const QString &key) {
    if (local && !local->displayName().isEmpty() && local->displayName() != local->displayId()) {
        return QStringLiteral("%1 (%2)").arg(local->displayName(), local->displayId());
    }
    if (remote && !remote->customName.isEmpty()) {
        return QStringLiteral("%1 (%2)").arg(remote->customName, key);
    }
    if (local) return local->displayId();
    return key;
}

QByteArray DeviceSyncEngine::accountIdBytes16(const QString &accountId) {
    const QUuid uuid = QUuid::fromString(accountId);
    if (!uuid.isNull()) return uuid.toRfc4122();
    return QCryptographicHash::hash(accountId.toUtf8(), QCryptographicHash::Sha256).left(16);
}

QByteArray DeviceSyncEngine::computeRecordIdRaw(QByteArrayView kCfg, const QString &key) {
    QByteArray devIdKey = hkdfSha256(kCfg, {}, QByteArrayView("ashdesk-dev-id-v1"), 32);
    const QByteArray mac = hmacSha256(devIdKey, key.toUtf8());
    secureWipe(devIdKey);
    return mac.left(16);
}

QByteArray DeviceSyncEngine::buildDeviceAad59(const QString &accountId, QByteArrayView recordIdRaw16,
                                              uint32_t keyEpoch, uint64_t targetVersion, bool deleted) {
    QByteArray aad;
    aad.reserve(59);
    aad.append("ashdesk-dev-v1", 14);
    aad.append(accountIdBytes16(accountId));
    if (recordIdRaw16.size() >= 16) {
        aad.append(recordIdRaw16.constData(), 16);
    } else {
        aad.append(recordIdRaw16.constData(), recordIdRaw16.size());
        aad.append(QByteArray(16 - recordIdRaw16.size(), '\0'));
    }
    quint32 beEpoch = qToBigEndian(static_cast<quint32>(keyEpoch));
    quint64 beVer = qToBigEndian(static_cast<quint64>(targetVersion));
    aad.append(reinterpret_cast<const char *>(&beEpoch), 4);
    aad.append(reinterpret_cast<const char *>(&beVer), 8);
    aad.append(static_cast<char>(deleted ? 1 : 0));
    return aad;
}

QByteArray DeviceSyncEngine::padPlaintext512(const QByteArray &jsonUtf8) {
    constexpr qsizetype kBaseBucket = 512;
    constexpr qsizetype kStep = 256;
    qsizetype target = kBaseBucket;
    if (jsonUtf8.size() > kBaseBucket) {
        target = ((jsonUtf8.size() + kStep - 1) / kStep) * kStep;
    }
    if (jsonUtf8.size() >= target) return jsonUtf8;
    QByteArray padded = jsonUtf8;
    padded.append(target - jsonUtf8.size(), ' ');
    return padded;
}

QJsonObject DeviceSyncEngine::serializeRecordPlaintext(const DeviceRecord &rec, const QString &deviceId,
                                                       const QString &deviceName) {
    QJsonObject obj;
    obj.insert(QStringLiteral("v"), 1);
    obj.insert(QStringLiteral("key"), rec.key);
    obj.insert(QStringLiteral("connectTarget"), rec.connectTarget);
    obj.insert(QStringLiteral("customName"), rec.customName);
    obj.insert(QStringLiteral("remoteName"), rec.remoteName);
    obj.insert(QStringLiteral("group"), rec.group);
    obj.insert(QStringLiteral("favorite"), rec.favorite);
    obj.insert(QStringLiteral("lastConnectedAt"), rec.lastConnectedAt);
    obj.insert(QStringLiteral("mac"), rec.macAddress);
    obj.insert(QStringLiteral("bcast"), rec.broadcastAddr);
    obj.insert(QStringLiteral("peerWake"), rec.peerWakeAllowed);
    obj.insert(QStringLiteral("updatedAt"),
               rec.updatedAt > 0 ? rec.updatedAt : QDateTime::currentMSecsSinceEpoch());
    obj.insert(QStringLiteral("byDeviceId"), deviceId);
    obj.insert(QStringLiteral("byDeviceName"), deviceName);
    return obj;
}

QJsonObject DeviceSyncEngine::serializeTombstonePlaintext(const QString &key, qint64 updatedAtMs,
                                                          const QString &deviceId, const QString &deviceName) {
    QJsonObject obj;
    obj.insert(QStringLiteral("v"), 1);
    obj.insert(QStringLiteral("key"), key);
    obj.insert(QStringLiteral("deleted"), true);
    obj.insert(QStringLiteral("updatedAt"), updatedAtMs > 0 ? updatedAtMs : QDateTime::currentMSecsSinceEpoch());
    obj.insert(QStringLiteral("byDeviceId"), deviceId);
    obj.insert(QStringLiteral("byDeviceName"), deviceName);
    return obj;
}

QJsonObject DeviceSyncEngine::serializeGroupsPlaintext(const QStringList &groups, qint64 updatedAtMs,
                                                       const QString &deviceId, const QString &deviceName) {
    QJsonObject obj;
    obj.insert(QStringLiteral("v"), 1);
    obj.insert(QStringLiteral("key"), QString::fromLatin1(kDeviceGroupsSyncKey));
    QJsonArray arr;
    for (const QString &g : groups) arr.append(g);
    obj.insert(QStringLiteral("groups"), arr);
    obj.insert(QStringLiteral("updatedAt"), updatedAtMs > 0 ? updatedAtMs : QDateTime::currentMSecsSinceEpoch());
    obj.insert(QStringLiteral("byDeviceId"), deviceId);
    obj.insert(QStringLiteral("byDeviceName"), deviceName);
    return obj;
}

QByteArray DeviceSyncEngine::encryptDevicePayload(QByteArrayView kCfg, const QString &accountId,
                                                  QByteArrayView recordIdRaw16, uint32_t keyEpoch,
                                                  uint64_t targetVersion, bool deleted, const QJsonObject &plainObj) {
    const QByteArray compact = QJsonDocument(plainObj).toJson(QJsonDocument::Compact);
    const QByteArray padded = padPlaintext512(compact);
    const QByteArray aad = buildDeviceAad59(accountId, recordIdRaw16, keyEpoch, targetVersion, deleted);
    return aeadSeal(kCfg, padded, aad);
}

std::optional<DecryptedDevicePayload> DeviceSyncEngine::decryptDeviceItem(QByteArrayView kCfg,
                                                                          const QString &accountId,
                                                                          const SyncDeviceItem &item) {
    if (kCfg.size() != kAccountKeyBytes || item.recordIdRaw.size() != 16 || item.version == 0) return std::nullopt;
    const QByteArray aad = buildDeviceAad59(accountId, item.recordIdRaw, item.keyEpoch, item.version, item.deleted);
    const std::optional<QByteArray> plainOpt = aeadOpen(kCfg, item.ciphertext, aad);
    if (!plainOpt.has_value()) return std::nullopt;

    const QByteArray trimmed = plainOpt->trimmed();
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(trimmed, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    const QJsonObject obj = doc.object();

    const QString plainKey = obj.value(QStringLiteral("key")).toString().trimmed();
    if (plainKey.isEmpty()) return std::nullopt;
    if (computeRecordIdRaw(kCfg, plainKey) != item.recordIdRaw) return std::nullopt;

    DecryptedDevicePayload out;
    out.schemaVersion = obj.value(QStringLiteral("v")).toInt(1);
    out.higherSchema = out.schemaVersion > 1;
    out.deleted = item.deleted || obj.value(QStringLiteral("deleted")).toBool();
    out.key = plainKey;
    out.connectTarget = obj.value(QStringLiteral("connectTarget")).toString(plainKey);
    out.customName = obj.value(QStringLiteral("customName")).toString();
    out.remoteName = obj.value(QStringLiteral("remoteName")).toString();
    out.group = obj.value(QStringLiteral("group")).toString();
    out.favorite = obj.value(QStringLiteral("favorite")).toBool();
    out.lastConnectedAt = obj.value(QStringLiteral("lastConnectedAt")).toInteger();
    out.macAddress = obj.value(QStringLiteral("mac")).toString();
    out.broadcastAddr = obj.value(QStringLiteral("bcast")).toString();
    out.peerWakeAllowed = obj.value(QStringLiteral("peerWake")).toBool();
    out.updatedAtMs = obj.value(QStringLiteral("updatedAt")).toInteger(item.updatedAtMs);
    out.byDeviceId = obj.value(QStringLiteral("byDeviceId")).toString(item.updatedByDevice);
    out.byDeviceName = obj.value(QStringLiteral("byDeviceName")).toString();
    const QJsonArray grpArr = obj.value(QStringLiteral("groups")).toArray();
    for (const QJsonValue &g : grpArr) out.groups.append(g.toString());
    out.rawJson = trimmed;
    out.version = item.version;
    out.keyEpoch = item.keyEpoch;
    out.syncSeq = item.syncSeq;
    return out;
}

} // namespace ashdesk
