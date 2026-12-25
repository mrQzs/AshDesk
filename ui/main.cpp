#include "ashdesk_version.h"
#include "install_dialog.h"
#include "main_window.h"
#include "single_instance.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

namespace {

struct CliOptions {
    bool installUi = false;
    bool hasExplicitConfig = false;
    QString explicitConfig;
    bool missingConfigValue = false;
};

CliOptions parseCliOptions(const QStringList &args) {
    CliOptions opts;
    for (qsizetype i = 1; i < args.size(); ++i) {
        const QString &arg = args.at(i);
        if (arg == QLatin1String("--install-ui")) {
            opts.installUi = true;
        } else if (arg == QLatin1String("--config") || arg.compare(QLatin1String("-Config"), Qt::CaseInsensitive) == 0) {
            opts.hasExplicitConfig = true;
            if (i + 1 < args.size()) {
                opts.explicitConfig = args.at(++i);
            } else {
                opts.missingConfigValue = true;
            }
        } else if (arg.startsWith(QLatin1String("--config=")) ||
                   arg.startsWith(QLatin1String("-Config="), Qt::CaseInsensitive)) {
            opts.hasExplicitConfig = true;
            const qsizetype eq = arg.indexOf(u'=');
            opts.explicitConfig = arg.mid(eq + 1);
        }
    }
    if (!opts.hasExplicitConfig) {
        const QString envCfg = qEnvironmentVariable("ASHDESK_BUNDLE_CONFIG").trimmed();
        if (!envCfg.isEmpty()) {
            opts.hasExplicitConfig = true;
            opts.explicitConfig = envCfg;
        }
    }
    return opts;
}

bool resolveExplicitConfigPatch(const CliOptions &opts, ashdesk::ServerConfigPatch &patch) {
    if (!opts.hasExplicitConfig || opts.missingConfigValue) return false;
    const QString trimmed = opts.explicitConfig.trimmed();
    if (trimmed.isEmpty()) return false;
    return ashdesk::parseConfigString(trimmed, patch) || ashdesk::parseConfigFile(trimmed, patch);
}

} // namespace

int main(int argc, char **argv) {
    QApplication application(argc, argv);
    QCoreApplication::setOrganizationName("AshDesk");
    QCoreApplication::setApplicationName("AshDesk");
    QCoreApplication::setApplicationVersion(QStringLiteral(ASHDESK_VERSION_STRING));
    QApplication::setStyle("Fusion");
    QIcon applicationIcon;
    for (const int size : {16, 20, 24, 32, 40, 48, 64, 128, 256})
        applicationIcon.addFile(QStringLiteral(":/ashdesk/app/ashdesk-%1.png").arg(size), QSize(size, size));
    QApplication::setWindowIcon(applicationIcon);

    const CliOptions cli = parseCliOptions(QCoreApplication::arguments());
    ashdesk::ServerConfigPatch explicitPatch;
    const bool explicitConfigValid = cli.hasExplicitConfig && resolveExplicitConfigPatch(cli, explicitPatch);

    const QString directory = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(directory);
    const QString file = QDir(directory).filePath("desktop.ini");

    if (cli.installUi) {
        ashdesk::useLanguage(0);
        if (QFileInfo::exists(file)) {
            QSettings existingSettings(file, QSettings::IniFormat);
            if (const int language = ashdesk::DesktopOptions::load(existingSettings).language) {
                ashdesk::useLanguage(language);
            }
        }
        QString initialCfg;
        if (explicitConfigValid && !explicitPatch.empty()) {
            initialCfg = ashdesk::encodeConfigPatch(explicitPatch);
        } else if (!cli.hasExplicitConfig) {
            const QString bundleExe = qEnvironmentVariable("ASHDESK_BUNDLE_EXE").trimmed();
            const QString launchPath = bundleExe.isEmpty() ? QCoreApplication::applicationFilePath() : bundleExe;
            ashdesk::ServerConfigPatch discovered;
            bool fromServicePreset = false;
            if (ashdesk::discoverLaunchConfigPatch(launchPath, QString(), discovered, fromServicePreset) &&
                !discovered.empty()) {
                initialCfg = ashdesk::encodeConfigPatch(discovered);
            }
        }
        return ashdesk::InstallDialog::runStandalone(initialCfg, cli.hasExplicitConfig && !explicitConfigValid);
    }

    ashdesk::SingleInstance singleInstance(directory);
    if (!singleInstance.tryBecomePrimary()) {
        return 0;
    }
    // 先按系统语言装翻译，配置读不出来时的提示也能翻译；坏配置会恢复成“跟随系统”，读出来之后再按设置换
    ashdesk::useLanguage(0);
    const QString notice = ashdesk::prepareSettings(file);
    QSettings settings(file, QSettings::IniFormat);
    if (const int language = ashdesk::DesktopOptions::load(settings).language) ashdesk::useLanguage(language);
    ashdesk::MainWindow window(settings);
    QObject::connect(&singleInstance, &ashdesk::SingleInstance::activated, &window, &ashdesk::MainWindow::restoreFromTray);
    window.show();
    window.goOnline();
    // 窗口先画出来再问
    QTimer::singleShot(0, &window, [&window, cli, explicitConfigValid, explicitPatch] {
        if (cli.hasExplicitConfig) {
            if (!explicitConfigValid) {
                window.message(ashdesk::InstallDialog::invalidLaunchConfigMessage());
            } else if (!explicitPatch.empty() && window.offerConfigPatch(explicitPatch, false)) {
                return;
            }
            window.offerService();
            return;
        }
        ashdesk::ServerConfigPatch launchPatch;
        bool fromServicePreset = false;
        QString presetPath;
#ifdef Q_OS_WIN
        const QString programData = qEnvironmentVariable("ProgramData");
        if (!programData.isEmpty()) {
            presetPath = QDir(programData).filePath(QStringLiteral("AshDesk/preset.ashcfg"));
        }
#endif
        const QString bundleExe = qEnvironmentVariable("ASHDESK_BUNDLE_EXE").trimmed();
        const QString launchPath = bundleExe.isEmpty() ? QCoreApplication::applicationFilePath() : bundleExe;
        if (ashdesk::discoverLaunchConfigPatch(launchPath, presetPath, launchPatch, fromServicePreset) &&
            window.offerConfigPatch(launchPatch, fromServicePreset)) {
            return;
        }
        window.offerService();
    });
    // 放在上线之后：主机启动成功会清掉状态栏，配置被恢复过的提示不能跟着没了
    if (!notice.isEmpty()) window.message(notice);
    return application.exec();
}
