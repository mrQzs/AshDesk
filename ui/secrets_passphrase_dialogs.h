#pragma once

#include "account_client.h"
#include "account_session_store.h"
#include "e2ee_crypto.h"
#include "secrets_sync.h"

#include <QByteArray>
#include <QString>
#include <QWidget>
#include <cstdint>
#include <functional>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QTimer;

namespace ashdesk {

class SecretsSetupDialog final : public QWidget {
    Q_OBJECT
public:
    explicit SecretsSetupDialog(AccountClient &client, SecretsSyncEngine &syncEngine, QWidget *parent = nullptr);
    ~SecretsSetupDialog() override;

    void reset(const AccountSessionData &session, uint32_t priorClearedEpoch = 0);
    void applyTheme(const QColor &text, const QColor &muted, const QColor &dangerText, const QColor &goodText);
    void setSaveFilePicker(std::function<QString(const QString &suggestedName)> picker);
    void setClipboardClearDelayMs(int ms);
    QPushButton *cancelButton() const { return cancelBtn_; }

signals:
    void canceled();
    void setupCompleted(const QByteArray &secKey, uint32_t secKeyEpoch);
    void concurrentSetupDetected(uint32_t currentEpoch);
    void statusMessageRequested(const QString &text);

private:
    void advanceFromStep1();
    void saveRecoveryFile();
    void submitStep2();
    void setBusy(bool busy);
    void showError(QLabel *label, const QString &text);
    void clearRecoveryState();

    AccountClient &client_;
    SecretsSyncEngine &syncEngine_;
    AccountSessionData session_;
    uint32_t priorClearedEpoch_ = 0;
    bool busy_ = false;
    QString recoveryCode_;
    int clipboardClearDelayMs_ = 60000;
    std::function<QString(const QString &suggestedName)> saveFilePicker_;

    QStackedWidget *steps_ = nullptr;
    QLineEdit *passInput_ = nullptr;
    QLineEdit *confirmInput_ = nullptr;
    QPushButton *passEyeBtn_ = nullptr;
    QLabel *step1ErrorLabel_ = nullptr;
    QPushButton *cancelBtn_ = nullptr;
    QPushButton *nextBtn_ = nullptr;

    QLabel *recoveryCodeLabel_ = nullptr;
    QPushButton *copyBtn_ = nullptr;
    QPushButton *saveFileBtn_ = nullptr;
    QCheckBox *savedCheck_ = nullptr;
    QLabel *step2ErrorLabel_ = nullptr;
    QPushButton *backBtn_ = nullptr;
    QPushButton *finishBtn_ = nullptr;
    QTimer *clipboardClearTimer_ = nullptr;
};

class SecretsUnlockDialog final : public QWidget {
    Q_OBJECT
public:
    explicit SecretsUnlockDialog(QWidget *parent = nullptr);
    ~SecretsUnlockDialog() override;

    void reset(const AccountSessionData &session, const SecretsEnvelopeResponse &envelope, bool epochChanged,
               const QString &overrideNotice = {});
    void applyTheme(const QColor &dangerText, const QColor &mutedText);
    int failedAttempts() const { return failedAttempts_; }
    QPushButton *skipButton() const { return skipBtn_; }

signals:
    void unlocked(const QByteArray &secKey, uint32_t secKeyEpoch);
    void skipped();
    void useRecoveryRequested();
    void clearCloudRequested();

private:
    void submit();
    void startCooldown(int seconds);
    void updateCooldownUi();
    void setBusy(bool busy);
    void showError(const QString &text);

    AccountSessionData session_;
    SecretsEnvelopeResponse envelope_;
    bool epochChanged_ = false;
    bool busy_ = false;
    int failedAttempts_ = 0;
    uint32_t lastFailureEpoch_ = 0;
    QString lastFailureAccountId_;
    int cooldownRemainingSec_ = 0;
    QTimer *cooldownTimer_ = nullptr;

    QLabel *promptLabel_ = nullptr;
    QLineEdit *passInput_ = nullptr;
    QPushButton *passEyeBtn_ = nullptr;
    QLabel *errorLabel_ = nullptr;
    QPushButton *skipBtn_ = nullptr;
    QPushButton *unlockBtn_ = nullptr;
    QPushButton *useRecoveryBtn_ = nullptr;
    QPushButton *clearCloudBtn_ = nullptr;
};

class SecretsRecoveryResetDialog final : public QWidget {
    Q_OBJECT
public:
    explicit SecretsRecoveryResetDialog(AccountClient &client, SecretsSyncEngine &syncEngine,
                                        QWidget *parent = nullptr);
    ~SecretsRecoveryResetDialog() override;

    void reset(const AccountSessionData &session, const SecretsEnvelopeResponse &envelope);
    void applyTheme(const QColor &dangerText, const QColor &mutedText, const QColor &goodText);
    void setSaveFilePicker(std::function<QString(const QString &suggestedName)> picker);
    void setClipboardClearDelayMs(int ms);
    QPushButton *cancelButton() const { return step1CancelBtn_; }

signals:
    void canceled();
    void recoveryResetCompleted(const QByteArray &newSecKey, uint32_t newEpoch);
    void statusMessageRequested(const QString &text);

private:
    void verifyRecoveryCodeStep1();
    void advanceFromStep2();
    void saveRecoveryFile();
    void submitStep3();
    void setBusy(bool busy);
    void wipeSecrets();

    AccountClient &client_;
    SecretsSyncEngine &syncEngine_;
    AccountSessionData session_;
    SecretsEnvelopeResponse envelope_;
    QByteArray oldSecKey_;
    uint32_t oldEpoch_ = 0;
    QString newRecoveryCode_;
    bool busy_ = false;
    int clipboardClearDelayMs_ = 60000;
    std::function<QString(const QString &suggestedName)> saveFilePicker_;

    QStackedWidget *steps_ = nullptr;

    QLineEdit *recoveryInput_ = nullptr;
    QLabel *step1ErrorLabel_ = nullptr;
    QPushButton *step1CancelBtn_ = nullptr;
    QPushButton *step1VerifyBtn_ = nullptr;

    QLineEdit *newPassInput_ = nullptr;
    QLineEdit *confirmPassInput_ = nullptr;
    QLabel *step2ErrorLabel_ = nullptr;
    QPushButton *step2BackBtn_ = nullptr;
    QPushButton *step2NextBtn_ = nullptr;

    QLabel *newRecoveryCodeLabel_ = nullptr;
    QPushButton *copyNewCodeBtn_ = nullptr;
    QPushButton *saveNewCodeBtn_ = nullptr;
    QCheckBox *savedNewCodeCheck_ = nullptr;
    QLabel *step3ErrorLabel_ = nullptr;
    QPushButton *step3BackBtn_ = nullptr;
    QPushButton *step3FinishBtn_ = nullptr;
    QTimer *clipboardClearTimer_ = nullptr;
};

class SecretsClearConfirmDialog final : public QWidget {
    Q_OBJECT
public:
    explicit SecretsClearConfirmDialog(AccountClient &client, QWidget *parent = nullptr);
    ~SecretsClearConfirmDialog() override;

    void reset(const AccountSessionData &session);
    void applyTheme(const QColor &dangerText, const QColor &mutedText);
    QPushButton *cancelButton() const { return cancelBtn_; }

signals:
    void canceled();
    void cloudCleared();

private:
    void submit();
    void setBusy(bool busy);
    void showError(const QString &text);

    AccountClient &client_;
    AccountSessionData session_;
    uint32_t priorClearedEpoch_ = 0;
    bool busy_ = false;

    QLineEdit *passwordInput_ = nullptr;
    QLabel *errorLabel_ = nullptr;
    QPushButton *cancelBtn_ = nullptr;
    QPushButton *confirmBtn_ = nullptr;
};

class SecretsPskConflictDialog final : public QWidget {
    Q_OBJECT
public:
    explicit SecretsPskConflictDialog(QWidget *parent = nullptr);

    void reset(const QByteArray &localPskRaw, const QByteArray &cloudPskRaw, uint64_t remoteVersion);
    QPushButton *laterButton() const { return laterBtn_; }

signals:
    void keepLocalChosen(const QByteArray &localPskRaw, uint64_t remoteVersion);
    void useCloudChosen(const QByteArray &cloudPskRaw, uint64_t remoteVersion);
    void deferred();

private:
    QByteArray localPskRaw_;
    QByteArray cloudPskRaw_;
    uint64_t remoteVersion_ = 0;

    QPushButton *keepLocalBtn_ = nullptr;
    QPushButton *useCloudBtn_ = nullptr;
    QPushButton *laterBtn_ = nullptr;
};

} // namespace ashdesk
