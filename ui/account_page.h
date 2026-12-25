#pragma once

#include "account_client.h"
#include "account_session_store.h"
#include "desktop_options.h"
#include "sync_coordinator.h"

#include <QColor>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QUrl>
#include <QWidget>
#include <optional>

class QBoxLayout;
class QButtonGroup;
class QCheckBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QTimer;
class QVBoxLayout;

namespace ashdesk {

class GlassPanel;
class IconView;
class OtpSixInput;
class ToggleSwitch;

class AccountPage final : public QWidget {
    Q_OBJECT
public:
    explicit AccountPage(AccountClient &client, AccountSessionStore &store, QWidget *parent = nullptr);
    ~AccountPage() override;

    void setOptions(const DesktopOptions &options);
    void setSyncCoordinator(ISyncCoordinator *coordinator);
    ISyncCoordinator *syncCoordinator() const { return syncCoordinator_; }
    void notifyLogoutCleanup(bool clearSyncedSecrets);
    void setCurrentDeviceCode(const QString &code);
    void setNarrowMode(bool narrow);
    void applyTheme(const QColor &text, const QColor &muted, const QColor &accentText, const QColor &dangerText,
                    const QColor &warnText, const QColor &goodText, const QColor &line);

    void setSignedInSession(const AccountSessionData &session, bool fetchDevicesNow = true);
    void clearSignedInSession();
    void refreshKeystoreAvailability();
    void refreshSignedInDevices();

    bool isSignedIn() const { return session_.has_value(); }
    const std::optional<AccountSessionData> &currentSession() const { return session_; }

    void setLastSyncText(const QString &text);
    void setSyncBusy(bool busy);
    void showSyncError(const QString &text);
    void showSyncWarning(const QString &text);
    void showDeviceRemovedPassphraseHint(const QString &deviceName);
    void clearDeviceRemovedPassphraseHint();
    const QString &lastRemovedDeviceName() const { return lastRemovedDeviceName_; }
    void setPendingSyncConflicts(int count);
    void setSyncSecretsChecked(bool checked);
    QVBoxLayout *syncExtensionLayout() const { return syncExtensionLayout_; }

    static QString formatActiveTime(qint64 lastSeenMs, qint64 nowMs = 0);
    static QString maskEmail(const QString &email);
    static QString displayNameFromEmail(const QString &email);
    static bool isValidEmail(const QString &email);
    static bool isAllowedExternalLink(const QUrl &url);
    static QUrl resolveLegalLink(const QString &rawUrl, const QString &baseUrl, bool privacy);

signals:
    void sessionEstablished(const AccountSessionData &session, bool keepSignedIn);
    void sessionCleared();
    void openAccountServerSettingsRequested();
    void openExternalLinkRequested(const QUrl &url);
    void changePasswordRequested();
    void logoutRequested();
    void syncOptionChanged(const QString &category, bool enabled);
    void resolveSyncConflictsRequested();
    void changeSecretsPassphraseRequested();
    void statusMessageRequested(const QString &text);

private:
    void buildUi();
    void updateAuthFormState();
    void updateCodeCooldownText();
    void updateForgotCooldownText();
    void setAuthMode(bool registerMode);
    void showForgotStep(int step);
    void showAuthError(const QString &text, bool showSettingsLink = false);
    void clearAuthError();
    void showForgotError(const QString &text, bool showSettingsLink = false);
    void clearForgotError();
    void openLegalLink(bool privacy);

    void submitAuthForm();
    void requestAuthCode();
    void requestForgotCode();
    void verifyForgotCode();
    void commitForgotReset();
    void completeAuthSuccess(const AccountAuthResult &res, const QByteArray &cfgWrapKey, const QByteArray &kCfg,
                             bool keepSignedIn, const QByteArray &fallbackEnvelope = {});

    void rebuildDevicesList(const QList<AccountDeviceInfo> &devices);
    void handleRemoveDevice(const QString &deviceId, const QString &displayName, bool isCurrent);
    AccountDevicePayload currentDevicePayload();
    static QString localizedPlatformName(const QString &platform);
    static std::optional<QByteArray> tryOpenCfgKeyEnvelope(const QByteArray &cfgWrapKey, const QByteArray &envelope,
                                                           const QString &accountId, uint32_t cfgKeyEpoch,
                                                           const QString &email);

    AccountClient &client_;
    AccountSessionStore &store_;
    ISyncCoordinator *syncCoordinator_ = nullptr;
    DesktopOptions options_;
    QString currentDeviceCode_;
    QString lastRemovedDeviceName_;
    std::optional<AccountSessionData> session_;
    AccountMetaResult cachedMeta_;
    QString cachedMetaBaseUrl_;
    bool metaFetched_ = false;
    bool narrowMode_ = false;
    bool authBusy_ = false;
    bool forgotBusy_ = false;
    bool registerMode_ = false;
    int forgotStep_ = 0;
    int authCooldownSec_ = 0;
    int forgotCooldownSec_ = 0;
    QString forgotEmail_;
    QString forgotResetTicket_;
    QList<AccountDeviceInfo> devices_;

    QColor textColor_{QStringLiteral("#161B22")};
    QColor mutedColor_{QStringLiteral("#586272")};
    QColor accentTextColor_{QStringLiteral("#0063C7")};
    QColor dangerTextColor_{QStringLiteral("#B4232A")};
    QColor warnTextColor_{QStringLiteral("#8A5600")};
    QColor goodTextColor_{QStringLiteral("#137A48")};
    QColor lineColor_{0, 0, 0, 26};

    QStackedWidget *rootStack_ = nullptr;

    // Logged-out card
    GlassPanel *authCard_ = nullptr;
    QStackedWidget *authSubStack_ = nullptr;
    QButtonGroup *authModeGroup_ = nullptr;
    QPushButton *tabLogin_ = nullptr;
    QPushButton *tabRegister_ = nullptr;
    QLineEdit *emailInput_ = nullptr;
    QWidget *codeSection_ = nullptr;
    OtpSixInput *registerOtp_ = nullptr;
    QPushButton *sendCodeBtn_ = nullptr;
    QLabel *codeValidityHint_ = nullptr;
    QLineEdit *passwordInput_ = nullptr;
    QPushButton *passwordEyeBtn_ = nullptr;
    QWidget *loginUtilRow_ = nullptr;
    QCheckBox *keepSignedInCheck_ = nullptr;
    QPushButton *forgotLinkBtn_ = nullptr;
    QLabel *keystoreNoticeLabel_ = nullptr;
    QWidget *agreeRow_ = nullptr;
    QCheckBox *agreeTermsCheck_ = nullptr;
    QPushButton *termsLinkBtn_ = nullptr;
    QPushButton *privacyLinkBtn_ = nullptr;
    QLabel *agreeHintLabel_ = nullptr;
    QFrame *authErrorBanner_ = nullptr;
    QLabel *authErrorLabel_ = nullptr;
    QPushButton *authErrorSettingsBtn_ = nullptr;
    QPushButton *submitBtn_ = nullptr;
    QPushButton *serverSettingsBtn_ = nullptr;

    // Forgot-password wizard
    QWidget *forgotPage_ = nullptr;
    QPushButton *forgotBackBtn_ = nullptr;
    QFrame *forgotStepBars_[3]{};
    QStackedWidget *forgotStepStack_ = nullptr;
    QLineEdit *forgotEmailInput_ = nullptr;
    QPushButton *forgotSendCodeBtn_ = nullptr;
    QLabel *forgotTargetHint_ = nullptr;
    OtpSixInput *forgotOtp_ = nullptr;
    QPushButton *forgotResendBtn_ = nullptr;
    QPushButton *forgotVerifyBtn_ = nullptr;
    QFrame *forgotResetBanner_ = nullptr;
    QLabel *forgotResetBannerText_ = nullptr;
    QLineEdit *forgotNewPassInput_ = nullptr;
    QLineEdit *forgotConfirmPassInput_ = nullptr;
    QPushButton *forgotCommitBtn_ = nullptr;
    QFrame *forgotErrorBanner_ = nullptr;
    QLabel *forgotErrorLabel_ = nullptr;
    QPushButton *forgotErrorSettingsBtn_ = nullptr;

    // Logged-in dual-column page
    QWidget *loggedInPage_ = nullptr;
    QBoxLayout *columnsLayout_ = nullptr;
    GlassPanel *profileCard_ = nullptr;
    QBoxLayout *profileInnerLayout_ = nullptr;
    QLabel *avatarBadge_ = nullptr;
    QLabel *displayNameLabel_ = nullptr;
    QLabel *emailLabel_ = nullptr;
    QLabel *serverSummaryLabel_ = nullptr;
    QPushButton *changePasswordBtn_ = nullptr;
    QPushButton *logoutBtn_ = nullptr;
    QPushButton *loggedInServerSettingsBtn_ = nullptr;

    GlassPanel *syncCard_ = nullptr;
    QPushButton *syncNowBtn_ = nullptr;
    ToggleSwitch *syncAutoToggle_ = nullptr;
    QLabel *syncStatusLabel_ = nullptr;
    QLabel *syncErrorLabel_ = nullptr;
    QFrame *syncWarningBanner_ = nullptr;
    QLabel *syncWarningLabel_ = nullptr;
    QFrame *removedSecretsHintBanner_ = nullptr;
    QLabel *removedSecretsHintLabel_ = nullptr;
    QPushButton *removedSecretsHintBtn_ = nullptr;
    QPushButton *removedSecretsDismissBtn_ = nullptr;
    QFrame *syncConflictBanner_ = nullptr;
    QLabel *syncConflictLabel_ = nullptr;
    QPushButton *syncConflictResolveBtn_ = nullptr;
    QFrame *e2eeNoteFrame_ = nullptr;
    IconView *e2eeLockIcon_ = nullptr;
    QLabel *e2eeNoteLabel_ = nullptr;
    ToggleSwitch *syncDevicesToggle_ = nullptr;
    ToggleSwitch *syncBasicToggle_ = nullptr;
    ToggleSwitch *syncAdvancedToggle_ = nullptr;
    ToggleSwitch *syncSecretsToggle_ = nullptr;
    QVBoxLayout *syncExtensionLayout_ = nullptr;

    GlassPanel *devicesCard_ = nullptr;
    QLabel *devicesCountLabel_ = nullptr;
    QPushButton *refreshDevicesBtn_ = nullptr;
    QLabel *devicesSubtitleLabel_ = nullptr;
    QLabel *devicesErrorLabel_ = nullptr;
    QWidget *devicesListHost_ = nullptr;
    QVBoxLayout *devicesListLayout_ = nullptr;

    QTimer *authCooldownTimer_ = nullptr;
    QTimer *forgotCooldownTimer_ = nullptr;
};

class AccountChangePasswordDialog final : public QWidget {
    Q_OBJECT
public:
    explicit AccountChangePasswordDialog(AccountClient &client, AccountSessionStore &store,
                                         QWidget *parent = nullptr);
    ~AccountChangePasswordDialog() override;

    void reset(const AccountSessionData &session);
    void applyTheme(const QColor &dangerText, const QColor &mutedText);
    QPushButton *cancelButton() const { return cancelBtn_; }

signals:
    void canceled();
    void passwordChanged(const QByteArray &cfgWrapKey, const QByteArray &cfgKeyEnvelope, uint32_t cfgKeyEpoch);
    void statusMessageRequested(const QString &text);

private:
    void submit();
    void setBusy(bool busy);
    void showError(const QString &text);

    AccountClient &client_;
    AccountSessionStore &store_;
    AccountSessionData session_;
    bool busy_ = false;

    QLineEdit *currentInput_ = nullptr;
    QLineEdit *newInput_ = nullptr;
    QLineEdit *confirmInput_ = nullptr;
    QLabel *noteLabel_ = nullptr;
    QLabel *errorLabel_ = nullptr;
    QPushButton *cancelBtn_ = nullptr;
    QPushButton *submitBtn_ = nullptr;
};

class AccountLogoutDialog final : public QWidget {
    Q_OBJECT
public:
    explicit AccountLogoutDialog(QWidget *parent = nullptr);

    void reset(bool showClearSecretsOption = true, bool showPskRetainedNotice = false);
    QPushButton *cancelButton() const { return cancelBtn_; }

signals:
    void canceled();
    void confirmed(bool clearSyncedSecrets);

private:
    QCheckBox *clearSecretsCheck_ = nullptr;
    QLabel *pskRetainedLabel_ = nullptr;
    QPushButton *cancelBtn_ = nullptr;
    QPushButton *confirmBtn_ = nullptr;
};

} // namespace ashdesk
