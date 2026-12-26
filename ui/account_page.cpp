#include "account_page.h"

#include "controls.h"
#include "e2ee_crypto.h"
#include "liquid_glass.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QDate>
#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QHostInfo>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QRunnable>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyle>
#include <QThreadPool>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cstring>
#include <memory>
#include <utility>

namespace ashdesk {
namespace {

constexpr int kPasswordMinLen = 8;
constexpr int kPasswordMaxLen = 128;

QString formatThreeDigitGroups(const QString &raw) {
    QString digits;
    digits.reserve(raw.size());
    for (const QChar ch : raw) {
        if (ch.isDigit()) digits.append(ch);
    }
    if (digits.size() == 9) {
        return digits.mid(0, 3) + u' ' + digits.mid(3, 3) + u' ' + digits.mid(6, 3);
    }
    return raw.trimmed();
}

QByteArray buildInitialEnvelopeAad(const QString &normalizedEmail) {
    return QByteArray("ashdesk:cfg-key:v1:") + normalizedEmail.toUtf8();
}

void runArgon2OnPool(QByteArray passwordUtf8, const PreloginKdfParams &params,
                     std::function<void(DerivedAccountKeys)> onDone) {
    struct Worker final : public QRunnable {
        QByteArray pass;
        PreloginKdfParams kdf;
        std::function<void(DerivedAccountKeys)> done;

        void run() override {
            DerivedAccountKeys keys = deriveAccountKeys(pass, kdf);
            secureWipe(pass);
            if (done) done(std::move(keys));
        }
    };
    auto *task = new Worker;
    task->pass = std::move(passwordUtf8);
    task->kdf = params;
    task->done = std::move(onDone);
    task->setAutoDelete(true);
    QThreadPool::globalInstance()->start(task);
}

QFrame *makeErrorBanner(QLabel *&labelOut, QPushButton *&settingsBtnOut, const QString &frameName,
                        const QString &labelName, const QString &btnName, const QString &settingsText) {
    auto *banner = new QFrame;
    banner->setObjectName(frameName);
    banner->setProperty("tone", "err");
    banner->hide();
    auto *row = new QHBoxLayout(banner);
    row->setContentsMargins(12, 8, 12, 8);
    row->setSpacing(8);
    labelOut = new QLabel;
    labelOut->setObjectName(labelName);
    labelOut->setProperty("tone", "err");
    labelOut->setWordWrap(true);
    row->addWidget(labelOut, 1);
    settingsBtnOut = new QPushButton(settingsText);
    settingsBtnOut->setObjectName(btnName);
    settingsBtnOut->setProperty("role", "link");
    settingsBtnOut->hide();
    row->addWidget(settingsBtnOut, 0, Qt::AlignVCenter);
    return banner;
}

void setStyleFlag(QWidget *widget, const char *name, bool on) {
    if (!widget) return;
    if (widget->property(name).toBool() == on) return;
    widget->setProperty(name, on);
    if (QStyle *st = widget->style()) {
        st->unpolish(widget);
        st->polish(widget);
    }
    widget->update();
}

} // namespace

AccountPage::AccountPage(AccountClient &client, AccountSessionStore &store, QWidget *parent)
    : QWidget(parent), client_(client), store_(store) {
    buildUi();
    refreshKeystoreAvailability();
    updateAuthFormState();
}

AccountPage::~AccountPage() {
    if (session_.has_value()) {
        session_->wipe();
    }
}

void AccountPage::buildUi() {
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(14);

    rootStack_ = new QStackedWidget;
    rootStack_->setObjectName(QStringLiteral("accountRootStack"));
    outer->addWidget(rootStack_, 1);

    // ==================== 0. Logged-out centered card ====================
    auto *loggedOutWrap = new QWidget;
    auto *loggedOutWrapLayout = new QVBoxLayout(loggedOutWrap);
    loggedOutWrapLayout->setContentsMargins(0, 8, 0, 12);
    loggedOutWrapLayout->setSpacing(12);
    loggedOutWrapLayout->setAlignment(Qt::AlignHCenter | Qt::AlignTop);

    authCard_ = new GlassPanel(GlassRole::Action, 22);
    authCard_->setObjectName(QStringLiteral("accountAuthCard"));
    authCard_->setMinimumWidth(0);
    authCard_->setMaximumWidth(400);
    authCard_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    auto *cardCol = new QVBoxLayout(authCard_);
    cardCol->setContentsMargins(24, 22, 24, 22);
    cardCol->setSpacing(14);

    auto *title = new QLabel(tr("账号"));
    title->setProperty("role", "pageTitle");
    cardCol->addWidget(title);

    auto *subtitle = new QLabel(tr("登录后在多台设备间同步设备列表和设置"));
    subtitle->setProperty("role", "muted");
    subtitle->setWordWrap(true);
    cardCol->addWidget(subtitle);

    authSubStack_ = new QStackedWidget;
    authSubStack_->setObjectName(QStringLiteral("accountAuthSubStack"));
    cardCol->addWidget(authSubStack_);

    // ---- Sub-page 0: Login / Register ----
    auto *authMainPage = new QWidget;
    auto *authCol = new QVBoxLayout(authMainPage);
    authCol->setContentsMargins(0, 0, 0, 0);
    authCol->setSpacing(12);

    auto *segFrame = new QFrame;
    segFrame->setProperty("role", "segmented");
    auto *segRow = new QHBoxLayout(segFrame);
    segRow->setContentsMargins(3, 3, 3, 3);
    segRow->setSpacing(3);
    tabLogin_ = new QPushButton(tr("登录"));
    tabLogin_->setObjectName(QStringLiteral("accountTabLogin"));
    tabLogin_->setCheckable(true);
    tabLogin_->setChecked(true);
    tabRegister_ = new QPushButton(tr("注册"));
    tabRegister_->setObjectName(QStringLiteral("accountTabRegister"));
    tabRegister_->setCheckable(true);
    authModeGroup_ = new QButtonGroup(this);
    authModeGroup_->setExclusive(true);
    authModeGroup_->addButton(tabLogin_, 0);
    authModeGroup_->addButton(tabRegister_, 1);
    segRow->addWidget(tabLogin_, 1);
    segRow->addWidget(tabRegister_, 1);
    authCol->addWidget(segFrame);

    auto *emailLabel = new QLabel(tr("邮箱"));
    emailLabel->setProperty("role", "fieldLabel");
    authCol->addWidget(emailLabel);
    emailInput_ = new QLineEdit;
    emailInput_->setObjectName(QStringLiteral("accountEmail"));
    emailInput_->setPlaceholderText(QStringLiteral("you@example.com"));
    emailInput_->setMinimumWidth(0);
    authCol->addWidget(emailInput_);

    // Register-only 6-digit email verification code
    codeSection_ = new QWidget;
    codeSection_->setObjectName(QStringLiteral("accountCodeSection"));
    auto *codeLayout = new QVBoxLayout(codeSection_);
    codeLayout->setContentsMargins(0, 0, 0, 0);
    codeLayout->setSpacing(6);
    auto *codeHead = new QHBoxLayout;
    codeHead->setContentsMargins(0, 0, 0, 0);
    codeHead->setSpacing(8);
    auto *codeLbl = new QLabel(tr("验证码"));
    codeLbl->setProperty("role", "fieldLabel");
    codeHead->addWidget(codeLbl);
    codeHead->addStretch(1);
    sendCodeBtn_ = new QPushButton(tr("获取验证码"));
    sendCodeBtn_->setObjectName(QStringLiteral("accountSendCode"));
    sendCodeBtn_->setProperty("role", "link");
    codeHead->addWidget(sendCodeBtn_);
    codeLayout->addLayout(codeHead);

    registerOtp_ = new OtpSixInput(tr("注册验证码"), codeSection_);
    registerOtp_->setObjectName(QStringLiteral("accountRegisterOtp"));
    codeLayout->addWidget(registerOtp_);

    codeValidityHint_ = new QLabel(tr("10 分钟内有效"));
    codeValidityHint_->setProperty("role", "muted");
    codeValidityHint_->setWordWrap(true);
    codeLayout->addWidget(codeValidityHint_);
    codeSection_->hide();
    authCol->addWidget(codeSection_);

    auto *passLabel = new QLabel(tr("密码"));
    passLabel->setProperty("role", "fieldLabel");
    authCol->addWidget(passLabel);

    auto *passRow = new QHBoxLayout;
    passRow->setContentsMargins(0, 0, 0, 0);
    passRow->setSpacing(6);
    passwordInput_ = new QLineEdit;
    passwordInput_->setObjectName(QStringLiteral("accountPassword"));
    passwordInput_->setEchoMode(QLineEdit::Password);
    passwordInput_->setPlaceholderText(tr("至少 8 位"));
    passwordInput_->setMinimumWidth(0);
    passRow->addWidget(passwordInput_, 1);
    passwordEyeBtn_ = new QPushButton;
    passwordEyeBtn_->setObjectName(QStringLiteral("accountPasswordEye"));
    passwordEyeBtn_->setCheckable(true);
    passwordEyeBtn_->setAccessibleName(tr("显示密码"));
    passwordEyeBtn_->setToolTip(tr("显示密码"));
    passwordEyeBtn_->setFixedSize(32, 32);
    passRow->addWidget(passwordEyeBtn_);
    authCol->addLayout(passRow);

    loginUtilRow_ = new QWidget;
    auto *utilLayout = new QHBoxLayout(loginUtilRow_);
    utilLayout->setContentsMargins(0, 0, 0, 0);
    utilLayout->setSpacing(8);
    keepSignedInCheck_ = new QCheckBox(tr("保持登录"));
    keepSignedInCheck_->setObjectName(QStringLiteral("accountKeepSignedIn"));
    utilLayout->addWidget(keepSignedInCheck_);
    utilLayout->addStretch(1);
    forgotLinkBtn_ = new QPushButton(tr("忘记密码？"));
    forgotLinkBtn_->setObjectName(QStringLiteral("accountForgotLink"));
    forgotLinkBtn_->setProperty("role", "link");
    utilLayout->addWidget(forgotLinkBtn_);
    authCol->addWidget(loginUtilRow_);

    keystoreNoticeLabel_ = new QLabel(tr("当前系统钥匙串不可用，本次登录仅在程序运行期间有效"));
    keystoreNoticeLabel_->setObjectName(QStringLiteral("accountKeystoreNotice"));
    keystoreNoticeLabel_->setProperty("role", "muted");
    keystoreNoticeLabel_->setWordWrap(true);
    keystoreNoticeLabel_->hide();
    authCol->addWidget(keystoreNoticeLabel_);

    agreeRow_ = new QWidget;
    agreeRow_->setObjectName(QStringLiteral("accountAgreeRow"));
    auto *agreeWrap = new QHBoxLayout(agreeRow_);
    agreeWrap->setContentsMargins(0, 0, 0, 0);
    agreeWrap->setSpacing(4);
    agreeTermsCheck_ = new QCheckBox;
    agreeTermsCheck_->setObjectName(QStringLiteral("accountAgreeTerms"));
    agreeTermsCheck_->setAccessibleName(tr("同意用户协议和隐私政策"));
    agreeWrap->addWidget(agreeTermsCheck_, 0, Qt::AlignTop);

    auto *agreeFlowWidget = new QWidget;
    auto *agreeFlow = new FlowLayout(2);
    agreeFlow->setContentsMargins(0, 0, 0, 0);
    agreeFlowWidget->setLayout(agreeFlow);
    auto *agreePrefix = new QLabel(tr("我已阅读并同意"));
    agreePrefix->setProperty("role", "muted");
    termsLinkBtn_ = new QPushButton(tr("用户协议"));
    termsLinkBtn_->setObjectName(QStringLiteral("accountTermsLink"));
    termsLinkBtn_->setProperty("role", "link");
    auto *agreeAnd = new QLabel(tr("和"));
    agreeAnd->setProperty("role", "muted");
    privacyLinkBtn_ = new QPushButton(tr("隐私政策"));
    privacyLinkBtn_->setObjectName(QStringLiteral("accountPrivacyLink"));
    privacyLinkBtn_->setProperty("role", "link");
    agreeFlow->addWidget(agreePrefix);
    agreeFlow->addWidget(termsLinkBtn_);
    agreeFlow->addWidget(agreeAnd);
    agreeFlow->addWidget(privacyLinkBtn_);
    agreeWrap->addWidget(agreeFlowWidget, 1);
    agreeRow_->hide();
    authCol->addWidget(agreeRow_);

    agreeHintLabel_ = new QLabel(tr("请先勾选用户协议和隐私政策"));
    agreeHintLabel_->setObjectName(QStringLiteral("accountAgreeHint"));
    agreeHintLabel_->setProperty("role", "muted");
    agreeHintLabel_->setWordWrap(true);
    agreeHintLabel_->hide();
    authCol->addWidget(agreeHintLabel_);

    authErrorBanner_ = makeErrorBanner(
        authErrorLabel_, authErrorSettingsBtn_, QStringLiteral("accountAuthErrorBanner"),
        QStringLiteral("accountAuthErrorLabel"), QStringLiteral("accountErrorSettingsBtn"), tr("去设置"));
    authCol->addWidget(authErrorBanner_);

    submitBtn_ = new QPushButton(tr("登录"));
    submitBtn_->setObjectName(QStringLiteral("accountSubmit"));
    submitBtn_->setProperty("role", "primary");
    submitBtn_->setMinimumHeight(40);
    authCol->addWidget(submitBtn_);

    serverSettingsBtn_ = new QPushButton(tr("账号服务器设置"));
    serverSettingsBtn_->setObjectName(QStringLiteral("accountServerSettingsBtn"));
    serverSettingsBtn_->setProperty("role", "link");
    authCol->addWidget(serverSettingsBtn_, 0, Qt::AlignHCenter);

    authSubStack_->addWidget(authMainPage);

    // ---- Sub-page 1: Forgot password 3-step wizard ----
    forgotPage_ = new QWidget;
    forgotPage_->setObjectName(QStringLiteral("accountForgotPage"));
    auto *forgotCol = new QVBoxLayout(forgotPage_);
    forgotCol->setContentsMargins(0, 0, 0, 0);
    forgotCol->setSpacing(12);

    auto *forgotHeader = new QHBoxLayout;
    forgotHeader->setContentsMargins(0, 0, 0, 0);
    forgotHeader->setSpacing(8);
    auto *forgotTitle = new QLabel(tr("找回密码"));
    forgotTitle->setProperty("role", "cardTitle");
    forgotHeader->addWidget(forgotTitle);
    forgotHeader->addStretch(1);
    forgotBackBtn_ = new QPushButton(tr("返回登录"));
    forgotBackBtn_->setObjectName(QStringLiteral("accountForgotBack"));
    forgotBackBtn_->setProperty("role", "link");
    forgotHeader->addWidget(forgotBackBtn_);
    forgotCol->addLayout(forgotHeader);

    auto *stepsRow = new QHBoxLayout;
    stepsRow->setContentsMargins(0, 0, 0, 0);
    stepsRow->setSpacing(6);
    for (int i = 0; i < 3; ++i) {
        auto *bar = new QFrame;
        bar->setObjectName(QStringLiteral("accountForgotStepBar%1").arg(i));
        bar->setFixedHeight(4);
        forgotStepBars_[i] = bar;
        stepsRow->addWidget(bar, 1);
    }
    forgotCol->addLayout(stepsRow);

    forgotStepStack_ = new QStackedWidget;
    forgotStepStack_->setObjectName(QStringLiteral("accountForgotStepStack"));
    forgotCol->addWidget(forgotStepStack_);

    // Step 1: Enter email and request reset code
    auto *fStep1 = new QWidget;
    auto *fStep1Col = new QVBoxLayout(fStep1);
    fStep1Col->setContentsMargins(0, 0, 0, 0);
    fStep1Col->setSpacing(10);
    auto *fEmailLbl = new QLabel(tr("注册邮箱"));
    fEmailLbl->setProperty("role", "fieldLabel");
    fStep1Col->addWidget(fEmailLbl);
    forgotEmailInput_ = new QLineEdit;
    forgotEmailInput_->setObjectName(QStringLiteral("accountForgotEmail"));
    forgotEmailInput_->setPlaceholderText(QStringLiteral("you@example.com"));
    forgotEmailInput_->setMinimumWidth(0);
    fStep1Col->addWidget(forgotEmailInput_);
    forgotSendCodeBtn_ = new QPushButton(tr("获取验证码"));
    forgotSendCodeBtn_->setObjectName(QStringLiteral("accountForgotSendCode"));
    forgotSendCodeBtn_->setProperty("role", "primary");
    forgotSendCodeBtn_->setMinimumHeight(38);
    fStep1Col->addWidget(forgotSendCodeBtn_);
    forgotStepStack_->addWidget(fStep1);

    // Step 2: 6-digit code verification
    auto *fStep2 = new QWidget;
    auto *fStep2Col = new QVBoxLayout(fStep2);
    fStep2Col->setContentsMargins(0, 0, 0, 0);
    fStep2Col->setSpacing(10);
    forgotTargetHint_ = new QLabel;
    forgotTargetHint_->setObjectName(QStringLiteral("accountForgotTargetHint"));
    forgotTargetHint_->setProperty("role", "muted");
    forgotTargetHint_->setWordWrap(true);
    fStep2Col->addWidget(forgotTargetHint_);
    forgotOtp_ = new OtpSixInput(tr("找回验证码"), fStep2);
    forgotOtp_->setObjectName(QStringLiteral("accountForgotOtp"));
    fStep2Col->addWidget(forgotOtp_);
    auto *fResendRow = new QHBoxLayout;
    fResendRow->setContentsMargins(0, 0, 0, 0);
    fResendRow->addStretch(1);
    forgotResendBtn_ = new QPushButton(tr("重新发送"));
    forgotResendBtn_->setObjectName(QStringLiteral("accountForgotResend"));
    forgotResendBtn_->setProperty("role", "link");
    fResendRow->addWidget(forgotResendBtn_);
    fStep2Col->addLayout(fResendRow);
    forgotVerifyBtn_ = new QPushButton(tr("下一步"));
    forgotVerifyBtn_->setObjectName(QStringLiteral("accountForgotVerify"));
    forgotVerifyBtn_->setProperty("role", "primary");
    forgotVerifyBtn_->setMinimumHeight(38);
    fStep2Col->addWidget(forgotVerifyBtn_);
    forgotStepStack_->addWidget(fStep2);

    // Step 3: Set new password + DS-UI53-01 E2EE reset banner
    auto *fStep3 = new QWidget;
    auto *fStep3Col = new QVBoxLayout(fStep3);
    fStep3Col->setContentsMargins(0, 0, 0, 0);
    fStep3Col->setSpacing(10);

    forgotResetBanner_ = new QFrame;
    forgotResetBanner_->setObjectName(QStringLiteral("accountResetWarnBanner"));
    forgotResetBanner_->setProperty("tone", "warn");
    auto *resetWarnLayout = new QVBoxLayout(forgotResetBanner_);
    resetWarnLayout->setContentsMargins(12, 10, 12, 10);
    forgotResetBannerText_ = new QLabel(
        tr("旧密码加密的云端设备列表和设置将被清空，之后由重新登录的电脑重新加密上传；各电脑本机数据和「密码与密钥」不受影响。"));
    forgotResetBannerText_->setObjectName(QStringLiteral("accountResetWarnBannerText"));
    forgotResetBannerText_->setProperty("tone", "warn");
    forgotResetBannerText_->setWordWrap(true);
    resetWarnLayout->addWidget(forgotResetBannerText_);
    fStep3Col->addWidget(forgotResetBanner_);

    auto *fNewLbl = new QLabel(tr("新密码"));
    fNewLbl->setProperty("role", "fieldLabel");
    fStep3Col->addWidget(fNewLbl);
    forgotNewPassInput_ = new QLineEdit;
    forgotNewPassInput_->setObjectName(QStringLiteral("accountForgotNewPassword"));
    forgotNewPassInput_->setEchoMode(QLineEdit::Password);
    forgotNewPassInput_->setPlaceholderText(tr("至少 8 位"));
    forgotNewPassInput_->setMinimumWidth(0);
    fStep3Col->addWidget(forgotNewPassInput_);

    auto *fConfirmLbl = new QLabel(tr("确认新密码"));
    fConfirmLbl->setProperty("role", "fieldLabel");
    fStep3Col->addWidget(fConfirmLbl);
    forgotConfirmPassInput_ = new QLineEdit;
    forgotConfirmPassInput_->setObjectName(QStringLiteral("accountForgotConfirmPassword"));
    forgotConfirmPassInput_->setEchoMode(QLineEdit::Password);
    forgotConfirmPassInput_->setPlaceholderText(tr("再次输入新密码"));
    forgotConfirmPassInput_->setMinimumWidth(0);
    fStep3Col->addWidget(forgotConfirmPassInput_);

    auto *fNoteLbl = new QLabel(tr("改好后，其他设备要重新登录"));
    fNoteLbl->setProperty("role", "muted");
    fNoteLbl->setWordWrap(true);
    fStep3Col->addWidget(fNoteLbl);

    forgotCommitBtn_ = new QPushButton(tr("重置密码并登录"));
    forgotCommitBtn_->setObjectName(QStringLiteral("accountForgotCommit"));
    forgotCommitBtn_->setProperty("role", "primary");
    forgotCommitBtn_->setMinimumHeight(38);
    fStep3Col->addWidget(forgotCommitBtn_);
    forgotStepStack_->addWidget(fStep3);

    forgotErrorBanner_ = makeErrorBanner(
        forgotErrorLabel_, forgotErrorSettingsBtn_, QStringLiteral("accountForgotErrorBanner"),
        QStringLiteral("accountForgotErrorLabel"), QStringLiteral("accountForgotSettingsBtn"), tr("去设置"));
    forgotCol->addWidget(forgotErrorBanner_);

    authSubStack_->addWidget(forgotPage_);
    loggedOutWrapLayout->addWidget(authCard_, 0, Qt::AlignHCenter);
    loggedOutWrapLayout->addStretch(1);
    rootStack_->addWidget(loggedOutWrap);

    // ==================== 1. Logged-in dual-column page ====================
    loggedInPage_ = new QWidget;
    loggedInPage_->setObjectName(QStringLiteral("accountLoggedInPage"));
    auto *loggedInOuter = new QVBoxLayout(loggedInPage_);
    loggedInOuter->setContentsMargins(0, 0, 0, 0);
    loggedInOuter->setSpacing(14);

    columnsLayout_ = new QBoxLayout(QBoxLayout::LeftToRight);
    columnsLayout_->setContentsMargins(0, 0, 0, 0);
    columnsLayout_->setSpacing(18);
    loggedInOuter->addLayout(columnsLayout_);
    loggedInOuter->addStretch(1);

    // Left profile card
    profileCard_ = new GlassPanel(GlassRole::Action, 20);
    profileCard_->setObjectName(QStringLiteral("accountProfileCard"));
    profileCard_->setMaximumWidth(260);
    profileInnerLayout_ = new QBoxLayout(QBoxLayout::TopToBottom, profileCard_);
    profileInnerLayout_->setContentsMargins(18, 18, 18, 18);
    profileInnerLayout_->setSpacing(12);

    auto *identityRow = new QHBoxLayout;
    identityRow->setContentsMargins(0, 0, 0, 0);
    identityRow->setSpacing(12);
    avatarBadge_ = new QLabel;
    avatarBadge_->setObjectName(QStringLiteral("accountAvatarBadge"));
    avatarBadge_->setAlignment(Qt::AlignCenter);
    avatarBadge_->setFixedSize(44, 44);
    identityRow->addWidget(avatarBadge_, 0, Qt::AlignVCenter);

    auto *nameCol = new QVBoxLayout;
    nameCol->setContentsMargins(0, 0, 0, 0);
    nameCol->setSpacing(2);
    displayNameLabel_ = new QLabel;
    displayNameLabel_->setObjectName(QStringLiteral("accountDisplayName"));
    displayNameLabel_->setProperty("role", "cardTitle");
    displayNameLabel_->setWordWrap(true);
    nameCol->addWidget(displayNameLabel_);
    emailLabel_ = new QLabel;
    emailLabel_->setObjectName(QStringLiteral("accountEmailLabel"));
    emailLabel_->setProperty("role", "muted");
    emailLabel_->setWordWrap(true);
    nameCol->addWidget(emailLabel_);
    identityRow->addLayout(nameCol, 1);
    profileInnerLayout_->addLayout(identityRow);

    serverSummaryLabel_ = new QLabel;
    serverSummaryLabel_->setObjectName(QStringLiteral("accountServerSummary"));
    serverSummaryLabel_->setProperty("role", "muted");
    serverSummaryLabel_->setWordWrap(true);
    profileInnerLayout_->addWidget(serverSummaryLabel_);

    auto *profileBtnBox = new QVBoxLayout;
    profileBtnBox->setContentsMargins(0, 0, 0, 0);
    profileBtnBox->setSpacing(8);
    changePasswordBtn_ = new QPushButton(tr("更改密码"));
    changePasswordBtn_->setObjectName(QStringLiteral("accountChangePasswordBtn"));
    profileBtnBox->addWidget(changePasswordBtn_);

    logoutBtn_ = new QPushButton(tr("退出登录"));
    logoutBtn_->setObjectName(QStringLiteral("accountLogoutBtn"));
    logoutBtn_->setProperty("role", "danger");
    profileBtnBox->addWidget(logoutBtn_);

    loggedInServerSettingsBtn_ = new QPushButton(tr("账号服务器设置"));
    loggedInServerSettingsBtn_->setObjectName(QStringLiteral("accountLoggedInServerSettingsBtn"));
    loggedInServerSettingsBtn_->setProperty("role", "link");
    profileBtnBox->addWidget(loggedInServerSettingsBtn_, 0, Qt::AlignLeft);
    profileInnerLayout_->addLayout(profileBtnBox);
    profileInnerLayout_->addStretch(1);

    columnsLayout_->addWidget(profileCard_, 0, Qt::AlignTop);

    // Right column (Config Sync + Signed-in devices)
    auto *rightCol = new QVBoxLayout;
    rightCol->setContentsMargins(0, 0, 0, 0);
    rightCol->setSpacing(14);
    columnsLayout_->addLayout(rightCol, 1);

    syncCard_ = new GlassPanel(GlassRole::Action, 20);
    syncCard_->setObjectName(QStringLiteral("accountSyncCard"));
    auto *syncLayout = new QVBoxLayout(syncCard_);
    syncLayout->setContentsMargins(18, 16, 18, 18);
    syncLayout->setSpacing(10);

    auto *syncHead = new QHBoxLayout;
    syncHead->setContentsMargins(0, 0, 0, 0);
    syncHead->setSpacing(8);
    auto *syncTitle = new QLabel(tr("配置同步"));
    syncTitle->setProperty("role", "cardTitle");
    syncHead->addWidget(syncTitle);
    syncHead->addStretch(1);
    syncNowBtn_ = new QPushButton(tr("立即同步"));
    syncNowBtn_->setObjectName(QStringLiteral("accountSyncNowBtn"));
    syncHead->addWidget(syncNowBtn_);
    syncLayout->addLayout(syncHead);

    syncStatusLabel_ = new QLabel(tr("上次同步"));
    syncStatusLabel_->setObjectName(QStringLiteral("accountSyncStatusLabel"));
    syncStatusLabel_->setProperty("role", "muted");
    syncStatusLabel_->setWordWrap(true);
    syncLayout->addWidget(syncStatusLabel_);

    syncErrorLabel_ = new QLabel;
    syncErrorLabel_->setObjectName(QStringLiteral("accountSyncErrorLabel"));
    syncErrorLabel_->setProperty("role", "fieldError");
    syncErrorLabel_->setWordWrap(true);
    syncErrorLabel_->hide();
    syncLayout->addWidget(syncErrorLabel_);

    syncWarningBanner_ = new QFrame;
    syncWarningBanner_->setObjectName(QStringLiteral("accountSyncWarningBanner"));
    syncWarningBanner_->setProperty("tone", "warn");
    syncWarningBanner_->hide();
    {
        auto *warnRow = new QHBoxLayout(syncWarningBanner_);
        warnRow->setContentsMargins(12, 8, 12, 8);
        warnRow->setSpacing(8);
        syncWarningLabel_ = new QLabel;
        syncWarningLabel_->setObjectName(QStringLiteral("accountSyncWarningLabel"));
        syncWarningLabel_->setProperty("tone", "warn");
        syncWarningLabel_->setWordWrap(true);
        warnRow->addWidget(syncWarningLabel_, 1);
    }
    syncLayout->addWidget(syncWarningBanner_);

    removedSecretsHintBanner_ = new QFrame;
    removedSecretsHintBanner_->setObjectName(QStringLiteral("accountRemovedSecretsHintBanner"));
    removedSecretsHintBanner_->setProperty("tone", "warn");
    removedSecretsHintBanner_->hide();
    {
        auto *hintRow = new QHBoxLayout(removedSecretsHintBanner_);
        hintRow->setContentsMargins(12, 8, 12, 8);
        hintRow->setSpacing(8);
        removedSecretsHintLabel_ = new QLabel;
        removedSecretsHintLabel_->setObjectName(QStringLiteral("accountRemovedSecretsHintText"));
        removedSecretsHintLabel_->setProperty("tone", "warn");
        removedSecretsHintLabel_->setWordWrap(true);
        hintRow->addWidget(removedSecretsHintLabel_, 1);
        removedSecretsHintBtn_ = new QPushButton(tr("更换同步口令…"));
        removedSecretsHintBtn_->setObjectName(QStringLiteral("accountRemovedSecretsHintBtn"));
        removedSecretsHintBtn_->setProperty("role", "link");
        hintRow->addWidget(removedSecretsHintBtn_, 0, Qt::AlignVCenter);
        removedSecretsDismissBtn_ = new QPushButton(QStringLiteral("×"));
        removedSecretsDismissBtn_->setObjectName(QStringLiteral("accountRemovedSecretsDismissBtn"));
        removedSecretsDismissBtn_->setFixedSize(24, 24);
        removedSecretsDismissBtn_->setAccessibleName(tr("关闭提示"));
        hintRow->addWidget(removedSecretsDismissBtn_, 0, Qt::AlignVCenter);
        connect(removedSecretsHintBtn_, &QPushButton::clicked, this, [this] {
            removedSecretsHintBanner_->hide();
            emit changeSecretsPassphraseRequested();
        });
        connect(removedSecretsDismissBtn_, &QPushButton::clicked, this, &AccountPage::clearDeviceRemovedPassphraseHint);
    }
    syncLayout->addWidget(removedSecretsHintBanner_);

    syncConflictBanner_ = new QFrame;
    syncConflictBanner_->setObjectName(QStringLiteral("accountSyncConflictBanner"));
    syncConflictBanner_->setProperty("tone", "warn");
    syncConflictBanner_->hide();
    auto *conflictRow = new QHBoxLayout(syncConflictBanner_);
    conflictRow->setContentsMargins(12, 8, 12, 8);
    conflictRow->setSpacing(8);
    syncConflictLabel_ = new QLabel;
    syncConflictLabel_->setObjectName(QStringLiteral("accountSyncConflictLabel"));
    syncConflictLabel_->setProperty("tone", "warn");
    syncConflictLabel_->setWordWrap(true);
    conflictRow->addWidget(syncConflictLabel_, 1);
    syncConflictResolveBtn_ = new QPushButton(tr("处理…"));
    syncConflictResolveBtn_->setObjectName(QStringLiteral("accountSyncConflictResolveBtn"));
    syncConflictResolveBtn_->setProperty("role", "link");
    conflictRow->addWidget(syncConflictResolveBtn_, 0, Qt::AlignVCenter);
    syncLayout->addWidget(syncConflictBanner_);

    syncAutoToggle_ = new ToggleSwitch(tr("自动同步"), syncCard_);
    syncAutoToggle_->setObjectName(QStringLiteral("accountSyncAuto"));
    syncAutoToggle_->setChecked(true);
    syncLayout->addWidget(syncAutoToggle_);

    e2eeNoteFrame_ = new QFrame;
    e2eeNoteFrame_->setObjectName(QStringLiteral("accountE2eeNote"));
    auto *e2eeRow = new QHBoxLayout(e2eeNoteFrame_);
    e2eeRow->setContentsMargins(12, 8, 12, 8);
    e2eeRow->setSpacing(8);
    e2eeLockIcon_ = new IconView(16);
    e2eeRow->addWidget(e2eeLockIcon_, 0, Qt::AlignTop);
    e2eeNoteLabel_ = new QLabel(tr("端到端加密后上传，服务器无法读取"));
    e2eeNoteLabel_->setObjectName(QStringLiteral("accountE2eeNoteText"));
    e2eeNoteLabel_->setWordWrap(true);
    e2eeRow->addWidget(e2eeNoteLabel_, 1);
    syncLayout->addWidget(e2eeNoteFrame_);

    auto *whatLabel = new QLabel(tr("同步内容"));
    whatLabel->setProperty("role", "subGroup");
    syncLayout->addWidget(whatLabel);

    syncDevicesToggle_ = new ToggleSwitch(tr("设备列表与收藏"), syncCard_);
    syncDevicesToggle_->setObjectName(QStringLiteral("accountSyncDevices"));
    syncDevicesToggle_->setChecked(true);
    syncLayout->addWidget(syncDevicesToggle_);

    syncBasicToggle_ = new ToggleSwitch(tr("基础设置"), syncCard_);
    syncBasicToggle_->setObjectName(QStringLiteral("accountSyncBasic"));
    syncBasicToggle_->setChecked(true);
    syncLayout->addWidget(syncBasicToggle_);

    syncAdvancedToggle_ = new ToggleSwitch(tr("高级设置（服务器、代理、传输）"), syncCard_);
    syncAdvancedToggle_->setObjectName(QStringLiteral("accountSyncAdvanced"));
    syncAdvancedToggle_->setChecked(true);
    syncLayout->addWidget(syncAdvancedToggle_);

    syncSecretsToggle_ = new ToggleSwitch(tr("密码与密钥"), syncCard_);
    syncSecretsToggle_->setObjectName(QStringLiteral("accountSyncSecrets"));
    syncSecretsToggle_->setChecked(false);
    syncLayout->addWidget(syncSecretsToggle_);

    for (ToggleSwitch *sw :
         {syncAutoToggle_, syncDevicesToggle_, syncBasicToggle_, syncAdvancedToggle_, syncSecretsToggle_}) {
        sw->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        sw->setMinimumWidth(0);
    }

    syncExtensionLayout_ = new QVBoxLayout;
    syncExtensionLayout_->setContentsMargins(0, 0, 0, 0);
    syncExtensionLayout_->setSpacing(8);
    syncLayout->addLayout(syncExtensionLayout_);

    rightCol->addWidget(syncCard_);

    // Signed-in devices card
    devicesCard_ = new GlassPanel(GlassRole::Action, 20);
    devicesCard_->setObjectName(QStringLiteral("accountDevicesCard"));
    auto *devLayout = new QVBoxLayout(devicesCard_);
    devLayout->setContentsMargins(18, 16, 18, 18);
    devLayout->setSpacing(10);

    auto *devHead = new QHBoxLayout;
    devHead->setContentsMargins(0, 0, 0, 0);
    devHead->setSpacing(8);
    auto *devTitle = new QLabel(tr("已登录的设备"));
    devTitle->setProperty("role", "cardTitle");
    devHead->addWidget(devTitle);
    devicesCountLabel_ = new QLabel;
    devicesCountLabel_->setObjectName(QStringLiteral("accountDevicesCount"));
    devicesCountLabel_->setProperty("role", "muted");
    devHead->addWidget(devicesCountLabel_);
    devHead->addStretch(1);
    refreshDevicesBtn_ = new QPushButton(tr("刷新"));
    refreshDevicesBtn_->setObjectName(QStringLiteral("accountRefreshDevicesBtn"));
    devHead->addWidget(refreshDevicesBtn_);
    devLayout->addLayout(devHead);

    devicesSubtitleLabel_ =
        new QLabel(tr("这里列的是已登录你账号的设备，和「设备列表」里的远程受控设备不是一回事"));
    devicesSubtitleLabel_->setObjectName(QStringLiteral("accountDevicesSubtitle"));
    devicesSubtitleLabel_->setProperty("role", "muted");
    devicesSubtitleLabel_->setWordWrap(true);
    devLayout->addWidget(devicesSubtitleLabel_);

    devicesErrorLabel_ = new QLabel;
    devicesErrorLabel_->setObjectName(QStringLiteral("accountDevicesError"));
    devicesErrorLabel_->setProperty("role", "fieldError");
    devicesErrorLabel_->setWordWrap(true);
    devicesErrorLabel_->hide();
    devLayout->addWidget(devicesErrorLabel_);

    devicesListHost_ = new QWidget;
    devicesListLayout_ = new QVBoxLayout(devicesListHost_);
    devicesListLayout_->setContentsMargins(0, 0, 0, 0);
    devicesListLayout_->setSpacing(8);
    devLayout->addWidget(devicesListHost_);

    rightCol->addWidget(devicesCard_);
    rootStack_->addWidget(loggedInPage_);

    // ==================== Timers & Connections ====================
    authCooldownTimer_ = new QTimer(this);
    authCooldownTimer_->setInterval(1000);
    connect(authCooldownTimer_, &QTimer::timeout, this, [this] {
        if (authCooldownSec_ > 0) --authCooldownSec_;
        if (authCooldownSec_ <= 0) authCooldownTimer_->stop();
        updateCodeCooldownText();
        updateAuthFormState();
    });

    forgotCooldownTimer_ = new QTimer(this);
    forgotCooldownTimer_->setInterval(1000);
    connect(forgotCooldownTimer_, &QTimer::timeout, this, [this] {
        if (forgotCooldownSec_ > 0) --forgotCooldownSec_;
        if (forgotCooldownSec_ <= 0) forgotCooldownTimer_->stop();
        updateForgotCooldownText();
    });

    connect(authModeGroup_, &QButtonGroup::idClicked, this, [this](int id) { setAuthMode(id == 1); });
    connect(emailInput_, &QLineEdit::textChanged, this, [this] {
        clearAuthError();
        updateAuthFormState();
    });
    connect(passwordInput_, &QLineEdit::textChanged, this, [this] {
        clearAuthError();
        updateAuthFormState();
    });
    connect(registerOtp_, &OtpSixInput::edited, this, [this] {
        clearAuthError();
        updateAuthFormState();
    });
    connect(agreeTermsCheck_, &QCheckBox::toggled, this, [this] { updateAuthFormState(); });
    connect(passwordEyeBtn_, &QPushButton::toggled, this, [this](bool shown) {
        passwordInput_->setEchoMode(shown ? QLineEdit::Normal : QLineEdit::Password);
        passwordEyeBtn_->setIcon(lineIcon(shown ? QStringLiteral("eye-off") : QStringLiteral("eye"), mutedColor_));
    });

    connect(sendCodeBtn_, &QPushButton::clicked, this, &AccountPage::requestAuthCode);
    connect(submitBtn_, &QPushButton::clicked, this, &AccountPage::submitAuthForm);
    connect(passwordInput_, &QLineEdit::returnPressed, this, [this] {
        if (submitBtn_->isEnabled()) submitAuthForm();
    });
    connect(termsLinkBtn_, &QPushButton::clicked, this, [this] { openLegalLink(false); });
    connect(privacyLinkBtn_, &QPushButton::clicked, this, [this] { openLegalLink(true); });
    connect(forgotLinkBtn_, &QPushButton::clicked, this, [this] {
        clearAuthError();
        clearForgotError();
        forgotEmailInput_->setText(emailInput_->text().trimmed());
        forgotOtp_->clear();
        forgotNewPassInput_->clear();
        forgotConfirmPassInput_->clear();
        forgotResetTicket_.clear();
        showForgotStep(0);
        authSubStack_->setCurrentIndex(1);
    });
    connect(forgotBackBtn_, &QPushButton::clicked, this, [this] {
        clearForgotError();
        authSubStack_->setCurrentIndex(0);
    });
    connect(forgotSendCodeBtn_, &QPushButton::clicked, this, &AccountPage::requestForgotCode);
    connect(forgotResendBtn_, &QPushButton::clicked, this, &AccountPage::requestForgotCode);
    connect(forgotVerifyBtn_, &QPushButton::clicked, this, &AccountPage::verifyForgotCode);
    connect(forgotCommitBtn_, &QPushButton::clicked, this, &AccountPage::commitForgotReset);

    connect(serverSettingsBtn_, &QPushButton::clicked, this, &AccountPage::openAccountServerSettingsRequested);
    connect(authErrorSettingsBtn_, &QPushButton::clicked, this, &AccountPage::openAccountServerSettingsRequested);
    connect(forgotErrorSettingsBtn_, &QPushButton::clicked, this, &AccountPage::openAccountServerSettingsRequested);
    connect(loggedInServerSettingsBtn_, &QPushButton::clicked, this, &AccountPage::openAccountServerSettingsRequested);

    connect(changePasswordBtn_, &QPushButton::clicked, this, &AccountPage::changePasswordRequested);
    connect(logoutBtn_, &QPushButton::clicked, this, &AccountPage::logoutRequested);
    connect(refreshDevicesBtn_, &QPushButton::clicked, this, &AccountPage::refreshSignedInDevices);
    connect(syncConflictResolveBtn_, &QPushButton::clicked, this, &AccountPage::resolveSyncConflictsRequested);
    connect(syncNowBtn_, &QPushButton::clicked, this, [this] {
        syncErrorLabel_->hide();
        if (syncCoordinator_) {
            syncCoordinator_->onSyncNowRequested();
        } else {
            setLastSyncText(tr("刚刚"));
        }
    });

    const auto bindToggle = [this](ToggleSwitch *sw, const QString &category) {
        connect(sw, &QCheckBox::toggled, this, [this, category](bool on) {
            emit syncOptionChanged(category, on);
            if (syncCoordinator_) {
                syncCoordinator_->onSyncToggleChanged(category, on);
            }
        });
    };
    bindToggle(syncAutoToggle_, QStringLiteral("auto"));
    bindToggle(syncDevicesToggle_, QStringLiteral("devices"));
    bindToggle(syncBasicToggle_, QStringLiteral("basic"));
    bindToggle(syncAdvancedToggle_, QStringLiteral("advanced"));
    connect(syncSecretsToggle_, &QCheckBox::toggled, this, [this](bool on) {
        if (on && syncCoordinator_) {
            syncCoordinator_->onSyncToggleChanged(QStringLiteral("secrets"), true);
            return;
        }
        emit syncOptionChanged(QStringLiteral("secrets"), on);
        if (syncCoordinator_) {
            syncCoordinator_->onSyncToggleChanged(QStringLiteral("secrets"), on);
        }
    });

    updateCodeCooldownText();
    updateForgotCooldownText();
}

void AccountPage::setOptions(const DesktopOptions &options) {
    if (options_.accountServer.trimmed() != options.accountServer.trimmed()) {
        metaFetched_ = false;
        cachedMeta_ = {};
        cachedMetaBaseUrl_.clear();
    }
    options_ = options;
    {
        const QSignalBlocker b0(syncAutoToggle_);
        const QSignalBlocker b1(syncDevicesToggle_);
        const QSignalBlocker b2(syncBasicToggle_);
        const QSignalBlocker b3(syncAdvancedToggle_);
        const QSignalBlocker b4(syncSecretsToggle_);
        syncAutoToggle_->setChecked(options_.accountAutoSync);
        syncDevicesToggle_->setChecked(options_.syncDevices);
        syncBasicToggle_->setChecked(options_.syncBasic);
        syncAdvancedToggle_->setChecked(options_.syncAdvanced);
        syncSecretsToggle_->setChecked(options_.syncSecrets);
    }
    const QString shownUrl =
        options_.accountServer.trimmed().isEmpty() ? tr("默认") : options_.accountServer.trimmed();
    serverSummaryLabel_->setText(tr("服务器：%1").arg(shownUrl));
    refreshKeystoreAvailability();
}

void AccountPage::setSyncCoordinator(ISyncCoordinator *coordinator) { syncCoordinator_ = coordinator; }

void AccountPage::notifyLogoutCleanup(bool clearSyncedSecrets) {
    if (syncCoordinator_) {
        syncCoordinator_->onLogoutCleanup(clearSyncedSecrets);
    }
}

void AccountPage::setCurrentDeviceCode(const QString &code) {
    currentDeviceCode_ = code.trimmed();
}

void AccountPage::setNarrowMode(bool narrow) {
    if (narrowMode_ == narrow) return;
    narrowMode_ = narrow;
    columnsLayout_->setDirection(narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    if (narrow) {
        profileCard_->setMinimumWidth(0);
        profileCard_->setMaximumWidth(QWIDGETSIZE_MAX);
        columnsLayout_->setAlignment(profileCard_, Qt::Alignment());
    } else {
        profileCard_->setMaximumWidth(260);
        columnsLayout_->setAlignment(profileCard_, Qt::AlignTop);
    }
    profileCard_->updateGeometry();
}

void AccountPage::applyTheme(const QColor &text, const QColor &muted, const QColor &accentText,
                             const QColor &dangerText, const QColor &warnText, const QColor &goodText,
                             const QColor &line) {
    textColor_ = text;
    mutedColor_ = muted;
    accentTextColor_ = accentText;
    dangerTextColor_ = dangerText;
    warnTextColor_ = warnText;
    goodTextColor_ = goodText;
    lineColor_ = line;

    passwordEyeBtn_->setIcon(lineIcon(passwordEyeBtn_->isChecked() ? QStringLiteral("eye-off") : QStringLiteral("eye"),
                                      mutedColor_));
    e2eeLockIcon_->setIcon(lineIcon(QStringLiteral("lock"), accentTextColor_));
    showForgotStep(forgotStep_);
}

void AccountPage::refreshKeystoreAvailability() {
    const bool persistent = store_.isPersistentAvailable();
    keepSignedInCheck_->setEnabled(persistent && !authBusy_);
    if (!persistent) {
        keepSignedInCheck_->setChecked(false);
        const QString tip = tr("当前系统钥匙串不可用，本次登录仅在程序运行期间有效");
        keepSignedInCheck_->setToolTip(tip);
        keepSignedInCheck_->setAccessibleDescription(tip);
        keystoreNoticeLabel_->show();
    } else {
        keepSignedInCheck_->setToolTip({});
        keepSignedInCheck_->setAccessibleDescription({});
        keystoreNoticeLabel_->hide();
    }
}

void AccountPage::setSignedInSession(const AccountSessionData &session, bool fetchDevicesNow) {
    session_ = session;
    const QString display = displayNameFromEmail(session.email);
    const QString initial = display.trimmed().left(1).toUpper();
    avatarBadge_->setText(initial.isEmpty() ? QStringLiteral("A") : initial);
    displayNameLabel_->setText(display);
    emailLabel_->setText(session.email);
    rootStack_->setCurrentIndex(1);
    authSubStack_->setCurrentIndex(0);
    clearAuthError();
    clearForgotError();
    devicesErrorLabel_->hide();
    if (fetchDevicesNow) {
        refreshSignedInDevices();
    }
}

void AccountPage::clearSignedInSession() {
    if (session_.has_value()) {
        session_->wipe();
        session_.reset();
    }
    devices_.clear();
    rebuildDevicesList({});
    passwordInput_->clear();
    registerOtp_->clear();
    forgotOtp_->clear();
    forgotNewPassInput_->clear();
    forgotConfirmPassInput_->clear();
    forgotResetTicket_.clear();
    syncErrorLabel_->hide();
    if (syncWarningBanner_) syncWarningBanner_->hide();
    if (removedSecretsHintBanner_) removedSecretsHintBanner_->hide();
    lastRemovedDeviceName_.clear();
    devicesErrorLabel_->hide();
    setPendingSyncConflicts(0);
    authSubStack_->setCurrentIndex(0);
    rootStack_->setCurrentIndex(0);
    refreshKeystoreAvailability();
    updateAuthFormState();
}

void AccountPage::setLastSyncText(const QString &text) {
    syncErrorLabel_->hide();
    if (syncWarningBanner_) syncWarningBanner_->hide();
    syncStatusLabel_->setText(text.isEmpty() ? tr("上次同步") : tr("上次同步：%1").arg(text));
}

void AccountPage::setSyncBusy(bool busy) {
    syncNowBtn_->setEnabled(!busy);
    syncNowBtn_->setText(busy ? tr("同步中…") : tr("立即同步"));
}

void AccountPage::showSyncError(const QString &text) {
    if (text.isEmpty()) {
        syncErrorLabel_->hide();
    } else {
        syncErrorLabel_->setText(text);
        syncErrorLabel_->show();
    }
}

void AccountPage::showSyncWarning(const QString &text) {
    if (!syncWarningBanner_ || !syncWarningLabel_) return;
    if (text.isEmpty()) {
        syncWarningBanner_->hide();
        syncWarningLabel_->clear();
    } else {
        syncWarningLabel_->setText(text);
        syncWarningBanner_->show();
    }
}

void AccountPage::showDeviceRemovedPassphraseHint(const QString &deviceName) {
    if (!removedSecretsHintBanner_ || !removedSecretsHintLabel_) return;
    const QString shown = deviceName.trimmed().isEmpty() ? tr("该设备") : deviceName.trimmed();
    removedSecretsHintLabel_->setText(
        tr("已移除「%1」。如果那台设备丢了，建议更换同步口令并保存新恢复码").arg(shown));
    removedSecretsHintBanner_->show();
}

void AccountPage::clearDeviceRemovedPassphraseHint() {
    if (!removedSecretsHintBanner_ || !removedSecretsHintLabel_) return;
    removedSecretsHintBanner_->hide();
    removedSecretsHintLabel_->clear();
}

void AccountPage::setPendingSyncConflicts(int count) {
    if (count <= 0) {
        syncConflictBanner_->hide();
        syncConflictLabel_->clear();
    } else {
        syncConflictLabel_->setText(tr("有 %1 项同步冲突等你处理").arg(count));
        syncConflictBanner_->show();
    }
}

void AccountPage::setSyncSecretsChecked(bool checked) {
    const QSignalBlocker blocker(syncSecretsToggle_);
    syncSecretsToggle_->setChecked(checked);
}

void AccountPage::setAuthMode(bool registerMode) {
    registerMode_ = registerMode;
    codeSection_->setVisible(registerMode);
    agreeRow_->setVisible(registerMode);
    loginUtilRow_->setVisible(!registerMode);
    passwordInput_->setPlaceholderText(tr("至少 8 位"));
    submitBtn_->setText(registerMode ? tr("注册并登录") : tr("登录"));
    clearAuthError();
    updateAuthFormState();
}

void AccountPage::showForgotStep(int step) {
    forgotStep_ = std::clamp(step, 0, 2);
    forgotStepStack_->setCurrentIndex(forgotStep_);
    for (int i = 0; i < 3; ++i) {
        forgotStepBars_[i]->setProperty("active", i <= forgotStep_);
        forgotStepBars_[i]->style()->unpolish(forgotStepBars_[i]);
        forgotStepBars_[i]->style()->polish(forgotStepBars_[i]);
    }
}

void AccountPage::showAuthError(const QString &text, bool showSettingsLink) {
    authErrorLabel_->setText(text);
    authErrorSettingsBtn_->setVisible(showSettingsLink);
    authErrorBanner_->setVisible(!text.isEmpty());
}

void AccountPage::clearAuthError() {
    authErrorBanner_->hide();
    authErrorSettingsBtn_->hide();
    setStyleFlag(emailInput_, "invalid", false);
    setStyleFlag(passwordInput_, "invalid", false);
    registerOtp_->setInvalid(false);
}

void AccountPage::showForgotError(const QString &text, bool showSettingsLink) {
    forgotErrorLabel_->setText(text);
    forgotErrorSettingsBtn_->setVisible(showSettingsLink);
    forgotErrorBanner_->setVisible(!text.isEmpty());
}

void AccountPage::clearForgotError() {
    forgotErrorBanner_->hide();
    forgotErrorSettingsBtn_->hide();
    setStyleFlag(forgotEmailInput_, "invalid", false);
    setStyleFlag(forgotNewPassInput_, "invalid", false);
    setStyleFlag(forgotConfirmPassInput_, "invalid", false);
    forgotOtp_->setInvalid(false);
}

void AccountPage::updateAuthFormState() {
    const QString email = emailInput_->text().trimmed();
    const bool emailOk = isValidEmail(email);
    const QString pass = passwordInput_->text();
    const bool passOk = pass.size() >= kPasswordMinLen && pass.size() <= kPasswordMaxLen;
    const bool codeOk = !registerMode_ || registerOtp_->code().size() == 6;
    const bool agreed = !registerMode_ || agreeTermsCheck_->isChecked();

    agreeHintLabel_->setVisible(registerMode_ && !agreeTermsCheck_->isChecked());
    sendCodeBtn_->setEnabled(!authBusy_ && authCooldownSec_ == 0 && emailOk);
    if (registerMode_) {
        submitBtn_->setEnabled(!authBusy_ && agreed && emailOk && passOk && codeOk);
    } else {
        submitBtn_->setEnabled(!authBusy_);
    }
    if (!authBusy_) {
        submitBtn_->setText(registerMode_ ? tr("注册并登录") : tr("登录"));
    }
    keepSignedInCheck_->setEnabled(store_.isPersistentAvailable() && !authBusy_);
}

void AccountPage::updateCodeCooldownText() {
    if (authCooldownSec_ > 0) {
        sendCodeBtn_->setText(tr("%1 秒后重发").arg(authCooldownSec_));
        sendCodeBtn_->setEnabled(false);
    } else {
        sendCodeBtn_->setText(tr("获取验证码"));
        sendCodeBtn_->setEnabled(!authBusy_ && isValidEmail(emailInput_->text().trimmed()));
    }
}

void AccountPage::updateForgotCooldownText() {
    if (forgotCooldownSec_ > 0) {
        forgotResendBtn_->setText(tr("%1 秒后重发").arg(forgotCooldownSec_));
        forgotResendBtn_->setEnabled(false);
    } else {
        forgotResendBtn_->setText(tr("重新发送"));
        forgotResendBtn_->setEnabled(!forgotBusy_);
    }
}

void AccountPage::openLegalLink(bool privacy) {
    const QString currentBase = client_.baseUrl().trimmed();
    auto openResolved = [this, privacy, currentBase](const AccountMetaResult &meta) {
        const QString raw = privacy ? meta.privacyUrl : meta.termsUrl;
        const QUrl url = resolveLegalLink(raw, currentBase, privacy);
        if (isAllowedExternalLink(url)) {
            emit openExternalLinkRequested(url);
        } else {
            emit statusMessageRequested(tr("链接地址无效，无法打开"));
        }
    };

    if (metaFetched_ && cachedMetaBaseUrl_ == currentBase) {
        openResolved(cachedMeta_);
        return;
    }
    QPointer<AccountPage> self(this);
    client_.fetchMeta([this, self, currentBase, openResolved](const AccountMetaResult &meta) {
        if (!self || client_.baseUrl().trimmed() != currentBase) return;
        if (meta.status.ok) {
            cachedMeta_ = meta;
            cachedMetaBaseUrl_ = currentBase;
            metaFetched_ = true;
        }
        openResolved(meta);
    });
}

void AccountPage::requestAuthCode() {
    clearAuthError();
    const QString email = emailInput_->text().trimmed().toLower();
    if (!isValidEmail(email)) {
        setStyleFlag(emailInput_, "invalid", true);
        showAuthError(tr("请输入正确的邮箱地址"));
        return;
    }
    authBusy_ = true;
    sendCodeBtn_->setEnabled(false);
    QPointer<AccountPage> self(this);
    client_.sendCode(email, QStringLiteral("register"), [this, self](const AccountSendCodeResult &res) {
        if (!self) return;
        authBusy_ = false;
        if (res.status.ok) {
            authCooldownSec_ = std::max(1, res.cooldownSec);
            authCooldownTimer_->start();
            updateCodeCooldownText();
            if (res.ttlSec > 0) {
                codeValidityHint_->setText(tr("%1 分钟内有效").arg(std::max(1, res.ttlSec / 60)));
            }
            updateAuthFormState();
            return;
        }
        if (res.status.kind == AccountErrorKind::RateLimited && res.status.retryAfterSec > 0) {
            authCooldownSec_ = res.status.retryAfterSec;
            authCooldownTimer_->start();
            updateCodeCooldownText();
        }
        const bool needSettings = res.status.kind == AccountErrorKind::InvalidConfig ||
                                  res.status.kind == AccountErrorKind::Network ||
                                  res.status.kind == AccountErrorKind::Timeout ||
                                  res.status.kind == AccountErrorKind::Tls ||
                                  res.status.kind == AccountErrorKind::ServerUnavailable;
        showAuthError(AccountClient::localizedErrorMessage(res.status), needSettings);
        updateAuthFormState();
    });
}

void AccountPage::submitAuthForm() {
    clearAuthError();
    const QString email = emailInput_->text().trimmed().toLower();
    const QString password = passwordInput_->text();
    if (!isValidEmail(email)) {
        setStyleFlag(emailInput_, "invalid", true);
        showAuthError(tr("请输入正确的邮箱地址"));
        return;
    }
    if (password.size() < kPasswordMinLen) {
        setStyleFlag(passwordInput_, "invalid", true);
        showAuthError(tr("密码至少 8 位"));
        return;
    }
    if (password.size() > kPasswordMaxLen) {
        setStyleFlag(passwordInput_, "invalid", true);
        showAuthError(tr("密码最多 128 位"));
        return;
    }
    if (registerMode_ && registerOtp_->code().size() != 6) {
        registerOtp_->setInvalid(true);
        showAuthError(tr("请输入 6 位验证码"));
        return;
    }
    if (registerMode_ && !agreeTermsCheck_->isChecked()) {
        showAuthError(tr("请先勾选用户协议和隐私政策"));
        return;
    }

    const bool keepSignedIn = store_.isPersistentAvailable() && keepSignedInCheck_->isChecked();
    authBusy_ = true;
    submitBtn_->setText(registerMode_ ? tr("注册中…") : tr("登录中…"));
    updateAuthFormState();

    QPointer<AccountPage> self(this);
    if (registerMode_) {
        const QString otp = registerOtp_->code();
        PreloginKdfParams kdf;
        kdf.alg = KdfAlgorithm::Argon2id;
        kdf.salt = randomBytes(kKdfSaltBytes);
        kdf.memoryKib = 32768;
        kdf.iterations = 6;
        kdf.parallelism = 4;

        QByteArray passUtf8 = password.toUtf8();
        runArgon2OnPool(std::move(passUtf8), kdf,
                        [this, self, email, otp, kdf, keepSignedIn](DerivedAccountKeys keys) {
                            if (!self) {
                                keys.wipe();
                                return;
                            }
                            QMetaObject::invokeMethod(
                                self,
                                [this, self, email, otp, kdf, keepSignedIn, keys = std::move(keys)]() mutable {
                                    if (!self) {
                                        keys.wipe();
                                        return;
                                    }
                                    if (!keys.valid) {
                                        keys.wipe();
                                        authBusy_ = false;
                                        showAuthError(tr("密码处理失败，请重试"));
                                        updateAuthFormState();
                                        return;
                                    }
                                    QByteArray authVerifier(reinterpret_cast<const char *>(keys.authVerifier.data()),
                                                            static_cast<qsizetype>(keys.authVerifier.size()));
                                    QByteArray cfgWrapKey(reinterpret_cast<const char *>(keys.cfgWrapKey.data()),
                                                          static_cast<qsizetype>(keys.cfgWrapKey.size()));
                                    keys.wipe();

                                    QByteArray kCfg = randomBytes(kAccountKeyBytes);
                                    const QByteArray env = aeadSeal(cfgWrapKey, kCfg, buildInitialEnvelopeAad(email), kdf);
                                    const AccountDevicePayload dev = currentDevicePayload();

                                    client_.registerAccount(
                                        email, otp, kdf, authVerifier, env, 1, dev, keepSignedIn,
                                        [this, self, cfgWrapKey, kCfg, env, keepSignedIn](const AccountAuthResult &res) mutable {
                                            if (!self) {
                                                secureWipe(cfgWrapKey);
                                                secureWipe(kCfg);
                                                return;
                                            }
                                            authBusy_ = false;
                                            if (res.status.ok) {
                                                completeAuthSuccess(res, cfgWrapKey, kCfg, keepSignedIn, env);
                                                secureWipe(cfgWrapKey);
                                                secureWipe(kCfg);
                                                return;
                                            }
                                            secureWipe(cfgWrapKey);
                                            secureWipe(kCfg);
                                            if (res.status.errorCode == QLatin1String("otp_invalid") ||
                                                res.status.errorCode == QLatin1String("otp_expired") ||
                                                res.status.errorCode == QLatin1String("invalid_code") ||
                                                res.status.errorCode == QLatin1String("code_expired")) {
                                                registerOtp_->setInvalid(true);
                                            }
                                            const bool needSettings =
                                                res.status.kind == AccountErrorKind::InvalidConfig ||
                                                res.status.kind == AccountErrorKind::Network ||
                                                res.status.kind == AccountErrorKind::Timeout ||
                                                res.status.kind == AccountErrorKind::Tls ||
                                                res.status.kind == AccountErrorKind::ServerUnavailable;
                                            showAuthError(AccountClient::localizedErrorMessage(res.status),
                                                          needSettings);
                                            updateAuthFormState();
                                        });
                                    secureWipe(authVerifier);
                                },
                                Qt::QueuedConnection);
                        });
        return;
    }

    // Login path: prelogin -> validatePreloginKdf -> Argon2id on thread pool -> login
    client_.prelogin(email, [this, self, email, password, keepSignedIn](const AccountPreloginResult &pre) {
        if (!self) return;
        if (!pre.status.ok) {
            authBusy_ = false;
            const bool needSettings = pre.status.kind == AccountErrorKind::InvalidConfig ||
                                      pre.status.kind == AccountErrorKind::Network ||
                                      pre.status.kind == AccountErrorKind::Timeout ||
                                      pre.status.kind == AccountErrorKind::Tls ||
                                      pre.status.kind == AccountErrorKind::ServerUnavailable;
            showAuthError(AccountClient::localizedErrorMessage(pre.status), needSettings);
            updateAuthFormState();
            return;
        }
        const PreloginKdfParams kdf = pre.kdf;
        QByteArray passUtf8 = password.toUtf8();
        runArgon2OnPool(std::move(passUtf8), kdf, [this, self, email, keepSignedIn](DerivedAccountKeys keys) {
            if (!self) {
                keys.wipe();
                return;
            }
            QMetaObject::invokeMethod(
                self,
                [this, self, email, keepSignedIn, keys = std::move(keys)]() mutable {
                    if (!self) {
                        keys.wipe();
                        return;
                    }
                    if (!keys.valid) {
                        keys.wipe();
                        authBusy_ = false;
                        showAuthError(tr("密码处理失败，请重试"));
                        updateAuthFormState();
                        return;
                    }
                    QByteArray authVerifier(reinterpret_cast<const char *>(keys.authVerifier.data()),
                                            static_cast<qsizetype>(keys.authVerifier.size()));
                    QByteArray cfgWrapKey(reinterpret_cast<const char *>(keys.cfgWrapKey.data()),
                                          static_cast<qsizetype>(keys.cfgWrapKey.size()));
                    keys.wipe();

                    const AccountDevicePayload dev = currentDevicePayload();
                    client_.login(
                        email, authVerifier, dev, keepSignedIn,
                        [this, self, email, cfgWrapKey, keepSignedIn](const AccountAuthResult &res) mutable {
                            if (!self) {
                                secureWipe(cfgWrapKey);
                                return;
                            }
                            authBusy_ = false;
                            if (res.status.ok) {
                                std::optional<QByteArray> kCfg = tryOpenCfgKeyEnvelope(
                                    cfgWrapKey, res.cfgKeyEnvelope, res.accountId, res.cfgKeyEpoch, email);
                                if (!kCfg.has_value()) {
                                    secureWipe(cfgWrapKey);
                                    client_.clearTokens();
                                    showAuthError(tr("解密同步密钥失败，请检查账号密码"));
                                    updateAuthFormState();
                                    return;
                                }
                                completeAuthSuccess(res, cfgWrapKey, *kCfg, keepSignedIn);
                                secureWipe(cfgWrapKey);
                                secureWipe(*kCfg);
                                return;
                            }
                            secureWipe(cfgWrapKey);
                            if (res.status.errorCode == QLatin1String("invalid_credentials") ||
                                res.status.errorCode == QLatin1String("wrong_password")) {
                                setStyleFlag(passwordInput_, "invalid", true);
                            }
                            const bool needSettings = res.status.kind == AccountErrorKind::InvalidConfig ||
                                                      res.status.kind == AccountErrorKind::Network ||
                                                      res.status.kind == AccountErrorKind::Timeout ||
                                                      res.status.kind == AccountErrorKind::Tls ||
                                                      res.status.kind == AccountErrorKind::ServerUnavailable;
                            showAuthError(AccountClient::localizedErrorMessage(res.status), needSettings);
                            updateAuthFormState();
                        });
                    secureWipe(authVerifier);
                },
                Qt::QueuedConnection);
        });
    });
}

void AccountPage::requestForgotCode() {
    clearForgotError();
    const QString email =
        (forgotStep_ == 0 ? forgotEmailInput_->text() : forgotEmail_).trimmed().toLower();
    if (!isValidEmail(email)) {
        setStyleFlag(forgotEmailInput_, "invalid", true);
        showForgotError(tr("请输入正确的邮箱地址"));
        return;
    }
    forgotEmail_ = email;
    forgotBusy_ = true;
    forgotSendCodeBtn_->setEnabled(false);
    forgotResendBtn_->setEnabled(false);

    QPointer<AccountPage> self(this);
    client_.sendCode(email, QStringLiteral("reset_password"), [this, self, email](const AccountSendCodeResult &res) {
        if (!self) return;
        forgotBusy_ = false;
        forgotSendCodeBtn_->setEnabled(true);
        if (res.status.ok) {
            forgotCooldownSec_ = std::max(1, res.cooldownSec);
            forgotCooldownTimer_->start();
            updateForgotCooldownText();
            const int ttlMin = std::max(1, res.ttlSec / 60);
            forgotTargetHint_->setText(
                tr("已向 %1 发送 6 位验证码（%2 分钟内有效）").arg(maskEmail(email)).arg(ttlMin));
            showForgotStep(1);
            return;
        }
        if (res.status.kind == AccountErrorKind::RateLimited && res.status.retryAfterSec > 0) {
            forgotCooldownSec_ = res.status.retryAfterSec;
            forgotCooldownTimer_->start();
        }
        updateForgotCooldownText();
        const bool needSettings = res.status.kind == AccountErrorKind::InvalidConfig ||
                                  res.status.kind == AccountErrorKind::Network ||
                                  res.status.kind == AccountErrorKind::Timeout ||
                                  res.status.kind == AccountErrorKind::Tls ||
                                  res.status.kind == AccountErrorKind::ServerUnavailable;
        showForgotError(AccountClient::localizedErrorMessage(res.status), needSettings);
    });
}

void AccountPage::verifyForgotCode() {
    clearForgotError();
    const QString code = forgotOtp_->code();
    if (code.size() != 6) {
        forgotOtp_->setInvalid(true);
        showForgotError(tr("请输入 6 位验证码"));
        return;
    }
    forgotBusy_ = true;
    forgotVerifyBtn_->setEnabled(false);
    QPointer<AccountPage> self(this);
    client_.verifyResetCode(forgotEmail_, code, [this, self](const AccountResetVerifyResult &res) {
        if (!self) return;
        forgotBusy_ = false;
        forgotVerifyBtn_->setEnabled(true);
        if (res.status.ok) {
            forgotResetTicket_ = res.resetTicket;
            showForgotStep(2);
            return;
        }
        forgotOtp_->setInvalid(true);
        const bool needSettings = res.status.kind == AccountErrorKind::InvalidConfig ||
                                  res.status.kind == AccountErrorKind::Network ||
                                  res.status.kind == AccountErrorKind::Timeout ||
                                  res.status.kind == AccountErrorKind::Tls ||
                                  res.status.kind == AccountErrorKind::ServerUnavailable;
        showForgotError(AccountClient::localizedErrorMessage(res.status), needSettings);
    });
}

void AccountPage::commitForgotReset() {
    clearForgotError();
    const QString newPass = forgotNewPassInput_->text();
    const QString confirmPass = forgotConfirmPassInput_->text();
    if (newPass.size() < kPasswordMinLen) {
        setStyleFlag(forgotNewPassInput_, "invalid", true);
        showForgotError(tr("密码至少 8 位"));
        return;
    }
    if (newPass.size() > kPasswordMaxLen) {
        setStyleFlag(forgotNewPassInput_, "invalid", true);
        showForgotError(tr("密码最多 128 位"));
        return;
    }
    if (newPass != confirmPass) {
        setStyleFlag(forgotConfirmPassInput_, "invalid", true);
        showForgotError(tr("两次输入的新密码不一致"));
        return;
    }

    PreloginKdfParams kdf;
    kdf.alg = KdfAlgorithm::Argon2id;
    kdf.salt = randomBytes(kKdfSaltBytes);
    kdf.memoryKib = 32768;
    kdf.iterations = 6;
    kdf.parallelism = 4;

    forgotBusy_ = true;
    forgotCommitBtn_->setEnabled(false);

    QPointer<AccountPage> self(this);
    const QString email = forgotEmail_;
    const QString ticket = forgotResetTicket_;
    QByteArray passUtf8 = newPass.toUtf8();

    runArgon2OnPool(std::move(passUtf8), kdf, [this, self, email, ticket, kdf](DerivedAccountKeys keys) {
        if (!self) {
            keys.wipe();
            return;
        }
        QMetaObject::invokeMethod(
            self,
            [this, self, email, ticket, kdf, keys = std::move(keys)]() mutable {
                if (!self) {
                    keys.wipe();
                    return;
                }
                if (!keys.valid) {
                    keys.wipe();
                    forgotBusy_ = false;
                    forgotCommitBtn_->setEnabled(true);
                    showForgotError(tr("密码处理失败，请重试"));
                    return;
                }
                QByteArray authVerifier(reinterpret_cast<const char *>(keys.authVerifier.data()),
                                        static_cast<qsizetype>(keys.authVerifier.size()));
                QByteArray cfgWrapKey(reinterpret_cast<const char *>(keys.cfgWrapKey.data()),
                                      static_cast<qsizetype>(keys.cfgWrapKey.size()));
                keys.wipe();

                QByteArray kCfg = randomBytes(kAccountKeyBytes);
                const QByteArray env = aeadSeal(cfgWrapKey, kCfg, buildInitialEnvelopeAad(email), kdf);
                const AccountDevicePayload dev = currentDevicePayload();

                client_.commitResetPassword(
                    email, ticket, kdf, authVerifier, env, dev, false,
                    [this, self, cfgWrapKey, kCfg, env](const AccountAuthResult &res) mutable {
                        if (!self) {
                            secureWipe(cfgWrapKey);
                            secureWipe(kCfg);
                            return;
                        }
                        forgotBusy_ = false;
                        forgotCommitBtn_->setEnabled(true);
                        if (res.status.ok) {
                            completeAuthSuccess(res, cfgWrapKey, kCfg, false, env);
                            secureWipe(cfgWrapKey);
                            secureWipe(kCfg);
                            return;
                        }
                        secureWipe(cfgWrapKey);
                        secureWipe(kCfg);
                        const bool needSettings = res.status.kind == AccountErrorKind::InvalidConfig ||
                                                  res.status.kind == AccountErrorKind::Network ||
                                                  res.status.kind == AccountErrorKind::Timeout ||
                                                  res.status.kind == AccountErrorKind::Tls ||
                                                  res.status.kind == AccountErrorKind::ServerUnavailable;
                        showForgotError(AccountClient::localizedErrorMessage(res.status), needSettings);
                    });
                secureWipe(authVerifier);
            },
            Qt::QueuedConnection);
    });
}

void AccountPage::completeAuthSuccess(const AccountAuthResult &res, const QByteArray &cfgWrapKey,
                                      const QByteArray &kCfg, bool keepSignedIn, const QByteArray &fallbackEnvelope) {
    AccountSessionData sessionData;
    sessionData.accountId = res.accountId;
    sessionData.email = res.email.isEmpty() ? emailInput_->text().trimmed().toLower() : res.email;
    sessionData.refreshToken = res.refreshToken;
    sessionData.cachedCfgKey = kCfg;
    sessionData.cfgWrapKey = cfgWrapKey;
    sessionData.cfgKeyEnvelope = res.cfgKeyEnvelope.isEmpty() ? fallbackEnvelope : res.cfgKeyEnvelope;
    sessionData.cfgKeyEpoch = res.cfgKeyEpoch;

    const bool persisted = store_.saveSession(sessionData, keepSignedIn && store_.isPersistentAvailable());
    setSignedInSession(sessionData, true);
    emit sessionEstablished(sessionData, persisted && keepSignedIn);
    if (syncCoordinator_) {
        syncCoordinator_->onSyncNowRequested();
    }
    sessionData.wipe();
}

void AccountPage::refreshSignedInDevices() {
    if (!session_.has_value()) return;
    devicesErrorLabel_->hide();
    refreshDevicesBtn_->setEnabled(false);

    QPointer<AccountPage> self(this);
    client_.listDevices([this, self](const AccountDevicesResult &res) {
        if (!self) return;
        refreshDevicesBtn_->setEnabled(true);
        if (!res.status.ok) {
            devicesErrorLabel_->setText(AccountClient::localizedErrorMessage(res.status));
            devicesErrorLabel_->show();
            return;
        }
        devices_ = res.devices;
        rebuildDevicesList(devices_);
    });
}

void AccountPage::rebuildDevicesList(const QList<AccountDeviceInfo> &devices) {
    while (QLayoutItem *item = devicesListLayout_->takeAt(0)) {
        if (QWidget *w = item->widget()) w->deleteLater();
        delete item;
    }

    devicesCountLabel_->setText(tr("%1 台").arg(devices.size()));
    if (devices.isEmpty()) {
        auto *empty = new QLabel(tr("暂无已登录设备记录"));
        empty->setProperty("role", "muted");
        empty->setWordWrap(true);
        devicesListLayout_->addWidget(empty);
        return;
    }

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    for (int i = 0; i < devices.size(); ++i) {
        const AccountDeviceInfo &dev = devices[i];
        auto *row = new QFrame;
        row->setObjectName(QStringLiteral("accountDeviceRow"));
        row->setProperty("last", i + 1 == devices.size());
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 8, 0, 8);
        rowLayout->setSpacing(10);

        auto *infoCol = new QVBoxLayout;
        infoCol->setContentsMargins(0, 0, 0, 0);
        infoCol->setSpacing(2);

        auto *topLine = new QHBoxLayout;
        topLine->setContentsMargins(0, 0, 0, 0);
        topLine->setSpacing(6);
        const QString title =
            dev.deviceName.trimmed().isEmpty() ? localizedPlatformName(dev.platform) : dev.deviceName.trimmed();
        auto *nameLbl = new QLabel(title);
        nameLbl->setWordWrap(true);
        topLine->addWidget(nameLbl);
        if (dev.isCurrent) {
            auto *chip = new QLabel(tr("本机"));
            chip->setObjectName(QStringLiteral("accountCurrentDeviceChip"));
            topLine->addWidget(chip);
        }
        topLine->addStretch(1);
        infoCol->addLayout(topLine);

        // DS-UI53-02: show 9-digit device code if registered, otherwise platform name; do not emit empty middle dots
        QStringList parts;
        const QString cleanCode = formatThreeDigitGroups(dev.deviceCode);
        if (!cleanCode.isEmpty()) {
            parts.append(cleanCode);
        } else {
            const QString plat = localizedPlatformName(dev.platform);
            if (!plat.isEmpty()) parts.append(plat);
        }
        if (dev.lastSeenMs > 0) {
            parts.append(formatActiveTime(dev.lastSeenMs, nowMs));
        }
        auto *subLbl = new QLabel(parts.join(QStringLiteral(" · ")));
        subLbl->setProperty("role", "muted");
        subLbl->setWordWrap(true);
        infoCol->addWidget(subLbl);
        rowLayout->addLayout(infoCol, 1);

        if (!dev.isCurrent) {
            auto *removeBtn = new QPushButton(tr("移除"));
            removeBtn->setObjectName(QStringLiteral("accountRemoveDevice-%1").arg(dev.deviceId));
            removeBtn->setProperty("role", "danger");
            connect(removeBtn, &QPushButton::clicked, this,
                    [this, id = dev.deviceId, title, cur = dev.isCurrent] { handleRemoveDevice(id, title, cur); });
            rowLayout->addWidget(removeBtn, 0, Qt::AlignVCenter);
        }
        devicesListLayout_->addWidget(row);
    }
}

void AccountPage::handleRemoveDevice(const QString &deviceId, const QString &displayName, bool isCurrent) {
    if (isCurrent) return;
    QPointer<AccountPage> self(this);
    client_.removeDevice(deviceId, [this, self, deviceId, displayName](const AccountApiStatus &st) {
        if (!self) return;
        if (!st.ok) {
            devicesErrorLabel_->setText(AccountClient::localizedErrorMessage(st));
            devicesErrorLabel_->show();
            return;
        }
        lastRemovedDeviceName_ = displayName;
        if (syncCoordinator_) {
            syncCoordinator_->onRemoteDeviceRemoved(deviceId);
        }
        emit statusMessageRequested(tr("已移除设备「%1」").arg(displayName));
        refreshSignedInDevices();
    });
}

AccountDevicePayload AccountPage::currentDevicePayload() {
    AccountDevicePayload dev;
    dev.deviceId = store_.deviceId();
    dev.deviceName = QHostInfo::localHostName();
    if (dev.deviceName.trimmed().isEmpty()) dev.deviceName = QStringLiteral("AshDesk");
    dev.deviceCode = currentDeviceCode_;
    dev.platform = AccountClient::currentPlatformTag();
    return dev;
}

QString AccountPage::localizedPlatformName(const QString &platform) {
    const QString lower = platform.trimmed().toLower();
    if (lower == QLatin1String("windows")) return QStringLiteral("Windows");
    if (lower == QLatin1String("macos") || lower == QLatin1String("darwin")) return QStringLiteral("macOS");
    if (lower == QLatin1String("linux")) return QStringLiteral("Linux");
    return platform.trimmed();
}

std::optional<QByteArray> AccountPage::tryOpenCfgKeyEnvelope(const QByteArray &cfgWrapKey, const QByteArray &envelope,
                                                             const QString &accountId, uint32_t cfgKeyEpoch,
                                                             const QString &email) {
    if (auto k = aeadOpen(cfgWrapKey, envelope, buildCfgKeyAad(accountId, cfgKeyEpoch))) {
        return k;
    }
    if (auto k = aeadOpen(cfgWrapKey, envelope, buildInitialEnvelopeAad(email.trimmed().toLower()))) {
        return k;
    }
    return aeadOpen(cfgWrapKey, envelope, QByteArray());
}

QString AccountPage::formatActiveTime(qint64 lastSeenMs, qint64 nowMs) {
    if (nowMs <= 0) nowMs = QDateTime::currentMSecsSinceEpoch();
    const qint64 diffMs = std::max<qint64>(0, nowMs - lastSeenMs);
    if (diffMs < 3600LL * 1000) {
        return tr("现在");
    }
    const QDate seenDate = QDateTime::fromMSecsSinceEpoch(lastSeenMs).toLocalTime().date();
    const QDate nowDate = QDateTime::fromMSecsSinceEpoch(nowMs).toLocalTime().date();
    const qint64 daysBetween = seenDate.daysTo(nowDate);
    if (diffMs < 24LL * 3600 * 1000 && daysBetween <= 0) {
        return tr("%1 小时前").arg(std::max<qint64>(1, diffMs / (3600 * 1000)));
    }
    if (daysBetween == 1 || (diffMs >= 24LL * 3600 * 1000 && diffMs < 48LL * 3600 * 1000)) {
        return tr("昨天");
    }
    const qint64 days = std::max<qint64>(2, daysBetween > 1 ? daysBetween : diffMs / (24LL * 3600 * 1000));
    return tr("%1 天前").arg(days);
}

QString AccountPage::maskEmail(const QString &email) {
    const QString clean = email.trimmed();
    const qsizetype at = clean.indexOf(u'@');
    if (at <= 0) return clean;
    const QString local = clean.left(at);
    const QString domain = clean.mid(at);
    if (local.size() <= 2) return local.left(1) + QStringLiteral("***") + domain;
    return local.left(2) + QStringLiteral("***") + domain;
}

QString AccountPage::displayNameFromEmail(const QString &email) {
    const QString clean = email.trimmed();
    const qsizetype at = clean.indexOf(u'@');
    if (at > 0) return clean.left(at);
    return clean.isEmpty() ? QStringLiteral("Account") : clean;
}

bool AccountPage::isValidEmail(const QString &email) {
    const QString clean = email.trimmed();
    static const QRegularExpression kEmailRe(QStringLiteral("^[^\\s@]+@[^\\s@]+\\.[^\\s@]+$"));
    return kEmailRe.match(clean).hasMatch() && clean.size() <= 254;
}

bool AccountPage::isAllowedExternalLink(const QUrl &url) {
    if (!url.isValid() || url.isRelative() || url.host().trimmed().isEmpty() || !url.userInfo().isEmpty()) {
        return false;
    }
    const QString scheme = url.scheme().toLower();
    if (scheme == QLatin1String("https")) return true;
    if (scheme == QLatin1String("http")) return isLoopbackHost(url.host());
    return false;
}

QUrl AccountPage::resolveLegalLink(const QString &rawUrl, const QString &baseUrl, bool privacy) {
    auto hasUnsafeChars = [](const QString &s) {
        for (const QChar ch : s) {
            if (ch.unicode() <= 0x20 || ch.unicode() == 0x7F || ch == u'\\') return true;
        }
        return false;
    };

    QString base = baseUrl.trimmed();
    while (base.endsWith(u'/')) base.chop(1);

    const QString trimmed = rawUrl.trimmed();
    const QString effective =
        trimmed.isEmpty() ? (privacy ? QStringLiteral("/privacy") : QStringLiteral("/terms")) : trimmed;
    if (hasUnsafeChars(effective)) return {};

    if (effective.startsWith(u'/')) {
        if (effective.startsWith(QLatin1String("//")) || base.isEmpty() || hasUnsafeChars(base)) return {};
        const QUrl baseParsed(base, QUrl::StrictMode);
        if (!isAllowedExternalLink(baseParsed) || baseParsed.hasQuery() || baseParsed.hasFragment()) return {};
        const QUrl resolved(base + effective, QUrl::StrictMode);
        if (!resolved.isValid() || !resolved.userInfo().isEmpty() ||
            resolved.scheme().compare(baseParsed.scheme(), Qt::CaseInsensitive) != 0 ||
            resolved.host().compare(baseParsed.host(), Qt::CaseInsensitive) != 0 ||
            resolved.port() != baseParsed.port()) {
            return {};
        }
        return resolved;
    }
    return QUrl(effective, QUrl::StrictMode);
}

// ==================== AccountChangePasswordDialog ====================

AccountChangePasswordDialog::AccountChangePasswordDialog(AccountClient &client, AccountSessionStore &store,
                                                         QWidget *parent)
    : QWidget(parent), client_(client), store_(store) {
    setObjectName(QStringLiteral("accountChangePasswordDialog"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    auto *title = new QLabel(tr("更改密码"));
    title->setObjectName(QStringLiteral("sheetTitle"));
    layout->addWidget(title);

    auto *curLbl = new QLabel(tr("当前密码"));
    curLbl->setProperty("role", "fieldLabel");
    layout->addWidget(curLbl);
    currentInput_ = new QLineEdit;
    currentInput_->setObjectName(QStringLiteral("changePassCurrent"));
    currentInput_->setEchoMode(QLineEdit::Password);
    layout->addWidget(currentInput_);

    auto *newLbl = new QLabel(tr("新密码"));
    newLbl->setProperty("role", "fieldLabel");
    layout->addWidget(newLbl);
    newInput_ = new QLineEdit;
    newInput_->setObjectName(QStringLiteral("changePassNew"));
    newInput_->setEchoMode(QLineEdit::Password);
    newInput_->setPlaceholderText(tr("至少 8 位"));
    layout->addWidget(newInput_);

    auto *confirmLbl = new QLabel(tr("确认新密码"));
    confirmLbl->setProperty("role", "fieldLabel");
    layout->addWidget(confirmLbl);
    confirmInput_ = new QLineEdit;
    confirmInput_->setObjectName(QStringLiteral("changePassConfirm"));
    confirmInput_->setEchoMode(QLineEdit::Password);
    layout->addWidget(confirmInput_);

    noteLabel_ = new QLabel(tr("改好后，其他设备要重新登录"));
    noteLabel_->setObjectName(QStringLiteral("changePassNote"));
    noteLabel_->setProperty("role", "muted");
    noteLabel_->setWordWrap(true);
    layout->addWidget(noteLabel_);

    errorLabel_ = new QLabel;
    errorLabel_->setObjectName(QStringLiteral("changePassError"));
    errorLabel_->setProperty("role", "fieldError");
    errorLabel_->setWordWrap(true);
    errorLabel_->hide();
    layout->addWidget(errorLabel_);

    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(0, 6, 0, 0);
    actions->setSpacing(8);
    actions->addStretch(1);
    cancelBtn_ = new QPushButton(tr("取消"));
    cancelBtn_->setObjectName(QStringLiteral("changePassCancel"));
    actions->addWidget(cancelBtn_);
    submitBtn_ = new QPushButton(tr("更改密码"));
    submitBtn_->setObjectName(QStringLiteral("changePassSubmit"));
    submitBtn_->setProperty("role", "primary");
    actions->addWidget(submitBtn_);
    layout->addLayout(actions);

    connect(cancelBtn_, &QPushButton::clicked, this, [this] {
        if (!busy_) emit canceled();
    });
    connect(submitBtn_, &QPushButton::clicked, this, &AccountChangePasswordDialog::submit);
    for (QLineEdit *edit : {currentInput_, newInput_, confirmInput_}) {
        connect(edit, &QLineEdit::textChanged, this, [this] {
            errorLabel_->hide();
            setStyleFlag(currentInput_, "invalid", false);
            setStyleFlag(newInput_, "invalid", false);
            setStyleFlag(confirmInput_, "invalid", false);
        });
    }
}

AccountChangePasswordDialog::~AccountChangePasswordDialog() { session_.wipe(); }

void AccountChangePasswordDialog::reset(const AccountSessionData &session) {
    session_.wipe();
    session_ = session;
    busy_ = false;
    currentInput_->clear();
    newInput_->clear();
    confirmInput_->clear();
    errorLabel_->hide();
    setStyleFlag(currentInput_, "invalid", false);
    setStyleFlag(newInput_, "invalid", false);
    setStyleFlag(confirmInput_, "invalid", false);
    setBusy(false);
}

void AccountChangePasswordDialog::applyTheme(const QColor &, const QColor &) {}

void AccountChangePasswordDialog::setBusy(bool busy) {
    busy_ = busy;
    cancelBtn_->setEnabled(!busy);
    submitBtn_->setEnabled(!busy);
    submitBtn_->setText(busy ? tr("处理中…") : tr("更改密码"));
}

void AccountChangePasswordDialog::showError(const QString &text) {
    errorLabel_->setText(text);
    errorLabel_->show();
}

void AccountChangePasswordDialog::submit() {
    if (busy_) return;
    const QString oldPass = currentInput_->text();
    const QString newPass = newInput_->text();
    const QString confirmPass = confirmInput_->text();

    if (oldPass.isEmpty()) {
        setStyleFlag(currentInput_, "invalid", true);
        showError(tr("请输入当前密码"));
        return;
    }
    if (newPass.size() < kPasswordMinLen) {
        setStyleFlag(newInput_, "invalid", true);
        showError(tr("密码至少 8 位"));
        return;
    }
    if (newPass.size() > kPasswordMaxLen) {
        setStyleFlag(newInput_, "invalid", true);
        showError(tr("密码最多 128 位"));
        return;
    }
    if (oldPass == newPass) {
        setStyleFlag(newInput_, "invalid", true);
        showError(tr("新密码不能和当前密码一样"));
        return;
    }
    if (newPass != confirmPass) {
        setStyleFlag(confirmInput_, "invalid", true);
        showError(tr("两次输入的新密码不一致"));
        return;
    }
    if (session_.cachedCfgKey.size() != kAccountKeyBytes) {
        showError(tr("当前会话密钥不可用，请重新登录"));
        return;
    }

    setBusy(true);
    QPointer<AccountChangePasswordDialog> self(this);
    client_.prelogin(session_.email, [this, self, oldPass, newPass](const AccountPreloginResult &pre) {
        if (!self) return;
        if (!pre.status.ok) {
            setBusy(false);
            showError(AccountClient::localizedErrorMessage(pre.status));
            return;
        }
        PreloginKdfParams oldKdf = pre.kdf;
        PreloginKdfParams newKdf;
        newKdf.alg = KdfAlgorithm::Argon2id;
        newKdf.salt = randomBytes(kKdfSaltBytes);
        newKdf.memoryKib = 32768;
        newKdf.iterations = 6;
        newKdf.parallelism = 4;

        QByteArray oldUtf8 = oldPass.toUtf8();
        QByteArray newUtf8 = newPass.toUtf8();

        struct DualWorker final : public QRunnable {
            QPointer<AccountChangePasswordDialog> target;
            QByteArray oldBytes;
            QByteArray newBytes;
            PreloginKdfParams kdfOld;
            PreloginKdfParams kdfNew;
            QByteArray cachedKCfg;
            QString accountId;
            uint32_t epoch = 0;

            void run() override {
                DerivedAccountKeys oldKeys = deriveAccountKeys(oldBytes, kdfOld);
                DerivedAccountKeys newKeys = deriveAccountKeys(newBytes, kdfNew);
                secureWipe(oldBytes);
                secureWipe(newBytes);

                QByteArray authOld;
                QByteArray authNew;
                QByteArray wrapNew;
                QByteArray envNew;
                const bool ok = oldKeys.valid && newKeys.valid && cachedKCfg.size() == kAccountKeyBytes;
                if (ok) {
                    authOld = QByteArray(reinterpret_cast<const char *>(oldKeys.authVerifier.data()),
                                         static_cast<qsizetype>(oldKeys.authVerifier.size()));
                    authNew = QByteArray(reinterpret_cast<const char *>(newKeys.authVerifier.data()),
                                         static_cast<qsizetype>(newKeys.authVerifier.size()));
                    wrapNew = QByteArray(reinterpret_cast<const char *>(newKeys.cfgWrapKey.data()),
                                         static_cast<qsizetype>(newKeys.cfgWrapKey.size()));
                    envNew = aeadSeal(wrapNew, cachedKCfg, buildCfgKeyAad(accountId, epoch), kdfNew);
                }
                oldKeys.wipe();
                newKeys.wipe();
                secureWipe(cachedKCfg);

                if (!target) {
                    secureWipe(authOld);
                    secureWipe(authNew);
                    secureWipe(wrapNew);
                    return;
                }
                QMetaObject::invokeMethod(
                    target,
                    [target = target, ok, kdfNew = kdfNew, authOld = std::move(authOld), authNew = std::move(authNew),
                     wrapNew = std::move(wrapNew), envNew = std::move(envNew)]() mutable {
                        if (!target) {
                            secureWipe(authOld);
                            secureWipe(authNew);
                            secureWipe(wrapNew);
                            return;
                        }
                        if (!ok || envNew.isEmpty()) {
                            secureWipe(authOld);
                            secureWipe(authNew);
                            secureWipe(wrapNew);
                            target->setBusy(false);
                            target->showError(tr("密码处理失败，请重试"));
                            return;
                        }
                        target->client_.changePassword(
                            authOld, kdfNew, authNew, envNew,
                            [target, wrapNew, envNew](const AccountChangePasswordResult &res) mutable {
                                if (!target) {
                                    secureWipe(wrapNew);
                                    return;
                                }
                                target->setBusy(false);
                                if (!res.status.ok) {
                                    secureWipe(wrapNew);
                                    if (res.status.errorCode == QLatin1String("current_password_wrong") ||
                                        res.status.errorCode == QLatin1String("wrong_password")) {
                                        setStyleFlag(target->currentInput_, "invalid", true);
                                        target->showError(tr("当前密码不对"));
                                    } else {
                                        target->showError(AccountClient::localizedErrorMessage(res.status));
                                    }
                                    return;
                                }
                                const uint32_t nextEpoch =
                                    res.cfgKeyEpoch > 0 ? res.cfgKeyEpoch : target->session_.cfgKeyEpoch;
                                target->session_.cfgWrapKey = wrapNew;
                                target->session_.cfgKeyEnvelope = envNew;
                                target->session_.cfgKeyEpoch = nextEpoch;
                                target->store_.updateConfigKeyState(target->session_.cachedCfgKey, wrapNew, envNew,
                                                                    nextEpoch);
                                target->currentInput_->clear();
                                target->newInput_->clear();
                                target->confirmInput_->clear();
                                emit target->passwordChanged(wrapNew, envNew, nextEpoch);
                                emit target->statusMessageRequested(tr("密码已修改"));
                                secureWipe(wrapNew);
                            });
                        secureWipe(authOld);
                        secureWipe(authNew);
                    },
                    Qt::QueuedConnection);
            }
        };

        auto *task = new DualWorker;
        task->target = self;
        task->oldBytes = std::move(oldUtf8);
        task->newBytes = std::move(newUtf8);
        task->kdfOld = oldKdf;
        task->kdfNew = newKdf;
        task->cachedKCfg = session_.cachedCfgKey;
        task->accountId = session_.accountId;
        task->epoch = session_.cfgKeyEpoch;
        task->setAutoDelete(true);
        QThreadPool::globalInstance()->start(task);
    });
}

// ==================== AccountLogoutDialog ====================

AccountLogoutDialog::AccountLogoutDialog(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("accountLogoutDialog"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    auto *title = new QLabel(tr("退出登录？"));
    title->setObjectName(QStringLiteral("sheetTitle"));
    layout->addWidget(title);

    auto *body = new QLabel(tr("退出后将停止云端配置同步，本机已保存的设备列表和设置保留不变。"));
    body->setObjectName(QStringLiteral("sheetBody"));
    body->setWordWrap(true);
    layout->addWidget(body);

    clearSecretsCheck_ = new QCheckBox(tr("同时清除同步到本地的凭据缓存"));
    clearSecretsCheck_->setObjectName(QStringLiteral("logoutClearSecrets"));
    layout->addWidget(clearSecretsCheck_);

    pskRetainedLabel_ = new QLabel(tr("已导入到核心的共享密钥会留在本机"));
    pskRetainedLabel_->setObjectName(QStringLiteral("logoutPskRetainedNotice"));
    pskRetainedLabel_->setProperty("role", "muted");
    pskRetainedLabel_->setWordWrap(true);
    pskRetainedLabel_->hide();
    layout->addWidget(pskRetainedLabel_);

    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(0, 6, 0, 0);
    actions->setSpacing(8);
    actions->addStretch(1);
    cancelBtn_ = new QPushButton(tr("取消"));
    cancelBtn_->setObjectName(QStringLiteral("logoutCancel"));
    actions->addWidget(cancelBtn_);
    confirmBtn_ = new QPushButton(tr("退出登录"));
    confirmBtn_->setObjectName(QStringLiteral("logoutConfirm"));
    confirmBtn_->setProperty("role", "danger");
    actions->addWidget(confirmBtn_);
    layout->addLayout(actions);

    connect(cancelBtn_, &QPushButton::clicked, this, &AccountLogoutDialog::canceled);
    connect(confirmBtn_, &QPushButton::clicked, this, [this] { emit confirmed(clearSecretsCheck_->isChecked()); });
}

void AccountLogoutDialog::reset(bool showClearSecretsOption, bool showPskRetainedNotice) {
    clearSecretsCheck_->setChecked(false);
    clearSecretsCheck_->setVisible(showClearSecretsOption);
    pskRetainedLabel_->setVisible(showClearSecretsOption && showPskRetainedNotice);
}

} // namespace ashdesk
