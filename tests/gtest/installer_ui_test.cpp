#include "desktop_options.h"
#include "driver_install.h"
#include "install_dialog.h"
#include "liquid_glass.h"
#include "main_window.h"

#include <gtest/gtest.h>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <functional>

namespace ashdesk {
struct InstallerUiTestAccess {
    static void setServiceDirAndChecker(MainWindow &w, const QString &installDir,
                                        std::function<bool(const QString &)> installedChecker) {
        w.serviceInstallDirOverride_ = installDir;
        w.installedChecker_ = std::move(installedChecker);
        w.serviceInspector_ = [](const QString &) { return ServiceInspection{}; };
        w.showService();
    }
    static InstallDialog *installDialog(const MainWindow &w) { return w.installDialog_; }
    static QWidget *installSheet(const MainWindow &w) { return w.installSheet_; }
};
} // namespace ashdesk

namespace {

QStringList collectScreenTexts(const QWidget &root) {
    QStringList texts{root.windowTitle()};
    for (const auto *w : root.findChildren<QWidget *>()) texts << w->accessibleName() << w->toolTip();
    for (const auto *l : root.findChildren<QLabel *>()) texts << l->text();
    for (const auto *b : root.findChildren<QAbstractButton *>()) texts << b->text();
    for (const auto *e : root.findChildren<QLineEdit *>()) texts << e->placeholderText();
    return texts;
}

void expectNoUntranslatedChinese(const QStringList &texts) {
    const QRegularExpression chinese(QStringLiteral("[\\x{3000}-\\x{303f}\\x{4e00}-\\x{9fff}\\x{ff00}-\\x{ffef}]"));
    for (const QString &text : texts) {
        if (text == QLatin1String("中文")) continue;
        EXPECT_FALSE(text.contains(chinese)) << text.toStdString();
    }
}

void writeDummyFile(const QString &path, const QByteArray &content = "stub") {
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    ASSERT_EQ(f.write(content), content.size());
}

} // namespace

TEST(DesktopInstallUi, BuildsFullInstallCommandWithAllOptionsAndQuoting) {
    ashdesk::InstallRequest req;
    req.destination = QStringLiteral("D:/Apps/Ash Desk");
    req.installService = true;
    req.allowSas = true;
    req.installVDisplay = true;
    req.installVAudio = true;
    req.installOpenH264 = false;
    req.configSpec = QStringLiteral("ashcfg1_eyJydiI6ImV4YW1wbGUuY29tOjQ0MjAwIn0");
    req.serviceHostArgs = {QStringLiteral("--inject"), QStringLiteral("--rendezvous"),
                           QStringLiteral("example.com:44200")};

    QTemporaryDir pkgDir;
    writeDummyFile(pkgDir.filePath(QStringLiteral("drivers/vdisplay/test.cer")), "cert");

    const ashdesk::ElevatedCommand cmd = ashdesk::fullInstallCommand(pkgDir.path(), req);
    EXPECT_EQ(cmd.program, QStringLiteral("powershell.exe"));
    EXPECT_TRUE(cmd.parameters.contains(QStringLiteral("-File")));
    EXPECT_TRUE(cmd.parameters.contains(QStringLiteral("install.ps1")));
    EXPECT_TRUE(cmd.parameters.contains(QStringLiteral("-Destination \"D:\\Apps\\Ash Desk\"")));
    EXPECT_TRUE(cmd.parameters.contains(QStringLiteral("-Drivers vdisplay,vaudio")));
    EXPECT_TRUE(cmd.parameters.contains(QStringLiteral("-TestCertificate")));
    EXPECT_TRUE(cmd.parameters.contains(QStringLiteral("-Service")));
    EXPECT_TRUE(cmd.parameters.contains(QStringLiteral("-AllowSas")));
    EXPECT_TRUE(cmd.parameters.contains(QStringLiteral("-ServiceHostArgs")));
    EXPECT_TRUE(cmd.parameters.contains(QStringLiteral("-SkipOpenH264")));
    EXPECT_TRUE(cmd.parameters.contains(QStringLiteral("-Config ashcfg1_eyJydiI6ImV4YW1wbGUuY29tOjQ0MjAwIn0")));
}

TEST(DesktopInstallUi, InstallDialogValidatesConfigHandlesUacCancelErrorAndSuccess) {
    QTemporaryDir pkgDir;
    writeDummyFile(pkgDir.filePath(QStringLiteral("install.ps1")), "# stub");
    writeDummyFile(pkgDir.filePath(QStringLiteral("drivers/vdisplay/AshVD.inf")), "; inf");

    ashdesk::InstallDialog dlg(pkgDir.path());
    auto *destEdit = dlg.findChild<QLineEdit *>(QStringLiteral("installDestEdit"));
    auto *svcCheck = dlg.findChild<QCheckBox *>(QStringLiteral("installServiceCheck"));
    auto *vdCheck = dlg.findChild<QCheckBox *>(QStringLiteral("installVDisplayCheck"));
    auto *vaCheck = dlg.findChild<QCheckBox *>(QStringLiteral("installVAudioCheck"));
    auto *ohCheck = dlg.findChild<QCheckBox *>(QStringLiteral("installOpenH264Check"));
    auto *cfgEdit = dlg.findChild<QLineEdit *>(QStringLiteral("installConfigEdit"));
    auto *statusLbl = dlg.findChild<QLabel *>(QStringLiteral("installStatusLabel"));
    auto *installBtn = dlg.findChild<QPushButton *>(QStringLiteral("installConfirmBtn"));
    auto *launchBtn = dlg.findChild<QPushButton *>(QStringLiteral("installLaunchBtn"));
    auto *cancelBtn = dlg.findChild<QPushButton *>(QStringLiteral("installCancelBtn"));
    ASSERT_NE(destEdit, nullptr);
    ASSERT_NE(svcCheck, nullptr);
    ASSERT_NE(vdCheck, nullptr);
    ASSERT_NE(vaCheck, nullptr);
    ASSERT_NE(ohCheck, nullptr);
    ASSERT_NE(cfgEdit, nullptr);
    ASSERT_NE(statusLbl, nullptr);
    ASSERT_NE(installBtn, nullptr);
    ASSERT_NE(launchBtn, nullptr);
    ASSERT_NE(cancelBtn, nullptr);

    EXPECT_TRUE(vdCheck->isEnabled());
    EXPECT_TRUE(vdCheck->isChecked());
    EXPECT_FALSE(vaCheck->isEnabled());
    EXPECT_FALSE(vaCheck->isChecked());
    EXPECT_TRUE(svcCheck->isChecked());
    EXPECT_TRUE(ohCheck->isChecked());
    EXPECT_TRUE(installBtn->isEnabled());

    // Invalid config disables Install and highlights error
    cfgEdit->setText(QStringLiteral("ashcfg1_broken"));
    EXPECT_TRUE(cfgEdit->property("invalid").toBool());
    EXPECT_FALSE(installBtn->isEnabled());
    EXPECT_FALSE(statusLbl->text().isEmpty());

    // Valid config (host=...) enables Install and canonicalizes to ashcfg1_
    cfgEdit->setText(QStringLiteral("host=rv.example:44200"));
    EXPECT_FALSE(cfgEdit->property("invalid").toBool());
    EXPECT_TRUE(installBtn->isEnabled());

    const QString customDest = QDir::toNativeSeparators(pkgDir.filePath(QStringLiteral("installed")));
    destEdit->setText(customDest);

    // 1. UAC canceled -> controls restored, inputs intact, error displayed
    bool allowRun = false;
    ashdesk::ElevatedCommand lastCmd;
    std::function<void(int)> pendingDone;
    dlg.setElevatedRunner([&](const ashdesk::ElevatedCommand &cmd, const std::function<void(int)> &done) {
        lastCmd = cmd;
        pendingDone = done;
        return allowRun;
    });
    installBtn->click();
    EXPECT_FALSE(dlg.isInstalling());
    EXPECT_TRUE(installBtn->isEnabled());
    EXPECT_TRUE(destEdit->isEnabled());
    EXPECT_EQ(destEdit->text(), customDest);
    EXPECT_EQ(cfgEdit->text(), QStringLiteral("host=rv.example:44200"));
    EXPECT_FALSE(statusLbl->text().isEmpty());

    // 2. Elevated script exits with non-zero code -> restores UI, reports exit code
    allowRun = true;
    installBtn->click();
    EXPECT_TRUE(dlg.isInstalling());
    EXPECT_FALSE(installBtn->isEnabled());
    EXPECT_FALSE(cancelBtn->isEnabled());
    ASSERT_TRUE(static_cast<bool>(pendingDone));
    EXPECT_TRUE(lastCmd.parameters.contains(QStringLiteral("-Config ashcfg1_")));
    pendingDone(5);
    EXPECT_FALSE(dlg.isInstalling());
    EXPECT_FALSE(dlg.isCompleted());
    EXPECT_TRUE(installBtn->isEnabled());
    EXPECT_TRUE(statusLbl->text().contains(QStringLiteral("5")));

    // 3. Elevated script exits 0 -> reveals Launch button and emits signals
    int completedCount = 0;
    QString launchedExe;
    QObject::connect(&dlg, &ashdesk::InstallDialog::installCompleted, &dlg, [&](const QString &) { ++completedCount; });
    QObject::connect(&dlg, &ashdesk::InstallDialog::launchRequested, &dlg,
                     [&](const QString &exe) { launchedExe = exe; });
    installBtn->click();
    pendingDone(0);
    EXPECT_TRUE(dlg.isCompleted());
    EXPECT_EQ(completedCount, 1);
    EXPECT_TRUE(installBtn->isHidden());
    EXPECT_FALSE(launchBtn->isHidden());
    launchBtn->click();
    EXPECT_TRUE(launchedExe.contains(QStringLiteral("ashdesk")));
}

TEST(DesktopInstallUi, MainWindowShowsInstallButtonInPortableModeAndSuppressesOfferService) {
    QTemporaryDir temp;
    const QString installDir = temp.filePath(QStringLiteral("Portable/abcdef012345"));
    writeDummyFile(QDir(installDir).filePath(QStringLiteral("install.ps1")), "# stub");

    QSettings settings(temp.filePath(QStringLiteral("desktop.ini")), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, temp.path(), temp.filePath(QStringLiteral("data")));
    auto *installBtn = window.findChild<QPushButton *>(QStringLiteral("installToMachine"));
    ASSERT_NE(installBtn, nullptr);
    // In build dir without install.ps1, button is hidden
    EXPECT_TRUE(installBtn->isHidden());

    // Simulate portable bundle cache directory (not installed at machine path)
    ashdesk::InstallerUiTestAccess::setServiceDirAndChecker(window, installDir, [](const QString &) { return false; });
    EXPECT_FALSE(installBtn->isHidden());
    EXPECT_EQ(installBtn->text(), QStringLiteral("安装到本机…"));

    // Clicking button opens InstallDialog sheet
    window.show();
    installBtn->click();
    QWidget *sheet = ashdesk::InstallerUiTestAccess::installSheet(window);
    ASSERT_NE(sheet, nullptr);
    EXPECT_FALSE(sheet->isHidden());
    QTest::keyClick(&window, Qt::Key_Escape);
    EXPECT_TRUE(sheet->isHidden());

    // Portable bundle mode suppresses offerService()
    const QByteArray prevBundleEnv = qgetenv("ASHDESK_BUNDLE_EXE");
    qputenv("ASHDESK_BUNDLE_EXE", QByteArray("C:\\Downloads\\AshDesk-setup.exe"));
    window.offerService();
    auto *svcSheet = window.findChild<QWidget *>(QStringLiteral("serviceInstallConfirm"));
    if (svcSheet) {
        EXPECT_TRUE(svcSheet->isHidden());
    }
    EXPECT_FALSE(settings.value(QStringLiteral("service/offered"), false).toBool());
    if (prevBundleEnv.isEmpty()) qunsetenv("ASHDESK_BUNDLE_EXE");
    else qputenv("ASHDESK_BUNDLE_EXE", prevBundleEnv);

    // When already installed at same directory, button hides
    ashdesk::InstallerUiTestAccess::setServiceDirAndChecker(window, installDir, [](const QString &) { return true; });
    EXPECT_TRUE(installBtn->isHidden());
}

TEST(DesktopInstallUi, EnglishTranslationsCoverInstallDialogAndMainWindowButton) {
    ashdesk::useLanguage(2);

    QTemporaryDir pkgDir;
    writeDummyFile(pkgDir.filePath(QStringLiteral("install.ps1")), "# stub");
    writeDummyFile(pkgDir.filePath(QStringLiteral("drivers/vdisplay/AshVD.inf")), "; inf");

    ashdesk::InstallDialog dlg(pkgDir.path());
    auto *cfgEdit = dlg.findChild<QLineEdit *>(QStringLiteral("installConfigEdit"));
    ASSERT_NE(cfgEdit, nullptr);
    cfgEdit->setText(QStringLiteral("bad_config"));
    expectNoUntranslatedChinese(collectScreenTexts(dlg));
    cfgEdit->clear();
    dlg.setElevatedRunner([](const ashdesk::ElevatedCommand &, const std::function<void(int)> &done) {
        done(0);
        return true;
    });
    dlg.findChild<QPushButton *>(QStringLiteral("installConfirmBtn"))->click();
    expectNoUntranslatedChinese(collectScreenTexts(dlg));

    QSettings settings(pkgDir.filePath(QStringLiteral("desktop.ini")), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, pkgDir.path(), pkgDir.filePath(QStringLiteral("data")));
    ashdesk::InstallerUiTestAccess::setServiceDirAndChecker(window, pkgDir.path(),
                                                            [](const QString &) { return false; });
    auto *installBtn = window.findChild<QPushButton *>(QStringLiteral("installToMachine"));
    ASSERT_NE(installBtn, nullptr);
    EXPECT_FALSE(installBtn->isHidden());
    expectNoUntranslatedChinese({installBtn->text(), installBtn->toolTip(), installBtn->accessibleName()});

    ashdesk::useLanguage(0);
}
