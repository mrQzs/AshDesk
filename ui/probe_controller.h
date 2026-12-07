#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <functional>

namespace ashdesk {

// 设备在线状态探测调度器（H5-01）：
// - 四层节流：最小化 / 托盘隐藏 / 失焦（含 300ms 还原宽限） / 非主页与设备页（或 LAN 标签） / 会话连接中一律停表暂停。
// - 自适应周期：自建或纯直连 10s 轮询最多 10 轮；内置公共服务器 20s 轮询最多 3 轮；全 known=0 触发 2× 退避至 60s。
// - 视口与单轮 32 条上限：滚动停止 1000ms 后仅探测视口内及邻近最多 32 条。
// - 直连连续两次离线防抖（定时轮询且原为在线/被控时），新加/唤醒/手动刷新经由 probeNow 串行单进程通道立即单次确认。
class ProbeController final : public QObject {
    Q_OBJECT
public:
    enum class PresenceState { Probing, Online, Busy, Offline, Unknown };
    enum class ProbeReason { Scheduled, UserAddedDevice, WakePolling, ManualRefresh };

    struct TargetEntry {
        PresenceState state = PresenceState::Probing;
        QString remoteName;
        int missStreak = 0;
        qint64 updatedMs = 0;
    };

    struct ProbeReply {
        QString addr;
        bool online = false;
        bool known = true;
        bool busy = false;
        QString remoteName;
    };

    using ProbeRunner = std::function<void(const QStringList &batch,
                                           std::function<void(const ProbeReply &reply)> onReply,
                                           std::function<void()> onDone)>;

    static constexpr qsizetype kProbeBatchLimit = 16;
    static constexpr qsizetype kMaxViewportProbe = 32;
    static constexpr int kBuiltinPollIntervalMs = 20000;
    static constexpr int kCustomPollIntervalMs = 10000;
    static constexpr int kMaxPublicIdleRounds = 3;
    static constexpr int kMaxCustomIdleRounds = 10;
    static constexpr int kMaxPollBackoffMs = 60000;
    static constexpr int kScrollSettleMs = 1000;
    static constexpr int kRestoreGuardMs = 300;
    static constexpr int kDirectOfflineMissThreshold = 2;

    explicit ProbeController(QObject *parent = nullptr);

    void setProbeRunner(ProbeRunner runner);
    void setCustomRendezvousServer(bool custom);
    void setPollIntervalsForTest(int builtinMs, int customMs, int scrollDebounceMs = kScrollSettleMs);

    void setPollingAllowed(bool allowed);
    bool isPollingAllowed() const { return pollingAllowed_; }

    // 更新当前视口可见探测目标（最多截断至 kMaxViewportProbe）。
    // 若 forceProbeNew 为真且新增了尚未在当前轮探测过的目标，将在允许轮询时触发刷新。
    void setActiveTargets(const QStringList &targets, bool forceProbeNew = false);
    const QStringList &activeTargets() const { return activeTargets_; }

    // 绕过焦点、退避和闲置上限限制，经由同一串行探测槽立即排队探测指定目标。
    void probeNow(const QStringList &targets, ProbeReason reason);

    // 滚动视口变化通知：重置 1000ms 去抖定时器，期满后发出 viewportSettled()。
    void notifyViewportChanged();

    void removeTarget(const QString &addr);
    TargetEntry entryFor(const QString &addr) const;

    bool isProbing() const { return probing_; }
    bool isPollTimerActive() const { return pollTimer_.isActive(); }
    bool isPausedByIdleCap() const { return pausedByIdleCap_; }
    int idleRounds() const { return idleRounds_; }
    int backoffFactor() const { return backoffFactor_; }
    int currentPollIntervalMs() const;

    void stop();

signals:
    void targetsUpdated(const QStringList &addrs);
    void viewportSettled();
    void idleCapReached();

private:
    bool usingBuiltinPublicRules(const QStringList &targets) const;
    int baseIntervalFor(const QStringList &targets) const;
    int maxIdleRoundsFor(const QStringList &targets) const;
    void enqueueScheduledRound(const QStringList &targets);
    void pumpNextBatch();
    void applyReply(const ProbeReply &reply);
    void finishBatch();
    void startScheduledTimer();

    ProbeRunner runner_;
    bool customRendezvous_ = false;
    bool pollingAllowed_ = false;
    bool initialRoundStarted_ = false;
    bool hadBackgroundPause_ = false;
    bool probeAgain_ = false;
    bool probing_ = false;
    bool currentBatchIsUrgent_ = false;
    bool pausedByIdleCap_ = false;

    int builtinPollMs_ = kBuiltinPollIntervalMs;
    int customPollMs_ = kCustomPollIntervalMs;
    int scrollDebounceMs_ = kScrollSettleMs;

    int idleRounds_ = 0;
    int backoffFactor_ = 1;
    int roundSignalTotal_ = 0;
    int roundSignalKnown_ = 0;
    qint64 lastRoundStartMs_ = 0;

    QStringList activeTargets_;
    QStringList lastScheduledTargets_;
    QStringList urgentQueue_;
    QStringList scheduledQueue_;
    QStringList currentBatch_;
    QStringList batchUpdatedAddrs_;
    QSet<QString> batchSeenAddrs_;
    QSet<QString> directOneShotAddrs_;
    QHash<QString, TargetEntry> entries_;

    QTimer pollTimer_;
    QTimer scrollTimer_;
};

} // namespace ashdesk
