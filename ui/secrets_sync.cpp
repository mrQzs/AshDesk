#include "secrets_sync.h"

#include "e2ee_crypto.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <QMessageAuthenticationCode>
#include <QPointer>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <cstring>

namespace ashdesk {

namespace {

constexpr char kSecIdDomain[] = "ashdesk-sec-id-v1";
constexpr char kSecItemAadPrefix[] = "ashdesk-sec-item-v1";
constexpr qsizetype kPadBucketSize = 256;
constexpr int kSecretsPullPageLimit = 100;
constexpr int kAutoSyncDebounceMs = 500;

QByteArray accountId16Bytes(const QString &accountId) {
    const QUuid uuid = QUuid::fromString(accountId.trimmed());
    if (!uuid.isNull()) {
        return uuid.toRfc4122();
    }
    return QCryptographicHash::hash(accountId.toUtf8(), QCryptographicHash::Sha256).left(16);
}

bool validSecretItemKey(const QString &itemKey) {
    return (itemKey.startsWith(QLatin1String("fpw:")) && itemKey.size() > 4) ||
           itemKey == QLatin1String("proxy:default") || itemKey == QLatin1String("psk:default");
}

QString kindToString(SecretItemKind kind) {
    switch (kind) {
    case SecretItemKind::FixedPassword:
        return QStringLiteral("fixed_password");
    case SecretItemKind::ProxyPassword:
        return QStringLiteral("proxy_password");
    case SecretItemKind::Psk:
        return QStringLiteral("psk");
    }
    return QStringLiteral("fixed_password");
}

std::optional<SecretItemKind> stringToKind(const QString &s) {
    if (s == QLatin1String("fixed_password")) return SecretItemKind::FixedPassword;
    if (s == QLatin1String("proxy_password")) return SecretItemKind::ProxyPassword;
    if (s == QLatin1String("psk")) return SecretItemKind::Psk;
    return std::nullopt;
}

} // namespace

SecretsSyncEngine::SecretsSyncEngine(CredentialVault &vault, AccountClient &client, QObject *parent)
    : QObject(parent), vault_(vault), client_(client) {
    autoSyncDebounceTimer_.setSingleShot(true);
    autoSyncDebounceTimer_.setInterval(kAutoSyncDebounceMs);
    connect(&autoSyncDebounceTimer_, &QTimer::timeout, this, [this] {
        if (syncEnabled_ && autoSyncEnabled_ && isUnlocked()) {
            syncNow();
        }
    });
    connect(&vault_, &CredentialVault::secretMutationOccurred, this, [this] {
        if (syncEnabled_ && autoSyncEnabled_ && isUnlocked()) {
            autoSyncDebounceTimer_.start();
        }
    });
}

void SecretsSyncEngine::setSessionContext(const AccountSessionData *session, bool syncSecretsEnabled,
                                          bool autoSyncEnabled) {
    autoSyncEnabled_ = autoSyncEnabled;
    if (!session) {
        ++sessionGeneration_;
        ++syncGeneration_;
        clearRuntimeKey();
        session_.reset();
        syncEnabled_ = false;
        syncInFlight_ = false;
        syncPendingAgain_ = false;
        knownCloudVersions_.clear();
        tombstoneMutationIds_.clear();
        pushQueue_.clear();
        autoSyncDebounceTimer_.stop();
        return;
    }

    const bool accountChanged = !session_.has_value() || session_->accountId != session->accountId;
    session_ = *session;
    syncEnabled_ = syncSecretsEnabled;

    if (accountChanged) {
        ++sessionGeneration_;
        ++syncGeneration_;
        clearRuntimeKey();
        syncInFlight_ = false;
        syncPendingAgain_ = false;
        knownCloudVersions_.clear();
        tombstoneMutationIds_.clear();
        pushQueue_.clear();
    }

    if (!syncEnabled_) {
        ++syncGeneration_;
        clearRuntimeKey();
        autoSyncDebounceTimer_.stop();
        return;
    }

    vault_.bindSyncedAccount(session_->accountId);
    if (!isUnlocked()) {
        if (const std::optional<CredentialVault::CachedSecKey> cached = vault_.loadCachedSecKey(session_->accountId)) {
            if (cached->kSec.size() == 32 && cached->secKeyEpoch > 0) {
                secKey_ = cached->kSec;
                secKeyEpoch_ = cached->secKeyEpoch;
            }
        }
    }
}

void SecretsSyncEngine::setAutoSyncEnabled(bool autoSyncEnabled) {
    autoSyncEnabled_ = autoSyncEnabled;
    if (!autoSyncEnabled_) {
        autoSyncDebounceTimer_.stop();
    }
}

void SecretsSyncEngine::clearSessionContext(bool purgeCloudSyncedEntries) {
    ++sessionGeneration_;
    ++syncGeneration_;
    clearRuntimeKey();
    session_.reset();
    syncEnabled_ = false;
    syncInFlight_ = false;
    syncPendingAgain_ = false;
    enableCheckInFlight_ = false;
    diskHasPsk_ = false;
    diskPskRaw_.reset();
    knownCloudVersions_.clear();
    tombstoneMutationIds_.clear();
    pushQueue_.clear();
    autoSyncDebounceTimer_.stop();

    vault_.clearCachedSecKey();
    if (purgeCloudSyncedEntries) {
        vault_.purgeCloudSyncedEntries();
        vault_.resetSyncState();
    }
    vault_.save();
}

void SecretsSyncEngine::setUnlockedKey(QByteArrayView secKey32, uint32_t secKeyEpoch, bool persistToCache) {
    secureWipe(secKey_);
    if (secKey32.size() == 32 && secKeyEpoch > 0) {
        secKey_ = secKey32.toByteArray();
        secKeyEpoch_ = secKeyEpoch;
        if (session_.has_value()) {
            vault_.bindSyncedAccount(session_->accountId);
            vault_.setSyncCursor(vault_.localSecretsSyncSeq(), secKeyEpoch_);
            if (persistToCache) {
                vault_.saveCachedSecKey(session_->accountId, secKeyEpoch_, secKey_);
            }
        }
        vault_.save();
    } else {
        secKeyEpoch_ = 0;
    }
}

void SecretsSyncEngine::clearRuntimeKey() {
    secureWipe(secKey_);
    secKeyEpoch_ = 0;
}

void SecretsSyncEngine::applyCloudSecretsCleared() {
    ++sessionGeneration_;
    ++syncGeneration_;
    clearRuntimeKey();
    syncEnabled_ = false;
    syncInFlight_ = false;
    syncPendingAgain_ = false;
    knownCloudVersions_.clear();
    tombstoneMutationIds_.clear();
    pushQueue_.clear();
    autoSyncDebounceTimer_.stop();

    vault_.clearCachedSecKey();
    vault_.purgeCloudSyncedEntries();
    vault_.resetSyncState();
    vault_.save();
    emit cloudSecretsClearedRemote();
}

bool SecretsSyncEngine::isUnlocked() const {
    return session_.has_value() && secKey_.size() == 32 && secKeyEpoch_ > 0;
}

void SecretsSyncEngine::setLocalPskFetcher(LocalPskFetcher fetcher) { localPskFetcher_ = std::move(fetcher); }

void SecretsSyncEngine::beginInteractiveEnable() {
    if (!session_.has_value() || enableCheckInFlight_) return;
    enableCheckInFlight_ = true;
    const QString expectedAccountId = session_->accountId;
    const uint64_t expectedSessionGen = sessionGeneration_;
    QPointer<SecretsSyncEngine> self(this);
    client_.getSecretsEnvelope([this, self, expectedAccountId, expectedSessionGen](const SecretsEnvelopeResponse &env) {
        if (!self) return;
        if (sessionGeneration_ != expectedSessionGen) return;
        enableCheckInFlight_ = false;
        if (!session_.has_value() || session_->accountId != expectedAccountId) return;

        if (!env.status.ok) {
            emit syncError(AccountClient::localizedErrorMessage(env.status));
            return;
        }
        if (!env.configured) {
            clearRuntimeKey();
            vault_.clearCachedSecKey();
            emit setupPassphraseRequired(env.secKeyEpoch);
            return;
        }
        if (isUnlocked() && secKeyEpoch_ == env.secKeyEpoch) {
            emit interactiveEnableReady();
            return;
        }
        const bool epochChanged = (vault_.localSecEpoch() > 0 && vault_.localSecEpoch() != env.secKeyEpoch);
        clearRuntimeKey();
        vault_.clearCachedSecKey();
        emit unlockPassphraseRequired(env, epochChanged);
    });
}

void SecretsSyncEngine::syncNow() {
    if (!session_.has_value() || !syncEnabled_) return;
    if (syncInFlight_) {
        syncPendingAgain_ = true;
        return;
    }
    syncInFlight_ = true;
    syncPendingAgain_ = false;
    diskHasPsk_ = false;
    diskPskRaw_.reset();
    const uint64_t expectedSyncGen = ++syncGeneration_;
    emit syncStarted();

    const QString expectedAccountId = session_->accountId;
    QPointer<SecretsSyncEngine> self(this);
    const auto startEnvelopeStep = [this, self, expectedAccountId, expectedSyncGen]() {
        if (!self || syncGeneration_ != expectedSyncGen) return;
        if (!session_.has_value() || !syncEnabled_ || session_->accountId != expectedAccountId) {
            finishSyncCycle(false);
            return;
        }
        client_.getSecretsEnvelope([this, self, expectedAccountId, expectedSyncGen](const SecretsEnvelopeResponse &env) {
            if (!self || syncGeneration_ != expectedSyncGen) return;
            if (!session_.has_value() || !syncEnabled_ || session_->accountId != expectedAccountId) {
                finishSyncCycle(false);
                return;
            }
            if (!env.status.ok) {
                emit syncError(AccountClient::localizedErrorMessage(env.status));
                finishSyncCycle(false);
                return;
            }
            if (!env.configured) {
                if (vault_.secretsAccountId() == expectedAccountId && vault_.localSecEpoch() > 0) {
                    applyCloudSecretsCleared();
                    emit syncStatusNotice(tr("云端凭据库已被清空，已关闭本机的密码与密钥同步"));
                    finishSyncCycle(true);
                } else {
                    clearRuntimeKey();
                    vault_.clearCachedSecKey();
                    finishSyncCycle(false);
                    emit setupPassphraseRequired(env.secKeyEpoch);
                }
                return;
            }

            if (!isUnlocked() || secKeyEpoch_ != env.secKeyEpoch) {
                const bool epochChanged = (vault_.localSecEpoch() > 0 && vault_.localSecEpoch() != env.secKeyEpoch);
                clearRuntimeKey();
                vault_.clearCachedSecKey();
                finishSyncCycle(false);
                emit unlockPassphraseRequired(env, epochChanged);
                return;
            }

            runPullPage(vault_.localSecretsSyncSeq());
        });
    };

    if (localPskFetcher_) {
        localPskFetcher_([this, self, startEnvelopeStep, expectedSyncGen](bool hasDiskPsk, std::optional<QByteArray> pskRaw) {
            if (!self || syncGeneration_ != expectedSyncGen) return;
            diskHasPsk_ = hasDiskPsk;
            diskPskRaw_ = std::move(pskRaw);
            startEnvelopeStep();
        });
    } else {
        if (const SecretEntry *existingPsk = vault_.findEntry(CredentialVault::itemKeyForPsk())) {
            if (!existingPsk->secretValue.isEmpty() && !existingPsk->fromCloudSync) {
                diskHasPsk_ = true;
                diskPskRaw_ = existingPsk->secretValue;
            }
        }
        startEnvelopeStep();
    }
}

void SecretsSyncEngine::runPullPage(uint64_t sinceSeq) {
    if (!session_.has_value() || !syncEnabled_ || !isUnlocked()) {
        finishSyncCycle(false);
        return;
    }
    const QString expectedAccountId = session_->accountId;
    const uint32_t expectedEpoch = secKeyEpoch_;
    const uint64_t expectedSyncGen = syncGeneration_;
    QPointer<SecretsSyncEngine> self(this);
    client_.pullSyncSecrets(sinceSeq, kSecretsPullPageLimit,
                            [this, self, sinceSeq, expectedAccountId, expectedEpoch, expectedSyncGen](const SecretsPullResult &res) {
                                if (!self || syncGeneration_ != expectedSyncGen) return;
                                if (!session_.has_value() || !syncEnabled_ ||
                                    session_->accountId != expectedAccountId || secKeyEpoch_ != expectedEpoch) {
                                    finishSyncCycle(false);
                                    return;
                                }
                                if (!res.status.ok) {
                                    // Quota eviction moved the retained floor past our cursor: restart from 0.
                                    if (sinceSeq > 0 && (res.status.httpStatus == 410 ||
                                                         res.status.errorCode == QLatin1String("cursor_expired"))) {
                                        knownCloudVersions_.clear();
                                        vault_.setSyncCursor(0, secKeyEpoch_);
                                        runPullPage(0);
                                        return;
                                    }
                                    emit syncError(AccountClient::localizedErrorMessage(res.status));
                                    finishSyncCycle(false);
                                    return;
                                }
                                if (res.secKeyEpoch > 0 && res.secKeyEpoch != secKeyEpoch_) {
                                    clearRuntimeKey();
                                    vault_.clearCachedSecKey();
                                    finishSyncCycle(false);
                                    syncNow();
                                    return;
                                }

                                bool sawTamper = false;
                                for (const SyncSecretItem &item : res.items) {
                                    if (!applyPulledItem(item)) {
                                        sawTamper = true;
                                    }
                                }
                                if (sawTamper) {
                                    emit syncStatusNotice(tr("检测到异常加密凭据条目，已拒绝并忽略"));
                                }

                                vault_.setSyncCursor(std::max(vault_.localSecretsSyncSeq(), res.serverSeq),
                                                     secKeyEpoch_);
                                vault_.save();

                                if (res.hasMore) {
                                    runPullPage(res.serverSeq);
                                    return;
                                }
                                beginPushQueue();
                            });
}

bool SecretsSyncEngine::applyPulledItem(const SyncSecretItem &item) {
    bool tamperRejected = false;
    const std::optional<DecryptedSecretPayload> opened =
        openAndVerifySecretItem(item, session_->accountId, secKey_, &tamperRejected);
    if (!opened.has_value()) {
        return !tamperRejected;
    }

    if (item.version > 0) {
        knownCloudVersions_.insert(opened->itemKey, item.version);
    }

    if (opened->deleted) {
        const SecretEntry *local = vault_.findEntry(opened->itemKey);
        if (local && !local->dirty && local->fromCloudSync) {
            if (opened->kind == SecretItemKind::ProxyPassword) {
                emit cloudProxyPasswordDeleted();
            }
            vault_.removeEntry(opened->itemKey, false);
        }
        return true;
    }

    const SecretEntry *local = vault_.findEntry(opened->itemKey);
    if (opened->kind == SecretItemKind::Psk) {
        const bool localVaultDiffers = local && !local->fromCloudSync && !local->secretValue.isEmpty() &&
                                       local->secretValue != opened->secret;
        const bool diskDiffersOrUnreadable =
            diskHasPsk_ && (!diskPskRaw_.has_value() || diskPskRaw_->isEmpty() || *diskPskRaw_ != opened->secret);
        if (localVaultDiffers || diskDiffersOrUnreadable) {
            const QByteArray localBytes =
                diskPskRaw_.has_value() && !diskPskRaw_->isEmpty()
                    ? *diskPskRaw_
                    : (local ? local->secretValue : QByteArray());
            emit pskConflictDetected(localBytes, opened->secret, item.version);
            return true;
        }
        SecretEntry entry;
        entry.itemKey = opened->itemKey;
        entry.secretValue = opened->secret;
        entry.fromCloudSync = true;
        entry.updatedAt = opened->updatedAtMs > 0 ? opened->updatedAtMs : QDateTime::currentMSecsSinceEpoch();
        entry.syncVersion = item.version;
        entry.syncSecEpoch = item.keyEpoch;
        entry.dirty = false;
        vault_.upsertEntry(entry, false);
        vault_.setPskImportedFromCloud(true);
        emit cloudPskReceived(opened->secret);
        return true;
    }

    // Preserve unsynced local entries (including non-cloud entries whose secret differs) against silent clobber.
    if (local && (local->dirty || (!local->fromCloudSync && local->secretValue != opened->secret))) {
        return true;
    }

    SecretEntry entry;
    entry.itemKey = opened->itemKey;
    entry.secretValue = opened->secret;
    entry.fromCloudSync = true;
    entry.updatedAt = opened->updatedAtMs > 0 ? opened->updatedAtMs : QDateTime::currentMSecsSinceEpoch();
    entry.syncVersion = item.version;
    entry.syncSecEpoch = item.keyEpoch;
    entry.dirty = false;
    vault_.upsertEntry(entry, false);
    if (opened->kind == SecretItemKind::ProxyPassword) {
        emit cloudProxyPasswordReceived(opened->secret);
    }
    return true;
}

void SecretsSyncEngine::beginPushQueue() {
    if (!session_.has_value() || !syncEnabled_ || !isUnlocked()) {
        finishSyncCycle(false);
        return;
    }
    pushQueue_.clear();
    const QList<SecretEntry> all = vault_.entries();
    for (const SecretEntry &entry : all) {
        if (entry.dirty || (!entry.fromCloudSync && entry.syncVersion == 0)) {
            PendingPushOp op;
            op.deleted = false;
            op.entry = entry;
            op.itemKey = entry.itemKey;
            pushQueue_.append(std::move(op));
        }
    }
    const QStringList tombs = vault_.pendingTombstoneKeys();
    for (const QString &key : tombs) {
        if (!validSecretItemKey(key)) continue;
        PendingPushOp op;
        op.deleted = true;
        op.itemKey = key;
        op.entry.itemKey = key;
        pushQueue_.append(std::move(op));
    }
    pushNextOp();
}

void SecretsSyncEngine::pushNextOp() {
    if (!session_.has_value() || !syncEnabled_ || !isUnlocked()) {
        pushQueue_.clear();
        finishSyncCycle(false);
        return;
    }
    if (pushQueue_.isEmpty()) {
        vault_.save();
        finishSyncCycle(true);
        return;
    }

    PendingPushOp op = pushQueue_.takeFirst();
    const QString expectedAccountId = session_->accountId;
    const uint32_t epoch = secKeyEpoch_;

    QString mutationId;
    uint64_t baseVer = 0;
    if (op.deleted) {
        baseVer = op.baseVersionOverride.has_value() ? *op.baseVersionOverride : knownCloudVersions_.value(op.itemKey, 0);
        mutationId = tombstoneMutationIds_.value(op.itemKey);
        if (mutationId.isEmpty()) {
            mutationId = QUuid::createUuid().toString(QUuid::WithoutBraces);
            tombstoneMutationIds_.insert(op.itemKey, mutationId);
        }
    } else {
        baseVer = op.entry.syncVersion;
        if (baseVer == 0 && knownCloudVersions_.contains(op.itemKey) && op.entry.fromCloudSync) {
            baseVer = knownCloudVersions_.value(op.itemKey);
        }
        SecretEntry *mut = vault_.findMutableEntry(op.itemKey);
        if (mut) {
            if (mut->pendingMutationId.isEmpty()) {
                mut->pendingMutationId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                vault_.save();
            }
            mutationId = mut->pendingMutationId;
        } else {
            mutationId = !op.entry.pendingMutationId.isEmpty()
                             ? op.entry.pendingMutationId
                             : QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
    }
    const uint64_t targetVer = baseVer + 1;

    SyncSecretPutRequest req;
    req.secretIdHex = computeSecretIdHex(secKey_, op.itemKey);
    req.baseVersion = baseVer;
    req.clientMutationId = mutationId;
    req.keyEpoch = epoch;
    req.deleted = op.deleted;
    req.ciphertext = sealSecretEntryCiphertext(op.entry, op.deleted, expectedAccountId, secKey_, epoch, targetVer);

    const uint64_t expectedSyncGen = syncGeneration_;
    QPointer<SecretsSyncEngine> self(this);
    client_.putSyncSecret(req, [this, self, op, expectedAccountId, epoch, expectedSyncGen](const SyncSecretPutResult &res) mutable {
        if (!self || syncGeneration_ != expectedSyncGen) return;
        if (!session_.has_value() || !syncEnabled_ || session_->accountId != expectedAccountId ||
            secKeyEpoch_ != epoch) {
            pushQueue_.clear();
            finishSyncCycle(false);
            return;
        }
        if (res.status.ok) {
            if (op.deleted) {
                tombstoneMutationIds_.remove(op.itemKey);
                knownCloudVersions_.insert(op.itemKey, res.version);
                vault_.removePendingTombstoneKey(op.itemKey);
            } else {
                knownCloudVersions_.insert(op.itemKey, res.version);
                if (SecretEntry *latest = vault_.findMutableEntry(op.itemKey)) {
                    if (latest->secretValue == op.entry.secretValue) {
                        latest->dirty = false;
                        latest->syncVersion = res.version;
                        latest->syncSecEpoch = epoch;
                        latest->pendingMutationId.clear();
                    }
                }
            }
            vault_.setSyncCursor(std::max(vault_.localSecretsSyncSeq(), res.syncSeq), epoch);
            pushNextOp();
            return;
        }
        if (res.status.httpStatus == 409) {
            if (res.currentSecEpoch > 0 && res.currentSecEpoch != epoch) {
                pushQueue_.clear();
                clearRuntimeKey();
                vault_.clearCachedSecKey();
                finishSyncCycle(false);
                syncNow();
                return;
            }
            if (op.deleted && res.serverRecord.has_value() && res.serverRecord->keyEpoch == epoch) {
                knownCloudVersions_.insert(op.itemKey, res.serverRecord->version);
                if (res.serverRecord->deleted) {
                    tombstoneMutationIds_.remove(op.itemKey);
                    vault_.removePendingTombstoneKey(op.itemKey);
                    pushNextOp();
                    return;
                }
                if (!op.retriedTombstoneCas) {
                    op.baseVersionOverride = res.serverRecord->version;
                    op.retriedTombstoneCas = true;
                    tombstoneMutationIds_.insert(op.itemKey, QUuid::createUuid().toString(QUuid::WithoutBraces));
                    pushQueue_.prepend(std::move(op));
                    pushNextOp();
                    return;
                }
            }
            // 409 version conflict on live item: preserve local entry intact without silently clobbering.
            pushNextOp();
            return;
        }
        pushQueue_.clear();
        emit syncError(AccountClient::localizedErrorMessage(res.status));
        finishSyncCycle(false);
    });
}

void SecretsSyncEngine::finishSyncCycle(bool clean) {
    syncInFlight_ = false;
    emit syncFinished(clean);
    if (syncPendingAgain_ && session_.has_value() && syncEnabled_ && isUnlocked()) {
        syncPendingAgain_ = false;
        syncNow();
    } else {
        syncPendingAgain_ = false;
    }
}

void SecretsSyncEngine::resolvePskConflictKeepLocal(const QByteArray &localPskRaw, uint64_t remoteVersion) {
    if (localPskRaw.isEmpty()) return;
    SecretEntry entry;
    entry.itemKey = CredentialVault::itemKeyForPsk();
    entry.secretValue = localPskRaw;
    entry.fromCloudSync = false;
    entry.updatedAt = QDateTime::currentMSecsSinceEpoch();
    entry.syncVersion = remoteVersion;
    entry.syncSecEpoch = secKeyEpoch_;
    entry.dirty = true;
    entry.pendingMutationId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    vault_.upsertEntry(entry, false);
    vault_.setPskImportedFromCloud(false);
    vault_.save();
    if (syncEnabled_ && isUnlocked()) {
        syncNow();
    }
}

void SecretsSyncEngine::resolvePskConflictUseCloud(const QByteArray &cloudPskRaw, uint64_t remoteVersion) {
    if (cloudPskRaw.isEmpty()) return;
    SecretEntry entry;
    entry.itemKey = CredentialVault::itemKeyForPsk();
    entry.secretValue = cloudPskRaw;
    entry.fromCloudSync = true;
    entry.updatedAt = QDateTime::currentMSecsSinceEpoch();
    entry.syncVersion = remoteVersion;
    entry.syncSecEpoch = secKeyEpoch_;
    entry.dirty = false;
    vault_.upsertEntry(entry, false);
    vault_.setPskImportedFromCloud(true);
    vault_.save();
    emit cloudPskReceived(cloudPskRaw);
}

QList<SyncSecretItem> SecretsSyncEngine::buildRotatedItems(QByteArrayView newSecKey32, uint32_t newEpoch) const {
    QList<SyncSecretItem> out;
    if (!session_.has_value() || newSecKey32.size() != 32 || newEpoch == 0) return out;
    const QList<SecretEntry> all = vault_.entries();
    out.reserve(all.size());
    for (const SecretEntry &entry : all) {
        if (!validSecretItemKey(entry.itemKey)) continue;
        SyncSecretItem item;
        item.secretIdRaw = computeSecretIdRaw(newSecKey32, entry.itemKey);
        item.secretIdHex = QString::fromLatin1(item.secretIdRaw.toHex());
        item.keyEpoch = newEpoch;
        item.version = entry.syncVersion;
        item.deleted = false;
        item.ciphertext = sealSecretEntryCiphertext(entry, false, session_->accountId, newSecKey32, newEpoch,
                                                    entry.syncVersion + 1);
        out.append(std::move(item));
    }
    return out;
}

SecretItemKind SecretsSyncEngine::kindFromItemKey(const QString &itemKey) {
    if (itemKey == QLatin1String("proxy:default")) return SecretItemKind::ProxyPassword;
    if (itemKey == QLatin1String("psk:default")) return SecretItemKind::Psk;
    return SecretItemKind::FixedPassword;
}

QString SecretsSyncEngine::targetKeyFromItemKey(const QString &itemKey) {
    if (itemKey.startsWith(QLatin1String("fpw:"))) return itemKey.mid(4);
    return {};
}

QByteArray SecretsSyncEngine::deriveSecretIdKey(QByteArrayView secKey32) {
    return QMessageAuthenticationCode::hash(QByteArrayView(kSecIdDomain, sizeof(kSecIdDomain) - 1), secKey32,
                                            QCryptographicHash::Sha256);
}

QByteArray SecretsSyncEngine::computeSecretIdRaw(QByteArrayView secKey32, const QString &itemKey) {
    const QByteArray idKey = deriveSecretIdKey(secKey32);
    const QByteArray mac = QMessageAuthenticationCode::hash(itemKey.toUtf8(), idKey, QCryptographicHash::Sha256);
    return mac.left(16);
}

QString SecretsSyncEngine::computeSecretIdHex(QByteArrayView secKey32, const QString &itemKey) {
    return QString::fromLatin1(computeSecretIdRaw(secKey32, itemKey).toHex());
}

QByteArray SecretsSyncEngine::buildSecretItemAad(const QString &accountId, QByteArrayView secretIdRaw16,
                                                 uint32_t secKeyEpoch, uint64_t version, bool deleted) {
    QByteArray aad;
    aad.reserve(19 + 16 + 16 + 4 + 8 + 1);
    aad.append(kSecItemAadPrefix, static_cast<qsizetype>(sizeof(kSecItemAadPrefix) - 1));
    aad.append(accountId16Bytes(accountId));
    QByteArray sid = secretIdRaw16.toByteArray();
    sid.resize(16);
    aad.append(sid);

    char epochBuf[4]{};
    qToBigEndian(secKeyEpoch, epochBuf);
    aad.append(epochBuf, 4);

    char verBuf[8]{};
    qToBigEndian(version, verBuf);
    aad.append(verBuf, 8);

    aad.append(deleted ? '\x01' : '\x00');
    return aad;
}

QByteArray SecretsSyncEngine::padSecretPlaintext256(const QByteArray &jsonBytes) {
    QByteArray out = jsonBytes;
    const qsizetype remainder = out.size() % kPadBucketSize;
    if (out.isEmpty()) {
        out.append(QByteArray(kPadBucketSize, ' '));
    } else if (remainder != 0) {
        out.append(QByteArray(kPadBucketSize - remainder, ' '));
    }
    return out;
}

QByteArray SecretsSyncEngine::sealSecretEntryCiphertext(const SecretEntry &entry, bool deleted,
                                                        const QString &accountId, QByteArrayView secKey32,
                                                        uint32_t secKeyEpoch, uint64_t targetVersion) {
    const QByteArray secretIdRaw = computeSecretIdRaw(secKey32, entry.itemKey);
    const QByteArray aad = buildSecretItemAad(accountId, secretIdRaw, secKeyEpoch, targetVersion, deleted);
    const SecretItemKind kind = kindFromItemKey(entry.itemKey);
    const QString targetKey = targetKeyFromItemKey(entry.itemKey);

    QJsonObject payload;
    payload.insert(QStringLiteral("item_key"), entry.itemKey);
    payload.insert(QStringLiteral("kind"), kindToString(kind));
    if (!deleted) {
        payload.insert(QStringLiteral("target_key"), targetKey);
        payload.insert(QStringLiteral("secret_b64"), QString::fromLatin1(entry.secretValue.toBase64()));
        payload.insert(QStringLiteral("updated_at_ms"),
                       entry.updatedAt > 0 ? entry.updatedAt : QDateTime::currentMSecsSinceEpoch());
    } else {
        payload.insert(QStringLiteral("deleted_at_ms"), QDateTime::currentMSecsSinceEpoch());
    }

    const QByteArray compactJson = QJsonDocument(payload).toJson(QJsonDocument::Compact);
    const QByteArray padded = padSecretPlaintext256(compactJson);
    return aeadSeal(secKey32, padded, aad);
}

std::optional<DecryptedSecretPayload> SecretsSyncEngine::openAndVerifySecretItem(const SyncSecretItem &item,
                                                                                 const QString &accountId,
                                                                                 QByteArrayView secKey32,
                                                                                 bool *antiTamperRejected) {
    if (antiTamperRejected) *antiTamperRejected = false;
    if (secKey32.size() != 32 || item.secretIdRaw.size() != 16 || item.keyEpoch == 0) {
        return std::nullopt;
    }

    const QByteArray aad =
        buildSecretItemAad(accountId, item.secretIdRaw, item.keyEpoch, item.version, item.deleted);
    const std::optional<QByteArray> plainOpt = aeadOpen(secKey32, item.ciphertext, aad);
    if (!plainOpt.has_value()) {
        if (antiTamperRejected) *antiTamperRejected = true;
        return std::nullopt;
    }

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(plainOpt->trimmed(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (antiTamperRejected) *antiTamperRejected = true;
        return std::nullopt;
    }

    const QJsonObject obj = doc.object();
    const QString itemKey = obj.value(QStringLiteral("item_key")).toString().trimmed();
    if (!validSecretItemKey(itemKey)) {
        if (antiTamperRejected) *antiTamperRejected = true;
        return std::nullopt;
    }

    // Fail-closed anti-honeypot binding: decrypted itemKey must derive the exact slot secret_id.
    const QByteArray expectedId = computeSecretIdRaw(secKey32, itemKey);
    if (expectedId.size() != 16 || std::memcmp(expectedId.constData(), item.secretIdRaw.constData(), 16) != 0) {
        if (antiTamperRejected) *antiTamperRejected = true;
        return std::nullopt;
    }

    DecryptedSecretPayload out;
    out.itemKey = itemKey;
    out.deleted = item.deleted;
    out.kind = kindFromItemKey(itemKey);

    if (out.kind == SecretItemKind::FixedPassword) {
        out.targetKey = obj.value(QStringLiteral("target_key")).toString().trimmed();
        if (!out.deleted && out.targetKey != itemKey.mid(4)) {
            if (antiTamperRejected) *antiTamperRejected = true;
            return std::nullopt;
        }
    } else if (const auto k = stringToKind(obj.value(QStringLiteral("kind")).toString());
               k.has_value() && *k != out.kind) {
        if (antiTamperRejected) *antiTamperRejected = true;
        return std::nullopt;
    }

    if (!out.deleted) {
        out.secret = QByteArray::fromBase64(obj.value(QStringLiteral("secret_b64")).toString().toLatin1());
        if (out.secret.isEmpty()) {
            if (antiTamperRejected) *antiTamperRejected = true;
            return std::nullopt;
        }
        out.meta = obj.value(QStringLiteral("meta")).toObject();
        out.updatedAtMs = obj.value(QStringLiteral("updated_at_ms")).toInteger();
    }
    return out;
}

} // namespace ashdesk
