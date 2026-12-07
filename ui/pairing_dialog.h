#pragma once

#include "desktop_options.h"
#include <QColor>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QTimer>
#include <QWidget>

class QCheckBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;

namespace ashdesk {

struct CoreMessage;
class CountdownRingWidget;
class FlowLayout;
class IconView;
class OtpSixInput;

struct LanHostEntry {
    QString ip;
    int port = 44100;
    QString name;
    bool pairing = false;
    bool temp = false;
    QString address() const;
};

// DS-18 配对弹窗内容组件（挂载于 MainWindow 共用 modalOverlay_ 的 GlassPanel 浮层内）：
// 支持「展示配对码」（环形倒计时、只配这一次、到期/错满 3 次自动换新码、64 台满额告警、成功权限调整）
// 与「输入配对码」（P-UID7-1 局域网自动发现 + 对方地址输入、6 格配对码、二阶段二次验证动态码、错误恢复、长期/临时结果卡）。
class PairingDialog final : public QWidget {
    Q_OBJECT
public:
    enum class Tab { ShowCode = 0, EnterCode = 1 };

    explicit PairingDialog(QWidget *parent = nullptr);

    void resetForOpen(bool hostAvailable, bool clientAvailable, bool serviceAttached, bool serviceAgentReady,
                      int permanentCount, int defaultPort, const QString &defaultPermSpec);
    void setHostAvailability(bool hostAvailable, bool serviceAttached, bool serviceAgentReady);
    void applyTheme(const QColor &ringTrack, const QColor &ringArc, const QColor &ringText, const QColor &textColor,
                    const QColor &mutedColor, const QColor &warnIconColor, const QColor &dangerIconColor,
                    const QColor &goodIconColor);

    void onPairCode(const QString &code, int ttlSec, bool temp, const QString &rotated);
    void onPairClosed(const QString &reason, int maxDevices);
    void onPairDone(const QString &name, const QString &addr, const QString &id, const QString &permsSpec, bool temp);
    void onShowFullLimit(int maxDevices);
    void onShowHostStopped();
    void updateShowSuccessPermissions(const QString &id, const QString &permsSpec);

    void onLanScanResult(const QList<LanHostEntry> &hosts, int exitCode);
    void onPairClientStarted();
    void onPairClientLine(const CoreMessage &message);
    void onPairClientFinished(int exitCode);

    Tab currentTab() const;
    bool onlyOnceSelected() const;
    bool isWaitingForServiceAgent() const { return waitingServiceAgent_; }
    bool hasOpenShowRequest() const { return showRequested_; }
    void clearShowRequest() { showRequested_ = false; }
    QWidget *defaultFocusWidget() const;

signals:
    void closeRequested();
    void openShowRequested(bool onlyOnce);
    void cancelShowRequested();
    void navigateToPairedRequested();
    void lanScanRequested();
    void submitEnterRequested(const ashdesk::Endpoint &endpoint, const QString &pairCode, const QString &totpCode);
    void editPermissionsRequested(const QString &deviceId, const QString &deviceName, const QString &permsSpec);
    void copyTextRequested(const QString &text, const QString &feedback);

private:
    void selectTab(Tab tab);
    void updateCountdown();
    void updateEnterSubmitState();
    void submitEnter();
    void showBanner(QFrame *banner, QLabel *textLabel, const QString &tone, const QString &text);
    void clearBanner(QFrame *banner, QLabel *textLabel);
    void rebuildLanChips();

    bool hostAvailable_ = false;
    bool clientAvailable_ = false;
    bool serviceAttached_ = false;
    bool serviceAgentReady_ = false;
    bool waitingServiceAgent_ = false;
    int permanentCount_ = 0;
    int defaultPort_ = 44100;
    QString defaultPermSpec_ = QStringLiteral("control,clipboard,audio");

    QPushButton *closeBtn_ = nullptr;
    QPushButton *tabShowBtn_ = nullptr;
    QPushButton *tabEnterBtn_ = nullptr;
    QStackedWidget *mainStack_ = nullptr;

    // Show Code page
    QWidget *showPage_ = nullptr;
    QStackedWidget *showStack_ = nullptr;
    QWidget *showLoadingView_ = nullptr;
    QLabel *showLoadingLabel_ = nullptr;
    QPushButton *cancelShowLoadingBtn_ = nullptr;

    QWidget *showCodeView_ = nullptr;
    QFrame *showBanner_ = nullptr;
    QLabel *showBannerText_ = nullptr;
    QLabel *showCodeLabel_ = nullptr;
    CountdownRingWidget *countdownRing_ = nullptr;
    QPushButton *copyCodeBtn_ = nullptr;
    QCheckBox *onlyOnceCheck_ = nullptr;
    QPushButton *cancelShowBtn_ = nullptr;
    QDateTime showDeadline_;
    int showTtlSec_ = 600;
    QTimer countdownTimer_;
    bool showCodeActive_ = false;
    bool showRequested_ = false;

    QWidget *showFullView_ = nullptr;
    IconView *showFullIcon_ = nullptr;
    QLabel *showFullTitle_ = nullptr;
    QLabel *showFullBody_ = nullptr;
    QPushButton *fullCloseBtn_ = nullptr;
    QPushButton *fullTempBtn_ = nullptr;
    QPushButton *fullGoPairedBtn_ = nullptr;

    QWidget *showSuccessView_ = nullptr;
    IconView *showSuccessIcon_ = nullptr;
    QLabel *showSuccessTitle_ = nullptr;
    QLabel *showSuccessDesc_ = nullptr;
    QFrame *showSuccessPermRow_ = nullptr;
    QPushButton *showSuccessPermBtn_ = nullptr;
    QPushButton *showSuccessDoneBtn_ = nullptr;
    QString showPairedId_;
    QString showPairedName_;
    QString showPairedPerms_;

    // Enter Code page
    QWidget *enterPage_ = nullptr;
    QStackedWidget *enterStack_ = nullptr;
    QWidget *enterFormView_ = nullptr;
    QFrame *enterBanner_ = nullptr;
    QLabel *enterBannerText_ = nullptr;
    QLineEdit *peerAddressEdit_ = nullptr;
    QPushButton *lanScanBtn_ = nullptr;
    QLabel *peerErrorLabel_ = nullptr;
    QLabel *lanScanStatusLabel_ = nullptr;
    QWidget *lanChipsHost_ = nullptr;
    FlowLayout *lanChipsLayout_ = nullptr;
    QList<LanHostEntry> lanHosts_;
    bool lanScanTriggeredOnce_ = false;
    bool lanScanning_ = false;

    OtpSixInput *pairCodeInput_ = nullptr;
    QWidget *totpSection_ = nullptr;
    OtpSixInput *totpCodeInput_ = nullptr;
    QLabel *enterPendingLabel_ = nullptr;
    QPushButton *cancelEnterBtn_ = nullptr;
    QPushButton *submitEnterBtn_ = nullptr;
    bool totpRequired_ = false;
    bool pairRunning_ = false;
    bool pairGotResult_ = false;

    QWidget *enterSuccessView_ = nullptr;
    IconView *enterSuccessIcon_ = nullptr;
    QLabel *enterSuccessTitle_ = nullptr;
    QLabel *enterSuccessAddr_ = nullptr;
    QLabel *enterSuccessDesc_ = nullptr;
    QPushButton *enterSuccessDoneBtn_ = nullptr;

    QColor goodIconColor_{31, 178, 107};
    QColor warnIconColor_{217, 138, 0};
    QColor dangerIconColor_{217, 48, 54};
};

} // namespace ashdesk
