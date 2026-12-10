#include "wake_controller.h"

#include "controls.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <utility>

namespace ashdesk {

WakeController::WakeController(QObject *parent) : QObject(parent) {
    tickTimer_.setInterval(tickMs_);
    connect(&tickTimer_, &QTimer::timeout, this, &WakeController::tick);
}

void WakeController::setWakeRunner(WakeRunner runner) {
    wakeRunner_ = std::move(runner);
}

void WakeController::setProbeHandler(ProbeHandler handler) {
    probeHandler_ = std::move(handler);
}

void WakeController::setTimingsForTest(int sendPhaseMs, int timeoutSec, int pollIntervalSec, int tickMs) {
    sendPhaseMs_ = std::max(0, sendPhaseMs);
    timeoutSec_ = std::max(1, timeoutSec);
    pollIntervalSec_ = std::max(1, pollIntervalSec);
    tickMs_ = std::max(10, tickMs);
    tickTimer_.setInterval(tickMs_);
}

void WakeController::advanceTimeForTest(qint64 deltaMs) {
    for (WakeSession &s : sessions_) {
        if (s.phase == Phase::Sending || s.phase == Phase::Waiting) {
            s.startedMs -= deltaMs;
        }
    }
    tick();
}

void WakeController::startWake(const QString &recordKey, const QString &probeTarget) {
    if (recordKey.isEmpty() || probeTarget.isEmpty()) return;

    WakeSession session;
    session.recordKey = recordKey;
    session.probeTarget = probeTarget;
    session.phase = sendPhaseMs_ == 0 ? Phase::Waiting : Phase::Sending;
    session.startedMs = QDateTime::currentMSecsSinceEpoch();
    session.elapsedSec = 0;
    session.lastPollSec = session.phase == Phase::Waiting ? 0 : -100;
    sessions_.insert(recordKey, session);
    updateTimerState();
    emit stateChanged(recordKey);

    if (session.phase == Phase::Waiting && probeHandler_) {
        probeHandler_(probeTarget);
    }

    if (wakeRunner_) {
        const QPointer<WakeController> self(this);
        wakeRunner_(recordKey, [self, recordKey](const WakeAck &ack) {
            if (self) self->onWakeAck(recordKey, ack);
        });
    }
}

void WakeController::clearSession(const QString &recordKey) {
    if (sessions_.remove(recordKey)) {
        updateTimerState();
        emit stateChanged(recordKey);
    }
}

void WakeController::onProbeStateChanged(const QString &probeTarget, ProbeController::PresenceState state) {
    if (state != ProbeController::PresenceState::Online && state != ProbeController::PresenceState::Busy) {
        return;
    }
    QStringList succeeded;
    for (auto it = sessions_.constBegin(); it != sessions_.constEnd(); ++it) {
        if ((it->phase == Phase::Sending || it->phase == Phase::Waiting) && it->probeTarget == probeTarget) {
            succeeded.append(it.key());
        }
    }
    for (const QString &key : succeeded) {
        sessions_.remove(key);
        emit wakeSucceeded(key);
        emit stateChanged(key);
    }
    if (!succeeded.isEmpty()) {
        updateTimerState();
    }
}

void WakeController::tick() {
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    QStringList changedKeys;
    QStringList toPollTargets;

    for (auto it = sessions_.begin(); it != sessions_.end(); ++it) {
        WakeSession &s = it.value();
        if (s.phase != Phase::Sending && s.phase != Phase::Waiting) continue;

        const qint64 elapsedMs = std::max<qint64>(0, nowMs - s.startedMs);
        const int elapsedSec = static_cast<int>(elapsedMs / 1000);

        if (s.phase == Phase::Sending && elapsedMs >= sendPhaseMs_) {
            s.phase = Phase::Waiting;
            s.elapsedSec = elapsedSec;
            s.lastPollSec = elapsedSec;
            changedKeys.append(s.recordKey);
            if (!s.probeTarget.isEmpty()) toPollTargets.append(s.probeTarget);
            continue;
        }

        if (s.phase == Phase::Waiting) {
            if (elapsedSec >= timeoutSec_) {
                s.phase = Phase::Failed;
                s.elapsedSec = timeoutSec_;
                changedKeys.append(s.recordKey);
                continue;
            }
            bool dirty = false;
            if (s.elapsedSec != elapsedSec) {
                s.elapsedSec = elapsedSec;
                dirty = true;
            }
            if ((elapsedSec - s.lastPollSec) >= pollIntervalSec_) {
                s.lastPollSec = elapsedSec;
                if (!s.probeTarget.isEmpty()) toPollTargets.append(s.probeTarget);
            }
            if (dirty) {
                changedKeys.append(s.recordKey);
            }
        }
    }

    updateTimerState();
    for (const QString &target : toPollTargets) {
        if (probeHandler_) probeHandler_(target);
    }
    for (const QString &key : changedKeys) {
        emit stateChanged(key);
    }
}

void WakeController::stop() {
    tickTimer_.stop();
    sessions_.clear();
}

WakeController::WakeSession WakeController::sessionFor(const QString &recordKey) const {
    return sessions_.value(recordKey, WakeSession{});
}

bool WakeController::hasActiveSessions() const {
    for (const WakeSession &s : sessions_) {
        if (s.phase == Phase::Sending || s.phase == Phase::Waiting) return true;
    }
    return false;
}

QString WakeController::formatWaitedDuration(int seconds) {
    const int clamped = std::max(0, seconds);
    return QStringLiteral("%1:%2").arg(clamped / 60).arg(clamped % 60, 2, 10, u'0');
}

void WakeController::onWakeAck(const QString &recordKey, const WakeAck &ack) {
    auto it = sessions_.find(recordKey);
    if (it == sessions_.end()) return;
    if (it->phase != Phase::Sending && it->phase != Phase::Waiting) return;

    it->lastAckStatus = ack.status;
    if (ack.status == QLatin1String("online")) {
        sessions_.erase(it);
        updateTimerState();
        emit wakeSucceeded(recordKey);
        emit stateChanged(recordKey);
        return;
    }
    if (ack.status == QLatin1String("disabled")) {
        it->phase = Phase::Failed;
        updateTimerState();
        emit peerWakeDisabled(recordKey);
        emit stateChanged(recordKey);
    }
}

void WakeController::updateTimerState() {
    if (hasActiveSessions()) {
        if (!tickTimer_.isActive()) tickTimer_.start(tickMs_);
    } else {
        tickTimer_.stop();
    }
}

// ---------------- WakeFailedDialog ----------------

WakeFailedDialog::WakeFailedDialog(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("wakeFailedDialog"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    auto *headRow = new QHBoxLayout;
    headRow->setSpacing(10);
    iconView_ = new QLabel;
    iconView_->setFixedSize(28, 28);
    iconView_->setAlignment(Qt::AlignCenter);
    headRow->addWidget(iconView_, 0, Qt::AlignTop);

    auto *titleCol = new QVBoxLayout;
    titleCol->setSpacing(2);
    titleLabel_ = new QLabel;
    titleLabel_->setObjectName(QStringLiteral("wakeFailedTitle"));
    titleLabel_->setTextFormat(Qt::PlainText);
    titleLabel_->setWordWrap(true);
    QFont tf = titleLabel_->font();
    tf.setPointSize(tf.pointSize() + 2);
    tf.setBold(true);
    titleLabel_->setFont(tf);
    titleCol->addWidget(titleLabel_);

    targetLabel_ = new QLabel;
    targetLabel_->setObjectName(QStringLiteral("wakeFailedTarget"));
    targetLabel_->setTextFormat(Qt::PlainText);
    targetLabel_->setProperty("role", QStringLiteral("subtitle"));
    titleCol->addWidget(targetLabel_);
    headRow->addLayout(titleCol, 1);
    root->addLayout(headRow);

    headingLabel_ = new QLabel(QCoreApplication::translate("ashdesk", "等了 %1 分钟，对方没有上线。可能是：").arg(2));
    headingLabel_->setObjectName(QStringLiteral("wakeFailedHeading"));
    headingLabel_->setTextFormat(Qt::PlainText);
    headingLabel_->setWordWrap(true);
    root->addWidget(headingLabel_);

    auto *reasonsBox = new QVBoxLayout;
    reasonsBox->setContentsMargins(6, 0, 0, 4);
    reasonsBox->setSpacing(6);
    for (int i = 0; i < 3; ++i) {
        reasonLabels_[i] = new QLabel;
        reasonLabels_[i]->setObjectName(QStringLiteral("wakeReason%1").arg(i));
        reasonLabels_[i]->setTextFormat(Qt::PlainText);
        reasonLabels_[i]->setWordWrap(true);
        reasonsBox->addWidget(reasonLabels_[i]);
    }
    root->addLayout(reasonsBox);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addStretch(1);
    closeBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "关闭"));
    closeBtn_->setObjectName(QStringLiteral("wakeFailedCloseBtn"));
    retryBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "再试一次"));
    retryBtn_->setObjectName(QStringLiteral("wakeFailedRetryBtn"));
    retryBtn_->setProperty("role", QStringLiteral("primary"));
    retryBtn_->setDefault(true);
    buttons->addWidget(closeBtn_);
    buttons->addWidget(retryBtn_);
    root->addLayout(buttons);

    connect(closeBtn_, &QPushButton::clicked, this, &WakeFailedDialog::closed);
    connect(retryBtn_, &QPushButton::clicked, this, [this] { emit retryRequested(recordKey_); });
}

void WakeFailedDialog::setContext(const QString &recordKey, const QString &deviceName, const QString &targetSubtitle,
                                  const QString &ackStatus, bool allowRetry) {
    recordKey_ = recordKey;
    titleLabel_->setText(QCoreApplication::translate("ashdesk", "没能唤醒「%1」").arg(deviceName));
    targetLabel_->setText(targetSubtitle);
    targetLabel_->setVisible(!targetSubtitle.isEmpty());
    // 对方明确回了“没开允许网络唤醒”时没有等：不能说“等了 2 分钟”
    headingLabel_->setText(ackStatus == QLatin1String("disabled")
                               ? QCoreApplication::translate("ashdesk", "对方没有上线。可能是：")
                               : QCoreApplication::translate("ashdesk", "等了 %1 分钟，对方没有上线。可能是：").arg(2));
    retryBtn_->setVisible(allowRetry);
    retryBtn_->setDefault(allowRetry);
    closeBtn_->setDefault(!allowRetry);

    QStringList reasons{
        QCoreApplication::translate("ashdesk", "同一局域网里没有开着的 AshDesk 设备可以代发"),
        QCoreApplication::translate("ashdesk", "对方没开「允许网络唤醒本机」"),
        QCoreApplication::translate("ashdesk", "没有记录对方的网卡地址"),
    };
    int highlightIndex = -1;
    if (ackStatus == QLatin1String("no-neighbor")) {
        highlightIndex = 0;
    } else if (ackStatus == QLatin1String("disabled")) {
        std::swap(reasons[0], reasons[1]);
        highlightIndex = 0;
    }
    for (int i = 0; i < 3; ++i) {
        reasonLabels_[i]->setText(QStringLiteral("• ") + reasons[i]);
        QFont rf = reasonLabels_[i]->font();
        rf.setBold(i == highlightIndex);
        reasonLabels_[i]->setFont(rf);
    }
}

void WakeFailedDialog::setColors(const QColor &warnColor, const QColor &textColor, const QColor &mutedColor) {
    warnColor_ = warnColor;
    textColor_ = textColor;
    mutedColor_ = mutedColor;
    if (iconView_) {
        iconView_->setPixmap(lineIcon(QStringLiteral("zap"), warnColor_).pixmap(22, 22));
    }
}

} // namespace ashdesk
