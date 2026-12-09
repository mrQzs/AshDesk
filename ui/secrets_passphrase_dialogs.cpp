#include "secrets_passphrase_dialogs.h"

#include <QCheckBox>
#include <QClipboard>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPointer>
#include <QPushButton>
#include <QRandomGenerator>
#include <QStackedWidget>
#include <QThreadPool>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

namespace ashdesk {

namespace {

constexpr int kPassphraseMinLen = 10;
constexpr int kPassphraseMaxLen = 128;

QByteArray random32Bytes() {
    QByteArray out(32, Qt::Uninitialized);
    auto *rng = QRandomGenerator::system();
    for (int i = 0; i < 32; i += 4) {
        const quint32 w = rng->generate();
        out[i] = static_cast<char>(w & 0xFFu);
        out[i + 1] = static_cast<char>((w >> 8) & 0xFFu);
        out[i + 2] = static_cast<char>((w >> 16) & 0xFFu);
        out[i + 3] = static_cast<char>((w >> 24) & 0xFFu);
    }
    return out;
}

PreloginKdfParams makeDefaultSecretsKdf() {
    PreloginKdfParams kdf;
    kdf.alg = KdfAlgorithm::Argon2id;
    kdf.salt = random32Bytes().left(16);
    kdf.memoryKib = 65536;
    kdf.iterations = 3;
    kdf.parallelism = 1;
    return kdf;
}

QByteArray makeEntropyOrPassBytes(const QString &s) { return s.toUtf8(); }

QPushButton *makeEyeButton(QLineEdit *edit, const QString &objName, const QString &accName) {
    auto *btn = new QPushButton(QStringLiteral("👁"));
    btn->setObjectName(objName);
    btn->setCheckable(true);
    btn->setFixedSize(32, 32);
    btn->setAccessibleName(accName);
    QObject::connect(btn, &QPushButton::toggled, edit, [edit](bool show) {
        edit->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password);
    });
    return btn;
}

} // namespace

// ==================== SecretsSetupDialog ====================

SecretsSetupDialog::SecretsSetupDialog(AccountClient &client, SecretsSyncEngine &syncEngine, QWidget *parent)
    : QWidget(parent), client_(client), syncEngine_(syncEngine) {
    setObjectName(QStringLiteral("secretsSetupDialog"));
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(10);

    steps_ = new QStackedWidget;
    root->addWidget(steps_);

    // Step 1: Passphrase entry
    auto *step1 = new QWidget;
    auto *s1 = new QVBoxLayout(step1);
    s1->setContentsMargins(0, 0, 0, 0);
    s1->setSpacing(10);

    auto *title1 = new QLabel(tr("设置密码与密钥的同步口令"));
    title1->setObjectName(QStringLiteral("sheetTitle"));
    s1->addWidget(title1);

    auto *promiseFrame = new QFrame;
    promiseFrame->setObjectName(QStringLiteral("secSetupPromiseFrame"));
    promiseFrame->setProperty("tone", "good");
    auto *promiseLayout = new QVBoxLayout(promiseFrame);
    promiseLayout->setContentsMargins(10, 8, 10, 8);
    auto *promiseLabel =
        new QLabel(tr("同步口令只留在本机和您的脑海里，AshDesk 服务器和客服永远无法找回。"));
    promiseLabel->setObjectName(QStringLiteral("secSetupPromiseText"));
    promiseLabel->setWordWrap(true);
    promiseLayout->addWidget(promiseLabel);
    s1->addWidget(promiseFrame);

    auto *ruleLabel = new QLabel(tr("口令长度 10–128 位，且不能和账号登录密码相同。"));
    ruleLabel->setProperty("role", "muted");
    ruleLabel->setWordWrap(true);
    s1->addWidget(ruleLabel);

    auto *passRow = new QHBoxLayout;
    passRow->setSpacing(6);
    passInput_ = new QLineEdit;
    passInput_->setObjectName(QStringLiteral("secSetupPass"));
    passInput_->setEchoMode(QLineEdit::Password);
    passInput_->setPlaceholderText(tr("输入同步口令（10–128 位）"));
    passEyeBtn_ = makeEyeButton(passInput_, QStringLiteral("secSetupPassEye"), tr("显示或隐藏同步口令"));
    passRow->addWidget(passInput_, 1);
    passRow->addWidget(passEyeBtn_);
    s1->addLayout(passRow);

    confirmInput_ = new QLineEdit;
    confirmInput_->setObjectName(QStringLiteral("secSetupConfirm"));
    confirmInput_->setEchoMode(QLineEdit::Password);
    confirmInput_->setPlaceholderText(tr("再次输入同步口令"));
    s1->addWidget(confirmInput_);

    step1ErrorLabel_ = new QLabel;
    step1ErrorLabel_->setObjectName(QStringLiteral("secSetupError"));
    step1ErrorLabel_->setProperty("role", "fieldError");
    step1ErrorLabel_->setWordWrap(true);
    step1ErrorLabel_->hide();
    s1->addWidget(step1ErrorLabel_);

    auto *s1Btns = new QHBoxLayout;
    s1Btns->addStretch(1);
    cancelBtn_ = new QPushButton(tr("取消"));
    cancelBtn_->setObjectName(QStringLiteral("secSetupCancel"));
    nextBtn_ = new QPushButton(tr("下一步"));
    nextBtn_->setObjectName(QStringLiteral("secSetupNext"));
    nextBtn_->setProperty("role", "primary");
    s1Btns->addWidget(cancelBtn_);
    s1Btns->addWidget(nextBtn_);
    s1->addLayout(s1Btns);
    steps_->addWidget(step1);

    // Step 2: 16-char Recovery code backup
    auto *step2 = new QWidget;
    auto *s2 = new QVBoxLayout(step2);
    s2->setContentsMargins(0, 0, 0, 0);
    s2->setSpacing(10);

    auto *title2 = new QLabel(tr("保存你的 16 位恢复码"));
    title2->setObjectName(QStringLiteral("sheetTitle"));
    s2->addWidget(title2);

    auto *sub2 = new QLabel(tr("如果以后忘了同步口令，只能靠这组 16 位恢复码重设。请现在保存好。"));
    sub2->setProperty("role", "muted");
    sub2->setWordWrap(true);
    s2->addWidget(sub2);

    recoveryCodeLabel_ = new QLabel;
    recoveryCodeLabel_->setObjectName(QStringLiteral("secSetupRecoveryCode"));
    recoveryCodeLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    recoveryCodeLabel_->setStyleSheet(
        QStringLiteral("font-family: monospace; font-size: 16px; font-weight: 600; padding: 10px;"));
    recoveryCodeLabel_->setAlignment(Qt::AlignCenter);
    s2->addWidget(recoveryCodeLabel_);

    auto *exportRow = new QHBoxLayout;
    exportRow->setSpacing(8);
    copyBtn_ = new QPushButton(tr("复制恢复码"));
    copyBtn_->setObjectName(QStringLiteral("secSetupCopyCode"));
    saveFileBtn_ = new QPushButton(tr("存成文本文件…"));
    saveFileBtn_->setObjectName(QStringLiteral("secSetupSaveFile"));
    exportRow->addWidget(copyBtn_);
    exportRow->addWidget(saveFileBtn_);
    exportRow->addStretch(1);
    s2->addLayout(exportRow);

    auto *plainFileWarn = new QLabel(tr("恢复码以明文保存在文件里，请存放到安全的位置，用完后可删除。"));
    plainFileWarn->setProperty("role", "muted");
    plainFileWarn->setWordWrap(true);
    s2->addWidget(plainFileWarn);

    savedCheck_ = new QCheckBox(tr("我已经存好了，知道忘了口令又没恢复码时无法找回"));
    savedCheck_->setObjectName(QStringLiteral("secSetupSavedCheck"));
    s2->addWidget(savedCheck_);

    step2ErrorLabel_ = new QLabel;
    step2ErrorLabel_->setObjectName(QStringLiteral("secSetupStep2Error"));
    step2ErrorLabel_->setProperty("role", "fieldError");
    step2ErrorLabel_->setWordWrap(true);
    step2ErrorLabel_->hide();
    s2->addWidget(step2ErrorLabel_);

    auto *s2Btns = new QHBoxLayout;
    backBtn_ = new QPushButton(tr("上一步"));
    backBtn_->setObjectName(QStringLiteral("secSetupBack"));
    s2Btns->addWidget(backBtn_);
    s2Btns->addStretch(1);
    finishBtn_ = new QPushButton(tr("完成并启用同步"));
    finishBtn_->setObjectName(QStringLiteral("secSetupFinish"));
    finishBtn_->setProperty("role", "primary");
    finishBtn_->setEnabled(false);
    s2Btns->addWidget(finishBtn_);
    s2->addLayout(s2Btns);
    steps_->addWidget(step2);

    clipboardClearTimer_ = new QTimer(this);
    clipboardClearTimer_->setSingleShot(true);
    connect(clipboardClearTimer_, &QTimer::timeout, this, [this] {
        if (QClipboard *cb = QGuiApplication::clipboard(); cb && !recoveryCode_.isEmpty() && cb->text() == recoveryCode_) {
            cb->clear();
        }
    });

    connect(cancelBtn_, &QPushButton::clicked, this, [this] {
        clearRecoveryState();
        emit canceled();
    });
    connect(nextBtn_, &QPushButton::clicked, this, &SecretsSetupDialog::advanceFromStep1);
    connect(backBtn_, &QPushButton::clicked, this, [this] {
        if (busy_) return;
        clearRecoveryState();
        steps_->setCurrentIndex(0);
    });
    connect(copyBtn_, &QPushButton::clicked, this, [this] {
        if (recoveryCode_.isEmpty()) return;
        if (QClipboard *cb = QGuiApplication::clipboard()) {
            cb->setText(recoveryCode_);
            clipboardClearTimer_->start(std::max(100, clipboardClearDelayMs_));
        }
        emit statusMessageRequested(tr("已复制恢复码（60 秒后自动清空剪贴板）"));
    });
    connect(saveFileBtn_, &QPushButton::clicked, this, &SecretsSetupDialog::saveRecoveryFile);
    connect(savedCheck_, &QCheckBox::toggled, this, [this](bool on) {
        finishBtn_->setEnabled(on && !busy_);
    });
    connect(finishBtn_, &QPushButton::clicked, this, &SecretsSetupDialog::submitStep2);
}

SecretsSetupDialog::~SecretsSetupDialog() {
    clearRecoveryState();
    session_.wipe();
}

void SecretsSetupDialog::reset(const AccountSessionData &session, uint32_t priorClearedEpoch) {
    clearRecoveryState();
    session_ = session;
    priorClearedEpoch_ = priorClearedEpoch;
    setBusy(false);
    steps_->setCurrentIndex(0);
    passInput_->clear();
    confirmInput_->clear();
    passEyeBtn_->setChecked(false);
    step1ErrorLabel_->hide();
    step2ErrorLabel_->hide();
    savedCheck_->setChecked(false);
    finishBtn_->setEnabled(false);
}

void SecretsSetupDialog::applyTheme(const QColor &, const QColor &, const QColor &dangerText, const QColor &) {
    const QString errStyle = QStringLiteral("color: %1;").arg(dangerText.name());
    step1ErrorLabel_->setStyleSheet(errStyle);
    step2ErrorLabel_->setStyleSheet(errStyle);
}

void SecretsSetupDialog::setSaveFilePicker(std::function<QString(const QString &suggestedName)> picker) {
    saveFilePicker_ = std::move(picker);
}

void SecretsSetupDialog::setClipboardClearDelayMs(int ms) { clipboardClearDelayMs_ = std::max(100, ms); }

void SecretsSetupDialog::clearRecoveryState() {
    if (clipboardClearTimer_) clipboardClearTimer_->stop();
    if (!recoveryCode_.isEmpty()) {
        if (QClipboard *cb = QGuiApplication::clipboard(); cb && cb->text() == recoveryCode_) {
            cb->clear();
        }
    }
    recoveryCode_.clear();
    if (recoveryCodeLabel_) recoveryCodeLabel_->clear();
}

void SecretsSetupDialog::setBusy(bool busy) {
    busy_ = busy;
    passInput_->setEnabled(!busy);
    confirmInput_->setEnabled(!busy);
    cancelBtn_->setEnabled(!busy);
    nextBtn_->setEnabled(!busy);
    backBtn_->setEnabled(!busy);
    copyBtn_->setEnabled(!busy);
    saveFileBtn_->setEnabled(!busy);
    savedCheck_->setEnabled(!busy);
    finishBtn_->setEnabled(!busy && savedCheck_->isChecked());
}

void SecretsSetupDialog::showError(QLabel *label, const QString &text) {
    label->setText(text);
    label->setVisible(!text.isEmpty());
}

void SecretsSetupDialog::advanceFromStep1() {
    if (busy_) return;
    step1ErrorLabel_->hide();
    const QString p1 = passInput_->text();
    const QString p2 = confirmInput_->text();
    if (p1.size() < kPassphraseMinLen) {
        showError(step1ErrorLabel_, tr("同步口令至少需要 10 位"));
        return;
    }
    if (p1.size() > kPassphraseMaxLen) {
        showError(step1ErrorLabel_, tr("同步口令不能超过 128 位"));
        return;
    }
    if (p1 != p2) {
        showError(step1ErrorLabel_, tr("两次输入的同步口令不一致"));
        return;
    }

    setBusy(true);
    QByteArray passBytes = p1.toUtf8();
    const QByteArray cfgEnv = session_.cfgKeyEnvelope;
    const QString acctId = session_.accountId;
    const uint32_t cfgEpoch = session_.cfgKeyEpoch;
    const QString email = session_.email;

    QPointer<SecretsSetupDialog> self(this);
    QThreadPool::globalInstance()->start([this, self, passBytes, cfgEnv, acctId, cfgEpoch, email]() mutable {
        bool matchesAccountPass = false;
        if (!cfgEnv.isEmpty() && !acctId.isEmpty() && cfgEpoch > 0) {
            matchesAccountPass =
                decryptCfgEnvelopeWithPassword(passBytes, cfgEnv, acctId, cfgEpoch, email).has_value();
        }
        secureWipe(passBytes);
        QMetaObject::invokeMethod(
            self,
            [this, self, matchesAccountPass] {
                if (!self) return;
                setBusy(false);
                if (matchesAccountPass) {
                    showError(step1ErrorLabel_, tr("同步口令不能和账号密码相同"));
                    return;
                }
                recoveryCode_ = generateRecoveryCode();
                recoveryCodeLabel_->setText(recoveryCode_);
                savedCheck_->setChecked(false);
                finishBtn_->setEnabled(false);
                step2ErrorLabel_->hide();
                steps_->setCurrentIndex(1);
            },
            Qt::QueuedConnection);
    });
}

void SecretsSetupDialog::saveRecoveryFile() {
    if (recoveryCode_.isEmpty()) return;
    const QString suggested = QStringLiteral("AshDesk-Recovery-Code.txt");
    const QString path = saveFilePicker_
                             ? saveFilePicker_(suggested)
                             : QFileDialog::getSaveFileName(this, tr("保存恢复码"), suggested,
                                                            tr("文本文件 (*.txt);;所有文件 (*)"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        showError(step2ErrorLabel_, tr("无法写入恢复码文件"));
        return;
    }
    const QString content =
        tr("AshDesk 同步恢复码（明文保存，请妥善保管，用完后可删除）\n账号：%1\n恢复码：%2\n")
            .arg(session_.email, recoveryCode_);
    f.write(content.toUtf8());
    f.close();
    emit statusMessageRequested(tr("已保存恢复码文件"));
}

void SecretsSetupDialog::submitStep2() {
    if (busy_ || !savedCheck_->isChecked()) return;
    step2ErrorLabel_->hide();
    const std::optional<QByteArray> recEntropy = normalizeRecoveryCode(recoveryCode_);
    if (!recEntropy.has_value()) {
        showError(step2ErrorLabel_, tr("恢复码无效，请返回重试"));
        return;
    }

    setBusy(true);
    QByteArray passBytes = makeEntropyOrPassBytes(passInput_->text());
    QByteArray recBytes = *recEntropy;
    const QString acctId = session_.accountId;

    const uint32_t expectedOldEpoch = priorClearedEpoch_;
    const uint32_t targetEpoch = expectedOldEpoch + 1u;

    QPointer<SecretsSetupDialog> self(this);
    QThreadPool::globalInstance()->start([this, self, passBytes, recBytes, acctId, expectedOldEpoch, targetEpoch]() mutable {
        const PreloginKdfParams kdf = makeDefaultSecretsKdf();
        QByteArray secKey = random32Bytes();
        const QByteArray passEnv =
            sealSecretsEnvelope(passBytes, kdf, secKey, acctId, targetEpoch, kSecEnvelopeSlotPassphrase);
        const QByteArray recEnv =
            sealSecretsEnvelope(recBytes, kdf, secKey, acctId, targetEpoch, kSecEnvelopeSlotRecovery);
        const QByteArray verifier = computeSecProofVerifier(secKey);

        secureWipe(passBytes);
        secureWipe(recBytes);

        QMetaObject::invokeMethod(
            self,
            [this, self, kdf, secKey, passEnv, recEnv, verifier, expectedOldEpoch, targetEpoch]() mutable {
                if (!self) {
                    secureWipe(secKey);
                    return;
                }
                SecretsEnvelopePutRequest req;
                req.secKeyEpoch = targetEpoch;
                req.expectedOldEpoch = expectedOldEpoch;
                req.kdf = kdf;
                req.passphraseEnvelope = passEnv;
                req.recoveryEnvelope = recEnv;
                req.newSecProofVerifier = verifier;

                client_.putSecretsEnvelope(req, [this, self, secKey, targetEpoch](const SecretsEnvelopePutResult &res) mutable {
                    if (!self) {
                        secureWipe(secKey);
                        return;
                    }
                    setBusy(false);
                    if (res.epochMismatch) {
                        secureWipe(secKey);
                        clearRecoveryState();
                        passInput_->clear();
                        confirmInput_->clear();
                        emit concurrentSetupDetected(res.currentSecKeyEpoch);
                        return;
                    }
                    if (!res.status.ok) {
                        secureWipe(secKey);
                        showError(step2ErrorLabel_, AccountClient::localizedErrorMessage(res.status));
                        return;
                    }
                    const uint32_t finalEpoch = res.secKeyEpoch > 0 ? res.secKeyEpoch : targetEpoch;
                    clearRecoveryState();
                    passInput_->clear();
                    confirmInput_->clear();
                    emit setupCompleted(secKey, finalEpoch);
                    secureWipe(secKey);
                });
            },
            Qt::QueuedConnection);
    });
}

// ==================== SecretsUnlockDialog ====================

SecretsUnlockDialog::SecretsUnlockDialog(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("secretsUnlockDialog"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    auto *title = new QLabel(tr("解锁密码与密钥同步"));
    title->setObjectName(QStringLiteral("sheetTitle"));
    layout->addWidget(title);

    promptLabel_ = new QLabel;
    promptLabel_->setObjectName(QStringLiteral("secUnlockPrompt"));
    promptLabel_->setProperty("role", "sheetBody");
    promptLabel_->setWordWrap(true);
    layout->addWidget(promptLabel_);

    auto *passRow = new QHBoxLayout;
    passRow->setSpacing(6);
    passInput_ = new QLineEdit;
    passInput_->setObjectName(QStringLiteral("secUnlockPass"));
    passInput_->setEchoMode(QLineEdit::Password);
    passInput_->setPlaceholderText(tr("输入同步口令"));
    passEyeBtn_ = makeEyeButton(passInput_, QStringLiteral("secUnlockPassEye"), tr("显示或隐藏同步口令"));
    passRow->addWidget(passInput_, 1);
    passRow->addWidget(passEyeBtn_);
    layout->addLayout(passRow);

    errorLabel_ = new QLabel;
    errorLabel_->setObjectName(QStringLiteral("secUnlockError"));
    errorLabel_->setProperty("role", "fieldError");
    errorLabel_->setWordWrap(true);
    errorLabel_->hide();
    layout->addWidget(errorLabel_);

    auto *linksRow = new QHBoxLayout;
    useRecoveryBtn_ = new QPushButton(tr("忘了口令？用恢复码重设"));
    useRecoveryBtn_->setObjectName(QStringLiteral("secUnlockUseRecovery"));
    useRecoveryBtn_->setProperty("role", "link");
    clearCloudBtn_ = new QPushButton(tr("清空云端的密码与密钥"));
    clearCloudBtn_->setObjectName(QStringLiteral("secUnlockClearCloud"));
    clearCloudBtn_->setProperty("role", "link");
    linksRow->addWidget(useRecoveryBtn_);
    linksRow->addStretch(1);
    linksRow->addWidget(clearCloudBtn_);
    layout->addLayout(linksRow);

    auto *btns = new QHBoxLayout;
    btns->addStretch(1);
    skipBtn_ = new QPushButton(tr("跳过"));
    skipBtn_->setObjectName(QStringLiteral("secUnlockSkip"));
    unlockBtn_ = new QPushButton(tr("解锁并同步"));
    unlockBtn_->setObjectName(QStringLiteral("secUnlockSubmit"));
    unlockBtn_->setProperty("role", "primary");
    btns->addWidget(skipBtn_);
    btns->addWidget(unlockBtn_);
    layout->addLayout(btns);

    cooldownTimer_ = new QTimer(this);
    cooldownTimer_->setInterval(1000);
    connect(cooldownTimer_, &QTimer::timeout, this, [this] {
        if (cooldownRemainingSec_ > 0) --cooldownRemainingSec_;
        if (cooldownRemainingSec_ <= 0) {
            cooldownTimer_->stop();
            errorLabel_->hide();
        }
        updateCooldownUi();
    });

    connect(skipBtn_, &QPushButton::clicked, this, &SecretsUnlockDialog::skipped);
    connect(unlockBtn_, &QPushButton::clicked, this, &SecretsUnlockDialog::submit);
    connect(passInput_, &QLineEdit::returnPressed, this, &SecretsUnlockDialog::submit);
    connect(useRecoveryBtn_, &QPushButton::clicked, this, &SecretsUnlockDialog::useRecoveryRequested);
    connect(clearCloudBtn_, &QPushButton::clicked, this, &SecretsUnlockDialog::clearCloudRequested);
}

SecretsUnlockDialog::~SecretsUnlockDialog() { session_.wipe(); }

void SecretsUnlockDialog::reset(const AccountSessionData &session, const SecretsEnvelopeResponse &envelope,
                                bool epochChanged, const QString &overrideNotice) {
    if (lastFailureAccountId_ != session.accountId || lastFailureEpoch_ != envelope.secKeyEpoch) {
        failedAttempts_ = 0;
        cooldownRemainingSec_ = 0;
        cooldownTimer_->stop();
        lastFailureAccountId_ = session.accountId;
        lastFailureEpoch_ = envelope.secKeyEpoch;
    }
    session_ = session;
    envelope_ = envelope;
    epochChanged_ = epochChanged;
    busy_ = false;
    passInput_->clear();
    passEyeBtn_->setChecked(false);
    errorLabel_->hide();
    if (!overrideNotice.isEmpty()) {
        promptLabel_->setText(overrideNotice);
    } else if (epochChanged_) {
        promptLabel_->setText(tr("另一台电脑更新了同步口令，请重新输入"));
    } else {
        promptLabel_->setText(tr("这台电脑第一次同步密码与密钥，请输入同步口令解锁"));
    }
    updateCooldownUi();
}

void SecretsUnlockDialog::applyTheme(const QColor &dangerText, const QColor &) {
    errorLabel_->setStyleSheet(QStringLiteral("color: %1;").arg(dangerText.name()));
}

void SecretsUnlockDialog::startCooldown(int seconds) {
    cooldownRemainingSec_ = std::max(1, seconds);
    cooldownTimer_->start();
    updateCooldownUi();
}

void SecretsUnlockDialog::updateCooldownUi() {
    const bool lockedOut = cooldownRemainingSec_ > 0;
    passInput_->setEnabled(!busy_ && !lockedOut);
    unlockBtn_->setEnabled(!busy_ && !lockedOut);
    skipBtn_->setEnabled(!busy_);
    useRecoveryBtn_->setEnabled(!busy_);
    clearCloudBtn_->setEnabled(!busy_);
    if (lockedOut) {
        showError(tr("同步口令输错次数过多，请 %1 秒后再试").arg(cooldownRemainingSec_));
    }
}

void SecretsUnlockDialog::setBusy(bool busy) {
    busy_ = busy;
    updateCooldownUi();
}

void SecretsUnlockDialog::showError(const QString &text) {
    errorLabel_->setText(text);
    errorLabel_->setVisible(!text.isEmpty());
}

void SecretsUnlockDialog::submit() {
    if (busy_ || cooldownRemainingSec_ > 0) return;
    const QString pass = passInput_->text();
    if (pass.isEmpty()) {
        showError(tr("请输入同步口令"));
        return;
    }
    errorLabel_->hide();
    setBusy(true);

    QByteArray passBytes = pass.toUtf8();
    const QByteArray envBytes = envelope_.passphraseEnvelope;
    const QString acctId = session_.accountId;
    const uint32_t epoch = envelope_.secKeyEpoch;

    QPointer<SecretsUnlockDialog> self(this);
    QThreadPool::globalInstance()->start([this, self, passBytes, envBytes, acctId, epoch]() mutable {
        std::optional<QByteArray> opened =
            openSecretsEnvelope(passBytes, envBytes, acctId, epoch, kSecEnvelopeSlotPassphrase);
        secureWipe(passBytes);

        QMetaObject::invokeMethod(
            self,
            [this, self, opened = std::move(opened), epoch]() mutable {
                if (!self) {
                    if (opened) secureWipe(*opened);
                    return;
                }
                setBusy(false);
                if (!opened.has_value() || opened->size() != 32) {
                    if (opened) secureWipe(*opened);
                    ++failedAttempts_;
                    if (failedAttempts_ >= 5) {
                        const int sec = (failedAttempts_ == 5) ? 10 : (failedAttempts_ == 6 ? 30 : 60);
                        startCooldown(sec);
                    } else {
                        showError(tr("同步口令不对"));
                    }
                    return;
                }
                failedAttempts_ = 0;
                passInput_->clear();
                emit unlocked(*opened, epoch);
                secureWipe(*opened);
            },
            Qt::QueuedConnection);
    });
}

// ==================== SecretsRecoveryResetDialog ====================

SecretsRecoveryResetDialog::SecretsRecoveryResetDialog(AccountClient &client, SecretsSyncEngine &syncEngine,
                                                       QWidget *parent)
    : QWidget(parent), client_(client), syncEngine_(syncEngine) {
    setObjectName(QStringLiteral("secretsRecoveryResetDialog"));
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(10);

    steps_ = new QStackedWidget;
    root->addWidget(steps_);

    // Step 1: Enter 16-char recovery code
    auto *s1Page = new QWidget;
    auto *s1 = new QVBoxLayout(s1Page);
    s1->setContentsMargins(0, 0, 0, 0);
    s1->setSpacing(10);
    auto *t1 = new QLabel(tr("用恢复码重设同步口令"));
    t1->setObjectName(QStringLiteral("sheetTitle"));
    s1->addWidget(t1);
    auto *h1 = new QLabel(tr("输入 16 位恢复码（例如 XXXX-XXXX-XXXX-XXXX，大小写、连字符和空格均可）"));
    h1->setProperty("role", "muted");
    h1->setWordWrap(true);
    s1->addWidget(h1);
    recoveryInput_ = new QLineEdit;
    recoveryInput_->setObjectName(QStringLiteral("secRecoveryInput"));
    recoveryInput_->setPlaceholderText(QStringLiteral("XXXX-XXXX-XXXX-XXXX"));
    s1->addWidget(recoveryInput_);
    step1ErrorLabel_ = new QLabel;
    step1ErrorLabel_->setObjectName(QStringLiteral("secRecoveryStep1Error"));
    step1ErrorLabel_->setProperty("role", "fieldError");
    step1ErrorLabel_->setWordWrap(true);
    step1ErrorLabel_->hide();
    s1->addWidget(step1ErrorLabel_);
    auto *b1 = new QHBoxLayout;
    b1->addStretch(1);
    step1CancelBtn_ = new QPushButton(tr("取消"));
    step1CancelBtn_->setObjectName(QStringLiteral("secRecoveryCancel"));
    step1VerifyBtn_ = new QPushButton(tr("验证恢复码"));
    step1VerifyBtn_->setObjectName(QStringLiteral("secRecoveryVerify"));
    step1VerifyBtn_->setProperty("role", "primary");
    b1->addWidget(step1CancelBtn_);
    b1->addWidget(step1VerifyBtn_);
    s1->addLayout(b1);
    steps_->addWidget(s1Page);

    // Step 2: Set new passphrase
    auto *s2Page = new QWidget;
    auto *s2 = new QVBoxLayout(s2Page);
    s2->setContentsMargins(0, 0, 0, 0);
    s2->setSpacing(10);
    auto *t2 = new QLabel(tr("设置新的同步口令"));
    t2->setObjectName(QStringLiteral("sheetTitle"));
    s2->addWidget(t2);
    auto *h2 = new QLabel(tr("口令长度 10–128 位，且不能和账号登录密码相同。"));
    h2->setProperty("role", "muted");
    h2->setWordWrap(true);
    s2->addWidget(h2);
    newPassInput_ = new QLineEdit;
    newPassInput_->setObjectName(QStringLiteral("secRecoveryNewPass"));
    newPassInput_->setEchoMode(QLineEdit::Password);
    newPassInput_->setPlaceholderText(tr("输入新的同步口令（10–128 位）"));
    s2->addWidget(newPassInput_);
    confirmPassInput_ = new QLineEdit;
    confirmPassInput_->setObjectName(QStringLiteral("secRecoveryConfirmPass"));
    confirmPassInput_->setEchoMode(QLineEdit::Password);
    confirmPassInput_->setPlaceholderText(tr("再次输入新的同步口令"));
    s2->addWidget(confirmPassInput_);
    step2ErrorLabel_ = new QLabel;
    step2ErrorLabel_->setObjectName(QStringLiteral("secRecoveryStep2Error"));
    step2ErrorLabel_->setProperty("role", "fieldError");
    step2ErrorLabel_->setWordWrap(true);
    step2ErrorLabel_->hide();
    s2->addWidget(step2ErrorLabel_);
    auto *b2 = new QHBoxLayout;
    step2BackBtn_ = new QPushButton(tr("上一步"));
    step2BackBtn_->setObjectName(QStringLiteral("secRecoveryStep2Back"));
    b2->addWidget(step2BackBtn_);
    b2->addStretch(1);
    step2NextBtn_ = new QPushButton(tr("下一步"));
    step2NextBtn_->setObjectName(QStringLiteral("secRecoveryStep2Next"));
    step2NextBtn_->setProperty("role", "primary");
    b2->addWidget(step2NextBtn_);
    s2->addLayout(b2);
    steps_->addWidget(s2Page);

    // Step 3: Save new 16-char recovery code
    auto *s3Page = new QWidget;
    auto *s3 = new QVBoxLayout(s3Page);
    s3->setContentsMargins(0, 0, 0, 0);
    s3->setSpacing(10);
    auto *t3 = new QLabel(tr("保存你的新 16 位恢复码"));
    t3->setObjectName(QStringLiteral("sheetTitle"));
    s3->addWidget(t3);
    auto *h3 = new QLabel(tr("旧恢复码在重设完成后会失效，请保存这组新恢复码。"));
    h3->setProperty("role", "muted");
    h3->setWordWrap(true);
    s3->addWidget(h3);
    newRecoveryCodeLabel_ = new QLabel;
    newRecoveryCodeLabel_->setObjectName(QStringLiteral("secRecoveryNewCode"));
    newRecoveryCodeLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    newRecoveryCodeLabel_->setStyleSheet(
        QStringLiteral("font-family: monospace; font-size: 16px; font-weight: 600; padding: 10px;"));
    newRecoveryCodeLabel_->setAlignment(Qt::AlignCenter);
    s3->addWidget(newRecoveryCodeLabel_);
    auto *exRow = new QHBoxLayout;
    copyNewCodeBtn_ = new QPushButton(tr("复制恢复码"));
    copyNewCodeBtn_->setObjectName(QStringLiteral("secRecoveryCopyNewCode"));
    saveNewCodeBtn_ = new QPushButton(tr("存成文本文件…"));
    saveNewCodeBtn_->setObjectName(QStringLiteral("secRecoverySaveNewCode"));
    exRow->addWidget(copyNewCodeBtn_);
    exRow->addWidget(saveNewCodeBtn_);
    exRow->addStretch(1);
    s3->addLayout(exRow);
    savedNewCodeCheck_ = new QCheckBox(tr("我已经存好了，知道忘了口令又没恢复码时无法找回"));
    savedNewCodeCheck_->setObjectName(QStringLiteral("secRecoverySavedCheck"));
    s3->addWidget(savedNewCodeCheck_);
    step3ErrorLabel_ = new QLabel;
    step3ErrorLabel_->setObjectName(QStringLiteral("secRecoveryStep3Error"));
    step3ErrorLabel_->setProperty("role", "fieldError");
    step3ErrorLabel_->setWordWrap(true);
    step3ErrorLabel_->hide();
    s3->addWidget(step3ErrorLabel_);
    auto *b3 = new QHBoxLayout;
    step3BackBtn_ = new QPushButton(tr("上一步"));
    step3BackBtn_->setObjectName(QStringLiteral("secRecoveryStep3Back"));
    b3->addWidget(step3BackBtn_);
    b3->addStretch(1);
    step3FinishBtn_ = new QPushButton(tr("完成并更新同步"));
    step3FinishBtn_->setObjectName(QStringLiteral("secRecoveryFinish"));
    step3FinishBtn_->setProperty("role", "primary");
    step3FinishBtn_->setEnabled(false);
    b3->addWidget(step3FinishBtn_);
    s3->addLayout(b3);
    steps_->addWidget(s3Page);

    clipboardClearTimer_ = new QTimer(this);
    clipboardClearTimer_->setSingleShot(true);
    connect(clipboardClearTimer_, &QTimer::timeout, this, [this] {
        if (QClipboard *cb = QGuiApplication::clipboard();
            cb && !newRecoveryCode_.isEmpty() && cb->text() == newRecoveryCode_) {
            cb->clear();
        }
    });

    connect(step1CancelBtn_, &QPushButton::clicked, this, [this] {
        wipeSecrets();
        emit canceled();
    });
    connect(step1VerifyBtn_, &QPushButton::clicked, this, &SecretsRecoveryResetDialog::verifyRecoveryCodeStep1);
    connect(step2BackBtn_, &QPushButton::clicked, this, [this] {
        if (!busy_) steps_->setCurrentIndex(0);
    });
    connect(step2NextBtn_, &QPushButton::clicked, this, &SecretsRecoveryResetDialog::advanceFromStep2);
    connect(copyNewCodeBtn_, &QPushButton::clicked, this, [this] {
        if (newRecoveryCode_.isEmpty()) return;
        if (QClipboard *cb = QGuiApplication::clipboard()) {
            cb->setText(newRecoveryCode_);
            clipboardClearTimer_->start(std::max(100, clipboardClearDelayMs_));
        }
        emit statusMessageRequested(tr("已复制恢复码（60 秒后自动清空剪贴板）"));
    });
    connect(saveNewCodeBtn_, &QPushButton::clicked, this, &SecretsRecoveryResetDialog::saveRecoveryFile);
    connect(savedNewCodeCheck_, &QCheckBox::toggled, this, [this](bool on) {
        step3FinishBtn_->setEnabled(on && !busy_);
    });
    connect(step3BackBtn_, &QPushButton::clicked, this, [this] {
        if (!busy_) {
            newRecoveryCode_.clear();
            newRecoveryCodeLabel_->clear();
            steps_->setCurrentIndex(1);
        }
    });
    connect(step3FinishBtn_, &QPushButton::clicked, this, &SecretsRecoveryResetDialog::submitStep3);
}

SecretsRecoveryResetDialog::~SecretsRecoveryResetDialog() {
    wipeSecrets();
    session_.wipe();
}

void SecretsRecoveryResetDialog::wipeSecrets() {
    if (clipboardClearTimer_) clipboardClearTimer_->stop();
    if (!newRecoveryCode_.isEmpty()) {
        if (QClipboard *cb = QGuiApplication::clipboard(); cb && cb->text() == newRecoveryCode_) {
            cb->clear();
        }
    }
    newRecoveryCode_.clear();
    secureWipe(oldSecKey_);
    oldEpoch_ = 0;
}

void SecretsRecoveryResetDialog::reset(const AccountSessionData &session, const SecretsEnvelopeResponse &envelope) {
    wipeSecrets();
    session_ = session;
    envelope_ = envelope;
    setBusy(false);
    steps_->setCurrentIndex(0);
    recoveryInput_->clear();
    newPassInput_->clear();
    confirmPassInput_->clear();
    newRecoveryCodeLabel_->clear();
    savedNewCodeCheck_->setChecked(false);
    step1ErrorLabel_->hide();
    step2ErrorLabel_->hide();
    step3ErrorLabel_->hide();
}

void SecretsRecoveryResetDialog::applyTheme(const QColor &dangerText, const QColor &, const QColor &) {
    const QString errStyle = QStringLiteral("color: %1;").arg(dangerText.name());
    step1ErrorLabel_->setStyleSheet(errStyle);
    step2ErrorLabel_->setStyleSheet(errStyle);
    step3ErrorLabel_->setStyleSheet(errStyle);
}

void SecretsRecoveryResetDialog::setSaveFilePicker(std::function<QString(const QString &suggestedName)> picker) {
    saveFilePicker_ = std::move(picker);
}

void SecretsRecoveryResetDialog::setClipboardClearDelayMs(int ms) { clipboardClearDelayMs_ = std::max(100, ms); }

void SecretsRecoveryResetDialog::setBusy(bool busy) {
    busy_ = busy;
    recoveryInput_->setEnabled(!busy);
    step1CancelBtn_->setEnabled(!busy);
    step1VerifyBtn_->setEnabled(!busy);
    newPassInput_->setEnabled(!busy);
    confirmPassInput_->setEnabled(!busy);
    step2BackBtn_->setEnabled(!busy);
    step2NextBtn_->setEnabled(!busy);
    step3BackBtn_->setEnabled(!busy);
    copyNewCodeBtn_->setEnabled(!busy);
    saveNewCodeBtn_->setEnabled(!busy);
    savedNewCodeCheck_->setEnabled(!busy);
    step3FinishBtn_->setEnabled(!busy && savedNewCodeCheck_->isChecked());
}

void SecretsRecoveryResetDialog::verifyRecoveryCodeStep1() {
    if (busy_) return;
    step1ErrorLabel_->hide();
    const std::optional<QByteArray> entropy = normalizeRecoveryCode(recoveryInput_->text());
    if (!entropy.has_value()) {
        step1ErrorLabel_->setText(tr("恢复码格式不对，请输入 16 位字符"));
        step1ErrorLabel_->show();
        return;
    }

    setBusy(true);
    QByteArray recBytes = *entropy;
    const QByteArray recEnv = envelope_.recoveryEnvelope;
    const QString acctId = session_.accountId;
    const uint32_t epoch = envelope_.secKeyEpoch;

    QPointer<SecretsRecoveryResetDialog> self(this);
    QThreadPool::globalInstance()->start([this, self, recBytes, recEnv, acctId, epoch]() mutable {
        std::optional<QByteArray> opened =
            openSecretsEnvelope(recBytes, recEnv, acctId, epoch, kSecEnvelopeSlotRecovery);
        secureWipe(recBytes);

        QMetaObject::invokeMethod(
            self,
            [this, self, opened = std::move(opened), epoch]() mutable {
                if (!self) {
                    if (opened) secureWipe(*opened);
                    return;
                }
                setBusy(false);
                if (!opened.has_value() || opened->size() != 32) {
                    if (opened) secureWipe(*opened);
                    step1ErrorLabel_->setText(tr("恢复码不对，请检查后重试"));
                    step1ErrorLabel_->show();
                    return;
                }
                secureWipe(oldSecKey_);
                oldSecKey_ = *opened;
                secureWipe(*opened);
                oldEpoch_ = epoch;
                steps_->setCurrentIndex(1);
            },
            Qt::QueuedConnection);
    });
}

void SecretsRecoveryResetDialog::advanceFromStep2() {
    if (busy_) return;
    step2ErrorLabel_->hide();
    const QString p1 = newPassInput_->text();
    const QString p2 = confirmPassInput_->text();
    if (p1.size() < kPassphraseMinLen) {
        step2ErrorLabel_->setText(tr("同步口令至少需要 10 位"));
        step2ErrorLabel_->show();
        return;
    }
    if (p1.size() > kPassphraseMaxLen) {
        step2ErrorLabel_->setText(tr("同步口令不能超过 128 位"));
        step2ErrorLabel_->show();
        return;
    }
    if (p1 != p2) {
        step2ErrorLabel_->setText(tr("两次输入的同步口令不一致"));
        step2ErrorLabel_->show();
        return;
    }

    setBusy(true);
    QByteArray passBytes = p1.toUtf8();
    const QByteArray cfgEnv = session_.cfgKeyEnvelope;
    const QString acctId = session_.accountId;
    const uint32_t cfgEpoch = session_.cfgKeyEpoch;
    const QString email = session_.email;

    QPointer<SecretsRecoveryResetDialog> self(this);
    QThreadPool::globalInstance()->start([this, self, passBytes, cfgEnv, acctId, cfgEpoch, email]() mutable {
        bool matchesAccountPass = false;
        if (!cfgEnv.isEmpty() && !acctId.isEmpty() && cfgEpoch > 0) {
            matchesAccountPass =
                decryptCfgEnvelopeWithPassword(passBytes, cfgEnv, acctId, cfgEpoch, email).has_value();
        }
        secureWipe(passBytes);
        QMetaObject::invokeMethod(
            self,
            [this, self, matchesAccountPass] {
                if (!self) return;
                setBusy(false);
                if (matchesAccountPass) {
                    step2ErrorLabel_->setText(tr("同步口令不能和账号密码相同"));
                    step2ErrorLabel_->show();
                    return;
                }
                newRecoveryCode_ = generateRecoveryCode();
                newRecoveryCodeLabel_->setText(newRecoveryCode_);
                savedNewCodeCheck_->setChecked(false);
                step3ErrorLabel_->hide();
                steps_->setCurrentIndex(2);
            },
            Qt::QueuedConnection);
    });
}

void SecretsRecoveryResetDialog::saveRecoveryFile() {
    if (newRecoveryCode_.isEmpty()) return;
    const QString suggested = QStringLiteral("AshDesk-Recovery-Code.txt");
    const QString path = saveFilePicker_
                             ? saveFilePicker_(suggested)
                             : QFileDialog::getSaveFileName(this, tr("保存恢复码"), suggested,
                                                            tr("文本文件 (*.txt);;所有文件 (*)"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        step3ErrorLabel_->setText(tr("无法写入恢复码文件"));
        step3ErrorLabel_->show();
        return;
    }
    const QString content =
        tr("AshDesk 同步恢复码（明文保存，请妥善保管，用完后可删除）\n账号：%1\n恢复码：%2\n")
            .arg(session_.email, newRecoveryCode_);
    f.write(content.toUtf8());
    f.close();
    emit statusMessageRequested(tr("已保存恢复码文件"));
}

void SecretsRecoveryResetDialog::submitStep3() {
    if (busy_ || !savedNewCodeCheck_->isChecked() || oldSecKey_.size() != 32 || oldEpoch_ == 0) return;
    step3ErrorLabel_->hide();
    const std::optional<QByteArray> recEntropy = normalizeRecoveryCode(newRecoveryCode_);
    if (!recEntropy.has_value()) return;

    setBusy(true);
    const uint32_t nextEpoch = oldEpoch_ + 1;
    QByteArray passBytes = newPassInput_->text().toUtf8();
    QByteArray recBytes = *recEntropy;
    const QString acctId = session_.accountId;
    const QByteArray oldProofKey = deriveSecProofKey(oldSecKey_);
    const QByteArray proofHmac = computeSecProofHmac(oldSecKey_, nextEpoch);

    QPointer<SecretsRecoveryResetDialog> self(this);
    QThreadPool::globalInstance()->start([this, self, passBytes, recBytes, acctId, nextEpoch, oldProofKey,
                                          proofHmac]() mutable {
        const PreloginKdfParams kdf = makeDefaultSecretsKdf();
        QByteArray newSecKey = random32Bytes();
        const QByteArray passEnv =
            sealSecretsEnvelope(passBytes, kdf, newSecKey, acctId, nextEpoch, kSecEnvelopeSlotPassphrase);
        const QByteArray recEnv =
            sealSecretsEnvelope(recBytes, kdf, newSecKey, acctId, nextEpoch, kSecEnvelopeSlotRecovery);
        const QByteArray verifier = computeSecProofVerifier(newSecKey);

        secureWipe(passBytes);
        secureWipe(recBytes);

        QMetaObject::invokeMethod(
            self,
            [this, self, kdf, newSecKey, passEnv, recEnv, verifier, nextEpoch, oldProofKey, proofHmac]() mutable {
                if (!self) {
                    secureWipe(newSecKey);
                    return;
                }
                SecretsEnvelopePutRequest req;
                req.secKeyEpoch = nextEpoch;
                req.kdf = kdf;
                req.passphraseEnvelope = passEnv;
                req.recoveryEnvelope = recEnv;
                req.newSecProofVerifier = verifier;
                req.expectedOldEpoch = oldEpoch_;
                req.oldSecProofKey = oldProofKey;
                req.secProofHmac = proofHmac;
                req.rotatedItems = syncEngine_.buildRotatedItems(newSecKey, nextEpoch);

                client_.putSecretsEnvelope(req, [this, self, newSecKey, nextEpoch](const SecretsEnvelopePutResult &res) mutable {
                    if (!self) {
                        secureWipe(newSecKey);
                        return;
                    }
                    setBusy(false);
                    if (!res.status.ok) {
                        secureWipe(newSecKey);
                        step3ErrorLabel_->setText(AccountClient::localizedErrorMessage(res.status));
                        step3ErrorLabel_->show();
                        return;
                    }
                    const uint32_t finalEpoch = res.secKeyEpoch > 0 ? res.secKeyEpoch : nextEpoch;
                    wipeSecrets();
                    newPassInput_->clear();
                    confirmPassInput_->clear();
                    recoveryInput_->clear();
                    emit recoveryResetCompleted(newSecKey, finalEpoch);
                    secureWipe(newSecKey);
                });
            },
            Qt::QueuedConnection);
    });
}

// ==================== SecretsClearConfirmDialog ====================

SecretsClearConfirmDialog::SecretsClearConfirmDialog(AccountClient &client, QWidget *parent)
    : QWidget(parent), client_(client) {
    setObjectName(QStringLiteral("secretsClearConfirmDialog"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    auto *title = new QLabel(tr("清空云端的密码与密钥"));
    title->setObjectName(QStringLiteral("sheetTitle"));
    layout->addWidget(title);

    auto *warnFrame = new QFrame;
    warnFrame->setObjectName(QStringLiteral("secClearWarnFrame"));
    warnFrame->setProperty("tone", "danger");
    auto *warnLayout = new QVBoxLayout(warnFrame);
    warnLayout->setContentsMargins(10, 8, 10, 8);
    auto *warnLabel = new QLabel(
        tr("将永久删除云端保存的所有同步密码与共享密钥，其它设备也将停止同步凭据。本机已保存的数据不会被删除。"));
    warnLabel->setWordWrap(true);
    warnLayout->addWidget(warnLabel);
    layout->addWidget(warnFrame);

    passwordInput_ = new QLineEdit;
    passwordInput_->setObjectName(QStringLiteral("secClearAccountPass"));
    passwordInput_->setEchoMode(QLineEdit::Password);
    passwordInput_->setPlaceholderText(tr("输入账号密码以确认"));
    layout->addWidget(passwordInput_);

    errorLabel_ = new QLabel;
    errorLabel_->setObjectName(QStringLiteral("secClearError"));
    errorLabel_->setProperty("role", "fieldError");
    errorLabel_->setWordWrap(true);
    errorLabel_->hide();
    layout->addWidget(errorLabel_);

    auto *btns = new QHBoxLayout;
    btns->addStretch(1);
    cancelBtn_ = new QPushButton(tr("取消"));
    cancelBtn_->setObjectName(QStringLiteral("secClearCancel"));
    confirmBtn_ = new QPushButton(tr("确认清空云端"));
    confirmBtn_->setObjectName(QStringLiteral("secClearConfirm"));
    confirmBtn_->setProperty("role", "danger");
    btns->addWidget(cancelBtn_);
    btns->addWidget(confirmBtn_);
    layout->addLayout(btns);

    connect(cancelBtn_, &QPushButton::clicked, this, [this] {
        passwordInput_->clear();
        emit canceled();
    });
    connect(confirmBtn_, &QPushButton::clicked, this, &SecretsClearConfirmDialog::submit);
    connect(passwordInput_, &QLineEdit::returnPressed, this, &SecretsClearConfirmDialog::submit);
}

SecretsClearConfirmDialog::~SecretsClearConfirmDialog() { session_.wipe(); }

void SecretsClearConfirmDialog::reset(const AccountSessionData &session) {
    session_ = session;
    setBusy(false);
    passwordInput_->clear();
    errorLabel_->hide();
}

void SecretsClearConfirmDialog::applyTheme(const QColor &dangerText, const QColor &) {
    errorLabel_->setStyleSheet(QStringLiteral("color: %1;").arg(dangerText.name()));
}

void SecretsClearConfirmDialog::setBusy(bool busy) {
    busy_ = busy;
    passwordInput_->setEnabled(!busy);
    cancelBtn_->setEnabled(!busy);
    confirmBtn_->setEnabled(!busy);
}

void SecretsClearConfirmDialog::showError(const QString &text) {
    errorLabel_->setText(text);
    errorLabel_->setVisible(!text.isEmpty());
}

void SecretsClearConfirmDialog::submit() {
    if (busy_) return;
    const QString pwd = passwordInput_->text();
    if (pwd.isEmpty()) {
        showError(tr("请输入账号密码"));
        return;
    }
    errorLabel_->hide();
    setBusy(true);

    QByteArray passBytes = pwd.toUtf8();
    const QString email = session_.email;
    QPointer<SecretsClearConfirmDialog> self(this);
    client_.prelogin(email, [this, self, passBytes](const AccountPreloginResult &pre) mutable {
        if (!self) {
            secureWipe(passBytes);
            return;
        }
        if (!pre.status.ok) {
            secureWipe(passBytes);
            setBusy(false);
            showError(AccountClient::localizedErrorMessage(pre.status));
            return;
        }
        const PreloginKdfParams kdf = pre.kdf;
        QThreadPool::globalInstance()->start([this, self, passBytes, kdf]() mutable {
            DerivedAccountKeys derived = deriveAccountKeys(passBytes, kdf);
            secureWipe(passBytes);
            QMetaObject::invokeMethod(
                self,
                [this, self, derived = std::move(derived)]() mutable {
                    if (!self) {
                        derived.wipe();
                        return;
                    }
                    const QByteArray verifier(reinterpret_cast<const char *>(derived.authVerifier.data()),
                                              static_cast<qsizetype>(derived.authVerifier.size()));
                    derived.wipe();
                    client_.clearCloudSecrets(verifier, [this, self](const AccountApiStatus &st) {
                        if (!self) return;
                        setBusy(false);
                        if (st.httpStatus == 401 || st.errorCode == QLatin1String("wrong_password") ||
                            st.errorCode == QLatin1String("invalid_credentials")) {
                            showError(tr("账号密码不对"));
                            return;
                        }
                        if (!st.ok) {
                            showError(AccountClient::localizedErrorMessage(st));
                            return;
                        }
                        passwordInput_->clear();
                        emit cloudCleared();
                    });
                },
                Qt::QueuedConnection);
        });
    });
}

// ==================== SecretsPskConflictDialog ====================

SecretsPskConflictDialog::SecretsPskConflictDialog(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("secretsPskConflictDialog"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    auto *title = new QLabel(tr("共享密钥冲突"));
    title->setObjectName(QStringLiteral("sheetTitle"));
    layout->addWidget(title);

    auto *body = new QLabel(tr("本地已有一份共享密钥，云端也有一份。你想保留哪一份？"));
    body->setObjectName(QStringLiteral("sheetBody"));
    body->setWordWrap(true);
    layout->addWidget(body);

    auto *btns = new QHBoxLayout;
    btns->setSpacing(8);
    laterBtn_ = new QPushButton(tr("取消"));
    laterBtn_->setObjectName(QStringLiteral("secPskLater"));
    btns->addWidget(laterBtn_);
    btns->addStretch(1);
    useCloudBtn_ = new QPushButton(tr("用云端的覆盖本地"));
    useCloudBtn_->setObjectName(QStringLiteral("secPskUseCloud"));
    useCloudBtn_->setProperty("role", "danger");
    keepLocalBtn_ = new QPushButton(tr("保留本地的，上传到云端"));
    keepLocalBtn_->setObjectName(QStringLiteral("secPskKeepLocal"));
    keepLocalBtn_->setProperty("role", "primary");
    btns->addWidget(useCloudBtn_);
    btns->addWidget(keepLocalBtn_);
    layout->addLayout(btns);

    connect(laterBtn_, &QPushButton::clicked, this, &SecretsPskConflictDialog::deferred);
    connect(keepLocalBtn_, &QPushButton::clicked, this, [this] {
        emit keepLocalChosen(localPskRaw_, remoteVersion_);
    });
    connect(useCloudBtn_, &QPushButton::clicked, this, [this] {
        emit useCloudChosen(cloudPskRaw_, remoteVersion_);
    });
}

void SecretsPskConflictDialog::reset(const QByteArray &localPskRaw, const QByteArray &cloudPskRaw,
                                     uint64_t remoteVersion) {
    localPskRaw_ = localPskRaw;
    cloudPskRaw_ = cloudPskRaw;
    remoteVersion_ = remoteVersion;
}

} // namespace ashdesk
