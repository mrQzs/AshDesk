#include "pairing_dialog.h"

#include "controls.h"
#include "core_process.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>
#include <algorithm>

namespace ashdesk {
namespace {

constexpr int kPairDigits = 6;
constexpr int kDefaultPairTtlSec = 600;

void repolish(QWidget *widget) {
    if (!widget) return;
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

void setStyleFlag(QWidget *widget, const char *name, bool value) {
    if (!widget || widget->property(name).toBool() == value) return;
    widget->setProperty(name, value);
    repolish(widget);
}

QLabel *plainLabel(const QString &text, const QString &name = {}, const QString &role = {}) {
    auto *w = new QLabel(text);
    w->setTextFormat(Qt::PlainText);
    w->setWordWrap(true);
    if (!name.isEmpty()) w->setObjectName(name);
    if (!role.isEmpty()) w->setProperty("role", role);
    return w;
}

QPushButton *dialogButton(const QString &text, const QString &name, const QString &role = {}) {
    auto *b = new QPushButton(text);
    b->setObjectName(name);
    b->setCursor(Qt::PointingHandCursor);
    if (!role.isEmpty()) b->setProperty("role", role);
    return b;
}

QFrame *makeBanner(QLabel *&textOut, const QString &frameName, const QString &textName) {
    auto *frame = new QFrame;
    frame->setObjectName(frameName);
    auto *layout = new QHBoxLayout(frame);
    layout->setContentsMargins(12, 9, 12, 9);
    layout->setSpacing(8);
    textOut = plainLabel({}, textName);
    layout->addWidget(textOut, 1);
    frame->hide();
    return frame;
}

} // namespace

QString LanHostEntry::address() const {
    return ip.contains(u':') && !ip.startsWith(u'[') ? QStringLiteral("[%1]:%2").arg(ip).arg(port)
                                                      : QStringLiteral("%1:%2").arg(ip).arg(port);
}

PairingDialog::PairingDialog(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("pairingDialogContent"));
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(14);

    // Header
    auto *headRow = new QHBoxLayout;
    headRow->setSpacing(8);
    auto *titleBox = new QVBoxLayout;
    titleBox->setSpacing(2);
    auto *title = plainLabel(tr("配对新设备"), QStringLiteral("pairingTitle"), QStringLiteral("sheetTitle"));
    titleBox->addWidget(title);
    headRow->addLayout(titleBox, 1);

    closeBtn_ = dialogButton({}, QStringLiteral("closePairing"));
    closeBtn_->setAccessibleName(tr("关闭"));
    closeBtn_->setToolTip(tr("关闭"));
    headRow->addWidget(closeBtn_, 0, Qt::AlignTop);
    root->addLayout(headRow);
    connect(closeBtn_, &QPushButton::clicked, this, &PairingDialog::closeRequested);

    // Segmented tabs: Show code / Enter code
    auto *tabsFrame = new QFrame;
    tabsFrame->setObjectName(QStringLiteral("pairTabs"));
    tabsFrame->setProperty("role", QStringLiteral("segmented"));
    auto *tabsLayout = new QHBoxLayout(tabsFrame);
    tabsLayout->setContentsMargins(3, 3, 3, 3);
    tabsLayout->setSpacing(3);
    auto *tabsGroup = new QButtonGroup(tabsFrame);
    tabsGroup->setExclusive(true);

    tabShowBtn_ = dialogButton(tr("展示配对码"), QStringLiteral("tabShowCode"));
    tabShowBtn_->setCheckable(true);
    tabEnterBtn_ = dialogButton(tr("输入配对码"), QStringLiteral("tabEnterCode"));
    tabEnterBtn_->setCheckable(true);
    tabsGroup->addButton(tabShowBtn_, int(Tab::ShowCode));
    tabsGroup->addButton(tabEnterBtn_, int(Tab::EnterCode));
    tabsLayout->addWidget(tabShowBtn_, 1);
    tabsLayout->addWidget(tabEnterBtn_, 1);
    root->addWidget(tabsFrame);

    connect(tabShowBtn_, &QPushButton::clicked, this, [this] { selectTab(Tab::ShowCode); });
    connect(tabEnterBtn_, &QPushButton::clicked, this, [this] { selectTab(Tab::EnterCode); });

    mainStack_ = new QStackedWidget;
    mainStack_->setObjectName(QStringLiteral("pairMainStack"));
    root->addWidget(mainStack_);

    // ---------------- Show Code Page ----------------
    showPage_ = new QWidget;
    showPage_->setObjectName(QStringLiteral("showPairPage"));
    auto *showRoot = new QVBoxLayout(showPage_);
    showRoot->setContentsMargins(0, 0, 0, 0);
    showRoot->setSpacing(0);
    showStack_ = new QStackedWidget;
    showStack_->setObjectName(QStringLiteral("showPairStack"));
    showRoot->addWidget(showStack_);

    // 0: Loading
    showLoadingView_ = new QWidget;
    auto *loadLayout = new QVBoxLayout(showLoadingView_);
    loadLayout->setContentsMargins(0, 8, 0, 0);
    loadLayout->setSpacing(14);
    showLoadingLabel_ = plainLabel(tr("正在获取配对码…"), QStringLiteral("showPairingLoading"), QStringLiteral("subtitle"));
    showLoadingLabel_->setAlignment(Qt::AlignCenter);
    loadLayout->addWidget(showLoadingLabel_);
    auto *loadActions = new QHBoxLayout;
    loadActions->addStretch();
    cancelShowLoadingBtn_ = dialogButton(tr("取消"), QStringLiteral("cancelShowLoading"));
    loadActions->addWidget(cancelShowLoadingBtn_);
    loadLayout->addLayout(loadActions);
    connect(cancelShowLoadingBtn_, &QPushButton::clicked, this, &PairingDialog::closeRequested);
    showStack_->addWidget(showLoadingView_);

    // 1: Active Code
    showCodeView_ = new QWidget;
    auto *codeLayout = new QVBoxLayout(showCodeView_);
    codeLayout->setContentsMargins(0, 0, 0, 0);
    codeLayout->setSpacing(14);
    showBanner_ = makeBanner(showBannerText_, QStringLiteral("showPairBanner"), QStringLiteral("showPairBannerText"));
    codeLayout->addWidget(showBanner_);

    auto *hint = plainLabel(tr("在另一台设备输入此码"), QStringLiteral("showPairHint"), QStringLiteral("subtitle"));
    codeLayout->addWidget(hint);

    auto *codeRow = new QHBoxLayout;
    codeRow->setSpacing(12);
    showCodeLabel_ = plainLabel({}, QStringLiteral("showPairCode"));
    showCodeLabel_->setWordWrap(false);
    showCodeLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    codeRow->addWidget(showCodeLabel_, 1);

    countdownRing_ = new CountdownRingWidget;
    countdownRing_->setObjectName(QStringLiteral("countdownRing"));
    codeRow->addWidget(countdownRing_, 0, Qt::AlignVCenter);

    copyCodeBtn_ = dialogButton(tr("复制"), QStringLiteral("copyPairCode"));
    codeRow->addWidget(copyCodeBtn_, 0, Qt::AlignVCenter);
    codeLayout->addLayout(codeRow);

    connect(copyCodeBtn_, &QPushButton::clicked, this, [this] {
        const QString plain = asciiDigits(showCodeLabel_->text());
        if (!plain.isEmpty()) {
            emit copyTextRequested(plain, tr("已复制配对码"));
        }
    });

    onlyOnceCheck_ = new QCheckBox(tr("只配这一次（配上的设备只能连一次，10 分钟内没连也失效）"));
    onlyOnceCheck_->setObjectName(QStringLiteral("pairOnlyOnce"));
    codeLayout->addWidget(onlyOnceCheck_);
    connect(onlyOnceCheck_, &QCheckBox::toggled, this, [this](bool checked) {
        clearBanner(showBanner_, showBannerText_);
        showRequested_ = true;
        emit openShowRequested(checked);
    });

    auto *codeActions = new QHBoxLayout;
    codeActions->addStretch();
    cancelShowBtn_ = dialogButton(tr("取消"), QStringLiteral("cancelShowPair"));
    codeActions->addWidget(cancelShowBtn_);
    codeLayout->addLayout(codeActions);
    connect(cancelShowBtn_, &QPushButton::clicked, this, &PairingDialog::closeRequested);
    showStack_->addWidget(showCodeView_);

    // 2: 64-device limit alert
    showFullView_ = new QWidget;
    showFullView_->setObjectName(QStringLiteral("pairFullAlert"));
    auto *fullLayout = new QVBoxLayout(showFullView_);
    fullLayout->setContentsMargins(0, 0, 0, 0);
    fullLayout->setSpacing(14);
    auto *fullHead = new QHBoxLayout;
    fullHead->setSpacing(10);
    showFullIcon_ = new IconView(22);
    fullHead->addWidget(showFullIcon_, 0, Qt::AlignTop);
    auto *fullCopy = new QVBoxLayout;
    fullCopy->setSpacing(4);
    showFullTitle_ = plainLabel(tr("已信任的设备满了"), QStringLiteral("pairFullTitle"), QStringLiteral("sheetTitle"));
    showFullBody_ = plainLabel(tr("最多 64 台。先在「已配对」里撤销不用的设备，再来配对。"), QStringLiteral("pairFullBody"),
                               QStringLiteral("sheetBody"));
    fullCopy->addWidget(showFullTitle_);
    fullCopy->addWidget(showFullBody_);
    fullHead->addLayout(fullCopy, 1);
    fullLayout->addLayout(fullHead);

    auto *fullActions = new QHBoxLayout;
    fullActions->setSpacing(8);
    fullActions->addStretch();
    fullCloseBtn_ = dialogButton(tr("取消"), QStringLiteral("cancelTrustedFull"));
    fullTempBtn_ = dialogButton(tr("只配这一次"), QStringLiteral("switchToTempFromFull"));
    fullGoPairedBtn_ = dialogButton(tr("去已配对"), QStringLiteral("goToPairedFromFull"), QStringLiteral("primary"));
    fullActions->addWidget(fullCloseBtn_);
    fullActions->addWidget(fullTempBtn_);
    fullActions->addWidget(fullGoPairedBtn_);
    fullLayout->addLayout(fullActions);
    connect(fullCloseBtn_, &QPushButton::clicked, this, &PairingDialog::closeRequested);
    connect(fullTempBtn_, &QPushButton::clicked, this, [this] {
        {
            const QSignalBlocker blocker(onlyOnceCheck_);
            onlyOnceCheck_->setChecked(true);
        }
        showStack_->setCurrentWidget(showLoadingView_);
        showRequested_ = true;
        emit openShowRequested(true);
    });
    connect(fullGoPairedBtn_, &QPushButton::clicked, this, &PairingDialog::navigateToPairedRequested);
    showStack_->addWidget(showFullView_);

    // 3: Show Success
    showSuccessView_ = new QWidget;
    showSuccessView_->setObjectName(QStringLiteral("showPairSuccess"));
    auto *showOkLayout = new QVBoxLayout(showSuccessView_);
    showOkLayout->setContentsMargins(0, 0, 0, 0);
    showOkLayout->setSpacing(14);
    auto *showOkHead = new QHBoxLayout;
    showOkHead->setSpacing(10);
    showSuccessIcon_ = new IconView(22);
    showOkHead->addWidget(showSuccessIcon_, 0, Qt::AlignTop);
    auto *showOkText = new QVBoxLayout;
    showOkText->setSpacing(4);
    showSuccessTitle_ = plainLabel({}, QStringLiteral("showPairSuccessTitle"), QStringLiteral("sheetTitle"));
    showSuccessDesc_ = plainLabel({}, QStringLiteral("showPairSuccessDesc"), QStringLiteral("sheetBody"));
    showOkText->addWidget(showSuccessTitle_);
    showOkText->addWidget(showSuccessDesc_);
    showOkHead->addLayout(showOkText, 1);
    showOkLayout->addLayout(showOkHead);

    showSuccessPermRow_ = new QFrame;
    showSuccessPermRow_->setObjectName(QStringLiteral("pairSuccessPermRow"));
    auto *permRowLayout = new QHBoxLayout(showSuccessPermRow_);
    permRowLayout->setContentsMargins(12, 8, 12, 8);
    permRowLayout->setSpacing(8);
    permRowLayout->addWidget(plainLabel(tr("权限"), QStringLiteral("pairSuccessPermLabel"), QStringLiteral("subtitle")), 1);
    showSuccessPermBtn_ = dialogButton({}, QStringLiteral("pairSuccessPermBtn"), QStringLiteral("permSummary"));
    permRowLayout->addWidget(showSuccessPermBtn_);
    showOkLayout->addWidget(showSuccessPermRow_);
    connect(showSuccessPermBtn_, &QPushButton::clicked, this, [this] {
        if (!showPairedId_.isEmpty()) {
            emit editPermissionsRequested(showPairedId_, showPairedName_, showPairedPerms_);
        }
    });

    auto *showOkActions = new QHBoxLayout;
    showOkActions->addStretch();
    showSuccessDoneBtn_ = dialogButton(tr("完成"), QStringLiteral("showPairDone"), QStringLiteral("primary"));
    showOkActions->addWidget(showSuccessDoneBtn_);
    showOkLayout->addLayout(showOkActions);
    connect(showSuccessDoneBtn_, &QPushButton::clicked, this, &PairingDialog::closeRequested);
    showStack_->addWidget(showSuccessView_);

    mainStack_->addWidget(showPage_);

    // ---------------- Enter Code Page ----------------
    enterPage_ = new QWidget;
    enterPage_->setObjectName(QStringLiteral("enterPairPage"));
    auto *enterRoot = new QVBoxLayout(enterPage_);
    enterRoot->setContentsMargins(0, 0, 0, 0);
    enterRoot->setSpacing(0);
    enterStack_ = new QStackedWidget;
    enterStack_->setObjectName(QStringLiteral("enterPairStack"));
    enterRoot->addWidget(enterStack_);

    // 0: Form
    enterFormView_ = new QWidget;
    auto *formLayout = new QVBoxLayout(enterFormView_);
    formLayout->setContentsMargins(0, 0, 0, 0);
    formLayout->setSpacing(12);

    enterBanner_ = makeBanner(enterBannerText_, QStringLiteral("enterPairBanner"), QStringLiteral("enterPairBannerText"));
    formLayout->addWidget(enterBanner_);

    // Compact Peer Address + LAN Scan (P-UID7-1 = A)
    auto *peerGroup = new QVBoxLayout;
    peerGroup->setSpacing(6);
    peerGroup->addWidget(plainLabel(tr("对方地址"), QStringLiteral("pairPeerLabel"), QStringLiteral("fieldLabel")));
    auto *peerRow = new QHBoxLayout;
    peerRow->setSpacing(8);
    peerAddressEdit_ = new QLineEdit;
    peerAddressEdit_->setObjectName(QStringLiteral("pairPeerAddress"));
    peerAddressEdit_->setAccessibleName(tr("对方地址"));
    peerAddressEdit_->setPlaceholderText(tr("局域网自动发现，或填对方 IP[:端口]"));
    peerRow->addWidget(peerAddressEdit_, 1);
    lanScanBtn_ = dialogButton(tr("扫描"), QStringLiteral("scanPairLan"));
    lanScanBtn_->setToolTip(tr("扫描局域网待配对设备"));
    peerRow->addWidget(lanScanBtn_);
    peerGroup->addLayout(peerRow);

    peerErrorLabel_ = plainLabel({}, QStringLiteral("pairPeerError"), QStringLiteral("fieldError"));
    peerErrorLabel_->hide();
    peerGroup->addWidget(peerErrorLabel_);

    lanScanStatusLabel_ = plainLabel({}, QStringLiteral("lanScanStatus"), QStringLiteral("subtitle"));
    lanScanStatusLabel_->hide();
    peerGroup->addWidget(lanScanStatusLabel_);

    lanChipsHost_ = new QWidget;
    lanChipsHost_->setObjectName(QStringLiteral("lanPairChips"));
    lanChipsLayout_ = new FlowLayout(6);
    lanChipsHost_->setLayout(lanChipsLayout_);
    lanChipsHost_->hide();
    peerGroup->addWidget(lanChipsHost_);
    formLayout->addLayout(peerGroup);

    // 6-digit Pairing Code
    auto *codeGroup = new QVBoxLayout;
    codeGroup->setSpacing(6);
    codeGroup->addWidget(plainLabel(tr("配对码"), QStringLiteral("pairCodeLabel"), QStringLiteral("fieldLabel")));
    pairCodeInput_ = new OtpSixInput(tr("配对码"));
    pairCodeInput_->setObjectName(QStringLiteral("pairCodeInput"));
    codeGroup->addWidget(pairCodeInput_);
    formLayout->addLayout(codeGroup);

    // Optional Two-step TOTP section
    totpSection_ = new QWidget;
    totpSection_->setObjectName(QStringLiteral("pairTotpSection"));
    auto *totpLayout = new QVBoxLayout(totpSection_);
    totpLayout->setContentsMargins(0, 4, 0, 0);
    totpLayout->setSpacing(6);
    totpLayout->addWidget(plainLabel(tr("动态码"), QStringLiteral("pairTotpLabel"), QStringLiteral("fieldLabel")));
    totpCodeInput_ = new OtpSixInput(tr("动态码"));
    totpCodeInput_->setObjectName(QStringLiteral("pairTotpInput"));
    totpLayout->addWidget(totpCodeInput_);
    totpLayout->addWidget(plainLabel(tr("验证器 App 里的 6 位数字"), QStringLiteral("pairTotpHint"), QStringLiteral("subtitle")));
    totpSection_->hide();
    formLayout->addWidget(totpSection_);

    enterPendingLabel_ = plainLabel(tr("正在配对…"), QStringLiteral("enterPairPending"), QStringLiteral("subtitle"));
    enterPendingLabel_->hide();
    formLayout->addWidget(enterPendingLabel_);

    auto *enterActions = new QHBoxLayout;
    enterActions->setSpacing(8);
    enterActions->addStretch();
    cancelEnterBtn_ = dialogButton(tr("取消"), QStringLiteral("cancelEnterPair"));
    submitEnterBtn_ = dialogButton(tr("配对"), QStringLiteral("submitEnterPair"), QStringLiteral("primary"));
    submitEnterBtn_->setEnabled(false);
    enterActions->addWidget(cancelEnterBtn_);
    enterActions->addWidget(submitEnterBtn_);
    formLayout->addLayout(enterActions);
    enterStack_->addWidget(enterFormView_);

    // 1: Enter Success
    enterSuccessView_ = new QWidget;
    enterSuccessView_->setObjectName(QStringLiteral("enterPairSuccess"));
    auto *enterOkLayout = new QVBoxLayout(enterSuccessView_);
    enterOkLayout->setContentsMargins(0, 0, 0, 0);
    enterOkLayout->setSpacing(14);
    auto *enterOkHead = new QHBoxLayout;
    enterOkHead->setSpacing(10);
    enterSuccessIcon_ = new IconView(22);
    enterOkHead->addWidget(enterSuccessIcon_, 0, Qt::AlignTop);
    auto *enterOkText = new QVBoxLayout;
    enterOkText->setSpacing(4);
    enterSuccessTitle_ = plainLabel({}, QStringLiteral("enterPairSuccessTitle"), QStringLiteral("sheetTitle"));
    enterSuccessAddr_ = plainLabel({}, QStringLiteral("enterPairSuccessAddr"), QStringLiteral("subtitle"));
    enterSuccessDesc_ = plainLabel({}, QStringLiteral("enterPairSuccessDesc"), QStringLiteral("sheetBody"));
    enterOkText->addWidget(enterSuccessTitle_);
    enterOkText->addWidget(enterSuccessAddr_);
    enterOkText->addWidget(enterSuccessDesc_);
    enterOkHead->addLayout(enterOkText, 1);
    enterOkLayout->addLayout(enterOkHead);
    auto *enterOkActions = new QHBoxLayout;
    enterOkActions->addStretch();
    enterSuccessDoneBtn_ = dialogButton(tr("完成"), QStringLiteral("enterPairDone"), QStringLiteral("primary"));
    enterOkActions->addWidget(enterSuccessDoneBtn_);
    enterOkLayout->addLayout(enterOkActions);
    enterStack_->addWidget(enterSuccessView_);

    mainStack_->addWidget(enterPage_);

    connect(cancelEnterBtn_, &QPushButton::clicked, this, &PairingDialog::closeRequested);
    connect(enterSuccessDoneBtn_, &QPushButton::clicked, this, &PairingDialog::closeRequested);
    connect(lanScanBtn_, &QPushButton::clicked, this, [this] {
        if (lanScanning_) return;
        lanScanning_ = true;
        lanScanBtn_->setEnabled(false);
        lanScanStatusLabel_->setText(tr("正在扫描局域网…"));
        lanScanStatusLabel_->show();
        emit lanScanRequested();
    });
    connect(peerAddressEdit_, &QLineEdit::textEdited, this, [this] {
        clearBanner(enterBanner_, enterBannerText_);
        updateEnterSubmitState();
    });
    connect(pairCodeInput_, &OtpSixInput::edited, this, [this] {
        clearBanner(enterBanner_, enterBannerText_);
        updateEnterSubmitState();
    });
    connect(totpCodeInput_, &OtpSixInput::edited, this, [this] {
        clearBanner(enterBanner_, enterBannerText_);
        updateEnterSubmitState();
    });
    connect(pairCodeInput_, &OtpSixInput::returnPressed, this, &PairingDialog::submitEnter);
    connect(totpCodeInput_, &OtpSixInput::returnPressed, this, &PairingDialog::submitEnter);
    connect(submitEnterBtn_, &QPushButton::clicked, this, &PairingDialog::submitEnter);

    countdownTimer_.setInterval(1000);
    connect(&countdownTimer_, &QTimer::timeout, this, &PairingDialog::updateCountdown);
}

void PairingDialog::resetForOpen(bool hostAvailable, bool clientAvailable, bool serviceAttached, bool serviceAgentReady,
                                 int permanentCount, int defaultPort, const QString &defaultPermSpec) {
    hostAvailable_ = hostAvailable;
    clientAvailable_ = clientAvailable;
    serviceAttached_ = serviceAttached;
    serviceAgentReady_ = serviceAgentReady;
    waitingServiceAgent_ = false;
    permanentCount_ = permanentCount;
    defaultPort_ = defaultPort > 0 ? defaultPort : 44100;
    defaultPermSpec_ = defaultPermSpec.isEmpty() ? QStringLiteral("control,clipboard,audio") : defaultPermSpec;

    countdownTimer_.stop();
    showCodeActive_ = false;
    showRequested_ = false;
    showPairedId_.clear();
    showPairedName_.clear();
    showPairedPerms_.clear();
    clearBanner(showBanner_, showBannerText_);
    {
        const QSignalBlocker blocker(onlyOnceCheck_);
        onlyOnceCheck_->setChecked(false);
    }

    // Reset Enter page state
    totpRequired_ = false;
    pairRunning_ = false;
    pairGotResult_ = false;
    lanScanTriggeredOnce_ = false;
    lanScanning_ = false;
    lanHosts_.clear();
    rebuildLanChips();
    lanScanStatusLabel_->hide();
    clearBanner(enterBanner_, enterBannerText_);
    {
        const QSignalBlocker blocker(peerAddressEdit_);
        peerAddressEdit_->clear();
    }
    peerErrorLabel_->hide();
    setStyleFlag(peerAddressEdit_, "invalid", false);
    pairCodeInput_->clear();
    totpCodeInput_->clear();
    totpSection_->hide();
    enterPendingLabel_->hide();
    tabShowBtn_->setEnabled(hostAvailable_);
    tabShowBtn_->setToolTip(hostAvailable_ ? QString() : tr("本机无主机核心，仅支持输入配对码"));
    tabEnterBtn_->setEnabled(clientAvailable_);
    tabEnterBtn_->setToolTip(clientAvailable_ ? QString() : tr("未安装客户端核心"));
    peerAddressEdit_->setEnabled(true);
    pairCodeInput_->setEnabled(true);
    totpCodeInput_->setEnabled(true);
    lanScanBtn_->setEnabled(true);
    enterStack_->setCurrentWidget(enterFormView_);
    updateEnterSubmitState();

    if (hostAvailable_) {
        selectTab(Tab::ShowCode);
    } else {
        selectTab(Tab::EnterCode);
    }
}

void PairingDialog::setHostAvailability(bool hostAvailable, bool serviceAttached, bool serviceAgentReady) {
    hostAvailable_ = hostAvailable;
    serviceAttached_ = serviceAttached;
    serviceAgentReady_ = serviceAgentReady;
    tabShowBtn_->setEnabled(hostAvailable_);
    tabShowBtn_->setToolTip(hostAvailable_ ? QString() : tr("本机无主机核心，仅支持输入配对码"));
    if (waitingServiceAgent_ && hostAvailable_ && serviceAttached_ && serviceAgentReady_ && currentTab() == Tab::ShowCode) {
        waitingServiceAgent_ = false;
        showLoadingLabel_->setText(tr("正在获取配对码…"));
        showRequested_ = true;
        emit openShowRequested(onlyOnceCheck_->isChecked());
    }
}

void PairingDialog::applyTheme(const QColor &ringTrack, const QColor &ringArc, const QColor &ringText, const QColor &textColor,
                               const QColor &mutedColor, const QColor &warnIconColor, const QColor &dangerIconColor,
                               const QColor &goodIconColor) {
    warnIconColor_ = warnIconColor;
    dangerIconColor_ = dangerIconColor;
    goodIconColor_ = goodIconColor;
    countdownRing_->setColors(ringTrack, ringArc, ringText);
    closeBtn_->setIcon(lineIcon(QStringLiteral("close"), mutedColor, textColor));
    showFullIcon_->setIcon(lineIcon(QStringLiteral("warning"), warnIconColor));
    showSuccessIcon_->setIcon(lineIcon(QStringLiteral("shield"), goodIconColor));
    enterSuccessIcon_->setIcon(lineIcon(QStringLiteral("shield"), goodIconColor));
}

void PairingDialog::selectTab(Tab tab) {
    if (tab == Tab::ShowCode && !hostAvailable_) {
        tab = Tab::EnterCode;
    }
    if (tab == Tab::ShowCode) {
        {
            const QSignalBlocker b1(tabShowBtn_);
            const QSignalBlocker b2(tabEnterBtn_);
            tabShowBtn_->setChecked(true);
            tabEnterBtn_->setChecked(false);
        }
        mainStack_->setCurrentWidget(showPage_);
        if (showStack_->currentWidget() == showSuccessView_) {
            return;
        }
        if (!onlyOnceCheck_->isChecked() && permanentCount_ >= kMaxTrustedDevices) {
            onShowFullLimit(kMaxTrustedDevices);
            return;
        }
        if (serviceAttached_ && !serviceAgentReady_) {
            waitingServiceAgent_ = true;
            showLoadingLabel_->setText(tr("系统服务正在拉起主机，请稍候…"));
            showStack_->setCurrentWidget(showLoadingView_);
            return;
        }
        waitingServiceAgent_ = false;
        if (!showCodeActive_) {
            showLoadingLabel_->setText(tr("正在获取配对码…"));
            showStack_->setCurrentWidget(showLoadingView_);
            showRequested_ = true;
            emit openShowRequested(onlyOnceCheck_->isChecked());
        } else {
            showStack_->setCurrentWidget(showCodeView_);
        }
    } else {
        if (showCodeActive_ || showRequested_) {
            showCodeActive_ = false;
            showRequested_ = false;
            countdownTimer_.stop();
            emit cancelShowRequested();
        }
        waitingServiceAgent_ = false;
        {
            const QSignalBlocker b1(tabShowBtn_);
            const QSignalBlocker b2(tabEnterBtn_);
            tabShowBtn_->setChecked(false);
            tabEnterBtn_->setChecked(true);
        }
        mainStack_->setCurrentWidget(enterPage_);
        if (enterStack_->currentWidget() == enterFormView_ && !lanScanTriggeredOnce_ && !lanScanning_) {
            lanScanTriggeredOnce_ = true;
            lanScanning_ = true;
            lanScanBtn_->setEnabled(false);
            lanScanStatusLabel_->setText(tr("正在扫描局域网…"));
            lanScanStatusLabel_->show();
            emit lanScanRequested();
        }
    }
}

void PairingDialog::onPairCode(const QString &code, int ttlSec, bool temp, const QString &rotated) {
    waitingServiceAgent_ = false;
    showCodeActive_ = true;
    showRequested_ = true;
    showTtlSec_ = ttlSec > 0 ? ttlSec : kDefaultPairTtlSec;
    showDeadline_ = QDateTime::currentDateTime().addSecs(showTtlSec_);
    {
        const QSignalBlocker blocker(onlyOnceCheck_);
        onlyOnceCheck_->setChecked(temp);
    }
    const QString grouped = groupDigits(code);
    showCodeLabel_->setText(grouped);
    showCodeLabel_->setAccessibleName(tr("配对码：%1").arg(grouped));
    if (rotated == QLatin1String("fails")) {
        showBanner(showBanner_, showBannerText_, QStringLiteral("warn"), tr("输错太多次，已换了新码"));
    } else if (rotated == QLatin1String("expired")) {
        showBanner(showBanner_, showBannerText_, QStringLiteral("warn"), tr("上一个配对码已过期，已换了新码"));
    } else {
        clearBanner(showBanner_, showBannerText_);
    }
    showStack_->setCurrentWidget(showCodeView_);
    updateCountdown();
    countdownTimer_.start();
}

void PairingDialog::onPairClosed(const QString &reason, int maxDevices) {
    if (reason == QLatin1String("full")) {
        onShowFullLimit(maxDevices > 0 ? maxDevices : kMaxTrustedDevices);
        return;
    }
    if (reason == QLatin1String("done")) {
        return;
    }
    if (reason == QLatin1String("expired")) {
        if (showCodeActive_) {
            countdownRing_->setCountdown(0, showTtlSec_);
            countdownTimer_.stop();
        }
        return;
    }
    showCodeActive_ = false;
    showRequested_ = false;
    countdownTimer_.stop();
    if (showStack_->currentWidget() == showCodeView_) {
        showBanner(showBanner_, showBannerText_, QStringLiteral("warn"), tr("配对窗口已关闭"));
    }
}

void PairingDialog::onShowFullLimit(int maxDevices) {
    waitingServiceAgent_ = false;
    showCodeActive_ = false;
    showRequested_ = false;
    countdownTimer_.stop();
    const int limit = maxDevices > 0 ? maxDevices : kMaxTrustedDevices;
    showFullTitle_->setText(tr("已信任的设备满了"));
    showFullBody_->setText(tr("最多 %1 台。先在「已配对」里撤销不用的设备，再来配对。").arg(limit));
    showStack_->setCurrentWidget(showFullView_);
    fullGoPairedBtn_->setFocus(Qt::OtherFocusReason);
}

void PairingDialog::onShowHostStopped() {
    if (!showCodeActive_ && !showRequested_ && showStack_->currentWidget() != showLoadingView_) return;
    waitingServiceAgent_ = false;
    showCodeActive_ = false;
    showRequested_ = false;
    countdownTimer_.stop();
    if (showStack_->currentWidget() == showLoadingView_) {
        showLoadingLabel_->setText(tr("主机已停止"));
    } else if (showStack_->currentWidget() == showCodeView_) {
        showBanner(showBanner_, showBannerText_, QStringLiteral("warn"), tr("主机已停止，配对已关闭"));
    }
}

void PairingDialog::onPairDone(const QString &name, const QString &addr, const QString &id, const QString &permsSpec, bool temp) {
    waitingServiceAgent_ = false;
    showCodeActive_ = false;
    showRequested_ = false;
    countdownTimer_.stop();
    showPairedId_ = id;
    showPairedName_ = name;
    showPairedPerms_ = permsSpec.isEmpty() ? defaultPermSpec_ : permsSpec;
    const QString shownName = name.isEmpty() ? addr : name;
    showSuccessTitle_->setText(tr("已和「%1」配对").arg(shownName.isEmpty() ? tr("对方设备") : shownName));
    showSuccessDesc_->setText(temp ? tr("它可以连这台电脑一次。连过一次，或 10 分钟内没连，就失效。")
                                   : tr("以后它连这台电脑不用输密码。"));
    if (!temp && !id.isEmpty()) {
        updateShowSuccessPermissions(id, showPairedPerms_);
        showSuccessPermRow_->show();
    } else {
        showSuccessPermRow_->hide();
    }
    showStack_->setCurrentWidget(showSuccessView_);
    showSuccessDoneBtn_->setFocus(Qt::OtherFocusReason);
}

void PairingDialog::updateShowSuccessPermissions(const QString &id, const QString &permsSpec) {
    if (showPairedId_.isEmpty() || id != showPairedId_) return;
    showPairedPerms_ = permsSpec;
    const uint8_t mask = parsePermMask(permsSpec);
    showSuccessPermBtn_->setText(formatPermissionButtonSummary(mask));
    showSuccessPermBtn_->setToolTip(formatPermissionTooltip(mask));
    showSuccessPermBtn_->setAccessibleName(tr("%1 的权限：%2").arg(showPairedName_, formatPermissionTooltip(mask)));
}

void PairingDialog::updateCountdown() {
    const qint64 left = std::max<qint64>(0, QDateTime::currentDateTime().secsTo(showDeadline_));
    countdownRing_->setCountdown(static_cast<int>(left), showTtlSec_);
    if (left <= 0) {
        countdownTimer_.stop();
    }
}

void PairingDialog::onLanScanResult(const QList<LanHostEntry> &hosts, int) {
    lanScanning_ = false;
    lanScanBtn_->setEnabled(!pairRunning_);
    lanHosts_.clear();
    for (const LanHostEntry &entry : hosts) {
        if (entry.pairing) {
            lanHosts_.append(entry);
        }
    }
    rebuildLanChips();
    if (lanHosts_.isEmpty()) {
        lanScanStatusLabel_->setText(tr("未发现正在配对的局域网设备，可手动填写对方 IP[:端口]"));
        lanScanStatusLabel_->show();
    } else if (lanHosts_.size() == 1 && peerAddressEdit_->text().trimmed().isEmpty()) {
        const QSignalBlocker blocker(peerAddressEdit_);
        peerAddressEdit_->setText(lanHosts_.constFirst().address());
        lanScanStatusLabel_->setText(tr("已自动填入局域网发现设备"));
        lanScanStatusLabel_->show();
        updateEnterSubmitState();
    } else {
        lanScanStatusLabel_->setText(tr("发现 %1 台正在配对的设备，点选可填入").arg(lanHosts_.size()));
        lanScanStatusLabel_->show();
    }
}

void PairingDialog::rebuildLanChips() {
    if (!lanChipsLayout_) return;
    while (QLayoutItem *item = lanChipsLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    for (const LanHostEntry &entry : std::as_const(lanHosts_)) {
        const QString addr = entry.address();
        const QString title = entry.name.isEmpty() ? addr : QStringLiteral("%1 (%2)").arg(entry.name, addr);
        auto *chip = dialogButton(title, QStringLiteral("lanChip-") + addr, QStringLiteral("lanChip"));
        connect(chip, &QPushButton::clicked, this, [this, addr] {
            peerAddressEdit_->setText(addr);
            clearBanner(enterBanner_, enterBannerText_);
            updateEnterSubmitState();
            pairCodeInput_->setFocus(Qt::OtherFocusReason);
        });
        lanChipsLayout_->addWidget(chip);
    }
    lanChipsHost_->setVisible(!lanHosts_.isEmpty());
}

void PairingDialog::onPairClientStarted() {
    pairRunning_ = true;
    pairGotResult_ = false;
    clearBanner(enterBanner_, enterBannerText_);
    enterPendingLabel_->show();
    tabShowBtn_->setEnabled(false);
    tabEnterBtn_->setEnabled(false);
    peerAddressEdit_->setEnabled(false);
    lanScanBtn_->setEnabled(false);
    pairCodeInput_->setEnabled(false);
    totpCodeInput_->setEnabled(false);
    submitEnterBtn_->setEnabled(false);
}

void PairingDialog::onPairClientLine(const CoreMessage &message) {
    if (message.topic != QLatin1String("pair-client")) return;
    pairGotResult_ = true;
    pairRunning_ = false;
    enterPendingLabel_->hide();
    tabShowBtn_->setEnabled(hostAvailable_);
    tabEnterBtn_->setEnabled(clientAvailable_);
    peerAddressEdit_->setEnabled(true);
    lanScanBtn_->setEnabled(!lanScanning_);
    pairCodeInput_->setEnabled(true);
    totpCodeInput_->setEnabled(true);

    if (message.value(QStringLiteral("ok")) == QLatin1String("1")) {
        const QString name = message.value(QStringLiteral("name"));
        const QString addr = message.value(QStringLiteral("addr"));
        const bool temp = message.value(QStringLiteral("temp")) == QLatin1String("1");
        const QString shown = name.isEmpty() ? addr : name;
        enterSuccessTitle_->setText(tr("已和「%1」配对").arg(shown.isEmpty() ? tr("对方设备") : shown));
        enterSuccessAddr_->setText(addr);
        enterSuccessAddr_->setVisible(!addr.isEmpty());
        enterSuccessDesc_->setText(temp ? tr("它可以连这台电脑一次。连过一次，或 10 分钟内没连，就失效。")
                                        : tr("以后它连这台电脑不用输密码。"));
        enterStack_->setCurrentWidget(enterSuccessView_);
        enterSuccessDoneBtn_->setFocus(Qt::OtherFocusReason);
        return;
    }

    const QString error = message.value(QStringLiteral("error"));
    if (error == QLatin1String("totp-required")) {
        showBanner(enterBanner_, enterBannerText_, QStringLiteral("warn"), tr("对方开了二次验证，请输入动态码"));
        totpRequired_ = true;
        totpSection_->show();
        pairCodeInput_->setInvalid(false);
        totpCodeInput_->clear();
        totpCodeInput_->setFocus(Qt::OtherFocusReason);
    } else if (error == QLatin1String("totp-wrong")) {
        showBanner(enterBanner_, enterBannerText_, QStringLiteral("err"), tr("动态码不对"));
        totpRequired_ = true;
        totpSection_->show();
        pairCodeInput_->setInvalid(false);
        totpCodeInput_->setInvalid(true);
        totpCodeInput_->setFocus(Qt::OtherFocusReason);
    } else if (error == QLatin1String("replaced")) {
        showBanner(enterBanner_, enterBannerText_, QStringLiteral("warn"),
                   tr("这个码已经换掉了，输对方屏幕上的新码"));
        pairCodeInput_->setInvalid(true);
        totpCodeInput_->setInvalid(false);
        pairCodeInput_->setFocus(Qt::OtherFocusReason);
    } else if (error == QLatin1String("wrong-code")) {
        showBanner(enterBanner_, enterBannerText_, QStringLiteral("err"), tr("配对码不对"));
        pairCodeInput_->setInvalid(true);
        totpCodeInput_->setInvalid(false);
        pairCodeInput_->setFocus(Qt::OtherFocusReason);
    } else if (error == QLatin1String("not-pairing")) {
        showBanner(enterBanner_, enterBannerText_, QStringLiteral("err"), tr("对方现在没有打开配对"));
    } else if (error == QLatin1String("unreachable")) {
        showBanner(enterBanner_, enterBannerText_, QStringLiteral("err"), tr("连不上对方，请检查地址和局域网连接"));
    } else if (error == QLatin1String("store")) {
        showBanner(enterBanner_, enterBannerText_, QStringLiteral("err"), tr("配对成功，但本机保存设备凭据失败"));
    } else {
        showBanner(enterBanner_, enterBannerText_, QStringLiteral("err"), tr("配对失败"));
    }
    updateEnterSubmitState();
}

void PairingDialog::onPairClientFinished(int) {
    if (!pairRunning_ && pairGotResult_) return;
    pairRunning_ = false;
    enterPendingLabel_->hide();
    tabShowBtn_->setEnabled(hostAvailable_);
    tabEnterBtn_->setEnabled(clientAvailable_);
    peerAddressEdit_->setEnabled(true);
    lanScanBtn_->setEnabled(!lanScanning_);
    pairCodeInput_->setEnabled(true);
    totpCodeInput_->setEnabled(true);
    if (!pairGotResult_) {
        showBanner(enterBanner_, enterBannerText_, QStringLiteral("err"), tr("配对请求超时或没有收到响应"));
    }
    updateEnterSubmitState();
}

void PairingDialog::updateEnterSubmitState() {
    const QString rawPeer = peerAddressEdit_->text().trimmed();
    Endpoint ep;
    QString err;
    const bool epOk = !rawPeer.isEmpty() && parseEndpoint(rawPeer, defaultPort_, ep, err);
    if (!rawPeer.isEmpty() && !epOk) {
        peerErrorLabel_->setText(err);
        peerErrorLabel_->show();
        setStyleFlag(peerAddressEdit_, "invalid", true);
    } else {
        peerErrorLabel_->hide();
        setStyleFlag(peerAddressEdit_, "invalid", false);
    }
    const bool codeReady = pairCodeInput_->code().size() == kPairDigits;
    const bool totpReady = !totpRequired_ || totpCodeInput_->code().size() == kPairDigits;
    submitEnterBtn_->setEnabled(!pairRunning_ && epOk && codeReady && totpReady);
}

void PairingDialog::submitEnter() {
    if (!submitEnterBtn_->isEnabled()) return;
    Endpoint ep;
    QString err;
    if (!parseEndpoint(peerAddressEdit_->text(), defaultPort_, ep, err)) {
        peerErrorLabel_->setText(err);
        peerErrorLabel_->show();
        setStyleFlag(peerAddressEdit_, "invalid", true);
        peerAddressEdit_->setFocus(Qt::OtherFocusReason);
        return;
    }
    const QString code = pairCodeInput_->code();
    const QString totp = totpRequired_ ? totpCodeInput_->code() : QString();
    if (code.size() != kPairDigits || (totpRequired_ && totp.size() != kPairDigits)) return;
    emit submitEnterRequested(ep, code, totp);
}

void PairingDialog::showBanner(QFrame *banner, QLabel *textLabel, const QString &tone, const QString &text) {
    textLabel->setText(text);
    banner->setProperty("tone", tone);
    textLabel->setProperty("tone", tone);
    repolish(banner);
    repolish(textLabel);
    banner->show();
}

void PairingDialog::clearBanner(QFrame *banner, QLabel *textLabel) {
    banner->hide();
    textLabel->clear();
}

PairingDialog::Tab PairingDialog::currentTab() const {
    return mainStack_->currentWidget() == enterPage_ ? Tab::EnterCode : Tab::ShowCode;
}

bool PairingDialog::onlyOnceSelected() const { return onlyOnceCheck_->isChecked(); }

QWidget *PairingDialog::defaultFocusWidget() const {
    return currentTab() == Tab::EnterCode ? static_cast<QWidget *>(peerAddressEdit_)
                                          : static_cast<QWidget *>(cancelShowBtn_);
}

} // namespace ashdesk
