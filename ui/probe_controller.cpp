#include "probe_controller.h"

#include <QDateTime>
#include <QMetaObject>
#include <QPointer>
#include <algorithm>
#include <utility>

namespace ashdesk {

ProbeController::ProbeController(QObject *parent) : QObject(parent) {
    pollTimer_.setSingleShot(true);
    connect(&pollTimer_, &QTimer::timeout, this, [this] {
        if (!pollingAllowed_ || activeTargets_.isEmpty()) return;
        if (probing_) {
            startScheduledTimer();
            return;
        }
        enqueueScheduledRound(activeTargets_);
    });

    scrollTimer_.setSingleShot(true);
    connect(&scrollTimer_, &QTimer::timeout, this, [this] {
        if (!pollingAllowed_) return;
        emit viewportSettled();
    });
}

void ProbeController::setProbeRunner(ProbeRunner runner) {
    runner_ = std::move(runner);
}

void ProbeController::setCustomRendezvousServer(bool custom) {
    if (customRendezvous_ == custom) return;
    customRendezvous_ = custom;
    if (pollTimer_.isActive()) {
        startScheduledTimer();
    }
}

void ProbeController::setPollIntervalsForTest(int builtinMs, int customMs, int scrollDebounceMs) {
    builtinPollMs_ = std::max(10, builtinMs);
    customPollMs_ = std::max(10, customMs);
    scrollDebounceMs_ = std::max(10, scrollDebounceMs);
    if (pollTimer_.isActive()) {
        startScheduledTimer();
    }
}

void ProbeController::setPollingAllowed(bool allowed) {
    if (pollingAllowed_ == allowed) return;
    pollingAllowed_ = allowed;
    if (!pollingAllowed_) {
        if (initialRoundStarted_) {
            hadBackgroundPause_ = true;
        }
        probeAgain_ = false;
        pollTimer_.stop();
        scrollTimer_.stop();
        scheduledQueue_.clear();
        return;
    }

    const bool wasIdleCapped = pausedByIdleCap_;
    const bool wasPaused = std::exchange(hadBackgroundPause_, false);
    pausedByIdleCap_ = false;
    idleRounds_ = 0;
    backoffFactor_ = 1;

    if (activeTargets_.isEmpty()) return;

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const bool neverStarted = !initialRoundStarted_;
    const bool roundStale = wasPaused || lastRoundStartMs_ <= 0 || (nowMs - lastRoundStartMs_) >= 500 ||
                            activeTargets_ != lastScheduledTargets_;
    if (neverStarted || wasIdleCapped || roundStale) {
        if (!probing_) {
            enqueueScheduledRound(activeTargets_);
        } else {
            probeAgain_ = true;
        }
    } else if (!probing_) {
        startScheduledTimer();
    }
}

void ProbeController::setActiveTargets(const QStringList &targets, bool forceProbeNew) {
    QStringList deduped;
    deduped.reserve(std::min<qsizetype>(targets.size(), kMaxViewportProbe));
    bool hasNewTarget = false;
    for (const QString &raw : targets) {
        const QString addr = raw.trimmed();
        if (addr.isEmpty() || deduped.contains(addr)) continue;
        if (!entries_.contains(addr)) {
            entries_.insert(addr, TargetEntry{});
            hasNewTarget = true;
        }
        if (!activeTargets_.contains(addr)) {
            hasNewTarget = true;
        }
        deduped.append(addr);
        if (deduped.size() >= kMaxViewportProbe) break;
    }

    if (deduped == activeTargets_ && !forceProbeNew) return;
    const bool targetsChanged = (deduped != activeTargets_);
    activeTargets_ = deduped;

    if (activeTargets_.isEmpty()) {
        pollTimer_.stop();
        scheduledQueue_.clear();
        return;
    }

    if (targetsChanged) {
        idleRounds_ = 0;
        pausedByIdleCap_ = false;
    }

    if (pollingAllowed_ && (forceProbeNew || (hasNewTarget && activeTargets_ != lastScheduledTargets_))) {
        if (!probing_) {
            enqueueScheduledRound(activeTargets_);
        } else {
            probeAgain_ = true;
        }
    } else if (pollingAllowed_ && !probing_ && !pollTimer_.isActive() && !pausedByIdleCap_) {
        startScheduledTimer();
    }
}

void ProbeController::probeNow(const QStringList &targets, ProbeReason reason) {
    QStringList normalized;
    for (const QString &raw : targets) {
        const QString addr = raw.trimmed();
        if (addr.isEmpty() || normalized.contains(addr)) continue;
        if (!entries_.contains(addr)) {
            entries_.insert(addr, TargetEntry{});
        }
        normalized.append(addr);
    }
    if (normalized.isEmpty()) return;

    pausedByIdleCap_ = false;
    idleRounds_ = 0;
    backoffFactor_ = 1;
    pollTimer_.stop();

    for (const QString &addr : std::as_const(normalized)) {
        if (reason != ProbeReason::Scheduled) {
            directOneShotAddrs_.insert(addr);
        }
        if (!urgentQueue_.contains(addr)) {
            urgentQueue_.append(addr);
        }
    }

    if (probeAgain_) {
        const bool allCovered = std::all_of(activeTargets_.cbegin(), activeTargets_.cend(), [&](const QString &addr) {
            return lastScheduledTargets_.contains(addr) || urgentQueue_.contains(addr) ||
                   currentBatch_.contains(addr);
        });
        if (allCovered) {
            probeAgain_ = false;
            lastScheduledTargets_ = activeTargets_;
        }
    }

    if (!probing_) {
        pumpNextBatch();
    }
}

void ProbeController::notifyViewportChanged() {
    if (!pollingAllowed_) return;
    scrollTimer_.start(scrollDebounceMs_);
}

void ProbeController::removeTarget(const QString &addr) {
    const QString key = addr.trimmed();
    entries_.remove(key);
    activeTargets_.removeAll(key);
    lastScheduledTargets_.removeAll(key);
    urgentQueue_.removeAll(key);
    scheduledQueue_.removeAll(key);
    directOneShotAddrs_.remove(key);
}

ProbeController::TargetEntry ProbeController::entryFor(const QString &addr) const {
    return entries_.value(addr.trimmed(), TargetEntry{});
}

int ProbeController::currentPollIntervalMs() const {
    return std::min(baseIntervalFor(activeTargets_) * backoffFactor_, kMaxPollBackoffMs);
}

void ProbeController::stop() {
    pollingAllowed_ = false;
    probeAgain_ = false;
    pollTimer_.stop();
    scrollTimer_.stop();
    urgentQueue_.clear();
    scheduledQueue_.clear();
    currentBatch_.clear();
}

bool ProbeController::usingBuiltinPublicRules(const QStringList &targets) const {
    if (customRendezvous_) return false;
    return std::any_of(targets.cbegin(), targets.cend(),
                       [](const QString &addr) { return addr.contains(u'@'); });
}

int ProbeController::baseIntervalFor(const QStringList &targets) const {
    return usingBuiltinPublicRules(targets) ? builtinPollMs_ : customPollMs_;
}

int ProbeController::maxIdleRoundsFor(const QStringList &targets) const {
    return usingBuiltinPublicRules(targets) ? kMaxPublicIdleRounds : kMaxCustomIdleRounds;
}

void ProbeController::enqueueScheduledRound(const QStringList &targets) {
    if (!pollingAllowed_ || targets.isEmpty()) return;
    pollTimer_.stop();
    initialRoundStarted_ = true;
    lastRoundStartMs_ = QDateTime::currentMSecsSinceEpoch();
    lastScheduledTargets_ = targets;
    scheduledQueue_ = targets;
    roundSignalTotal_ = 0;
    roundSignalKnown_ = 0;
    if (!probing_) {
        pumpNextBatch();
    }
}

void ProbeController::pumpNextBatch() {
    if (probing_) return;

    currentBatch_.clear();
    currentBatchIsUrgent_ = false;

    if (!urgentQueue_.isEmpty()) {
        currentBatch_ = urgentQueue_.mid(0, kProbeBatchLimit);
        urgentQueue_.remove(0, currentBatch_.size());
        currentBatchIsUrgent_ = true;
    } else if (!scheduledQueue_.isEmpty()) {
        if (!pollingAllowed_) {
            scheduledQueue_.clear();
            return;
        }
        currentBatch_ = scheduledQueue_.mid(0, kProbeBatchLimit);
        scheduledQueue_.remove(0, currentBatch_.size());
        currentBatchIsUrgent_ = false;
    } else {
        return;
    }

    batchSeenAddrs_.clear();
    batchUpdatedAddrs_.clear();

    if (!runner_) {
        currentBatch_.clear();
        return;
    }

    probing_ = true;
    const QPointer<ProbeController> self(this);
    runner_(
        currentBatch_,
        [self](const ProbeReply &reply) {
            if (self) self->applyReply(reply);
        },
        [self] {
            if (self) self->finishBatch();
        });
}

void ProbeController::applyReply(const ProbeReply &reply) {
    const QString addr = reply.addr.trimmed();
    if (addr.isEmpty()) return;
    batchSeenAddrs_.insert(addr);

    const bool isSignal = addr.contains(u'@');
    if (isSignal) {
        ++roundSignalTotal_;
        if (reply.known) {
            ++roundSignalKnown_;
        }
    }

    TargetEntry entry = entries_.value(addr, TargetEntry{});
    if (!reply.known) {
        entry.state = PresenceState::Unknown;
        entry.missStreak = 0;
    } else if (reply.online) {
        entry.state = reply.busy ? PresenceState::Busy : PresenceState::Online;
        entry.missStreak = 0;
    } else {
        ++entry.missStreak;
        const bool oneShot = isSignal || currentBatchIsUrgent_ || directOneShotAddrs_.contains(addr) ||
                             (entry.state != PresenceState::Online && entry.state != PresenceState::Busy);
        if (oneShot || entry.missStreak >= kDirectOfflineMissThreshold) {
            entry.state = PresenceState::Offline;
        }
    }

    const QString cleanRemote = reply.remoteName.trimmed();
    if (!cleanRemote.isEmpty()) {
        entry.remoteName = cleanRemote;
    }
    entry.updatedMs = QDateTime::currentMSecsSinceEpoch();
    entries_.insert(addr, entry);
    directOneShotAddrs_.remove(addr);

    if (!batchUpdatedAddrs_.contains(addr)) {
        batchUpdatedAddrs_.append(addr);
    }
}

void ProbeController::finishBatch() {
    probing_ = false;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    for (const QString &addr : std::as_const(currentBatch_)) {
        if (!batchSeenAddrs_.contains(addr)) {
            TargetEntry entry = entries_.value(addr, TargetEntry{});
            if (entry.state == PresenceState::Probing) {
                entry.state = PresenceState::Unknown;
                entry.updatedMs = nowMs;
                entries_.insert(addr, entry);
                if (!batchUpdatedAddrs_.contains(addr)) {
                    batchUpdatedAddrs_.append(addr);
                }
            }
            directOneShotAddrs_.remove(addr);
        }
    }
    currentBatch_.clear();

    const QStringList updated = std::exchange(batchUpdatedAddrs_, {});
    if (!updated.isEmpty()) {
        emit targetsUpdated(updated);
    }

    if (probeAgain_) {
        if (pollingAllowed_ && !activeTargets_.isEmpty()) {
            scheduledQueue_ = activeTargets_;
            lastScheduledTargets_ = activeTargets_;
            lastRoundStartMs_ = nowMs;
            roundSignalTotal_ = 0;
            roundSignalKnown_ = 0;
        }
        probeAgain_ = false;
    }

    if (!urgentQueue_.isEmpty() || (!scheduledQueue_.isEmpty() && pollingAllowed_)) {
        const QPointer<ProbeController> self(this);
        QMetaObject::invokeMethod(
            this,
            [self] {
                if (self) self->pumpNextBatch();
            },
            Qt::QueuedConnection);
        return;
    }

    // 本轮定期探测已完整结束：仅当本轮是常规轮询且包含信令目标时评估退避与轮次上限
    if (!currentBatchIsUrgent_) {
        if (roundSignalTotal_ > 0 && roundSignalKnown_ == 0) {
            backoffFactor_ = std::min(backoffFactor_ * 2, 8);
        } else if (roundSignalKnown_ > 0) {
            backoffFactor_ = 1;
        }

        if (pollingAllowed_ && !activeTargets_.isEmpty()) {
            ++idleRounds_;
            if (idleRounds_ >= maxIdleRoundsFor(activeTargets_)) {
                pausedByIdleCap_ = true;
                pollTimer_.stop();
                emit idleCapReached();
                return;
            }
            startScheduledTimer();
        }
    } else if (pollingAllowed_ && !activeTargets_.isEmpty() && !pausedByIdleCap_) {
        startScheduledTimer();
    }
}

void ProbeController::startScheduledTimer() {
    if (!pollingAllowed_ || activeTargets_.isEmpty() || pausedByIdleCap_ || probing_) return;
    pollTimer_.start(currentPollIntervalMs());
}

} // namespace ashdesk
