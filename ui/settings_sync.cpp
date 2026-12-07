#include "settings_sync.h"

#include "e2ee_crypto.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QPointer>
#include <QUuid>
#include <utility>

namespace ashdesk {

namespace {

constexpr int kAutoSyncDebounceMs = 1500;
constexpr int kProxyPreflightTimeoutMs = 3000;

QString categoryKey(SettingsCategory cat) {
    return cat == SettingsCategory::Advanced ? QStringLiteral("advanced") : QStringLiteral("basic");
}

QString sanitizeGroupAccountId(const QString &accountId) {
    QString clean = accountId.trimmed();
    clean.replace(u'/', u'_');
    clean.replace(u'\\', u'_');
    return clean;
}

} // namespace

SettingsSyncEngine::SettingsSyncEngine(AccountClient &client, QObject *parent) : QObject(parent), client_(client) {
    debounceTimer_.setSingleShot(true);
    debounceTimer_.setInterval(kAutoSyncDebounceMs);
    connect(&debounceTimer_, &QTimer::timeout, this, [this] {
        if (autoSyncEnabled_ && !accountId_.isEmpty() && kCfg_.size() == kAccountKeyBytes &&
            (syncBasicEnabled_ || syncAdvancedEnabled_)) {
            syncNow();
        }
    });
}

SettingsSyncEngine::~SettingsSyncEngine() {
    secureWipe(kCfg_);
    secureWipe(cfgWrapKey_);
}

void SettingsSyncEngine::setSettings(QSettings *settings) {
    settings_ = settings;
    if (!accountId_.isEmpty()) {
        loadLedgersFromSettings();
    }
}

void SettingsSyncEngine::setOptionsAccessors(std::function<DesktopOptions()> getter,
                                             std::function<void(const DesktopOptions &)> applier) {
    optionsGetter_ = std::move(getter);
    optionsApplier_ = std::move(applier);
}

void SettingsSyncEngine::setProxyPasswordAvailabilityCheck(std::function<bool()> checker) {
    proxyPasswordReady_ = std::move(checker);
}

void SettingsSyncEngine::setSessionContext(const AccountSessionData *session, bool syncBasic, bool syncAdvanced,
                                           bool autoSync) {
    syncBasicEnabled_ = syncBasic;
    syncAdvancedEnabled_ = syncAdvanced;
    autoSyncEnabled_ = autoSync;

    if (!session || session->accountId.isEmpty() || session->cachedCfgKey.size() != kAccountKeyBytes) {
        clearSessionContext();
        return;
    }

    const bool accountChanged = (accountId_ != session->accountId);
    accountId_ = session->accountId;
    kCfg_ = session->cachedCfgKey;
    cfgWrapKey_ = session->cfgWrapKey;
    cfgKeyEpoch_ = session->cfgKeyEpoch;

    if (accountChanged) {
        activeConflict_.reset();
        pendingProxyCandidate_.reset();
        basicLedger_ = {};
        advancedLedger_ = {};
        loadLedgersFromSettings();
        emit conflictsChanged();
    }
}

void SettingsSyncEngine::setAutoSyncEnabled(bool autoSync) {
    autoSyncEnabled_ = autoSync;
    if (!autoSyncEnabled_) debounceTimer_.stop();
}

void SettingsSyncEngine::setCategoriesEnabled(bool syncBasic, bool syncAdvanced) {
    syncBasicEnabled_ = syncBasic;
    syncAdvancedEnabled_ = syncAdvanced;
}

void SettingsSyncEngine::clearSessionContext() {
    accountId_.clear();
    secureWipe(kCfg_);
    secureWipe(cfgWrapKey_);
    cfgKeyEpoch_ = 0;
    syncing_ = false;
    pendingResync_ = false;
    pendingRotationResync_ = false;
    epochUpgradeInFlight_ = false;
    debounceTimer_.stop();
    basicLedger_ = {};
    advancedLedger_ = {};
    pendingProxyCandidate_.reset();
    if (activeConflict_.has_value()) {
        activeConflict_.reset();
        emit conflictsChanged();
    }
    const auto waiters = std::exchange(rotationWaiters_, {});
    for (const auto &w : waiters) {
        if (w) w(false);
    }
}

SettingsSyncEngine::CategoryLedger &SettingsSyncEngine::ledgerRef(SettingsCategory cat) {
    return cat == SettingsCategory::Advanced ? advancedLedger_ : basicLedger_;
}

const SettingsSyncEngine::CategoryLedger &SettingsSyncEngine::ledgerRef(SettingsCategory cat) const {
    return cat == SettingsCategory::Advanced ? advancedLedger_ : basicLedger_;
}

void SettingsSyncEngine::loadLedgersFromSettings() {
    if (!settings_ || accountId_.isEmpty()) return;
    const QString safeId = sanitizeGroupAccountId(accountId_);
    for (SettingsCategory cat : {SettingsCategory::Basic, SettingsCategory::Advanced}) {
        CategoryLedger &l = ledgerRef(cat);
        const QString prefix = QStringLiteral("accountSettingsSync/%1/%2/").arg(safeId, categoryKey(cat));
        l.syncVersion = settings_->value(prefix + QStringLiteral("syncVersion"), 0).toULongLong();
        l.syncKeyEpoch = settings_->value(prefix + QStringLiteral("syncKeyEpoch"), 0).toUInt();
        l.dirty = settings_->value(prefix + QStringLiteral("dirty"), false).toBool();
        l.pendingMutationId = settings_->value(prefix + QStringLiteral("pendingMutationId")).toString();
        l.readOnlyHigherSchema = settings_->value(prefix + QStringLiteral("readOnlyHigherSchema"), false).toBool();

        const QByteArray baseRaw = settings_->value(prefix + QStringLiteral("baseJson")).toByteArray();
        l.baseJson = baseRaw.isEmpty() ? QJsonObject{} : QJsonDocument::fromJson(baseRaw).object();
        const QByteArray unkRaw = settings_->value(prefix + QStringLiteral("unknownFields")).toByteArray();
        l.unknownFields = unkRaw.isEmpty() ? QJsonObject{} : QJsonDocument::fromJson(unkRaw).object();
    }
}

void SettingsSyncEngine::saveLedgerToSettings(SettingsCategory cat) const {
    if (!settings_ || accountId_.isEmpty()) return;
    const QString safeId = sanitizeGroupAccountId(accountId_);
    const CategoryLedger &l = ledgerRef(cat);
    const QString prefix = QStringLiteral("accountSettingsSync/%1/%2/").arg(safeId, categoryKey(cat));
    settings_->setValue(prefix + QStringLiteral("syncVersion"), static_cast<qulonglong>(l.syncVersion));
    settings_->setValue(prefix + QStringLiteral("syncKeyEpoch"), l.syncKeyEpoch);
    settings_->setValue(prefix + QStringLiteral("dirty"), l.dirty);
    settings_->setValue(prefix + QStringLiteral("pendingMutationId"), l.pendingMutationId);
    settings_->setValue(prefix + QStringLiteral("readOnlyHigherSchema"), l.readOnlyHigherSchema);
    settings_->setValue(prefix + QStringLiteral("baseJson"),
                        l.baseJson.isEmpty() ? QByteArray() : QJsonDocument(l.baseJson).toJson(QJsonDocument::Compact));
    settings_->setValue(prefix + QStringLiteral("unknownFields"),
                        l.unknownFields.isEmpty() ? QByteArray()
                                                  : QJsonDocument(l.unknownFields).toJson(QJsonDocument::Compact));
}

bool SettingsSyncEngine::hasPendingKeyRotation() const {
    if (!settings_ || accountId_.isEmpty()) return false;
    return settings_
        ->value(QStringLiteral("accountSettingsSync/%1/pendingKeyRotation").arg(sanitizeGroupAccountId(accountId_)),
                false)
        .toBool();
}

void SettingsSyncEngine::setPendingKeyRotation(bool pending) {
    if (!settings_ || accountId_.isEmpty()) return;
    settings_->setValue(
        QStringLiteral("accountSettingsSync/%1/pendingKeyRotation").arg(sanitizeGroupAccountId(accountId_)), pending);
}

QJsonObject SettingsSyncEngine::exportCurrentCategoryJson(SettingsCategory cat) const {
    const DesktopOptions opts = optionsGetter_ ? optionsGetter_() : DesktopOptions{};
    const CategoryLedger &l = ledgerRef(cat);
    if (cat == SettingsCategory::Advanced) {
        return SettingsSyncCodec::exportAdvancedJson(opts, l.unknownFields);
    }
    return SettingsSyncCodec::exportBasicJson(opts, l.unknownFields);
}

void SettingsSyncEngine::applyOptionsSilently(const DesktopOptions &opts) {
    if (!optionsApplier_) return;
    applyingRemote_ = true;
    optionsApplier_(opts);
    applyingRemote_ = false;
}

void SettingsSyncEngine::notifyLocalOptionsChanged() {
    if (applyingRemote_ || accountId_.isEmpty() || kCfg_.size() != kAccountKeyBytes) return;

    bool marked = false;
    for (SettingsCategory cat : {SettingsCategory::Basic, SettingsCategory::Advanced}) {
        const bool enabled = (cat == SettingsCategory::Basic) ? syncBasicEnabled_ : syncAdvancedEnabled_;
        CategoryLedger &l = ledgerRef(cat);
        if (!enabled || l.readOnlyHigherSchema) continue;
        const QJsonObject cur = exportCurrentCategoryJson(cat);
        if (l.baseJson.isEmpty() || cur != l.baseJson) {
            if (!l.dirty) {
                l.dirty = true;
                l.pendingMutationId.clear();
                saveLedgerToSettings(cat);
            }
            marked = true;
        }
    }

    if (marked && autoSyncEnabled_) {
        debounceTimer_.start();
    }
}

void SettingsSyncEngine::syncNow() {
    if (accountId_.isEmpty() || kCfg_.size() != kAccountKeyBytes || (!syncBasicEnabled_ && !syncAdvancedEnabled_)) {
        return;
    }
    if (syncing_) {
        pendingResync_ = true;
        return;
    }
    startCycle(false);
}

void SettingsSyncEngine::syncOnceForRotation(std::function<void(bool clean)> onDone) {
    if (accountId_.isEmpty() || kCfg_.size() != kAccountKeyBytes) {
        if (onDone) onDone(false);
        return;
    }
    if (onDone) rotationWaiters_.append(std::move(onDone));
    if (syncing_) {
        pendingRotationResync_ = true;
        return;
    }
    startCycle(true);
}

void SettingsSyncEngine::startCycle(bool forceForRotation) {
    debounceTimer_.stop();
    syncing_ = true;
    epochUpgradeInFlight_ = false;
    emit syncStarted();
    runNextCategoryPull(0, forceForRotation);
}

void SettingsSyncEngine::runNextCategoryPull(int stepIdx, bool forceForRotation) {
    if (accountId_.isEmpty() || kCfg_.size() != kAccountKeyBytes) {
        finishCycle(false);
        return;
    }
    if (stepIdx >= 2) {
        runNextCategoryPush(0, forceForRotation);
        return;
    }

    const SettingsCategory cat = (stepIdx == 0) ? SettingsCategory::Basic : SettingsCategory::Advanced;
    const bool enabled = forceForRotation || (cat == SettingsCategory::Basic ? syncBasicEnabled_ : syncAdvancedEnabled_);
    if (!enabled) {
        runNextCategoryPull(stepIdx + 1, forceForRotation);
        return;
    }

    const QString expectedAccount = accountId_;
    QPointer<SettingsSyncEngine> self(this);
    client_.getSyncSettings(cat, [this, self, cat, stepIdx, forceForRotation, expectedAccount](const SyncSettingResult &res) {
        if (!self || accountId_ != expectedAccount) return;
        if (!res.status.ok) {
            emit syncError(AccountClient::localizedErrorMessage(res.status));
            finishCycle(false);
            return;
        }
        if (res.cfgKeyEpoch > cfgKeyEpoch_ && res.cfgKeyEpoch > 0 && !res.currentCfgKeyEnvelope.isEmpty()) {
            if (!tryAcceptEnvelopeUpgrade(res.cfgKeyEpoch, res.currentCfgKeyEnvelope)) {
                emit syncError(tr("云端设置校验失败，未修改本机设置"));
                finishCycle(false);
                return;
            }
        }
        if (res.notFound) {
            CategoryLedger &l = ledgerRef(cat);
            l.syncVersion = 0;
            l.syncKeyEpoch = cfgKeyEpoch_;
            l.baseJson = QJsonObject{};
            l.readOnlyHigherSchema = false;
            if (!l.dirty && ((cat == SettingsCategory::Basic && syncBasicEnabled_) ||
                             (cat == SettingsCategory::Advanced && syncAdvancedEnabled_))) {
                l.dirty = true;
            }
            saveLedgerToSettings(cat);
            runNextCategoryPull(stepIdx + 1, forceForRotation);
            return;
        }
        processRemoteRecord(cat, res, forceForRotation, [this, self, stepIdx, forceForRotation](bool ok) {
            if (!self) return;
            if (!ok) {
                finishCycle(false);
                return;
            }
            runNextCategoryPull(stepIdx + 1, forceForRotation);
        });
    });
}

void SettingsSyncEngine::processRemoteRecord(SettingsCategory cat, const SyncSettingResult &res, bool forceForRotation,
                                             std::function<void(bool ok)> done) {
    CategoryLedger &l = ledgerRef(cat);
    if (res.schemaVersion > kSettingsSyncSchemaVersion) {
        l.readOnlyHigherSchema = true;
        saveLedgerToSettings(cat);
        emit syncWarningNotice(tr("云端设置由更新版本的 AshDesk 保存，升级后再同步"));
        if (done) done(true);
        return;
    }

    const uint32_t itemEpoch = res.cfgKeyEpoch > 0 ? res.cfgKeyEpoch : cfgKeyEpoch_;
    if (itemEpoch != cfgKeyEpoch_) {
        emit syncError(tr("云端设置校验失败，未修改本机设置"));
        if (done) done(false);
        return;
    }

    QJsonObject remoteJson;
    uint16_t decodedSv = kSettingsSyncSchemaVersion;
    const SettingsParseStatus st =
        SettingsSyncCodec::openPayload(res.ciphertext, accountId_, cat, kCfg_, itemEpoch, res.version, remoteJson, &decodedSv);
    if (st == SettingsParseStatus::UnsupportedFutureSchema) {
        l.readOnlyHigherSchema = true;
        saveLedgerToSettings(cat);
        emit syncWarningNotice(tr("云端设置由更新版本的 AshDesk 保存，升级后再同步"));
        if (done) done(true);
        return;
    }
    if (st != SettingsParseStatus::Ok) {
        emit syncError(tr("云端设置校验失败，未修改本机设置"));
        if (done) done(false);
        return;
    }

    l.readOnlyHigherSchema = false;

    const bool epochAdvanced = (l.syncKeyEpoch != 0 && itemEpoch > l.syncKeyEpoch);
    if (!epochAdvanced && l.syncKeyEpoch == itemEpoch && res.version <= l.syncVersion) {
        saveLedgerToSettings(cat);
        if (done) done(true);
        return;
    }

    const DesktopOptions curOpts = optionsGetter_ ? optionsGetter_() : DesktopOptions{};
    const QJsonObject localJson = exportCurrentCategoryJson(cat);
    const QString peerName =
        res.updatedByDeviceName.trimmed().isEmpty() ? tr("另一台设备") : res.updatedByDeviceName.trimmed();

    // First sync (localVersion == 0) with factory defaults: silently adopt cloud without conflict prompt.
    if (l.syncVersion == 0 && !epochAdvanced) {
        const bool isDefault = (cat == SettingsCategory::Basic) ? SettingsSyncCodec::isAllBasicDefault(curOpts)
                                                                : SettingsSyncCodec::isAllAdvancedDefault(curOpts);
        if (isDefault || !l.dirty) {
            // Even when !dirty, check if local options actually differ from defaults before silent apply.
            if (isDefault) {
                l.syncVersion = res.version;
                l.syncKeyEpoch = itemEpoch;
                l.baseJson = remoteJson;
                l.dirty = false;
                l.pendingMutationId.clear();
                saveLedgerToSettings(cat);
                applyRemoteCategoryToOptions(cat, remoteJson, [done = std::move(done)] {
                    if (done) done(true);
                });
                return;
            }
        }
        const SettingsMergeResult cmp = SettingsSyncCodec::mergeThreeWay(cat, localJson, remoteJson, {}, peerName);
        if (cmp.conflicts.isEmpty()) {
            l.syncVersion = res.version;
            l.syncKeyEpoch = itemEpoch;
            l.baseJson = remoteJson;
            l.dirty = false;
            l.pendingMutationId.clear();
            saveLedgerToSettings(cat);
            applyRemoteCategoryToOptions(cat, remoteJson, [done = std::move(done)] {
                if (done) done(true);
            });
            return;
        }
        SettingsSyncConflictState state;
        state.category = cat;
        state.remoteVersion = res.version;
        state.remoteEpoch = itemEpoch;
        state.remoteDeviceName = peerName;
        state.remoteUpdatedAtMs = res.updatedAtMs;
        state.remoteJson = remoteJson;
        state.items = cmp.conflicts;
        activeConflict_ = std::move(state);
        saveLedgerToSettings(cat);
        emit conflictsChanged();
        if (done) done(true);
        return;
    }

    // Subsequent pull (including cross-epoch reconnection): clean adopts remote; dirty merges 3-way against old baseJson.
    if (!l.dirty) {
        l.syncVersion = res.version;
        l.syncKeyEpoch = itemEpoch;
        l.baseJson = remoteJson;
        l.pendingMutationId.clear();
        saveLedgerToSettings(cat);
        applyRemoteCategoryToOptions(cat, remoteJson, [done = std::move(done)] {
            if (done) done(true);
        });
        return;
    }

    const SettingsMergeResult merged = SettingsSyncCodec::mergeThreeWay(cat, localJson, remoteJson, l.baseJson, peerName);
    if (!merged.conflicts.isEmpty()) {
        if (forceForRotation) {
            // During forced device-removal rotation sync, surface conflict cleanly while preserving local edits.
        }
        SettingsSyncConflictState state;
        state.category = cat;
        state.remoteVersion = res.version;
        state.remoteEpoch = itemEpoch;
        state.remoteDeviceName = peerName;
        state.remoteUpdatedAtMs = res.updatedAtMs;
        state.remoteJson = remoteJson;
        state.items = merged.conflicts;
        activeConflict_ = std::move(state);
        saveLedgerToSettings(cat);
        emit conflictsChanged();
        if (done) done(true);
        return;
    }

    l.syncVersion = res.version;
    l.syncKeyEpoch = itemEpoch;
    l.baseJson = remoteJson;
    l.dirty = true;
    l.pendingMutationId.clear();
    saveLedgerToSettings(cat);
    applyRemoteCategoryToOptions(cat, merged.mergedJson, [done = std::move(done)] {
        if (done) done(true);
    });
}

void SettingsSyncEngine::applyRemoteCategoryToOptions(SettingsCategory cat, const QJsonObject &json,
                                                      std::function<void()> onDone) {
    DesktopOptions next = optionsGetter_ ? optionsGetter_() : DesktopOptions{};
    CategoryLedger &l = ledgerRef(cat);
    if (cat == SettingsCategory::Basic) {
        SettingsSyncCodec::applyBasicJson(json, next, &l.unknownFields);
        saveLedgerToSettings(cat);
        applyOptionsSilently(next);
        if (onDone) onDone();
        return;
    }

    DesktopOptions candidate = next;
    SettingsSyncCodec::applyAdvancedJson(json, candidate, &l.unknownFields);
    saveLedgerToSettings(cat);

    const bool proxyChanged = (candidate.proxyType != next.proxyType ||
                               candidate.proxyAddress != next.proxyAddress ||
                               candidate.proxyUsername != next.proxyUsername);
    if (!proxyChanged || candidate.proxyType == 0) {
        pendingProxyCandidate_.reset();
        applyOptionsSilently(candidate);
        if (onDone) onDone();
        return;
    }

    // Apply non-proxy advanced fields first, keeping current proxy untouched until preflight passes!
    DesktopOptions nonProxyUpdated = candidate;
    nonProxyUpdated.proxyType = next.proxyType;
    nonProxyUpdated.proxyAddress = next.proxyAddress;
    nonProxyUpdated.proxyUsername = next.proxyUsername;
    applyOptionsSilently(nonProxyUpdated);

    PendingProxyCandidate proxyCand{candidate.proxyType, candidate.proxyAddress, candidate.proxyUsername};
    pendingProxyCandidate_ = proxyCand;
    runProxyPreflight(proxyCand, std::move(onDone));
}

void SettingsSyncEngine::runProxyPreflight(const PendingProxyCandidate &candidate, std::function<void()> onDone) {
    if (candidate.proxyType == 0) {
        if (onDone) onDone();
        return;
    }
    const bool needsPass = !candidate.proxyUsername.trimmed().isEmpty();
    const bool hasPass = proxyPasswordReady_ ? proxyPasswordReady_() : false;
    if (needsPass && !hasPass) {
        emit syncWarningNotice(
            tr("同步来的联网代理（%1）需要密码，解锁「密码与密钥」后再启用").arg(candidate.proxyAddress));
        if (onDone) onDone();
        return;
    }

    DesktopOptions probeOpts = optionsGetter_ ? optionsGetter_() : DesktopOptions{};
    probeOpts.proxyType = candidate.proxyType;
    probeOpts.proxyAddress = candidate.proxyAddress;
    probeOpts.proxyUsername = candidate.proxyUsername;

    QPointer<SettingsSyncEngine> self(this);
    const QString expectedAccount = accountId_;
    client_.probeAccountMetaWithProxy(
        probeOpts, kProxyPreflightTimeoutMs,
        [this, self, expectedAccount, candidate, onDone = std::move(onDone)](bool reachable) {
            if (!self) return;
            if (accountId_ != expectedAccount) {
                if (onDone) onDone();
                return;
            }
            if (!reachable) {
                emit syncWarningNotice(
                    tr("同步来的联网代理（%1）连不上账号服务器，已暂不启用").arg(candidate.proxyAddress));
                if (onDone) onDone();
                return;
            }
            pendingProxyCandidate_.reset();
            DesktopOptions updated = optionsGetter_ ? optionsGetter_() : DesktopOptions{};
            updated.proxyType = candidate.proxyType;
            updated.proxyAddress = candidate.proxyAddress;
            updated.proxyUsername = candidate.proxyUsername;
            applyOptionsSilently(updated);
            if (onDone) onDone();
        });
}

void SettingsSyncEngine::retryPendingProxyPreflight() {
    if (!pendingProxyCandidate_.has_value() || accountId_.isEmpty()) return;
    runProxyPreflight(*pendingProxyCandidate_, {});
}

void SettingsSyncEngine::runNextCategoryPush(int stepIdx, bool forceForRotation) {
    if (accountId_.isEmpty() || kCfg_.size() != kAccountKeyBytes) {
        finishCycle(false);
        return;
    }
    if (stepIdx >= 2) {
        finishCycle(!activeConflict_.has_value());
        return;
    }

    const SettingsCategory cat = (stepIdx == 0) ? SettingsCategory::Basic : SettingsCategory::Advanced;
    const bool enabled = (cat == SettingsCategory::Basic) ? syncBasicEnabled_ : syncAdvancedEnabled_;
    CategoryLedger &l = ledgerRef(cat);
    if (!enabled || !l.dirty || l.readOnlyHigherSchema ||
        (activeConflict_.has_value() && activeConflict_->category == cat)) {
        runNextCategoryPush(stepIdx + 1, forceForRotation);
        return;
    }

    if (l.pendingMutationId.isEmpty()) {
        l.pendingMutationId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        saveLedgerToSettings(cat);
    }
    const QJsonObject payloadJson = exportCurrentCategoryJson(cat);
    const uint64_t baseVer = l.syncVersion;
    const uint64_t targetVer = baseVer + 1;
    const QByteArray ct =
        SettingsSyncCodec::sealPayload(payloadJson, accountId_, cat, kCfg_, cfgKeyEpoch_, targetVer);
    if (ct.isEmpty() || ct.size() > kSettingsMaxCiphertextBytes) {
        emit syncError(tr("设置同步包超过大小限制"));
        finishCycle(false);
        return;
    }

    SyncSettingPutRequest req;
    req.baseVersion = baseVer;
    req.clientMutationId = l.pendingMutationId;
    req.cfgKeyEpoch = cfgKeyEpoch_;
    req.schemaVersion = kSettingsSyncSchemaVersion;
    req.ciphertext = ct;

    const QString expectedAccount = accountId_;
    QPointer<SettingsSyncEngine> self(this);
    client_.putSyncSettings(
        cat, req,
        [this, self, cat, stepIdx, forceForRotation, expectedAccount, payloadJson](const SyncSettingPutResult &res) {
            if (!self || accountId_ != expectedAccount) return;
            if (res.status.ok) {
                CategoryLedger &cur = ledgerRef(cat);
                cur.syncVersion = res.version;
                cur.syncKeyEpoch = cfgKeyEpoch_;
                cur.baseJson = payloadJson;
                cur.dirty = false;
                cur.pendingMutationId.clear();
                saveLedgerToSettings(cat);
                runNextCategoryPush(stepIdx + 1, forceForRotation);
                return;
            }
            if (res.epochMismatch) {
                if (!epochUpgradeInFlight_ && res.cfgKeyEpoch > cfgKeyEpoch_ && !res.currentCfgKeyEnvelope.isEmpty() &&
                    tryAcceptEnvelopeUpgrade(res.cfgKeyEpoch, res.currentCfgKeyEnvelope)) {
                    epochUpgradeInFlight_ = true;
                    runNextCategoryPull(0, forceForRotation);
                    return;
                }
                emit syncError(AccountClient::localizedErrorMessage(res.status));
                finishCycle(false);
                return;
            }
            if (res.status.httpStatus == 409 && res.serverRecord.has_value()) {
                processRemoteRecord(cat, *res.serverRecord, forceForRotation,
                                    [this, self, stepIdx, forceForRotation](bool ok) {
                                        if (!self) return;
                                        if (!ok) {
                                            finishCycle(false);
                                            return;
                                        }
                                        runNextCategoryPush(stepIdx, forceForRotation);
                                    });
                return;
            }
            emit syncError(AccountClient::localizedErrorMessage(res.status));
            finishCycle(false);
        });
}

void SettingsSyncEngine::finishCycle(bool clean) {
    syncing_ = false;
    emit syncFinished(clean);
    if (pendingRotationResync_) {
        pendingRotationResync_ = false;
        pendingResync_ = false;
        startCycle(true);
        return;
    }
    if (pendingResync_) {
        pendingResync_ = false;
        syncNow();
        return;
    }
    const auto waiters = std::exchange(rotationWaiters_, {});
    for (const auto &w : waiters) {
        if (w) w(clean);
    }
}

bool SettingsSyncEngine::tryAcceptEnvelopeUpgrade(uint32_t newEpoch, const QByteArray &envelope) {
    if (cfgWrapKey_.size() != kAccountKeyBytes || envelope.isEmpty() || newEpoch <= cfgKeyEpoch_) return false;
    const QByteArray aad = buildCfgKeyAad(accountId_, newEpoch);
    const std::optional<QByteArray> unwrapped = aeadOpen(cfgWrapKey_, envelope, aad);
    if (!unwrapped.has_value() || unwrapped->size() != kAccountKeyBytes) return false;
    secureWipe(kCfg_);
    kCfg_ = *unwrapped;
    cfgKeyEpoch_ = newEpoch;
    emit sessionCfgKeyUpdated(kCfg_, envelope, cfgKeyEpoch_);
    return true;
}

QList<SyncConflictEntry> SettingsSyncEngine::buildConflictDialogEntries() const {
    QList<SyncConflictEntry> out;
    if (!activeConflict_.has_value()) return out;
    const QString catTag = (activeConflict_->category == SettingsCategory::Advanced)
                               ? QStringLiteral("advanced")
                               : QStringLiteral("basic");
    out.reserve(activeConflict_->items.size());
    for (const SettingsSettingConflict &item : activeConflict_->items) {
        SyncConflictEntry e;
        e.id = catTag + u':' + item.key;
        e.itemTitle = item.label;
        e.diffSummary = item.summaryLine;
        e.remoteDeviceName = activeConflict_->remoteDeviceName;
        e.localTimeMs = QDateTime::currentMSecsSinceEpoch();
        e.remoteTimeMs = activeConflict_->remoteUpdatedAtMs;
        out.append(std::move(e));
    }
    return out;
}

void SettingsSyncEngine::resolveConflictUseRemote() {
    if (!activeConflict_.has_value()) return;
    const SettingsSyncConflictState conflict = std::move(*activeConflict_);
    activeConflict_.reset();
    CategoryLedger &l = ledgerRef(conflict.category);
    l.syncVersion = conflict.remoteVersion;
    l.syncKeyEpoch = conflict.remoteEpoch;
    l.baseJson = conflict.remoteJson;
    l.dirty = false;
    l.pendingMutationId.clear();
    saveLedgerToSettings(conflict.category);
    applyRemoteCategoryToOptions(conflict.category, conflict.remoteJson,
                                 [self = QPointer<SettingsSyncEngine>(this)] {
                                     if (self) emit self->conflictsChanged();
                                 });
}

void SettingsSyncEngine::resolveConflictUseLocal() {
    if (!activeConflict_.has_value()) return;
    const SettingsSyncConflictState conflict = std::move(*activeConflict_);
    activeConflict_.reset();
    CategoryLedger &l = ledgerRef(conflict.category);
    l.syncVersion = conflict.remoteVersion;
    l.syncKeyEpoch = conflict.remoteEpoch;
    l.baseJson = conflict.remoteJson;
    l.dirty = true;
    l.pendingMutationId.clear();
    saveLedgerToSettings(conflict.category);
    emit conflictsChanged();
    syncNow();
}

void SettingsSyncEngine::deferConflict() { emit conflictsChanged(); }

uint64_t SettingsSyncEngine::syncedVersion(SettingsCategory category) const {
    return ledgerRef(category).syncVersion;
}

QByteArray SettingsSyncEngine::encryptForRotation(SettingsCategory category, QByteArrayView newKCfg32,
                                                  uint32_t newEpoch) const {
    if (accountId_.isEmpty() || newKCfg32.size() != kAccountKeyBytes || newEpoch == 0) return {};
    const QJsonObject json = exportCurrentCategoryJson(category);
    return SettingsSyncCodec::sealPayload(json, accountId_, category, newKCfg32, newEpoch, 1);
}

void SettingsSyncEngine::commitKeyRotation(const QByteArray &newKCfg32, uint32_t newEpoch) {
    if (newKCfg32.size() != kAccountKeyBytes || newEpoch == 0) return;
    secureWipe(kCfg_);
    kCfg_ = newKCfg32;
    cfgKeyEpoch_ = newEpoch;
    for (SettingsCategory cat : {SettingsCategory::Basic, SettingsCategory::Advanced}) {
        CategoryLedger &l = ledgerRef(cat);
        l.syncVersion = 1;
        l.syncKeyEpoch = newEpoch;
        l.baseJson = exportCurrentCategoryJson(cat);
        l.dirty = false;
        l.pendingMutationId.clear();
        saveLedgerToSettings(cat);
    }
    setPendingKeyRotation(false);
}

} // namespace ashdesk
