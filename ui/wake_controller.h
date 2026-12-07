#pragma once

#include "probe_controller.h"

#include <QColor>
#include <QHash>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QWidget>
#include <functional>

class QLabel;
class QPushButton;

namespace ashdesk {

// 四阶段网络唤醒状态机（D6-01 R5 / DS-26）：
// Idle -> Sending (0..2s) -> Waiting (2s..120s, 每 3s 经 ProbeController::probeNow 探测)
// -> 上线恢复 Idle + wakeSucceeded；满 120s 或收到 status=disabled 进入 Failed。
class WakeController final : public QObject {
    Q_OBJECT
public:
    enum class Phase { Idle, Sending, Waiting, Failed };

    struct WakeAck {
        bool ok = false;
        bool local = false;
        int relay = 0;
        QString status;
    };

    struct WakeSession {
        QString recordKey;
        QString probeTarget;
        Phase phase = Phase::Idle;
        qint64 startedMs = 0;
        int elapsedSec = 0;
        int lastPollSec = -100;
        QString lastAckStatus;
    };

    using WakeRunner = std::function<void(const QString &recordKey, std::function<void(const WakeAck &)> onAck)>;
    using ProbeHandler = std::function<void(const QString &probeTarget)>;

    static constexpr int kSendPhaseMs = 2000;
    static constexpr int kWakeTimeoutSec = 120;
    static constexpr int kPollIntervalSec = 3;

    explicit WakeController(QObject *parent = nullptr);

    void setWakeRunner(WakeRunner runner);
    void setProbeHandler(ProbeHandler handler);
    void setTimingsForTest(int sendPhaseMs, int timeoutSec, int pollIntervalSec, int tickMs);
    void advanceTimeForTest(qint64 deltaMs);

    void startWake(const QString &recordKey, const QString &probeTarget);
    void clearSession(const QString &recordKey);
    void onProbeStateChanged(const QString &probeTarget, ProbeController::PresenceState state);
    void tick();
    void stop();

    WakeSession sessionFor(const QString &recordKey) const;
    bool hasActiveSessions() const;

    static QString formatWaitedDuration(int seconds);

signals:
    void stateChanged(const QString &recordKey);
    void wakeSucceeded(const QString &recordKey);
    void peerWakeDisabled(const QString &recordKey);

private:
    void onWakeAck(const QString &recordKey, const WakeAck &ack);
    void updateTimerState();

    WakeRunner wakeRunner_;
    ProbeHandler probeHandler_;

    int sendPhaseMs_ = kSendPhaseMs;
    int timeoutSec_ = kWakeTimeoutSec;
    int pollIntervalSec_ = kPollIntervalSec;
    int tickMs_ = 250;

    QHash<QString, WakeSession> sessions_;
    QTimer tickTimer_;
};

// 没能唤醒「设备名」排查弹窗（宽 440px 液态玻璃浮层内容，DS-26）
class WakeFailedDialog final : public QWidget {
    Q_OBJECT
public:
    explicit WakeFailedDialog(QWidget *parent = nullptr);

    void setContext(const QString &recordKey, const QString &deviceName, const QString &targetSubtitle,
                    const QString &ackStatus, bool allowRetry = true);
    void setColors(const QColor &warnColor, const QColor &textColor, const QColor &mutedColor);
    QPushButton *closeButton() const { return closeBtn_; }
    QPushButton *retryButton() const { return retryBtn_; }

signals:
    void closed();
    void retryRequested(const QString &recordKey);

private:
    QString recordKey_;
    QLabel *iconView_ = nullptr;
    QLabel *titleLabel_ = nullptr;
    QLabel *targetLabel_ = nullptr;
    QLabel *headingLabel_ = nullptr;
    QLabel *reasonLabels_[3]{nullptr, nullptr, nullptr};
    QPushButton *closeBtn_ = nullptr;
    QPushButton *retryBtn_ = nullptr;
    QColor warnColor_{0xF5, 0xA5, 0x24};
    QColor textColor_{17, 24, 39};
    QColor mutedColor_{107, 114, 128};
};

} // namespace ashdesk
