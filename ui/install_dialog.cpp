#include "install_dialog.h"
#include "controls.h"

#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

namespace ashdesk {

namespace {

void repolish(QWidget *w) {
    if (!w) return;
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

} // namespace

QString InstallDialog::defaultDestinationDirectory() {
#ifdef Q_OS_WIN
    const QString programFiles = qEnvironmentVariable("ProgramFiles");
    if (!programFiles.trimmed().isEmpty()) {
        return QDir::toNativeSeparators(QDir(programFiles).filePath(QStringLiteral("AshDesk")));
    }
    return QStringLiteral("C:\\Program Files\\AshDesk");
#else
    return QStringLiteral("/opt/ashdesk");
#endif
}

InstallDialog::InstallDialog(const QString &sourceDir, QWidget *parent)
    : QWidget(parent), sourceDir_(sourceDir) {
    setObjectName(QStringLiteral("installDialogContent"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    titleLabel_ = new QLabel(tr("安装 AshDesk 到本机"));
    titleLabel_->setObjectName(QStringLiteral("installDialogTitle"));
    titleLabel_->setProperty("role", QStringLiteral("sheetTitle"));
    titleLabel_->setTextFormat(Qt::PlainText);
    root->addWidget(titleLabel_);

    // Target directory
    auto *destLabel = new QLabel(tr("安装目录"));
    destLabel->setProperty("role", QStringLiteral("fieldLabel"));
    destLabel->setTextFormat(Qt::PlainText);
    root->addWidget(destLabel);

    auto *destRow = new QHBoxLayout;
    destRow->setSpacing(8);
    destEdit_ = new QLineEdit(defaultDestinationDirectory());
    destEdit_->setObjectName(QStringLiteral("installDestEdit"));
    destEdit_->setAccessibleName(tr("安装目录"));
    destLabel->setBuddy(destEdit_);
    browseBtn_ = new QPushButton(tr("浏览…"));
    browseBtn_->setObjectName(QStringLiteral("installBrowseBtn"));
    browseBtn_->setCursor(Qt::PointingHandCursor);
    destRow->addWidget(destEdit_, 1);
    destRow->addWidget(browseBtn_);
    root->addLayout(destRow);

    // Components
    serviceCheck_ = new QCheckBox(tr("安装系统服务（开机自启与锁屏/UAC 画面支持）"));
    serviceCheck_->setObjectName(QStringLiteral("installServiceCheck"));
    serviceCheck_->setAccessibleName(serviceCheck_->text());
    serviceCheck_->setChecked(true);
    root->addWidget(serviceCheck_);

    vdisplayCheck_ = new QCheckBox(tr("安装虚拟屏驱动"));
    vdisplayCheck_->setObjectName(QStringLiteral("installVDisplayCheck"));
    vdisplayCheck_->setAccessibleName(vdisplayCheck_->text());
    root->addWidget(vdisplayCheck_);

    vaudioCheck_ = new QCheckBox(tr("安装虚拟声卡驱动"));
    vaudioCheck_->setObjectName(QStringLiteral("installVAudioCheck"));
    vaudioCheck_->setAccessibleName(vaudioCheck_->text());
    root->addWidget(vaudioCheck_);

    openH264Check_ = new QCheckBox(tr("下载 OpenH264 视频解码组件"));
    openH264Check_->setObjectName(QStringLiteral("installOpenH264Check"));
    openH264Check_->setAccessibleName(openH264Check_->text());
    openH264Check_->setChecked(true);
    root->addWidget(openH264Check_);

    // Optional preset config
    auto *cfgLabel = new QLabel(tr("预置服务器配置（可选）"));
    cfgLabel->setProperty("role", QStringLiteral("fieldLabel"));
    cfgLabel->setTextFormat(Qt::PlainText);
    root->addWidget(cfgLabel);

    configEdit_ = new QLineEdit;
    configEdit_->setObjectName(QStringLiteral("installConfigEdit"));
    configEdit_->setAccessibleName(tr("预置服务器配置（可选）"));
    configEdit_->setPlaceholderText(tr("ashcfg1_... 或 host=...,key=..."));
    cfgLabel->setBuddy(configEdit_);
    root->addWidget(configEdit_);

    // Status / error banner
    statusRow_ = new QWidget;
    statusRow_->setObjectName(QStringLiteral("installStatusRow"));
    auto *statusLayout = new QHBoxLayout(statusRow_);
    statusLayout->setContentsMargins(0, 2, 0, 2);
    statusLayout->setSpacing(6);
    statusIcon_ = new IconView(14);
    statusLabel_ = new QLabel;
    statusLabel_->setObjectName(QStringLiteral("installStatusLabel"));
    statusLabel_->setWordWrap(true);
    statusLabel_->setTextFormat(Qt::PlainText);
    statusLayout->addWidget(statusIcon_, 0, Qt::AlignTop);
    statusLayout->addWidget(statusLabel_, 1);
    statusRow_->hide();
    root->addWidget(statusRow_);

    // Actions
    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addStretch(1);
    cancelBtn_ = new QPushButton(tr("取消"));
    cancelBtn_->setObjectName(QStringLiteral("installCancelBtn"));
    cancelBtn_->setCursor(Qt::PointingHandCursor);
    installBtn_ = new QPushButton(tr("立即安装"));
    installBtn_->setObjectName(QStringLiteral("installConfirmBtn"));
    installBtn_->setProperty("role", QStringLiteral("primary"));
    installBtn_->setCursor(Qt::PointingHandCursor);
    launchBtn_ = new QPushButton(tr("启动已安装版本"));
    launchBtn_->setObjectName(QStringLiteral("installLaunchBtn"));
    launchBtn_->setProperty("role", QStringLiteral("primary"));
    launchBtn_->setCursor(Qt::PointingHandCursor);
    launchBtn_->hide();
    actions->addWidget(cancelBtn_);
    actions->addWidget(installBtn_);
    actions->addWidget(launchBtn_);
    root->addLayout(actions);

    connect(browseBtn_, &QPushButton::clicked, this, &InstallDialog::handleBrowse);
    connect(destEdit_, &QLineEdit::textChanged, this, [this] {
        completed_ = false;
        launchBtn_->hide();
        installBtn_->show();
        cancelBtn_->setText(tr("取消"));
        validateInputs();
    });
    connect(configEdit_, &QLineEdit::textChanged, this, [this] { validateInputs(); });
    connect(cancelBtn_, &QPushButton::clicked, this, &InstallDialog::canceled);
    connect(installBtn_, &QPushButton::clicked, this, &InstallDialog::handleInstall);
    connect(launchBtn_, &QPushButton::clicked, this, [this] {
        const QString dest = destEdit_->text().trimmed();
        QString exeName = QStringLiteral("bin/ashdesk");
#ifdef Q_OS_WIN
        exeName += QLatin1String(".exe");
#endif
        emit launchRequested(QDir::toNativeSeparators(QDir(dest).filePath(exeName)));
    });

    refreshDriverAvailability();
    validateInputs();
}

void InstallDialog::setSourceDirectory(const QString &sourceDir) {
    sourceDir_ = sourceDir;
    refreshDriverAvailability();
    validateInputs();
}

void InstallDialog::setInitialConfigSpec(const QString &configSpec) {
    configEdit_->setText(configSpec.trimmed());
    validateInputs();
}

void InstallDialog::setDestinationDirectory(const QString &destinationDir) {
    if (!destinationDir.trimmed().isEmpty()) {
        destEdit_->setText(destinationDir.trimmed());
    }
}

void InstallDialog::setServiceHostArguments(const QStringList &hostArguments) {
    serviceHostArgs_ = hostArguments;
}

void InstallDialog::setColors(const QColor &dangerColor, const QColor &goodColor, const QColor &mutedColor,
                              const QColor &accentColor) {
    dangerColor_ = dangerColor;
    goodColor_ = goodColor;
    mutedColor_ = mutedColor;
    accentColor_ = accentColor;
    validateInputs();
}

void InstallDialog::setDirectoryPicker(std::function<QString(const QString &current)> picker) {
    dirPicker_ = std::move(picker);
}

void InstallDialog::setElevatedRunner(
    std::function<bool(const ElevatedCommand &, const std::function<void(int)> &)> runner) {
    elevatedRunner_ = std::move(runner);
}

void InstallDialog::resetForOpen() {
    installing_ = false;
    completed_ = false;
    showingConfigError_ = false;
    setControlsBusy(false);
    launchBtn_->hide();
    installBtn_->show();
    cancelBtn_->setText(tr("取消"));
    clearStatus();
    refreshDriverAvailability();
    validateInputs();
}

QWidget *InstallDialog::defaultFocusWidget() const {
    if (completed_ && launchBtn_->isVisible()) return launchBtn_;
    if (installBtn_->isEnabled() && installBtn_->isVisible()) return installBtn_;
    return destEdit_;
}

void InstallDialog::refreshDriverAvailability() {
    const bool hasSource = !sourceDir_.trimmed().isEmpty();
    const bool hasVDisplay =
        hasSource && QFileInfo::exists(QDir(sourceDir_).filePath(QStringLiteral("drivers/vdisplay/AshVD.inf")));
    const bool hasVAudio =
        hasSource && QFileInfo::exists(QDir(sourceDir_).filePath(QStringLiteral("drivers/vaudio/AshVA.inf")));

    vdisplayCheck_->setEnabled(hasVDisplay && !installing_);
    vdisplayCheck_->setChecked(hasVDisplay);
    vaudioCheck_->setEnabled(hasVAudio && !installing_);
    if (!hasVAudio) {
        vaudioCheck_->setChecked(false);
    }
}

void InstallDialog::validateInputs() {
    if (installing_) return;
    const QString dest = destEdit_->text().trimmed();
    const QString rawCfg = configEdit_->text().trimmed();

    resolvedConfigArg_.clear();
    configValid_ = true;
    if (!rawCfg.isEmpty()) {
        ServerConfigPatch parsed;
        if (parseConfigString(rawCfg, parsed)) {
            resolvedConfigArg_ = encodeConfigPatch(parsed);
        } else if (parseConfigFile(rawCfg, parsed)) {
            resolvedConfigArg_ = rawCfg;
        } else {
            configValid_ = false;
        }
    }

    configEdit_->setProperty("invalid", !configValid_);
    repolish(configEdit_);

    if (!configValid_) {
        showingConfigError_ = true;
        showStatus(tr("服务器配置格式无效，请检查后重试"), QStringLiteral("alert"), dangerColor_,
                   QStringLiteral("fieldError"));
    } else if (showingConfigError_) {
        showingConfigError_ = false;
        clearStatus();
    }

    installBtn_->setEnabled(!dest.isEmpty() && configValid_ && !sourceDir_.trimmed().isEmpty());
}

void InstallDialog::setControlsBusy(bool busy) {
    destEdit_->setEnabled(!busy);
    browseBtn_->setEnabled(!busy);
    serviceCheck_->setEnabled(!busy);
    openH264Check_->setEnabled(!busy);
    configEdit_->setEnabled(!busy);
    cancelBtn_->setEnabled(!busy);
    installBtn_->setEnabled(!busy);
    if (busy) {
        vdisplayCheck_->setEnabled(false);
        vaudioCheck_->setEnabled(false);
    } else {
        const bool hasSource = !sourceDir_.trimmed().isEmpty();
        const bool hasVD =
            hasSource && QFileInfo::exists(QDir(sourceDir_).filePath(QStringLiteral("drivers/vdisplay/AshVD.inf")));
        const bool hasVA =
            hasSource && QFileInfo::exists(QDir(sourceDir_).filePath(QStringLiteral("drivers/vaudio/AshVA.inf")));
        vdisplayCheck_->setEnabled(hasVD);
        vaudioCheck_->setEnabled(hasVA);
    }
}

void InstallDialog::showStatus(const QString &text, const QString &iconName, const QColor &color, const QString &tone) {
    if (statusIcon_) statusIcon_->setIcon(lineIcon(iconName, color));
    if (statusLabel_) {
        statusLabel_->setProperty("role", tone);
        repolish(statusLabel_);
        statusLabel_->setText(text);
    }
    if (statusRow_) statusRow_->show();
}

void InstallDialog::clearStatus() {
    if (statusRow_) statusRow_->hide();
    if (statusLabel_) statusLabel_->clear();
}

void InstallDialog::handleBrowse() {
    const QString current = destEdit_->text().trimmed();
    const QString chosen =
        dirPicker_ ? dirPicker_(current)
                   : QFileDialog::getExistingDirectory(this, tr("选择安装目录"),
                                                       current.isEmpty() ? defaultDestinationDirectory() : current);
    if (!chosen.trimmed().isEmpty()) {
        destEdit_->setText(QDir::toNativeSeparators(chosen.trimmed()));
    }
}

void InstallDialog::handleInstall() {
    validateInputs();
    if (!installBtn_->isEnabled() || installing_) return;

    showingConfigError_ = false;
    InstallRequest req;
    req.destination = destEdit_->text().trimmed();
    req.installService = serviceCheck_->isChecked();
    req.allowSas = serviceCheck_->isChecked();
    req.installVDisplay = vdisplayCheck_->isEnabled() && vdisplayCheck_->isChecked();
    req.installVAudio = vaudioCheck_->isEnabled() && vaudioCheck_->isChecked();
    req.installOpenH264 = openH264Check_->isChecked();
    req.configSpec = resolvedConfigArg_;
    if (req.installService) {
        req.serviceHostArgs = serviceHostArgs_;
    }

    const ElevatedCommand cmd = fullInstallCommand(sourceDir_, req);
    installing_ = true;
    completed_ = false;
    setControlsBusy(true);
    showStatus(tr("正在安装，请在弹出的授权窗口中确认…"), QStringLiteral("shield"), accentColor_,
               QStringLiteral("subtitle"));

    const QPointer<InstallDialog> self(this);
    auto onDone = [self](int code) {
        if (self) self->handleInstallFinished(code);
    };

    const bool started = elevatedRunner_ ? elevatedRunner_(cmd, std::move(onDone))
                                         : runElevated(cmd, this, std::move(onDone));
    if (!started) {
        installing_ = false;
        setControlsBusy(false);
        showStatus(tr("未获得管理员授权，安装已取消"), QStringLiteral("alert"), dangerColor_,
                   QStringLiteral("fieldError"));
        validateInputs();
    }
}

void InstallDialog::handleInstallFinished(int exitCode) {
    installing_ = false;
    setControlsBusy(false);
    if (exitCode == 0) {
        completed_ = true;
        installBtn_->hide();
        launchBtn_->show();
        cancelBtn_->setText(tr("完成"));
        showStatus(tr("安装完成"), QStringLiteral("check"), goodColor_, QStringLiteral("goodNote"));
        emit installCompleted(destEdit_->text().trimmed());
        return;
    }
    completed_ = false;
    showStatus(tr("安装失败（退出码 %1），请检查权限或目录后重试").arg(exitCode), QStringLiteral("alert"),
               dangerColor_, QStringLiteral("fieldError"));
    validateInputs();
}

QString InstallDialog::invalidLaunchConfigMessage() {
    return tr("启动参数里的服务器配置无效，未导入");
}

int InstallDialog::runStandalone(const QString &initialConfigSpec, bool invalidExplicitConfig) {
    if (invalidExplicitConfig) {
        QMessageBox::critical(nullptr, tr("安装 AshDesk"), tr("启动参数里的服务器配置无效，无法继续安装。"));
        return 2;
    }
    QDialog dialog;
    dialog.setWindowTitle(tr("安装 AshDesk"));
    dialog.setMinimumWidth(460);
    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(20, 20, 20, 20);
    auto *installWidget = new InstallDialog(installDirectory(), &dialog);
    layout->addWidget(installWidget);
    if (!initialConfigSpec.trimmed().isEmpty()) {
        installWidget->setInitialConfigSpec(initialConfigSpec);
    }
    QObject::connect(installWidget, &InstallDialog::canceled, &dialog, &QDialog::reject);
    QObject::connect(installWidget, &InstallDialog::launchRequested, &dialog, [&dialog](const QString &exePath) {
        if (QFileInfo::exists(exePath)) {
            QProcess::startDetached(exePath, {});
        }
        dialog.accept();
    });
    dialog.exec();
    return 0;
}

} // namespace ashdesk
