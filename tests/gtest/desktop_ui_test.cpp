#include "account_client.h"
#include "account_page.h"
#include "account_session_store.h"
#include "ashdesk_version.h"
#include "audio_devices.h"
#include "config_import_dialog.h"
#include "connection_history.h"
#include "controls.h"
#include "core_process.h"
#include "credential_vault.h"
#include "desktop_options.h"
#include "device_book.h"
#include "device_collection_view.h"
#include "device_sync.h"
#include "diagnostics.h"
#include "driver_install.h"
#include "e2ee_crypto.h"
#include "firewall.h"
#include "lan_discovery_controller.h"
#include "liquid_glass.h"
#include "main_window.h"
#include "manage_groups_dialog.h"
#include "pairing_dialog.h"
#include "probe_controller.h"
#include "secrets_passphrase_dialogs.h"
#include "secrets_sync.h"
#include "security_dialogs.h"
#include "settings_sync.h"
#include "settings_sync_codec.h"
#include "single_instance.h"
#include "update_controller.h"
#include "wake_controller.h"

#include <gtest/gtest.h>
#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFileDialog>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QGridLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMenu>
#include <QStandardPaths>
#include <QMessageBox>
#include <QMouseEvent>
#include <QNetworkDatagram>
#include <QPlainTextEdit>
#include <QWheelEvent>
#include <QPushButton>
#include <QProcess>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSpinBox>
#include <QStackedWidget>
#include <QSysInfo>
#include <QSystemTrayIcon>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>
#include <QTimer>
#include <QToolTip>
#include <QUdpSocket>
#include <QUrlQuery>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iostream>
#include <iterator>
#include <limits>
#include <numeric>
#include <utility>
#include <variant>
#include <vector>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <sddl.h>
#include <shellapi.h>
#endif

namespace ashdesk {
struct MainWindowTestAccess {
    static void setIdentityFilePicker(MainWindow &window, std::function<QString(bool out)> picker) {
        window.identityFilePicker_ = std::move(picker);
    }
    static void setHistoryCsvPathPicker(MainWindow &window, std::function<QString(const QString &suggestedName)> picker) {
        window.historyCsvPathPicker_ = std::move(picker);
    }
    static QString exportDiagnostics(MainWindow &window, const QString &target) {
        return window.exportDiagnosticsTo(target);
    }
    static QStringList appliedHostArgs(const MainWindow &window) {
        return window.appliedHostArgs_;
    }
    static void setServiceTestHooks(
        MainWindow &window, const QString &installDir,
        std::function<ServiceInspection(const QString &)> inspector,
        std::function<bool(const ElevatedCommand &, bool, const std::function<void(int)> &)> runner = {}) {
        window.serviceInstallDirOverride_ = installDir;
        window.serviceInspector_ = std::move(inspector);
        window.serviceElevatedRunner_ = std::move(runner);
        window.showService();
    }
    static void setHostStreamingPhase(MainWindow &window, const QString &phase) {
        window.hostPhase_ = phase;
    }
    static QString hostLogText(const MainWindow &window) {
        return window.hostLogLines_.join(u'\n');
    }
    static UpdateController &updateController(MainWindow &w) { return w.updateController_; }
    static void setInTray(MainWindow &w, bool v) { w.inTray_ = v; }
    static void setExternalUrlOpener(MainWindow &w, std::function<void(const QUrl &)> fn) {
        w.externalUrlOpener_ = std::move(fn);
    }
    static void setUpdateApplyLauncher(MainWindow &w, std::function<bool(const QString &, const QStringList &, bool)> fn) {
        w.updateApplyLauncher_ = std::move(fn);
    }
    static bool updateToastTimerActive(const MainWindow &w) { return w.updateToastTimer_.isActive(); }
    static int updateToastTimerInterval(const MainWindow &w) { return w.updateToastTimer_.interval(); }
    static bool lanToastTimerActive(const MainWindow &w) { return w.lanToastTimer_.isActive(); }
    static int lanToastTimerInterval(const MainWindow &w) { return w.lanToastTimer_.interval(); }
    static const LanDiscoveryController &lanDiscovery(const MainWindow &w) { return w.lanDiscovery_; }
    static const DeviceBook &deviceBook(const MainWindow &w) { return w.deviceBook_; }
    static DeviceBook &deviceBook(MainWindow &w) { return w.deviceBook_; }
    static PairedRevokeGuard *revokeGuard(const MainWindow &w) { return w.revokeGuard_; }
    static ProbeController &probeController(MainWindow &w) { return w.probeController_; }
    static const ProbeController &probeController(const MainWindow &w) { return w.probeController_; }
    static WakeController &wakeController(MainWindow &w) { return w.wakeController_; }
    static const WakeController &wakeController(const MainWindow &w) { return w.wakeController_; }
    static bool manageGroupsVisible(const MainWindow &w) {
        return w.manageGroupsSheet_ && !w.manageGroupsSheet_->isHidden();
    }
    static void setConfigFilePicker(MainWindow &w, std::function<QString()> picker) {
        w.configFilePicker_ = picker;
        if (w.importConfigDialog_) {
            w.importConfigDialog_->setFilePicker(std::move(picker));
        }
    }
    static void triggerDriverFailureForTest(MainWindow &w, const QString &driver, int code) {
        w.driverInstalled(driver, code);
    }
    static void setSaveDirPicker(MainWindow &w, std::function<QString(bool isVideo)> picker) {
        w.saveDirPicker_ = std::move(picker);
    }
    static void setDiagnosticsFilePicker(MainWindow &w, std::function<QString(const QString &)> picker) {
        w.diagnosticsFilePicker_ = std::move(picker);
    }
    static void triggerExportDiagnostics(MainWindow &w) {
        w.exportDiagnostics();
    }
    static AccountPage *accountPage(const MainWindow &w) { return w.accountPage_; }
    static AccountClient &accountClient(MainWindow &w) { return w.accountClient_; }
    static DeviceSyncEngine &deviceSync(MainWindow &w) { return w.deviceSync_; }
    static void setKeystoreFactory(std::function<std::unique_ptr<ISessionKeystore>()> factory) {
        MainWindow::testKeystoreFactory_ = std::move(factory);
    }
    static void setVaultKeystoreFactory(std::function<std::unique_ptr<IVaultKeystore>()> factory) {
        MainWindow::testVaultKeystoreFactory_ = std::move(factory);
    }
    static CredentialVault *credentialVault(const MainWindow &w) { return w.credentialVault_.get(); }
    static SecretsSyncEngine &secretsSync(MainWindow &w) { return w.secretsSync_; }
    static SettingsSyncEngine &settingsSync(MainWindow &w) { return w.settingsSync_; }
    static SecretsSetupDialog *secretsSetupDialog(const MainWindow &w) { return w.secretsSetupDialog_; }
    static SecretsUnlockDialog *secretsUnlockDialog(const MainWindow &w) { return w.secretsUnlockDialog_; }
    static SecretsRecoveryResetDialog *secretsRecoveryDialog(const MainWindow &w) { return w.secretsRecoveryDialog_; }
    static SecretsClearConfirmDialog *secretsClearDialog(const MainWindow &w) { return w.secretsClearDialog_; }
    static SecretsPskConflictDialog *secretsPskConflictDialog(const MainWindow &w) { return w.secretsPskConflictDialog_; }
};
} // namespace ashdesk

namespace {

bool waitUntil(const std::function<bool()> &predicate) {
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < 5000) QTest::qWait(10);
    return predicate();
}

template<typename T>
T *control(QWidget &window, const char *name) {
    auto *widget = window.findChild<T *>(name);
    if (!widget) ADD_FAILURE() << "Missing widget: " << name;
    return widget;
}

// 临时目录里的两份假核心（tests/gtest/fake_core.cpp），文件名和真核心相同，交给 MainWindow 当核心目录
struct FakeCores {
    QTemporaryDir directory;

    FakeCores() {
        const QFileInfo self(QCoreApplication::applicationFilePath());
        const QString suffix = self.suffix().isEmpty() ? QString() : '.' + self.suffix();
        for (const char *name : {"adrd_host", "adrd_client", "ashdesk_update"})
            EXPECT_TRUE(QFile::copy(self.dir().filePath("ashdesk_fake_core" + suffix), directory.filePath(name + suffix)));
    }

    void write(const QString &name, const QByteArray &content) const {
        QFile file(directory.filePath(name));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        ASSERT_EQ(file.write(content), content.size());
    }

    void remove(const QString &name) const { EXPECT_TRUE(QFile::remove(directory.filePath(name))) << name.toStdString(); }

    // 界面的数据目录（窗口的第三个参数用 directory/data）里放一份共享密钥：按地址连时界面就照旧带 --psk-stored，
    // 不走按号码认（docs/CrossDesk借鉴设计.md CD10）。假核心不读它，内容随便
    void storeKey() const {
        ASSERT_TRUE(QDir(directory.path()).mkpath("data"));
        write("data/psk.dpapi", "key");
    }

    // 假核心每次被拉起时记下的参数，一次一行。界面给“最近”列表问在线状态的那几次（--probe）什么时候来不一定，另算
    QStringList calls() const { return invocations(false); }
    QStringList probes() const { return invocations(true); }
    // 其中去连对方的客户端（按地址连的 --host …、按号码连的 --connect …）；主机、读设备表这些不算
    QStringList connections() const { return calls().filter(QRegularExpression(QStringLiteral("^--(host|connect) "))); }

    // 按号码连的假客户端从 stdin 读到的密码（--password -），一次一行
    QStringList typed() const {
        QFile file(directory.filePath("stdin.txt"));
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        return QString::fromLocal8Bit(file.readAll()).remove('\r').split('\n', Qt::SkipEmptyParts);
    }

    QStringList invocations(bool probes) const {
        QFile file(directory.filePath("calls.txt"));
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        QStringList result;
        for (const QString &call : QString::fromLocal8Bit(file.readAll()).remove('\r').split('\n', Qt::SkipEmptyParts)) {
            if (call.startsWith("--probe") == probes) {
                result << call;
            }
        }
        return result;
    }
};

// 一个窗口或对话框里给人看、给读屏读的全部文字，托盘菜单和托盘提示也算
QStringList screenTexts(const QWidget &root) {
    QStringList texts{root.windowTitle()};
    for (const auto *widget : root.findChildren<QWidget *>()) texts << widget->accessibleName() << widget->toolTip();
    for (const auto *label : root.findChildren<QLabel *>()) texts << label->text();
    for (const auto *button : root.findChildren<QAbstractButton *>()) texts << button->text();
    for (const auto *line : root.findChildren<QLineEdit *>()) texts << line->placeholderText();
    for (const auto *combo : root.findChildren<QComboBox *>()) {
        for (int i = 0; i < combo->count(); ++i) {
            QString text = combo->itemText(i);
            // 系统播放设备列表来自本机声卡驱动（如中文设备名）：剥去原始设备名后，仍检查“（未连接）”或“跟随系统”等界面文案是否漏译
            if (combo->objectName() == QLatin1String("audioOutput") && !combo->itemData(i).toString().isEmpty()) {
                const QString rawName = combo->itemData(i, Qt::UserRole + 1).toString();
                if (text == rawName) continue;
                if (!rawName.isEmpty()) text.replace(rawName, QString());
            }
            texts << text;
        }
    }
    for (const auto *action : root.findChildren<QAction *>()) texts << action->text() << action->toolTip();
    for (const auto *tray : root.findChildren<QSystemTrayIcon *>()) texts << tray->toolTip();
    return texts;
}

// 连接中浮层（设计稿 DS-03）上 phase 那一步：那一行、行上的字、前面的圈
struct ConnectStep {
    QWidget *row;
    QLabel *text;
    ashdesk::StepSpinner *mark;
};

ConnectStep connectStep(QWidget &window, const char *phase) {
    auto *row = control<QWidget>(window, (std::string(phase) + "Step").c_str());
    return {row, row->findChild<QLabel *>("stepText"), row->findChild<ashdesk::StepSpinner *>()};
}

// 浮层开着时正在转的那一步的字；浮层没开时为空
QString connectingNow(QWidget &window) {
    const auto *dialog = window.findChild<QWidget *>("connectingDialog");
    if (dialog == nullptr || !dialog->isVisible()) {
        return {};
    }
    for (const auto *mark : dialog->findChildren<ashdesk::StepSpinner *>()) {
        if (mark->state() == ashdesk::StepSpinner::State::Active) {
            return mark->parentWidget()->findChild<QLabel *>("stepText")->text();
        }
    }
    return {};
}

// 浮层上看得见的各步，从上往下，后面跟着它的样子：+ 打了勾，* 正在转，- 还没到。如 "lookup+ handshake* negotiate- configure- stream-"
QString connectingSteps(QWidget &window) {
    using State = ashdesk::StepSpinner::State;
    QStringList steps;
    for (const char *phase : {"lookup", "handshake", "accept", "negotiate", "configure", "stream"}) {
        const ConnectStep step = connectStep(window, phase);
        if (step.row->isHidden()) {
            continue;
        }
        const State state = step.mark->state();
        steps << QString::fromLatin1(phase) + QLatin1Char(state == State::Done ? '+' : state == State::Active ? '*' : '-');
    }
    return steps.join(' ');
}

// 一个键一个键地打，每一下都打在窗口里当时有焦点的控件上（动态码一格一位，打一位焦点就跳到下一格）
void typeKeys(QWidget &window, const char *keys) {
    for (const char *key = keys; *key != '\0'; ++key) {
        QWidget *focus = window.focusWidget();
        ASSERT_NE(focus, nullptr);
        QTest::keyClick(focus, *key);
    }
}

// 动态码 6 格（ashdesk::CodeInput）里填着的，从第一格往后连起来，空着的格不算
QString codeDigits(QWidget &input) {
    QString digits;
    for (int i = 0; i < 6; ++i) digits += control<QLineEdit>(input, qPrintable(QStringLiteral("otpDigit%1").arg(i)))->text();
    return digits;
}

// 往动态码的第一格里贴一整串：同点一下那一格（全选）再粘贴，不碰剪贴板
void pasteCode(QWidget &input, const QString &text) {
    auto *first = control<QLineEdit>(input, "otpDigit0");
    first->selectAll();
    first->insert(text);
}

// 窗口起的核心（客户端、主机、问“最近”在不在的探测）都停了
bool coresIdle(QWidget &window) {
    const QList<ashdesk::CoreProcess *> cores = window.findChildren<ashdesk::CoreProcess *>();
    return std::none_of(cores.begin(), cores.end(), [](const ashdesk::CoreProcess *core) { return core->busy(); });
}

// 核心的原始输出（CoreProcess::output，@ui 行不在其中），从建好这个对象起接下来的都收着
class CoreOutput {
public:
    explicit CoreOutput(ashdesk::CoreProcess *core) {
        QObject::connect(core, &ashdesk::CoreProcess::output, &context_, [this](const QString &text) { text_ += text; });
    }
    const QString &text() const { return text_; }

private:
    QString text_;
    QObject context_;  // 比 text_ 先析构：连接跟着断开，不会写进已经没了的 text_
};

// 假核心把收到的每条命令回显成一行 "command …"（从核心的输出里收，见 CoreOutput）：整条整条取出来，比较时不会把前缀当成命中
QStringList commandsSeen(const QString &output) {
    const QString marker = QStringLiteral("command ");
    QStringList commands;
    for (const QString &entry : output.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts)) {
        if (entry.startsWith(marker)) {
            commands << entry.mid(marker.size());
        }
    }
    return commands;
}

// 语言下拉里的“中文”是语言自己的名字，不算漏译
void expectNoChinese(QStringList texts) {
    texts.removeAll(QStringLiteral("中文"));
    const QRegularExpression chinese(QStringLiteral("[\\x{3000}-\\x{303f}\\x{4e00}-\\x{9fff}\\x{ff00}-\\x{ffef}]"));
    for (const QString &text : texts) EXPECT_FALSE(text.contains(chinese)) << text.toStdString();
}

void addDevice(ashdesk::MainWindow &window, const QString &name, const QString &address, bool checkInvalid = false) {
    control<QPushButton>(window, "addDevice")->click();
    auto *sheet = control<ashdesk::AddDeviceSheet>(window, "addDeviceSheet");
    ASSERT_TRUE(sheet->isVisible());
    auto *targetEdit = control<QLineEdit>(*sheet, "addTargetEdit");
    auto *nameEdit = control<QLineEdit>(*sheet, "addNameEdit");
    auto *confirmBtn = control<QPushButton>(*sheet, "confirmAddBtn");
    if (checkInvalid) {
        targetEdit->setText(QStringLiteral("bad target"));
        EXPECT_FALSE(confirmBtn->isEnabled());
        EXPECT_TRUE(control<QWidget>(*sheet, "addErrorBanner")->isVisible());
    }
    targetEdit->setText(address);
    nameEdit->setText(name);
    ASSERT_TRUE(confirmBtn->isEnabled());
    confirmBtn->click();
    EXPECT_FALSE(sheet->isVisible());
}

template<typename T>
T *findChildWithPrefix(QWidget &root, const QString &prefix) {
    for (T *w : root.findChildren<T *>()) {
        if (w->objectName().startsWith(prefix)) return w;
    }
    return nullptr;
}

QPushButton *openAndFindRowMenuButton(QWidget &window, QPushButton *moreBtn, const char *buttonName) {
    if (!moreBtn) {
        ADD_FAILURE() << "Missing moreBtn";
        return nullptr;
    }
    moreBtn->click();
    QTest::qWait(10);
    auto *menu = window.findChild<ashdesk::DeviceRowMenu *>("deviceRowMenu");
    if (!menu || !menu->isVisible()) {
        ADD_FAILURE() << "DeviceRowMenu did not open";
        return nullptr;
    }
    return menu->findChild<QPushButton *>(buttonName);
}

bool triggerRowMenuItem(QWidget &window, QPushButton *moreBtn, const char *buttonName) {
    QPushButton *btn = openAndFindRowMenuButton(window, moreBtn, buttonName);
    if (!btn) {
        if (auto *menu = window.findChild<ashdesk::DeviceRowMenu *>("deviceRowMenu")) menu->hide();
        return false;
    }
    btn->click();
    QTest::qWait(10);
    return true;
}

// Review aid only: captures every page in each appearance; restores the light glass look afterwards.
void saveSnapshots(ashdesk::MainWindow &window, const QString &directory) {
    ASSERT_TRUE(QDir().mkpath(directory));
    const struct {
        int theme;
        int material;
        const char *name;
    } looks[]{{1, 2, "light"}, {2, 2, "dark"}, {1, 0, "solid"}};
    for (const auto &look : looks) {
        control<QComboBox>(window, "theme")->setCurrentIndex(look.theme);
        control<QComboBox>(window, "material")->setCurrentIndex(look.material);
        for (int i = 0; i < 5; ++i) {
            control<QPushButton>(window, qPrintable(QString("nav%1").arg(i)))->click();
            QTest::qWait(20);
            EXPECT_TRUE(window.grab().save(QDir(directory).filePath(QString("%1-%2.png").arg(look.name).arg(i))));
        }
        control<QPushButton>(window, "nav2")->click();
        control<QPushButton>(window, "basicNav2")->click();
        QTest::qWait(20);
        EXPECT_TRUE(window.grab().save(QDir(directory).filePath(QString("%1-appearance.png").arg(look.name))));
        control<QPushButton>(window, "basicNav0")->click();
    }
    control<QComboBox>(window, "theme")->setCurrentIndex(1);
    control<QComboBox>(window, "material")->setCurrentIndex(2);
}

// Review aid only: with ASHDESK_UI_SNAPSHOT_DIR set, saves the current screen (or `dialog`, a dialog of the window)
// in the light and the dark theme.
void snapshot(ashdesk::MainWindow &window, const QString &name, QWidget *dialog = nullptr) {
    const QString directory = qEnvironmentVariable("ASHDESK_UI_SNAPSHOT_DIR");
    if (directory.isEmpty()) return;
    ASSERT_TRUE(QDir().mkpath(directory));
    auto *theme = control<QComboBox>(window, "theme");
    const int chosen = theme->currentIndex();
    const QList<QPair<int, QString>> looks{{1, "light"}, {2, "dark"}};
    for (const auto &[index, look] : looks) {
        theme->setCurrentIndex(index);
        QTest::qWait(80);
        EXPECT_TRUE((dialog ? dialog : &window)->grab().save(QDir(directory).filePath(name + '-' + look + ".png")));
    }
    theme->setCurrentIndex(chosen);
}

// 界面问“要不要装驱动”的对话框是排进事件循环再开的，测试没法在触发它的那一行同步作答。
// 这个对象活着的时候每 20 ms 看一次：对话框出来了就记下上面的文字，按 answers 里轮到的按钮作答，轮完了一律取消
struct DriverPrompts {
    QTimer poller;
    QList<QStringList> seen;

    DriverPrompts(ashdesk::MainWindow &window, const QList<QMessageBox::StandardButton> &answers, const QString &name) {
        QObject::connect(&poller, &QTimer::timeout, &poller, [this, &window, answers, name] {
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!dialog) return;
            // 存图要转一会儿事件循环，其间定时器不能再进来
            poller.stop();
            seen << screenTexts(*dialog);
            snapshot(window, QStringLiteral("%1-%2").arg(name).arg(seen.size()), dialog);
            QMessageBox::StandardButton answer = answers.value(seen.size() - 1, QMessageBox::Cancel);
            // 界面找得到安装脚本时，点“安装”会真的提权去跑它：测试里绝不能发生，改成取消并报失败
            if (answer == QMessageBox::Yes && !ashdesk::installDirectory().isEmpty()) {
                ADD_FAILURE() << "install.ps1 sits above the test binary; refusing to click Install";
                answer = QMessageBox::Cancel;
            }
            dialog->button(answer)->click();
            poller.start();
        });
        poller.start(20);
    }
};

double percentileMilliseconds(std::vector<qint64> samples, size_t percent = 95) {
    if (samples.empty()) return 0;
    std::sort(samples.begin(), samples.end());
    return double(samples[samples.size() * percent / 100]) / 1e6;
}

double compositionP95(const ashdesk::GlassStats &stats) {
    const auto count = std::min<size_t>(size_t(stats.compositions), stats.recentCompositionNanoseconds.size());
    return percentileMilliseconds({stats.recentCompositionNanoseconds.begin(),
                            stats.recentCompositionNanoseconds.begin() + qsizetype(count)});
}

} // namespace

// 测试放在匿名命名空间外面：同一个命名空间里函数定义后面跟着没展开的 TEST()，cppcheck 2.13 会给整份文件报 syntaxError
TEST(DesktopEndpoint, ParsesDirectAddressesAndRejectsUrlsOrInvalidPorts) {
    ashdesk::Endpoint endpoint;
    QString error;
    ASSERT_TRUE(ashdesk::parseEndpoint(" 192.0.2.8:44201 ", 44100, endpoint, error));
    EXPECT_EQ(endpoint.address(), "192.0.2.8:44201");
    ASSERT_TRUE(ashdesk::parseEndpoint("[2001:db8::8]:44202", 44100, endpoint, error));
    EXPECT_EQ(endpoint.host, "2001:db8::8");
    EXPECT_EQ(endpoint.port, 44202);
    ASSERT_TRUE(ashdesk::parseEndpoint("::1", 44100, endpoint, error));
    EXPECT_EQ(endpoint.address(), "[::1]:44100");
    ASSERT_TRUE(ashdesk::parseEndpoint("workstation.local", 44100, endpoint, error));
    EXPECT_EQ(endpoint.host, "workstation.local");
    const QStringList invalidInputs{"", "host:0", "host:70000", "https://host", "user@host", "host/path", "host?x=1", "two hosts"};
    for (const QString &invalid : invalidInputs) {
        EXPECT_FALSE(ashdesk::parseEndpoint(invalid, 44100, endpoint, error)) << invalid.toStdString();
        EXPECT_FALSE(error.isEmpty());
    }
}

// 主页地址栏报的三种错（设计稿文案表 DS-02）：设备代码不是 9 位、端口不在 1～65535、地址写法不对。
// 对方复制来的“设备代码 + 密码”整句、裸的 IPv6、主机名都能连；空着不算错
TEST(DesktopEndpoint, ConnectInputSaysWhetherTheDeviceCodeThePortOrTheAddressIsWrong) {
    const QString code = QStringLiteral("设备代码是 9 位数字");
    const QString port = QStringLiteral("端口要在 1～65535 之间");
    const QString address = QStringLiteral("地址写成 主机 或 主机:端口；IPv6 要带端口时加方括号，如 [2001:db8::1]:44100");
    const QList<QPair<QString, QString>> samples{
        {"", {}},
        {"   ", {}},
        {"123456789", {}},
        {"987 654 321", {}},
        {QStringLiteral("９８７-６５４-３２１"), {}},
        {QStringLiteral("设备代码 987 654 321，密码 2468 1357"), {}},
        {"192.0.2.8", {}},
        {" 192.0.2.8:44201 ", {}},
        {"workstation.local", {}},
        {"2001:db8::1", {}},
        {"::1", {}},
        {"[2001:db8::1]:44100", {}},
        {"12345678", code},
        {"023456789", code},
        {"1234567890", code},
        {"123 456 78", code},
        {"192.168.1.10:70000", port},
        {"host:0", port},
        {"[2001:db8::1]:0", port},
        {"[2001:db8::1]:99999", port},
        {"2001:db8::1:44100", address},
        {"https://host", address},
        {"user@host", code},
        {"host/path", address},
        {"host:+80", address},
        {"two hosts", address},
        {"two hosts:0", address},   // 主机不对时不说端口
        {"[nas]:80", address},
    };
    for (const auto &[input, expected] : samples) {
        EXPECT_EQ(ashdesk::validateConnectInput(input, 44100), expected) << input.toStdString();
    }
    // 添加设备也用 parseEndpoint：说的是同一句
    ashdesk::Endpoint endpoint;
    QString error;
    EXPECT_FALSE(ashdesk::parseEndpoint("host:70000", 44100, endpoint, error));
    EXPECT_EQ(error, port);
    EXPECT_FALSE(ashdesk::parseEndpoint("", 44100, endpoint, error));
    EXPECT_EQ(error, address);
    EXPECT_TRUE(ashdesk::parseEndpoint("[::1]:22", 44100, endpoint, error));
    EXPECT_TRUE(error.isEmpty());
}

TEST(DesktopArguments, SettingsReachTheCoreWithoutPlaintextSecretsOrShellExpansion) {
    QTemporaryDir directory;
    ashdesk::DesktopOptions options;
    options.authentication = 1;
    options.keyFile = directory.filePath("key with spaces.txt");
    options.viewOnly = true;
    options.audio = false;
    options.microphone = true;
    options.hostControl = false;
    options.fps = 120;
    const QStringList client = ashdesk::clientArguments({"192.0.2.1", 44201}, options);
    EXPECT_TRUE(client.contains("--ui-control"));
    EXPECT_TRUE(client.contains("--no-input"));
    EXPECT_TRUE(client.contains("--no-audio"));
    EXPECT_TRUE(client.contains("--mic"));
    EXPECT_FALSE(client.contains("--psk"));
    const qsizetype fileIndex = client.indexOf("--psk-file");
    ASSERT_GE(fileIndex, 0);
    EXPECT_EQ(client[fileIndex + 1], QFileInfo(options.keyFile).absoluteFilePath());
    const QStringList host = ashdesk::hostArguments(options);
    EXPECT_FALSE(host.contains("--inject"));
    EXPECT_FALSE(host.contains("--allow-plaintext"));
    EXPECT_TRUE(host.contains("--keep-desktop"));
    EXPECT_EQ(host[host.indexOf("--takeover-default") + 1], "deny");
    EXPECT_EQ(host[host.indexOf("--fps") + 1], "120");
    options.hostControl = true;
    EXPECT_TRUE(ashdesk::hostArguments(options).contains("--inject"));
    // 混合模式（文字无损清楚）默认开：不带选项（核心自己的默认就是开）；关掉才带 --no-text-tiles。
    // 客户端不参与这个开关（收到就贴），服务里那个主机跟界面走同一个开关
    EXPECT_TRUE(options.textTiles);
    EXPECT_FALSE(host.contains("--no-text-tiles"));
    EXPECT_FALSE(client.contains("--no-text-tiles"));
    options.textTiles = false;
    EXPECT_TRUE(ashdesk::hostArguments(options).contains("--no-text-tiles"));
    EXPECT_FALSE(ashdesk::clientArguments({"192.0.2.1", 44201}, options).contains("--no-text-tiles"));
    const auto serviceOff = ashdesk::serviceHostArguments(options, directory.path());
    ASSERT_TRUE(serviceOff.has_value());
    EXPECT_TRUE(serviceOff->contains("--no-text-tiles"));
    options.textTiles = true;
    const auto serviceOn = ashdesk::serviceHostArguments(options, directory.path());
    ASSERT_TRUE(serviceOn.has_value());
    EXPECT_FALSE(serviceOn->contains("--no-text-tiles"));
    // 端口转发默认不开：没填就不带这几个选项
    for (const char *off : {"--forward", "--socks5"}) EXPECT_FALSE(client.contains(off)) << off;
    EXPECT_FALSE(host.contains("--forward-allow"));
    options.forwardAllow = "192.168.1.10:3389,nas.local:445";
    options.forward = "13389=192.168.1.10:3389";
    options.socks5 = 1080;
    const QStringList forwardingHost = ashdesk::hostArguments(options);
    const QStringList forwardingClient = ashdesk::clientArguments({"192.0.2.1", 44201}, options);
    EXPECT_EQ(forwardingHost[forwardingHost.indexOf("--forward-allow") + 1], "192.168.1.10:3389,nas.local:445");
    EXPECT_EQ(forwardingClient[forwardingClient.indexOf("--forward") + 1], "13389=192.168.1.10:3389");
    EXPECT_EQ(forwardingClient[forwardingClient.indexOf("--socks5") + 1], "1080");
    // 客户端窗口上的文字跟界面语言走：中文是客户端的默认，不带选项
    options.language = 1;
    EXPECT_FALSE(ashdesk::clientArguments({"192.0.2.1", 44201}, options).contains("--lang"));
    options.language = 2;
    const QStringList englishClient = ashdesk::clientArguments({"192.0.2.1", 44201}, options);
    EXPECT_EQ(englishClient[englishClient.indexOf("--lang") + 1], "en");
}

TEST(DesktopArguments, PassesAppearanceOptionsToClient) {
    ashdesk::DesktopOptions options;
    const QStringList defClient = ashdesk::clientArguments({"192.0.2.1", 44201}, options);
    EXPECT_FALSE(defClient.contains(QStringLiteral("--theme")));
    EXPECT_FALSE(defClient.contains(QStringLiteral("--glass")));
    EXPECT_FALSE(defClient.contains(QStringLiteral("--reduce-motion")));

    options.theme = 1;
    options.material = 1;
    const QStringList lightFrost = ashdesk::clientArguments({"192.0.2.1", 44201}, options);
    ASSERT_TRUE(lightFrost.contains(QStringLiteral("--theme")));
    EXPECT_EQ(lightFrost[lightFrost.indexOf(QStringLiteral("--theme")) + 1], QStringLiteral("light"));
    ASSERT_TRUE(lightFrost.contains(QStringLiteral("--glass")));
    EXPECT_EQ(lightFrost[lightFrost.indexOf(QStringLiteral("--glass")) + 1], QStringLiteral("frost"));
    EXPECT_FALSE(lightFrost.contains(QStringLiteral("--reduce-motion")));

    options.theme = 2;
    options.material = 2;
    options.reduceTransparency = true;
    options.reduceMotion = true;
    const QStringList darkSolid = ashdesk::numberArguments({QStringLiteral("123456789"), {}}, options);
    ASSERT_TRUE(darkSolid.contains(QStringLiteral("--theme")));
    EXPECT_EQ(darkSolid[darkSolid.indexOf(QStringLiteral("--theme")) + 1], QStringLiteral("dark"));
    ASSERT_TRUE(darkSolid.contains(QStringLiteral("--glass")));
    EXPECT_EQ(darkSolid[darkSolid.indexOf(QStringLiteral("--glass")) + 1], QStringLiteral("solid"));
    EXPECT_TRUE(darkSolid.contains(QStringLiteral("--reduce-motion")));

    options.reduceTransparency = false;
    options.material = 0;
    const QStringList explicitSolid = ashdesk::directArguments({"192.0.2.1", 44100}, false, options);
    ASSERT_TRUE(explicitSolid.contains(QStringLiteral("--glass")));
    EXPECT_EQ(explicitSolid[explicitSolid.indexOf(QStringLiteral("--glass")) + 1], QStringLiteral("solid"));

    const QStringList host = ashdesk::hostArguments(options);
    EXPECT_FALSE(host.contains(QStringLiteral("--theme")));
    EXPECT_FALSE(host.contains(QStringLiteral("--glass")));
    EXPECT_FALSE(host.contains(QStringLiteral("--reduce-motion")));
}

TEST(DesktopArguments, PassesQualityPresetToClient) {
    ashdesk::DesktopOptions options;
    const QStringList balanced = ashdesk::clientArguments({"192.0.2.1", 44201}, options);
    ASSERT_TRUE(balanced.contains(QStringLiteral("--preset")));
    EXPECT_EQ(balanced[balanced.indexOf(QStringLiteral("--preset")) + 1], QStringLiteral("balanced"));

    options.qualityPreset = 0;
    const QStringList clear = ashdesk::numberArguments({QStringLiteral("123456789"), {}}, options);
    ASSERT_TRUE(clear.contains(QStringLiteral("--preset")));
    EXPECT_EQ(clear[clear.indexOf(QStringLiteral("--preset")) + 1], QStringLiteral("clear"));

    options.qualityPreset = 2;
    const QStringList smooth = ashdesk::directArguments({"192.0.2.1", 44100}, false, options);
    ASSERT_TRUE(smooth.contains(QStringLiteral("--preset")));
    EXPECT_EQ(smooth[smooth.indexOf(QStringLiteral("--preset")) + 1], QStringLiteral("smooth"));

    EXPECT_FALSE(ashdesk::hostArguments(options).contains(QStringLiteral("--preset")));
}

TEST(DesktopArguments, PassesPrefsFlagToClient) {
    QTemporaryDir directory;
    ashdesk::DesktopOptions options;
    EXPECT_TRUE(ashdesk::clientArguments({"192.0.2.1", 44201}, options).contains(QStringLiteral("--prefs")));
    EXPECT_TRUE(ashdesk::numberArguments({QStringLiteral("123456789"), {}}, options).contains(QStringLiteral("--prefs")));
    EXPECT_TRUE(ashdesk::directArguments({"192.0.2.1", 44100}, false, options).contains(QStringLiteral("--prefs")));

    EXPECT_FALSE(ashdesk::hostArguments(options).contains(QStringLiteral("--prefs")));
    const auto svc = ashdesk::serviceHostArguments(options, directory.path());
    ASSERT_TRUE(svc.has_value());
    EXPECT_FALSE(svc->contains(QStringLiteral("--prefs")));
    EXPECT_FALSE(ashdesk::identityArguments(true, directory.filePath("id.bin"), directory.path())
                     .contains(QStringLiteral("--prefs")));
}

TEST(DesktopArguments, SaveDirectoriesPersistForwardCliAndLocalize) {
    QTemporaryDir directory;
    QSettings settings(directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::DesktopOptions options = ashdesk::DesktopOptions::load(settings);
    EXPECT_TRUE(options.screenshotDir.isEmpty());
    EXPECT_TRUE(options.recordDir.isEmpty());
    EXPECT_EQ(ashdesk::displaySaveDir({}, false), QDir::toNativeSeparators(QStringLiteral("图片/AshDesk")));
    EXPECT_EQ(ashdesk::displaySaveDir({}, true), QDir::toNativeSeparators(QStringLiteral("视频/AshDesk")));
    const QString picsDefault = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (!picsDefault.isEmpty()) {
        EXPECT_EQ(ashdesk::displaySaveDir(QDir(picsDefault).filePath(QStringLiteral("AshDesk")), false),
                  QDir::toNativeSeparators(QStringLiteral("图片/AshDesk")));
    }
    const QString moviesDefault = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (!moviesDefault.isEmpty()) {
        EXPECT_EQ(ashdesk::displaySaveDir(QDir(moviesDefault).filePath(QStringLiteral("AshDesk")), true),
                  QDir::toNativeSeparators(QStringLiteral("视频/AshDesk")));
    }
    EXPECT_EQ(ashdesk::displaySaveDir(QStringLiteral("  /tmp/ash_shots  "), false),
              QDir::toNativeSeparators(QStringLiteral("/tmp/ash_shots")));

    const QStringList defaultClient = ashdesk::clientArguments({"192.0.2.1", 44201}, options);
    EXPECT_FALSE(defaultClient.contains(QStringLiteral("--shot-dir")));
    EXPECT_FALSE(defaultClient.contains(QStringLiteral("--record-dir")));
    EXPECT_FALSE(ashdesk::numberArguments({QStringLiteral("123456789"), {}}, options).contains(QStringLiteral("--shot-dir")));
    EXPECT_FALSE(ashdesk::directArguments({"192.0.2.1", 44100}, false, options).contains(QStringLiteral("--record-dir")));

    const QString shotDir = directory.filePath(QStringLiteral("sub/shots"));
    const QString recordDir = directory.filePath(QStringLiteral("sub/videos"));
    options.screenshotDir = shotDir;
    options.recordDir = recordDir;
    options.save(settings);
    const ashdesk::DesktopOptions reloaded = ashdesk::DesktopOptions::load(settings);
    EXPECT_EQ(reloaded.screenshotDir, shotDir);
    EXPECT_EQ(reloaded.recordDir, recordDir);

    const auto checkClientArgs = [&](const QStringList &args) {
        const qsizetype shotIdx = args.indexOf(QStringLiteral("--shot-dir"));
        ASSERT_GE(shotIdx, 0);
        ASSERT_LT(shotIdx + 1, args.size());
        EXPECT_EQ(args[shotIdx + 1], QDir::toNativeSeparators(shotDir));
        const qsizetype recIdx = args.indexOf(QStringLiteral("--record-dir"));
        ASSERT_GE(recIdx, 0);
        ASSERT_LT(recIdx + 1, args.size());
        EXPECT_EQ(args[recIdx + 1], QDir::toNativeSeparators(recordDir));
    };
    checkClientArgs(ashdesk::clientArguments({"192.0.2.1", 44201}, reloaded));
    checkClientArgs(ashdesk::numberArguments({QStringLiteral("123456789"), {}}, reloaded));
    checkClientArgs(ashdesk::directArguments({"192.0.2.1", 44100}, false, reloaded));
    EXPECT_FALSE(ashdesk::hostArguments(reloaded).contains(QStringLiteral("--shot-dir")));
    EXPECT_FALSE(ashdesk::hostArguments(reloaded).contains(QStringLiteral("--record-dir")));
    const auto svc = ashdesk::serviceHostArguments(reloaded, directory.path());
    ASSERT_TRUE(svc.has_value());
    EXPECT_FALSE(svc->contains(QStringLiteral("--shot-dir")));
    EXPECT_FALSE(svc->contains(QStringLiteral("--record-dir")));

    {
        QSettings uiSettings(directory.filePath("ui.ini"), QSettings::IniFormat);
        ashdesk::MainWindow window(uiSettings, directory.path(), directory.filePath("data"));
        window.show();
        control<QPushButton>(window, "nav2")->click();
        control<QPushButton>(window, "basicNav0")->click();
        auto *shotLabel = control<QLabel>(window, "screenshotDirLabel");
        auto *recLabel = control<QLabel>(window, "recordDirLabel");
        ASSERT_NE(shotLabel, nullptr);
        ASSERT_NE(recLabel, nullptr);
        EXPECT_EQ(shotLabel->text(), QDir::toNativeSeparators(QStringLiteral("图片/AshDesk")));
        EXPECT_EQ(recLabel->text(), QDir::toNativeSeparators(QStringLiteral("视频/AshDesk")));

        const QString pickedShot = directory.filePath(QStringLiteral("custom_shots"));
        const QString pickedRec = directory.filePath(QStringLiteral("custom_recs"));
        ashdesk::MainWindowTestAccess::setSaveDirPicker(window, [&](bool isVideo) {
            return isVideo ? pickedRec : pickedShot;
        });

        control<QPushButton>(window, "changeScreenshotDir")->click();
        EXPECT_EQ(shotLabel->text(), QDir::toNativeSeparators(pickedShot));
        EXPECT_EQ(control<QLabel>(window, "message")->text(), QStringLiteral("新开的会话生效"));

        control<QPushButton>(window, "changeRecordDir")->click();
        EXPECT_EQ(recLabel->text(), QDir::toNativeSeparators(pickedRec));
        EXPECT_EQ(control<QLabel>(window, "message")->text(), QStringLiteral("新开的会话生效"));

        const ashdesk::DesktopOptions savedUi = ashdesk::DesktopOptions::load(uiSettings);
        EXPECT_EQ(savedUi.screenshotDir, pickedShot);
        EXPECT_EQ(savedUi.recordDir, pickedRec);
        window.close();
    }

    const struct English {
        English() { ashdesk::useLanguage(2); }
        ~English() { ashdesk::useLanguage(1); }
    } english;
    EXPECT_EQ(ashdesk::displaySaveDir({}, false), QDir::toNativeSeparators(QStringLiteral("Pictures/AshDesk")));
    EXPECT_EQ(ashdesk::displaySaveDir({}, true), QDir::toNativeSeparators(QStringLiteral("Videos/AshDesk")));
    QSettings enSettings(directory.filePath("en.ini"), QSettings::IniFormat);
    ashdesk::MainWindow enWindow(enSettings, directory.path(), directory.filePath("en_data"));
    enWindow.show();
    control<QPushButton>(enWindow, "nav2")->click();
    control<QPushButton>(enWindow, "basicNav0")->click();
    EXPECT_EQ(control<QLabel>(enWindow, "screenshotDirLabel")->text(),
              QDir::toNativeSeparators(QStringLiteral("Pictures/AshDesk")));
    EXPECT_EQ(control<QLabel>(enWindow, "recordDirLabel")->text(),
              QDir::toNativeSeparators(QStringLiteral("Videos/AshDesk")));
    expectNoChinese(screenTexts(enWindow));
    enWindow.close();
}

TEST(DesktopArguments, PassesClipboardAllModeToClientAndHost) {
    QTemporaryDir directory;
    const auto expectClipArg = [](const QStringList &args, const QString &expected) {
        const qsizetype idx = args.indexOf(QStringLiteral("--clip"));
        ASSERT_GE(idx, 0);
        ASSERT_LT(idx + 1, args.size());
        EXPECT_EQ(args[idx + 1], expected);
    };

    ashdesk::DesktopOptions options;
    ASSERT_TRUE(options.clipboard);
    expectClipArg(ashdesk::clientArguments({"192.0.2.1", 44201}, options), QStringLiteral("all"));
    expectClipArg(ashdesk::numberArguments({QStringLiteral("123456789"), {}}, options), QStringLiteral("all"));
    expectClipArg(ashdesk::directArguments({"192.0.2.1", 44100}, false, options), QStringLiteral("all"));
    expectClipArg(ashdesk::hostArguments(options), QStringLiteral("all"));
    const auto svcOn = ashdesk::serviceHostArguments(options, directory.path());
    ASSERT_TRUE(svcOn.has_value());
    expectClipArg(*svcOn, QStringLiteral("all"));

    options.clipboard = false;
    expectClipArg(ashdesk::clientArguments({"192.0.2.1", 44201}, options), QStringLiteral("off"));
    expectClipArg(ashdesk::numberArguments({QStringLiteral("123456789"), {}}, options), QStringLiteral("off"));
    expectClipArg(ashdesk::directArguments({"192.0.2.1", 44100}, false, options), QStringLiteral("off"));
    expectClipArg(ashdesk::hostArguments(options), QStringLiteral("off"));
    const auto svcOff = ashdesk::serviceHostArguments(options, directory.path());
    ASSERT_TRUE(svcOff.has_value());
    expectClipArg(*svcOff, QStringLiteral("off"));

    QSettings uiSettings(directory.filePath("ui.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(uiSettings, directory.path(), directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav4")->click();
    auto *clipToggle = control<QCheckBox>(window, "clipboard");
    ASSERT_NE(clipToggle, nullptr);
    EXPECT_EQ(clipToggle->text(), QStringLiteral("同步剪贴板"));
    window.close();

    const struct English {
        English() { ashdesk::useLanguage(2); }
        ~English() { ashdesk::useLanguage(1); }
    } english;
    QSettings enSettings(directory.filePath("en.ini"), QSettings::IniFormat);
    ashdesk::MainWindow enWindow(enSettings, directory.path(), directory.filePath("en_data"));
    enWindow.show();
    control<QPushButton>(enWindow, "nav3")->click();
    control<QPushButton>(enWindow, "advNav4")->click();
    EXPECT_EQ(control<QCheckBox>(enWindow, "clipboard")->text(), QStringLiteral("Sync clipboard"));
    expectNoChinese(screenTexts(enWindow));
    enWindow.close();
}

TEST(DesktopArguments, LocalHostAndSwitchSidesPipeBridging) {
    const FakeCores cores;
    cores.write("known.txt", "trusted\n");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    const CoreOutput hostOutput(host);
    const CoreOutput clientOutput(client);

    // Host stopped: client launches WITHOUT --local-host
    control<QLineEdit>(window, "address")->setText(QStringLiteral("482 113 905"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return !cores.connections().isEmpty() && client->ready(); }));
    EXPECT_FALSE(cores.connections().last().contains(QStringLiteral("--local-host")));
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));

    // Host running + online + accept on: number connect gets --local-host <num>@<srv> --local-name;
    // direct IP connect gets --local-host :<port> --local-name
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    host->consume("@ui number id=123456789 online=1\n");

    control<QLineEdit>(window, "address")->setText(QStringLiteral("482 113 905"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return cores.connections().size() >= 2 && host->ready() && client->ready(); }));
    EXPECT_TRUE(cores.connections().last().contains(QStringLiteral("--local-host 123456789@")));
    EXPECT_TRUE(cores.connections().last().contains(QStringLiteral("--local-name")));

    // Bridge switch-prepare / switch-prepared / switch-commit & switch-cancel state machine
    const QString id = QStringLiteral("0123456789abcdef0123456789abcdef");
    const QString otherId = QStringLiteral("11111111111111111111111111111111");
    const QString key = QStringLiteral("00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff");

    // Trailing \n after parseCoreMessage unescaping must be rejected by \A...\z regex
    client->consume(QStringLiteral("@ui switch-prepare id=%1\\n key=%2 name=Bad\\sId\n").arg(id, key).toUtf8());
    client->consume(QStringLiteral("@ui switch-prepare id=%1 key=%2\\n name=Bad\\sKey\n").arg(otherId, key).toUtf8());
    ASSERT_TRUE(waitUntil([&] {
        return clientOutput.text().contains(QStringLiteral("command switch-prepared %1 0").arg(otherId));
    }));
    QTest::qWait(30);
    EXPECT_FALSE(hostOutput.text().contains(QStringLiteral("Bad")));

    // Non-ASCII + oversized name must be sanitized to printable ASCII (0x21..0x7E) <= 128 bytes
    const QString longName = QStringLiteral("设计部-工作站 ") + QString(150, QLatin1Char('A'));
    client->consume(QStringLiteral("@ui switch-prepare id=%1 key=%2 name=%3\n").arg(id, key, longName).toUtf8());
    ASSERT_TRUE(waitUntil([&] {
        return hostOutput.text().contains(QStringLiteral("command switch-grant %1 %2 ").arg(id, key));
    }));
    const QString grantPrefix = QStringLiteral("command switch-grant %1 %2 ").arg(id, key);
    const QString hostOutText = hostOutput.text();
    const qsizetype grantIdx = hostOutText.lastIndexOf(grantPrefix);
    ASSERT_GE(grantIdx, 0);
    const qsizetype grantLineEnd = hostOutText.indexOf(u'\n', grantIdx);
    ASSERT_GT(grantLineEnd, grantIdx);
    const QString emittedName = hostOutText.mid(grantIdx + grantPrefix.size(),
                                                grantLineEnd - (grantIdx + grantPrefix.size())).trimmed();
    EXPECT_LE(emittedName.toUtf8().size(), 128);
    EXPECT_FALSE(emittedName.isEmpty());
    const QByteArray emittedBytes = emittedName.toUtf8();
    for (const char ch : emittedBytes) {
        const int byteVal = static_cast<unsigned char>(ch);
        EXPECT_GE(byteVal, 0x21);
        EXPECT_LE(byteVal, 0x7E);
    }

    // switch-commit BEFORE switch-prepared and mismatched switch-prepared id must be ignored
    client->consume(QStringLiteral("@ui switch-commit id=%1\n").arg(id).toUtf8());
    host->consume(QStringLiteral("@ui switch-prepared id=%1 ok=1\n").arg(otherId).toUtf8());
    QTest::qWait(30);
    EXPECT_FALSE(hostOutput.text().contains(QStringLiteral("command switch-commit %1").arg(id)));
    EXPECT_FALSE(clientOutput.text().contains(QStringLiteral("command switch-prepared %1 1").arg(otherId)));

    // Matching switch-prepared unlocks switch-commit once and consumes pendingSwitchId_
    host->consume(QStringLiteral("@ui switch-prepared id=%1 ok=1\n").arg(id).toUtf8());
    ASSERT_TRUE(waitUntil([&] {
        return clientOutput.text().contains(QStringLiteral("command switch-prepared %1 1").arg(id));
    }));
    client->consume(QStringLiteral("@ui switch-commit id=%1\n").arg(otherId).toUtf8());
    QTest::qWait(30);
    EXPECT_FALSE(hostOutput.text().contains(QStringLiteral("command switch-commit %1").arg(otherId)));

    client->consume(QStringLiteral("@ui switch-commit id=%1\n").arg(id).toUtf8());
    ASSERT_TRUE(waitUntil([&] {
        return hostOutput.text().contains(QStringLiteral("command switch-commit %1").arg(id));
    }));
    client->consume(QStringLiteral("@ui switch-cancel id=%1\n").arg(id).toUtf8());
    QTest::qWait(30);
    EXPECT_FALSE(hostOutput.text().contains(QStringLiteral("command switch-revoke %1").arg(id)));

    // switch-cancel on an active prepared/pending switch forwards switch-revoke once
    client->consume(QStringLiteral("@ui switch-prepare id=%1 key=%2 name=Lab\\sPC\n").arg(otherId, key).toUtf8());
    ASSERT_TRUE(waitUntil([&] {
        return hostOutput.text().contains(QStringLiteral("command switch-grant %1 %2 Lab\\sPC").arg(otherId, key));
    }));
    client->consume(QStringLiteral("@ui switch-cancel id=%1\n").arg(otherId).toUtf8());
    ASSERT_TRUE(waitUntil([&] {
        return hostOutput.text().contains(QStringLiteral("command switch-revoke %1").arg(otherId));
    }));

    // When accept is off (hostAccepting_ == false), switch-prepare replies 0 directly without sending switch-grant
    host->consume("@ui accept on=0\n");
    const QString deniedId = QStringLiteral("fedcba9876543210fedcba9876543210");
    client->consume(QStringLiteral("@ui switch-prepare id=%1 key=%2 name=Lab\\sPC\n").arg(deniedId, key).toUtf8());
    ASSERT_TRUE(waitUntil([&] {
        return clientOutput.text().contains(QStringLiteral("command switch-prepared %1 0").arg(deniedId));
    }));
    EXPECT_FALSE(hostOutput.text().contains(deniedId));

    // Cross-server connection must advertise local signalServer(options_), NOT the peer's @server
    host->consume("@ui accept on=1\n");
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    control<QLineEdit>(window, "address")->setText(QStringLiteral("482113905@peer-sig.example:44200?key=%1").arg(key));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return cores.connections().size() >= 3 && client->ready(); }));
    const QString expectedLocalSignal = ashdesk::signalServer(ashdesk::DesktopOptions::load(settings));
    EXPECT_TRUE(cores.connections().last().contains(QStringLiteral("--local-host 123456789@%1").arg(expectedLocalSignal)));
    EXPECT_FALSE(cores.connections().last().contains(QStringLiteral("--local-host 123456789@peer-sig.example")));

    // Direct IP connection gets --local-host :<port> when accept is restored
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    control<QLineEdit>(window, "address")->setText(QStringLiteral("127.0.0.1:44100"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return cores.connections().size() >= 4 && client->ready(); }));
    EXPECT_TRUE(cores.connections().last().contains(QStringLiteral("--local-host :44100")));

    client->stop();
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy() && !host->busy(); }));
    window.close();
}

TEST(DesktopArguments, GrabKeysPersistenceAndUiControlSync) {
    const FakeCores cores;
    const QString ini = cores.directory.filePath("desktop.ini");
    const ashdesk::Endpoint endpoint{"192.0.2.1", 44201};
    const ashdesk::NumberTarget target{"123456789", "12345678"};

    ashdesk::DesktopOptions options;
    EXPECT_EQ(options.grabKeys, 0);
    EXPECT_FALSE(ashdesk::hostArguments(options).contains("--grab-keys"));
#ifdef Q_OS_MACOS
    EXPECT_EQ(ashdesk::clientArguments(endpoint, options)[ashdesk::clientArguments(endpoint, options).indexOf("--grab-keys") + 1],
              QStringLiteral("fullscreen"));
#else
    EXPECT_FALSE(ashdesk::clientArguments(endpoint, options).contains("--grab-keys"));
#endif

    for (const auto &[val, flag] : {std::pair{1, "always"}, std::pair{2, "off"}}) {
        options.grabKeys = val;
        EXPECT_FALSE(ashdesk::hostArguments(options).contains("--grab-keys"));
        for (const QStringList &args : {ashdesk::clientArguments(endpoint, options), ashdesk::numberArguments(target, options),
                                        ashdesk::directArguments(endpoint, true, options)}) {
#ifdef Q_OS_MACOS
            if (val == 2) {
                EXPECT_FALSE(args.contains("--grab-keys"));
                continue;
            }
#endif
            const qsizetype idx = args.indexOf("--grab-keys");
            ASSERT_GE(idx, 0);
            EXPECT_EQ(args.value(idx + 1), QLatin1String(flag));
        }
    }

    // 越界钳位与配置往返
    {
        QSettings bad(ini, QSettings::IniFormat);
        bad.setValue("input/grabKeys", 99);
        bad.sync();
        EXPECT_EQ(ashdesk::DesktopOptions::load(bad).grabKeys, 2);
        bad.setValue("input/grabKeys", -5);
        bad.sync();
        EXPECT_EQ(ashdesk::DesktopOptions::load(bad).grabKeys, 0);
    }

    cores.storeKey();
    QSettings settings(ini, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");

    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    control<QLineEdit>(window, "address")->setText(QStringLiteral("192.0.2.1:44201"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return client->busy() && cores.calls().size() >= 2; }));
    const qsizetype callsBeforePref = cores.calls().size();

    // @ui pref grab_keys=... 仅写入配置，绝不触发 syncHostSettings() 重启主机
    client->consume("@ui pref grab_keys=always\n");
    EXPECT_EQ(settings.value("input/grabKeys").toInt(), 1);
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).grabKeys, 1);
    EXPECT_TRUE(host->busy());
    EXPECT_EQ(cores.calls().size(), callsBeforePref);

    client->consume("@ui pref grab_keys=off\n");
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).grabKeys, 2);

    client->consume("@ui pref grab_keys=fullscreen\n");
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).grabKeys, 0);
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopArguments, SwapCtrlCmdRememberedPerPeer) {
    const FakeCores cores;
    const QString ini = cores.directory.filePath("desktop.ini");
    const ashdesk::Endpoint ep1{"192.0.2.1", 44100};
    const ashdesk::Endpoint ep6{"[2001:DB8::1]", 44100};
    const ashdesk::NumberTarget num1{"123456789", "12345678"};
    const ashdesk::NumberTarget num2{"987654321", "12345678"};

    // 规范化键与未覆盖默认不带 --swap-ctrl-cmd
    EXPECT_EQ(ashdesk::normalizePeerKey(" 123 456 789 "), QStringLiteral("123456789"));
    EXPECT_EQ(ashdesk::normalizePeerKey("MyHost.local"), QStringLiteral("myhost.local:44100"));
    EXPECT_EQ(ashdesk::normalizePeerKey("[2001:DB8::1]:44100"), QStringLiteral("[2001:db8::1]:44100"));

    ashdesk::DesktopOptions opts;
    EXPECT_FALSE(ashdesk::clientArguments(ep1, opts).contains("--swap-ctrl-cmd"));
    EXPECT_FALSE(ashdesk::numberArguments(num1, opts).contains("--swap-ctrl-cmd"));
    EXPECT_FALSE(ashdesk::directArguments(ep1, false, opts).contains("--swap-ctrl-cmd"));
    EXPECT_FALSE(ashdesk::hostArguments(opts).contains("--swap-ctrl-cmd"));

    // IPv6 与空格设备代码做 INI/URL 安全编码且往返不丢；超出 256 条裁剪最早项
    opts.setSwapCtrlCmdForPeer("[2001:db8::1]:44100", false);
    for (int i = 0; i < 260; ++i) {
        opts.setSwapCtrlCmdForPeer(QStringLiteral("10.0.%1.%2:44100").arg(i / 256).arg(i % 256), (i % 2) == 0);
    }
    EXPECT_EQ(opts.swapCtrlCmdByPeer.size(), ashdesk::kMaxSwapCtrlCmdPeers);
    EXPECT_FALSE(opts.swapCtrlCmdForPeer("[2001:db8::1]:44100").has_value());
    EXPECT_FALSE(opts.swapCtrlCmdForPeer("10.0.0.0:44100").has_value());
    EXPECT_TRUE(opts.swapCtrlCmdForPeer("10.0.1.3:44100").has_value());

    // 连接设备 123 456 789 期间收到 @ui pref swap_ctrl_cmd=off，按设备记住且不重启主机
    cores.write("known.txt", "trusted");
    QSettings settings(ini, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));

    control<QLineEdit>(window, "address")->setText(QStringLiteral("123 456 789"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return client->busy() && cores.calls().size() >= 2; }));
    const qsizetype callsBeforePref = cores.calls().size();

    client->consume("@ui pref swap_ctrl_cmd=off\n");
    EXPECT_TRUE(host->busy());
    EXPECT_EQ(cores.calls().size(), callsBeforePref);

    const ashdesk::DesktopOptions saved = ashdesk::DesktopOptions::load(settings);
    EXPECT_EQ(saved.swapCtrlCmdForPeer("123456789"), std::optional<bool>(false));
    EXPECT_FALSE(saved.swapCtrlCmdForPeer("987654321").has_value());
    EXPECT_FALSE(saved.swapCtrlCmdForPeer("192.0.2.1:44100").has_value());

    const QStringList num1Args = ashdesk::numberArguments(num1, saved);
    const qsizetype swapIdx = num1Args.indexOf("--swap-ctrl-cmd");
    ASSERT_GE(swapIdx, 0);
    EXPECT_EQ(num1Args.value(swapIdx + 1), QStringLiteral("off"));
    EXPECT_FALSE(ashdesk::numberArguments(num2, saved).contains("--swap-ctrl-cmd"));
    EXPECT_FALSE(ashdesk::clientArguments(ep1, saved).contains("--swap-ctrl-cmd"));
    EXPECT_FALSE(ashdesk::directArguments(ep6, false, saved).contains("--swap-ctrl-cmd"));

    // IPv6 地址偏好也能持久化并带入 directArguments
    ashdesk::DesktopOptions v6Opts = saved;
    v6Opts.setSwapCtrlCmdForPeer("[2001:DB8::1]:44100", true);
    {
        QSettings v6Settings(ini, QSettings::IniFormat);
        v6Opts.save(v6Settings);
    }
    const QSettings v6ReadSettings(ini, QSettings::IniFormat);
    const ashdesk::DesktopOptions v6Loaded = ashdesk::DesktopOptions::load(v6ReadSettings);
    EXPECT_EQ(v6Loaded.swapCtrlCmdForPeer("[2001:db8::1]:44100"), std::optional<bool>(true));
    const QStringList v6Args = ashdesk::directArguments(ep6, false, v6Loaded);
    const qsizetype v6Idx = v6Args.indexOf("--swap-ctrl-cmd");
    ASSERT_GE(v6Idx, 0);
    EXPECT_EQ(v6Args.value(v6Idx + 1), QStringLiteral("on"));

    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopArguments, KeyboardModeDefaultAndPrefSync) {
    const FakeCores cores;
    const QString ini = cores.directory.filePath("desktop.ini");
    const ashdesk::Endpoint endpoint{"192.0.2.1", 44201};
    const ashdesk::NumberTarget target{"123456789", "12345678"};

    const auto hasKbdMode = [](const QStringList &args, const QString &expected) {
        const qsizetype idx = args.indexOf("--kbd-mode");
        return idx >= 0 && args.value(idx + 1) == expected;
    };

    const ashdesk::DesktopOptions defaultOptions;
    EXPECT_EQ(defaultOptions.kbdMode, 1);
    for (const QStringList &args : {ashdesk::clientArguments(endpoint, defaultOptions),
                                    ashdesk::numberArguments(target, defaultOptions),
                                    ashdesk::directArguments(endpoint, true, defaultOptions)}) {
        EXPECT_TRUE(hasKbdMode(args, QStringLiteral("unicode")));
    }
    EXPECT_FALSE(ashdesk::hostArguments(defaultOptions).contains("--kbd-mode"));
    const auto defaultSvcHost = ashdesk::serviceHostArguments(defaultOptions, cores.directory.path());
    ASSERT_TRUE(defaultSvcHost.has_value());
    EXPECT_FALSE(defaultSvcHost->contains("--kbd-mode"));

    // 未知值回退到按字符（1），"key" 读回按键位（0）
    {
        QSettings probe(ini, QSettings::IniFormat);
        probe.setValue("input/kbdMode", "unknown");
        probe.sync();
        EXPECT_EQ(ashdesk::DesktopOptions::load(probe).kbdMode, 1);
        probe.setValue("input/kbdMode", "key");
        probe.sync();
        EXPECT_EQ(ashdesk::DesktopOptions::load(probe).kbdMode, 0);
        probe.remove("input/kbdMode");
        probe.sync();
    }

    cores.storeKey();
    QSettings settings(ini, QSettings::IniFormat);
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).kbdMode, 1);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");

    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    control<QLineEdit>(window, "address")->setText(QStringLiteral("192.0.2.1:44201"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return client->busy() && cores.calls().size() >= 2; }));
    const qsizetype callsBeforePref = cores.calls().size();

    // @ui pref kbd_mode=key 仅写入配置，绝不触发 syncHostSettings() 重启主机
    client->consume("@ui pref kbd_mode=key\n");
    EXPECT_EQ(settings.value("input/kbdMode").toString(), QStringLiteral("key"));
    EXPECT_TRUE(host->busy());
    EXPECT_EQ(cores.calls().size(), callsBeforePref);

    const ashdesk::DesktopOptions keyOptions = ashdesk::DesktopOptions::load(settings);
    EXPECT_EQ(keyOptions.kbdMode, 0);
    for (const QStringList &args : {ashdesk::clientArguments(endpoint, keyOptions),
                                    ashdesk::numberArguments(target, keyOptions),
                                    ashdesk::directArguments(endpoint, true, keyOptions)}) {
        EXPECT_TRUE(hasKbdMode(args, QStringLiteral("scancode")));
    }
    EXPECT_FALSE(ashdesk::hostArguments(keyOptions).contains("--kbd-mode"));
    const auto keySvcHost = ashdesk::serviceHostArguments(keyOptions, cores.directory.path());
    ASSERT_TRUE(keySvcHost.has_value());
    EXPECT_FALSE(keySvcHost->contains("--kbd-mode"));

    client->consume("@ui pref kbd_mode=char\n");
    EXPECT_EQ(settings.value("input/kbdMode").toString(), QStringLiteral("char"));
    EXPECT_TRUE(host->busy());
    EXPECT_EQ(cores.calls().size(), callsBeforePref);
    const ashdesk::DesktopOptions charOptions = ashdesk::DesktopOptions::load(settings);
    EXPECT_EQ(charOptions.kbdMode, 1);
    EXPECT_TRUE(hasKbdMode(ashdesk::clientArguments(endpoint, charOptions), QStringLiteral("unicode")));

    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopArguments, LocalImeDefaultAndModeLinkage) {
    const FakeCores cores;
    const QString ini = cores.directory.filePath("desktop.ini");
    const ashdesk::Endpoint endpoint{"192.0.2.1", 44201};
    const ashdesk::NumberTarget target{"123456789", "12345678"};

    const auto hasKbdMode = [](const QStringList &args, const QString &expected) {
        const qsizetype idx = args.indexOf("--kbd-mode");
        return idx >= 0 && args.value(idx + 1) == expected;
    };

    const ashdesk::DesktopOptions defaultOptions;
    EXPECT_TRUE(defaultOptions.localIme);
    EXPECT_EQ(defaultOptions.kbdMode, 1);
    for (const QStringList &args : {ashdesk::clientArguments(endpoint, defaultOptions),
                                    ashdesk::numberArguments(target, defaultOptions),
                                    ashdesk::directArguments(endpoint, true, defaultOptions)}) {
        EXPECT_TRUE(hasKbdMode(args, QStringLiteral("unicode")));
        EXPECT_TRUE(args.contains("--local-ime"));
    }
    EXPECT_FALSE(ashdesk::hostArguments(defaultOptions).contains("--local-ime"));
    const auto defaultSvcHost = ashdesk::serviceHostArguments(defaultOptions, cores.directory.path());
    ASSERT_TRUE(defaultSvcHost.has_value());
    EXPECT_FALSE(defaultSvcHost->contains("--local-ime"));

    // 畸形 desktop.ini（kbdMode=key + localIme=true 或 kbdMode=char + localIme=false）加载时自动规整为双向一致
    {
        QSettings bad(ini, QSettings::IniFormat);
        bad.setValue("input/kbdMode", "key");
        bad.setValue("input/localIme", true);
        bad.sync();
        const ashdesk::DesktopOptions normKey = ashdesk::DesktopOptions::load(bad);
        EXPECT_EQ(normKey.kbdMode, 0);
        EXPECT_FALSE(normKey.localIme);

        bad.setValue("input/kbdMode", "char");
        bad.setValue("input/localIme", false);
        bad.sync();
        const ashdesk::DesktopOptions normChar = ashdesk::DesktopOptions::load(bad);
        EXPECT_EQ(normChar.kbdMode, 1);
        EXPECT_TRUE(normChar.localIme);

        bad.remove("input/kbdMode");
        bad.remove("input/localIme");
        bad.sync();
    }

    cores.storeKey();
    QSettings settings(ini, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");

    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    control<QLineEdit>(window, "address")->setText(QStringLiteral("192.0.2.1:44201"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return client->busy() && cores.calls().size() >= 2; }));
    const qsizetype callsBeforePref = cores.calls().size();

    // @ui pref local_ime=0 同步切到对方输入法与按键位，并仅落盘不重启主机
    client->consume("@ui pref local_ime=0\n");
    EXPECT_FALSE(settings.value("input/localIme").toBool());
    EXPECT_EQ(settings.value("input/kbdMode").toString(), QStringLiteral("key"));
    EXPECT_TRUE(host->busy());
    EXPECT_EQ(cores.calls().size(), callsBeforePref);

    const ashdesk::DesktopOptions remoteOptions = ashdesk::DesktopOptions::load(settings);
    EXPECT_FALSE(remoteOptions.localIme);
    EXPECT_EQ(remoteOptions.kbdMode, 0);
    for (const QStringList &args : {ashdesk::clientArguments(endpoint, remoteOptions),
                                    ashdesk::numberArguments(target, remoteOptions),
                                    ashdesk::directArguments(endpoint, true, remoteOptions)}) {
        EXPECT_TRUE(hasKbdMode(args, QStringLiteral("scancode")));
        EXPECT_FALSE(args.contains("--local-ime"));
    }
    EXPECT_FALSE(ashdesk::hostArguments(remoteOptions).contains("--local-ime"));
    const auto remoteSvcHost = ashdesk::serviceHostArguments(remoteOptions, cores.directory.path());
    ASSERT_TRUE(remoteSvcHost.has_value());
    EXPECT_FALSE(remoteSvcHost->contains("--local-ime"));

    // @ui pref local_ime=1 同步切回本机输入法与按字符
    client->consume("@ui pref local_ime=1\n");
    EXPECT_TRUE(settings.value("input/localIme").toBool());
    EXPECT_EQ(settings.value("input/kbdMode").toString(), QStringLiteral("char"));
    EXPECT_TRUE(host->busy());
    EXPECT_EQ(cores.calls().size(), callsBeforePref);

    const ashdesk::DesktopOptions localOptions = ashdesk::DesktopOptions::load(settings);
    EXPECT_TRUE(localOptions.localIme);
    EXPECT_EQ(localOptions.kbdMode, 1);
    EXPECT_TRUE(hasKbdMode(ashdesk::clientArguments(endpoint, localOptions), QStringLiteral("unicode")));
    EXPECT_TRUE(ashdesk::clientArguments(endpoint, localOptions).contains("--local-ime"));

    // 反向经由 kbd_mode=key / char 同样联动 localIme
    client->consume("@ui pref kbd_mode=key\n");
    EXPECT_FALSE(settings.value("input/localIme").toBool());
    EXPECT_FALSE(ashdesk::DesktopOptions::load(settings).localIme);
    client->consume("@ui pref kbd_mode=char\n");
    EXPECT_TRUE(settings.value("input/localIme").toBool());
    EXPECT_TRUE(ashdesk::DesktopOptions::load(settings).localIme);

    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

// 全彩 4:4:4：控制别人时的设置，默认关。开着时三种连法（按地址、按号码、按地址连按号码认）的客户端都带 --yuv444，
// 主机不带；存了再读回来还是开着
TEST(DesktopArguments, FullColorOptionReachesClientCommandLinesOnly) {
    QTemporaryDir directory;
    const QString path = directory.filePath("desktop.ini");
    const ashdesk::Endpoint endpoint{"192.0.2.1", 44201};
    const ashdesk::NumberTarget target{"123456789", "12345678"};
    const auto clients = [&](const ashdesk::DesktopOptions &options) {
        return QList<QStringList>{ashdesk::clientArguments(endpoint, options), ashdesk::numberArguments(target, options),
                                  ashdesk::directArguments(endpoint, true, options)};
    };
    ashdesk::DesktopOptions options;
    EXPECT_FALSE(options.yuv444);
    for (const QStringList &client : clients(options)) EXPECT_FALSE(client.contains("--yuv444")) << client.join(' ').toStdString();
    {
        QSettings settings(path, QSettings::IniFormat);
        EXPECT_FALSE(ashdesk::DesktopOptions::load(settings).yuv444);   // 没存过：默认关
        options.yuv444 = true;
        options.save(settings);
    }
    QSettings restored(path, QSettings::IniFormat);
    const ashdesk::DesktopOptions loaded = ashdesk::DesktopOptions::load(restored);
    ASSERT_TRUE(loaded.yuv444);
    for (const QStringList &client : clients(loaded)) EXPECT_TRUE(client.contains("--yuv444")) << client.join(' ').toStdString();
    EXPECT_FALSE(ashdesk::hostArguments(loaded).contains("--yuv444"));
    const auto service = ashdesk::serviceHostArguments(loaded, directory.path());
    ASSERT_TRUE(service.has_value());
    EXPECT_FALSE(service->contains("--yuv444"));
}

// 「主机允许转发到」的样本，和引擎 tests/test_fwd.c 的 k_allow_good / k_allow_bad 是同一张表，改一边就改另一边
const char *const kForwardAllowGood[] = {
    "127.0.0.1:3389", "[::1]:22", "NAS.Local:445", "localhost:8080", "100.64.0.1:22", "192.168.1.20:445",
    "[2001:db8::1]:22", "[::ffff:127.0.0.1]:80", "host-1.example.com:65535",
};
const char *const kForwardAllowBad[] = {
    "", "127.0.0.1", "127.0.0.1:", "127.0.0.1:0", "127.0.0.1:65536", "127.0.0.1:+80", "127.0.0.1:80x", ":80",
    "::1:22", "[::1]", "[]:80", "[127.0.0.1]:80", "[nas]:80", "[::1%1]:22", "*:3389", "*.local:445", "a b:80",
    "0.0.0.0:3389", "0.1.2.3:80", "[::]:3389", "169.254.169.254:80", "169.254.0.1:80", "[::ffff:169.254.169.254]:80",
    "[::ffff:0.0.0.0]:80", "[fd00:ec2::254]:80", "[fe80::1]:22", "224.0.0.1:80", "239.255.255.250:1900", "255.255.255.255:80",
    "[ff02::1]:80", "127.0.0.1:3389,", ",127.0.0.1:3389", "127.0.0.1:3389,,[::1]:22",
};

// 「主机允许转发到」的规则同核心（O-06）：核心不收的界面也不收、不带给主机——带了主机以退出码 2 起不来
TEST(DesktopArguments, ValidForwardAllowMatchesEngineRules) {
    for (const char *good : kForwardAllowGood) EXPECT_TRUE(ashdesk::validForwardAllow(good)) << good;
    // 空串是唯一的不同：界面里空着就是一个都不允许（不带 --forward-allow）；核心在命令行那层单独认空串，规则解析本身不收
    for (const char *bad : kForwardAllowBad) EXPECT_EQ(ashdesk::validForwardAllow(bad), *bad == '\0') << bad;
    const auto problemOf = [](const QString &list) {
        QString problem;
        ashdesk::validForwardAllow(list, &problem);
        return problem;
    };
    QStringList rules;
    for (int i = 1; i <= 16; ++i) rules << QStringLiteral("10.0.0.%1:22").arg(i);
    EXPECT_TRUE(problemOf(rules.join(',')).isEmpty());
    rules << "10.0.0.17:22";
    EXPECT_EQ(problemOf(rules.join(',')), QStringLiteral("最多填写 16 个允许转发的目标"));
    EXPECT_EQ(problemOf("192.168.1.20"), QStringLiteral("目标写成 主机:端口，IPv6 加方括号"));
    EXPECT_EQ(problemOf("::1:22"), QStringLiteral("目标写成 主机:端口，IPv6 加方括号"));
    EXPECT_EQ(problemOf("127.0.0.1:0"), QStringLiteral("端口要在 1～65535 之间"));
    EXPECT_EQ(problemOf("*:3389"), QStringLiteral("不能填写通配符、未指定地址或链路本地元数据地址"));
    EXPECT_EQ(problemOf("[::ffff:169.254.169.254]:80"), QStringLiteral("不能填写通配符、未指定地址或链路本地元数据地址"));
    EXPECT_TRUE(problemOf("127.0.0.1:3389,nas.local:445").isEmpty());
    // 手改坏了的配置文件：不带 --forward-allow（一个都不允许），主机照常起来
    ashdesk::DesktopOptions options;
    options.forwardAllow = "0.0.0.0:3389";
    EXPECT_FALSE(ashdesk::hostArguments(options).contains("--forward-allow"));
    options.forwardAllow = "127.0.0.1:3389,[::1]:22";
    const QStringList host = ashdesk::hostArguments(options);
    EXPECT_EQ(host[host.indexOf("--forward-allow") + 1], "127.0.0.1:3389,[::1]:22");
}

TEST(DesktopForward, SplitsAndJoinsSerializedRulesAndPreservesCliFormat) {
    EXPECT_EQ(ashdesk::kMaxForwardRules, 16);
    EXPECT_TRUE(ashdesk::splitForwardRules({}).isEmpty());
    EXPECT_TRUE(ashdesk::splitForwardRules("   ").isEmpty());
    EXPECT_TRUE(ashdesk::joinForwardRules({}).isEmpty());

    const QList<ashdesk::ForwardRule> parsed =
        ashdesk::splitForwardRules(" 13389 = 192.168.1.10:3389 , , 1445=[::1]:445 , ");
    const QList<ashdesk::ForwardRule> expected{
        {"13389", "192.168.1.10:3389"},
        {"1445", "[::1]:445"},
    };
    EXPECT_EQ(parsed, expected);

    const QList<ashdesk::ForwardRule> withIncomplete{
        {" 13389 ", " 192.168.1.10:3389 "},
        {"", "127.0.0.1:80"},
        {"1445", ""},
        {"18080", "nas.local:8080"},
    };
    const QString serialized = ashdesk::joinForwardRules(withIncomplete);
    EXPECT_EQ(serialized, "13389=192.168.1.10:3389,18080=nas.local:8080");
    EXPECT_EQ(ashdesk::splitForwardRules(serialized).size(), 2);

    // Malformed segments without '=' are still surfaced for per-row validation rather than silently dropped.
    const QList<ashdesk::ForwardRule> malformed = ashdesk::splitForwardRules("192.168.1.10:3389,13389");
    ASSERT_EQ(malformed.size(), 2);
    EXPECT_EQ(malformed[0], (ashdesk::ForwardRule{"", "192.168.1.10:3389"}));
    EXPECT_EQ(malformed[1], (ashdesk::ForwardRule{"13389", ""}));

    // Existing QSettings keys and CLI formatting stay 100% unchanged.
    QTemporaryDir directory;
    const QString iniPath = directory.filePath("desktop.ini");
    {
        QSettings settings(iniPath, QSettings::IniFormat);
        ashdesk::DesktopOptions options;
        options.forward = serialized;
        options.socks5 = 1080;
        options.save(settings);
    }
    QSettings restored(iniPath, QSettings::IniFormat);
    const ashdesk::DesktopOptions loaded = ashdesk::DesktopOptions::load(restored);
    EXPECT_EQ(loaded.forward, serialized);
    EXPECT_EQ(loaded.socks5, 1080);
    const QStringList client = ashdesk::clientArguments({"192.0.2.1", 44201}, loaded);
    EXPECT_EQ(client[client.indexOf("--forward") + 1], serialized);
    EXPECT_EQ(client[client.indexOf("--socks5") + 1], "1080");
}

TEST(DesktopForward, ValidateClientRuleCoversAllFourErrorClassesAndTargets) {
    QTcpServer probe;
    ASSERT_TRUE(probe.listen(QHostAddress::LocalHost, 0));
    const quint16 freePort = probe.serverPort();
    probe.close();
    ASSERT_TRUE(ashdesk::isLocalTcpPortAvailable(freePort));

    const QString portRangeErr = QStringLiteral("端口要在 1～65535 之间");
    const QString duplicateErr = QStringLiteral("本机端口重复");
    const QString occupiedErr = QStringLiteral("本机端口已被占用");
    const QString targetFormatErr = QStringLiteral("目标写成 主机:端口，IPv6 加方括号");
    const QString targetRiskyErr = QStringLiteral("不能填写通配符、未指定地址或链路本地元数据地址");

    bool errorOnTarget = true;
    const QSet<quint16> emptyUsed;

    // Class 1: empty, non-numeric, or out-of-range local port.
    for (const char *badPort : {"", "   ", "0", "65536", "70000", "abc", "-1", "+80"}) {
        errorOnTarget = true;
        EXPECT_EQ(ashdesk::validateClientRule({badPort, "127.0.0.1:3389"}, emptyUsed, &errorOnTarget), portRangeErr)
            << badPort;
        EXPECT_FALSE(errorOnTarget) << badPort;
    }

    // Class 2: duplicate local port against existing rules / SOCKS5 port.
    const QSet<quint16> used{freePort, 1080};
    errorOnTarget = true;
    EXPECT_EQ(ashdesk::validateClientRule({QString::number(freePort), "127.0.0.1:3389"}, used, &errorOnTarget),
              duplicateErr);
    EXPECT_FALSE(errorOnTarget);

    // Class 3: occupied local TCP port on 127.0.0.1.
    QTcpServer busy;
    ASSERT_TRUE(busy.listen(QHostAddress::LocalHost, 0));
    const quint16 busyPort = busy.serverPort();
    const QString busyPortText = QString::number(busyPort);
    // Duplicate check takes precedence over occupied probe if also in usedPorts.
    EXPECT_EQ(ashdesk::validateClientRule({busyPortText, "127.0.0.1:3389"}, {busyPort}, &errorOnTarget), duplicateErr);
    EXPECT_FALSE(errorOnTarget);

    errorOnTarget = true;
    EXPECT_EQ(ashdesk::validateClientRule({busyPortText, "127.0.0.1:3389"}, emptyUsed, &errorOnTarget), occupiedErr);
    EXPECT_FALSE(errorOnTarget);
    busy.close();
    EXPECT_TRUE(ashdesk::validateClientRule({busyPortText, "127.0.0.1:3389"}, emptyUsed, &errorOnTarget).isEmpty());
    EXPECT_FALSE(errorOnTarget);

    // Class 4: empty or invalid remote target sets errorOnTarget = true.
    const QString freePortText = QString::number(freePort);
    for (const char *badFormat : {"", "   ", "nas.local", "192.168.1.10:", "::1:22", "[::1]", "[127.0.0.1]:80",
                                  "[nas]:80", "[::1%1]:22", "a b:80"}) {
        errorOnTarget = false;
        EXPECT_EQ(ashdesk::validateClientRule({freePortText, badFormat}, emptyUsed, &errorOnTarget), targetFormatErr)
            << badFormat;
        EXPECT_TRUE(errorOnTarget) << badFormat;
    }
    for (const char *badTargetPort : {"127.0.0.1:0", "127.0.0.1:65536", "[::1]:70000"}) {
        errorOnTarget = false;
        EXPECT_EQ(ashdesk::validateClientRule({freePortText, badTargetPort}, emptyUsed, &errorOnTarget), portRangeErr)
            << badTargetPort;
        EXPECT_TRUE(errorOnTarget) << badTargetPort;
    }
    for (const char *riskyTarget : {"*:3389", "*.local:445", "0.0.0.0:3389", "[::]:3389", "169.254.169.254:80",
                                    "[fe80::1]:22", "[fd00:ec2::254]:80"}) {
        errorOnTarget = false;
        EXPECT_EQ(ashdesk::validateClientRule({freePortText, riskyTarget}, emptyUsed, &errorOnTarget), targetRiskyErr)
            << riskyTarget;
        EXPECT_TRUE(errorOnTarget) << riskyTarget;
    }

    // Valid client rules (including trimmed whitespace) and nullptr errorOnTarget safety.
    for (const char *goodTarget : {"127.0.0.1:3389", " [::1]:22 ", "nas.local:445"}) {
        errorOnTarget = true;
        EXPECT_TRUE(ashdesk::validateClientRule({QStringLiteral(" %1 ").arg(freePort), goodTarget}, emptyUsed,
                                                &errorOnTarget)
                        .isEmpty())
            << goodTarget;
        EXPECT_FALSE(errorOnTarget) << goodTarget;
    }
    EXPECT_TRUE(ashdesk::validateClientRule({freePortText, "127.0.0.1:3389"}, emptyUsed).isEmpty());
}

TEST(DesktopForward, ProbesLocalTcpPortAvailabilityAndValidatesAllowTargets) {
    EXPECT_FALSE(ashdesk::isLocalTcpPortAvailable(0));

    QTcpServer server;
    ASSERT_TRUE(server.listen(QHostAddress::LocalHost, 0));
    const quint16 port = server.serverPort();
    ASSERT_NE(port, quint16(0));
    EXPECT_FALSE(ashdesk::isLocalTcpPortAvailable(port));
    server.close();
    EXPECT_TRUE(ashdesk::isLocalTcpPortAvailable(port));

    for (const char *good : {"127.0.0.1:3389", " [::1]:22 ", "nas.local:445"}) {
        EXPECT_TRUE(ashdesk::validateForwardAllowTarget(good).isEmpty()) << good;
    }
    EXPECT_EQ(ashdesk::validateForwardAllowTarget(""), QStringLiteral("目标写成 主机:端口，IPv6 加方括号"));
    EXPECT_EQ(ashdesk::validateForwardAllowTarget("   "), QStringLiteral("目标写成 主机:端口，IPv6 加方括号"));
    EXPECT_EQ(ashdesk::validateForwardAllowTarget("::1:22"), QStringLiteral("目标写成 主机:端口，IPv6 加方括号"));
    EXPECT_EQ(ashdesk::validateForwardAllowTarget("127.0.0.1:0"), QStringLiteral("端口要在 1～65535 之间"));
    EXPECT_EQ(ashdesk::validateForwardAllowTarget("127.0.0.1:65536"), QStringLiteral("端口要在 1～65535 之间"));
    EXPECT_EQ(ashdesk::validateForwardAllowTarget("*:3389"),
              QStringLiteral("不能填写通配符、未指定地址或链路本地元数据地址"));
    EXPECT_EQ(ashdesk::validateForwardAllowTarget("0.0.0.0:3389"),
              QStringLiteral("不能填写通配符、未指定地址或链路本地元数据地址"));
    EXPECT_EQ(ashdesk::validateForwardAllowTarget("169.254.169.254:80"),
              QStringLiteral("不能填写通配符、未指定地址或链路本地元数据地址"));
    EXPECT_EQ(ashdesk::validateForwardAllowTarget("[fe80::1]:22"),
              QStringLiteral("不能填写通配符、未指定地址或链路本地元数据地址"));
}

TEST(DesktopPortForward, ClientRulesValidateRangeDuplicatesSocks5CollisionAndLimit) {
    QTcpServer probeA, probeB, probeS;
    ASSERT_TRUE(probeA.listen(QHostAddress::LocalHost, 0));
    ASSERT_TRUE(probeB.listen(QHostAddress::LocalHost, 0));
    ASSERT_TRUE(probeS.listen(QHostAddress::LocalHost, 0));
    const quint16 portA = probeA.serverPort();
    const quint16 portB = probeB.serverPort();
    const quint16 portS = probeS.serverPort();
    probeA.close();
    probeB.close();
    probeS.close();

    QTemporaryDir directory;
    const QString path = directory.filePath("desktop.ini");
    QSettings settings(path, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, directory.path());
    window.show();
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav2")->click();

    auto *addRule = control<QPushButton>(window, "addForwardRule");
    addRule->click();
    auto *local0 = control<QLineEdit>(window, "fwdLocal-0");
    auto *target0 = control<QLineEdit>(window, "fwdTarget-0");
    auto *err0 = control<QLabel>(window, "fwdError-0");
    local0->setText("70000");
    target0->setText("127.0.0.1:3389");
    QTest::keyClick(local0, Qt::Key_Return);
    EXPECT_FALSE(err0->isHidden());
    EXPECT_EQ(err0->text(), QStringLiteral("端口要在 1～65535 之间"));
    EXPECT_TRUE(local0->property("invalid").toBool());
    EXPECT_FALSE(target0->property("invalid").toBool());
    EXPECT_TRUE(ashdesk::DesktopOptions::load(settings).forward.isEmpty());

    local0->setText(QString::number(portA));
    EXPECT_TRUE(err0->isHidden());
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).forward, QStringLiteral("%1=127.0.0.1:3389").arg(portA));

    addRule->click();
    auto *local1 = control<QLineEdit>(window, "fwdLocal-1");
    auto *target1 = control<QLineEdit>(window, "fwdTarget-1");
    auto *err1 = control<QLabel>(window, "fwdError-1");
    local1->setText(QString::number(portA));
    target1->setText("192.168.1.20:22");
    QTest::keyClick(local1, Qt::Key_Return);
    EXPECT_FALSE(err1->isHidden());
    EXPECT_EQ(err1->text(), QStringLiteral("本机端口重复"));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).forward, QStringLiteral("%1=127.0.0.1:3389").arg(portA));

    local1->setText(QString::number(portB));
    EXPECT_TRUE(err1->isHidden());
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).forward,
              QStringLiteral("%1=127.0.0.1:3389,%2=192.168.1.20:22").arg(portA).arg(portB));

    auto *socks5 = control<QLineEdit>(window, "socks5Edit");
    auto *socks5Err = control<QLabel>(window, "socks5Error");
    socks5->setText(QString::number(portA));
    QTest::keyClick(socks5, Qt::Key_Return);
    EXPECT_FALSE(socks5Err->isHidden());
    EXPECT_EQ(socks5Err->text(), QStringLiteral("本机端口重复"));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).socks5, 0);

    socks5->setText(QString::number(portS));
    EXPECT_TRUE(socks5Err->isHidden());
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).socks5, int(portS));

    // Up to 16 rules: add button disables with tooltip; deleting re-enables and re-indexes rows.
    for (int i = 2; i < ashdesk::kMaxForwardRules; ++i) addRule->click();
    EXPECT_FALSE(addRule->isEnabled());
    EXPECT_EQ(addRule->toolTip(), QStringLiteral("最多添加 16 条规则"));
    control<QPushButton>(window, "fwdDelete-0")->click();
    EXPECT_TRUE(addRule->isEnabled());
    EXPECT_TRUE(addRule->toolTip().isEmpty());
    EXPECT_EQ(control<QLineEdit>(window, "fwdLocal-0")->text(), QString::number(portB));
    window.close();
}

TEST(DesktopPortForward, OccupiedLocalPortIsRejectedAndExemptedDuringActiveSession) {
    const FakeCores cores;
    cores.storeKey();
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav2")->click();

    QTcpServer occupier;
    ASSERT_TRUE(occupier.listen(QHostAddress::LocalHost, 0));
    const quint16 port = occupier.serverPort();
    const QString portText = QString::number(port);

    control<QPushButton>(window, "addForwardRule")->click();
    auto *local0 = control<QLineEdit>(window, "fwdLocal-0");
    auto *target0 = control<QLineEdit>(window, "fwdTarget-0");
    auto *err0 = control<QLabel>(window, "fwdError-0");
    local0->setText(portText);
    target0->setText("127.0.0.1:3389");
    QTest::keyClick(local0, Qt::Key_Return);
    EXPECT_FALSE(err0->isHidden());
    EXPECT_EQ(err0->text(), QStringLiteral("本机端口已被占用"));
    EXPECT_TRUE(ashdesk::DesktopOptions::load(settings).forward.isEmpty());

    occupier.close();
    QTest::keyClick(local0, Qt::Key_Return);
    EXPECT_TRUE(err0->isHidden());
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).forward, QStringLiteral("%1=127.0.0.1:3389").arg(port));

    // Start a client session using that forward port; activeClientForwardPorts_ exempts it from occupied error.
    control<QPushButton>(window, "nav0")->click();
    control<QLineEdit>(window, "address")->setText("192.0.2.9:44100");
    control<QPushButton>(window, "connect")->click();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "clientStatus")->text() == QStringLiteral("已连接 · 直连"); }));
    EXPECT_TRUE(cores.calls().last().contains(QStringLiteral("--forward %1=127.0.0.1:3389").arg(port)));

    QTcpServer clientSelfListener;
    ASSERT_TRUE(clientSelfListener.listen(QHostAddress::LocalHost, port));
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav2")->click();
    target0->setText("127.0.0.1:22");
    QTest::keyClick(target0, Qt::Key_Return);
    EXPECT_TRUE(err0->isHidden());
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).forward, QStringLiteral("%1=127.0.0.1:22").arg(port));

    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    QTest::keyClick(local0, Qt::Key_Return);
    EXPECT_FALSE(err0->isHidden());
    EXPECT_EQ(err0->text(), QStringLiteral("本机端口已被占用"));
    window.close();
}

TEST(DesktopPortForward, AllowlistEmptyStateValidationAndHostSync) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return !cores.calls().isEmpty(); }));

    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav2")->click();
    auto *empty = control<QLabel>(window, "allowEmptyLabel");
    auto *addAllow = control<QPushButton>(window, "addAllowTarget");
    EXPECT_FALSE(empty->isHidden());
    EXPECT_EQ(empty->text(), QStringLiteral("没有允许的目标，对方不能转发"));

    addAllow->click();
    EXPECT_TRUE(empty->isHidden());
    auto *target0 = control<QLineEdit>(window, "allowTarget-0");
    auto *err0 = control<QLabel>(window, "allowError-0");
    QTest::keyClick(target0, Qt::Key_Return);
    EXPECT_EQ(err0->text(), QStringLiteral("目标写成 主机:端口，IPv6 加方括号"));
    EXPECT_EQ(cores.calls().size(), 1);

    target0->setText("0.0.0.0:3389");
    EXPECT_EQ(err0->text(), QStringLiteral("不能填写通配符、未指定地址或链路本地元数据地址"));
    EXPECT_EQ(cores.calls().size(), 1);

    target0->setText("[::1]:22");
    EXPECT_TRUE(err0->isHidden());
    ASSERT_TRUE(waitUntil([&] { return cores.calls().size() >= 2; }));
    EXPECT_TRUE(cores.calls().last().contains("--forward-allow [::1]:22"));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).forwardAllow, "[::1]:22");

    for (int i = 1; i < ashdesk::kMaxForwardRules; ++i) addAllow->click();
    EXPECT_FALSE(addAllow->isEnabled());
    EXPECT_EQ(addAllow->toolTip(), QStringLiteral("最多添加 16 条规则"));
    for (int i = ashdesk::kMaxForwardRules - 1; i >= 0; --i) {
        control<QPushButton>(window, qPrintable(QString("allowDelete-%1").arg(i)))->click();
    }
    EXPECT_TRUE(addAllow->isEnabled());
    EXPECT_FALSE(empty->isHidden());
    ASSERT_TRUE(waitUntil([&] { return cores.calls().size() >= 3; }));
    EXPECT_FALSE(cores.calls().last().contains("--forward-allow"));

    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !control<ashdesk::CoreProcess>(window, "hostCore")->busy(); }));
    window.close();
}

TEST(DesktopPortForward, EnglishCoversPortForwardingLabelsAndErrors) {
    const struct English {
        English() { ashdesk::useLanguage(2); }
        ~English() { ashdesk::useLanguage(1); }
    } english;
    QTemporaryDir directory;
    QSettings settings(directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, directory.path());
    window.show();
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav2")->click();
    control<QPushButton>(window, "addForwardRule")->click();
    control<QPushButton>(window, "addAllowTarget")->click();
    auto *local0 = control<QLineEdit>(window, "fwdLocal-0");
    local0->setText("70000");
    QTest::keyClick(local0, Qt::Key_Return);
    auto *allow0 = control<QLineEdit>(window, "allowTarget-0");
    QTest::keyClick(allow0, Qt::Key_Return);
    QStringList texts = screenTexts(window);
    texts << control<QLabel>(window, "fwdError-0")->text() << control<QLabel>(window, "allowError-0")->text()
          << control<QLineEdit>(window, "socks5Edit")->placeholderText()
          << control<QPushButton>(window, "fwdDelete-0")->accessibleName()
          << control<QPushButton>(window, "allowDelete-0")->accessibleName();
    expectNoChinese(texts);
    window.close();
}

// 文字无损清晰是主机的启动参数：拨一下不能只存进 ini，要真的重启主机并把 --no-text-tiles 带给它（同文件/剪贴板开关）
TEST(DesktopSettings, LosslessTextSwitchRestartsTheHostAndReachesItsCommandLine) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return !cores.calls().isEmpty(); }));
    EXPECT_FALSE(cores.calls().last().contains("--no-text-tiles"));   /* 默认开：不带选项 */
    control<QCheckBox>(window, "textTiles")->setChecked(false);
    ASSERT_TRUE(waitUntil([&] { return cores.calls().size() >= 2; }));
    EXPECT_TRUE(cores.calls().last().contains("--no-text-tiles"));
    EXPECT_FALSE(ashdesk::DesktopOptions::load(settings).textTiles);
    control<QCheckBox>(window, "textTiles")->setChecked(true);
    ASSERT_TRUE(waitUntil([&] { return cores.calls().size() >= 3; }));
    EXPECT_FALSE(cores.calls().last().contains("--no-text-tiles"));
    /* 先停主机再关窗：没托盘的桌面（Linux offscreen）上主机还在跑时关窗会弹模态确认框，exec() 把测试卡死 */
    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !control<ashdesk::CoreProcess>(window, "hostCore")->busy(); }));
    window.close();
}

// 被控端设置（主机的启动参数）改了都走同一条路生效（O-06）：主机在跑就带着新参数重启，会话里先问；
// 输入框、数字框编辑完（回车）才重启，打字途中不重启；不合规的允许转发到不存、不带给主机；客户端自己的设置不动主机
TEST(DesktopSettings, HostSettingsChangesRestartRunningHostUniformly) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *message = control<QLabel>(window, "message");
    const auto restarted = [&](int calls) { return waitUntil([&] { return cores.calls().size() >= calls; }); };
    const auto stays = [&](int calls) {
        QTest::qWait(100);
        return cores.calls().size() == calls;
    };
    const auto value = [&](const QString &option) {
        const QStringList call = cores.calls().last().split(' ');
        const qsizetype at = call.indexOf(option);
        return at >= 0 && at + 1 < call.size() ? call[at + 1] : QString();
    };
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(restarted(1));
    EXPECT_FALSE(cores.calls().last().contains("--forward-allow"));
    control<QPushButton>(window, "nav3")->click();

    // 允许转发到：新增行失焦校验，不合规时不保存也不重启主机；改对或删除合法条目后同步主机
    control<QPushButton>(window, "advNav2")->click();
    control<QPushButton>(window, "addAllowTarget")->click();
    auto *allow = control<QLineEdit>(window, "allowTarget-0");
    allow->setText("127.0.0.1");
    QTest::keyClick(allow, Qt::Key_Return);
    EXPECT_TRUE(ashdesk::DesktopOptions::load(settings).forwardAllow.isEmpty());
    EXPECT_EQ(control<QLabel>(window, "allowError-0")->text(), QStringLiteral("目标写成 主机:端口，IPv6 加方括号"));
    EXPECT_TRUE(stays(1));
    allow->setText("127.0.0.1:3389");
    EXPECT_TRUE(control<QLabel>(window, "allowError-0")->isHidden());
    ASSERT_TRUE(restarted(2));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).forwardAllow, "127.0.0.1:3389");
    EXPECT_EQ(value("--forward-allow"), "127.0.0.1:3389");
    allow->setText("192.168.1.20");
    QTest::keyClick(allow, Qt::Key_Return);
    EXPECT_EQ(control<QLabel>(window, "allowError-0")->text(), QStringLiteral("目标写成 主机:端口，IPv6 加方括号"));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).forwardAllow, "127.0.0.1:3389");
    EXPECT_TRUE(stays(2));
    control<QPushButton>(window, "allowDelete-0")->click();
    ASSERT_TRUE(restarted(3));
    EXPECT_FALSE(cores.calls().last().contains("--forward-allow"));

    // 有人来连时、帧率：以前改了要重开 AshDesk 才生效
    control<QPushButton>(window, "advNav3")->click();
    control<QComboBox>(window, "confirm")->setCurrentIndex(2);
    ASSERT_TRUE(restarted(4));
    EXPECT_EQ(value("--takeover-confirm"), "always");
    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav0")->click();
    control<QPushButton>(window, "fpsCustom")->click();
    auto *fps = control<QLineEdit>(window, "fpsCustomInput");
    fps->setText(QStringLiteral("120"));
    EXPECT_TRUE(stays(4));
    QTest::keyClick(fps, Qt::Key_Return);
    ASSERT_TRUE(restarted(5));
    EXPECT_EQ(value("--fps"), "120");

    // 二次验证还没生成密钥：新设置起不来主机，现在这个不停，说明原因；有了密钥再改就带着它重启
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav3")->click();
    control<QComboBox>(window, "totp")->setCurrentIndex(1);
    EXPECT_EQ(message->text(), QStringLiteral("请先在高级设置 → 安全中生成二次验证密钥。"));
    EXPECT_TRUE(stays(5));
    EXPECT_TRUE(control<ashdesk::CoreProcess>(window, "hostCore")->busy());
    ASSERT_TRUE(QDir(cores.directory.path()).mkpath("data"));
    cores.write("data/totp.dpapi", "key");
    control<QComboBox>(window, "totp")->setCurrentIndex(2);
    ASSERT_TRUE(restarted(6));
    EXPECT_EQ(value("--totp"), "session");

    // 客户端自己的设置不动主机
    control<QPushButton>(window, "advNav2")->click();
    auto *socks5 = control<QLineEdit>(window, "socks5Edit");
    socks5->setText("1080");
    QTest::keyClick(socks5, Qt::Key_Return);
    control<QCheckBox>(window, "viewOnly")->setChecked(true);
    EXPECT_TRUE(stays(6));

    // 会话里：先问。取消了就说新设置什么时候生效；改回原样不用重启，也不问
    const auto answer = [&](QMessageBox::StandardButton button) {
        QTimer::singleShot(0, &window, [button] {
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            ASSERT_NE(dialog, nullptr);
            dialog->button(button)->click();
        });
    };
    control<ashdesk::CoreProcess>(window, "hostCore")->consume("@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control\n");
    auto *files = control<QCheckBox>(window, "files");
    answer(QMessageBox::Cancel);
    files->setChecked(!files->isChecked());
    EXPECT_EQ(message->text(), QStringLiteral("设置已保存；新的被控端设置将在当前会话结束并重启主机后生效"));
    EXPECT_TRUE(stays(6));
    files->setChecked(!files->isChecked());
    EXPECT_TRUE(stays(6));
    answer(QMessageBox::Yes);
    control<QCheckBox>(window, "audio")->setChecked(false);
    ASSERT_TRUE(restarted(7));
    EXPECT_EQ(value("--audio"), "off");

    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !control<ashdesk::CoreProcess>(window, "hostCore")->busy(); }));
    window.close();
}

TEST(DesktopWidgets, AllPagesRemainReachableWithoutACore) {
    QTemporaryDir directory;
    QSettings settings(directory.filePath("desktop.ini"), QSettings::IniFormat);
    settings.setValue("appearance/theme", 1);
    ashdesk::MainWindow window(settings, directory.path());
    window.show();
    QTest::qWait(30);
    EXPECT_FALSE(control<QPushButton>(window, "connect")->isEnabled());
    EXPECT_FALSE(control<QPushButton>(window, "startHost")->isEnabled());
    EXPECT_TRUE(control<QPushButton>(window, "startHost")->isHidden());
    EXPECT_FALSE(control<QCheckBox>(window, "allowRemote")->isEnabled());
    EXPECT_EQ(control<QLabel>(window, "hostStatus")->text(), QStringLiteral("这台电脑只作控制端，不接受来访"));
    for (const char *needsCore : {"openPairing", "startNetdiag"})
        EXPECT_FALSE(control<QPushButton>(window, needsCore)->isEnabled()) << needsCore;
    EXPECT_NE(window.findChild<ashdesk::DeviceCollectionView *>("homeDevices"), nullptr);
    EXPECT_NE(window.findChild<ashdesk::DeviceCollectionView *>("allDevices"), nullptr);
    const QString snapshots = qEnvironmentVariable("ASHDESK_UI_SNAPSHOT_DIR");
    for (int i = 0; i < 5; ++i) {
        auto *navigation = control<QPushButton>(window, qPrintable(QString("nav%1").arg(i)));
        QTest::mouseClick(navigation, Qt::LeftButton);
        EXPECT_EQ(control<QStackedWidget>(window, "pages")->currentIndex(), i);
        auto *accessible = QAccessible::queryAccessibleInterface(navigation);
        ASSERT_NE(accessible, nullptr);
        EXPECT_FALSE(accessible->text(QAccessible::Name).isEmpty());
    }
    if (!snapshots.isEmpty()) saveSnapshots(window, snapshots);
    window.resize(640, 480);
    QTest::qWait(30);
    EXPECT_EQ(window.width(), 640);
    EXPECT_EQ(window.height(), 480);
    for (int i = 0; i < 5; ++i) {
        control<QPushButton>(window, qPrintable(QString("nav%1").arg(i)))->click();
        QTest::qWait(10);
        auto *scroll = qobject_cast<QScrollArea *>(control<QStackedWidget>(window, "pages")->currentWidget());
        ASSERT_NE(scroll, nullptr);
        EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0) << "page " << i;
    }
    control<QPushButton>(window, "nav0")->click();
    auto *address = control<QLineEdit>(window, "address");
    QTest::keyClick(address, Qt::Key_Return);
    EXPECT_FALSE(control<QLabel>(window, "message")->text().isEmpty());
    EXPECT_EQ(control<QStackedWidget>(window, "pages")->currentIndex(), 0);
    window.close();
}

TEST(DesktopWidgets, PreferencesSurviveReopeningAndThemeAppliesImmediately) {
    QTemporaryDir directory;
    const QString path = directory.filePath("desktop.ini");
    {
        QSettings settings(path, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, directory.path());
        control<QComboBox>(window, "theme")->setCurrentIndex(2);
        control<QSpinBox>(window, "port")->setValue(44202);
        control<QPushButton>(window, "fps120")->click();
        control<QCheckBox>(window, "hostControl")->setChecked(true);
        control<QCheckBox>(window, "files")->setChecked(true);
        EXPECT_TRUE(control<QCheckBox>(window, "textTiles")->isChecked());   /* 默认开 */
        control<QCheckBox>(window, "textTiles")->setChecked(false);
        control<QPushButton>(window, "nav3")->click();
        control<QPushButton>(window, "advNav2")->click();
        control<QPushButton>(window, "addAllowTarget")->click();
        auto *allow0 = control<QLineEdit>(window, "allowTarget-0");
        allow0->setText(" 192.168.1.10:3389 ");
        QTest::keyClick(allow0, Qt::Key_Return);
        control<QPushButton>(window, "addAllowTarget")->click();
        auto *allow1 = control<QLineEdit>(window, "allowTarget-1");
        allow1->setText(" nas.local:445 ");
        QTest::keyClick(allow1, Qt::Key_Return);
        auto *socks5 = control<QLineEdit>(window, "socks5Edit");
        socks5->setText("1080");
        QTest::keyClick(socks5, Qt::Key_Return);
        EXPECT_TRUE(window.property("darkTheme").toBool());
        window.close();
    }
    QSettings restored(path, QSettings::IniFormat);
    EXPECT_EQ(ashdesk::DesktopOptions::load(restored).forwardAllow, "192.168.1.10:3389,nas.local:445");
    ashdesk::MainWindow reopened(restored, directory.path());
    EXPECT_EQ(control<QLineEdit>(reopened, "allowTarget-0")->text(), "192.168.1.10:3389");
    EXPECT_EQ(control<QLineEdit>(reopened, "allowTarget-1")->text(), "nas.local:445");
    EXPECT_EQ(control<QLineEdit>(reopened, "socks5Edit")->text(), "1080");
    EXPECT_EQ(reopened.findChild<QWidget *>("fwdRule-0"), nullptr);
    EXPECT_EQ(control<QSpinBox>(reopened, "port")->value(), 44202);
    EXPECT_TRUE(control<QPushButton>(reopened, "fps120")->isChecked());
    EXPECT_EQ(ashdesk::DesktopOptions::load(restored).fps, 120);
    EXPECT_TRUE(control<QCheckBox>(reopened, "hostControl")->isChecked());
    EXPECT_TRUE(control<QCheckBox>(reopened, "files")->isChecked());
    EXPECT_FALSE(control<QCheckBox>(reopened, "textTiles")->isChecked());
    EXPECT_FALSE(ashdesk::DesktopOptions::load(restored).textTiles);
    EXPECT_TRUE(reopened.property("darkTheme").toBool());
}

// “有人来连时”三档（11-26）：默认凭据对了就直接连；以前存的两档设置换过来时，选过“每次都询问”的照旧，原来的默认按新的默认；
// 存过一次以后只留新的键
TEST(DesktopSettings, ConnectConfirmationDefaultsToNoPromptAndOldChoiceCarriesOver) {
    const QTemporaryDir directory;
    const QString path = directory.filePath("desktop.ini");
    {
        QSettings fresh(path, QSettings::IniFormat);
        EXPECT_EQ(ashdesk::DesktopOptions::load(fresh).confirm, 0);
        fresh.setValue("security/confirm", 1);
        EXPECT_EQ(ashdesk::DesktopOptions::load(fresh).confirm, 2);
        fresh.setValue("security/confirm", 0);
        EXPECT_EQ(ashdesk::DesktopOptions::load(fresh).confirm, 0);
        ashdesk::DesktopOptions options = ashdesk::DesktopOptions::load(fresh);
        options.confirm = 1;
        options.save(fresh);
        EXPECT_FALSE(fresh.contains("security/confirm"));
    }
    QSettings restored(path, QSettings::IniFormat);
    EXPECT_EQ(ashdesk::DesktopOptions::load(restored).confirm, 1);
    ashdesk::MainWindow window(restored, directory.path());
    auto *box = control<QComboBox>(window, "confirm");
    EXPECT_EQ(box->count(), 3);
    EXPECT_EQ(box->currentIndex(), 1);
}

TEST(DesktopSettings, ReconfirmOptionPersistsAndReachesHostArguments) {
    const FakeCores cores;
    const QString path = cores.directory.filePath("desktop.ini");
    {
        QSettings fresh(path, QSettings::IniFormat);
        const ashdesk::DesktopOptions def = ashdesk::DesktopOptions::load(fresh);
        EXPECT_EQ(def.reconfirm, 1);
        EXPECT_FALSE(ashdesk::hostArguments(def).contains(QStringLiteral("--reconfirm")));
    }

    {
        QSettings settings(path, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        window.show();
        auto *reconfirm = control<QComboBox>(window, "reconfirm");
        EXPECT_EQ(reconfirm->count(), 3);
        EXPECT_EQ(reconfirm->currentIndex(), 1);

        // Switching during idle local host syncs --reconfirm 0 / 60 and persists
        auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
        const CoreOutput hostOutput(host);
        control<QPushButton>(window, "startHost")->click();
        ASSERT_TRUE(waitUntil([&] { return cores.calls().size() >= 1; }));

        reconfirm->setCurrentIndex(0);
        ASSERT_TRUE(waitUntil([&] { return cores.calls().size() >= 2; }));
        EXPECT_TRUE(cores.calls().last().contains(QStringLiteral("--reconfirm 0")));
        EXPECT_EQ(ashdesk::DesktopOptions::load(settings).reconfirm, 0);

        // Switching while in stream sends reconfirm pipe command without restarting host
        const qsizetype callsBeforeStream = cores.calls().size();
        host->consume("@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control\n");
        reconfirm->setCurrentIndex(2);
        ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command reconfirm 60"); }));
        EXPECT_EQ(cores.calls().size(), callsBeforeStream);

        host->stop();
        ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
        window.close();
    }

    QSettings reloaded(path, QSettings::IniFormat);
    const ashdesk::DesktopOptions after = ashdesk::DesktopOptions::load(reloaded);
    EXPECT_EQ(after.reconfirm, 2);
    const QStringList args60 = ashdesk::hostArguments(after);
    ASSERT_TRUE(args60.contains(QStringLiteral("--reconfirm")));
    EXPECT_EQ(args60[args60.indexOf(QStringLiteral("--reconfirm")) + 1], QStringLiteral("60"));

    // English mode security page passes expectNoChinese
    const struct English {
        English() { ashdesk::useLanguage(2); }
        ~English() { ashdesk::useLanguage(1); }
    } english;
    QSettings enSettings(path, QSettings::IniFormat);
    ashdesk::MainWindow enWindow(enSettings, cores.directory.path(), cores.directory.filePath("data"));
    enWindow.show();
    control<QPushButton>(enWindow, "nav3")->click();
    control<QPushButton>(enWindow, "advNav3")->click();
    auto *enReconfirm = control<QComboBox>(enWindow, "reconfirm");
    QStringList reconfirmTexts;
    for (int i = 0; i < enReconfirm->count(); ++i) {
        reconfirmTexts << enReconfirm->itemText(i);
    }
    expectNoChinese(screenTexts(enWindow) + reconfirmTexts);
    enWindow.close();
}

TEST(DesktopSettings, UnreadableFileIsKeptAsBackupAndDefaultsAreUsed) {
    QTemporaryDir directory;
    const QString path = directory.filePath("desktop.ini");
    const QList<QByteArray> unreadable{"[appearance\ntheme=2\n", "[meta]\nversion=99\n[appearance]\ntheme=2\n",
                                       "[meta]\nversion=two\n[appearance]\ntheme=2\n"};
    for (const QByteArray &content : unreadable) {
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(content);
        file.close();
        const QString notice = ashdesk::prepareSettings(path);
        const QStringList backups = QDir(directory.path()).entryList({"desktop.ini.bad-*"});
        ASSERT_EQ(backups.size(), 1) << content.toStdString();
        EXPECT_TRUE(notice.contains(backups[0])) << notice.toStdString();
        QFile backup(QDir(directory.path()).filePath(backups[0]));
        ASSERT_TRUE(backup.open(QIODevice::ReadOnly));
        EXPECT_EQ(backup.readAll(), content);
        backup.close();
        ASSERT_TRUE(backup.remove());
        QSettings settings(path, QSettings::IniFormat);
        EXPECT_EQ(settings.status(), QSettings::NoError);
        ashdesk::MainWindow window(settings, directory.path());
        window.message(notice);
        EXPECT_EQ(control<QComboBox>(window, "theme")->currentIndex(), 0);
        EXPECT_EQ(control<QLabel>(window, "message")->text(), notice);
    }
}

TEST(DesktopSettings, UnversionedFileLoadsAndGainsTheCurrentVersion) {
    QTemporaryDir directory;
    const QString path = directory.filePath("desktop.ini");
    {
        QSettings legacy(path, QSettings::IniFormat);
        legacy.setValue("appearance/theme", 2);
        legacy.setValue("quality/fps", 90);
    }
    EXPECT_TRUE(ashdesk::prepareSettings(path).isEmpty());
    EXPECT_TRUE(QDir(directory.path()).entryList({"desktop.ini.bad-*"}).isEmpty());
    QSettings settings(path, QSettings::IniFormat);
    EXPECT_EQ(settings.value("meta/version").toInt(), ashdesk::kSettingsVersion);
    const ashdesk::DesktopOptions options = ashdesk::DesktopOptions::load(settings);
    EXPECT_EQ(options.theme, 2);
    EXPECT_EQ(options.fps, 90);
}

TEST(DesktopRecent, NewConnectionsMoveToTopWithoutDroppingNamedEntries) {
    QList<ashdesk::RecentConnection> recent{{"192.0.2.200:44100", "NAS", {}}, {"192.0.2.201:44100", {}, "Office"}};
    for (int i = 0; i < 20; ++i) ashdesk::rememberRecent(recent, QString("192.0.2.%1:44100").arg(i));
    ASSERT_EQ(recent.size(), ashdesk::kRecentLimit + 2);
    EXPECT_EQ(recent[0].address, "192.0.2.19:44100");
    EXPECT_EQ(recent[ashdesk::kRecentLimit].alias, "NAS");
    ashdesk::rememberRecent(recent, "192.0.2.201:44100");
    EXPECT_EQ(recent.size(), ashdesk::kRecentLimit + 2);
    EXPECT_EQ(recent[0].group, "Office");
}

TEST(DesktopRecent, EachAddressShowsWhetherItsHostIsOnline) {
    const FakeCores cores;
    cores.write("probe.txt", "@ui probe addr=192.0.2.1:44100 online=1 name=NAS busy=0\n"
                             "@ui probe addr=192.0.2.2:44100 online=1 name=Office\\sPC busy=1\n"
                             "@ui probe addr=192.0.2.3:44100 online=0\n"
                             "@ui probe addr=123456789@rdv.example:44200 online=1 busy=0\n"
                             "@ui probe addr=234567891@rdv.example:44200 online=0 known=0\n");
    const QString iniPath = cores.directory.filePath("desktop.ini");
    {
        QSettings legacy(iniPath, QSettings::IniFormat);
        legacy.setValue("meta/version", 2);
        legacy.setValue("network/rendezvous", "rdv.example:44200");
        ashdesk::saveRecent(legacy, {{"192.0.2.1:44100", {}, {}}, {"192.0.2.2:44100", {}, {}}, {"192.0.2.3:44100", {}, {}},
                                       {"123 456 789", {}, {}}, {"234 567 891", {}, {}}});
    }
    ASSERT_TRUE(ashdesk::prepareSettings(iniPath).isEmpty());
    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *home = control<ashdesk::DeviceCollectionView>(window, "homeDevices");
    ASSERT_EQ(home->itemCount(), 5);
    const auto statusOf = [&](const char *suffix) {
        auto *lbl = home->findChild<QLabel *>(QStringLiteral("deviceStatus-%1").arg(suffix));
        return lbl ? lbl->text() : QString();
    };
    const auto nameOf = [&](const char *suffix) {
        auto *lbl = home->findChild<QLabel *>(QStringLiteral("deviceName-%1").arg(suffix));
        return lbl ? lbl->text() : QString();
    };
    const auto statusTipOf = [&](const char *suffix) {
        auto *lbl = home->findChild<QLabel *>(QStringLiteral("deviceStatus-%1").arg(suffix));
        return lbl ? lbl->toolTip() : QString();
    };
    ASSERT_TRUE(waitUntil([&] { return statusOf("234567891") == QStringLiteral("状态未知"); }));

    // 问的是列表里的全部地址，一次问完；经信令服务的（9位码@服务）也在里面
    const QStringList probes = cores.probes();
    ASSERT_FALSE(probes.isEmpty());
    EXPECT_EQ(probes[0],
              "--probe 192.0.2.1:44100,192.0.2.2:44100,192.0.2.3:44100,123456789@rdv.example:44200,234567891@rdv.example:44200 --ui-control");
    EXPECT_EQ(statusOf("192_0_2_1_44100"), QStringLiteral("在线"));
    EXPECT_EQ(statusOf("192_0_2_2_44100"), QStringLiteral("正在被控"));
    EXPECT_EQ(statusTipOf("192_0_2_2_44100"), QStringLiteral("有人正在控制这台设备"));
    EXPECT_EQ(statusOf("192_0_2_3_44100"), QStringLiteral("离线"));
    EXPECT_EQ(statusOf("123456789"), QStringLiteral("在线"));
    EXPECT_EQ(statusOf("234567891"), QStringLiteral("状态未知"));
    EXPECT_EQ(statusTipOf("234567891"), QStringLiteral("没连上信令服务器，暂时不知道对方在不在线"));
    if (auto *unknownThumb = home->findChild<QWidget *>(QStringLiteral("deviceThumb-234567891"))) {
        EXPECT_FALSE(unknownThumb->property("offlineThumb").toBool());
    }
    EXPECT_EQ(nameOf("192_0_2_1_44100"), QStringLiteral("NAS"));
    EXPECT_EQ(nameOf("192_0_2_2_44100"), QStringLiteral("Office PC"));

    // 换主题重画，状态还在
    control<QComboBox>(window, "theme")->setCurrentIndex(2);
    EXPECT_EQ(statusOf("192_0_2_2_44100"), QStringLiteral("正在被控"));
}

TEST(DesktopRecent, PromptsBeforeConnectingToBusyHost) {
    const FakeCores cores;
    cores.write("probe.txt", "@ui probe addr=192.0.2.1:44100 online=1 name=NAS busy=0\n"
                             "@ui probe addr=192.0.2.2:44100 online=1 name=Office\\sPC busy=1\n");
    cores.write("known.txt", "trusted\n");
    const QString iniPath = cores.directory.filePath("desktop.ini");
    {
        QSettings legacy(iniPath, QSettings::IniFormat);
        legacy.setValue("meta/version", 2);
        ashdesk::saveRecent(legacy, {{"192.0.2.1:44100", {}, {}}, {"192.0.2.2:44100", {}, {}}});
    }
    ASSERT_TRUE(ashdesk::prepareSettings(iniPath).isEmpty());
    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto *home = control<ashdesk::DeviceCollectionView>(window, "homeDevices");
    ASSERT_TRUE(waitUntil([&] {
        auto *lbl = home->findChild<QLabel *>(QStringLiteral("deviceStatus-192_0_2_2_44100"));
        return lbl && lbl->text() == QStringLiteral("正在被控");
    }));

    auto *busyBtn = home->connectButton(QStringLiteral("192_0_2_2_44100"));
    ASSERT_NE(busyBtn, nullptr);
    busyBtn->click();
    auto *dlg = control<QWidget>(window, "busyConfirmDialog");
    ASSERT_FALSE(dlg->isHidden());
    auto *cancel = control<QPushButton>(*dlg, "busyConfirmCancel");
    auto *confirm = control<QPushButton>(*dlg, "busyConfirmConnect");
    EXPECT_EQ(window.focusWidget(), cancel);
    EXPECT_EQ(control<QLabel>(*dlg, "busyConfirmBody")->text(),
              QStringLiteral("Office PC 正在被控制，连上后会断开那边的会话"));

    // Canceling must not launch clientCore
    cancel->click();
    EXPECT_TRUE(dlg->isHidden());
    EXPECT_TRUE(cores.connections().isEmpty());

    // Confirming launches clientCore cleanly
    busyBtn->click();
    ASSERT_FALSE(dlg->isHidden());
    confirm->click();
    EXPECT_TRUE(dlg->isHidden());
    ASSERT_TRUE(waitUntil([&] { return !cores.connections().isEmpty(); }));
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));

    // busy=0 entry connects directly without prompting
    auto *idleBtn = home->connectButton(QStringLiteral("192_0_2_1_44100"));
    ASSERT_NE(idleBtn, nullptr);
    idleBtn->click();
    EXPECT_TRUE(dlg->isHidden());
    ASSERT_TRUE(waitUntil([&] { return cores.connections().size() >= 2; }));
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    window.close();

    // English translation covers busy confirmation prompt without Chinese leftovers
    const struct English {
        English() { ashdesk::useLanguage(2); }
        ~English() { ashdesk::useLanguage(1); }
    } english;
    QSettings enSettings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow enWindow(enSettings, cores.directory.path(), cores.directory.filePath("data"));
    enWindow.show();
    auto *enHome = control<ashdesk::DeviceCollectionView>(enWindow, "homeDevices");
    ASSERT_TRUE(waitUntil([&] {
        auto *lbl = enHome->findChild<QLabel *>(QStringLiteral("deviceStatus-192_0_2_2_44100"));
        return lbl && lbl->text() == QStringLiteral("In session");
    }));
    auto *enBusyBtn = enHome->connectButton(QStringLiteral("192_0_2_2_44100"));
    ASSERT_NE(enBusyBtn, nullptr);
    enBusyBtn->click();
    auto *enDlg = control<QWidget>(enWindow, "busyConfirmDialog");
    ASSERT_FALSE(enDlg->isHidden());
    expectNoChinese({
        control<QLabel>(*enDlg, "busyConfirmBody")->text(),
        control<QPushButton>(*enDlg, "busyConfirmCancel")->text(),
        control<QPushButton>(*enDlg, "busyConfirmConnect")->text(),
    });
    control<QPushButton>(*enDlg, "busyConfirmCancel")->click();
    enWindow.close();
}

// 列表比一次能问的 16 个多（未命名的最多 12 条，起了别名、分了组的不限）：分批问，第 17 条以后的也标上状态
TEST(DesktopRecent, ProbesEntriesBeyondSixteenInBatches) {
    const FakeCores cores;
    QList<ashdesk::RecentConnection> entries;
    QStringList addresses;
    QByteArray answers;
    for (int i = 1; i <= 22; ++i) {
        const QString address = QString("192.0.2.%1:44100").arg(i);
        entries.append({address, i > 12 ? QString("PC %1").arg(i) : QString(), {}});
        addresses << address;
        answers += "@ui probe addr=" + address.toUtf8() +
                   (i == 2 || i == 18 ? " online=1 busy=1\n" : i == 22 ? " online=0 known=0\n" : " online=1 busy=0\n");
    }
    cores.write("probe.txt", answers);
    const QString iniPath = cores.directory.filePath("desktop.ini");
    {
        QSettings legacy(iniPath, QSettings::IniFormat);
        legacy.setValue("meta/version", 2);
        ashdesk::saveRecent(legacy, entries);
    }
    ASSERT_TRUE(ashdesk::prepareSettings(iniPath).isEmpty());
    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *home = control<ashdesk::DeviceCollectionView>(window, "homeDevices");
    auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    EXPECT_EQ(home->itemCount(), 22);
    ASSERT_EQ(all->itemCount(), 22);
    const auto statusOf = [&](const char *suffix) {
        auto *lbl = all->findChild<QLabel *>(QStringLiteral("deviceStatus-%1").arg(suffix));
        return lbl ? lbl->text() : QString();
    };
    ASSERT_TRUE(waitUntil([&] { return statusOf("192_0_2_22_44100") == QStringLiteral("状态未知"); }));

    // 先问前 16 个，回来了再问剩下的 6 个。同一份列表只问一轮
    QTest::qWait(300);
    const QStringList probes = cores.probes();
    ASSERT_EQ(probes.size(), 2);
    EXPECT_EQ(probes[0], "--probe " + addresses.mid(0, 16).join(',') + " --ui-control");
    EXPECT_EQ(probes[1], "--probe " + addresses.mid(16).join(',') + " --ui-control");
    EXPECT_EQ(statusOf("192_0_2_1_44100"), QStringLiteral("在线"));
    EXPECT_EQ(statusOf("192_0_2_2_44100"), QStringLiteral("正在被控"));
    EXPECT_EQ(statusOf("192_0_2_17_44100"), QStringLiteral("在线"));
    EXPECT_EQ(statusOf("192_0_2_18_44100"), QStringLiteral("正在被控"));
    EXPECT_EQ(statusOf("192_0_2_22_44100"), QStringLiteral("状态未知"));
}

// 一轮还没问完列表就变了（这里是期间手动新增一台设备）：这轮问完按新列表再问一轮，不丢。
// 第一轮用 probe.hold 卡住：不卡的话它常常在变更之前就回来了，测到的只是平常的一轮接一轮
TEST(DesktopRecent, ListChangedWhileProbingIsProbedAgain) {
    const FakeCores cores;
    cores.write("probe.txt", "@ui probe addr=192.0.2.1:44100 online=1 busy=0\n"
                             "@ui probe addr=192.0.2.2:44100 online=1 busy=1\n"
                             "@ui probe addr=192.0.2.3:44100 online=0\n"
                             "@ui probe addr=192.0.2.4:44100 online=1 busy=0\n");
    cores.write("probe.hold", {});
    const QString iniPath = cores.directory.filePath("desktop.ini");
    {
        QSettings legacy(iniPath, QSettings::IniFormat);
        legacy.setValue("meta/version", 2);
        ashdesk::saveRecent(legacy, {{"192.0.2.1:44100", {}, {}}, {"192.0.2.2:44100", {}, {}}, {"192.0.2.3:44100", {}, {}}});
    }
    ASSERT_TRUE(ashdesk::prepareSettings(iniPath).isEmpty());
    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    ASSERT_TRUE(waitUntil([&] { return cores.probes().size() == 1; }));
    control<QPushButton>(window, "nav1")->click();
    addDevice(window, "Lab Box", "192.0.2.4:44100");
    ASSERT_EQ(all->itemCount(), 4);
    QTest::qWait(300);
    EXPECT_EQ(cores.probes().size(), 1); // 这一轮还没回来，不另起一个核心去问
    cores.remove("probe.hold");
    ASSERT_TRUE(waitUntil([&] { return cores.probes().size() >= 2; }));
    QTest::qWait(300);
    const QStringList probes = cores.probes();
    ASSERT_EQ(probes.size(), 2);
    EXPECT_EQ(probes[0], "--probe 192.0.2.1:44100,192.0.2.2:44100,192.0.2.3:44100 --ui-control");
    EXPECT_TRUE(probes[1].contains("192.0.2.4:44100")) << probes[1].toStdString();
    const auto statusOf = [&](const char *suffix) {
        auto *lbl = all->findChild<QLabel *>(QStringLiteral("deviceStatus-%1").arg(suffix));
        return lbl ? lbl->text() : QString();
    };
    ASSERT_TRUE(waitUntil([&] { return statusOf("192_0_2_4_44100") == QStringLiteral("在线"); }));
    EXPECT_EQ(statusOf("192_0_2_2_44100"), QStringLiteral("正在被控"));
    EXPECT_EQ(statusOf("192_0_2_3_44100"), QStringLiteral("离线"));
}

TEST(DesktopRecent, OldListMigratesAndAliasesAndGroupsPersist) {
    QTemporaryDir directory;
    const QString path = directory.filePath("desktop.ini");
    {
        QSettings legacy(path, QSettings::IniFormat);
        legacy.setValue("connections/recent", QStringList{"192.0.2.1:44100", "[2001:db8::2]:44201", "192.0.2.3:44100"});
    }
    ASSERT_TRUE(ashdesk::prepareSettings(path).isEmpty());
    const auto editEntry = [](ashdesk::MainWindow &window, ashdesk::DeviceCollectionView *view, const QString &key,
                              const QString &alias, const QString &group) {
        ASSERT_TRUE(triggerRowMenuItem(window, view->moreButton(key), "rowMenuRenameBtn"));
        auto *sheet = control<ashdesk::RenameDeviceSheet>(window, "renameDeviceSheet");
        ASSERT_TRUE(sheet->isVisible());
        if (!alias.isNull()) control<QLineEdit>(*sheet, "renNameEdit")->setText(alias);
        if (!group.isNull()) {
            auto *combo = control<QComboBox>(*sheet, "renGroupCombo");
            const int idx = combo->findData(group);
            ASSERT_GE(idx, 0);
            combo->setCurrentIndex(idx);
        }
        control<QPushButton>(*sheet, "saveRenBtn")->click();
        EXPECT_FALSE(sheet->isVisible());
    };
    {
        QSettings settings(path, QSettings::IniFormat);
        EXPECT_FALSE(settings.contains("connections/recent"));
        ashdesk::MainWindow window(settings, directory.path());
        window.show();
        control<QPushButton>(window, "nav1")->click();
        auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
        ASSERT_EQ(all->itemCount(), 3);
        EXPECT_NE(all->rowWidget("192.0.2.1:44100"), nullptr);
        EXPECT_NE(all->rowWidget("[2001:db8::2]:44201"), nullptr);
        EXPECT_NE(all->rowWidget("192.0.2.3:44100"), nullptr);

        ASSERT_TRUE(ashdesk::MainWindowTestAccess::deviceBook(window).addGroup(QStringLiteral("家里")));
        editEntry(window, all, QStringLiteral("[2001:db8::2]:44201"), QStringLiteral(" Laptop "), {});
        editEntry(window, all, QStringLiteral("192.0.2.3:44100"), {}, QStringLiteral("家里"));
        editEntry(window, all, QStringLiteral("192.0.2.1:44100"), {}, QStringLiteral("家里"));
        const QString snapshots = qEnvironmentVariable("ASHDESK_UI_SNAPSHOT_DIR");
        if (!snapshots.isEmpty()) {
            QTest::qWait(50);
            EXPECT_TRUE(QDir().mkpath(snapshots));
            EXPECT_TRUE(window.grab().save(QDir(snapshots).filePath("recent.png")));
        }
        window.close();
    }
    QSettings settings(path, QSettings::IniFormat);
    ashdesk::MainWindow reopened(settings, directory.path());
    reopened.show();
    auto *home = control<ashdesk::DeviceCollectionView>(reopened, "homeDevices");
    ASSERT_EQ(home->itemCount(), 3);
    EXPECT_TRUE(home->findChildren<QLabel *>("groupHeader").isEmpty());
    const QList<ashdesk::DeviceRecord> recentOrder =
        ashdesk::MainWindowTestAccess::deviceBook(reopened).query(ashdesk::BookTab::HomeRecent);
    ASSERT_EQ(recentOrder.size(), 3);
    EXPECT_EQ(recentOrder[0].key, QStringLiteral("192.0.2.1:44100"));
    EXPECT_EQ(recentOrder[1].key, QStringLiteral("[2001:db8::2]:44201"));
    EXPECT_EQ(recentOrder[2].key, QStringLiteral("192.0.2.3:44100"));
    EXPECT_LT(home->rowWidget("192.0.2.1:44100")->y(), home->rowWidget("[2001:db8::2]:44201")->y());
    EXPECT_LT(home->rowWidget("[2001:db8::2]:44201")->y(), home->rowWidget("192.0.2.3:44100")->y());

    control<QPushButton>(reopened, "nav1")->click();
    auto *all = control<ashdesk::DeviceCollectionView>(reopened, "allDevices");
    ASSERT_EQ(all->itemCount(), 3);
    EXPECT_EQ(control<QLabel>(*all, "deviceName-_2001_db8__2__44201")->text(), QStringLiteral("Laptop"));
    EXPECT_EQ(control<QLabel>(*all, "deviceSubtitle-_2001_db8__2__44201")->text(), QStringLiteral("[2001:db8::2]:44201"));
    const auto &book = ashdesk::MainWindowTestAccess::deviceBook(reopened);
    const auto *laptop = book.findByKey(QStringLiteral("[2001:db8::2]:44201"));
    ASSERT_NE(laptop, nullptr);
    EXPECT_EQ(laptop->customName, QStringLiteral("Laptop"));
    const auto *homePc = book.findByKey(QStringLiteral("192.0.2.3:44100"));
    ASSERT_NE(homePc, nullptr);
    EXPECT_EQ(homePc->group, QStringLiteral("家里"));

    control<QPushButton>(reopened, "groupFilterBtn")->click();
    auto *filterMenu = reopened.findChild<ashdesk::GroupFilterMenu *>("groupFilterMenu");
    ASSERT_NE(filterMenu, nullptr);
    control<QPushButton>(*filterMenu, "groupFilterOpt-0")->click();
    EXPECT_EQ(control<QPushButton>(reopened, "groupFilterBtn")->text(), QStringLiteral("家里"));
    EXPECT_EQ(all->itemCount(), 2);
    EXPECT_NE(all->rowWidget("192.0.2.1:44100"), nullptr);
    EXPECT_NE(all->rowWidget("192.0.2.3:44100"), nullptr);
    EXPECT_EQ(all->rowWidget("[2001:db8::2]:44201"), nullptr);
    reopened.close();
}

TEST(DesktopDiagnostics, ArchiveHoldsRecentDumpsLogsAndCapsWithoutSecrets) {
    QTemporaryDir directory;
    const QDir root(directory.path());
    ASSERT_TRUE(root.mkpath("core") && root.mkpath("data") && root.mkpath("out"));
    const QDateTime now = QDateTime::currentDateTime();
    const auto write = [&](const QString &name, const QByteArray &data, int age) {
        QFile file(root.filePath(name));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        ASSERT_EQ(file.write(data), data.size());
        // 先刷出 Qt 的缓冲再改时间：macOS 上缓冲留到关文件时才写，一写修改时间又成了现在（Windows 不会）
        ASSERT_TRUE(file.flush());
        ASSERT_TRUE(file.setFileTime(now.addSecs(-age), QFileDevice::FileModificationTime));
    };
    const QByteArray key = "00112233445566778899aabbccddeeff00112233445566778899AABBCCDDEEFF";
    for (int i = 0; i < 7; ++i)
        write(QString("core/adrd_host-crash-2026010%1-000000.dmp").arg(i), QByteArray("MDMP\0\x01", 6) + char(i), 70 - i);
    write("core/adrd_host.exe", "MZ", 0);
    write("core/host.log",
          "命令行：adrd_client.exe --pair 135792 --host 192.0.2.1 --psk " + key +
              "\n配对码：135 792（10 分钟内有效）\n密钥 0x" + key + "\nadrd_host --pair --port 44100\n",
          5);
    write("core/big.log", "head-marker\n" + QByteArray(ashdesk::kDiagnosticLogTail + 1024, 'x') + "\ntail-marker\n", 4);
    write("core/net.log",
          "12:34:56.789 listen 0.0.0.0:44100 and [::]:44100\npeer=192.168.1.23:50000 relay=203.0.113.9:3478 lo=127.0.0.1\n"
          "v6 [fe80::1%12]:44100 [::1]:44100 fd00::1 2001:db8::8 ::ffff:10.0.0.5\nNVIDIA 32.0.15.6094 os 10.0.26200.1\n",
          4);
    write("data/audit.log", "SESSION_START\tpeer=192.0.2.1:50000 name=笔记本\n", 3);
    write("data/devices.dpapi", key, 2);
    write("data/psk.dpapi", key, 2);
    write("data/caps.json", R"({"adapters":[]})", 1);
    const QString target = root.filePath(QStringLiteral("out/诊断.zip"));
    ASSERT_EQ(ashdesk::packDiagnostics(target, {{"core", root.filePath("core")}, {"data", root.filePath("data")}},
                                       {{"version.txt", "AshDesk test"},
                                        {"ui/host.txt", "配对码：246 801\npeer=[2001:db8::7]:50000 name=Desk"}}),
              QString());
    const auto tar = [](const QStringList &arguments) {
        QProcess process;
        process.start(ashdesk::zipTool(), arguments);
        EXPECT_TRUE(process.waitForFinished(30000));
        EXPECT_EQ(process.exitCode(), 0);
        return QString::fromUtf8(process.readAllStandardOutput());
    };
    // 系统 tar（bsdtar）按 ANSI 代码页收参数：英文系统上中文路径传不进去。产品里先写 pack.zip 再复制过去，不受影响；
    // 这里核对时也换个 ASCII 的名字
    const QString copied = root.filePath(QStringLiteral("out/check.zip"));
    ASSERT_TRUE(QFile::copy(target, copied));
    QStringList entries = tar({"-tf", copied}).split('\n', Qt::SkipEmptyParts);
    for (QString &entry : entries) entry = entry.trimmed();
    entries.sort();
    QStringList expected{"version.txt", "ui/host.txt", "core/host.log", "core/big.log", "core/net.log", "data/audit.log",
                         "data/caps.json"};
    for (int i = 2; i < 7; ++i) expected << QString("core/adrd_host-crash-2026010%1-000000.dmp").arg(i);
    expected.sort();
    EXPECT_EQ(entries, expected);
    tar({"-xf", copied, "-C", root.filePath("out")});
    const auto read = [&root](const QString &name) {
        QFile file(root.filePath("out/" + name));
        EXPECT_TRUE(file.open(QIODevice::ReadOnly)) << name.toStdString();
        return file.readAll();
    };
    for (const QString &entry : expected) {
        const QByteArray content = read(entry).toLower();
        EXPECT_FALSE(content.contains(key.left(32).toLower())) << entry.toStdString();
        for (const char *code : {"135792", "135 792", "246 801"})
            EXPECT_FALSE(content.contains(code)) << entry.toStdString();
        for (const char *address : {"192.0.2.1", "192.168.1.23", "203.0.113.9", "127.0.0.1", "fe80::1", "::1]", "fd00::1",
                                    "2001:db8", "10.0.0.5"})
            EXPECT_FALSE(content.contains(address)) << entry.toStdString() << " " << address;
    }
    EXPECT_EQ(read("core/adrd_host-crash-20260106-000000.dmp"), QByteArray("MDMP\0\x01\x06", 7));
    EXPECT_EQ(read("data/caps.json"), R"({"adapters":[]})");
    EXPECT_TRUE(read("core/host.log").contains("--psk <已隐藏>"));
    EXPECT_TRUE(read("core/host.log").contains("--host <ipv4-public> "));
    EXPECT_TRUE(read("core/host.log").contains("adrd_host --pair --port 44100"));
    EXPECT_TRUE(read("data/audit.log").contains("peer=<ipv4-public>:50000 name=笔记本"));
    EXPECT_TRUE(read("ui/host.txt").contains("peer=[<ipv6-public>]:50000 name=Desk"));
    // 地址只留类别；未指定地址、时间和版本号这些长得像地址的不动
    EXPECT_EQ(read("core/net.log"),
              "12:34:56.789 listen 0.0.0.0:44100 and [::]:44100\n"
              "peer=<ipv4-private>:50000 relay=<ipv4-public>:3478 lo=<ipv4-loopback>\n"
              "v6 [<ipv6-link-local>%12]:44100 [<ipv6-loopback>]:44100 <ipv6-private> <ipv6-public> <ipv6-private>\n"
              "NVIDIA 32.0.15.6094 os 10.0.26200.1\n");
    const QByteArray big = read("core/big.log");
    EXPECT_LE(big.size(), ashdesk::kDiagnosticLogTail);
    EXPECT_TRUE(big.endsWith("tail-marker\n"));
    EXPECT_FALSE(big.contains("head-marker"));
}

TEST(DesktopDiagnostics, CoreLogRotatesOnceItPassesTheLimitAndKeepsTheNewestFew) {
    QTemporaryDir directory;
    const QDir logs(directory.filePath("data/logs"));
    const QString current = ashdesk::coreLogFile(logs.path(), "host");
    EXPECT_EQ(current, logs.filePath("host.log"));
    EXPECT_TRUE(logs.exists());
    const auto fill = [&](char marker, qint64 size) {
        QFile file(current);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        ASSERT_EQ(file.write(QByteArray(size, marker)), size);
    };
    const auto marker = [&](const QString &name) {
        QFile file(logs.filePath(name));
        return file.open(QIODevice::ReadOnly) ? file.read(1) : QByteArray();
    };
    fill('a', ashdesk::kCoreLogLimit);
    EXPECT_EQ(ashdesk::coreLogFile(logs.path(), "host"), current);
    EXPECT_EQ(logs.entryList(QDir::Files), QStringList({"host.log"}));
    // 写满五轮：最新的三份留作 .1 .2 .3，更早的两份删掉；别的核心的日志不受影响
    fill('z', 16);
    QFile::rename(current, logs.filePath("client.log"));
    for (const char round : {'1', '2', '3', '4', '5'}) {
        fill(round, ashdesk::kCoreLogLimit + 1);
        EXPECT_EQ(ashdesk::coreLogFile(logs.path(), "host"), current);
        EXPECT_FALSE(QFile::exists(current));
    }
    EXPECT_EQ(logs.entryList(QDir::Files, QDir::Name), QStringList({"client.log", "host.1.log", "host.2.log", "host.3.log"}));
    EXPECT_EQ(marker("host.1.log"), "5");
    EXPECT_EQ(marker("host.2.log"), "4");
    EXPECT_EQ(marker("host.3.log"), "3");
    EXPECT_EQ(marker("client.log"), "z");
}

// 诊断包里的 ui/client.txt、ui/host.txt：核心的输出一段一段来，不一定在行尾断开；只留最近 kUiLogLines 行
TEST(DesktopDiagnostics, UiLogJoinsChunksAndKeepsOnlyTheNewestLines) {
    QStringList lines;
    ashdesk::appendUiLog(lines, u"first line\r\nsecond ");
    ashdesk::appendUiLog(lines, u"half\r");
    ashdesk::appendUiLog(lines, u"\nthird\n");
    EXPECT_EQ(lines.join('\n'), "first line\nsecond half\nthird\n");
    // 核心退出前的最后一行没有换行：照样留着
    QStringList last;
    ashdesk::appendUiLog(last, u"exit 3");
    EXPECT_EQ(last.join('\n'), "exit 3");

    QStringList many;
    QString burst;
    for (qsizetype i = 0; i < ashdesk::kUiLogLines + 5; ++i) burst += QStringLiteral("line %1\n").arg(i);
    ashdesk::appendUiLog(many, burst);
    ASSERT_EQ(many.size(), ashdesk::kUiLogLines);
    EXPECT_EQ(many.first(), "line 6");
    EXPECT_TRUE(many.join('\n').endsWith(QStringLiteral("line %1\n").arg(ashdesk::kUiLogLines + 4)));
    ashdesk::appendUiLog(many, u"tail\n");
    EXPECT_EQ(many.size(), ashdesk::kUiLogLines);
    EXPECT_EQ(many.first(), "line 7");
    EXPECT_TRUE(many.join('\n').endsWith(QStringLiteral("line %1\ntail\n").arg(ashdesk::kUiLogLines + 4)));
}

namespace {

struct Redaction {
    QString raw;
    QString redacted;
    bool flagged; // 打包前的复查（hasUnredactedSecrets）对原样的这一句报不报
};

} // namespace

// 代理和服务器的账号密码、认证头、二次验证（otpauth:// 和 --totp 的码）、命令行和配置里的密码、提示行里的临时密码都换成占位；
// 不是秘密的照旧：--password - 是从标准输入读，--totp session 是模式名，按设备代码连的“设备代码@地址”不是 URL 里的账号
TEST(DesktopDiagnostics, RedactsProxyUrlsHeadersTotpAndCliCredentials) {
    const Redaction cases[]{
        {"http://alice:P@ss:w0rd!@10.10.1.5:8080/api?token=sec99&mode=1",
         "http://<已隐藏>@<ipv4-private>:8080/api?token=<已隐藏>&mode=1", true},
        {R"(socks5h://corp\\bob:123456@proxy.corp.local:1080)", "socks5h://<已隐藏>@proxy.corp.local:1080", true},
        {"socks5://useronly@[2001:db8::9]:1080", "socks5://<已隐藏>@[<ipv6-public>]:1080", true},
        {"wss://relay.example/ws?rikey=0a1b2c&mode=1", "wss://relay.example/ws?rikey=<已隐藏>&mode=1", false},
        {"Proxy-Authorization: Basic YWxpY2U6cGFzcw== code=407", "Proxy-Authorization: Basic <已隐藏> code=407", true},
        {"Authorization: Bearer eyJhbGciOiJIUzI1NiJ9.payload.sig", "Authorization: Bearer <已隐藏>", true},
        {R"(Proxy-Authorization: Digest username="bob", realm="corp", response="6629fae49393a05397450978507c4ef1")",
         "Proxy-Authorization: Digest <已隐藏>", true},
        {"TOTP-URI otpauth://totp/AshDesk:alice@pc?secret=JBSWY3DPEHPK3PXP&issuer=AshDesk", "TOTP-URI otpauth://<已隐藏>", true},
        {"--password Summer-2026", "--password <已隐藏>", false},
        {"--proxy-password=Summer-2026 --proxy-user alice", "--proxy-password=<已隐藏> --proxy-user <已隐藏>", false},
        {"--password - --ui-control", "--password - --ui-control", false},
        {"--totp 246810", "--totp <已隐藏>", false},
        {"--totp session", "--totp session", false},
        {"--server-key EXAMPLE+KEY+not+a+real+key+0000000000000=", "--server-key <已隐藏>", false},
        {"password fixed MyFixed#2026", "password fixed <已隐藏>", false},
        {R"({"proxy_password": "hunter2", "proxy": "corp"})", R"({"proxy_password": "<已隐藏>", "proxy": "corp"})", false},
        {"proxy_user=alice; server_key = abc123", "proxy_user=<已隐藏>; server_key = <已隐藏>", false},
        {"临时密码：4829 1735", "临时密码：<已隐藏>", false},
        {"固定密码: MyFixed#2026", "固定密码: <已隐藏>", false},
        {"--connect 482113905@5.253.17.21:44200", "--connect 482113905@<ipv4-public>:44200", false},
    };
    for (const Redaction &line : cases) {
        EXPECT_EQ(ashdesk::redactSecrets(line.raw), line.redacted) << line.raw.toStdString();
        EXPECT_EQ(ashdesk::hasUnredactedSecrets(line.raw), line.flagged) << line.raw.toStdString();
        EXPECT_FALSE(ashdesk::hasUnredactedSecrets(line.redacted)) << line.redacted.toStdString();
    }
}

// 本机路径：用户主目录换成 <user-home>（后面的相对路径留着好查），UNC 共享换成 <unc-share>，别的盘符路径只留带扩展名的文件名；
// 系统目录、命名管道、URL 里的 /Users /home 不动
TEST(DesktopDiagnostics, RedactsCrossPlatformPathsWhilePreservingSystemAndPipeNames) {
    const Redaction cases[]{
        {R"(C:\Users\Wang\AppData\Local\AshDesk\data\logs\host.log)", R"(<user-home>\AppData\Local\AshDesk\data\logs\host.log)", true},
        {R"(C:\Users\John Doe\Desktop\a.zip)", R"(<user-home>\Desktop\a.zip)", true},
        {R"("C:\\Users\\Wang\\AppData\\Local\\AshDesk\\caps.json")", R"("<user-home>\\AppData\\Local\\AshDesk\\caps.json")", true},
        {"file:///C:/Users/Wang/test.log", "file:///<user-home>/test.log", true},
        {R"(D:\Documents and Settings\Wang\x.txt)", R"(<user-home>\x.txt)", true},
        {"/Users/alice.chen/Library/Logs/ashdesk.log", "<user-home>/Library/Logs/ashdesk.log", true},
        {"/home/dev_ops/.config/ashdesk/host.log", "<user-home>/.config/ashdesk/host.log", true},
        {"/root/.config/ashdesk/host.log", "<user-home>/.config/ashdesk/host.log", false},
        {R"(D:\私人目录\虚拟桌面\adrd_host.exe)", R"(<path>\adrd_host.exe)", true},
        {R"(workingDir=D:\私人目录\虚拟桌面)", "workingDir=<path>", true},
        {R"(D:\dir.v2\logs)", "<path>", true},
        {R"(D:\x\.gitignore)", "<path>", true},
        {R"(C:\tools\custom_dir)", "<path>", true},
        {R"("C:\\tools\\ashdesk\\app.log")", R"("<path>\\app.log")", true},
        {R"(\\corp-nas\secret-share\keys\prod.psk)", R"(<unc-share>\keys\prod.psk)", true},
        {R"(--psk-file E:\客户密钥.key)", "--psk-file <path>", true},
        {R"(C:\Windows\System32\tar.exe)", R"(C:\Windows\System32\tar.exe)", false},
        {R"(C:\Program Files (x86)\Vendor\tool.exe)", R"(C:\Program Files (x86)\Vendor\tool.exe)", false},
        {R"(\\.\pipe\AshDeskSvc.ui)", R"(\\.\pipe\AshDeskSvc.ui)", false},
        {"https://example.com/Users/guide", "https://example.com/Users/guide", false},
        {"http://[::1]:8080/home/status", "http://[<ipv6-loopback>]:8080/home/status", false},
    };
    for (const Redaction &line : cases) {
        EXPECT_EQ(ashdesk::redactSecrets(line.raw), line.redacted) << line.raw.toStdString();
        EXPECT_EQ(ashdesk::hasUnredactedSecrets(line.raw), line.flagged) << line.raw.toStdString();
        EXPECT_FALSE(ashdesk::hasUnredactedSecrets(line.redacted)) << line.redacted.toStdString();
    }
    // 跑测试的这个账户自己的主目录，不管它在哪儿；名字比它多一个字的别的目录不能只换掉前半截
    const QString home = QDir::cleanPath(QDir::homePath());
    EXPECT_EQ(ashdesk::redactSecrets(QDir::toNativeSeparators(home + "/logs/x.log")),
              "<user-home>" + QDir::toNativeSeparators("/logs/x.log"));
    const QString longer = ashdesk::redactSecrets(QDir::toNativeSeparators(home + "2/x.log"));
    EXPECT_FALSE(longer.contains(QDir(home).dirName() + "2")) << longer.toStdString();
    EXPECT_FALSE(longer.startsWith("<user-home>2")) << longer.toStdString();
}

// 日志目录里的符号链接不跟：不然一个链接就能把目录外的文件带进包里。Windows 上要用 CreateSymbolicLinkW（QFile::link 建的是
// .lnk 快捷方式），没有建符号链接的权限（不是管理员、没开开发者模式）时只查超长的那一行。
// 末尾 2 MiB 里一个换行都没有（坏文件、二进制起了 .log 的名字）：不能整份变成空的，从第一个完整的 UTF-8 字符开始留
TEST(DesktopDiagnostics, PackSkipsSymlinksAndHandlesLongSingleLineWithoutNewline) {
    QTemporaryDir directory;
    const QDir root(directory.path());
    ASSERT_TRUE(root.mkpath("core") && root.mkpath("out"));
    const auto write = [&](const QString &name, const QByteArray &data) {
        QFile file(root.filePath(name));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        ASSERT_EQ(file.write(data), data.size());
    };
    QByteArray line = QByteArray("汉").repeated(ashdesk::kDiagnosticLogTail / 3 + 1000) + " http://u:p@192.168.1.9:8080 结束";
    // 让末尾 2 MiB 从一个汉字的中间开始
    while ((uchar(line.at(line.size() - ashdesk::kDiagnosticLogTail)) & 0xC0) != 0x80) line += ' ';
    write("core/long.log", line);
    write("secret.txt", "outside-the-folder secret");
#ifdef Q_OS_WIN
    const std::wstring link = QDir::toNativeSeparators(root.filePath("core/leak.log")).toStdWString();
    const std::wstring secret = QDir::toNativeSeparators(root.filePath("secret.txt")).toStdWString();
    const bool linked = CreateSymbolicLinkW(link.c_str(), secret.c_str(), SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE) != 0;
    const DWORD error = linked ? DWORD(ERROR_SUCCESS) : GetLastError();
    if (!linked) {
        ASSERT_EQ(error, DWORD(ERROR_PRIVILEGE_NOT_HELD));
        std::printf("[ note ] no privilege to create a symbolic link here: only the long line is checked\n");
    }
#else
    const bool linked = QFile::link(root.filePath("secret.txt"), root.filePath("core/leak.log"));
    ASSERT_TRUE(linked);
#endif
    if (linked) {
        ASSERT_TRUE(QFileInfo(root.filePath("core/leak.log")).isSymbolicLink());
    }
    const QString target = root.filePath("pack.zip");
    ASSERT_EQ(ashdesk::packDiagnostics(target, {{"core", root.filePath("core")}}, {}), QString());
    QProcess tar;
    tar.start(ashdesk::zipTool(), {"-tf", target});
    ASSERT_TRUE(tar.waitForFinished(30000));
    EXPECT_EQ(QString::fromUtf8(tar.readAllStandardOutput()).trimmed(), "core/long.log");
    tar.start(ashdesk::zipTool(), {"-xf", target, "-C", root.filePath("out")});
    ASSERT_TRUE(tar.waitForFinished(30000));
    QFile stored(root.filePath("out/core/long.log"));
    ASSERT_TRUE(stored.open(QIODevice::ReadOnly));
    const QByteArray content = stored.readAll();
    EXPECT_GE(content.size(), ashdesk::kDiagnosticLogTail - 2);
    EXPECT_TRUE(content.startsWith("汉汉"));
    EXPECT_EQ(QString::fromUtf8(content).toUtf8(), content) << "not valid UTF-8";
    EXPECT_TRUE(content.trimmed().endsWith("http://<已隐藏>@<ipv4-private>:8080 结束"));
}

// 有一份日志读不出来（被别的程序独占着、没有读权限）：整个不打，说是哪个文件，不往包里放个空文件
TEST(DesktopDiagnostics, UnreadableLogCancelsThePackAndNamesTheFile) {
    QTemporaryDir directory;
    const QDir root(directory.path());
    ASSERT_TRUE(root.mkpath("core"));
    const QString log = root.filePath("core/host.log");
    {
        QFile file(log);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        ASSERT_EQ(file.write("log line\n"), 9);
    }
#ifdef Q_OS_WIN
    // 别的程序开着它，不许别人读
    const HANDLE held = CreateFileW(QDir::toNativeSeparators(log).toStdWString().c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    ASSERT_NE(held, INVALID_HANDLE_VALUE);
    const struct Holder {
        HANDLE handle;
        ~Holder() { CloseHandle(handle); }
    } holder{held};
#else
    ASSERT_TRUE(QFile::setPermissions(log, {}));
    if (QFile(log).open(QIODevice::ReadOnly)) GTEST_SKIP() << "root reads the file whatever its permissions";
#endif
    const QString target = root.filePath("pack.zip");
    EXPECT_EQ(ashdesk::packDiagnostics(target, {{"core", root.filePath("core")}}, {{"version.txt", "AshDesk test"}}),
              "无法读取 " + QDir::toNativeSeparators(log));
    EXPECT_FALSE(QFile::exists(target));
}

// 设置 → 诊断：打包之前就说清楚包里去掉了什么、还留着什么（设计稿的原句），读屏软件在“打包诊断”按钮上也读这一句
TEST(DesktopDiagnostics, SettingsSayWhatThePackStillHoldsBeforePacking) {
    const struct Chinese {
        ~Chinese() { ashdesk::useLanguage(1); }
    } restore;
    for (const auto &[language, note] :
         {std::pair{1, QStringLiteral("日志里的密钥和 IP 地址已去掉；崩溃转储、主机名和设备名仍在，不要公开发布")},
          std::pair{2, QStringLiteral("Keys and IP addresses are removed from logs; crash dumps, host names and device names remain "
                                      "— do not post publicly.")}}) {
        ashdesk::useLanguage(language);
        QTemporaryDir directory;
        QSettings settings(directory.filePath("desktop.ini"), QSettings::IniFormat);
        ashdesk::MainWindow window(settings, directory.path());
        const QList<QLabel *> labels = window.findChildren<QLabel *>();
        EXPECT_TRUE(std::any_of(labels.begin(), labels.end(), [&](const QLabel *label) { return label->text() == note; }))
            << language;
        EXPECT_EQ(control<QPushButton>(window, "packDiagnostics")->accessibleDescription(), note);
    }
}

TEST(DesktopLanguage, EnglishLeavesNoChineseOnScreenAndTheChoicePersists) {
    QTemporaryDir directory;
    const QString path = directory.filePath("desktop.ini");
    ashdesk::useLanguage(2);
    {
        QSettings settings(path, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, directory.path());
        window.show();
        QTest::qWait(30);
        QStringList texts = screenTexts(window);
        auto *devices = control<ashdesk::DeviceCollectionView>(window, "allDevices");
        texts << screenTexts(*devices);
        expectNoChinese(texts);
        const QString snapshots = qEnvironmentVariable("ASHDESK_UI_SNAPSHOT_DIR");
        if (!snapshots.isEmpty()) saveSnapshots(window, QDir(snapshots).filePath("en"));
        control<QComboBox>(window, "language")->setCurrentIndex(2);
        EXPECT_EQ(control<QLabel>(window, "message")->text(), "The language changes after AshDesk restarts");
    }
    ashdesk::useLanguage(1);
    QSettings restored(path, QSettings::IniFormat);
    ashdesk::MainWindow reopened(restored, directory.path());
    EXPECT_EQ(control<QComboBox>(reopened, "language")->currentIndex(), 2);
    EXPECT_EQ(reopened.windowTitle(), QStringLiteral("AshDesk · 极帧"));
}

TEST(DesktopLanguage, EnglishCoversLiveStatusTrayPairedDevicesDiagnosticsAndDialogs) {
    const struct English {
        English() { ashdesk::useLanguage(2); }
        ~English() { ashdesk::useLanguage(1); }
    } english;
    const FakeCores cores;
    cores.write("devices.txt", "@ui device id=00112233445566778899aabbccddeeff name=Laptop perms=control,files "
                               "paired=1762000000 temp=1\n");
    cores.write("totp.txt", "246810");
    cores.storeKey();                            // 按地址连走共享密钥（没存过的走号码，见 DesktopDirect）
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    QStringList texts;
    const auto collect = [&] { texts << screenTexts(window); };
    const auto answer = [&](QMessageBox::StandardButton button) {
        QTimer::singleShot(0, &window, [&texts, button] {
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            ASSERT_NE(dialog, nullptr);
            texts << screenTexts(*dialog);
            dialog->button(button)->click();
        });
    };

    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    for (const char *phase : {"lookup", "handshake", "negotiate", "configure"}) {
        client->consume(QByteArray("@ui phase=") + phase + " path=direct secure=1 reconnects=0\n");
        collect();
    }
    for (const char *path : {"direct", "relay", "tcp"}) {
        client->consume(QByteArray("@ui phase=stream path=") + path + " secure=1 reconnects=0\n");
        collect();
    }
    client->consume("@ui stats fps=59.8 lat_ms=4.2 rtt_ms=1.6 mbps=0.10 loss=0.0 path=direct enc=1 cap=4 perms=127 state=0\n");
    // 每秒的统计在会话窗口里看，主窗口不显示（G5-01）；连接走到哪了在状态栏上
    EXPECT_FALSE(screenTexts(window).join('\n').contains("59.8 fps"));
    control<QPushButton>(window, "nav0")->click();
    snapshot(window, "en-session");
    // 新核心给名字（含转义的空格）
    client->consume("@ui stats fps=60.0 lat_ms=5.2 rtt_ms=0.4 mbps=0.11 loss=0.0 path=direct enc=6 cap=4 perms=255 state=16 encoder=QSV codec=HEVC\\s4:4:4\n");
    EXPECT_FALSE(screenTexts(window).join('\n').contains("60.0 fps"));
    // 解码后端（decoder=，引擎的 docs/音视频管线架构.md §6）
    client->consume("@ui stats fps=59.0 lat_ms=3.3 rtt_ms=0.1 mbps=0.20 loss=0.0 path=direct enc=1 cap=4 perms=255 state=16 encoder=NVENC codec=H.264 decoder=openh264 dec_err=injected\n");
    EXPECT_FALSE(screenTexts(window).join('\n').contains("59.0 fps"));
    client->consume("@ui stats fps=59.0 lat_ms=3.3 rtt_ms=0.1 mbps=0.20 loss=0.0 path=direct enc=1 cap=4 perms=255 state=16 encoder=NVENC codec=HEVC decoder=vaapi\n");
    EXPECT_FALSE(screenTexts(window).join('\n').contains("59.0 fps"));

    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    for (const char *report : {"@ui phase=listening\n", "@ui phase=negotiate\n",
                               "@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control,files,clipboard,audio,mic,curtain,forward\n",
                               "@ui stats fps=60 mbps=35.29 rtt_ms=0.2 loss=0.0 path=direct enc=1 cap=1 perms=view curtain=0 blocked=0\n",
                               "@ui pair code=135792 ttl=600 temp=0\n", "@ui pair code=246801 ttl=600 temp=1\n",
                               "@ui pair done name=Laptop id=00112233 temp=1\n"}) {
        host->consume(report);
        collect();
    }
    EXPECT_EQ(control<QLabel>(window, "message")->text(), "Paired: Laptop");
    if (auto *permissions = window.findChild<QMenu *>("trayPermissions")) {
        EXPECT_EQ(permissions->actions().size(), 7);
    }
    host->consume("@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control,files,clipboard,audio,mic,curtain,forward\n"
                  "@ui stats fps=60 mbps=35.29 rtt_ms=0.2 loss=0.0 path=direct enc=1 cap=1 perms=control,files curtain=0 blocked=0\n");
    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "openPairing")->click();
    {
        auto *pairDlg = control<QWidget>(window, "pairingDialog");
        ASSERT_FALSE(pairDlg->isHidden());
        host->consume("@ui pair code=135792 ttl=600 temp=1\n");
        collect();
        snapshot(window, "en-host-pairing");
        control<QPushButton>(*pairDlg, "closePairing")->click();
    }
    host->consume("@ui pair closed reason=closed\n@ui phase=listening\n");
    control<QPushButton>(window, "nav0")->click();

    // N4：信任这台设备（入口、确认框、成了和没成的各句），固定密码的各句，对方信任了本机
    host->consume("@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control trust=1 dev=00112233445566778899aabbccddeeff\n");
    EXPECT_FALSE(control<QPushButton>(window, "trustDevice")->isHidden());
    collect();
    snapshot(window, "en-host-trust");
    answer(QMessageBox::Cancel);
    control<QPushButton>(window, "trustDevice")->click();
    for (const char *report : {"@ui trusted ok=1 name=Laptop id=00112233\n", "@ui trusted ok=0 error=none\n", "@ui trusted ok=0 error=changed\n",
                               "@ui trusted ok=0 error=old-client\n", "@ui trusted ok=0 error=store\n", "@ui trusted ok=0 error=later\n",
                               "@ui fixed set=0\n", "@ui fixed set=0 error=weak\n", "@ui fixed set=0 error=store\n",
                               "@ui fixed set=0 error=off\n", "@ui fixed set=0 error=renumbered\n", "@ui fixed set=0 error=locked\n"}) {
        host->consume(report);
        collect();
    }
    EXPECT_EQ(control<QLabel>(window, "message")->text(), "The fixed password was not changed (locked)");
    control<QPushButton>(window, "setFixed")->click();
    {
        auto *fixedDlg = control<QWidget>(window, "fixedPasswordDialog");
        ASSERT_FALSE(fixedDlg->isHidden());
        collect();
        control<QLineEdit>(*fixedDlg, "fixedPass1")->setText("Summer-2026");
        control<QLineEdit>(*fixedDlg, "fixedPass2")->setText("Summer-2026");
        control<QPushButton>(*fixedDlg, "saveFixed")->click();
        EXPECT_TRUE(fixedDlg->isHidden());
    }
    host->consume("@ui fixed set=1\n");
    EXPECT_EQ(control<QLabel>(window, "message")->text(), "Fixed password set");
    collect();
    control<QPushButton>(window, "clearFixed")->click();
    {
        auto *clearDlg = control<QWidget>(window, "clearFixedConfirm");
        ASSERT_FALSE(clearDlg->isHidden());
        collect();
        control<QPushButton>(*clearDlg, "confirmClearFixed")->click();
        EXPECT_TRUE(clearDlg->isHidden());
    }
    host->consume("@ui fixed set=0\n");
    collect();
    // 临时密码的开关、长度下拉和各句：关了而固定密码也没设时的提醒，存不下来、认不得的原因、主机没开连接密码
    host->consume("@ui temp on=1 keep=0 len=8\n");
    collect();
    {
        auto *tempLength = control<QComboBox>(window, "tempLength");
        EXPECT_EQ(tempLength->accessibleName(), "One-time password length");
        EXPECT_EQ(tempLength->itemText(0), "6 digits");
        EXPECT_EQ(tempLength->itemText(1), "8 digits");
        EXPECT_EQ(tempLength->itemText(2), "10 digits");
    }
    control<QCheckBox>(window, "tempPassword")->click();
    host->consume("@ui temp on=0 keep=0\n");
    EXPECT_EQ(control<QLabel>(window, "message")->text(),
              "The one-time password is off and no fixed password is set: only trusted devices can connect by device code now");
    collect();
    for (const char *report : {"@ui temp on=0 keep=0 error=store\n", "@ui temp on=0 keep=0 error=locked\n", "@ui temp on=1 keep=0 error=off\n"}) {
        host->consume(report);
        collect();
    }
    host->consume("@ui phase=listening\n");
    for (const char *report : {"@ui remembered=1\n", "@ui remembered=0\n", "@ui fwd ok=0 port=1080\n", "@ui fwd ok=0\n"}) {
        client->consume(report);
        collect();
    }

    // 已配对设备：列表、改权限、吊销确认、空列表；窄窗口里隐藏行内 .pset 摘要按钮并显示「⋯」菜单，不撑出水平滚动
    control<QPushButton>(window, "nav1")->click();
    auto *allDevices = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    const auto scrollsSideways = [&] {
        auto *scroll = qobject_cast<QScrollArea *>(control<QStackedWidget>(window, "pages")->currentWidget());
        return !scroll || scroll->horizontalScrollBar()->maximum() > 0;
    };
    const auto permBtn = [&] { return findChildWithPrefix<QPushButton>(*allDevices, QStringLiteral("devicePerms-dev_00112233")); };
    const auto moreBtn = [&] { return findChildWithPrefix<QPushButton>(*allDevices, QStringLiteral("deviceMore-dev_00112233")); };
    ASSERT_TRUE(waitUntil([&] { return permBtn() != nullptr; }));
    window.resize(640, 480);
    ASSERT_TRUE(waitUntil([&] {
        return !scrollsSideways() && permBtn() == nullptr && moreBtn() != nullptr && moreBtn()->isVisible();
    }));
    EXPECT_FALSE(scrollsSideways());
    EXPECT_EQ(permBtn(), nullptr);
    auto *enMore = moreBtn();
    ASSERT_NE(enMore, nullptr);
    EXPECT_TRUE(enMore->isVisible());
    collect();
    snapshot(window, "en-paired-small");
    auto *enPermAct = openAndFindRowMenuButton(window, enMore, "rowMenuPermBtn");
    ASSERT_NE(enPermAct, nullptr);
    EXPECT_EQ(enPermAct->text(), QStringLiteral("Permissions…"));
    enPermAct->click();
    QTest::qWait(10);
    auto *enPermDlg = window.findChild<QWidget *>("devicePermDialog");
    ASSERT_TRUE(enPermDlg && enPermDlg->isVisible());
    enPermDlg->findChild<QCheckBox *>("permCheck-audio")->click();
    enPermDlg->findChild<QPushButton *>("savePerm")->click();
    ASSERT_TRUE(waitUntil([&] { return allDevices->isEnabled(); }));
    collect();
    cores.write("devices.txt", {});
    ASSERT_TRUE(triggerRowMenuItem(window, moreBtn(), "rowMenuUnpairBtn"));
    auto *dangerSheet = control<ashdesk::ConfirmDangerSheet>(window, "deviceDangerSheet");
    ASSERT_TRUE(dangerSheet->isVisible());
    dangerSheet->confirmButton()->click();
    ASSERT_TRUE(waitUntil([&] {
        return control<QLabel>(window, "message")->text() == QStringLiteral("Revoked pairing with “Laptop”") &&
               findChildWithPrefix<QPushButton>(*allDevices, QStringLiteral("deviceMore-dev_00112233")) == nullptr;
    }));
    EXPECT_EQ(control<QLabel>(window, "message")->text(), QStringLiteral("Revoked pairing with “Laptop”"));
    collect();
    // 在跑的主机对吊销的另外两种答复（N4）
    for (const char *report : {"@ui revoked ok=0 id=00112233 error=store\n", "@ui revoked ok=0 error=none\n"}) {
        host->consume(report);
        collect();
    }
    for (int i = 0; i < 5; ++i) {
        control<QPushButton>(window, qPrintable(QString("nav%1").arg(i)))->click();
        QTest::qWait(10);
        EXPECT_FALSE(scrollsSideways()) << "page " << i;
    }

    // 网络诊断：核心不带说明文字时界面自己给结论；没给结论就退出也要有话说
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav6")->click();
    auto *netdiag = control<QPushButton>(window, "startNetdiag");
    for (const char *verdict : {"direct", "relay", "tcp", "unknown", ""}) {
        cores.write("netdiag.txt", *verdict ? QByteArray("@ui diag item=nat ok=1 value=cone\n@ui diag item=verdict value=") + verdict + "\n"
                                            : QByteArray());
        netdiag->click();
        ASSERT_TRUE(waitUntil([&] { return netdiag->isEnabled(); }));
        EXPECT_FALSE(control<QLabel>(window, "netdiagVerdict")->text().isEmpty());
        collect();
    }
    snapshot(window, "en-netdiag-small");
    control<QPushButton>(window, "advNav3")->click();
    snapshot(window, "en-security-small");
    control<QPushButton>(window, "advNav0")->click();
    snapshot(window, "en-network-small");

    // 驱动没装的询问（两种驱动各一句）：取消；点安装而测试环境里没有安装脚本，状态栏说要跑什么
    {
        DriverPrompts prompts(window, {QMessageBox::Cancel, QMessageBox::Yes}, "en-driver-prompt");
        host->consume("@ui need driver=vdisplay\n");
        ASSERT_TRUE(waitUntil([&] { return prompts.seen.size() == 1; }));
        host->consume("@ui need driver=vaudio\n");
        ASSERT_TRUE(waitUntil([&] { return prompts.seen.size() == 2; }));
        EXPECT_EQ(control<QLabel>(window, "message")->text(),
                  "Install script not found. Run install.ps1 -Drivers vaudio from the install package in an elevated PowerShell");
        for (const QStringList &prompt : std::as_const(prompts.seen)) texts << prompt;
        collect();
        QTest::qWait(30);
        EXPECT_FALSE(scrollsSideways());
        // 不用 snapshot()：它切主题会存一次设置，状态栏的话就被“设置已保存”换掉了
        const QString snapshots = qEnvironmentVariable("ASHDESK_UI_SNAPSHOT_DIR");
        if (!snapshots.isEmpty()) {
            EXPECT_TRUE(window.grab().save(QDir(snapshots).filePath("en-driver-no-script-small.png")));
        }
    }

    // 二次验证：主机没生成密钥的提示；客户端被要求输动态码的浮层，取消后回主页、状态栏空着
    control<QComboBox>(window, "totp")->setCurrentIndex(1);
    control<QPushButton>(window, "startHost")->click();
    collect();
    bool prompted = false;
    QTimer poller;
    QObject::connect(&poller, &QTimer::timeout, &window, [&] {
        auto *dialog = window.findChild<QWidget *>("passwordDialog");
        if (!dialog || !dialog->isVisible()) return;
        prompted = true;
        texts << screenTexts(*dialog);
        const QString snapshots = qEnvironmentVariable("ASHDESK_UI_SNAPSHOT_DIR");
        if (!snapshots.isEmpty()) {
            EXPECT_TRUE(dialog->grab().save(QDir(snapshots).filePath("en-totp-prompt.png")));
        }
        control<QPushButton>(*dialog, "cancelPassword")->click();
    });
    poller.start(20);
    control<QLineEdit>(window, "address")->setText("192.0.2.9:44100");
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return prompted && !client->busy(); }));
    // 下面问密码的是同一张浮层：这个别再去点它
    poller.stop();
    EXPECT_TRUE(control<QLabel>(window, "clientStatus")->text().isEmpty());
    collect();

    // 按号码连：对方不认得这台设备，核心说要密码，弹输入密码浮层；取消后回主页、状态栏空着
    bool asked = false;
    QTimer passwordPoller;
    QObject::connect(&passwordPoller, &QTimer::timeout, &window, [&] {
        auto *dialog = window.findChild<QWidget *>("passwordDialog");
        if (dialog == nullptr || !dialog->isVisible()) {
            return;
        }
        asked = true;
        texts << screenTexts(*dialog);
        const QString snapshots = qEnvironmentVariable("ASHDESK_UI_SNAPSHOT_DIR");
        if (!snapshots.isEmpty()) {
            EXPECT_TRUE(dialog->grab().save(QDir(snapshots).filePath("en-password-prompt.png")));
        }
        control<QPushButton>(*dialog, "cancelPassword")->click();
    });
    constexpr int kPromptPollMs = 20;
    passwordPoller.start(kPromptPollMs);
    control<QLineEdit>(window, "address")->setText("987 654 321");
    control<QPushButton>(window, "connect")->click();
    EXPECT_EQ(connectingNow(window), "Finding the device");
    collect();
    ASSERT_TRUE(waitUntil([&] { return asked && !client->busy(); }));
    EXPECT_TRUE(control<QLabel>(window, "clientStatus")->text().isEmpty());
    collect();

    // 被控中打开配对弹窗（免重启不中断当前会话）；切至展示与输入配对码检查英文覆盖，会话结束后收尾
    control<QComboBox>(window, "totp")->setCurrentIndex(0);
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == "Host running"; }));
    host->consume("@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control\n");
    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "openPairing")->click();
    {
        auto *pairDlg = control<QWidget>(window, "pairingDialog");
        ASSERT_FALSE(pairDlg->isHidden());
        collect();
        control<QPushButton>(*pairDlg, "tabEnterCode")->click();
        collect();
        control<QPushButton>(*pairDlg, "closePairing")->click();
    }
    control<QPushButton>(window, "nav0")->click();
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    collect();
    expectNoChinese(texts);
    window.close();
}

TEST(DesktopWidgets, DeviceValidationUpdateAndRemovalPersistWithoutTruncatingOtherRows) {
    QTemporaryDir directory;
    const QString path = directory.filePath("desktop.ini");
    {
        QSettings settings(path, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, directory.path());
        window.show();
        control<QPushButton>(window, "nav1")->click();
        addDevice(window, "Workstation", "192.0.2.1", true);
        addDevice(window, "Laptop", "[2001:db8::2]:44201");
        // DS-24: 重复添加同地址应拦截提示而非静默覆盖，改名通过重命名弹窗完成
        control<QPushButton>(window, "addDevice")->click();
        auto *addSheet = control<ashdesk::AddDeviceSheet>(window, "addDeviceSheet");
        control<QLineEdit>(*addSheet, "addTargetEdit")->setText(QStringLiteral("192.0.2.1:44100"));
        EXPECT_FALSE(control<QPushButton>(*addSheet, "confirmAddBtn")->isEnabled());
        EXPECT_EQ(control<QLabel>(*addSheet, "addErrorLabel")->text(), QStringLiteral("这台设备已经在列表里"));
        control<QPushButton>(*addSheet, "cancelAddBtn")->click();

        auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
        ASSERT_TRUE(triggerRowMenuItem(window, all->moreButton(QStringLiteral("192.0.2.1:44100")), "rowMenuRenameBtn"));
        auto *renSheet = control<ashdesk::RenameDeviceSheet>(window, "renameDeviceSheet");
        control<QLineEdit>(*renSheet, "renNameEdit")->setText(QStringLiteral("Studio"));
        control<QPushButton>(*renSheet, "saveRenBtn")->click();

        ASSERT_EQ(all->itemCount(), 2);
        EXPECT_EQ(control<QLabel>(*all, "deviceName-192_0_2_1_44100")->text(), "Studio");
        EXPECT_EQ(control<QLabel>(*all, "deviceName-_2001_db8__2__44201")->text(), "Laptop");

        ASSERT_TRUE(triggerRowMenuItem(window, all->moreButton(QStringLiteral("192.0.2.1:44100")), "rowMenuRemoveBtn"));
        auto *danger = control<ashdesk::ConfirmDangerSheet>(window, "deviceDangerSheet");
        ASSERT_TRUE(danger->isVisible());
        danger->cancelButton()->click();
        EXPECT_EQ(all->itemCount(), 2);

        ASSERT_TRUE(triggerRowMenuItem(window, all->moreButton(QStringLiteral("192.0.2.1:44100")), "rowMenuRemoveBtn"));
        ASSERT_TRUE(danger->isVisible());
        danger->confirmButton()->click();
        ASSERT_EQ(all->itemCount(), 1);
        window.close();
    }
    QSettings settings(path, QSettings::IniFormat);
    ashdesk::MainWindow reopened(settings, directory.path());
    auto *all = control<ashdesk::DeviceCollectionView>(reopened, "allDevices");
    ASSERT_EQ(all->itemCount(), 1);
    EXPECT_EQ(control<QLabel>(*all, "deviceName-_2001_db8__2__44201")->text(), "Laptop");
}

TEST(DesktopGlass, IdleRepaintReusesCachesWhileResizeAndScrollRecompose) {
    QTemporaryDir directory;
    QSettings settings(directory.filePath("desktop.ini"), QSettings::IniFormat);
    settings.setValue("appearance/theme", 1);
    ashdesk::MainWindow window(settings, directory.path());
    window.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
    auto *surface = window.findChild<ashdesk::GlassSurface *>();
    ASSERT_NE(surface, nullptr);
    // The surface is opaque and covers the window, so window.repaint() would paint nothing.
    surface->repaint();
    ashdesk::GlassStats &stats = surface->stats();
    const int builds = stats.backdropBuilds;
    const int compositions = stats.compositions;
    ASSERT_GT(compositions, 0);
    // Median and p95 of `count` timed steps, in milliseconds.
    const auto timeSteps = [](int count, const std::function<void(int)> &step) {
        std::vector<qint64> frames;
        for (int i = 0; i < count; ++i) {
            QElapsedTimer timer;
            timer.start();
            step(i);
            frames.push_back(timer.nsecsElapsed());
        }
        return std::pair{percentileMilliseconds(frames, 50), percentileMilliseconds(frames)};
    };
    const auto idle = timeSteps(20, [&](int) { surface->repaint(); });
    EXPECT_EQ(stats.backdropBuilds, builds);
    EXPECT_EQ(stats.compositions, compositions);
    EXPECT_EQ(surface->blurred().size(), QSize(surface->sharp().width() / 4, surface->sharp().height() / 4));
    constexpr qsizetype kKiB = 1024;
    const auto panels = window.findChildren<ashdesk::GlassPanel *>();
    const qsizetype panelBytes =
        std::accumulate(panels.begin(), panels.end(), qsizetype(0),
                        [](qsizetype sum, const ashdesk::GlassPanel *panel) { return sum + panel->cacheBytes(); });
    std::printf("[ perf ] %dx%d@%.2f backdrop %.2f ms, %lld KiB; panel caches %lld KiB; full glass frame %.2f/%.2f ms "
                "(p50/p95)\n",
                window.width(), window.height(), surface->devicePixelRatioF(), double(stats.backdropNanoseconds) / 1e6,
                (surface->sharp().sizeInBytes() + surface->blurred().sizeInBytes()) / kKiB, panelBytes / kKiB,
                idle.first, idle.second);

    const auto resize = timeSteps(12, [&](int i) {
        window.resize(1120 - 8 * (i + 1), 740);
        QCoreApplication::processEvents();
        surface->repaint();
    });
    EXPECT_LE(stats.backdropBuilds, builds + 2) << "a drag must not rebuild the backdrop per step";
    ASSERT_TRUE(waitUntil([&] { return !surface->resizing(); }));
    QTest::qWait(30);
    const qreal dpr = surface->devicePixelRatioF();
    EXPECT_EQ(surface->sharp().size(), QSize(qCeil(surface->width() * dpr), qCeil(surface->height() * dpr)));
    window.resize(640, 480);
    QTest::qWait(30);
    QScrollBar *bar = nullptr;
    for (int i = 0; i < 5 && !bar; ++i) {
        control<QPushButton>(window, qPrintable(QString("nav%1").arg(i)))->click();
        QTest::qWait(10);
        auto *scroll = qobject_cast<QScrollArea *>(control<QStackedWidget>(window, "pages")->currentWidget());
        if (scroll && scroll->verticalScrollBar()->maximum() > 0) bar = scroll->verticalScrollBar();
    }
    ASSERT_NE(bar, nullptr) << "no page scrolls at 640x480";
    surface->repaint();
    const int beforeScroll = stats.compositions;
    const int steps = (bar->maximum() - bar->minimum()) / 4;
    const auto scroll = timeSteps(steps, [&](int i) {
        bar->setValue(bar->minimum() + 4 * (i + 1));
        surface->repaint();
    });
    EXPECT_GT(stats.compositions, beforeScroll);
    std::printf("[ perf ] drag-resize step %.2f/%.2f ms, scroll step %.2f/%.2f ms, panel composition p95 %.2f ms\n",
                resize.first, resize.second, scroll.first, scroll.second, compositionP95(stats));
    const auto glass = timeSteps(20, [&](int) { surface->repaint(); });
    control<QComboBox>(window, "material")->setCurrentIndex(0);
    const auto solid = timeSteps(20, [&](int) { surface->repaint(); });
    std::printf("[ perf ] 640x480 full frame p95: glass %.2f ms, solid %.2f ms\n", glass.second, solid.second);
    window.close();
}
TEST(DesktopGlass, SolidMaterialReleasesTheBackdropAndPersists) {
    QTemporaryDir directory;
    const QString path = directory.filePath("desktop.ini");
    {
        QSettings settings(path, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, directory.path());
        window.show();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
        auto *surface = window.findChild<ashdesk::GlassSurface *>();
        ASSERT_NE(surface, nullptr);
        surface->repaint();
        ASSERT_EQ(surface->material(), ashdesk::Material::Liquid);
        EXPECT_FALSE(surface->blurred().isNull());
        control<QComboBox>(window, "material")->setCurrentIndex(0);
        EXPECT_EQ(surface->material(), ashdesk::Material::Solid);
        EXPECT_TRUE(surface->sharp().isNull());
        EXPECT_TRUE(surface->blurred().isNull());
        const int compositions = surface->stats().compositions;
        surface->repaint();
        EXPECT_EQ(surface->stats().compositions, compositions);
        for (const auto *panel : window.findChildren<ashdesk::GlassPanel *>()) {
            EXPECT_EQ(panel->cacheBytes(), 0) << "solid material must release panel images and edge tables";
        }
        window.close();
    }
    QSettings settings(path, QSettings::IniFormat);
    ashdesk::MainWindow reopened(settings, directory.path());
    EXPECT_EQ(control<QComboBox>(reopened, "material")->currentIndex(), 0);
    EXPECT_EQ(reopened.findChild<ashdesk::GlassSurface *>()->material(), ashdesk::Material::Solid);
}

// 设置 → 外观 → 降低透明度：开着时照实色画，背景和面板的缓存都放掉；材质框和存着的档位不动（开着时也能改），
// 关掉就回到选的材质。重开以后还开着。高对比度时自动用实色那句说明同时是它的读屏说明
TEST(DesktopGlass, ReduceTransparencyUsesSolidWithoutOverwritingChosenMaterialAndPersists) {
    QTemporaryDir directory;
    const QString path = directory.filePath("desktop.ini");
    {
        QSettings settings(path, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, directory.path());
        window.show();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
        auto *surface = window.findChild<ashdesk::GlassSurface *>();
        ASSERT_NE(surface, nullptr);
        surface->repaint();
        ASSERT_EQ(surface->material(), ashdesk::Material::Liquid);
        EXPECT_FALSE(surface->blurred().isNull());
        auto *reduce = control<QCheckBox>(window, "reduceTransparency");
        auto *material = control<QComboBox>(window, "material");
        EXPECT_FALSE(reduce->isChecked());
        EXPECT_EQ(reduce->accessibleDescription(), QStringLiteral("系统开了高对比度时会自动改用实色"));
        reduce->setChecked(true);
        EXPECT_EQ(surface->material(), ashdesk::Material::Solid);
        EXPECT_TRUE(surface->sharp().isNull());
        EXPECT_TRUE(surface->blurred().isNull());
        surface->repaint();
        for (const auto *panel : window.findChildren<ashdesk::GlassPanel *>()) {
            EXPECT_EQ(panel->cacheBytes(), 0);
        }
        EXPECT_EQ(material->currentIndex(), 2);
        EXPECT_EQ(ashdesk::DesktopOptions::load(settings).material, 2);
        EXPECT_TRUE(ashdesk::DesktopOptions::load(settings).reduceTransparency);
        material->setCurrentIndex(1);
        EXPECT_EQ(surface->material(), ashdesk::Material::Solid);
        EXPECT_EQ(ashdesk::DesktopOptions::load(settings).material, 1);
        material->setCurrentIndex(2);
        window.close();
    }
    QSettings settings(path, QSettings::IniFormat);
    ashdesk::MainWindow reopened(settings, directory.path());
    // 先显示出来：窗口没显示、尺寸为 0 时不建背景，关掉以后的 blurred() 就查不出什么
    reopened.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&reopened));
    auto *surface = reopened.findChild<ashdesk::GlassSurface *>();
    ASSERT_NE(surface, nullptr);
    auto *reduce = control<QCheckBox>(reopened, "reduceTransparency");
    EXPECT_TRUE(reduce->isChecked());
    EXPECT_EQ(control<QComboBox>(reopened, "material")->currentIndex(), 2);
    EXPECT_EQ(surface->material(), ashdesk::Material::Solid);
    reduce->setChecked(false);
    surface->repaint();
    EXPECT_EQ(surface->material(), ashdesk::Material::Liquid);
    EXPECT_FALSE(surface->blurred().isNull());
    EXPECT_FALSE(ashdesk::DesktopOptions::load(settings).reduceTransparency);
    reopened.close();
}

// 设置 → 外观 → 减少动态效果：开着时开关不滑、直接到位；打开它的那一下，它自己和别的正滑到一半的开关也马上停住。
// Qt 自带的菜单、下拉框、提示的效果关掉，关掉这个开关时回到原来的样子。重开以后还开着
TEST(DesktopWidgets, ReduceMotionSnapsSwitchesImmediatelyDisablesUiEffectsAndPersists) {
    constexpr Qt::UIEffect kEffects[] = {Qt::UI_AnimateMenu, Qt::UI_FadeMenu, Qt::UI_AnimateCombo, Qt::UI_AnimateTooltip,
                                         Qt::UI_FadeTooltip};
    const auto effects = [&] {
        std::vector<bool> enabled;
        for (const Qt::UIEffect effect : kEffects) enabled.push_back(QApplication::isEffectEnabled(effect));
        return enabled;
    };
    const std::vector<bool> before = effects();
    const auto openAppearance = [](ashdesk::MainWindow &window) {
        window.show();
        control<QPushButton>(window, "nav2")->click();
        control<QPushButton>(window, "basicNav2")->click();
    };
    QTemporaryDir directory;
    const QString path = directory.filePath("desktop.ini");
    {
        QSettings settings(path, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, directory.path());
        openAppearance(window);
        auto *transparency = control<ashdesk::ToggleSwitch>(window, "reduceTransparency");
        auto *motion = control<ashdesk::ToggleSwitch>(window, "reduceMotion");
        ASSERT_TRUE(transparency->isVisible());
        ASSERT_TRUE(motion->isVisible());
        EXPECT_FALSE(motion->isChecked());
        // 平常拨一下要滑 140 ms：趁它还在滑，打开减少动态效果
        transparency->click();
        EXPECT_TRUE(transparency->animating());
        EXPECT_LT(transparency->knobPosition(), 1.0);
        motion->click();
        EXPECT_FALSE(motion->animating());
        EXPECT_DOUBLE_EQ(motion->knobPosition(), 1.0);
        EXPECT_FALSE(transparency->animating());
        EXPECT_DOUBLE_EQ(transparency->knobPosition(), 1.0);
        for (const Qt::UIEffect effect : kEffects) {
            EXPECT_FALSE(QApplication::isEffectEnabled(effect)) << int(effect);
        }
        transparency->click();
        EXPECT_FALSE(transparency->animating());
        EXPECT_DOUBLE_EQ(transparency->knobPosition(), 0.0);
        EXPECT_TRUE(ashdesk::DesktopOptions::load(settings).reduceMotion);
        window.close();
    }
    QSettings settings(path, QSettings::IniFormat);
    ashdesk::MainWindow reopened(settings, directory.path());
    openAppearance(reopened);
    auto *transparency = control<ashdesk::ToggleSwitch>(reopened, "reduceTransparency");
    auto *motion = control<ashdesk::ToggleSwitch>(reopened, "reduceMotion");
    EXPECT_TRUE(motion->isChecked());
    EXPECT_TRUE(ashdesk::reduceMotion());
    transparency->click();
    EXPECT_FALSE(transparency->animating());
    EXPECT_DOUBLE_EQ(transparency->knobPosition(), 1.0);
    motion->click();
    EXPECT_FALSE(ashdesk::reduceMotion());
    EXPECT_EQ(effects(), before);
    EXPECT_FALSE(ashdesk::DesktopOptions::load(settings).reduceMotion);
    transparency->click();
    EXPECT_TRUE(transparency->animating());
    reopened.close();
}

// 侧栏和设置子导航的按钮：设计稿的尺寸，读屏名就是按钮上的字。导航用到的图标都画得出东西，不认识的名字给空图标
TEST(DesktopWidgets, NavButtonsKeepTheDesignSizeAndReadOutTheirText) {
    ashdesk::NavButton rail(QStringLiteral("主页"), "home", ashdesk::NavButton::Shape::Rail);
    EXPECT_EQ(rail.minimumSize(), QSize(66, 58));
    EXPECT_EQ(rail.maximumSize(), QSize(66, 58));
    EXPECT_TRUE(rail.isCheckable());
    EXPECT_EQ(rail.focusPolicy(), Qt::TabFocus);
    QAccessibleInterface *readOut = QAccessible::queryAccessibleInterface(&rail);
    ASSERT_NE(readOut, nullptr);
    EXPECT_EQ(readOut->text(QAccessible::Name), QStringLiteral("主页"));
    ashdesk::NavButton section(QStringLiteral("端口转发"), "forward", ashdesk::NavButton::Shape::Section);
    EXPECT_EQ(section.minimumSize().height(), 38);
    EXPECT_EQ(section.maximumSize().height(), 38);
    EXPECT_GT(section.sizeHint().width(), 12 + 20 + 10 + 12);
    const auto drawn = [](const QIcon &icon) {
        const QImage image = icon.pixmap(QSize(24, 24), 1.0).toImage();
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                if (qAlpha(image.pixel(x, y)) > 0) {
                    return true;
                }
            }
        }
        return false;
    };
    for (const char *symbol : {"home", "devices", "settings", "advanced", "account", "gauge", "volume", "palette", "keyboard",
                               "info", "wifi", "transport", "forward", "shield", "lock", "history", "diagnose"}) {
        EXPECT_TRUE(drawn(ashdesk::lineIcon(symbol, Qt::black))) << symbol;
    }
    EXPECT_TRUE(ashdesk::lineIcon("no-such-icon", Qt::black).isNull());
}

// 侧栏照设计稿（glass.css 的 .rail）：净宽 80，上面四项、最下面账号，都是 66×58 的图标加文字，读屏名就是上面的字；
// 最下面是连接状态（UI-G7）。点哪项进哪页，同时只有一项选中
TEST(DesktopNavigation, RailMatchesLiquidGlassGeometryAndSwitchesFiveTopLevelPages) {
    QTemporaryDir directory;
    QSettings settings(directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, directory.path());
    window.show();
    auto *rail = control<QWidget>(window, "navigation");
    EXPECT_EQ(rail->contentsRect().width(), 80);
    EXPECT_EQ(rail->accessibleName(), QStringLiteral("主导航"));
    const QStringList names{QStringLiteral("主页"), QStringLiteral("设备列表"), QStringLiteral("基础设置"), QStringLiteral("高级设置"),
                            QStringLiteral("账号")};
    QList<QPushButton *> items;
    for (int i = 0; i < names.size(); ++i) {
        auto *item = control<QPushButton>(window, qPrintable(QString("nav%1").arg(i)));
        ASSERT_NE(item, nullptr);
        items << item;
        EXPECT_EQ(item->size(), QSize(66, 58)) << i;
        EXPECT_EQ(item->text(), names[i]);
        QAccessibleInterface *spoken = QAccessible::queryAccessibleInterface(item);
        ASSERT_NE(spoken, nullptr);
        EXPECT_EQ(spoken->text(QAccessible::Name), names[i]);
    }
    auto *status = control<QWidget>(window, "railStatus");
    EXPECT_TRUE(status->isVisible());
    EXPECT_EQ(status->width(), 80);
    EXPECT_LT(items[4]->geometry().bottom(), status->geometry().top());
    auto *pages = control<QStackedWidget>(window, "pages");
    EXPECT_EQ(pages->count(), 5);
    for (int i = 0; i < items.size(); ++i) {
        QTest::mouseClick(items[i], Qt::LeftButton);
        EXPECT_EQ(pages->currentIndex(), i);
        EXPECT_TRUE(items[i]->isChecked());
        EXPECT_EQ(std::count_if(items.begin(), items.end(), [](const QPushButton *item) { return item->isChecked(); }), 1) << i;
    }
    // 旧的会话页、被控端页和一页到底的设置标签都没了
    for (const char *removed : {"settingsTabs", "sessionAddress", "stopClient", "clientLog", "hostLog", "manageHost"}) {
        EXPECT_EQ(window.findChild<QWidget *>(removed), nullptr) << removed;
    }
    window.close();
}

// 设置拆成两页（Settings.dc.html、AdvancedSettings.dc.html）：左边子导航，右边一次一栏。原来的设置一个不少，各在各的栏里；
// 权限栏按设计稿分“被控时”“控制别人时”两组。主页的“被控设置”直接打开高级设置的权限栏。窄窗口里主页两张卡片、设置页的
// 子导航和内容改成上下排，五页、十二栏都不出水平滚动条
TEST(DesktopNavigation, SettingsSplitIntoBasicFiveAndAdvancedSevenSubsectionsAndPreserveOptions) {
    QTemporaryDir directory;
    QSettings settings(directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, directory.path());
    window.show();
    QTest::qWait(30);
    auto *pages = control<QStackedWidget>(window, "pages");
    const struct Section {
        QString name;
        QStringList controls;
    } basic[]{{QStringLiteral("画质"), {"fps", "bitrate", "screenSourceChip", "metered", "textTiles"}},
              {QStringLiteral("音频"), {"audio", "microphone"}},
              {QStringLiteral("外观"), {"theme", "material", "language", "reduceTransparency", "reduceMotion"}},
              {QStringLiteral("快捷键"), {"keyBtn-full", "keyBtn-toggle", "keysResetAll"}},
              {QStringLiteral("关于"), {}}},
      advanced[]{{QStringLiteral("网络"), {"rendezvous"}},
                 {QStringLiteral("传输"), {"port"}},
                 {QStringLiteral("端口转发"), {"addForwardRule", "socks5Edit", "allowEmptyLabel", "addAllowTarget"}},
                 {QStringLiteral("安全"),
                  {"confirm", "totp", "totpSetup", "tempPassword", "tempLength", "tempKeep", "fixedState", "setFixed", "clearFixed",
                   "authentication", "credStored", "credFile", "keyFile", "browseKey", "identityExport", "identityImport"}},
                 {QStringLiteral("权限"), {"hostControl", "defaultPermsPicker", "numberHost", "clipboard", "files", "allowCurtain",
                                         "lockAfterSession", "viewOnly"}},
                 {QStringLiteral("连接记录"), {}},
                 {QStringLiteral("诊断"), {"startNetdiag", "packDiagnostics", "netdiagResults"}}};
    const auto check = [&](const char *page, const QString &prefix, const QString &navigation, const auto &sections) {
        control<QPushButton>(window, page)->click();
        auto *subnav = control<QWidget>(window, qPrintable(QString("%1Subnav").arg(prefix)));
        auto *stack = control<QStackedWidget>(window, qPrintable(QString("%1Stack").arg(prefix)));
        ASSERT_NE(stack, nullptr);
        EXPECT_EQ(subnav->accessibleName(), navigation);
        ASSERT_EQ(stack->count(), int(std::size(sections)));
        QList<QPushButton *> items;
        for (int i = 0; i < stack->count(); ++i) {
            items << control<QPushButton>(window, qPrintable(QString("%1Nav%2").arg(prefix).arg(i)));
        }
        for (int i = 0; i < stack->count(); ++i) {
            QTest::mouseClick(items[i], Qt::LeftButton);
            EXPECT_EQ(stack->currentIndex(), i) << prefix.toStdString() << i;
            EXPECT_EQ(items[i]->text(), sections[i].name);
            EXPECT_EQ(std::count_if(items.begin(), items.end(), [](const QPushButton *item) { return item->isChecked(); }), 1);
            for (const QString &name : sections[i].controls) {
                auto *widget = control<QWidget>(window, qPrintable(name));
                ASSERT_NE(widget, nullptr);
                EXPECT_TRUE(stack->widget(i)->isAncestorOf(widget)) << name.toStdString();
            }
        }
    };
    check("nav2", QStringLiteral("basic"), QStringLiteral("基础设置分类"), basic);
    check("nav3", QStringLiteral("adv"), QStringLiteral("高级设置分类"), advanced);
    auto *about = control<QStackedWidget>(window, "basicStack")->widget(4)->findChild<QLabel *>();
    ASSERT_NE(about, nullptr);
    EXPECT_TRUE(about->text().startsWith(QStringLiteral("AshDesk "))) << about->text().toStdString();
    auto *history = control<QStackedWidget>(window, "advStack")->widget(5)->findChild<QLabel *>("emptyState");
    ASSERT_NE(history, nullptr);
    EXPECT_EQ(history->text(), QStringLiteral("还没有连接记录"));

    // 权限两组，各带组名；只看画面是控制别人时的事，不在被控那一组
    auto *controlled = control<QWidget>(window, "permHostGroup");
    auto *controlling = control<QWidget>(window, "permClientGroup");
    const auto title = [](QWidget *group) {
        auto *label = group->findChild<QLabel *>("groupTitle");
        return label ? label->text() : QString();
    };
    EXPECT_EQ(title(controlled), QStringLiteral("被控时（别人连我）"));
    EXPECT_EQ(title(controlling), QStringLiteral("控制别人时"));
    for (const char *name : {"hostControl", "defaultPermsPicker", "numberHost", "clipboard", "files", "allowCurtain", "lockAfterSession"}) {
        EXPECT_TRUE(controlled->isAncestorOf(control<QWidget>(window, name))) << name;
        EXPECT_FALSE(controlling->isAncestorOf(control<QWidget>(window, name))) << name;
    }
    EXPECT_TRUE(controlling->isAncestorOf(control<QWidget>(window, "viewOnly")));
    EXPECT_FALSE(controlled->isAncestorOf(control<QWidget>(window, "viewOnly")));

    // 主页“本设备”卡片上的“被控设置”：高级设置 → 权限。卡片里换临时密码的图标按钮读作设计稿的“更换密码”
    control<QPushButton>(window, "advNav0")->click();
    control<QPushButton>(window, "nav0")->click();
    EXPECT_TRUE(control<QWidget>(window, "thisDevice")->isAncestorOf(control<QWidget>(window, "newPassword")));
    EXPECT_EQ(control<QPushButton>(window, "newPassword")->accessibleName(), QStringLiteral("更换密码"));
    auto *hostSettings = control<QPushButton>(window, "hostSettings");
    EXPECT_EQ(hostSettings->text(), QStringLiteral("被控设置"));
    hostSettings->click();
    EXPECT_EQ(pages->currentIndex(), 3);
    EXPECT_EQ(control<QStackedWidget>(window, "advStack")->currentIndex(), 4);
    EXPECT_TRUE(control<QPushButton>(window, "nav3")->isChecked());
    EXPECT_TRUE(control<QPushButton>(window, "advNav4")->isChecked());

    // 宽窗口：主页两张卡片左右排，设置页子导航在内容左边；窄了改成上下排，不出水平滚动条
    const auto at = [&](const char *name) { return control<QWidget>(window, name)->mapTo(&window, QPoint()); };
    const auto scrollsSideways = [&] {
        auto *scroll = qobject_cast<QScrollArea *>(pages->currentWidget());
        return scroll == nullptr || scroll->horizontalScrollBar()->maximum() > 0;
    };
    control<QPushButton>(window, "nav0")->click();
    QTest::qWait(30);
    EXPECT_EQ(at("thisDevice").y(), at("remoteControl").y());
    EXPECT_LT(at("thisDevice").x(), at("remoteControl").x());
    control<QPushButton>(window, "nav2")->click();
    QTest::qWait(30);
    EXPECT_LT(at("basicSubnav").x(), at("basicStack").x());
    window.resize(640, 480);
    QTest::qWait(30);
    control<QPushButton>(window, "nav0")->click();
    QTest::qWait(30);
    EXPECT_EQ(at("thisDevice").x(), at("remoteControl").x());
    EXPECT_LT(at("thisDevice").y(), at("remoteControl").y());
    for (int page = 0; page < 5; ++page) {
        control<QPushButton>(window, qPrintable(QString("nav%1").arg(page)))->click();
        const QString prefix = page == 2 ? "basic" : page == 3 ? "adv" : QString();
        const int sections = page == 2 ? int(std::size(basic)) : page == 3 ? int(std::size(advanced)) : 1;
        for (int i = 0; i < sections; ++i) {
            if (!prefix.isEmpty()) control<QPushButton>(window, qPrintable(QString("%1Nav%2").arg(prefix).arg(i)))->click();
            QTest::qWait(10);
            EXPECT_FALSE(scrollsSideways()) << "page " << page << " section " << i;
        }
    }
    EXPECT_LT(at("advSubnav").y(), at("advStack").y());
    window.close();
}

// 侧栏最下面的连接状态（RailStatus.dc.html、CopyTable.dc.html 的 DS-01）：每一种的圆点、下面的字、读屏读的整句说明。
// 绿、红两种圆点外面有一圈 .22 的淡光晕；重连中的圆点不动时没有那一圈；“已关闭”是空心的
TEST(DesktopRailStatus, EachStateHasItsDotWordAndSentence) {
    using State = ashdesk::RailStatus::State;
    const QColor ok(0x1F, 0xB2, 0x6B), warn(0xD9, 0x8A, 0x00), danger(0xD9, 0x30, 0x36), muted(0x58, 0x62, 0x72);
    constexpr int kHaloAlpha = 56;
    const struct Case {
        State state;
        QString text, sentence;
        QColor dot;  // 空心的没有
        int halo;
    } cases[]{
        {State::Ready, QStringLiteral("就绪"), QStringLiteral("已连上信令服务器，别人可以用设备代码连你"), ok, kHaloAlpha},
        {State::ReadyLan, QStringLiteral("就绪"), QStringLiteral("主机运行中，只能按地址连接"), ok, kHaloAlpha},
        {State::Offline, QStringLiteral("未连上"), QStringLiteral("没连上信令服务器，别人暂时用不了本机的设备代码"), danger, kHaloAlpha},
        {State::Reconnecting, QStringLiteral("重连中"), QStringLiteral("正在重新连接信令服务器…"), warn, 0},
        {State::Off, QStringLiteral("已关闭"), QStringLiteral("已关闭远程控制，别人连不进来"), QColor(), 0},
        {State::Stopped, QStringLiteral("已停止"), QStringLiteral("主机没在运行，别人连不进来"), danger, kHaloAlpha},
        {State::ServiceOn, QStringLiteral("服务运行"), QStringLiteral("主机由系统服务运行，锁屏和重启后也能连"), ok, kHaloAlpha},
    };
    ashdesk::RailStatus status;
    status.setMutedColor(muted);
    EXPECT_EQ(status.text(), QStringLiteral("已停止"));
    EXPECT_EQ(status.focusPolicy(), Qt::NoFocus);
    for (const Case &expected : cases) {
        status.setState(expected.state);
        EXPECT_EQ(status.text(), expected.text) << expected.text.toStdString();
        EXPECT_EQ(status.accessibleName(), expected.sentence) << expected.text.toStdString();
        EXPECT_FALSE(status.animating());
        status.resize(status.sizeHint());
        EXPECT_EQ(status.width(), 80);
        QImage image(status.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        status.render(&image, QPoint(), QRegion(), QWidget::DrawChildren);
        // 圆点 10×10，圆心在 (40, 12)；(40, 5) 在圆点外、光晕里；(40, 8) 在空心圈的那 2 px 上
        const QColor center = image.pixelColor(40, 12);
        if (expected.dot.isValid()) {
            EXPECT_EQ(center, expected.dot) << expected.text.toStdString();
        } else {
            EXPECT_EQ(center.alpha(), 0) << expected.text.toStdString();
            EXPECT_GT(image.pixelColor(40, 8).alpha(), 200) << expected.text.toStdString();
        }
        EXPECT_NEAR(image.pixelColor(40, 5).alpha(), expected.halo, 2) << expected.text.toStdString();
    }
}

// 侧栏连接状态跟着本机自己起的主机走：没在跑是“已停止”；带设备代码起来以后信令服务器答应了（online=1）才是“就绪”，
// 那之前、换了号码以后都是一闪一闪的“重连中”，答“没连上”（online=0）是“未连上”。停了再起，上一回答应过的不算数。
// 没开“允许用设备代码连接”时起的主机也是“就绪”，但说明不说连上了信令，只说能按地址连
TEST(DesktopRailStatus, LocalHostAndItsSignalingDriveTheState) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    auto *number = control<QLabel>(window, "localCode");
    auto *status = control<ashdesk::RailStatus>(window, "railStatus");
    const auto shows = [&](const QString &text, const QString &sentence) {
        EXPECT_EQ(status->text(), text) << status->text().toStdString();
        EXPECT_EQ(status->accessibleName(), sentence) << status->accessibleName().toStdString();
    };
    const QString registering = QStringLiteral("正在重新连接信令服务器…");
    const QString registered = QStringLiteral("已连上信令服务器，别人可以用设备代码连你");
    shows(QStringLiteral("已停止"), QStringLiteral("主机没在运行，别人连不进来"));
    EXPECT_FALSE(status->animating());

    window.goOnline();
    ASSERT_TRUE(waitUntil([&] { return number->text() == "123 456 789"; }));
    shows(QStringLiteral("重连中"), registering);
    EXPECT_TRUE(status->animating());
    host->consume("@ui number id=123456789 online=1\n");
    shows(QStringLiteral("就绪"), registered);
    EXPECT_FALSE(status->animating());
    host->consume("@ui number id=123456789 online=0\n");
    shows(QStringLiteral("未连上"), QStringLiteral("没连上信令服务器，别人暂时用不了本机的设备代码"));
    EXPECT_FALSE(status->animating());
    // 号码被别人占了，主机换一个再去登记
    host->consume("@ui number id=987654321\n");
    shows(QStringLiteral("重连中"), registering);
    host->consume("@ui number id=987654321 online=1\n");
    shows(QStringLiteral("就绪"), registered);

    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    shows(QStringLiteral("已停止"), QStringLiteral("主机没在运行，别人连不进来"));
    window.goOnline();
    ASSERT_TRUE(waitUntil([&] { return number->text() == "123 456 789"; }));
    shows(QStringLiteral("重连中"), registering);

    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    control<QCheckBox>(window, "numberHost")->setChecked(false);
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    shows(QStringLiteral("就绪"), QStringLiteral("主机运行中，只能按地址连接"));
    EXPECT_FALSE(status->animating());
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

// 主机归系统服务管时（QLocalServer 扮服务）：服务报代理没在跑（agent=0）是“已停止”；新代理起来、信令服务器答应之前
// 一直是“重连中”，不先亮绿点；答应了是“服务运行”，答“没连上”是“未连上”。服务的主机没开设备代码（报了阶段、不报号码）
// 时就是“服务运行”。服务那头断了是“已停止”
TEST(DesktopRailStatus, ServiceHostTurnsGreenOnlyAfterTheSignalingServerAnswers) {
#ifndef Q_OS_WIN
    GTEST_SKIP() << "The system service exists only on Windows";
#endif
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    const QString service = QStringLiteral("AshDeskSvcRail%1").arg(QCoreApplication::applicationPid());
    settings.setValue("serviceName", service);
    QLocalServer server;
    ASSERT_TRUE(server.listen(service + ".ui"));
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    ASSERT_TRUE(waitUntil([&] { return server.hasPendingConnections(); }));
    QLocalSocket *pipe = server.nextPendingConnection();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    auto *status = control<ashdesk::RailStatus>(window, "railStatus");
    ASSERT_TRUE(waitUntil([&] { return host->attached(); }));
    const auto becomes = [&](const QByteArray &line, const QString &text) {
        pipe->write(line);
        return waitUntil([&] { return status->text() == text; });
    };

    EXPECT_TRUE(becomes("@ui service agent=0\n", QStringLiteral("已停止")));
    EXPECT_EQ(status->accessibleName(), QStringLiteral("主机没在运行，别人连不进来"));
    EXPECT_TRUE(becomes("@ui service agent=4242\n", QStringLiteral("重连中")));
    pipe->write("@ui number id=123456789\n");
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "localCode")->text() == "123 456 789"; }));
    EXPECT_EQ(status->text(), QStringLiteral("重连中"));
    EXPECT_TRUE(becomes("@ui number id=123456789 online=1\n", QStringLiteral("服务运行")));
    EXPECT_EQ(status->accessibleName(), QStringLiteral("主机由系统服务运行，锁屏和重启后也能连"));
    EXPECT_TRUE(becomes("@ui number id=123456789 online=0\n", QStringLiteral("未连上")));
    // 服务换了代理：上一个代理登记的不算数
    EXPECT_TRUE(becomes("@ui service agent=4243\n", QStringLiteral("重连中")));
    EXPECT_TRUE(becomes("@ui phase=listening\n", QStringLiteral("服务运行")));

    server.close();
    pipe->disconnectFromServer();
    ASSERT_TRUE(waitUntil([&] { return !host->attached(); }));
    EXPECT_EQ(status->text(), QStringLiteral("已停止"));
    window.close();
}

// 重连中的圆点往外扩：开了“减少动态效果”、窗口最小化或收起来时不动，回来接着动。鼠标停满 0.5 s 才在右边出整句说明，
// 不到 0.5 s 就移开的不出；移开就收
TEST(DesktopRailStatus, PulseRestsWhileUnseenOrReducedAndTheSentenceWaitsHalfASecond) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    auto *status = control<ashdesk::RailStatus>(window, "railStatus");
    window.goOnline();
    ASSERT_TRUE(waitUntil([&] { return status->text() == QStringLiteral("重连中"); }));
    EXPECT_TRUE(status->animating());
    auto *motion = control<ashdesk::ToggleSwitch>(window, "reduceMotion");
    motion->click();
    EXPECT_FALSE(status->animating());
    motion->click();
    EXPECT_TRUE(status->animating());
    window.showMinimized();
    EXPECT_FALSE(status->animating());
    QTest::qWait(50);
    EXPECT_FALSE(status->animating());
    window.showNormal();
    EXPECT_TRUE(waitUntil([&] { return status->animating(); }));
    window.hide();
    EXPECT_FALSE(status->animating());
    window.show();
    EXPECT_TRUE(status->animating());

    const QPointF inside(40, 12);
    QEnterEvent enter(inside, inside, status->mapToGlobal(inside));
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(status, &enter);
    QTest::qWait(200);
    QCoreApplication::sendEvent(status, &leave);
    QTest::qWait(600);
    EXPECT_FALSE(QToolTip::isVisible());
    QCoreApplication::sendEvent(status, &enter);
    QTest::qWait(300);
    EXPECT_FALSE(QToolTip::isVisible());
    ASSERT_TRUE(waitUntil([] { return QToolTip::isVisible(); }));
    EXPECT_EQ(QToolTip::text(), QStringLiteral("正在重新连接信令服务器…"));
    QCoreApplication::sendEvent(status, &leave);
    EXPECT_TRUE(waitUntil([] { return !QToolTip::isVisible(); }));

    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    EXPECT_FALSE(status->animating());
    window.close();
}

// 英文照设计稿文案表。侧栏 80 宽，字那一栏按 72 折行；一个词比 72 还宽（Linux 上 DejaVu Sans 的“Reconnecting”）就伸到两边，
// 整个画出来，也不碰侧栏的边。最小的 640×480 窗口里，字最多、折成两行的“Remote control off”也不出侧栏
TEST(DesktopRailStatus, EnglishWordsFitTheRailEvenInTheSmallestWindow) {
    const struct English {
        English() { ashdesk::useLanguage(2); }
        ~English() { ashdesk::useLanguage(1); }
    } english;
    using State = ashdesk::RailStatus::State;
    const struct Case {
        State state;
        const char *text, *sentence;
    } cases[]{
        {State::Ready, "Ready", "Connected to the signaling server. Others can reach you by device code."},
        {State::ReadyLan, "Ready", "The host is running. Connect by address only."},
        {State::Offline, "Offline", "Not connected to the signaling server. Others can't use this device code for now."},
        {State::Reconnecting, "Reconnecting", "Reconnecting to the signaling server…"},
        {State::Off, "Remote control off", "Remote control is off. No one can connect."},
        {State::Stopped, "Stopped", "The host isn't running. No one can connect."},
        {State::ServiceOn, "Service on", "The host runs as a system service and stays reachable when locked or after a restart."},
    };
    QTemporaryDir directory;
    QSettings settings(directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, directory.path());
    window.show();
    window.resize(640, 480);
    QTest::qWait(30);
    auto *rail = control<QWidget>(window, "navigation");
    auto *account = control<QPushButton>(window, "nav4");
    auto *status = control<ashdesk::RailStatus>(window, "railStatus");
    for (const Case &expected : cases) {
        status->setState(expected.state);
        rail->layout()->activate();
        EXPECT_EQ(status->text(), QString::fromUtf8(expected.text));
        EXPECT_EQ(status->accessibleName(), QString::fromUtf8(expected.sentence));
        expectNoChinese(screenTexts(window));
        EXPECT_EQ(status->width(), 80);
        EXPECT_LT(account->geometry().bottom(), status->geometry().top()) << expected.text;
        EXPECT_LE(status->geometry().bottom(), rail->contentsRect().bottom()) << expected.text;
        QImage image(status->size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        status->render(&image, QPoint(), QRegion(), QWidget::DrawChildren);
        // 字从 y = 23 起（圆点上留 7、圆点 10、再隔 6）。有字的列从 left 到 right，要有最宽那行字那么宽：在 72 那栏的边上被裁掉的不够宽
        int left = image.width(), right = -1;
        for (int y = 23; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                if (qAlpha(image.pixel(x, y)) == 0) continue;
                left = std::min(left, x);
                right = std::max(right, x);
            }
        }
        QFont font = status->font();
        font.setPixelSize(11);
        const int widest = QFontMetrics(font).boundingRect(QRect(0, 0, 72, 1000), Qt::TextWordWrap, status->text()).width();
        EXPECT_GE(right - left + 1, widest - 3) << expected.text << " is cut";
        EXPECT_GT(left, 0) << expected.text << " reaches the left edge of the rail";
        EXPECT_LT(right, image.width() - 1) << expected.text << " reaches the right edge of the rail";
    }
    window.close();
}

TEST(DesktopWidgets, FocusRingAppearsOnlyAfterKeyboardNavigation) {
    QTemporaryDir directory;
    QSettings settings(directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, directory.path());
    window.show();
    window.activateWindow();
    if (!QTest::qWaitForWindowActive(&window)) GTEST_SKIP() << "Window manager refused activation";
    const auto ringed = [&] {
        const auto buttons = window.findChildren<QPushButton *>();
        return std::count_if(buttons.begin(), buttons.end(),
                             [](const QPushButton *button) { return button->property("focusVisible").toBool(); });
    };
    ASSERT_NE(QApplication::focusWidget(), nullptr);
    EXPECT_EQ(ringed(), 0);
    QPushButton *focused = nullptr;
    for (int i = 0; i < 10 && !focused; ++i) {
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
        focused = qobject_cast<QPushButton *>(QApplication::focusWidget());
    }
    ASSERT_NE(focused, nullptr);
    EXPECT_TRUE(focused->property("focusVisible").toBool());
    EXPECT_EQ(ringed(), 1);
    window.close();
}

// 远程控制卡片的地址栏（MainConnectInput.dc.html）：打字时不报错，离开地址栏（鼠标点到卡片空白处也算）、点「连接」或回车才校验；
// 报了错以后每改一个字都重判，错着时「连接」点不了。空着不报错、「连接」点不了，回车也不起核心
TEST(DesktopConnectCard, ValidationWaitsForBlurOrSubmitThenClearsLiveOnEdit) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    window.activateWindow();
    if (!QTest::qWaitForWindowActive(&window)) {
        GTEST_SKIP() << "Window manager refused activation";
    }
    auto *address = control<QLineEdit>(window, "address");
    auto *connect = control<QPushButton>(window, "connect");
    auto *error = control<QLabel>(window, "addressError");
    auto *card = control<QWidget>(window, "remoteControl");
    const QString code = QStringLiteral("设备代码是 9 位数字");
    const QString port = QStringLiteral("端口要在 1～65535 之间");
    const QString format = QStringLiteral("地址写成 主机 或 主机:端口；IPv6 要带端口时加方括号，如 [2001:db8::1]:44100");
    EXPECT_EQ(address->accessibleName(), QStringLiteral("对方设备代码或 IP 地址"));
    EXPECT_EQ(address->placeholderText(), address->accessibleName());

    // 空着：「连接」点不了，回车、离开都不报错
    EXPECT_FALSE(connect->isEnabled());
    address->setFocus();
    QTest::keyClick(address, Qt::Key_Return);
    QTest::mouseClick(card, Qt::LeftButton);
    EXPECT_FALSE(address->hasFocus());
    EXPECT_FALSE(error->isVisible());
    EXPECT_FALSE(address->property("invalid").toBool());

    // 打字时不报；鼠标点卡片空白处，地址栏失焦，这才报，读屏也读得到。「连接」跟着点不了
    address->setFocus();
    QTest::keyClicks(address, "12345678");
    EXPECT_FALSE(error->isVisible());
    EXPECT_TRUE(connect->isEnabled());
    QTest::mouseClick(card, Qt::LeftButton);
    EXPECT_FALSE(address->hasFocus());
    EXPECT_TRUE(error->isVisible());
    EXPECT_EQ(error->text(), code);
    EXPECT_EQ(address->accessibleDescription(), code);
    EXPECT_TRUE(address->property("invalid").toBool());
    EXPECT_FALSE(connect->isEnabled());

    // 报了错以后不等失焦：补上一位就对了，错当场消掉
    address->setFocus();
    address->end(false);
    QTest::keyClick(address, Qt::Key_9);
    EXPECT_EQ(address->text(), "123456789");
    EXPECT_TRUE(address->hasFocus());
    EXPECT_FALSE(error->isVisible());
    EXPECT_FALSE(address->property("invalid").toBool());
    EXPECT_TRUE(address->accessibleDescription().isEmpty());
    EXPECT_TRUE(connect->isEnabled());

    // 点侧栏也算离开：侧栏的按钮不接受鼠标焦点，又在页面的滚动区外面，点它焦点本来不动
    QTest::keyClick(address, Qt::Key_Backspace);
    EXPECT_FALSE(error->isVisible());
    QTest::mouseClick(control<QPushButton>(window, "nav0"), Qt::LeftButton);
    EXPECT_FALSE(address->hasFocus());
    EXPECT_TRUE(error->isVisible());
    EXPECT_EQ(error->text(), code);
    EXPECT_EQ(control<QStackedWidget>(window, "pages")->currentIndex(), 0);

    // 点「连接」、按回车、用鼠标按「连接」都当场校验，不起核心；点「连接」报的错把焦点放回地址栏
    address->setText("123456789");
    EXPECT_FALSE(error->isVisible());
    address->setText("023456789");
    EXPECT_FALSE(error->isVisible());
    connect->click();
    EXPECT_EQ(error->text(), code);
    EXPECT_TRUE(error->isVisible());
    EXPECT_TRUE(address->hasFocus());
    address->setText("192.168.1.10:7000");
    EXPECT_FALSE(error->isVisible());
    address->setText("192.168.1.10:70000");
    EXPECT_FALSE(error->isVisible());
    QTest::keyClick(address, Qt::Key_Return);
    EXPECT_TRUE(error->isVisible());
    EXPECT_EQ(error->text(), port);
    address->setText("192.168.1.10:7000");
    address->setText("https://host");
    ASSERT_TRUE(connect->isEnabled());
    QTest::mouseClick(connect, Qt::LeftButton);
    EXPECT_TRUE(error->isVisible());
    EXPECT_EQ(error->text(), format);
    EXPECT_FALSE(control<ashdesk::CoreProcess>(window, "clientCore")->busy());

    // 三种错各几例，和能连的几种写法（裸 IPv6、主机名、对方复制来的“设备代码 + 密码”整句）：离开地址栏时判
    const struct {
        QString text;
        QString problem;
    } samples[]{{"023456789", code},
                {"192.168.1.10:70000", port},
                {"[2001:db8::1]:0", port},
                {"2001:db8::1:44100", format},
                {"https://host", format},
                {"2001:db8::1", {}},
                {"nas.local", {}},
                {"192.0.2.9:44100", {}},
                {QStringLiteral("设备代码 987 654 321，密码 2468 1357"), {}}};
    for (const auto &[text, problem] : samples) {
        address->setFocus();
        address->setText(text);
        QTest::mouseClick(card, Qt::LeftButton);
        EXPECT_EQ(error->isVisible(), !problem.isEmpty()) << text.toStdString();
        EXPECT_EQ(error->text(), problem) << text.toStdString();
        EXPECT_EQ(address->property("invalid").toBool(), !problem.isEmpty()) << text.toStdString();
        EXPECT_EQ(connect->isEnabled(), problem.isEmpty()) << text.toStdString();
    }
    EXPECT_TRUE(cores.connections().isEmpty()) << cores.connections().join('\n').toStdString();
    window.close();
}

// 地址栏里的历史（MainConnectInput.dc.html）：点空地址栏、点时钟或按 Alt+↓ 打开，列最近连过的 5 台，起了别名的另写地址；
// 点一台只填进地址栏、不连。打字、按 Esc、点别处、换页都收起。窗口最小（640×480，两张卡片上下排）时也整个在窗口里。
// 没连过的：时钟点不了，点空地址栏、按 Alt+↓ 都不打开
TEST(DesktopConnectCard, HistoryDropdownShowsLatestFiveFillsInputAndFitsMinimumWindow) {
    const FakeCores cores;
    {
        QSettings fresh(cores.directory.filePath("fresh.ini"), QSettings::IniFormat);
        ashdesk::MainWindow window(fresh, cores.directory.path(), cores.directory.filePath("data"));
        window.show();
        window.activateWindow();
        if (!QTest::qWaitForWindowActive(&window)) {
            GTEST_SKIP() << "Window manager refused activation";
        }
        auto *address = control<QLineEdit>(window, "address");
        EXPECT_FALSE(control<QPushButton>(window, "addressHistory")->isEnabled());
        QTest::mouseClick(address, Qt::LeftButton);
        EXPECT_TRUE(address->hasFocus());
        QTest::keyClick(address, Qt::Key_Down, Qt::AltModifier);
        EXPECT_TRUE(control<QWidget>(window, "historyPopup")->isHidden());
        window.close();
    }
    const QString iniPath = cores.directory.filePath("desktop.ini");
    {
        QSettings legacy(iniPath, QSettings::IniFormat);
        legacy.setValue("meta/version", 2);
        ashdesk::saveRecent(legacy, {{"192.0.2.1:44100", {}, {}},
                                       {"482 113 905", QStringLiteral("设计部"), {}},
                                       {"nas.local", {}, {}},
                                       {"192.0.2.4:44100", "Laptop", {}},
                                       {"[2001:db8::5]:44100", {}, {}},
                                       {"192.0.2.6:44100", {}, {}},
                                       {"192.0.2.7:44100", {}, {}}});
    }
    ASSERT_TRUE(ashdesk::prepareSettings(iniPath).isEmpty());
    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    window.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&window));
    auto *address = control<QLineEdit>(window, "address");
    auto *clock = control<QPushButton>(window, "addressHistory");
    auto *popup = control<QWidget>(window, "historyPopup");
    auto *card = control<QWidget>(window, "remoteControl");
    auto *error = control<QLabel>(window, "addressError");
    const auto rows = [&] {
        QList<QPushButton *> shown;
        for (QPushButton *row : popup->findChildren<QPushButton *>("historyItem")) {
            if (row->isVisibleTo(popup)) {
                shown << row;
            }
        }
        return shown;
    };
    const auto names = [&] {
        QStringList result;
        for (const QPushButton *row : rows()) {
            result << row->accessibleName();
        }
        return result;
    };
    EXPECT_TRUE(clock->isEnabled());
    EXPECT_EQ(clock->accessibleName(), QStringLiteral("最近连过的设备"));
    EXPECT_EQ(clock->toolTip(), clock->accessibleName());

    // 点进空地址栏：打开，焦点留在地址栏。最新的 5 台，没起别名的只写一遍地址
    QTest::mouseClick(address, Qt::LeftButton);
    EXPECT_TRUE(popup->isVisible());
    EXPECT_TRUE(clock->isChecked());
    EXPECT_TRUE(address->hasFocus());
    EXPECT_EQ(names(), (QStringList{"192.0.2.1:44100", QStringLiteral("设计部 · 482 113 905"), "nas.local:44100",
                                    "Laptop · 192.0.2.4:44100", "[2001:db8::5]:44100"}));
    for (const QPushButton *row : rows()) {
        const bool named = row->accessibleName().contains(QStringLiteral(" · "));
        EXPECT_EQ(row->findChild<QLabel *>("historyDetail") != nullptr, named) << row->accessibleName().toStdString();
        EXPECT_EQ(row->focusPolicy(), Qt::NoFocus);
    }
    // Esc 收起，焦点还在地址栏
    QTest::keyClick(address, Qt::Key_Escape);
    EXPECT_FALSE(popup->isVisible());
    EXPECT_FALSE(clock->isChecked());
    EXPECT_TRUE(address->hasFocus());
    // Alt+↓ 打开；打一个字收起，删掉了也不自己再打开
    QTest::keyClick(address, Qt::Key_Down, Qt::AltModifier);
    EXPECT_TRUE(popup->isVisible());
    QTest::keyClick(address, Qt::Key_1);
    EXPECT_FALSE(popup->isVisible());
    QTest::keyClick(address, Qt::Key_Backspace);
    EXPECT_TRUE(address->text().isEmpty());
    EXPECT_FALSE(popup->isVisible());
    // 时钟点一下打开、再点收起；打开着点卡片别处：收起，地址栏也失焦（空着不报错）
    QTest::mouseClick(clock, Qt::LeftButton);
    EXPECT_TRUE(popup->isVisible());
    QTest::mouseClick(clock, Qt::LeftButton);
    EXPECT_FALSE(popup->isVisible());
    QTest::mouseClick(clock, Qt::LeftButton);
    ASSERT_TRUE(popup->isVisible());
    QTest::mouseClick(card, Qt::LeftButton);
    EXPECT_FALSE(popup->isVisible());
    EXPECT_FALSE(address->hasFocus());
    EXPECT_FALSE(error->isVisible());
    // 换页收起
    QTest::mouseClick(clock, Qt::LeftButton);
    ASSERT_TRUE(popup->isVisible());
    control<QPushButton>(window, "nav1")->click();
    EXPECT_FALSE(popup->isVisible());
    control<QPushButton>(window, "nav0")->click();

    // 点第 2 台：只把它的设备代码填进地址栏（不连），收起，焦点在地址栏；之前报着的错跟着消掉
    address->setFocus();
    address->setText("12345678");
    QTest::mouseClick(card, Qt::LeftButton);
    ASSERT_TRUE(error->isVisible());
    QTest::mouseClick(clock, Qt::LeftButton);
    ASSERT_EQ(rows().size(), 5);
    QTest::mouseClick(rows()[1], Qt::LeftButton);
    EXPECT_EQ(address->text(), "482 113 905");
    EXPECT_FALSE(popup->isVisible());
    EXPECT_TRUE(address->hasFocus());
    EXPECT_FALSE(error->isVisible());
    EXPECT_FALSE(control<ashdesk::CoreProcess>(window, "clientCore")->busy());
    EXPECT_TRUE(cores.connections().isEmpty()) << cores.connections().join('\n').toStdString();

    // 最小窗口：地址栏滚进来以后打开，浮层整个在窗口里、不盖住地址栏，至少列一台，列出的行不被切掉
    window.resize(640, 480);
    QTest::qWait(30);
    auto *scroll = qobject_cast<QScrollArea *>(control<QStackedWidget>(window, "pages")->currentWidget());
    ASSERT_NE(scroll, nullptr);
    scroll->ensureWidgetVisible(address);
    QTest::qWait(10);
    QTest::mouseClick(clock, Qt::LeftButton);
    ASSERT_TRUE(popup->isVisible());
    auto *surface = window.findChild<ashdesk::GlassSurface *>();
    ASSERT_NE(surface, nullptr);
    const QRect field(address->mapTo(surface, QPoint(0, 0)), address->size());
    EXPECT_TRUE(surface->rect().contains(popup->geometry()))
        << popup->geometry().y() << "+" << popup->height() << " in " << surface->height();
    EXPECT_FALSE(popup->geometry().intersects(field));
    EXPECT_FALSE(rows().isEmpty());
    for (const QPushButton *row : rows()) {
        EXPECT_TRUE(popup->rect().contains(row->geometry())) << row->accessibleName().toStdString();
    }
    window.close();
}

// 「仅查看」只管这一次连接：默认照「高级设置 → 权限 → 默认仅查看」，主页上拨动不写进设置。按点「连接」（或在“最近”里打开）那一刻的
// 开关连，问到密码再连也照它。连着的时候开关不动；回到主页时照设置摆
TEST(DesktopConnectCard, ViewOnlyToggleAppliesToCurrentSessionIncludingPasswordRetryWithoutSavingToSettings) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *status = control<QLabel>(window, "clientStatus");
    auto *viewOnly = control<QCheckBox>(window, "connectViewOnly");
    auto *byDefault = control<QCheckBox>(window, "viewOnly");
    auto *address = control<QLineEdit>(window, "address");
    int prompts = 0;
    QTimer poller;
    QObject::connect(&poller, &QTimer::timeout, &window, [&] {
        auto *dialog = window.findChild<QWidget *>("passwordDialog");
        if (dialog == nullptr || !dialog->isVisible()) {
            return;
        }
        ++prompts;
        control<QLineEdit>(*dialog, "passwordEdit")->setText("11112222");
        control<QPushButton>(*dialog, "submitPassword")->click();
    });
    constexpr int kPromptPollMs = 20;
    poller.start(kPromptPollMs);
    const QString byNumber = "--connect 987654321@" + ashdesk::signalServer({});
    // 按设备代码连：对方不认得这台设备，先不带密码试连、问到密码再连。返回这一次起的核心的参数，各拆成一个个参数
    const auto connectOnce = [&](const std::function<void()> &start) {
        const qsizetype before = cores.connections().size();
        start();
        EXPECT_TRUE(waitUntil([&] { return status->text() == QStringLiteral("已连接 · 中转"); })) << status->text().toStdString();
        QList<QStringList> launched;
        for (const QString &call : cores.connections().mid(before)) {
            launched << call.split(' ');
        }
        return launched;
    };
    const auto hangUp = [&] {
        client->stop();
        EXPECT_TRUE(waitUntil([&] { return !client->busy(); }));
    };
    const auto fromHome = [&] {
        address->setText("987 654 321");
        control<QPushButton>(window, "connect")->click();
    };

    // 设置里「默认仅查看」关着，主页的开关也关着；拨开只管这一次，设置里不变
    EXPECT_FALSE(byDefault->isChecked());
    EXPECT_EQ(byDefault->text(), QStringLiteral("默认仅查看"));
    EXPECT_FALSE(viewOnly->isChecked());
    EXPECT_EQ(viewOnly->accessibleName(), QStringLiteral("仅查看"));
    viewOnly->click();
    ASSERT_TRUE(viewOnly->isChecked());
    EXPECT_FALSE(byDefault->isChecked());
    EXPECT_FALSE(ashdesk::DesktopOptions::load(settings).viewOnly);
    // 试连、问到密码再连，两次都只看
    const QList<QStringList> watched = connectOnce(fromHome);
    EXPECT_EQ(prompts, 1);
    ASSERT_EQ(watched.size(), 2);
    EXPECT_TRUE(watched[0].join(' ').startsWith(byNumber + " --ui-control")) << watched[0].join(' ').toStdString();
    EXPECT_TRUE(watched[1].join(' ').startsWith(byNumber + " --password - --ui-control")) << watched[1].join(' ').toStdString();
    for (const QStringList &call : watched) {
        EXPECT_TRUE(call.contains("--no-input")) << call.join(' ').toStdString();
    }
    EXPECT_FALSE(ashdesk::DesktopOptions::load(settings).viewOnly);
    // 连着的时候去设置再回来，开关不动；断开以后再回主页，照设置摆回关着
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "nav0")->click();
    EXPECT_TRUE(viewOnly->isChecked());
    hangUp();
    EXPECT_TRUE(viewOnly->isChecked());
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "nav0")->click();
    EXPECT_FALSE(viewOnly->isChecked());
    // 关着连：两次都能控制
    const QList<QStringList> controlled = connectOnce(fromHome);
    ASSERT_EQ(controlled.size(), 2);
    for (const QStringList &call : controlled) {
        EXPECT_FALSE(call.contains("--no-input")) << call.join(' ').toStdString();
    }
    hangUp();

    // 设置里打开「默认仅查看」：存进设置，回主页开关开着。主页上拨掉、从“最近”里打开：只这一次能控制，设置里还开着
    control<QPushButton>(window, "nav3")->click();
    byDefault->setChecked(true);
    EXPECT_TRUE(ashdesk::DesktopOptions::load(settings).viewOnly);
    control<QPushButton>(window, "nav0")->click();
    EXPECT_TRUE(viewOnly->isChecked());
    viewOnly->click();
    auto *home = control<ashdesk::DeviceCollectionView>(window, "homeDevices");
    auto *connectHomeBtn = home->connectButton(QStringLiteral("987654321"));
    ASSERT_NE(connectHomeBtn, nullptr);
    const QList<QStringList> once = connectOnce([&] {
        connectHomeBtn->click();
    });
    EXPECT_EQ(prompts, 3);
    ASSERT_EQ(once.size(), 2);
    for (const QStringList &call : once) {
        EXPECT_FALSE(call.contains("--no-input")) << call.join(' ').toStdString();
    }
    EXPECT_TRUE(byDefault->isChecked());
    EXPECT_TRUE(ashdesk::DesktopOptions::load(settings).viewOnly);
    hangUp();
    window.close();
}

// 正连着的时候从“最近”里打开另一台：连不了，什么都不动。开关拨过了也不算数，问到密码再连的那一次照旧是这次会话的「仅查看」
TEST(DesktopConnectCard, RecentEntryActivatedWhileConnectingLeavesTheSessionAlone) {
    const FakeCores cores;
    const QString iniPath = cores.directory.filePath("desktop.ini");
    {
        QSettings legacy(iniPath, QSettings::IniFormat);
        legacy.setValue("meta/version", 2);
        ashdesk::saveRecent(legacy, {{"123 456 789", {}, {}}});
    }
    ASSERT_TRUE(ashdesk::prepareSettings(iniPath).isEmpty());
    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *viewOnly = control<QCheckBox>(window, "connectViewOnly");
    auto *address = control<QLineEdit>(window, "address");
    auto *home = control<ashdesk::DeviceCollectionView>(window, "homeDevices");
    int prompts = 0;
    QTimer poller;
    QObject::connect(&poller, &QTimer::timeout, &window, [&] {
        auto *dialog = window.findChild<QWidget *>("passwordDialog");
        if (dialog == nullptr || !dialog->isVisible()) {
            return;
        }
        ++prompts;
        control<QLineEdit>(*dialog, "passwordEdit")->setText("11112222");
        control<QPushButton>(*dialog, "submitPassword")->click();
    });
    constexpr int kPromptPollMs = 20;
    poller.start(kPromptPollMs);

    viewOnly->click();
    ASSERT_TRUE(viewOnly->isChecked());
    address->setText("987 654 321");
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(client->busy());
    // 不带密码的试连还没结束：拨掉开关，从“最近”里点另一台
    viewOnly->click();
    auto *otherConnect = home->connectButton(QStringLiteral("123456789"));
    ASSERT_NE(otherConnect, nullptr);
    otherConnect->click();
    EXPECT_EQ(address->text(), "987 654 321");
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "clientStatus")->text() == QStringLiteral("已连接 · 中转"); }));
    EXPECT_EQ(prompts, 1);
    const QStringList calls = cores.connections();
    ASSERT_EQ(calls.size(), 2);
    for (const QString &call : calls) {
        EXPECT_TRUE(call.startsWith("--connect 987654321@")) << call.toStdString();
        EXPECT_TRUE(call.split(' ').contains("--no-input")) << call.toStdString();
    }
    client->stop();
    EXPECT_TRUE(waitUntil([&] { return !client->busy(); }));
    window.close();
}

// 连接中浮层（设计稿 MainConnecting.dc.html）：一点「连接」就弹出来，标题是起的别名、下面一行是地址，焦点进了浮层出不去。
// 核心报到哪一步，那一步就转、它前面的都打勾（按地址连没有 lookup，报来握手时第一步也算做完了）；「等待对方接受」报了
// 才插进来，转着时下面多一行小字，也可能在协商之后才来；哪一步都可能跳过，不认识的阶段不动。第一帧上屏（stream）当场收起，
// 最后一步写上走的哪条路，焦点回到连之前的地方；连上以后核心重连再报阶段，不再弹出来
TEST(DesktopConnecting, StagesFollowTheCoreAndTheOverlayClosesOnTheFirstFrame) {
    const FakeCores cores;
    cores.storeKey();
    cores.write("hold.txt", "1");
    const QString iniPath = cores.directory.filePath("desktop.ini");
    {
        QSettings legacy(iniPath, QSettings::IniFormat);
        legacy.setValue("meta/version", 2);
        ashdesk::saveRecent(legacy, {{"192.0.2.10:44100", QStringLiteral("书房电脑"), {}}});
    }
    ASSERT_TRUE(ashdesk::prepareSettings(iniPath).isEmpty());
    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *dialog = control<QWidget>(window, "connectingDialog");
    auto *status = control<QLabel>(window, "clientStatus");
    auto *address = control<QLineEdit>(window, "address");
    auto *cancel = control<QPushButton>(window, "cancelConnect");
    const auto report = [&](const char *phase, const char *path = "direct") {
        client->consume(QByteArray("@ui phase=") + phase + " path=" + path + " secure=1 reconnects=0\n");
    };
    const auto held = [&] {
        return waitUntil([&] { return connectingSteps(window) == "lookup+ handshake* negotiate- configure- stream-"; });
    };
    const auto hangUp = [&] {
        client->stop();
        EXPECT_TRUE(waitUntil([&] { return !client->busy(); }));
    };

    EXPECT_FALSE(dialog->isVisible());
    address->setText("192.0.2.10:44100");
    address->setFocus();
    auto *connectButton = control<QPushButton>(window, "connect");
    connectButton->click();
    ASSERT_TRUE(dialog->isVisible());
    // 遮罩盖住整个窗口：点主页上的东西点到的是遮罩
    auto *overlay = control<QWidget>(window, "modalOverlay");
    for (QWidget *below : {static_cast<QWidget *>(connectButton), static_cast<QWidget *>(address)}) {
        const QWidget *hit = window.childAt(below->mapTo(&window, below->rect().center()));
        EXPECT_TRUE(hit == overlay || overlay->isAncestorOf(hit)) << below->objectName().toStdString();
    }
    EXPECT_EQ(control<QLabel>(*dialog, "dialogTitle")->text(), QStringLiteral("书房电脑"));
    EXPECT_EQ(dialog->accessibleName(), QStringLiteral("书房电脑"));
    auto *target = control<QLabel>(*dialog, "dialogDetail");
    EXPECT_FALSE(target->isHidden());
    EXPECT_EQ(target->text(), "192.0.2.10:44100");
    EXPECT_EQ(window.focusWidget(), cancel);
    EXPECT_FALSE(cancel->property("focusVisible").toBool());
    QTest::keyClick(cancel, Qt::Key_Tab);
    EXPECT_EQ(window.focusWidget(), cancel);
    EXPECT_TRUE(cancel->property("focusVisible").toBool());
    QTest::keyClick(cancel, Qt::Key_Tab, Qt::ShiftModifier);
    EXPECT_EQ(window.focusWidget(), cancel);
    const QList<QPair<const char *, QString>> names{
        {"lookup", QStringLiteral("正在查找对方")},       {"handshake", QStringLiteral("正在握手")},
        {"accept", QStringLiteral("等待对方接受")},       {"negotiate", QStringLiteral("正在协商")},
        {"configure", QStringLiteral("等待第一帧画面")}, {"stream", QStringLiteral("已连接")}};
    for (const auto &[phase, name] : names) {
        EXPECT_EQ(connectStep(window, phase).text->text(), name) << phase;
    }
    EXPECT_EQ(connectingSteps(window), "lookup* handshake- negotiate- configure- stream-");
    EXPECT_TRUE(connectStep(window, "lookup").mark->animating());
    ASSERT_TRUE(held()) << connectingSteps(window).toStdString();
    EXPECT_FALSE(connectStep(window, "lookup").mark->animating());
    EXPECT_TRUE(connectStep(window, "handshake").mark->animating());
    EXPECT_EQ(status->text(), QStringLiteral("正在握手"));

    report("accept");
    EXPECT_EQ(connectingSteps(window), "lookup+ handshake+ accept* negotiate- configure- stream-");
    auto *note = control<QLabel>(*dialog, "stepNote");
    EXPECT_FALSE(note->isHidden());
    EXPECT_EQ(note->text(), QStringLiteral("对方电脑上会弹出确认"));
    EXPECT_EQ(status->text(), QStringLiteral("等待对方接受"));
    // 窗口最小时六步连着小字整个在窗口里，没被切掉
    window.resize(640, 480);
    QTest::qWait(30);
    EXPECT_TRUE(overlay->rect().contains(dialog->geometry())) << overlay->width() << 'x' << overlay->height();
    EXPECT_GE(dialog->height(), dialog->minimumSizeHint().height());
    report("negotiate");
    EXPECT_EQ(connectingSteps(window), "lookup+ handshake+ accept+ negotiate* configure- stream-");
    EXPECT_TRUE(note->isHidden());
    report("configure");
    EXPECT_EQ(connectingSteps(window), "lookup+ handshake+ accept+ negotiate+ configure* stream-");
    report("later");
    EXPECT_EQ(connectingSteps(window), "lookup+ handshake+ accept+ negotiate+ configure* stream-");
    EXPECT_TRUE(dialog->isVisible());
    report("stream", "relay");
    EXPECT_FALSE(dialog->isVisible());
    EXPECT_EQ(connectingSteps(window), "lookup+ handshake+ accept+ negotiate+ configure+ stream+");
    EXPECT_EQ(connectStep(window, "stream").text->text(), QStringLiteral("已连接 · 中转"));
    EXPECT_FALSE(connectStep(window, "configure").mark->animating());
    EXPECT_EQ(status->text(), QStringLiteral("已连接 · 中转"));
    EXPECT_EQ(window.focusWidget(), address);
    client->consume("@ui phase=handshake path=relay secure=1 reconnects=1\n");
    EXPECT_FALSE(dialog->isVisible());
    hangUp();

    // 再连一次从头来过：「等待对方接受」又不在了，最后一步回到“已连接”。这次协商到一半才要人点同意，点了接着协商，
    // 也没报等第一帧
    connectButton->click();
    ASSERT_TRUE(dialog->isVisible());
    EXPECT_EQ(connectingSteps(window), "lookup* handshake- negotiate- configure- stream-");
    EXPECT_EQ(connectStep(window, "stream").text->text(), QStringLiteral("已连接"));
    ASSERT_TRUE(held()) << connectingSteps(window).toStdString();
    report("negotiate");
    EXPECT_EQ(connectingSteps(window), "lookup+ handshake+ negotiate* configure- stream-");
    report("accept");
    EXPECT_EQ(connectingSteps(window), "lookup+ handshake+ accept* negotiate- configure- stream-");
    report("negotiate");
    EXPECT_EQ(connectingSteps(window), "lookup+ handshake+ accept+ negotiate* configure- stream-");
    report("stream");
    EXPECT_FALSE(dialog->isVisible());
    EXPECT_EQ(connectStep(window, "stream").text->text(), QStringLiteral("已连接 · 直连"));
    hangUp();
    window.close();
}

// 「取消」和 Esc（设计稿：立刻停止这次连接，回到主页）。从设备列表发起也回主页；客户端核心停掉、只起过那一次，退出以后
// 不问密码、动态码，状态栏也不说连接失败：不带密码的试连（对方没记住这台设备，假核心马上说要密码）点「取消」如此，
// 等对方点同意时按 Esc 也如此，这时才报来的第一帧不算数。没点取消的试连照旧：连接中那张先收起再换成输入密码那张，
// 留在原来那页。浮层没开时 Esc 什么都不做
TEST(DesktopConnecting, CancelGoesHomeAndAsksNothingWhileAFailureHandsOverToThePasswordPrompt) {
    const FakeCores cores;
    const QString iniPath = cores.directory.filePath("desktop.ini");
    {
        QSettings legacy(iniPath, QSettings::IniFormat);
        legacy.setValue("meta/version", 2);
        legacy.beginWriteArray("devices", 1);
        legacy.setArrayIndex(0);
        legacy.setValue("name", "Studio");
        legacy.setValue("address", "192.0.2.20:44100");
        legacy.endArray();
        legacy.sync();
    }
    ASSERT_TRUE(ashdesk::prepareSettings(iniPath).isEmpty());
    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *dialog = control<QWidget>(window, "connectingDialog");
    auto *pages = control<QStackedWidget>(window, "pages");
    auto *status = control<QLabel>(window, "clientStatus");
    int prompts = 0;
    bool overlaid = false;
    int promptPage = -1;
    QTimer poller;
    QObject::connect(&poller, &QTimer::timeout, &window, [&] {
        auto *prompt = window.findChild<QWidget *>("passwordDialog");
        if (prompt != nullptr && prompt->isVisible()) {
            ++prompts;
            overlaid = overlaid || dialog->isVisible();
            promptPage = pages->currentIndex();
            control<QPushButton>(*prompt, "cancelPassword")->click();
        }
    });
    constexpr int kPromptPollMs = 20;
    constexpr int kSettleMs = 100;
    poller.start(kPromptPollMs);
    const auto fromDevices = [&] {
        control<QPushButton>(window, "nav1")->click();
        auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
        auto *btn = all->connectButton(QStringLiteral("192.0.2.20:44100"));
        ASSERT_NE(btn, nullptr);
        btn->click();
    };
    const auto settled = [&] {
        const bool stopped = waitUntil([&] { return !client->busy(); });
        QTest::qWait(kSettleMs);
        return stopped;
    };

    control<QPushButton>(window, "nav1")->click();
    QTest::keyClick(&window, Qt::Key_Escape);
    EXPECT_EQ(pages->currentIndex(), 1);

    fromDevices();
    ASSERT_TRUE(dialog->isVisible());
    EXPECT_EQ(control<QLabel>(*dialog, "dialogTitle")->text(), "Studio");
    EXPECT_EQ(control<QLabel>(*dialog, "dialogDetail")->text(), "192.0.2.20:44100");
    control<QPushButton>(*dialog, "cancelConnect")->click();
    EXPECT_FALSE(dialog->isVisible());
    EXPECT_EQ(pages->currentIndex(), 0);
    ASSERT_TRUE(settled());
    EXPECT_EQ(prompts, 0);
    EXPECT_TRUE(status->text().isEmpty()) << status->text().toStdString();
    ASSERT_EQ(cores.connections().size(), 1);
    EXPECT_TRUE(cores.connections()[0].startsWith("--host 192.0.2.20 --port 44100 --by-number --ui-control"))
        << cores.connections()[0].toStdString();

    // 存了共享密钥：按地址连，假核心报完握手就停住
    cores.storeKey();
    cores.write("hold.txt", "1");
    fromDevices();
    ASSERT_TRUE(dialog->isVisible());
    ASSERT_TRUE(waitUntil([&] { return connectingNow(window) == QStringLiteral("正在握手"); }));
    client->consume("@ui phase=accept path=direct secure=1 reconnects=0\n");
    EXPECT_EQ(connectingNow(window), QStringLiteral("等待对方接受"));
    QTest::keyClick(control<QPushButton>(*dialog, "cancelConnect"), Qt::Key_Escape);
    EXPECT_FALSE(dialog->isVisible());
    EXPECT_EQ(pages->currentIndex(), 0);
    EXPECT_EQ(status->text(), QStringLiteral("正在停止"));
    client->consume("@ui phase=stream path=direct secure=1 reconnects=0\n");
    EXPECT_FALSE(dialog->isVisible());
    EXPECT_EQ(pages->currentIndex(), 0);
    EXPECT_EQ(status->text(), QStringLiteral("正在停止"));
    ASSERT_TRUE(settled());
    EXPECT_EQ(prompts, 0);
    EXPECT_TRUE(status->text().isEmpty()) << status->text().toStdString();
    ASSERT_EQ(cores.connections().size(), 2);
    EXPECT_TRUE(cores.connections()[1].startsWith("--host 192.0.2.20 --port 44100 --ui-control --psk-stored"))
        << cores.connections()[1].toStdString();

    cores.remove("data/psk.dpapi");
    cores.remove("hold.txt");
    fromDevices();
    ASSERT_TRUE(dialog->isVisible());
    ASSERT_TRUE(waitUntil([&] { return prompts == 1 && !client->busy(); }));
    EXPECT_FALSE(overlaid);
    EXPECT_EQ(promptPage, 1);
    EXPECT_FALSE(dialog->isVisible());
    EXPECT_EQ(cores.connections().size(), 3);
    window.close();
}

// 「取消」要 fail-closed：核心卡住了（不理 stop，stdin 关了也不走），过了 kCancelGrace 还在就强行终止。
// 收场和别的取消一样：回主页、遮罩收起、不问密码、不说没连上，状态栏不停在“正在停止”，核心只起过这一次
TEST(DesktopConnecting, CancelKillsACoreThatIgnoresStopAndEndsLikeAnyCancel) {
    constexpr int kSettleMs = 100;
    const FakeCores cores;
    cores.storeKey();
    cores.write("hold.txt", "1");
    cores.write("nostop.txt", "1");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *status = control<QLabel>(window, "clientStatus");
    QList<int> exits;
    QObject::connect(client, &ashdesk::CoreProcess::finished, &window, [&](int code) { exits << code; });
    control<QLineEdit>(window, "address")->setText("192.0.2.9:44100");
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return connectingNow(window) == QStringLiteral("正在握手"); }));
    QTest::keyClick(control<QPushButton>(window, "cancelConnect"), Qt::Key_Escape);
    EXPECT_EQ(status->text(), QStringLiteral("正在停止"));
    QTest::qWait(static_cast<int>(ashdesk::kCancelGrace.count() * 4 / 5));
    EXPECT_TRUE(client->busy());
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    EXPECT_EQ(exits, QList<int>{-1});
    QTest::qWait(kSettleMs);
    EXPECT_EQ(control<QStackedWidget>(window, "pages")->currentIndex(), 0);
    EXPECT_FALSE(control<QWidget>(window, "modalOverlay")->isVisible());
    EXPECT_EQ(QApplication::activeModalWidget(), nullptr);
    EXPECT_TRUE(status->text().isEmpty()) << status->text().toStdString();
    EXPECT_EQ(cores.connections().size(), 1);
    ASSERT_TRUE(waitUntil([&] { return coresIdle(window); }));
    window.close();
}

// 好好的核心「取消」以后自己退出（退出码 0），用不着强行终止；马上再连的那一个，上一次取消的时限到了也不杀它
TEST(DesktopConnecting, CancelLetsAHealthyCoreExitByItselfAndSparesTheNextOne) {
    constexpr int kSettleMs = 100;
    const FakeCores cores;
    cores.storeKey();
    cores.write("hold.txt", "1");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *cancel = control<QPushButton>(window, "cancelConnect");
    QList<int> exits;
    QObject::connect(client, &ashdesk::CoreProcess::finished, &window, [&](int code) { exits << code; });
    const auto connectNow = [&] {
        control<QPushButton>(window, "connect")->click();
        return waitUntil([&] { return connectingNow(window) == QStringLiteral("正在握手"); });
    };
    control<QLineEdit>(window, "address")->setText("192.0.2.9:44100");
    ASSERT_TRUE(connectNow());
    QElapsedTimer clock;
    clock.start();
    cancel->click();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    EXPECT_LT(clock.elapsed(), ashdesk::kCancelGrace.count());
    EXPECT_EQ(exits, QList<int>{0});

    ASSERT_TRUE(connectNow());
    QTest::qWait(static_cast<int>(ashdesk::kCancelGrace.count()) + kSettleMs);
    EXPECT_TRUE(client->busy());
    EXPECT_EQ(exits, QList<int>{0});
    cancel->click();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    EXPECT_EQ(exits, (QList<int>{0, 0}));
    EXPECT_EQ(cores.connections().size(), 2);
    ASSERT_TRUE(waitUntil([&] { return coresIdle(window); }));
    window.close();
}

// 开了“减少动态效果”：正在做的那一步照样标出来，弧停着不转
TEST(DesktopConnecting, SpinnerRestsWhenMotionIsReduced) {
    // 这个开关管整个程序：测完关掉，不带进后面的测试
    const struct Moving {
        ~Moving() { ashdesk::setReduceMotion(false); }
    } restore;
    const FakeCores cores;
    cores.storeKey();
    cores.write("hold.txt", "1");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    control<ashdesk::ToggleSwitch>(window, "reduceMotion")->click();
    ASSERT_TRUE(ashdesk::reduceMotion());
    control<QLineEdit>(window, "address")->setText("192.0.2.10:44100");
    control<QPushButton>(window, "connect")->click();
    EXPECT_EQ(connectingSteps(window), "lookup* handshake- negotiate- configure- stream-");
    EXPECT_FALSE(connectStep(window, "lookup").mark->animating());
    ASSERT_TRUE(waitUntil([&] { return connectingSteps(window) == "lookup+ handshake* negotiate- configure- stream-"; }));
    EXPECT_FALSE(connectStep(window, "handshake").mark->animating());
    client->stop();
    EXPECT_TRUE(waitUntil([&] { return !client->busy(); }));
    window.close();
}

TEST(DesktopProcess, PipeStopExitsNormallyAndCapturesDiagnostics) {
    ashdesk::CoreProcess process;
    QString output;
    bool launched = false;
    QObject::connect(&process, &ashdesk::CoreProcess::output, &process, [&](const QString &text) { output += text; });
    QObject::connect(&process, &ashdesk::CoreProcess::launched, &process, [&] { launched = true; });
    ASSERT_TRUE(process.start(QCoreApplication::applicationFilePath(), {"--process-fixture"}));
    ASSERT_TRUE(waitUntil([&] { return launched && output.contains("ready"); }));
    EXPECT_TRUE(process.busy());
    process.stop();
    ASSERT_TRUE(waitUntil([&] { return !process.busy(); }));
    EXPECT_TRUE(output.contains("clean exit"));
}

TEST(DesktopProcess, StartupFailureDoesNotLeaveABusySession) {
    QTemporaryDir directory;
    ashdesk::CoreProcess process;
    EXPECT_FALSE(process.start(directory.filePath("missing-core"), {}));
    EXPECT_FALSE(process.busy());
    QString output;
    QObject::connect(&process, &ashdesk::CoreProcess::output, &process, [&](const QString &text) { output += text; });
    ASSERT_TRUE(process.start(QCoreApplication::applicationFilePath(), {"--process-failure"}));
    ASSERT_TRUE(waitUntil([&] { return !process.busy(); }));
    EXPECT_TRUE(output.contains("fixture failed"));
    EXPECT_TRUE(process.status().contains("23"));
}

// 核心还在跑时被销毁（关窗口时「最近」的探测还没回来）：QProcess 析构时杀掉核心、还会发 finished，
// 那时 CoreProcess 别的成员已经析构了，不再处理、不再往外报
TEST(DesktopProcess, DestroyedWhileTheCoreRunsReportsNothingMore) {
    QString output;
    bool launched = false;
    int reports = 0;
    {
        ashdesk::CoreProcess process;
        QObject::connect(&process, &ashdesk::CoreProcess::output, &process, [&](const QString &text) { output += text; });
        QObject::connect(&process, &ashdesk::CoreProcess::launched, &process, [&] { launched = true; });
        ASSERT_TRUE(process.start(QCoreApplication::applicationFilePath(), {"--process-fixture"}));
        ASSERT_TRUE(waitUntil([&] { return launched && output.contains("ready"); }));
        QObject::connect(&process, &ashdesk::CoreProcess::changed, &process, [&] { ++reports; });
        QObject::connect(&process, &ashdesk::CoreProcess::output, &process, [&] { ++reports; });
        QObject::connect(&process, &ashdesk::CoreProcess::finished, &process, [&] { ++reports; });
    }
    EXPECT_EQ(reports, 0);
}

// 接着系统服务时被销毁（窗口没经过 closeEvent 就没了）：QLocalSocket 析构时断开管道还会发 disconnected，
// 那时 CoreProcess 别的成员已经析构了，不再处理、不再往外报。QLocalServer 扮服务
TEST(DesktopProcess, DestroyedWhileAttachedToTheServiceReportsNothingMore) {
#ifndef Q_OS_WIN
    GTEST_SKIP() << "The system service exists only on Windows";
#endif
    const QString service = QStringLiteral("AshDeskSvcGone%1").arg(QCoreApplication::applicationPid());
    QLocalServer server;
    ASSERT_TRUE(server.listen(service + ".ui"));
    int reports = 0;
    {
        ashdesk::CoreProcess process;
        ASSERT_TRUE(process.attach(service));
        QObject::connect(&process, &ashdesk::CoreProcess::changed, &process, [&] { ++reports; });
        QObject::connect(&process, &ashdesk::CoreProcess::finished, &process, [&] { ++reports; });
    }
    EXPECT_EQ(reports, 0);
}

TEST(DesktopStatus, ControlLinesAreUnescapedAndKeptOutOfTheLogAcrossChunkBoundaries) {
    ashdesk::CoreProcess process;
    QStringList events;
    QList<ashdesk::CoreMessage> messages;
    QObject::connect(&process, &ashdesk::CoreProcess::output, &process,
                     [&](const QString &text) { events << "log:" + text; });
    QObject::connect(&process, &ashdesk::CoreProcess::message, &process, [&](const ashdesk::CoreMessage &message) {
        events << "ui:" + message.topic;
        messages << message;
    });
    process.consume("starting\n@ui phase=stream peer=192.0.2.7:50000 name=My\\sLaptop\\\\A\\nB perms=control,files\nmid");
    ASSERT_EQ(messages.size(), 1);
    EXPECT_EQ(messages[0].topic, "phase");
    EXPECT_TRUE(messages[0].action.isEmpty());
    EXPECT_EQ(messages[0].value("phase"), "stream");
    EXPECT_EQ(messages[0].value("name"), "My Laptop\\A\nB");
    EXPECT_EQ(messages[0].value("perms"), "control,files");
    // 一行状态、一个 UTF-8 字符都可能被管道切成两段
    const QByteArray name = QStringLiteral("笔记本").toUtf8();
    process.consume("dle\r\n@ui pa");
    process.consume("ir done id=0011aabb name=" + name.left(4));
    process.consume(name.mid(4) + "\r\n@ui stats fps=60 mbps=35.29\ntail");
    ASSERT_EQ(messages.size(), 3);
    EXPECT_EQ(messages[1].topic, "pair");
    EXPECT_EQ(messages[1].action, "done");
    EXPECT_EQ(messages[1].value("name"), QStringLiteral("笔记本"));
    EXPECT_EQ(messages[2].topic, "stats");
    EXPECT_EQ(messages[2].value("mbps"), "35.29");
    EXPECT_EQ(events, QStringList({"log:starting\n", "ui:phase", "log:middle\r\n", "ui:pair", "ui:stats"}));
    ashdesk::CoreMessage ignored;
    EXPECT_FALSE(ashdesk::parseCoreMessage(u"@uix phase=stream", ignored));
    EXPECT_FALSE(ashdesk::parseCoreMessage(u" @ui phase=stream", ignored));
}

TEST(DesktopStatus, SessionAndHostPagesShowWhatTheCoreReports) {
    QTemporaryDir directory;
    QSettings settings(directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, directory.path());
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *clientStatus = control<QLabel>(window, "clientStatus");
    const CoreOutput clientOutput(client);
    const QList<QPair<QByteArray, QString>> phases{{"lookup", QStringLiteral("正在查找对方")},
                                                   {"handshake", QStringLiteral("正在握手")},
                                                   {"negotiate", QStringLiteral("正在协商")},
                                                   {"configure", QStringLiteral("等待第一帧画面")}};
    for (const auto &[phase, text] : phases) {
        client->consume("@ui phase=" + phase + " path=direct secure=1 reconnects=0\n");
        EXPECT_EQ(clientStatus->text(), text);
    }
    EXPECT_EQ(window.findChild<QLabel *>("clientStats"), nullptr);
    client->consume("@ui error=10 text=握手\\s3\\ss\\s未完成\n");
    EXPECT_EQ(clientStatus->text(), QStringLiteral("等待第一帧画面 · 握手 3 s 未完成"));
    client->consume("@ui phase=stream path=direct secure=1 reconnects=0\nplain log line\n"
                    "@ui stats fps=59.8 lat_ms=4.2 rtt_ms=1.6 mbps=0.10 loss=0.0 path=relay enc=1 cap=1 perms=127 state=0\n");
    EXPECT_EQ(clientStatus->text(), QStringLiteral("已连接 · 中转"));
    // 每秒的统计在会话窗口里看，主窗口不显示（G5-01）；连接走到哪了在状态栏上
    EXPECT_FALSE(screenTexts(window).join('\n').contains("59.8 fps"));
    EXPECT_FALSE(clientStatus->isHidden());
    EXPECT_EQ(clientOutput.text(), "plain log line\n");
    control<QPushButton>(window, "nav0")->click();
    snapshot(window, "session");
    client->consume("@ui stats fps=30.0 lat_ms=9 rtt_ms=20.5 mbps=4.00 loss=1.5 path=tcp enc=0 cap=4 perms=0 state=0\n");
    EXPECT_EQ(clientStatus->text(), QStringLiteral("已连接 · TCP 中转"));
    EXPECT_FALSE(screenTexts(window).join('\n').contains("30.0 fps"));

    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    auto *hostStatus = control<QLabel>(window, "hostStatus");
    auto *hostDetail = control<QLabel>(window, "hostDetail");
    const CoreOutput hostOutput(host);
    host->consume("@ui phase=listening\n");
    EXPECT_EQ(hostStatus->text(), QStringLiteral("主机运行中"));
    EXPECT_TRUE(hostDetail->isHidden());
    host->consume("@ui phase=negotiate\n");
    EXPECT_EQ(hostStatus->text(), QStringLiteral("正在连接"));
    host->consume(QStringLiteral("@ui phase=stream peer=192.0.2.7:50000 name=书房\\s笔记本 perms=control,files,clipboard\n").toUtf8());
    EXPECT_EQ(hostStatus->text(), QStringLiteral("被控中 · 书房 笔记本 · 192.0.2.7:50000"));
    EXPECT_EQ(hostDetail->text(), QStringLiteral("控制、传文件、剪贴板"));
    EXPECT_EQ(window.findChild<QLabel *>("hostStats"), nullptr);
    host->consume("@ui stats fps=60 mbps=35.29 rtt_ms=0.2 loss=0.0 path=direct enc=4 cap=3 perms=view curtain=0 blocked=0\n");
    EXPECT_FALSE(screenTexts(window).join('\n').contains("35.29"));
    EXPECT_EQ(hostDetail->text(), QStringLiteral("仅看画面"));
    EXPECT_TRUE(hostOutput.text().isEmpty());
    host->consume("@ui phase=listening\n");
    EXPECT_EQ(hostStatus->text(), QStringLiteral("主机运行中"));
    EXPECT_TRUE(hostDetail->isHidden());
    EXPECT_FALSE(screenTexts(window).join('\n').contains("35.29"));
    window.close();
}

// 连上以后会话结束了（对方电脑上断开、另一台设备接管、坏数据太多）：核心报 error=14、退出码 3。
// 照核心的原话显示，不加“连接失败：”（连上以后报的别的原因照旧加；没连上的原因在浮层上说，见 DesktopFailure）
TEST(DesktopStatus, SessionEndedAfterConnectingIsNotShownAsAConnectionFailure) {
    const FakeCores cores;
    cores.write("ended.txt", QStringLiteral("@ui error=14 text=对方电脑上断开了这次会话\n").toUtf8());
    cores.storeKey();                            // 按地址连走共享密钥
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *status = control<QLabel>(window, "clientStatus");
    control<QLineEdit>(window, "address")->setText("192.0.2.9:44100");
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return status->text() == QStringLiteral("对方电脑上断开了这次会话"); })) << status->text().toStdString();
    EXPECT_FALSE(control<ashdesk::CoreProcess>(window, "clientCore")->busy());
    window.close();
}

// V11-01：旧会话窗口仍停在终态卡片（已报 @ui error=14 但进程仍驻留）时，从主窗口点击连接会优雅 stop() 旧客户端后再起新连接
TEST(DesktopStatus, SessionEndedCardAllowsStartingFreshConnectionFromMainWindow) {
    const FakeCores cores;
    cores.storeKey();
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *status = control<QLabel>(window, "clientStatus");
    auto *address = control<QLineEdit>(window, "address");
    auto *connectButton = control<QPushButton>(window, "connect");
    auto *failed = control<QWidget>(window, "connectFailedDialog");
    auto *password = control<QWidget>(window, "passwordDialog");

    address->setText("192.0.2.9:44100");
    connectButton->click();
    ASSERT_TRUE(waitUntil([&] { return status->text() == QStringLiteral("已连接 · 直连"); })) << status->text().toStdString();
    ASSERT_TRUE(client->busy());
    ASSERT_EQ(cores.calls().size(), 1);

    // 模拟对端结束会话后引擎停在终态卡片（@ui error=14 且进程尚未退出）
    client->consume(QStringLiteral("@ui error=14 text=对方电脑上断开了这次会话\n").toUtf8());
    EXPECT_TRUE(client->busy());
    EXPECT_TRUE(connectButton->isEnabled());
    EXPECT_FALSE(failed->isVisible());
    EXPECT_FALSE(password->isVisible());

    address->setText("192.0.2.10:44100");
    connectButton->click();
    ASSERT_TRUE(waitUntil([&] { return cores.calls().size() >= 2; }));
    EXPECT_TRUE(cores.calls().last().contains("--host 192.0.2.10"));
    ASSERT_TRUE(waitUntil([&] { return status->text() == QStringLiteral("已连接 · 直连") && client->busy(); }))
        << status->text().toStdString();
    EXPECT_FALSE(failed->isVisible());
    EXPECT_FALSE(password->isVisible());

    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    window.close();
}

// O-04：本机的转发入口没开起来（SOCKS5 端口被别的程序占着）：画面照常，状态栏说是哪个端口、这次会话不转发
TEST(DesktopStatus, BusyLocalForwardPortIsReportedWhileTheSessionGoesOn) {
    const FakeCores cores;
    cores.write("fwd.txt", "@ui fwd ok=0 port=1080\n");
    cores.storeKey();                            // 按地址连走共享密钥
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *message = control<QLabel>(window, "message");
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *socks5 = control<QLineEdit>(window, "socks5Edit");
    socks5->setText("1080");
    QTest::keyClick(socks5, Qt::Key_Return);
    control<QLineEdit>(window, "address")->setText("192.0.2.9:44100");
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return message->text() == QStringLiteral("本机转发端口 1080 已被占用，本次会话未开启端口转发"); }))
        << message->text().toStdString();
    EXPECT_TRUE(cores.calls().last().contains("--socks5 1080"));
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "clientStatus")->text() == QStringLiteral("已连接 · 直连"); }))
        << control<QLabel>(window, "clientStatus")->text().toStdString();
    EXPECT_TRUE(client->busy());
    // 核心说不出是哪个端口（开不起来是别的原因）；开起来了不打扰
    client->consume("@ui fwd ok=0\n");
    EXPECT_EQ(message->text(), QStringLiteral("本机端口转发启动失败，本次会话未开启端口转发"));
    client->consume("@ui fwd ok=1 socks5=1080\n");
    EXPECT_EQ(message->text(), QStringLiteral("本机端口转发启动失败，本次会话未开启端口转发"));
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    window.close();
}

// 借鉴设计 A2：装了系统服务时界面不自己起主机，接到服务的 \\.\pipe\<服务名>.ui 上。这里用 QLocalServer 扮服务
TEST(DesktopService, HostRunByTheServiceIsShownAndDrivenThroughItsPipe) {
#ifndef Q_OS_WIN
    GTEST_SKIP() << "The system service exists only on Windows";
#endif
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    const QString service = QStringLiteral("AshDeskSvcTest%1").arg(QCoreApplication::applicationPid());
    settings.setValue("serviceName", service);
    QLocalServer server;
    ASSERT_TRUE(server.listen(service + ".ui"));
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    ASSERT_TRUE(waitUntil([&] { return server.hasPendingConnections(); }));
    QLocalSocket *pipe = server.nextPendingConnection();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    auto *hostStatus = control<QLabel>(window, "hostStatus");
    auto *startHost = control<QPushButton>(window, "startHost");
    const auto received = [&](const QByteArray &line) {
        return waitUntil([&] { return pipe->canReadLine(); }) && pipe->readLine() == line + '\n';
    };
    ASSERT_TRUE(waitUntil([&] { return host->attached(); }));
    EXPECT_FALSE(startHost->isEnabled());
    EXPECT_TRUE(startHost->isHidden());
    EXPECT_FALSE(startHost->toolTip().isEmpty());
    EXPECT_TRUE(control<QPushButton>(window, "openPairing")->isEnabled());
    EXPECT_EQ(window.findChild<QLabel *>("hostBanner"), nullptr);

    pipe->write("@ui service agent=0\n");
    ASSERT_TRUE(waitUntil([&] { return hostStatus->text() == QStringLiteral("主机没在运行，别人连不进来"); }));
    EXPECT_TRUE(startHost->isHidden());
    pipe->write("@ui service agent=4242\n@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control,files\n");
    ASSERT_TRUE(waitUntil([&] { return hostStatus->text() == QStringLiteral("被控中 · Laptop · 192.0.2.7:50000"); }));
    host->send(QStringLiteral("perm -files"));
    EXPECT_TRUE(received("perm -files"));
    if (auto *disconnect = window.findChild<QAction *>("trayDisconnect")) {
        EXPECT_TRUE(disconnect->isEnabled());
        disconnect->trigger();
        EXPECT_TRUE(received("disconnect"));
    }
    // 服务重拉了代理：上一个代理的会话作废
    pipe->write("@ui service agent=4243\n@ui accept on=1\n");
    ASSERT_TRUE(waitUntil([&] { return hostStatus->text() == QStringLiteral("主机运行中"); }));
    EXPECT_EQ(control<QLabel>(window, "hostModeChip")->text(), QStringLiteral("系统服务 · 锁屏和重启后也能连"));

    // N4：主机归服务管时，固定密码和设备页一样经这条管道——界面那个账户读不了服务主机的设备表，更不能另起进程去改
    auto *fixedState = control<QLabel>(window, "fixedState");
    auto *setFixed = control<QPushButton>(window, "setFixed");
    auto *message = control<QLabel>(window, "message");
    EXPECT_FALSE(setFixed->isEnabled());
    pipe->write("@ui fixed set=0\n");
    ASSERT_TRUE(waitUntil([&] { return fixedState->text() == QStringLiteral("未设置"); }));
    EXPECT_TRUE(setFixed->isEnabled());
    setFixed->click();
    {
        auto *fixedDlg = control<QWidget>(window, "fixedPasswordDialog");
        ASSERT_FALSE(fixedDlg->isHidden());
        control<QLineEdit>(*fixedDlg, "fixedPass1")->setText("Summer-2026");
        control<QLineEdit>(*fixedDlg, "fixedPass2")->setText("Summer-2026");
        control<QPushButton>(*fixedDlg, "saveFixed")->click();
    }
    EXPECT_TRUE(received("password fixed Summer-2026"));
    pipe->write("@ui fixed set=1\n");
    ASSERT_TRUE(waitUntil([&] { return message->text() == QStringLiteral("固定密码已设置"); }));
    control<QPushButton>(window, "clearFixed")->click();
    {
        auto *clearDlg = control<QWidget>(window, "clearFixedConfirm");
        ASSERT_FALSE(clearDlg->isHidden());
        control<QPushButton>(*clearDlg, "confirmClearFixed")->click();
    }
    EXPECT_TRUE(received("password fixed-clear"));
    pipe->write("@ui fixed set=0\n");
    ASSERT_TRUE(waitUntil([&] { return message->text() == QStringLiteral("固定密码已清除"); }));
    // 临时密码的两个开关也一样：服务补发 / 转来的 @ui temp 摆开关，改动经管道发给主机
    auto *temp = control<QCheckBox>(window, "tempPassword");
    auto *keep = control<QCheckBox>(window, "tempKeep");
    EXPECT_FALSE(temp->isEnabled());
    pipe->write("@ui temp on=1 keep=0\n");
    ASSERT_TRUE(waitUntil([&] { return temp->isEnabled() && temp->isChecked(); }));
    keep->click();
    EXPECT_TRUE(received("password temp keep"));
    pipe->write("@ui temp on=1 keep=1\n");
    ASSERT_TRUE(waitUntil([&] { return message->text() == QStringLiteral("设置已保存"); }));
    EXPECT_TRUE(keep->isChecked());
    temp->click();
    EXPECT_TRUE(received("password temp off"));
    pipe->write("@ui temp on=0 keep=1\n@ui password code=\n");
    ASSERT_TRUE(waitUntil([&] { return !temp->isChecked() && !keep->isEnabled(); }));
    control<QPushButton>(window, "nav1")->click();
    EXPECT_TRUE(received("devices"));
    auto *allDevices = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    const auto svcPermBtn = [&] { return findChildWithPrefix<QPushButton>(*allDevices, QStringLiteral("devicePerms-dev_00112233")); };
    const auto svcMoreBtn = [&] { return findChildWithPrefix<QPushButton>(*allDevices, QStringLiteral("deviceMore-dev_00112233")); };
    pipe->write("@ui device id=00112233445566778899aabbccddeeff name=Laptop perms=control,files paired=1762000000 temp=0\n@ui devices n=1\n");
    ASSERT_TRUE(waitUntil([&] { return svcPermBtn() != nullptr; }));
    svcPermBtn()->click();
    auto *svcPermDlg = window.findChild<QWidget *>("devicePermDialog");
    ASSERT_TRUE(svcPermDlg && svcPermDlg->isVisible());
    svcPermDlg->findChild<QCheckBox *>("permCheck-files")->click();
    svcPermDlg->findChild<QPushButton *>("savePerm")->click();
    EXPECT_TRUE(received("device-perm 00112233445566778899aabbccddeeff control"));
    pipe->write("@ui device-perm ok=1\n");
    EXPECT_TRUE(received("devices"));
    pipe->write("@ui device id=00112233445566778899aabbccddeeff name=Laptop perms=control paired=1762000000 temp=0\n@ui devices n=1\n");
    ASSERT_TRUE(waitUntil([&] { return message->text() == QStringLiteral("设备权限已更新，下次连接生效") && allDevices->isEnabled(); }));

    // DS-18 / P-UID7-2(b): 系统服务状态下直接经服务管道透传 pair open / pair close，无需重装或重启服务
    control<QPushButton>(window, "openPairing")->click();
    EXPECT_TRUE(received("pair open"));
    control<QPushButton>(window, "closePairing")->click();
    EXPECT_TRUE(received("pair close"));
    ASSERT_TRUE(triggerRowMenuItem(window, svcMoreBtn(), "rowMenuUnpairBtn"));
    auto *svcDanger = control<ashdesk::ConfirmDangerSheet>(window, "deviceDangerSheet");
    ASSERT_TRUE(svcDanger->isVisible());
    svcDanger->confirmButton()->click();
    EXPECT_TRUE(received("revoke 00112233445566778899aabbccddeeff"));
    pipe->write("@ui revoked ok=1 id=00112233\n");
    EXPECT_TRUE(received("devices"));
    pipe->write("@ui devices n=0\n");
    ASSERT_TRUE(waitUntil([&] { return svcMoreBtn() == nullptr; }));
    EXPECT_EQ(message->text(), QStringLiteral("已撤销与「Laptop」的配对"));
    EXPECT_TRUE(cores.calls().isEmpty());
    // 服务换了代理：两种密码的设置清掉，等新代理报；设备页开着就按新代理的设备表重画
    pipe->write("@ui service agent=4244\n");
    EXPECT_TRUE(received("devices"));
    EXPECT_TRUE(fixedState->text().isEmpty());
    EXPECT_FALSE(setFixed->isEnabled());
    EXPECT_FALSE(temp->isEnabled());
    EXPECT_FALSE(keep->isEnabled());
    pipe->write("@ui devices n=0\n@ui fixed set=1\n@ui temp on=1 keep=1\n");
    ASSERT_TRUE(waitUntil([&] { return fixedState->text() == QStringLiteral("已设置") && temp->isEnabled(); }));
    EXPECT_TRUE(temp->isChecked());
    EXPECT_TRUE(keep->isChecked());
    control<QPushButton>(window, "nav0")->click();

    // 被控端设置改了：服务的主机按安装时的设置运行，界面不去停它（stop 只会断开管道），只说要重装服务才对它生效
    auto *files = control<QCheckBox>(window, "files");
    files->setChecked(!files->isChecked());
    EXPECT_EQ(message->text(), QStringLiteral("设置已保存；系统服务的主机按安装时的设置运行，被控端设置要重装系统服务后才对它生效"));
    QTest::qWait(50);
    EXPECT_FALSE(pipe->canReadLine());
    EXPECT_TRUE(host->attached());

    // 服务那头断了：界面放开主机，过一会儿自己再接上
    pipe->disconnectFromServer();
    ASSERT_TRUE(waitUntil([&] { return !host->attached(); }));
    EXPECT_TRUE(startHost->isEnabled());
    ASSERT_TRUE(waitUntil([&] { return server.hasPendingConnections(); }));
    ASSERT_TRUE(waitUntil([&] { return host->attached(); }));

    // 退出界面只是断开管道，不发 stop
    pipe = server.nextPendingConnection();
    if (auto *quit = window.findChild<QAction *>("trayQuit")) {
        quit->trigger();
    } else {
        window.close();
    }
    EXPECT_FALSE(window.isVisible());
    EXPECT_FALSE(host->attached());
    ASSERT_TRUE(waitUntil([&] { return pipe->state() == QLocalSocket::UnconnectedState; }));
    EXPECT_FALSE(pipe->readAll().contains("stop"));
}

#ifdef Q_OS_WIN
// 服务管道的属主：真服务（LocalSystem，或 Administrators 当默认属主）和自己认；别的账户（服务没在跑时抢先建同名管道冒充）不认
TEST(DesktopService, PipeOwnedByAnotherAccountIsNotTrusted) {
    const auto wellKnown = [](WELL_KNOWN_SID_TYPE type) {
        std::array<BYTE, SECURITY_MAX_SID_SIZE> sid{};
        DWORD size = DWORD(sid.size());
        EXPECT_TRUE(CreateWellKnownSid(type, nullptr, sid.data(), &size));
        return sid;
    };
    auto system = wellKnown(WinLocalSystemSid);
    auto admins = wellKnown(WinBuiltinAdministratorsSid);
    auto localService = wellKnown(WinLocalServiceSid);
    auto networkService = wellKnown(WinNetworkServiceSid);
    auto everyone = wellKnown(WinWorldSid);
    EXPECT_TRUE(ashdesk::trustedServiceOwner(system.data()));
    EXPECT_TRUE(ashdesk::trustedServiceOwner(admins.data()));
    EXPECT_FALSE(ashdesk::trustedServiceOwner(localService.data()));
    EXPECT_FALSE(ashdesk::trustedServiceOwner(networkService.data()));
    EXPECT_FALSE(ashdesk::trustedServiceOwner(everyone.data()));
    EXPECT_FALSE(ashdesk::trustedServiceOwner(nullptr));

    PSID other = nullptr;                            // 别的本地账户
    ASSERT_TRUE(ConvertStringSidToSidW(L"S-1-5-21-1111111111-2222222222-3333333333-1001", &other));
    EXPECT_FALSE(ashdesk::trustedServiceOwner(other));
    LocalFree(other);

    HANDLE token = nullptr;
    union {
        TOKEN_USER user;
        std::array<BYTE, sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE> raw;
    } me{};
    DWORD size = 0;
    ASSERT_TRUE(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token));
    ASSERT_TRUE(GetTokenInformation(token, TokenUser, &me, sizeof me, &size));
    CloseHandle(token);
    EXPECT_TRUE(ashdesk::trustedServiceOwner(me.user.User.Sid));
}
#endif

TEST(DesktopTray, RunningHostHidesToTrayAndTheMenuDrivesTheSession) {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) GTEST_SKIP() << "No system tray on this desktop";
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *tray = window.findChild<QSystemTrayIcon *>("tray");
    ASSERT_NE(tray, nullptr);
    EXPECT_FALSE(tray->isVisible());
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    auto *hostStatus = control<QLabel>(window, "hostStatus");
    const CoreOutput hostOutput(host);
    auto *disconnect = window.findChild<QAction *>("trayDisconnect");
    auto *permissions = window.findChild<QMenu *>("trayPermissions");
    ASSERT_NE(disconnect, nullptr);
    ASSERT_NE(permissions, nullptr);
    EXPECT_FALSE(control<QMenu>(window, "trayMenu")->accessibleName().isEmpty());

    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return hostStatus->text() == QStringLiteral("主机运行中"); }));
    EXPECT_TRUE(tray->isVisible());
    EXPECT_TRUE(tray->toolTip().contains(QStringLiteral("主机运行中")));
    EXPECT_FALSE(disconnect->isEnabled());
    EXPECT_FALSE(permissions->isEnabled());
    const QImage idle = tray->icon().pixmap(16).toImage();

    host->consume(QStringLiteral("@ui phase=stream peer=192.0.2.7:50000 name=笔记本 perms=control,files\n").toUtf8());
    EXPECT_NE(tray->icon().pixmap(16).toImage(), idle);
    EXPECT_TRUE(tray->toolTip().contains(QStringLiteral("笔记本")));
    const QString snapshots = qEnvironmentVariable("ASHDESK_UI_SNAPSHOT_DIR");
    if (!snapshots.isEmpty()) {
        EXPECT_TRUE(QDir().mkpath(snapshots));
        EXPECT_TRUE(idle.save(QDir(snapshots).filePath("tray-idle-16.png")));
        for (const int size : {16, 24, 32})
            EXPECT_TRUE(tray->icon().pixmap(size).save(QDir(snapshots).filePath(QString("tray-controlled-%1.png").arg(size))));
    }
    EXPECT_TRUE(disconnect->isEnabled());
    EXPECT_TRUE(permissions->isEnabled());
    ASSERT_EQ(permissions->actions().size(), 2);
    QAction *files = permissions->actions()[1];
    EXPECT_EQ(files->text(), QStringLiteral("传文件"));
    EXPECT_TRUE(files->isChecked());
    files->trigger();
    ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command perm -files"); }));
    host->consume("@ui stats fps=60 mbps=35.29 rtt_ms=0.2 loss=0.0 path=direct enc=1 cap=1 perms=control curtain=0 blocked=0\n");
    ASSERT_EQ(permissions->actions().size(), 2);
    EXPECT_TRUE(permissions->actions()[0]->isChecked());
    EXPECT_FALSE(files->isChecked());
    files->trigger();
    ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command perm +files"); }));
    disconnect->trigger();
    ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command disconnect"); }));
    host->consume("@ui phase=listening\n");
    EXPECT_EQ(tray->icon().pixmap(16).toImage(), idle);
    EXPECT_FALSE(disconnect->isEnabled());
    EXPECT_TRUE(permissions->actions().isEmpty());

    window.close();
    EXPECT_FALSE(window.isVisible());
    EXPECT_TRUE(host->busy());
    window.findChild<QAction *>("trayShow")->trigger();
    EXPECT_TRUE(window.isVisible());
    // 窗口收着的时候主机核心停了：托盘图标跟着消失，窗口要自己回来
    window.close();
    ASSERT_FALSE(window.isVisible());
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    EXPECT_TRUE(window.isVisible());
    EXPECT_FALSE(tray->isVisible());

    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return hostStatus->text() == QStringLiteral("主机运行中"); }));
    window.close();
    ASSERT_FALSE(window.isVisible());
    QTimer::singleShot(0, &window, [] {
        auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        ASSERT_NE(dialog, nullptr);
        dialog->button(QMessageBox::Yes)->click();
    });
    window.findChild<QAction *>("trayQuit")->trigger();
    ASSERT_TRUE(waitUntil([&] { return !host->busy() && !window.isVisible(); }));
    // 核心日志落在交给界面的数据目录里，不碰用户的 %LOCALAPPDATA%
    const QString log = QDir::toNativeSeparators(cores.directory.filePath("data/logs/host.log"));
    EXPECT_TRUE(cores.calls().constLast().endsWith("--log " + log)) << cores.calls().constLast().toStdString();
    EXPECT_TRUE(QDir(cores.directory.filePath("data/logs")).exists());
}

TEST(DesktopTotp, HostModeReachesTheCoreAndTheClientAsksForACodeUntilItIsAccepted) {
    ashdesk::DesktopOptions options;
    EXPECT_FALSE(ashdesk::hostArguments(options).contains("--totp"));
    options.totp = 1;
    QStringList host = ashdesk::hostArguments(options);
    EXPECT_EQ(host[host.indexOf("--totp") + 1], "pair");
    options.totp = 2;
    host = ashdesk::hostArguments(options);
    EXPECT_EQ(host[host.indexOf("--totp") + 1], "session");
    EXPECT_FALSE(ashdesk::clientArguments({"192.0.2.9", 44100}, options).contains("--totp"));
    const QStringList withCode = ashdesk::clientArguments({"192.0.2.9", 44100}, options, "246810");
    EXPECT_EQ(withCode[withCode.indexOf("--totp") + 1], "246810");

    const FakeCores cores;
    cores.write("totp.txt", "246810");
    cores.storeKey();                            // 按地址连走共享密钥（没存过的走号码，见 DesktopDirect）
    const QString path = cores.directory.filePath("desktop.ini");
    QSettings settings(path, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QComboBox>(window, "totp")->setCurrentIndex(2);
    EXPECT_EQ(settings.value("security/totp").toInt(), 2);
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav3")->click();
    snapshot(window, "security");
    // 主机要二次验证却还没生成密钥：不拉起核心，直接说明
    control<QPushButton>(window, "startHost")->click();
    EXPECT_FALSE(control<ashdesk::CoreProcess>(window, "hostCore")->busy());
    EXPECT_EQ(control<QLabel>(window, "message")->text(), QStringLiteral("请先在高级设置 → 安全中生成二次验证密钥。"));

    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *status = control<QLabel>(window, "clientStatus");
    int prompts = 0;
    QTimer poller;
    QObject::connect(&poller, &QTimer::timeout, &window, [&] {
        auto *dialog = window.findChild<QWidget *>("passwordDialog");
        if (!dialog || !dialog->isVisible()) return;
        auto *code = control<ashdesk::CodeInput>(*dialog, "otp6");
        auto *accept = control<QPushButton>(*dialog, "submitPassword");
        ++prompts;
        if (prompts == 3) {
            control<QPushButton>(*dialog, "cancelPassword")->click();
            return;
        }
        if (prompts == 1) {
            const QString snapshots = qEnvironmentVariable("ASHDESK_UI_SNAPSHOT_DIR");
            if (!snapshots.isEmpty()) {
                EXPECT_TRUE(dialog->grab().save(QDir(snapshots).filePath("totp-prompt.png")));
            }
            EXPECT_FALSE(code->accessibleName().isEmpty());
            EXPECT_FALSE(accept->isEnabled());
            typeKeys(window, "12345x");
            EXPECT_EQ(codeDigits(*code), "12345");
            EXPECT_FALSE(accept->isEnabled());
        }
        pasteCode(*code, prompts == 1 ? "135790" : "246810");
        EXPECT_TRUE(accept->isEnabled());
        accept->click();
    });
    poller.start(20);
    control<QLineEdit>(window, "address")->setText("192.0.2.9:44100");
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return status->text() == QStringLiteral("已连接 · 直连"); })) << status->text().toStdString();
    EXPECT_EQ(prompts, 2);
    const QStringList calls = cores.calls();
    ASSERT_EQ(calls.size(), 3);
    EXPECT_FALSE(calls[0].contains("--totp"));
    EXPECT_TRUE(calls[1].contains("--totp 135790"));
    EXPECT_TRUE(calls[2].contains("--totp 246810"));
    EXPECT_TRUE(calls[2].contains("--host 192.0.2.9 --port 44100 --ui-control"));
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));

    control<QPushButton>(window, "nav0")->click();
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return prompts == 3 && !client->busy(); }));
    QTest::qWait(100);
    EXPECT_EQ(prompts, 3);
    EXPECT_TRUE(status->text().isEmpty()) << status->text().toStdString();
    EXPECT_EQ(cores.calls().size(), 4);
    window.close();
}

TEST(DesktopTotp, QrCodeWidgetEncodesStandardAndLongUrisAndDrawsCrispModules) {
    ashdesk::QrCodeWidget qr;
    EXPECT_EQ(qr.size(), QSize(176, 176));
    EXPECT_EQ(qr.accessibleName(), QStringLiteral("二次验证密钥的二维码"));
    EXPECT_FALSE(qr.setText({}));
    EXPECT_EQ(qr.moduleCount(), 0);

    const QString standardUri =
        QStringLiteral("otpauth://totp/AshDesk:WorkPC?secret=JBSWY3DPEHPK3PXPJBSWY3DPEHPK3PXP&issuer=AshDesk");
    ASSERT_TRUE(qr.setText(standardUri));
    EXPECT_GE(qr.moduleCount(), 29);
    // 左上角 7×7 定位符中心 (3,3) 必为深色模块，边界外返回 false
    EXPECT_TRUE(qr.moduleAt(0, 0));
    EXPECT_TRUE(qr.moduleAt(3, 3));
    EXPECT_FALSE(qr.moduleAt(-1, 0));
    EXPECT_FALSE(qr.moduleAt(qr.moduleCount(), 0));
    EXPECT_EQ(ashdesk::totpSecretFromUri(standardUri), QStringLiteral("JBSWY3DPEHPK3PXPJBSWY3DPEHPK3PXP"));
    EXPECT_EQ(ashdesk::groupTotpSecret(QStringLiteral("JBSWY3DPEHPK3PXP")), QStringLiteral("JBSW Y3DP EHPK 3PXP"));

    // 长主机名把矩阵推到 Version 7+（>=45×45），仍能编码且在 176×176 内绘制出白底黑码
    const QString longHost(80, u'A');
    const QString longUri =
        QStringLiteral("otpauth://totp/AshDesk:%1?secret=JBSWY3DPEHPK3PXPJBSWY3DPEHPK3PXP&issuer=AshDesk").arg(longHost);
    ASSERT_TRUE(qr.setText(longUri));
    EXPECT_GE(qr.moduleCount(), 45);
    const QImage rendered = qr.grab().toImage().convertToFormat(QImage::Format_ARGB32);
    ASSERT_EQ(rendered.size(), QSize(176, 176));
    // 静区内边角（(5, 5) 位于 10 px 静区内部，避开圆角边框）应为纯白，画布内必有深色模块 (#111111)
    EXPECT_EQ(rendered.pixelColor(6, 6), QColor(Qt::white));
    int darkPixels = 0;
    for (int y = 10; y < 166; ++y) {
        for (int x = 10; x < 166; ++x) {
            if (rendered.pixelColor(x, y) == QColor(0x11, 0x11, 0x11)) ++darkPixels;
        }
    }
    EXPECT_GT(darkPixels, 500);
}

TEST(DesktopTotp, ReplaceFileAtomicallySucceedsAndKeepsSourceOnFailure) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString pending = dir.filePath("totp.pending.dpapi");
    const QString live = dir.filePath("totp.dpapi");
    {
        QFile f(live);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("old-secret");
    }
    {
        QFile f(pending);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("new-secret");
    }
    QString err;
    ASSERT_TRUE(ashdesk::replaceFileAtomically(pending, live, &err)) << err.toStdString();
    EXPECT_FALSE(QFileInfo::exists(pending));
    {
        QFile f(live);
        ASSERT_TRUE(f.open(QIODevice::ReadOnly));
        EXPECT_EQ(f.readAll(), QByteArray("new-secret"));
    }

    // 目标被同名非空目录占坑时，原子替换必须失败并保留 .pending 源文件
    const QString blockedDir = dir.filePath("blocked.dpapi");
    ASSERT_TRUE(QDir(dir.path()).mkdir("blocked.dpapi"));
    {
        QFile marker(QDir(blockedDir).filePath("keep"));
        ASSERT_TRUE(marker.open(QIODevice::WriteOnly));
        marker.write("x");
    }
    {
        QFile f(pending);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("retry-secret");
    }
    err.clear();
    EXPECT_FALSE(ashdesk::replaceFileAtomically(pending, blockedDir, &err));
    EXPECT_FALSE(err.isEmpty());
    EXPECT_TRUE(QFileInfo::exists(pending));
}

TEST(DesktopTotp, SetupModalProtectsExistingKeyAndKeepsDialogOpenWhenSaveFails) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    const QString dataDir = cores.directory.filePath("data");
    ashdesk::MainWindow window(settings, cores.directory.path(), dataDir);
    window.show();
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav3")->click();

    auto *setupBtn = control<QPushButton>(window, "totpSetup");
    auto *replaceDlg = control<QWidget>(window, "totpReplaceConfirm");
    auto *totpDlg = control<QWidget>(window, "totpDialog");
    auto *msg = control<QLabel>(window, "message");
    const QString livePath = QDir(dataDir).filePath("totp.dpapi");
    const QString pendingPath = QDir(dataDir).filePath("totp.pending.dpapi");

    // 1. 首次无 totp.dpapi：显示「生成密钥…」，直接开二维码弹窗（不弹替换确认）
    EXPECT_EQ(setupBtn->text(), QStringLiteral("生成密钥…"));
    setupBtn->click();
    ASSERT_TRUE(waitUntil([&] { return !totpDlg->isHidden(); }));
    EXPECT_TRUE(replaceDlg->isHidden());
    auto *qr = control<ashdesk::QrCodeWidget>(*totpDlg, "totpQr");
    EXPECT_TRUE(qr->isVisible());
    EXPECT_EQ(qr->size(), QSize(176, 176));
    EXPECT_GT(qr->moduleCount(), 20);
    EXPECT_EQ(control<QLabel>(*totpDlg, "totpSecret")->text(),
              QStringLiteral("JBSW Y3DP EHPK 3PXP JBSW Y3DP EHPK 3PXP"));
    auto *copyBtn = control<QPushButton>(*totpDlg, "copyTotp");
    copyBtn->click();
    EXPECT_EQ(QGuiApplication::clipboard()->text(), QStringLiteral("JBSWY3DPEHPK3PXPJBSWY3DPEHPK3PXP"));
    EXPECT_EQ(copyBtn->text(), QStringLiteral("已复制"));
    EXPECT_TRUE(QFileInfo::exists(pendingPath));
    EXPECT_FALSE(QFileInfo::exists(livePath));

    // 2. 点「取消」：删掉 .pending，正式 totp.dpapi 未生成
    control<QPushButton>(*totpDlg, "cancelTotpKey")->click();
    EXPECT_TRUE(totpDlg->isHidden());
    EXPECT_FALSE(QFileInfo::exists(pendingPath));
    EXPECT_FALSE(QFileInfo::exists(livePath));
    EXPECT_EQ(setupBtn->text(), QStringLiteral("生成密钥…"));

    // 3. 模拟替换失败（打开弹窗后在目标位置放同名非空目录）：点「完成」不关窗、保留 .pending、报红字、按钮不变
    setupBtn->click();
    ASSERT_TRUE(waitUntil([&] { return !totpDlg->isHidden(); }));
    ASSERT_TRUE(QDir(dataDir).mkdir("totp.dpapi"));
    {
        QFile lockMarker(QDir(livePath).filePath("busy"));
        ASSERT_TRUE(lockMarker.open(QIODevice::WriteOnly));
        lockMarker.write("lock");
    }
    control<QPushButton>(*totpDlg, "finishTotpKey")->click();
    EXPECT_FALSE(totpDlg->isHidden());
    EXPECT_TRUE(QFileInfo::exists(pendingPath));
    EXPECT_EQ(control<QLabel>(*totpDlg, "totpError")->text(), QStringLiteral("二次验证密钥没能保存，原因见日志"));
    EXPECT_EQ(msg->text(), QStringLiteral("二次验证密钥没能保存，原因见日志"));
    EXPECT_EQ(setupBtn->text(), QStringLiteral("生成密钥…"));

    // 清理占坑目录后再点「完成」：原子落盘成功，按钮变为「换新密钥…」
    ASSERT_TRUE(QDir(livePath).removeRecursively());
    control<QPushButton>(*totpDlg, "finishTotpKey")->click();
    EXPECT_TRUE(totpDlg->isHidden());
    EXPECT_FALSE(QFileInfo::exists(pendingPath));
    EXPECT_TRUE(QFileInfo::exists(livePath));
    EXPECT_EQ(setupBtn->text(), QStringLiteral("换新密钥…"));
    EXPECT_EQ(msg->text(), QStringLiteral("二次验证密钥已更新"));

    // 4. 已有 totp.dpapi：写自定义旧内容，再点「换新密钥…」先弹替换确认；确认后进入二维码窗再按 Esc，原文件一字未变
    {
        QFile f(livePath);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("original-key-bytes");
    }
    cores.write("totp-store-content.txt", "brand-new-key-bytes");
    setupBtn->click();
    ASSERT_FALSE(replaceDlg->isHidden());
    EXPECT_TRUE(totpDlg->isHidden());
    control<QPushButton>(*replaceDlg, "confirmTotpReplace")->click();
    ASSERT_TRUE(waitUntil([&] { return !totpDlg->isHidden(); }));
    QTest::keyClick(&window, Qt::Key_Escape);
    EXPECT_TRUE(totpDlg->isHidden());
    EXPECT_FALSE(QFileInfo::exists(pendingPath));
    {
        QFile f(livePath);
        ASSERT_TRUE(f.open(QIODevice::ReadOnly));
        EXPECT_EQ(f.readAll(), QByteArray("original-key-bytes"));
    }
    if (auto *host = window.findChild<ashdesk::CoreProcess *>("hostCore"); host && host->busy()) {
        control<ashdesk::CoreProcess>(window, "hostCore")->stop();
        ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    }
    window.close();
}

TEST(DesktopTotp, FirstKeyGenerationBringsHostOnlineWithTotpSessionAndOfflineResetFallback) {
    // 1. 无 totp.dpapi 时先把二次验证设为“配对和每次会话”：尝试启动主机被拦，生成并点「完成」后自动拉起带 --totp session 的主机
    {
        const FakeCores cores;
        QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
        const QString dataDir = cores.directory.filePath("data");
        ashdesk::MainWindow window(settings, cores.directory.path(), dataDir);
        window.show();
        control<QPushButton>(window, "nav3")->click();
        control<QPushButton>(window, "advNav3")->click();
        control<QComboBox>(window, "totp")->setCurrentIndex(2);
        control<QPushButton>(window, "startHost")->click();
        EXPECT_TRUE(cores.calls().isEmpty());
        EXPECT_EQ(control<QLabel>(window, "message")->text(), QStringLiteral("请先在高级设置 → 安全中生成二次验证密钥。"));

        control<QPushButton>(window, "totpSetup")->click();
        auto *totpDlg = control<QWidget>(window, "totpDialog");
        ASSERT_TRUE(waitUntil([&] { return !totpDlg->isHidden(); }));
        control<QPushButton>(*totpDlg, "finishTotpKey")->click();
        EXPECT_TRUE(totpDlg->isHidden());
        EXPECT_TRUE(QFileInfo::exists(QDir(dataDir).filePath("totp.dpapi")));
        auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
        ASSERT_TRUE(waitUntil([&] { return host->busy() && cores.calls().size() >= 2; }));
        EXPECT_TRUE(cores.calls().constLast().contains("--totp session"));
        ASSERT_TRUE(waitUntil([&] {
            return ashdesk::MainWindowTestAccess::hostLogText(window).contains("command totp-reset");
        }));

        host->stop();
        ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
        window.close();
    }

    // 2. 关掉设备代码连接（goOnline 不拉起后台主机）：点「完成」走离线 --totp-reset，ok=0 时按设计提示错误与英文译文
    {
        const FakeCores cores;
        cores.write("totp-reset.txt", "@ui totp-reset ok=0\n");
        QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
        const QString dataDir = cores.directory.filePath("data");
        ashdesk::MainWindow window(settings, cores.directory.path(), dataDir);
        window.show();
        control<QPushButton>(window, "nav3")->click();
        control<QPushButton>(window, "advNav3")->click();
        control<QCheckBox>(window, "numberHost")->setChecked(false);
        control<QPushButton>(window, "totpSetup")->click();
        auto *totpDlg = control<QWidget>(window, "totpDialog");
        ASSERT_TRUE(waitUntil([&] { return !totpDlg->isHidden(); }));
        control<QPushButton>(*totpDlg, "finishTotpKey")->click();
        EXPECT_FALSE(control<ashdesk::CoreProcess>(window, "hostCore")->busy());
        ASSERT_TRUE(waitUntil([&] {
            const QStringList calls = cores.calls();
            return std::any_of(calls.cbegin(), calls.cend(), [](const QString &call) {
                return call.contains("--totp-reset");
            });
        }));
        ASSERT_TRUE(waitUntil([&] {
            return control<QLabel>(window, "message")->text() ==
                   QStringLiteral("已换用新密钥，但旧设备的免二次验证标记没能写盘");
        }));
        struct ChineseRestore {
            ~ChineseRestore() { ashdesk::useLanguage(1); }
        } restore;
        ashdesk::useLanguage(2);
        EXPECT_EQ(QCoreApplication::translate("ashdesk::MainWindow", "已换用新密钥，但旧设备的免二次验证标记没能写盘"),
                  QStringLiteral("Switched to the new key, but the skip-two-step setting for old devices could not be saved"));
        window.close();
    }
}

TEST(DesktopTotp, KeyRotationCancelsWithoutResetAndConfirmsWithResetAndParsesSkipTotp) {
    const FakeCores cores;
    const QString dataDir = cores.directory.filePath("data");
    ASSERT_TRUE(QDir().mkpath(dataDir));
    const QString livePath = QDir(dataDir).filePath("totp.dpapi");
    {
        QFile f(livePath);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("initial-totp-key");
    }

    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    settings.setValue("security/totp", 2);
    ashdesk::MainWindow window(settings, cores.directory.path(), dataDir);
    window.show();
    control<QPushButton>(window, "startHost")->click();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    ASSERT_TRUE(waitUntil([&] { return host->busy() && !cores.calls().isEmpty(); }));
    EXPECT_TRUE(cores.calls().constFirst().contains("--totp session"));

    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav3")->click();
    auto *setupBtn = control<QPushButton>(window, "totpSetup");
    auto *replaceDlg = control<QWidget>(window, "totpReplaceConfirm");
    auto *totpDlg = control<QWidget>(window, "totpDialog");
    EXPECT_EQ(setupBtn->text(), QStringLiteral("换新密钥…"));

    // 1. 换新密钥点「取消」：仅删 .pending，绝不发 totp-reset，也不重启主机
    setupBtn->click();
    ASSERT_FALSE(replaceDlg->isHidden());
    control<QPushButton>(*replaceDlg, "confirmTotpReplace")->click();
    ASSERT_TRUE(waitUntil([&] { return !totpDlg->isHidden(); }));
    control<QPushButton>(*totpDlg, "cancelTotpKey")->click();
    EXPECT_TRUE(totpDlg->isHidden());
    QTest::qWait(50);
    EXPECT_FALSE(ashdesk::MainWindowTestAccess::hostLogText(window).contains("command totp-reset"));
    EXPECT_EQ(cores.calls().count(cores.calls().constFirst()), 1);

    // 2. 再次换新密钥点「完成」：向运行中主机发送 totp-reset
    setupBtn->click();
    ASSERT_FALSE(replaceDlg->isHidden());
    control<QPushButton>(*replaceDlg, "confirmTotpReplace")->click();
    ASSERT_TRUE(waitUntil([&] { return !totpDlg->isHidden(); }));
    control<QPushButton>(*totpDlg, "finishTotpKey")->click();
    EXPECT_TRUE(totpDlg->isHidden());
    ASSERT_TRUE(waitUntil([&] {
        return ashdesk::MainWindowTestAccess::hostLogText(window).contains("command totp-reset");
    }));

    // 3. 解析 @ui device skip_totp=0|1，并在收到 @ui totp-reset ok=1 且设备页可见时刷新列表
    control<QPushButton>(window, "nav1")->click();
    host->consume("@ui device id=00112233445566778899aabbccddeeff name=Laptop perms=control,files paired=1762000000 temp=0 skip_totp=1\n"
                  "@ui devices n=1\n");
    ASSERT_TRUE(waitUntil([&] {
        const auto *rec = ashdesk::MainWindowTestAccess::deviceBook(window).findByPairedId(
            QStringLiteral("00112233445566778899aabbccddeeff"));
        return rec && rec->paired && rec->paired->skipTotp;
    }));
    cores.write("devices.txt", "@ui device id=00112233445566778899aabbccddeeff name=Laptop perms=control,files paired=1762000000 temp=0 skip_totp=0\n");
    host->consume("@ui totp-reset ok=1\n");
    ASSERT_TRUE(waitUntil([&] {
        const auto *rec = ashdesk::MainWindowTestAccess::deviceBook(window).findByPairedId(
            QStringLiteral("00112233445566778899aabbccddeeff"));
        return rec && rec->paired && !rec->paired->skipTotp;
    }));

    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopPairing, PairActionsRestartTheHostAndShowTheCodeUntilPairingEnds) {
    ashdesk::DesktopOptions options;
    EXPECT_FALSE(ashdesk::hostArguments(options).join(' ').contains("--pair"));
    EXPECT_TRUE(ashdesk::hostArguments(options, ashdesk::Pairing::Device).contains("--pair"));
    EXPECT_TRUE(ashdesk::hostArguments(options, ashdesk::Pairing::Temporary).contains("--pair-temp"));

    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav0")->click();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    CoreOutput hostOutput(host);
    auto *status = control<QLabel>(window, "hostStatus");
    auto *pairDlg = control<QWidget>(window, "pairingDialog");
    const auto listening = [&] { return status->text() == QStringLiteral("主机运行中"); };
    EXPECT_TRUE(pairDlg->isHidden());
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil(listening));
    EXPECT_TRUE(pairDlg->isHidden());

    control<QPushButton>(window, "openPairing")->click();
    auto *code = control<QLabel>(*pairDlg, "showPairCode");
    auto *ring = control<ashdesk::CountdownRingWidget>(*pairDlg, "countdownRing");
    ASSERT_TRUE(waitUntil([&] { return pairDlg->isVisible() && code->text() == "135 792"; }));
    EXPECT_FALSE(control<QCheckBox>(*pairDlg, "pairOnlyOnce")->isChecked());
    const QString left = ring->timeText();
    EXPECT_TRUE(left == "10:00" || left == "9:59") << left.toStdString();
    EXPECT_EQ(cores.calls().size(), 1);
    EXPECT_TRUE(hostOutput.text().contains("command pair open"));
    host->consume(QStringLiteral("@ui phase=stream peer=192.0.2.7:50000 name=书房\\s笔记本 perms=control,files,clipboard\n"
                                 "@ui stats fps=60 mbps=35.29 rtt_ms=0.2 loss=0.0 path=direct enc=1 cap=1 "
                                 "perms=control,files,clipboard curtain=0 blocked=0\n")
                      .toUtf8());
    EXPECT_TRUE(pairDlg->isVisible());
    snapshot(window, "host-pairing");
    host->consume("@ui phase=listening\n");
    host->consume(QStringLiteral("@ui pair done name=书房\\s笔记本 addr=192.0.2.7:44100 id=0011aabbccddeeff0011223344556677 "
                                 "perms=control,clipboard,audio temp=0\n")
                      .toUtf8());
    EXPECT_EQ(control<QLabel>(window, "message")->text(), QStringLiteral("已配对：书房 笔记本"));
    EXPECT_FALSE(control<QWidget>(*pairDlg, "showPairSuccess")->isHidden());
    control<QPushButton>(*pairDlg, "showPairDone")->click();
    EXPECT_TRUE(pairDlg->isHidden());

    control<QPushButton>(window, "openPairing")->click();
    ASSERT_TRUE(waitUntil([&] { return pairDlg->isVisible() && code->text() == "135 792"; }));
    control<QCheckBox>(*pairDlg, "pairOnlyOnce")->click();
    ASSERT_TRUE(waitUntil([&] { return code->text() == "246 801" && control<QCheckBox>(*pairDlg, "pairOnlyOnce")->isChecked(); }));
    // DS-18：到期后弹窗不收起，等候自动换新码
    host->consume("@ui pair closed reason=expired\n");
    EXPECT_TRUE(pairDlg->isVisible());
    EXPECT_EQ(ring->timeText(), "0:00");
    control<QPushButton>(*pairDlg, "closePairing")->click();
    EXPECT_TRUE(pairDlg->isHidden());

    // 被控中直接打开配对弹窗不中断当前会话、不重启主机
    host->consume("@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control\n");
    control<QPushButton>(window, "openPairing")->click();
    ASSERT_TRUE(waitUntil([&] { return pairDlg->isVisible() && code->text() == "135 792"; }));
    EXPECT_TRUE(host->busy());
    EXPECT_EQ(cores.calls().size(), 1);
    control<QPushButton>(*pairDlg, "closePairing")->click();
    EXPECT_TRUE(pairDlg->isHidden());

    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

// 号码连接（号码连接设计 N3）
TEST(DesktopNumber, NumbersAndPasswordsAreRecognisedWithSeparatorsAndFullWidthDigits) {
    QString number;
    EXPECT_EQ(ashdesk::parseNumber("123456789", number), 1);
    EXPECT_EQ(number, "123456789");
    EXPECT_EQ(ashdesk::parseNumber(" 987 654-321 ", number), 1);
    EXPECT_EQ(number, "987654321");
    EXPECT_EQ(ashdesk::parseNumber(QStringLiteral("１２３ ４５６ ７８９"), number), 1);
    EXPECT_EQ(number, "123456789");
    number = "keep";
    for (const char *wrong : {"12345678", "1234567890", "023456789", "44100"}) {
        EXPECT_EQ(ashdesk::parseNumber(wrong, number), -1) << wrong;
        EXPECT_EQ(number, "keep");
    }
    for (const char *address : {"192.168.1.23", "host-01", "pc1", "", " - ", "123456789:44100", "[::1]"}) {
        EXPECT_EQ(ashdesk::parseNumber(address, number), 0) << address;
    }
    EXPECT_EQ(ashdesk::groupDigits("123456789"), "123 456 789");
    EXPECT_EQ(ashdesk::groupDigits("482917"), "482 917");
    EXPECT_EQ(ashdesk::groupDigits("12345678"), "1234 5678");
    EXPECT_EQ(ashdesk::groupDigits("4829173560"), "4829 1735 60");
    EXPECT_EQ(ashdesk::groupDigits(""), "");
    EXPECT_TRUE(ashdesk::isTempPasswordDigits(6));
    EXPECT_TRUE(ashdesk::isTempPasswordDigits(8));
    EXPECT_TRUE(ashdesk::isTempPasswordDigits(10));
    EXPECT_FALSE(ashdesk::isTempPasswordDigits(7));
    EXPECT_FALSE(ashdesk::isTempPasswordDigits(9));
    EXPECT_EQ(ashdesk::parsePassword("482 917"), "482917");
    EXPECT_EQ(ashdesk::parsePassword(QStringLiteral("４８２-９１７")), "482917");
    EXPECT_EQ(ashdesk::parsePassword("1234 5678"), "12345678");
    EXPECT_EQ(ashdesk::parsePassword(QStringLiteral("１２３４-５６７８")), "12345678");
    EXPECT_EQ(ashdesk::parsePassword("4829 1735 60"), "4829173560");
    EXPECT_EQ(ashdesk::parsePassword(QStringLiteral("４８２９-１７３５-６０")), "4829173560");
    // 固定密码（N4）：只去掉首尾空白，其余原样。规则同核心的 adp_password_kind：8–64 个可打印 ASCII 字符，
    // 不能只有数字、空格、连字符
    constexpr qsizetype kFixedMax = 64;
    EXPECT_EQ(ashdesk::parsePassword("  Summer-2026\t"), "Summer-2026");
    EXPECT_EQ(ashdesk::parsePassword("1234 567a"), "1234 567a");
    EXPECT_EQ(ashdesk::parsePassword("pass~!@#"), "pass~!@#");
    EXPECT_EQ(ashdesk::parsePassword(QString(kFixedMax, u'x')), QString(kFixedMax, u'x'));
    const QStringList wrongPasswords{"1234567",    "123456789",      "",          "abcdefg",   "1234-5678-9", "12 34 56 78 90 12",
                                     "tab\tinside", QString(kFixedMax + 1, u'x'), QStringLiteral("密码password"),
                                     QStringLiteral("１２３４abcd"), QStringLiteral("pässword1")};
    for (const QString &wrong : wrongPasswords) {
        EXPECT_TRUE(ashdesk::parsePassword(wrong).isEmpty()) << wrong.toStdString();
    }
    EXPECT_EQ(ashdesk::parsePassword(QStringLiteral("12 34 56 78 90")), QStringLiteral("1234567890"));
    // 设固定密码时不认 6 / 8 / 10 位纯数字（那是临时密码的格式），也不替用户去掉空格
    for (const char *fixed : {"Summer-2026", "a b c d e", "abcdefgh"}) {
        EXPECT_TRUE(ashdesk::validFixedPassword(fixed)) << fixed;
    }
    for (const char *weak : {"123456", "12345678", "1234567890", " Summer-2026", "Summer-2026 ", "abcdefg", "1234-5678 9", ""}) {
        EXPECT_FALSE(ashdesk::validFixedPassword(weak)) << weak;
    }
    // 号码和密码写在一起（对方复制过来的）：夹着文字、标点、全角数字都认，前 9 位是号码、后 6 / 8 / 10 位是密码
    for (const QString &both : {QStringLiteral("123 456 789 1234 5678"), QStringLiteral("号码 123 456 789，密码 1234 5678"),
                                QStringLiteral("Number 123-456-789, password 1234-5678"), QStringLiteral("１２３４５６７８９１２３４５６７８")}) {
        ashdesk::NumberTarget target;
        EXPECT_TRUE(ashdesk::parseNumberTarget(both, target)) << both.toStdString();
        EXPECT_EQ(target.number, "123456789");
        EXPECT_EQ(target.password, "12345678");
    }
    {
        ashdesk::NumberTarget target6;
        EXPECT_TRUE(ashdesk::parseNumberTarget(QStringLiteral("设备代码 123 456 789，密码 482 917"), target6));
        EXPECT_EQ(target6.number, "123456789");
        EXPECT_EQ(target6.password, "482917");
        ashdesk::NumberTarget target10;
        EXPECT_TRUE(ashdesk::parseNumberTarget(QStringLiteral("设备代码 123 456 789，密码 4829 1735 60"), target10));
        EXPECT_EQ(target10.number, "123456789");
        EXPECT_EQ(target10.password, "4829173560");
    }
    // 不是 15 / 17 / 19 位、号码以 0 开头、带着地址里才有的字符：不当成“号码 + 密码”，原样留给后面按号码或地址去认
    for (const char *other : {"123456789", "123 456 789 1234 567", "123 456 789 1234 56789", "123 456 789 1234 5678 901",
                              "023 456 789 1234 5678", "", "1234567.8912345678", "123456789@12345678",
                              "[1234:5678:9123::4567]:8", "http://12345678912345678/"}) {
        ashdesk::NumberTarget target{"keep", "keep"};
        EXPECT_FALSE(ashdesk::parseNumberTarget(other, target)) << other;
        EXPECT_EQ(target.number, "keep");
        EXPECT_EQ(target.password, "keep");
    }
}

TEST(DesktopNumber, HostRegistersItsNumberAndTheClientConnectsByNumberWithoutASharedKey) {
    ashdesk::DesktopOptions options;
    const QString builtin = ashdesk::signalServer(options);
    EXPECT_FALSE(builtin.isEmpty());
    // 默认：登记号码、开连接密码；数据目录里没存过共享密钥就不带 --psk-stored（带了核心起不来）
    const QStringList host = ashdesk::hostArguments(options, ashdesk::Pairing::None, {false, "C:/data/number.txt"});
    EXPECT_EQ(host[host.indexOf("--rendezvous") + 1], builtin);
    EXPECT_EQ(host[host.indexOf("--number-file") + 1], "C:/data/number.txt");
    EXPECT_TRUE(host.contains("--number"));
    EXPECT_TRUE(host.contains("--password"));
    EXPECT_FALSE(host.contains("--psk-stored"));
    EXPECT_EQ(host[host.indexOf("--takeover-confirm") + 1], "never");   // 11-26：凭据对了就直接连，不在本机问
    EXPECT_TRUE(ashdesk::hostArguments(options, ashdesk::Pairing::None, {true, {}}).contains("--psk-stored"));
    EXPECT_FALSE(ashdesk::hostArguments(options, ashdesk::Pairing::None, {true, {}}).contains("--number-file"));
    // 配对窗口和连接密码核心只许开一个
    const QStringList pairing = ashdesk::hostArguments(options, ashdesk::Pairing::Temporary, {false, {}});
    EXPECT_TRUE(pairing.contains("--pair-temp"));
    EXPECT_TRUE(pairing.contains("--number"));
    EXPECT_FALSE(pairing.contains("--password"));
    options.confirm = 1;
    const QStringList attended = ashdesk::hostArguments(options);
    EXPECT_EQ(attended[attended.indexOf("--takeover-confirm") + 1], "attended");
    options.confirm = 2;
    options.rendezvous = " signal.example:44200 ";
    const QStringList asking = ashdesk::hostArguments(options);
    EXPECT_EQ(asking[asking.indexOf("--takeover-confirm") + 1], "always");
    EXPECT_EQ(asking[asking.indexOf("--rendezvous") + 1], "signal.example:44200");

    options.viewOnly = true;
    // 密码不进参数表：只告诉核心“密码从 stdin 来”（--password -）
    const QStringList client = ashdesk::numberArguments({"123456789", "12345678"}, options);
    EXPECT_EQ(client.mid(0, 5), (QStringList{"--connect", "123456789@signal.example:44200", "--password", "-", "--ui-control"}));
    EXPECT_TRUE(client.contains("--no-input"));
    for (const char *absent : {"--host", "--port", "--psk-stored", "--psk-file", "--totp", "12345678"}) {
        EXPECT_FALSE(client.contains(absent)) << absent;
    }
    // 不知道密码：不带 --password，对方记得这台设备才连得上
    const QStringList trial = ashdesk::numberArguments({"123456789", {}}, options);
    EXPECT_EQ(trial.mid(0, 3), (QStringList{"--connect", "123456789@signal.example:44200", "--ui-control"}));
    EXPECT_FALSE(trial.contains("--password"));
    EXPECT_TRUE(trial.contains("--no-input"));

    // 号码连接关掉：和原来一样只听端口、要共享密钥
    options.numberHost = false;
    const QStringList plain = ashdesk::hostArguments(options, ashdesk::Pairing::None, {false, "C:/data/number.txt"});
    for (const char *absent : {"--rendezvous", "--number", "--number-file", "--password"}) {
        EXPECT_FALSE(plain.contains(absent)) << absent;
    }
    EXPECT_TRUE(plain.contains("--psk-stored"));
}

// 按地址连、没存过共享密钥（docs/CrossDesk借鉴设计.md CD10）：按号码认。先不带密码试连，对方要密码就在原地问，
// 问到了带着密码再连；密码不进命令行。存过共享密钥的照旧用它（DesktopTotp、DesktopLanguage 里的 --host … --ui-control）
// 身份的导出、导入（docs/CrossDesk借鉴设计.md CD13）交给客户端核心：口令不在参数里；主机跑着时不让导入
// （它会拿内存里的旧设备表盖回去），点了直接说明，不弹文件框
TEST(DesktopIdentity, ArgumentsCarryNoPassphraseAndImportWaitsForTheHostToStop) {
    const QStringList out = ashdesk::identityArguments(true, "C:/x/me.ashid", "C:/data");
    EXPECT_EQ(out, (QStringList{"--identity-export", QDir::toNativeSeparators("C:/x/me.ashid"), "--identity-dir",
                                QDir::toNativeSeparators("C:/data"), "--ui-control"}));
    EXPECT_EQ(ashdesk::identityArguments(false, "me.ashid", "d").first(), "--identity-import");

    // 1. 系统服务运行中：提示卸载系统服务，不打开文件框也不触发导入
#ifdef Q_OS_WIN
    {
        const FakeCores cores;
        QLocalServer service;
        const QString svcName = QStringLiteral("AshDeskSvcId%1").arg(QCoreApplication::applicationPid());
        QLocalServer::removeServer(svcName + QStringLiteral(".ui"));
        ASSERT_TRUE(service.listen(svcName + QStringLiteral(".ui")));
        QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
        settings.setValue("serviceName", svcName);
        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        window.show();
        ASSERT_TRUE(waitUntil([&] { return service.hasPendingConnections(); }));
        QLocalSocket *pipe = service.nextPendingConnection();
        pipe->write("@ui service agent=4242\n");
        auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
        ASSERT_TRUE(waitUntil([&] { return host->attached(); }));
        bool pickerCalled = false;
        ashdesk::MainWindowTestAccess::setIdentityFilePicker(window, [&](bool) {
            pickerCalled = true;
            return cores.directory.filePath("unused.adid");
        });
        control<QPushButton>(window, "nav3")->click();
        control<QPushButton>(window, "advNav3")->click();
        control<QPushButton>(window, "identityImport")->click();
        EXPECT_EQ(control<QLabel>(window, "message")->text(),
                  QStringLiteral("系统服务正在运行主机，请先卸载系统服务再导入身份"));
        EXPECT_FALSE(pickerCalled);
        service.close();
        pipe->disconnectFromServer();
        window.close();
    }
#endif

    // 2. 用户态主机运行中（P-UIH1-2 选 A）：活跃会话先弹窗确认；确认后选文件输口令 → 自动停主机 → --identity-import → 自动 goOnline()
    {
        const FakeCores cores;
        cores.write("identity-pass.txt", "correct-horse");
        const QString importFile = cores.directory.filePath("ashdesk-identity.adid");
        QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        window.show();
        ashdesk::MainWindowTestAccess::setIdentityFilePicker(window, [importFile](bool) { return importFile; });

        auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
        control<QPushButton>(window, "startHost")->click();
        ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
        const int callsBefore = static_cast<int>(cores.calls().size());

        // 活跃被控会话中取消确认：不停止主机、不开文件框
        host->consume("@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control\n");
        ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text().startsWith(QStringLiteral("被控中")); }));
        auto *import = control<QPushButton>(window, "identityImport");
        EXPECT_EQ(import->accessibleName(), QStringLiteral("导入身份"));
        QTimer::singleShot(0, &window, [] {
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            ASSERT_NE(dialog, nullptr);
            EXPECT_TRUE(dialog->text().contains(QStringLiteral("导入身份会结束当前会话并重启主机")));
            dialog->button(QMessageBox::Cancel)->click();
        });
        control<QPushButton>(window, "nav3")->click();
        control<QPushButton>(window, "advNav3")->click();
        import->click();
        EXPECT_TRUE(host->busy());
        EXPECT_EQ(static_cast<int>(cores.calls().size()), callsBefore);

        // 确认导入：弹密码框并输入口令 -> 自动停主机 -> 跑 --identity-import -> 自动 goOnline() 重起主机
        QTimer::singleShot(0, &window, [] {
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            ASSERT_NE(dialog, nullptr);
            dialog->button(QMessageBox::Yes)->click();
        });
        import->click();
        auto *importDlg = control<QWidget>(window, "importIdentityDialog");
        ASSERT_FALSE(importDlg->isHidden());
        control<QLineEdit>(*importDlg, "passphrase")->setText(QStringLiteral("correct-horse"));
        control<QPushButton>(*importDlg, "confirmImport")->click();
        ASSERT_TRUE(waitUntil([&] {
            return importDlg->isHidden() &&
                   control<QLabel>(window, "message")->text() == QStringLiteral("身份已导入（3 个文件），原来的改名留底") &&
                   host->busy() &&
                   control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中") &&
                   !cores.calls().filter(QRegularExpression(QStringLiteral("--identity-import"))).isEmpty() &&
                   cores.calls().size() >= callsBefore + 2;
        }));
        host->stop();
        ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
        window.close();
    }
}

TEST(DesktopIdentity, ExportValidationAndImportWrongPassphraseRetryInPlace) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    const QString exportFile = cores.directory.filePath("backup.ashid");
    const QString importFile = cores.directory.filePath("ashdesk-identity.adid");
    ashdesk::MainWindowTestAccess::setIdentityFilePicker(
        window, [exportFile, importFile](bool out) { return out ? exportFile : importFile; });

    // 1. 导出弹窗：7 字节报错、不一致报错、合格口令经 stdin 传给核心并清空输入框
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav3")->click();
    control<QPushButton>(window, "identityExport")->click();
    auto *exportDlg = control<QWidget>(window, "exportIdentityDialog");
    ASSERT_FALSE(exportDlg->isHidden());
    auto *p1 = control<QLineEdit>(*exportDlg, "passphrase");
    auto *p2 = control<QLineEdit>(*exportDlg, "passphraseAgain");
    auto *pErr = control<QLabel>(*exportDlg, "passphraseError");
    auto *goExport = control<QPushButton>(*exportDlg, "confirmExport");
    EXPECT_FALSE(goExport->isEnabled());
    p1->setText("1234567");
    EXPECT_EQ(pErr->text(), QStringLiteral("口令至少 8 个字符"));
    EXPECT_FALSE(goExport->isEnabled());
    p1->setText("correct-horse");
    p2->setText("wrong-horse");
    EXPECT_EQ(pErr->text(), QStringLiteral("两次输入不一致"));
    EXPECT_FALSE(goExport->isEnabled());
    p2->setText("correct-horse");
    EXPECT_TRUE(pErr->text().isEmpty());
    EXPECT_TRUE(goExport->isEnabled());
    goExport->click();
    EXPECT_TRUE(exportDlg->isHidden());
    EXPECT_TRUE(p1->text().isEmpty());
    EXPECT_TRUE(p2->text().isEmpty());
    ASSERT_TRUE(waitUntil([&] {
        return control<QLabel>(window, "message")->text().contains(QStringLiteral("身份已导出（3 个文件）"));
    }));

    // 2. 导入弹窗：展示文件名，错口令不关窗原位报错，改对口令重试后关闭并报成功
    cores.write("identity-pass.txt", "correct-horse");
    control<QPushButton>(window, "identityImport")->click();
    auto *importDlg = control<QWidget>(window, "importIdentityDialog");
    ASSERT_FALSE(importDlg->isHidden());
    EXPECT_EQ(control<QLabel>(*importDlg, "importFileLabel")->text(), QStringLiteral("ashdesk-identity.adid"));
    auto *impPass = control<QLineEdit>(*importDlg, "passphrase");
    auto *impErr = control<QLabel>(*importDlg, "importError");
    auto *goImport = control<QPushButton>(*importDlg, "confirmImport");
    impPass->setText("wrong-pass");
    goImport->click();
    ASSERT_TRUE(waitUntil([&] { return impErr->isVisible(); }));
    EXPECT_FALSE(importDlg->isHidden());
    EXPECT_EQ(impErr->text(), QStringLiteral("身份没能导入：口令不对，或者文件被改过"));
    EXPECT_TRUE(impPass->property("invalid").toBool());

    impPass->setText("correct-horse");
    EXPECT_FALSE(impPass->property("invalid").toBool());
    goImport->click();
    ASSERT_TRUE(waitUntil([&] { return importDlg->isHidden(); }));
    EXPECT_TRUE(impPass->text().isEmpty());
    EXPECT_EQ(control<QLabel>(window, "message")->text(), QStringLiteral("身份已导入（3 个文件），原来的改名留底"));
    window.close();
}

TEST(DesktopSettings, SharedKeySourceDisablesKeyFileWhenStoredIsSelected) {
    QTemporaryDir dir;
    const QString ini = dir.filePath("desktop.ini");
    {
        QSettings settings(ini, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, dir.path());
        window.show();
        control<QPushButton>(window, "nav3")->click();
        control<QPushButton>(window, "advNav3")->click();
        auto *stored = control<QPushButton>(window, "credStored");
        auto *file = control<QPushButton>(window, "credFile");
        auto *keyFile = control<QLineEdit>(window, "keyFile");
        auto *browse = control<QPushButton>(window, "browseKey");
        EXPECT_TRUE(stored->isChecked());
        EXPECT_FALSE(file->isChecked());
        EXPECT_FALSE(keyFile->isEnabled());
        EXPECT_FALSE(browse->isEnabled());

        file->click();
        EXPECT_TRUE(file->isChecked());
        EXPECT_TRUE(keyFile->isEnabled());
        EXPECT_TRUE(browse->isEnabled());
        EXPECT_EQ(settings.value("security/authentication").toInt(), 1);

        stored->click();
        EXPECT_TRUE(stored->isChecked());
        EXPECT_FALSE(keyFile->isEnabled());
        EXPECT_FALSE(browse->isEnabled());
        EXPECT_EQ(settings.value("security/authentication").toInt(), 0);

        file->click();
        window.close();
    }
    QSettings restored(ini, QSettings::IniFormat);
    ashdesk::MainWindow reopened(restored, dir.path());
    EXPECT_TRUE(control<QPushButton>(reopened, "credFile")->isChecked());
    EXPECT_TRUE(control<QLineEdit>(reopened, "keyFile")->isEnabled());
    EXPECT_TRUE(control<QPushButton>(reopened, "browseKey")->isEnabled());
}

TEST(DesktopDirect, AddressWithoutStoredKeyConnectsByNumberAndAsksForThePassword) {
    const FakeCores cores;
    cores.write("password.txt", "Summer-2026");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *status = control<QLabel>(window, "clientStatus");
    int prompts = 0;
    QString target;
    QString hint;
    QTimer poller;
    QObject::connect(&poller, &QTimer::timeout, &window, [&] {
        auto *dialog = window.findChild<QWidget *>("passwordDialog");
        if (dialog == nullptr || !dialog->isVisible()) {
            return;
        }
        ++prompts;
        target = control<QLabel>(*dialog, "dialogDetail")->text();
        hint = control<QLabel>(*dialog, "passwordReasonText")->text();
        if (prompts == 3) {
            control<QPushButton>(*dialog, "cancelPassword")->click();
            return;
        }
        control<QLineEdit>(*dialog, "passwordEdit")->setText(" Summer-2026 ");
        control<QPushButton>(*dialog, "submitPassword")->click();
    });
    constexpr int kPromptPollMs = 20;
    poller.start(kPromptPollMs);
    control<QLineEdit>(window, "address")->setText("192.0.2.9:44100");
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return status->text() == QStringLiteral("已连接 · 中转"); })) << status->text().toStdString();
    EXPECT_EQ(prompts, 1);
    EXPECT_EQ(target, "192.0.2.9:44100");
    auto *home = control<ashdesk::DeviceCollectionView>(window, "homeDevices");
    ASSERT_EQ(home->itemCount(), 1);
    EXPECT_EQ(control<QLabel>(*home, "deviceName-192_0_2_9_44100")->text(), "192.0.2.9:44100");
    const QStringList calls = cores.calls();
    ASSERT_GE(calls.size(), 2);
    EXPECT_TRUE(calls[calls.size() - 2].startsWith("--host 192.0.2.9 --port 44100 --by-number --ui-control")) << calls[calls.size() - 2].toStdString();
    EXPECT_TRUE(calls.constLast().startsWith("--host 192.0.2.9 --port 44100 --by-number --password - --ui-control")) << calls.constLast().toStdString();
    EXPECT_EQ(cores.typed(), QStringList{"Summer-2026"});
    for (const QString &call : calls) {
        EXPECT_FALSE(call.contains("Summer-2026") || call.contains("--psk")) << call.toStdString();
    }
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));

    // 对方换了密码：试连要密码、给了旧的，对方说不对，带着原因再问一次；这次取消，回主页，不再连
    cores.write("wrong.txt", "@ui error=20 text=wrong\\spassword");
    cores.write("password.txt", "Winter-2026");
    control<QPushButton>(window, "nav0")->click();
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return prompts == 3 && !client->busy(); }));
    constexpr int kSettleMs = 100;                       // 取消以后没有再弹、也没有再连
    QTest::qWait(kSettleMs);
    EXPECT_EQ(prompts, 3);
    EXPECT_EQ(hint, QStringLiteral("密码不对"));
    EXPECT_TRUE(status->text().isEmpty()) << status->text().toStdString();
    EXPECT_EQ(cores.typed(), (QStringList{"Summer-2026", "Summer-2026"}));
}

TEST(DesktopNumber, HomeShowsTheHostNumberAndPasswordAndConnectingByNumberAsksForThePassword) {
    const FakeCores cores;
    cores.write("password.txt", "24681357");
    const QString server = ashdesk::signalServer({});
    cores.write("probe.txt", ("@ui probe addr=987654321@" + server + " online=1 busy=0\n").toUtf8());
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *codeLabel = control<QLabel>(window, "localCode");
    auto *number = control<QPushButton>(window, "copyNumber");
    auto *copyBoth = control<QPushButton>(window, "copyBoth");
    auto *password = control<QLabel>(window, "localPassword");
    auto *reveal = control<QPushButton>(window, "showPassword");
    auto *renew = control<QPushButton>(window, "newPassword");
    auto *numberBox = control<QWidget>(window, "localNumber");
    auto *name = control<QLabel>(window, "hostName");
    auto *numberHost = control<QCheckBox>(window, "numberHost");
    auto *message = control<QLabel>(window, "message");
    const QString masked = QStringLiteral("•••• ••••");

    // 主机没在跑：“本设备”卡片里是机器名，没有号码
    EXPECT_TRUE(numberBox->isHidden());
    EXPECT_FALSE(name->isHidden());
    control<QPushButton>(window, "nav0")->click();
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return codeLabel->text() == "123 456 789" && !password->text().isEmpty(); }));
    EXPECT_TRUE(numberHost->isEnabled());
    const QString hostCall = cores.calls().constLast();
    EXPECT_TRUE(hostCall.contains("--rendezvous " + server + " --number --number-file ")) << hostCall.toStdString();
    EXPECT_TRUE(hostCall.contains(" --password")) << hostCall.toStdString();
    EXPECT_FALSE(hostCall.contains("--psk-stored")) << hostCall.toStdString();
    control<QPushButton>(window, "nav0")->click();
    EXPECT_FALSE(numberBox->isHidden());
    EXPECT_TRUE(name->isHidden());
    // 密码默认明文；点击隐藏成掩码，更换后自动随当前显隐态刷新
    EXPECT_EQ(password->text(), "1234 5678");
    EXPECT_TRUE(reveal->isChecked());
    EXPECT_FALSE(reveal->accessibleName().isEmpty());
    EXPECT_FALSE(renew->accessibleName().isEmpty());
    EXPECT_FALSE(number->accessibleName().isEmpty());
    EXPECT_FALSE(copyBoth->accessibleName().isEmpty());
    snapshot(window, "home-number");
    reveal->click();
    EXPECT_EQ(password->text(), masked);
    renew->click();
    ASSERT_TRUE(waitUntil([&] {
        return copyBoth->property("share").toString() == QStringLiteral("设备代码 123 456 789，密码 8765 4321");
    }));
    EXPECT_EQ(password->text(), masked);
    reveal->click();
    EXPECT_EQ(password->text(), "8765 4321");
    // 仅复制代码 vs 复制设备代码和密码拆成两个按钮，不改系统剪贴板可验证两者属性与提示
    EXPECT_EQ(number->toolTip(), QStringLiteral("复制设备代码"));
    EXPECT_EQ(number->property("share").toString(), QStringLiteral("123 456 789"));
    EXPECT_EQ(copyBoth->toolTip(), QStringLiteral("复制设备代码和密码"));
    EXPECT_EQ(copyBoth->property("share").toString(), QStringLiteral("设备代码 123 456 789，密码 8765 4321"));
    ashdesk::NumberTarget shared;
    EXPECT_TRUE(ashdesk::parseNumberTarget(copyBoth->property("share").toString(), shared));
    EXPECT_EQ(shared.number, "123456789");
    EXPECT_EQ(shared.password, "87654321");
    // 主机报号码还没在信令服务器上登记上：状态栏说明、号码变灰；登记上了恢复
    host->consume("@ui number id=123456789 online=0\n");
    EXPECT_EQ(message->text(), QStringLiteral("没连上信令服务器，别人暂时用不了本机的设备代码"));
    EXPECT_TRUE(codeLabel->property("offline").toBool());
    EXPECT_EQ(codeLabel->toolTip(), message->text());
    host->consume("@ui number id=123456789 online=1\n");
    EXPECT_FALSE(codeLabel->property("offline").toBool());
    EXPECT_TRUE(codeLabel->toolTip().isEmpty());
    // 打开配对弹窗并切至仅本次配对：主机不重启，本机号码与临时连接密码保持共存可用
    const qsizetype callsBeforePair = cores.calls().size();
    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "openPairing")->click();
    auto *pairDlg = control<QWidget>(window, "pairingDialog");
    ASSERT_TRUE(waitUntil([&] { return pairDlg->isVisible() && control<QLabel>(*pairDlg, "showPairCode")->text() == "135 792"; }));
    control<QCheckBox>(*pairDlg, "pairOnlyOnce")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(*pairDlg, "showPairCode")->text() == "246 801"; }));
    control<QPushButton>(*pairDlg, "closePairing")->click();
    EXPECT_EQ(cores.calls().size(), callsBeforePair);
    control<QPushButton>(window, "nav0")->click();
    EXPECT_EQ(codeLabel->text(), "123 456 789");
    EXPECT_FALSE(password->isHidden());
    EXPECT_FALSE(reveal->isHidden());
    EXPECT_FALSE(renew->isHidden());
    EXPECT_EQ(copyBoth->toolTip(), QStringLiteral("复制设备代码和密码"));
    // 主机停了：换回机器名
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    EXPECT_TRUE(numberBox->isHidden());
    EXPECT_FALSE(name->isHidden());
    // 关掉号码连接：主机照原来的样子起，不登记
    EXPECT_TRUE(numberHost->isEnabled());
    numberHost->setChecked(false);
    EXPECT_FALSE(settings.value("host/number").toBool());
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    EXPECT_FALSE(cores.calls().constLast().contains("--number"));
    EXPECT_TRUE(cores.calls().constLast().contains("--psk-stored"));
    EXPECT_TRUE(numberBox->isHidden());
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));

    // 按号码连（N4）：先不带密码试一次。对方不认得这台设备，核心马上说要密码（error=30），这才问——人还在主页，
    // 不切页。第一次给错的，核心报密码不对，带着原因再问；第二次给对的（全角数字也认）
    auto *status = control<QLabel>(window, "clientStatus");
    auto *pages = control<QStackedWidget>(window, "pages");
    int prompts = 0;
    QStringList hints;
    QList<int> visited;
    QTimer poller;
    QObject::connect(&poller, &QTimer::timeout, &window, [&] {
        auto *dialog = window.findChild<QWidget *>("passwordDialog");
        if (dialog == nullptr || !dialog->isVisible()) {
            return;
        }
        auto *code = control<QLineEdit>(*dialog, "passwordEdit");
        auto *reveal = control<QPushButton>(*dialog, "togglePasswordEcho");
        auto *accept = control<QPushButton>(*dialog, "submitPassword");
        const auto *hint = control<QLabel>(*dialog, "passwordReasonText");
        ++prompts;
        hints << hint->text();
        // 每次弹出来密码都遮着（同主页上本机的密码），旁边的“显示”没按下
        EXPECT_EQ(code->echoMode(), QLineEdit::Password) << prompts;
        EXPECT_FALSE(reveal->isChecked()) << prompts;
        if (prompts == 3) {
            control<QPushButton>(*dialog, "cancelPassword")->click();
            return;
        }
        if (prompts == 1) {
            EXPECT_EQ(control<QLabel>(*dialog, "dialogDetail")->text(), "987 654 321");
            EXPECT_EQ(code->accessibleName(), QStringLiteral("临时密码或固定密码"));
            EXPECT_EQ(code->placeholderText(), code->accessibleName());
            // “显示”读屏叫得出名字；按下露出来，再按遮回去
            EXPECT_EQ(reveal->accessibleName(), QStringLiteral("显示密码"));
            EXPECT_EQ(reveal->toolTip(), reveal->accessibleName());
            EXPECT_TRUE(reveal->isCheckable());
            reveal->click();
            EXPECT_EQ(code->echoMode(), QLineEdit::Normal);
            reveal->click();
            EXPECT_EQ(code->echoMode(), QLineEdit::Password);
            EXPECT_EQ(pages->currentIndex(), 0);
            EXPECT_TRUE(visited.isEmpty());
            // 状态栏下面那行提示空着
            EXPECT_TRUE(message->text().isEmpty()) << message->text().toStdString();
            // 试连不算连过：还没进“最近”
            EXPECT_TRUE(ashdesk::MainWindowTestAccess::deviceBook(window).query(ashdesk::BookTab::HomeRecent).isEmpty());
            EXPECT_FALSE(accept->isEnabled());
            // “连接”跟着密码合不合格式亮灭：8 位数字，或者对方设的固定密码
            code->setText("1111 222");
            EXPECT_FALSE(accept->isEnabled());
            code->setText(" Summer-2026 ");
            EXPECT_TRUE(accept->isEnabled());
            code->setText("1234-5678-9");
            EXPECT_FALSE(accept->isEnabled());
            const QString snapshots = qEnvironmentVariable("ASHDESK_UI_SNAPSHOT_DIR");
            if (!snapshots.isEmpty()) {
                EXPECT_TRUE(dialog->grab().save(QDir(snapshots).filePath("password-prompt.png")));
            }
        }
        code->setText(prompts == 1 ? QStringLiteral("1111 2222") : QStringLiteral("２４６８ １３５７"));
        EXPECT_TRUE(accept->isEnabled());
        accept->click();
    });
    constexpr int kPromptPollMs = 20;
    poller.start(kPromptPollMs);
    control<QPushButton>(window, "nav0")->click();
    QObject::connect(pages, &QStackedWidget::currentChanged, &window, [&](int page) { visited << page; });
    control<QLineEdit>(window, "address")->setText("987-654-321");
    control<QPushButton>(window, "connect")->click();
    // 试连这一段：真客户端在问信令服务对方在不在、收不收密码（几十毫秒，信令服务不回话时一秒多）。人还在主页，连接中浮层停在第一步
    EXPECT_EQ(connectingNow(window), QStringLiteral("正在查找对方"));
    EXPECT_EQ(pages->currentIndex(), 0);
    ASSERT_TRUE(waitUntil([&] { return status->text() == QStringLiteral("已连接 · 中转"); })) << status->text().toStdString();
    EXPECT_EQ(prompts, 2);
    EXPECT_EQ(hints, (QStringList{QString(), QStringLiteral("密码不对")}));
    EXPECT_TRUE(visited.isEmpty());
    auto *home = control<ashdesk::DeviceCollectionView>(window, "homeDevices");
    ASSERT_EQ(home->itemCount(), 1);
    EXPECT_EQ(control<QLabel>(*home, "deviceName-987654321")->text(), "987 654 321");
    // 三次启动：不带密码的试连，再两次带密码的。密码不在参数表里（任务管理器看得到命令行），是写进核心 stdin 的一行
    const QString byNumber = "--connect 987654321@" + server;
    const QStringList calls = cores.calls();
    ASSERT_GE(calls.size(), 3);
    EXPECT_TRUE(calls[calls.size() - 3].startsWith(byNumber + " --ui-control")) << calls[calls.size() - 3].toStdString();
    EXPECT_TRUE(calls[calls.size() - 2].startsWith(byNumber + " --password - --ui-control")) << calls[calls.size() - 2].toStdString();
    EXPECT_TRUE(calls.constLast().startsWith(byNumber + " --password - --ui-control")) << calls.constLast().toStdString();
    EXPECT_EQ(cores.typed(), (QStringList{"11112222", "24681357"}));
    for (const QString &call : calls) {
        EXPECT_FALSE(call.contains("11112222") || call.contains("24681357")) << call.toStdString();
    }
    for (const char *absent : {"--host", "--psk"}) {
        EXPECT_FALSE(calls.constLast().contains(absent)) << absent;
    }
    // 连过的号码进了“最近”，问在线状态时带上信令服务器
    ASSERT_GE(home->itemCount(), 1);
    EXPECT_EQ(control<QLabel>(*home, "deviceName-987654321")->text(), "987 654 321");
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(*home, "deviceStatus-987654321")->text() == QStringLiteral("在线"); }));
    EXPECT_TRUE(cores.probes().constLast().startsWith("--probe 987654321@" + server));
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));

    // 对方复制过来的“号码 + 密码”整句贴进地址栏：不再问密码，直接连；地址栏里只留号码
    control<QPushButton>(window, "nav0")->click();
    control<QLineEdit>(window, "address")->setText(QStringLiteral("号码 987 654 321，密码 2468 1357"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return status->text() == QStringLiteral("已连接 · 中转"); })) << status->text().toStdString();
    EXPECT_EQ(prompts, 2);
    EXPECT_EQ(control<QLineEdit>(window, "address")->text(), "987 654 321");
    EXPECT_EQ(control<QLabel>(*home, "deviceName-987654321")->text(), "987 654 321");
    // 已经知道密码：只起一次，直接带着密码（核心自己会先试记住的密钥）
    EXPECT_EQ(cores.calls().size(), calls.size() + 1);
    EXPECT_TRUE(cores.calls().constLast().startsWith(byNumber + " --password - --ui-control")) << cores.calls().constLast().toStdString();
    EXPECT_EQ(cores.typed(), (QStringList{"11112222", "24681357", "24681357"}));
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));

    // 不是 9 位的纯数字：当场说明，不拉起核心，也不当成地址去连
    const qsizetype launched = cores.calls().size();
    control<QPushButton>(window, "nav0")->click();
    control<QLineEdit>(window, "address")->setText("12345678");
    control<QPushButton>(window, "connect")->click();
    EXPECT_EQ(control<QLabel>(window, "addressError")->text(), QStringLiteral("设备代码是 9 位数字"));
    EXPECT_EQ(cores.calls().size(), launched);
    // 密码框里点取消：只有那一次不带密码的试连，之后不再起核心，人留在主页
    control<QLineEdit>(window, "address")->setText("987654321");
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return prompts == 3 && !client->busy(); }));
    constexpr int kSettleMs = 100;
    QTest::qWait(kSettleMs);
    EXPECT_FALSE(client->busy());
    EXPECT_EQ(cores.calls().size(), launched + 1);
    EXPECT_TRUE(cores.calls().constLast().startsWith(byNumber + " --ui-control")) << cores.calls().constLast().toStdString();
    EXPECT_EQ(pages->currentIndex(), 0);
    EXPECT_EQ(hints.constLast(), QString());
    window.close();
}

// N4：对方信任过这台设备（记住了密钥）就不问密码；对方把它吊销了、没开这一种密码，带着原因问密码；
// 对方不在线、两种密码都没开、核心自己出错，照实显示、不问密码
TEST(DesktopNumber, RememberedDeviceConnectsWithoutAPasswordAndTheReasonDecidesWhetherToAsk) {
    const FakeCores cores;
    const QString server = ashdesk::signalServer({});
    const QString byNumber = "--connect 987654321@" + server;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *status = control<QLabel>(window, "clientStatus");
    auto *message = control<QLabel>(window, "message");
    auto *pages = control<QStackedWidget>(window, "pages");
    auto *address = control<QLineEdit>(window, "address");
    QStringList hints;
    QString answer;
    QTimer poller;
    QObject::connect(&poller, &QTimer::timeout, &window, [&] {
        auto *dialog = window.findChild<QWidget *>("passwordDialog");
        if (dialog == nullptr || !dialog->isVisible()) {
            return;
        }
        hints << control<QLabel>(*dialog, "passwordReasonText")->text();
        if (answer.isEmpty()) {
            control<QPushButton>(*dialog, "cancelPassword")->click();
            return;
        }
        control<QLineEdit>(*dialog, "passwordEdit")->setText(std::exchange(answer, {}));
        control<QPushButton>(*dialog, "submitPassword")->click();
    });
    constexpr int kPromptPollMs = 20;
    constexpr int kSettleMs = 100;
    poller.start(kPromptPollMs);
    // 连接失败浮层开着：记下它的标题，点「关闭」；没开着是空的
    auto *failed = control<QWidget>(window, "connectFailedDialog");
    const auto failure = [&] {
        if (!failed->isVisible()) {
            return QString();
        }
        const QString title = control<QLabel>(*failed, "dialogTitle")->text();
        control<QPushButton>(*failed, "closeFail")->click();
        return title;
    };
    const auto connectTo = [&](const QString &text) {
        control<QPushButton>(window, "nav0")->click();
        address->setText(text);
        control<QPushButton>(window, "connect")->click();
    };
    const auto connected = [&] { return status->text() == QStringLiteral("已连接 · 中转"); };
    const auto disconnect = [&] {
        client->stop();
        return waitUntil([&] { return !client->busy(); });
    };
    // 真客户端报原因的那一行：原话照 proto/client/client_text.h 的英文，值里的空格写成 \s（adp_ui_esc）
    const auto reasonLine = [](int code, const QString &text) {
        return QStringLiteral("@ui error=%1 text=%2\n").arg(QString::number(code), QString(text).replace(u' ', QStringLiteral("\\s"))).toUtf8();
    };

    // 对方记得这台设备：一次启动、不带密码、不问，直接连上；连上了才进“最近”，连接中浮层从第一步往下走，不切页
    cores.write("known.txt", "trusted");
    connectTo("987 654 321");
    EXPECT_EQ(connectingNow(window), QStringLiteral("正在查找对方"));
    ASSERT_TRUE(waitUntil(connected)) << status->text().toStdString();
    EXPECT_TRUE(message->text().isEmpty()) << message->text().toStdString();
    EXPECT_TRUE(hints.isEmpty());
    ASSERT_EQ(cores.calls().size(), 1);
    EXPECT_TRUE(cores.calls()[0].startsWith(byNumber + " --ui-control")) << cores.calls()[0].toStdString();
    EXPECT_TRUE(cores.typed().isEmpty());
    EXPECT_EQ(pages->currentIndex(), 0);
    const QList<ashdesk::DeviceRecord> recentRecords =
        ashdesk::MainWindowTestAccess::deviceBook(window).query(ashdesk::BookTab::HomeRecent);
    ASSERT_EQ(recentRecords.size(), 1);
    EXPECT_EQ(recentRecords[0].key, "987654321");
    // 会话里对方点了“信任这台设备”，核心说密钥存下来没有
    client->consume("@ui remembered=1\n");
    EXPECT_EQ(message->text(), QStringLiteral("对方已信任这台设备，下次连接不用密码"));
    client->consume("@ui remembered=0\n");
    EXPECT_EQ(message->text(), QStringLiteral("对方已信任这台设备，但密钥没能存下来，下次连接还要密码"));
    ASSERT_TRUE(disconnect());

    // 对方把这台设备吊销了（error=29）：带着原因问密码，问到了再带着密码起一次。固定密码原样写进 stdin
    cores.write("known.txt", "revoked");
    cores.write("password.txt", "Summer-2026");
    answer = " Summer-2026 ";
    connectTo("987654321");
    ASSERT_TRUE(waitUntil(connected)) << status->text().toStdString();
    EXPECT_EQ(hints, QStringList{QStringLiteral("对方不再信任这台设备，请输入密码")});
    ASSERT_EQ(cores.calls().size(), 3);
    EXPECT_TRUE(cores.calls()[1].startsWith(byNumber + " --ui-control")) << cores.calls()[1].toStdString();
    EXPECT_TRUE(cores.calls()[2].startsWith(byNumber + " --password - --ui-control")) << cores.calls()[2].toStdString();
    EXPECT_EQ(cores.typed(), QStringList{"Summer-2026"});
    EXPECT_FALSE(cores.calls()[2].contains("Summer")) << cores.calls()[2].toStdString();
    ASSERT_TRUE(disconnect());

    // 对方换了密码（22）、连上以后断了（25）、密码格式不对（31）、对方没开这一种密码（32，另一种也许能用）：
    // 和密码不对（20）一样带着原因再问；这里第二次点取消
    cores.remove("known.txt");
    const struct {
        int code;
        QString text;
        QString note;
    } askAgain[]{
        {22, QStringLiteral("Too many wrong passwords: the other computer has a new password now"),
         QStringLiteral("错太多次，对方已换了临时密码")},
        {25, QStringLiteral("The connection was lost. A password is good for one connection: enter the password again"),
         QStringLiteral("这个临时密码只能用一次，已经失效")},
        {31, QStringLiteral("A password is 8 digits, or the fixed password set on the other computer (8–64 letters, digits or symbols)"),
         QStringLiteral("密码格式不对")},
        {32, QStringLiteral("The other computer has turned off its one-time password: use the fixed password set on it"),
         QStringLiteral("对方没开这种密码，换另一种试试")}};
    for (const auto &[code, text, note] : askAgain) {
        hints.clear();
        cores.write("wrong.txt", reasonLine(code, text));
        const qsizetype before = cores.calls().size();
        connectTo(QStringLiteral("号码 987 654 321，密码 1111 2222"));
        ASSERT_TRUE(waitUntil([&] { return hints.size() == 1 && !client->busy(); })) << code;
        EXPECT_EQ(hints[0], note) << code;
        QTest::qWait(kSettleMs);
        EXPECT_EQ(cores.calls().size(), before + 1) << code;
    }
    // 带着密码连、对方两种密码都没开（21）：问了也没用，不问，连接失败浮层照实说
    constexpr int kNoPasswords = 21;
    const QString closed = QStringLiteral("The other computer accepts no passwords, only devices it remembers");
    const QString onlyTrusted = QStringLiteral("对方只接受已信任的设备");
    hints.clear();
    cores.write("wrong.txt", reasonLine(kNoPasswords, closed));
    qsizetype before = cores.calls().size();
    connectTo(QStringLiteral("号码 987 654 321，密码 1111 2222"));
    ASSERT_TRUE(waitUntil([&] { return cores.calls().size() == before + 1 && !client->busy(); }));
    QTest::qWait(kSettleMs);
    EXPECT_TRUE(hints.isEmpty());
    EXPECT_EQ(failure(), onlyTrusted);
    EXPECT_EQ(cores.calls().size(), before + 1);
    cores.remove("wrong.txt");

    // 对方记得这台设备、可是不在线（error=26）：不问密码，连接失败浮层照实说
    const QString offline = QStringLiteral("The other computer is offline, or the number is wrong");
    const QString notFound = QStringLiteral("找不到对方");
    hints.clear();
    cores.write("known.txt", "offline");
    before = cores.calls().size();
    connectTo("987654321");
    ASSERT_TRUE(waitUntil([&] { return cores.calls().size() == before + 1 && !client->busy(); }));
    QTest::qWait(kSettleMs);
    EXPECT_TRUE(hints.isEmpty());
    EXPECT_EQ(pages->currentIndex(), 0);
    EXPECT_EQ(failure(), notFound);
    EXPECT_EQ(cores.calls().size(), before + 1);

    // 对方没记住这台设备：真客户端先问信令服务（不叫醒对方），在报任何阶段之前就有结论。不在线（26）、两种密码都没开（21）
    // 不问密码：连接中浮层换成连接失败浮层照实说，不切页。27 真客户端的试连里报不出来（信令服务不回话也报 30），
    // 这里借它验“别的原因一样照实说”
    cores.remove("known.txt");
    const struct {
        int code;
        QString text;
        QString title;
    } trialFailures[]{{26, offline, notFound},
                      {kNoPasswords, closed, onlyTrusted},
                      {27, QStringLiteral("The rendezvous server did not answer"), QStringLiteral("信令服务器没回应")}};
    for (const auto &[code, text, title] : trialFailures) {
        hints.clear();
        cores.write("presence.txt", reasonLine(code, text));
        before = cores.calls().size();
        connectTo("987654321");
        EXPECT_EQ(connectingNow(window), QStringLiteral("正在查找对方")) << code;
        EXPECT_EQ(pages->currentIndex(), 0) << code;
        ASSERT_TRUE(waitUntil([&] { return cores.calls().size() == before + 1 && !client->busy(); })) << code;
        QTest::qWait(kSettleMs);
        EXPECT_TRUE(hints.isEmpty()) << code;
        EXPECT_EQ(pages->currentIndex(), 0) << code;
        EXPECT_EQ(failure(), title) << code;
        EXPECT_TRUE(message->text().isEmpty()) << code << " " << message->text().toStdString();
        EXPECT_TRUE(cores.calls().constLast().startsWith(byNumber + " --ui-control")) << cores.calls().constLast().toStdString();
    }
    cores.remove("presence.txt");

    // 试连时核心自己出了错、什么都没报：不问密码，也不能什么都不说——连接失败浮层说本机出了问题，叫人去诊断里看
    cores.write("known.txt", "broken");
    before = cores.calls().size();
    connectTo("987654321");
    ASSERT_TRUE(waitUntil([&] { return cores.calls().size() == before + 1 && !client->busy(); }));
    QTest::qWait(kSettleMs);
    EXPECT_TRUE(hints.isEmpty());
    EXPECT_EQ(pages->currentIndex(), 0);
    EXPECT_EQ(failure(), QStringLiteral("本机没法显示画面"));
    window.close();
}

// 动态码按号码连、按地址连按号码认都能带：有才带 --totp，跟在 --ui-control 后面；密码照旧只说从 stdin 来
TEST(DesktopArguments, NumberAndDirectArgumentsCarryTheCodeOnlyWhenThereIsOne) {
    const ashdesk::DesktopOptions options;
    const ashdesk::NumberTarget target{"123456789", "12345678"};
    const ashdesk::Endpoint endpoint{"192.0.2.9", 44100};
    EXPECT_EQ(ashdesk::numberArguments(target, options, "135790").mid(0, 7),
              (QStringList{"--connect", "123456789@" + ashdesk::signalServer(options), "--password", "-", "--ui-control", "--totp",
                           "135790"}));
    EXPECT_EQ(ashdesk::directArguments(endpoint, true, options, "135790").mid(0, 10),
              (QStringList{"--host", "192.0.2.9", "--port", "44100", "--by-number", "--password", "-", "--ui-control", "--totp",
                           "135790"}));
    EXPECT_EQ(ashdesk::directArguments(endpoint, false, options, "135790").mid(0, 8),
              (QStringList{"--host", "192.0.2.9", "--port", "44100", "--by-number", "--ui-control", "--totp", "135790"}));
    for (const QStringList &arguments : {ashdesk::numberArguments(target, options), ashdesk::numberArguments(target, options, {}),
                                         ashdesk::directArguments(endpoint, true, options),
                                         ashdesk::directArguments(endpoint, false, options, {})}) {
        EXPECT_FALSE(arguments.contains("--totp")) << arguments.join(' ').toStdString();
    }
}

// 客户端核心退出以后接着做什么（设计稿 DS-04）：问到密码、动态码就能再连的进「输入密码」，别的进「连接失败」，
// 好好退出的什么都不做。退出码 3 = 被拒；numbered = 按号码认（按设备代码连，或没存共享密钥时按地址连）；
// withCode = 这次带了动态码
TEST(DesktopFailure, ClassificationCoversEveryCodeOnEveryPath) {
    using ashdesk::ClientFailure;
    using ashdesk::FailureReason;
    using ashdesk::PasswordReason;
    constexpr int kRejected = 3;
    // 按号码认时问密码。存了共享密钥按地址连的不问（问到了也没处用），不是被拒（退出码不是 3）的也不问
    const std::pair<int, PasswordReason> passwords[]{
        {30, PasswordReason::Needed},    {20, PasswordReason::Wrong},  {22, PasswordReason::Replaced}, {25, PasswordReason::Spent},
        {29, PasswordReason::Untrusted}, {31, PasswordReason::Format}, {32, PasswordReason::KindOff}};
    for (const auto &[error, reason] : passwords) {
        EXPECT_EQ(ashdesk::classifyClientFailure(kRejected, error, true, false), ClientFailure(reason)) << error;
        EXPECT_EQ(ashdesk::classifyClientFailure(kRejected, error, true, true), ClientFailure(reason)) << error;
        EXPECT_FALSE(std::holds_alternative<PasswordReason>(ashdesk::classifyClientFailure(kRejected, error, false, false))) << error;
        EXPECT_FALSE(std::holds_alternative<PasswordReason>(ashdesk::classifyClientFailure(1, error, true, false))) << error;
    }
    // 要动态码（5）、对方不再信任这台设备（2）：哪种连法都问。带着动态码还要，是动态码不对
    for (const bool numbered : {true, false}) {
        EXPECT_EQ(ashdesk::classifyClientFailure(kRejected, 5, numbered, false), ClientFailure(PasswordReason::CodeNeeded)) << numbered;
        EXPECT_EQ(ashdesk::classifyClientFailure(kRejected, 5, numbered, true), ClientFailure(PasswordReason::CodeWrong)) << numbered;
        EXPECT_EQ(ashdesk::classifyClientFailure(kRejected, 2, numbered, false), ClientFailure(PasswordReason::Untrusted)) << numbered;
    }
    // 问了也没用的：哪种连法、退出码是几都一样
    const std::pair<int, FailureReason> failures[]{
        {21, FailureReason::OnlyTrusted}, {34, FailureReason::NotAllowed},   {23, FailureReason::RateLimited},
        {4, FailureReason::Rejected},     {26, FailureReason::Offline},      {33, FailureReason::AddressSilent},
        {27, FailureReason::SignalSilent},{24, FailureReason::PeerSilent},   {3, FailureReason::PeerSilent},
        {1, FailureReason::Handshake},    {10, FailureReason::Handshake},    {28, FailureReason::Handshake},
        {11, FailureReason::Display},     {12, FailureReason::Display},      {13, FailureReason::Display}};
    for (const auto &[error, reason] : failures) {
        for (const bool numbered : {true, false}) {
            EXPECT_EQ(ashdesk::classifyClientFailure(kRejected, error, numbered, false), ClientFailure(reason)) << error;
            EXPECT_EQ(ashdesk::classifyClientFailure(1, error, numbered, false), ClientFailure(reason)) << error;
        }
    }
    // 好好退出的（自己断开、被停掉）不算，之前报过的提醒（握手 3 s 没完成）也不算
    EXPECT_TRUE(std::holds_alternative<std::monostate>(ashdesk::classifyClientFailure(0, 0, true, false)));
    EXPECT_TRUE(std::holds_alternative<std::monostate>(ashdesk::classifyClientFailure(0, 10, false, false)));
    // 什么原因都没报就退出了（核心出错退出、没起来是 -1、被拒却没说原因），说不出的原因：本机的问题，叫人去诊断里看
    for (const int exitCode : {1, -1, kRejected}) {
        EXPECT_EQ(ashdesk::classifyClientFailure(exitCode, 0, true, false), ClientFailure(FailureReason::Display)) << exitCode;
    }
    EXPECT_EQ(ashdesk::classifyClientFailure(kRejected, 99, true, false), ClientFailure(FailureReason::Display));
}

// 试得太频繁（error=23）要等几秒：先看 wait=；旧核心不带 wait=，取说明里的第一个数，说的是分钟就乘 60；
// wait= 坏了当没带，说明里也没有数的算 1 秒
TEST(DesktopFailure, RetryWaitComesFromWaitOrElseFromTheText) {
    EXPECT_EQ(ashdesk::retryWaitSeconds("45", QStringLiteral("请 30 秒后再试")), 45);
    EXPECT_EQ(ashdesk::retryWaitSeconds({}, QStringLiteral("请 30 秒后再试")), 30);
    EXPECT_EQ(ashdesk::retryWaitSeconds({}, QStringLiteral("请 5 分钟后再试")), 300);
    EXPECT_EQ(ashdesk::retryWaitSeconds({}, "Too many attempts, wait 45 s"), 45);
    for (const char *broken : {"0", "-5", "soon"}) {
        EXPECT_EQ(ashdesk::retryWaitSeconds(broken, QStringLiteral("请 30 秒后再试")), 30) << broken;
        EXPECT_EQ(ashdesk::retryWaitSeconds(broken, QStringLiteral("稍后再试")), 1) << broken;
    }
    EXPECT_EQ(ashdesk::retryWaitSeconds({}, {}), 1);
    EXPECT_EQ(ashdesk::retryWaitSeconds({}, QStringLiteral("请 999999999 分钟后再试")), std::numeric_limits<int>::max());
}

// 6 格动态码（设计稿 glass.css 的 .otp6）：一格一位，打一位跳到下一格，字母、符号不收；退格清这一格，空着就退回上一格清掉它；
// 左右键换格，Home、End 跳到第一格、最后一格（选中那一格，接着粘贴不会连着格里原来那一位）；粘贴一整串（全角、夹着空格也认）
// 从第一格填满，不够 6 位的从贴的那一格往后填；描了红边，改了哪一格就消；回车往外说一声；clear 清空、消红边，不算改动
TEST(DesktopCodeInput, OneDigitPerBoxWithBackspaceArrowsAndPaste) {
    ashdesk::CodeInput input;
    int edits = 0;
    int returns = 0;
    QObject::connect(&input, &ashdesk::CodeInput::edited, &input, [&] { ++edits; });
    QObject::connect(&input, &ashdesk::CodeInput::returnPressed, &input, [&] { ++returns; });
    input.show();
    input.setFocus();
    const auto box = [&](int i) { return control<QLineEdit>(input, qPrintable(QStringLiteral("otpDigit%1").arg(i))); };
    for (int i = 0; i < 6; ++i) EXPECT_EQ(box(i)->accessibleName(), QStringLiteral("第 %1 位").arg(i + 1));
    EXPECT_EQ(input.focusWidget(), box(0));

    typeKeys(input, "1a2-");
    EXPECT_EQ(codeDigits(input), "12");
    EXPECT_EQ(input.focusWidget(), box(2));
    EXPECT_EQ(edits, 2);
    EXPECT_TRUE(input.code().isEmpty());
    QTest::keyClick(input.focusWidget(), Qt::Key_Backspace);
    EXPECT_EQ(codeDigits(input), "1");
    EXPECT_EQ(input.focusWidget(), box(1));
    typeKeys(input, "2345");
    EXPECT_EQ(input.focusWidget(), box(5));
    QTest::keyClick(input.focusWidget(), Qt::Key_Right);
    EXPECT_EQ(input.focusWidget(), box(5));
    QTest::keyClick(input.focusWidget(), Qt::Key_Left);
    EXPECT_EQ(input.focusWidget(), box(4));
    QTest::keyClick(input.focusWidget(), Qt::Key_Backspace);
    EXPECT_EQ(codeDigits(input), "1234");
    EXPECT_EQ(input.focusWidget(), box(4));
    // 在有字的格里打一位：换掉它
    QTest::keyClick(input.focusWidget(), Qt::Key_Left);
    typeKeys(input, "978");
    EXPECT_EQ(input.code(), "123978");
    EXPECT_EQ(input.focusWidget(), box(5));
    QTest::keyClick(input.focusWidget(), Qt::Key_Home);
    EXPECT_EQ(input.focusWidget(), box(0));
    EXPECT_EQ(box(0)->selectedText(), "1");
    QTest::keyClick(input.focusWidget(), Qt::Key_End);
    EXPECT_EQ(input.focusWidget(), box(5));
    EXPECT_EQ(box(5)->selectedText(), "8");
    box(5)->insert(QStringLiteral("246813"));
    EXPECT_EQ(input.code(), "246813");

    auto *third = box(2);
    third->selectAll();
    third->insert(QStringLiteral("１３５ ７９０"));
    EXPECT_EQ(input.code(), "135790");
    box(3)->selectAll();
    box(3)->insert(QStringLiteral("2-4"));
    EXPECT_EQ(input.code(), "135240");
    EXPECT_EQ(input.focusWidget(), box(5));
    box(5)->selectAll();
    box(5)->insert("x");
    EXPECT_EQ(codeDigits(input), "13524");
    EXPECT_TRUE(input.code().isEmpty());

    input.setInvalid(true);
    for (int i = 0; i < 6; ++i) EXPECT_TRUE(box(i)->property("invalid").toBool()) << i;
    typeKeys(input, "0");
    EXPECT_EQ(input.code(), "135240");
    for (int i = 0; i < 6; ++i) EXPECT_FALSE(box(i)->property("invalid").toBool()) << i;
    QTest::keyClick(input.focusWidget(), Qt::Key_Return);
    EXPECT_EQ(returns, 1);
    EXPECT_EQ(input.code(), "135240");

    input.setInvalid(true);
    const int before = edits;
    input.clear();
    EXPECT_TRUE(codeDigits(input).isEmpty());
    EXPECT_FALSE(box(0)->property("invalid").toBool());
    EXPECT_EQ(edits, before);
}

// 输入密码浮层（设计稿 DS-04 MainPassword）上的二次验证。密码对了、对方还要动态码（error=5）：密码留在框里（遮着），
// 下面展开 6 格，焦点在第一格。动态码不对：刚填的 6 位留着、描红边，改一格就消。动态码只在命令行上（--totp），
// 密码照旧只写进 stdin。没带密码的连法（这里是共享密钥）只问动态码，标题是「二次验证」，密码那一行收起
TEST(DesktopPassword, TwoStepCodeKeepsTheRightPasswordAndAWrongCodeStaysRed) {
    const FakeCores cores;
    cores.write("password.txt", "24681357");
    cores.write("totp.txt", "246810");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *status = control<QLabel>(window, "clientStatus");
    auto *sheet = control<QWidget>(window, "passwordDialog");
    auto *title = control<QLabel>(*sheet, "dialogTitle");
    auto *reason = control<QWidget>(*sheet, "passwordReason");
    auto *note = control<QLabel>(*sheet, "passwordReasonText");
    auto *password = control<QLineEdit>(*sheet, "passwordEdit");
    auto *code = control<ashdesk::CodeInput>(*sheet, "otp6");
    auto *submit = control<QPushButton>(*sheet, "submitPassword");
    const auto box = [&](int i) { return control<QLineEdit>(*code, qPrintable(QStringLiteral("otpDigit%1").arg(i))); };
    const auto asked = [&] { return waitUntil([&] { return sheet->isVisible(); }); };
    const QString byNumber = "--connect 987654321@" + ashdesk::signalServer({});

    control<QLineEdit>(window, "address")->setText("987 654 321");
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(asked());
    EXPECT_EQ(title->text(), QStringLiteral("输入密码"));
    EXPECT_FALSE(reason->isVisible());
    EXPECT_TRUE(password->isVisible());
    EXPECT_FALSE(code->isVisible());
    password->setText("2468 1357");
    ASSERT_TRUE(submit->isEnabled());
    submit->click();
    ASSERT_TRUE(asked());
    EXPECT_EQ(title->text(), QStringLiteral("输入密码"));
    EXPECT_TRUE(reason->isVisible());
    EXPECT_EQ(note->text(), QStringLiteral("对方开了二次验证，请输入动态码"));
    EXPECT_TRUE(password->isVisible());
    EXPECT_EQ(password->text(), "24681357");
    EXPECT_EQ(password->echoMode(), QLineEdit::Password);
    EXPECT_TRUE(code->isVisible());
    EXPECT_TRUE(codeDigits(*code).isEmpty());
    EXPECT_EQ(window.focusWidget(), box(0));
    EXPECT_FALSE(submit->isEnabled());
    pasteCode(*code, QStringLiteral("１３５ ７９０"));
    ASSERT_TRUE(submit->isEnabled());
    submit->click();
    ASSERT_TRUE(asked());
    EXPECT_EQ(note->text(), QStringLiteral("动态码不对"));
    EXPECT_EQ(password->text(), "24681357");
    EXPECT_EQ(code->code(), "135790");
    for (int i = 0; i < 6; ++i) EXPECT_TRUE(box(i)->property("invalid").toBool()) << i;
    EXPECT_EQ(window.focusWidget(), box(0));
    typeKeys(window, "2");
    for (int i = 0; i < 6; ++i) EXPECT_FALSE(box(i)->property("invalid").toBool()) << i;
    pasteCode(*code, "246810");
    submit->click();
    ASSERT_TRUE(waitUntil([&] { return status->text() == QStringLiteral("已连接 · 中转"); })) << status->text().toStdString();
    // 连上了：框里的密码、格子里的动态码都清掉
    EXPECT_TRUE(password->text().isEmpty());
    EXPECT_TRUE(codeDigits(*code).isEmpty());
    const QStringList calls = cores.connections();
    ASSERT_EQ(calls.size(), 4);
    EXPECT_TRUE(calls[0].startsWith(byNumber + " --ui-control")) << calls[0].toStdString();
    EXPECT_TRUE(calls[1].startsWith(byNumber + " --password - --ui-control")) << calls[1].toStdString();
    EXPECT_FALSE(calls[1].contains("--totp")) << calls[1].toStdString();
    EXPECT_TRUE(calls[2].startsWith(byNumber + " --password - --ui-control --totp 135790")) << calls[2].toStdString();
    EXPECT_TRUE(calls[3].startsWith(byNumber + " --password - --ui-control --totp 246810")) << calls[3].toStdString();
    EXPECT_EQ(cores.typed(), (QStringList{"24681357", "24681357", "24681357"}));
    for (const QString &call : calls) {
        EXPECT_FALSE(call.contains("24681357")) << call.toStdString();
    }
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));

    cores.storeKey();
    control<QPushButton>(window, "nav0")->click();
    control<QLineEdit>(window, "address")->setText("192.0.2.9:44100");
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(asked());
    EXPECT_EQ(title->text(), QStringLiteral("二次验证"));
    EXPECT_EQ(sheet->accessibleName(), title->text());
    EXPECT_EQ(note->text(), QStringLiteral("对方开了二次验证，请输入动态码"));
    EXPECT_FALSE(password->isVisible());
    EXPECT_TRUE(code->isVisible());
    EXPECT_EQ(window.focusWidget(), box(0));
    window.close();
}

// 连接失败浮层（设计稿 DS-04 MainConnectFailed）：核心退出时最后报的原因换成设计稿的标题、正文。对方那边的事（琥珀色）
// 只给「关闭」；网络、握手（红色）多一个「重试」；本机的问题（红色）多一个「去诊断」，焦点在主按钮上。头上一行是起的别名 · 地址，
// 「这个地址没有回应」只写地址。状态栏不再说一遍。握手 3 s 没完成的提醒（error=10）核心以退出码 3 结束时才算
TEST(DesktopFailure, SheetSaysWhyWithTheDesignCopyToneAndButtons) {
    const FakeCores cores;
    cores.storeKey();
    const QString iniPath = cores.directory.filePath("desktop.ini");
    {
        QSettings legacy(iniPath, QSettings::IniFormat);
        legacy.setValue("meta/version", 2);
        ashdesk::saveRecent(legacy, {{"192.0.2.9:44100", QStringLiteral("书房电脑"), {}}});
    }
    ASSERT_TRUE(ashdesk::prepareSettings(iniPath).isEmpty());
    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *status = control<QLabel>(window, "clientStatus");
    auto *sheet = control<QWidget>(window, "connectFailedDialog");
    auto *badge = control<QWidget>(*sheet, "dialogIcon");
    auto *retry = control<QPushButton>(*sheet, "retryConnect");
    auto *diagnose = control<QPushButton>(*sheet, "openDiagnostics");
    auto *closeFail = control<QPushButton>(*sheet, "closeFail");
    const QString address = QStringLiteral("192.0.2.9:44100");
    const QString network = QStringLiteral("可能是网络问题，稍后重试。");
    const QString handshake = QStringLiteral("握手失败或验证出错。");
    const QString display = QStringLiteral("解码或显示出错，诊断里能看到原因。");
    const struct {
        const char *line;
        QString title;
        QString body;
        const char *tone;
        bool retry;
        bool diagnose;
    } cases[]{
        {"error=21 text=x", QStringLiteral("对方只接受已信任的设备"), QStringLiteral("对方没开临时密码和固定密码，只有已信任的设备能连。"),
         "warn", false, false},
        {"error=34 text=x", QStringLiteral("对方不接受这台设备"),
         QStringLiteral("对方只允许指定的设备或网络连进来。可以把本机的设备代码发给对方，请对方加上。"), "warn", false, false},
        {"error=23 wait=45 text=x", QStringLiteral("要等一会儿再试"), QStringLiteral("试得太频繁，45 秒后再试。"), "warn", false, false},
        {"error=4 text=x", QStringLiteral("对方拒绝了"), QStringLiteral("对方点了拒绝，或者没有及时确认。"), "warn", false, false},
        {"error=26 text=x", QStringLiteral("找不到对方"), QStringLiteral("对方不在线，或者设备代码不对。"), "warn", false, false},
        {"error=33 text=x", QStringLiteral("这个地址没有回应"), QStringLiteral("检查地址和端口，或者确认对方开着 AshDesk。"), "warn", false,
         false},
        {"error=27 text=x", QStringLiteral("信令服务器没回应"), network, "error", true, false},
        {"error=24 text=x", QStringLiteral("对方没回应"), network, "error", true, false},
        {"error=3 text=x", QStringLiteral("对方没回应"), network, "error", true, false},
        {"error=1 text=x", QStringLiteral("加密握手没有完成"), handshake, "error", true, false},
        {"error=10 text=x", QStringLiteral("加密握手没有完成"), handshake, "error", true, false},
        {"error=28 text=x", QStringLiteral("加密握手没有完成"), handshake, "error", true, false},
        {"error=11 text=x", QStringLiteral("本机没法显示画面"), display, "error", false, true},
        {"error=12 text=x", QStringLiteral("本机没法显示画面"), display, "error", false, true},
        {"error=13 text=x", QStringLiteral("本机没法显示画面"), display, "error", false, true}};
    control<QLineEdit>(window, "address")->setText(address);
    for (const auto &each : cases) {
        cores.write("reject.txt", QByteArray("@ui ") + each.line + '\n');
        control<QPushButton>(window, "nav0")->click();
        control<QPushButton>(window, "connect")->click();
        ASSERT_TRUE(waitUntil([&] { return sheet->isVisible(); })) << each.line;
        EXPECT_FALSE(client->busy());
        EXPECT_EQ(control<QLabel>(*sheet, "dialogTitle")->text(), each.title) << each.line;
        EXPECT_EQ(control<QLabel>(*sheet, "failBody")->text(), each.body) << each.line;
        const bool silent = QByteArray(each.line).startsWith("error=33");
        EXPECT_EQ(control<QLabel>(*sheet, "dialogDetail")->text(), silent ? address : QStringLiteral("书房电脑 · ") + address)
            << each.line;
        EXPECT_EQ(badge->property("tone").toString(), each.tone) << each.line;
        EXPECT_EQ(retry->isVisible(), each.retry) << each.line;
        EXPECT_EQ(diagnose->isVisible(), each.diagnose) << each.line;
        EXPECT_TRUE(closeFail->isVisible()) << each.line;
        EXPECT_EQ(window.focusWidget(), each.retry ? retry : each.diagnose ? diagnose : closeFail) << each.line;
        EXPECT_EQ(sheet->accessibleName(), each.title) << each.line;
        EXPECT_EQ(sheet->accessibleDescription(), each.body) << each.line;
        EXPECT_TRUE(status->text().isEmpty()) << each.line << " " << status->text().toStdString();
        closeFail->click();
        EXPECT_FALSE(sheet->isVisible()) << each.line;
    }
    EXPECT_EQ(cores.connections().size(), static_cast<qsizetype>(std::size(cases)));
    window.close();
}

// 试得太频繁（error=23）：等多久照 wait=（秒）说，两分钟以内说秒，再长说约几分钟；不带 wait= 的旧核心取说明里的数
TEST(DesktopFailure, RateLimitSaysHowLongToWait) {
    const FakeCores cores;
    cores.storeKey();
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *sheet = control<QWidget>(window, "connectFailedDialog");
    const QList<QPair<QString, QString>> waits{
        {QStringLiteral("wait=45 text=x"), QStringLiteral("试得太频繁，45 秒后再试。")},
        {QStringLiteral("wait=120 text=x"), QStringLiteral("试得太频繁，120 秒后再试。")},
        {QStringLiteral("wait=121 text=x"), QStringLiteral("试得太频繁，约 2 分钟后再试。")},
        {QStringLiteral("wait=900 text=x"), QStringLiteral("试得太频繁，约 15 分钟后再试。")},
        {QStringLiteral("text=请\\s30\\s秒后再试"), QStringLiteral("试得太频繁，30 秒后再试。")},
        {QStringLiteral("text=请\\s5\\s分钟后再试"), QStringLiteral("试得太频繁，约 5 分钟后再试。")}};
    control<QLineEdit>(window, "address")->setText("192.0.2.9:44100");
    for (const auto &[line, body] : waits) {
        cores.write("reject.txt", QStringLiteral("@ui error=23 %1\n").arg(line).toUtf8());
        control<QPushButton>(window, "connect")->click();
        ASSERT_TRUE(waitUntil([&] { return sheet->isVisible(); })) << line.toStdString();
        EXPECT_EQ(control<QLabel>(*sheet, "dialogTitle")->text(), QStringLiteral("要等一会儿再试")) << line.toStdString();
        EXPECT_EQ(control<QLabel>(*sheet, "failBody")->text(), body) << line.toStdString();
        control<QPushButton>(*sheet, "closeFail")->click();
    }
    window.close();
}

// 「重试」：网络、握手的问题，用刚才的密码、这次的「仅查看」再连一次，不用再输。「去诊断」：本机的问题，
// 收起浮层，打开高级设置 → 诊断
TEST(DesktopFailure, RetryReusesThePasswordAndDiagnosticsOpensTheDiagnosticsPage) {
    const FakeCores cores;
    cores.write("password.txt", "24681357");
    cores.write("wrong.txt", "@ui error=27 text=The\\srendezvous\\sserver\\sdid\\snot\\sanswer\n");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *status = control<QLabel>(window, "clientStatus");
    auto *pages = control<QStackedWidget>(window, "pages");
    auto *sheet = control<QWidget>(window, "connectFailedDialog");
    auto *retry = control<QPushButton>(*sheet, "retryConnect");
    auto *diagnose = control<QPushButton>(*sheet, "openDiagnostics");
    const QString byNumber = "--connect 987654321@" + ashdesk::signalServer({});
    // 密码不对时假核心照 wrong.txt 报：信令服务器没回应
    control<QCheckBox>(window, "connectViewOnly")->click();
    control<QLineEdit>(window, "address")->setText(QStringLiteral("号码 987 654 321，密码 1111 2222"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return sheet->isVisible(); }));
    EXPECT_EQ(control<QLabel>(*sheet, "dialogTitle")->text(), QStringLiteral("信令服务器没回应"));
    ASSERT_TRUE(retry->isVisible());
    cores.write("password.txt", "11112222");
    cores.remove("wrong.txt");
    retry->click();
    EXPECT_FALSE(sheet->isVisible());
    EXPECT_EQ(connectingNow(window), QStringLiteral("正在查找对方"));
    ASSERT_TRUE(waitUntil([&] { return status->text() == QStringLiteral("已连接 · 中转"); })) << status->text().toStdString();
    EXPECT_FALSE(control<QWidget>(window, "passwordDialog")->isVisible());
    const QStringList calls = cores.connections();
    ASSERT_EQ(calls.size(), 2);
    for (const QString &call : calls) {
        EXPECT_TRUE(call.startsWith(byNumber + " --password - --ui-control")) << call.toStdString();
        EXPECT_TRUE(call.split(' ').contains("--no-input")) << call.toStdString();
        EXPECT_FALSE(call.contains("11112222")) << call.toStdString();
    }
    EXPECT_EQ(cores.typed(), (QStringList{"11112222", "11112222"}));
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));

    // 核心自己出了错（什么都没报就以 1 退出）
    cores.write("known.txt", "broken");
    control<QPushButton>(window, "nav0")->click();
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return sheet->isVisible(); }));
    EXPECT_EQ(control<QLabel>(*sheet, "dialogTitle")->text(), QStringLiteral("本机没法显示画面"));
    EXPECT_FALSE(retry->isVisible());
    ASSERT_TRUE(diagnose->isVisible());
    diagnose->click();
    EXPECT_FALSE(sheet->isVisible());
    EXPECT_FALSE(control<QWidget>(window, "modalOverlay")->isVisible());
    EXPECT_EQ(pages->currentIndex(), 3);
    EXPECT_EQ(control<QStackedWidget>(window, "advStack")->currentIndex(), 6);
    EXPECT_TRUE(control<QPushButton>(window, "advNav6")->isChecked());
    EXPECT_TRUE(status->text().isEmpty()) << status->text().toStdString();
    window.close();
}

// 存了共享密钥、按地址连，对方却不再信任这台设备（error=2）：不说握手失败，问密码；问到了按号码认再连（--by-number），
// 密码照旧只写进 stdin
TEST(DesktopPassword, RevokedOnTheStoredKeyPathAsksForAPasswordAndConnectsByNumber) {
    const FakeCores cores;
    cores.storeKey();
    cores.write("reject.txt", "@ui error=2 text=revoked\n");
    cores.write("password.txt", "Summer-2026");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *status = control<QLabel>(window, "clientStatus");
    auto *sheet = control<QWidget>(window, "passwordDialog");
    control<QLineEdit>(window, "address")->setText("192.0.2.9:44100");
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return sheet->isVisible(); }));
    EXPECT_FALSE(control<QWidget>(window, "connectFailedDialog")->isVisible());
    EXPECT_EQ(control<QLabel>(*sheet, "dialogTitle")->text(), QStringLiteral("输入密码"));
    EXPECT_EQ(control<QLabel>(*sheet, "passwordReasonText")->text(), QStringLiteral("对方不再信任这台设备，请输入密码"));
    EXPECT_FALSE(control<ashdesk::CodeInput>(*sheet, "otp6")->isVisible());
    control<QLineEdit>(*sheet, "passwordEdit")->setText(" Summer-2026 ");
    control<QPushButton>(*sheet, "submitPassword")->click();
    ASSERT_TRUE(waitUntil([&] { return status->text() == QStringLiteral("已连接 · 中转"); })) << status->text().toStdString();
    const QStringList calls = cores.connections();
    ASSERT_EQ(calls.size(), 2);
    EXPECT_TRUE(calls[0].startsWith("--host 192.0.2.9 --port 44100 --ui-control --psk-stored")) << calls[0].toStdString();
    EXPECT_TRUE(calls[1].startsWith("--host 192.0.2.9 --port 44100 --by-number --password - --ui-control")) << calls[1].toStdString();
    EXPECT_FALSE(calls[1].contains("--psk")) << calls[1].toStdString();
    EXPECT_EQ(cores.typed(), QStringList{"Summer-2026"});
    for (const QString &call : calls) {
        EXPECT_FALSE(call.contains("Summer-2026")) << call.toStdString();
    }
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    window.close();
}

// 用临时密码连上了、断线太久，临时密码已经失效（连上以后报 error=25）：问新密码再连。连上以后别的原因断了不弹浮层
TEST(DesktopPassword, SpentPasswordAfterTheFirstFrameAsksForANewOne) {
    const FakeCores cores;
    cores.write("password.txt", "11112222");
    cores.write("ended.txt", "@ui error=25 text=spent\n");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *status = control<QLabel>(window, "clientStatus");
    auto *sheet = control<QWidget>(window, "passwordDialog");
    auto *failed = control<QWidget>(window, "connectFailedDialog");
    auto *address = control<QLineEdit>(window, "address");
    address->setText(QStringLiteral("号码 987 654 321，密码 1111 2222"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return sheet->isVisible(); }));
    EXPECT_EQ(control<QLabel>(*sheet, "passwordReasonText")->text(), QStringLiteral("这个临时密码只能用一次，已经失效"));
    EXPECT_TRUE(control<QLineEdit>(*sheet, "passwordEdit")->text().isEmpty());
    cores.remove("ended.txt");
    cores.write("password.txt", "33334444");
    control<QLineEdit>(*sheet, "passwordEdit")->setText("3333 4444");
    control<QPushButton>(*sheet, "submitPassword")->click();
    ASSERT_TRUE(waitUntil([&] { return status->text() == QStringLiteral("已连接 · 中转"); })) << status->text().toStdString();
    EXPECT_EQ(cores.typed(), (QStringList{"11112222", "33334444"}));
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));

    cores.write("ended.txt", "@ui error=24 text=gone\n");
    control<QPushButton>(window, "nav0")->click();
    address->setText(QStringLiteral("号码 987 654 321，密码 3333 4444"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return cores.connections().size() == 3 && !client->busy(); }));
    QTest::qWait(100);
    EXPECT_FALSE(sheet->isVisible());
    EXPECT_FALSE(failed->isVisible());
    window.close();
}

// V11-01：成流后先进入终态卡片（error=14），用户在卡片上点重连时因一次性临时密码已失效报 @ui error=25 并以退出码 3 关窗：
// 主窗口只弹一次密码输入框，不叠出连接失败框
TEST(DesktopPassword, SessionCardReconnectWithExpiredTempPasswordPromptsOnce) {
    const FakeCores cores;
    cores.write("password.txt", "11112222");
    cores.write("ended.txt",
                QStringLiteral("@ui error=14 text=对方电脑上断开了这次会话\n"
                               "@ui error=25 text=这个临时密码只能用一次，已经失效\n")
                    .toUtf8());
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *status = control<QLabel>(window, "clientStatus");
    auto *sheet = control<QWidget>(window, "passwordDialog");
    auto *failed = control<QWidget>(window, "connectFailedDialog");
    auto *address = control<QLineEdit>(window, "address");
    address->setText(QStringLiteral("设备代码 987 654 321，密码 1111 2222"));
    control<QPushButton>(window, "connect")->click();

    ASSERT_TRUE(waitUntil([&] { return sheet->isVisible(); }));
    EXPECT_FALSE(failed->isVisible());
    EXPECT_EQ(control<QLabel>(*sheet, "passwordReasonText")->text(), QStringLiteral("这个临时密码只能用一次，已经失效"));
    EXPECT_EQ(cores.calls().size(), 1);

    cores.remove("ended.txt");
    cores.write("password.txt", "33334444");
    control<QLineEdit>(*sheet, "passwordEdit")->setText("3333 4444");
    control<QPushButton>(*sheet, "submitPassword")->click();
    ASSERT_TRUE(waitUntil([&] { return status->text() == QStringLiteral("已连接 · 中转"); })) << status->text().toStdString();
    EXPECT_FALSE(sheet->isVisible());
    EXPECT_FALSE(failed->isVisible());
    EXPECT_EQ(cores.calls().size(), 2);

    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    window.close();
}

// 两张浮层开着时 Tab、Shift+Tab 只在露着的那张上转（点不了的「连接」跳过）。Esc 和「取消」「关闭」一样：收起、回主页，
// 焦点回地址栏，框里的密码清掉，不再连
TEST(DesktopPassword, TabStaysInTheSheetAndEscapeGoesHomeForgettingThePassword) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *address = control<QLineEdit>(window, "address");
    auto *pages = control<QStackedWidget>(window, "pages");
    auto *sheet = control<QWidget>(window, "passwordDialog");
    auto *password = control<QLineEdit>(*sheet, "passwordEdit");
    auto *reveal = control<QPushButton>(*sheet, "togglePasswordEcho");
    auto *cancel = control<QPushButton>(*sheet, "cancelPassword");
    auto *submit = control<QPushButton>(*sheet, "submitPassword");
    const auto tab = [&](Qt::KeyboardModifiers modifiers) {
        QTest::keyClick(window.focusWidget(), Qt::Key_Tab, modifiers);
        return window.focusWidget();
    };
    address->setText("987 654 321");
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return sheet->isVisible(); }));
    EXPECT_EQ(window.focusWidget(), password);
    EXPECT_EQ(tab(Qt::NoModifier), reveal);
    EXPECT_EQ(tab(Qt::NoModifier), cancel);
    EXPECT_EQ(tab(Qt::NoModifier), password);
    EXPECT_EQ(tab(Qt::ShiftModifier), cancel);
    password->setText("1111 2222");
    EXPECT_EQ(tab(Qt::NoModifier), submit);
    EXPECT_EQ(tab(Qt::NoModifier), password);
    // 「显示密码」按下：露出来，读屏说「隐藏密码」；再按遮回去
    reveal->click();
    EXPECT_EQ(password->echoMode(), QLineEdit::Normal);
    EXPECT_EQ(reveal->accessibleName(), QStringLiteral("隐藏密码"));
    reveal->click();
    EXPECT_EQ(reveal->accessibleName(), QStringLiteral("显示密码"));
    const qsizetype launched = cores.connections().size();
    QTest::keyClick(window.focusWidget(), Qt::Key_Escape);
    EXPECT_FALSE(sheet->isVisible());
    EXPECT_FALSE(control<QWidget>(window, "modalOverlay")->isVisible());
    EXPECT_EQ(pages->currentIndex(), 0);
    EXPECT_EQ(window.focusWidget(), address);
    EXPECT_TRUE(password->text().isEmpty());
    QTest::qWait(100);
    EXPECT_EQ(cores.connections().size(), launched);
    EXPECT_TRUE(control<QLabel>(window, "clientStatus")->text().isEmpty());

    cores.write("presence.txt", "@ui error=27 text=no\\sanswer\n");
    control<QPushButton>(window, "connect")->click();
    auto *failed = control<QWidget>(window, "connectFailedDialog");
    ASSERT_TRUE(waitUntil([&] { return failed->isVisible(); }));
    auto *retry = control<QPushButton>(*failed, "retryConnect");
    auto *closeFail = control<QPushButton>(*failed, "closeFail");
    EXPECT_EQ(window.focusWidget(), retry);
    EXPECT_EQ(tab(Qt::NoModifier), closeFail);
    EXPECT_EQ(tab(Qt::NoModifier), retry);
    EXPECT_EQ(tab(Qt::ShiftModifier), closeFail);
    QTest::keyClick(window.focusWidget(), Qt::Key_Escape);
    EXPECT_FALSE(failed->isVisible());
    EXPECT_EQ(window.focusWidget(), address);
    window.close();
}

// 握手 3 s 没完成的提醒（error=10）核心还在接着试：连接中浮层不动，不弹失败浮层；核心随后好好退出了（这里是被停掉）也不弹。
// 提醒以后又往下走了（报了下一步），那条提醒就作废：核心随后什么原因都没说就退出，不说握手没完成
TEST(DesktopFailure, AWarningWhileTheCoreKeepsTryingIsNotAFailure) {
    const FakeCores cores;
    cores.storeKey();
    cores.write("hold.txt", "1");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *failed = control<QWidget>(window, "connectFailedDialog");
    control<QLineEdit>(window, "address")->setText("192.0.2.9:44100");
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return connectingNow(window) == QStringLiteral("正在握手"); }));
    client->consume("@ui error=10 text=handshake\n");
    EXPECT_EQ(connectingNow(window), QStringLiteral("正在握手"));
    EXPECT_FALSE(failed->isVisible());
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    QTest::qWait(100);
    EXPECT_FALSE(failed->isVisible());
    EXPECT_FALSE(control<QWidget>(window, "modalOverlay")->isVisible());

    cores.remove("hold.txt");
    cores.write("reject.txt", "@ui error=10 text=handshake\n@ui phase=negotiate path=direct secure=1 reconnects=0\n");
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return failed->isVisible(); }));
    EXPECT_EQ(control<QLabel>(*failed, "dialogTitle")->text(), QStringLiteral("本机没法显示画面"));
    window.close();
}

// 英文界面：两张浮层上的原因、标题、正文都照设计稿的英文；秒数分单复数
TEST(DesktopLanguage, EnglishPasswordAndFailureSheetsUseTheDesignCopy) {
    const struct English {
        English() { ashdesk::useLanguage(2); }
        ~English() { ashdesk::useLanguage(1); }
    } english;
    const FakeCores cores;
    cores.storeKey();
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *failed = control<QWidget>(window, "connectFailedDialog");
    auto *sheet = control<QWidget>(window, "passwordDialog");
    QStringList texts;
    const struct {
        const char *line;
        const char *title;
        const char *body;
    } cases[]{{"error=23 wait=1 text=x", "Try again later", "Too many attempts. Try again in 1 second."},
              {"error=23 wait=45 text=x", "Try again later", "Too many attempts. Try again in 45 seconds."},
              {"error=23 wait=900 text=x", "Try again later", "Too many attempts. Try again in about 15 minutes."},
              {"error=26 text=x", "Device not found", "The device is offline, or the device code is wrong."},
              {"error=11 text=x", "Can't display the remote screen", "Decoding or display failed. Diagnostics shows why."}};
    control<QLineEdit>(window, "address")->setText("192.0.2.9:44100");
    for (const auto &each : cases) {
        cores.write("reject.txt", QByteArray("@ui ") + each.line + '\n');
        control<QPushButton>(window, "connect")->click();
        ASSERT_TRUE(waitUntil([&] { return failed->isVisible(); })) << each.line;
        EXPECT_EQ(control<QLabel>(*failed, "dialogTitle")->text(), each.title) << each.line;
        EXPECT_EQ(control<QLabel>(*failed, "failBody")->text(), each.body) << each.line;
        texts << screenTexts(*failed);
        control<QPushButton>(*failed, "closeFail")->click();
    }
    cores.write("reject.txt", "@ui error=2 text=x\n");
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return sheet->isVisible(); }));
    EXPECT_EQ(control<QLabel>(*sheet, "dialogTitle")->text(), "Enter password");
    EXPECT_EQ(control<QLabel>(*sheet, "passwordReasonText")->text(), "They no longer trust this device. Enter a password.");
    texts << screenTexts(*sheet);
    control<QPushButton>(*sheet, "cancelPassword")->click();
    expectNoChinese(texts);
    window.close();
}

// 和 RustDesk、ToDesk 一样打开就有号码：程序入口在窗口显示之后调 goOnline，不用先去点“启动主机”
TEST(DesktopNumber, OpeningTheProgramPutsThisComputerOnlineUnlessNumberConnectionIsOff) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    auto *codeLabel = control<QLabel>(window, "localCode");
    auto *password = control<QLabel>(window, "localPassword");
    EXPECT_FALSE(host->busy());
    EXPECT_TRUE(control<QWidget>(window, "localNumber")->isHidden());

    window.goOnline();
    ASSERT_TRUE(waitUntil([&] { return codeLabel->text() == "123 456 789" && !password->text().isEmpty(); }));
    EXPECT_FALSE(control<QWidget>(window, "localNumber")->isHidden());
    EXPECT_TRUE(control<QLabel>(window, "hostName")->isHidden());
    const qsizetype launched = cores.calls().size();
    EXPECT_TRUE(cores.calls().constLast().contains(" --number --number-file ")) << cores.calls().constLast().toStdString();
    EXPECT_TRUE(cores.calls().constLast().contains(" --password")) << cores.calls().constLast().toStdString();
    // 已经在线：再调一次不另起一个
    window.goOnline();
    EXPECT_EQ(cores.calls().size(), launched);

    // 关了“允许用本机号码连接”：打开时不上线，主机要自己去启动
    control<QPushButton>(window, "nav0")->click();
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    control<QCheckBox>(window, "numberHost")->setChecked(false);
    window.goOnline();
    constexpr int kSettleMs = 100;
    QTest::qWait(kSettleMs);
    EXPECT_FALSE(host->busy());
    EXPECT_EQ(cores.calls().size(), launched);

    // 这个会话里采不到屏幕（远程桌面会话）：主机报完就退出。主页上没有号码，状态栏要说明为什么，不能只是悄悄没有
    control<QCheckBox>(window, "numberHost")->setChecked(true);
    cores.write("noscreen.txt", "1");
    control<QPushButton>(window, "nav0")->click();
    window.goOnline();
    auto *message = control<QLabel>(window, "message");
    ASSERT_TRUE(waitUntil([&] { return cores.calls().size() == launched + 1 && !host->busy() && !message->text().isEmpty(); }));
    EXPECT_EQ(message->text(), QStringLiteral("这个会话里采不到屏幕，本机没有上线。远程桌面会话里会这样；主机由系统服务运行时不受影响"));
    EXPECT_FALSE(control<QWidget>(window, "status")->isHidden());
    EXPECT_TRUE(control<QWidget>(window, "localNumber")->isHidden());
    window.close();
}

TEST(DesktopPaired, DevicesPageListsPairedDevicesAndChangesGoThroughTheHostCore) {
    const FakeCores cores;
    const QByteArray laptop = QStringLiteral("@ui device id=00112233445566778899aabbccddeeff name=书房\\s笔记本 perms=%1 "
                                             "paired=1762000000 temp=0\n")
                                  .toUtf8();
    const QByteArray phone = "@ui device id=ffeeddccbbaa99887766554433221100 name=Phone perms=%1 paired=1762500000 temp=1\n";
    const auto list = [&](const QByteArray &laptopPerms, const QByteArray &phonePerms) {
        QByteArray devices = QByteArray(laptop).replace("%1", laptopPerms);
        if (!phonePerms.isEmpty()) devices += QByteArray(phone).replace("%1", phonePerms);
        cores.write("devices.txt", devices);
    };
    list("control,files,clipboard", "control,files,clipboard,audio,mic,curtain,restart");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *allDevices = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    const auto permBtn = [&](const char *prefix) {
        return findChildWithPrefix<QPushButton>(*allDevices, QStringLiteral("devicePerms-dev_%1").arg(prefix));
    };
    const auto moreBtn = [&](const char *prefix) {
        return findChildWithPrefix<QPushButton>(*allDevices, QStringLiteral("deviceMore-dev_%1").arg(prefix));
    };
    auto *permDlg = control<QWidget>(window, "devicePermDialog");
    const auto box = [&](const char *name) { return permDlg->findChild<QCheckBox *>(name); };
    const auto checked = [&](const char *name) { return box(name) && box(name)->isChecked(); };
    const auto messageIs = [&](const QString &text) { return control<QLabel>(window, "message")->text() == text; };
    control<QPushButton>(window, "nav1")->click();
    ASSERT_TRUE(waitUntil([&] { return permBtn("00112233") != nullptr; }));
    EXPECT_EQ(allDevices->itemCount(), 2);
    EXPECT_EQ(findChildWithPrefix<QLabel>(*allDevices, QStringLiteral("deviceName-dev_00112233"))->text(),
              QStringLiteral("书房 笔记本"));
    EXPECT_EQ(findChildWithPrefix<QLabel>(*allDevices, QStringLiteral("deviceName-dev_ffeeddcc"))->text(),
              QStringLiteral("Phone"));
    EXPECT_EQ(permBtn("00112233")->text(), QStringLiteral("控制 · 传文件 · 剪贴板"));
    EXPECT_TRUE(permBtn("00112233")->accessibleName().contains(QStringLiteral("书房 笔记本")));
    EXPECT_EQ(permBtn("ffeeddcc")->text(), QStringLiteral("控制 · 传文件 · 剪贴板 +4"));
    ASSERT_NE(moreBtn("ffeeddcc"), nullptr);
    EXPECT_FALSE(moreBtn("ffeeddcc")->accessibleName().isEmpty());

    permBtn("00112233")->click();
    ASSERT_TRUE(permDlg->isVisible());
    for (const char *granted : {"permCheck-control", "permCheck-files", "permCheck-clipboard"})
        EXPECT_TRUE(checked(granted)) << granted;
    for (const char *denied : {"permCheck-audio", "permCheck-mic", "permCheck-curtain", "permCheck-forward"})
        EXPECT_FALSE(checked(denied)) << denied;
    EXPECT_EQ(permDlg->findChildren<QCheckBox *>(QRegularExpression("^permCheck-")).size(), 8);
    EXPECT_TRUE(permDlg->findChild<QPushButton *>("presetCustom")->isChecked());
    permDlg->findChild<QPushButton *>("cancelPerm")->click();
    EXPECT_TRUE(permDlg->isHidden());

    snapshot(window, "paired");
    window.resize(640, 480);
    QTest::qWait(30);
    auto *scroll = qobject_cast<QScrollArea *>(control<QStackedWidget>(window, "pages")->currentWidget());
    ASSERT_NE(scroll, nullptr);
    EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);
    EXPECT_EQ(permBtn("00112233"), nullptr);
    ASSERT_NE(moreBtn("00112233"), nullptr);
    EXPECT_TRUE(moreBtn("00112233")->isVisible());
    snapshot(window, "paired-small");
    window.resize(1120, 740);
    QTest::qWait(30);
    ASSERT_NE(permBtn("00112233"), nullptr);
    EXPECT_TRUE(permBtn("00112233")->isVisible());
    EXPECT_TRUE(moreBtn("00112233")->isVisible());

    // 假核心不改设备表：每次点之前先把“改完以后核心会列出的内容”写好，界面重新取到的就是它。
    // 这一栏从点下去到按新列表重画完之前不可点，等它恢复可点就是重画完了
    const auto change = [&](const char *prefix, const char *checkName) {
        permBtn(prefix)->click();
        EXPECT_TRUE(permDlg->isVisible());
        box(checkName)->click();
        permDlg->findChild<QPushButton *>("savePerm")->click();
        EXPECT_FALSE(allDevices->isEnabled());
        return waitUntil([&] { return allDevices->isEnabled(); });
    };
    list("control,clipboard", "control,files,clipboard,audio,mic,curtain,restart");
    ASSERT_TRUE(change("00112233", "permCheck-files"));
    EXPECT_TRUE(messageIs(QStringLiteral("设备权限已更新，下次连接生效")));
    EXPECT_EQ(permBtn("00112233")->text(), QStringLiteral("控制 · 剪贴板"));
    EXPECT_TRUE(cores.calls().contains("--device-perm 00112233445566778899aabbccddeeff control,clipboard"));
    // 核心列设备时八项全有也是逐项列出来，不写 all
    const QByteArray everything = "control,files,clipboard,audio,mic,curtain,forward,restart";
    list("control,clipboard", everything);
    ASSERT_TRUE(change("ffeeddcc", "permCheck-forward"));
    EXPECT_EQ(permBtn("ffeeddcc")->text(), QStringLiteral("完全访问"));
    EXPECT_TRUE(cores.calls().contains("--device-perm ffeeddccbbaa99887766554433221100 all"));
    list("clipboard", everything);
    ASSERT_TRUE(change("00112233", "permCheck-control"));
    list("view", everything);
    ASSERT_TRUE(change("00112233", "permCheck-clipboard"));
    EXPECT_EQ(permBtn("00112233")->text(), QStringLiteral("仅看画面"));
    EXPECT_TRUE(cores.calls().contains("--device-perm 00112233445566778899aabbccddeeff view"));

    list("view", {});
    ASSERT_TRUE(triggerRowMenuItem(window, moreBtn("ffeeddcc"), "rowMenuUnpairBtn"));
    auto *danger = control<ashdesk::ConfirmDangerSheet>(window, "deviceDangerSheet");
    ASSERT_TRUE(danger->isVisible());
    danger->confirmButton()->click();
    ASSERT_TRUE(waitUntil([&] { return allDevices->isEnabled() && permBtn("ffeeddcc") == nullptr; }));
    EXPECT_TRUE(messageIs(QStringLiteral("已撤销与「Phone」的配对")));
    EXPECT_NE(permBtn("00112233"), nullptr);
    EXPECT_TRUE(cores.calls().contains("--revoke ffeeddccbbaa99887766554433221100 --ui-control"));

    cores.write("devices.txt", {});
    control<QPushButton>(window, "nav1")->click();
    ASSERT_TRUE(waitUntil([&] { return !permBtn("00112233"); }));
    EXPECT_EQ(control<QLabel>(*allDevices, "collectionEmpty")->text(),
              QStringLiteral("尚无设备，点「添加设备」或「配对」开始"));
    control<QPushButton>(window, "devTabPaired")->click();
    EXPECT_EQ(control<QLabel>(*allDevices, "collectionEmpty")->text(),
              QStringLiteral("尚无已配对设备，点右上角「配对」添加信任设备"));
    window.close();
}

// N4：主机在跑的时候设备表在它手里。另起进程改文件它不知道（吊销不生效，下次存盘还会盖回去），
// 所以列表、改权限、吊销都经控制管道问它；主机停了才照旧另起 adrd_host --devices 这类进程
TEST(DesktopPaired, RunningHostOwnsTheDeviceTableAndAnswersThroughTheControlPipe) {
    const FakeCores cores;
    const QByteArray laptop = QStringLiteral("@ui device id=00112233445566778899aabbccddeeff name=书房\\s笔记本 perms=%1 "
                                             "paired=1762000000 temp=0\n")
                                  .toUtf8();
    const QByteArray phone = "@ui device id=ffeeddccbbaa99887766554433221100 name=Phone perms=control,files paired=1762500000 temp=1\n";
    const auto list = [&](const QByteArray &laptopPerms, bool withPhone) {
        cores.write("devices.txt", QByteArray(laptop).replace("%1", laptopPerms) + (withPhone ? phone : QByteArray()));
    };
    list("control,files,clipboard", true);
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    const CoreOutput hostOutput(host);
    auto *message = control<QLabel>(window, "message");
    auto *allDevices = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    const auto permBtn = [&](const char *prefix) {
        return findChildWithPrefix<QPushButton>(*allDevices, QStringLiteral("devicePerms-dev_%1").arg(prefix));
    };
    const auto moreBtn = [&](const char *prefix) {
        return findChildWithPrefix<QPushButton>(*allDevices, QStringLiteral("deviceMore-dev_%1").arg(prefix));
    };
    auto *permDlg = control<QWidget>(window, "devicePermDialog");
    const auto sent = [&](const char *command) { return commandsSeen(hostOutput.text()).contains(QLatin1String(command)); };
    const auto change = [&](const char *prefix, const char *checkName) {
        permBtn(prefix)->click();
        EXPECT_TRUE(permDlg->isVisible());
        permDlg->findChild<QCheckBox *>(checkName)->click();
        permDlg->findChild<QPushButton *>("savePerm")->click();
        EXPECT_FALSE(allDevices->isEnabled());
        return waitUntil([&] { return allDevices->isEnabled(); });
    };
    const auto revoke = [&](const char *prefix, const QString &outcome) {
        if (!triggerRowMenuItem(window, moreBtn(prefix), "rowMenuUnpairBtn")) return false;
        auto *danger = control<ashdesk::ConfirmDangerSheet>(window, "deviceDangerSheet");
        if (!danger->isVisible()) return false;
        danger->confirmButton()->click();
        return waitUntil([&] {
            return moreBtn(prefix) ? moreBtn(prefix)->isEnabled() : true;
        }) && waitUntil([&] { return message->text() == outcome; });
    };
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));

    // 打开设备页：问在跑的主机，一台一行，收到 devices n=… 才画
    control<QPushButton>(window, "nav1")->click();
    ASSERT_TRUE(waitUntil([&] { return permBtn("00112233") != nullptr; }));
    EXPECT_TRUE(sent("devices"));
    EXPECT_EQ(findChildWithPrefix<QLabel>(*allDevices, QStringLiteral("deviceName-dev_00112233"))->text(),
              QStringLiteral("书房 笔记本"));
    EXPECT_EQ(findChildWithPrefix<QLabel>(*allDevices, QStringLiteral("deviceName-dev_ffeeddcc"))->text(),
              QStringLiteral("Phone"));
    EXPECT_EQ(permBtn("00112233")->text(), QStringLiteral("控制 · 传文件 · 剪贴板"));

    // 改权限：发 device-perm，主机答了再按它的设备表重画
    list("control,clipboard", true);
    ASSERT_TRUE(change("00112233", "permCheck-files"));
    EXPECT_EQ(message->text(), QStringLiteral("设备权限已更新，下次连接生效"));
    EXPECT_EQ(permBtn("00112233")->text(), QStringLiteral("控制 · 剪贴板"));
    EXPECT_TRUE(sent("device-perm 00112233445566778899aabbccddeeff control,clipboard"));
    // 主机说没改成：照说，再按主机手里的实际内容画回去
    cores.write("device-perm.txt", "@ui device-perm ok=0\n");
    ASSERT_TRUE(change("00112233", "permCheck-clipboard"));
    EXPECT_EQ(message->text(), QStringLiteral("设备权限修改失败"));
    EXPECT_EQ(permBtn("00112233")->text(), QStringLiteral("控制 · 剪贴板"));
    EXPECT_TRUE(sent("device-perm 00112233445566778899aabbccddeeff control"));
    cores.remove("device-perm.txt");

    // 吊销：确认以后发 revoke（设备号是完整的）
    list("control,clipboard", false);
    ASSERT_TRUE(revoke("ffeeddcc", QStringLiteral("已撤销与「Phone」的配对")));
    EXPECT_TRUE(sent("revoke ffeeddccbbaa99887766554433221100"));
    EXPECT_EQ(permBtn("ffeeddcc"), nullptr);
    EXPECT_NE(permBtn("00112233"), nullptr);
    // 吊销了、可是设备表存不下来（fail-closed 不删记录）；设备表里已经没有这台：各说一句
    cores.write("revoked.txt", "@ui revoked ok=0 id=00112233 error=store\n");
    ASSERT_TRUE(revoke("00112233", QStringLiteral("已撤销配对，但设备表没能保存，主机重启后这台设备会回来")));
    EXPECT_NE(permBtn("00112233"), nullptr);
    cores.write("revoked.txt", "@ui revoked ok=0 error=none\n");
    ASSERT_TRUE(revoke("00112233", QStringLiteral("设备表里已经没有这台设备")));
    cores.remove("revoked.txt");
    // 从头到尾没有另起改设备表的进程：假核心只被拉起过主机那一次
    ASSERT_EQ(cores.calls().size(), 1);

    // 主机停了：设备表在盘上，照旧另起进程去列、去改
    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    list("control", false);
    control<QPushButton>(window, "nav1")->click();
    ASSERT_TRUE(waitUntil([&] { return permBtn("00112233") && permBtn("00112233")->text() == QStringLiteral("控制"); }));
    EXPECT_TRUE(cores.calls().contains("--devices --ui-control"));
    ASSERT_TRUE(revoke("00112233", QStringLiteral("已撤销与「书房 笔记本」的配对")));
    EXPECT_TRUE(cores.calls().contains("--revoke 00112233445566778899aabbccddeeff --ui-control"));
    window.close();
}

TEST(DesktopPaired, PermSavedMessageRefreshesOpenDevicesPageWithoutToast) {
    const FakeCores cores;
    cores.write("devices.txt",
                "@ui device id=00112233445566778899aabbccddeeff name=Studio perms=control paired=1762000000 temp=0\n");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    auto *devicesView = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    auto *message = control<QLabel>(window, "message");

    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));

    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "devTabPaired")->click();
    ASSERT_TRUE(waitUntil([&] {
        auto *btn = findChildWithPrefix<QPushButton>(*devicesView, QStringLiteral("devicePerms-dev_00112233"));
        return btn && btn->text() == QStringLiteral("控制");
    }));

    const QString prevMessage = message->text();
    cores.write("devices.txt",
                "@ui device id=00112233445566778899aabbccddeeff name=Studio perms=control,files paired=1762000000 temp=0\n");
    host->consume("@ui perm-saved id=00112233 perms=control,files\n");
    ASSERT_TRUE(waitUntil([&] {
        auto *btn = findChildWithPrefix<QPushButton>(*devicesView, QStringLiteral("devicePerms-dev_00112233"));
        return btn && btn->text() == QStringLiteral("控制 · 传文件") &&
               btn->toolTip() == QStringLiteral("控制、传文件");
    }));
    EXPECT_EQ(devicesView->itemCount(), 1);
    EXPECT_EQ(message->text(), prevMessage);

    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopPaired, DevicePermissionsDialogPresetsAndNarrowLayout) {
    const FakeCores cores;
    const QByteArray laptop =
        QStringLiteral("@ui device id=00112233445566778899aabbccddeeff name=Office\\sLaptop perms=%1 paired=1762000000 temp=0\n")
            .toUtf8();
    const auto list = [&](const QByteArray &perms) { cores.write("devices.txt", QByteArray(laptop).replace("%1", perms)); };
    list("control,files,clipboard");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    const CoreOutput hostOutput(host);
    auto *message = control<QLabel>(window, "message");
    auto *allDevices = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    auto *permDlg = control<QWidget>(window, "devicePermDialog");
    const auto permBtn = [&] { return findChildWithPrefix<QPushButton>(*allDevices, QStringLiteral("devicePerms-dev_00112233")); };
    const auto moreBtn = [&] { return findChildWithPrefix<QPushButton>(*allDevices, QStringLiteral("deviceMore-dev_00112233")); };
    const auto scrollsSideways = [&] {
        auto *scroll = qobject_cast<QScrollArea *>(control<QStackedWidget>(window, "pages")->currentWidget());
        return !scroll || scroll->horizontalScrollBar()->maximum() > 0;
    };

    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    control<QPushButton>(window, "nav1")->click();
    ASSERT_TRUE(waitUntil([&] { return permBtn() != nullptr; }));

    // 弹窗打开按设备掩码复位预设，点「取消」不发 device-perm
    permBtn()->click();
    ASSERT_TRUE(permDlg->isVisible());
    EXPECT_TRUE(permDlg->findChild<QPushButton *>("presetCustom")->isChecked());
    permDlg->findChild<QPushButton *>("presetView")->click();
    EXPECT_FALSE(permDlg->findChild<QCheckBox *>("permCheck-control")->isChecked());
    permDlg->findChild<QPushButton *>("presetCustom")->click();
    EXPECT_TRUE(permDlg->findChild<QCheckBox *>("permCheck-files")->isChecked());
    permDlg->findChild<QPushButton *>("cancelPerm")->click();
    EXPECT_TRUE(permDlg->isHidden());
    EXPECT_FALSE(commandsSeen(hostOutput.text()).contains(QStringLiteral("device-perm 00112233445566778899aabbccddeeff view")));

    // 再次打开确认已复位为原权限；切「仅看画面」并保存发送 view
    permBtn()->click();
    ASSERT_TRUE(permDlg->isVisible());
    EXPECT_TRUE(permDlg->findChild<QCheckBox *>("permCheck-files")->isChecked());
    permDlg->findChild<QPushButton *>("presetView")->click();
    list("view");
    permDlg->findChild<QPushButton *>("savePerm")->click();
    EXPECT_FALSE(allDevices->isEnabled());
    ASSERT_TRUE(waitUntil([&] { return allDevices->isEnabled(); }));
    EXPECT_TRUE(commandsSeen(hostOutput.text()).contains(QStringLiteral("device-perm 00112233445566778899aabbccddeeff view")));
    EXPECT_EQ(message->text(), QStringLiteral("设备权限已更新，下次连接生效"));
    EXPECT_EQ(permBtn()->text(), QStringLiteral("仅看画面"));

    // 窄断点（640 / 700 / 759 < 760）隐藏行内 .pset 摘要按钮并把「权限…」收进「⋯」菜单，不出现水平滚动条；从菜单点「权限…」保存完全访问
    for (int width : {640, 700, 759}) {
        window.resize(width, 480);
        QTest::qWait(30);
        EXPECT_FALSE(scrollsSideways()) << width;
        EXPECT_EQ(permBtn(), nullptr) << width;
        ASSERT_NE(moreBtn(), nullptr) << width;
        EXPECT_TRUE(moreBtn()->isVisible()) << width;
    }
    ASSERT_TRUE(triggerRowMenuItem(window, moreBtn(), "rowMenuPermBtn"));
    ASSERT_TRUE(permDlg->isVisible());
    permDlg->findChild<QPushButton *>("presetFull")->click();
    list("control,files,clipboard,audio,mic,curtain,forward,restart");
    permDlg->findChild<QPushButton *>("savePerm")->click();
    ASSERT_TRUE(waitUntil([&] { return allDevices->isEnabled(); }));
    EXPECT_TRUE(commandsSeen(hostOutput.text()).contains(QStringLiteral("device-perm 00112233445566778899aabbccddeeff all")));

    // 达到断点宽度（760 / 800 >= 760）恢复行内 .pset 摘要按钮，菜单不再重复列出「权限…」，依然无水平滚动条
    for (int width : {760, 800}) {
        window.resize(width, 520);
        QTest::qWait(30);
        EXPECT_FALSE(scrollsSideways()) << width;
        ASSERT_NE(permBtn(), nullptr) << width;
        EXPECT_TRUE(permBtn()->isVisible()) << width;
        EXPECT_TRUE(moreBtn()->isVisible()) << width;
        EXPECT_EQ(openAndFindRowMenuButton(window, moreBtn(), "rowMenuPermBtn"), nullptr) << width;
        if (auto *menu = window.findChild<ashdesk::DeviceRowMenu *>("deviceRowMenu")) menu->hide();
    }
    EXPECT_EQ(permBtn()->text(), QStringLiteral("完全访问"));
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

// N4（号码连接设计 §4.5）：用密码连进来的设备，被控端可以点“信任这台设备”，以后它按号码连不用输密码。
// 确认后发的是弹框那一刻那台的设备号（trust 设备号）：确认框开着时会话换了人，主机认得出来、不信任新来的那台
TEST(DesktopTrust, PasswordSessionOffersTrustOnTheHostPageAndInTheTrayAndReportsTheOutcome) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    const CoreOutput hostOutput(host);
    auto *message = control<QLabel>(window, "message");
    auto *trust = control<QPushButton>(window, "trustDevice");
    const auto *trayTrust = window.findChild<QAction *>("trayTrust");           // 桌面没有系统托盘时没有这一项
    const QByteArray laptop = "00112233445566778899aabbccddeeff";
    const QByteArray phone = "ffeeddccbbaa99887766554433221100";
    // 主机的 phase 行（照真主机的 ui_report）：用密码连进来、对方记得住密钥的临时设备带 trust=1 和它的设备号，别的 trust=0
    const auto session = [](const QByteArray &name, const QByteArray &device) {
        return "@ui phase=stream peer=192.0.2.7:50000 name=" + name + " perms=control,files trust=" +
               (device.isEmpty() ? QByteArray("0") : "1 dev=" + device) + "\n";
    };
    const auto offered = [&] { return !trust->isHidden() && (trayTrust == nullptr || trayTrust->isVisible()); };
    const auto withdrawn = [&] { return trust->isHidden() && (trayTrust == nullptr || !trayTrust->isVisible()); };
    // 发给主机的 trust 命令，一次一项
    const auto requests = [&] { return commandsSeen(hostOutput.text()).filter(QRegularExpression(QStringLiteral("^trust( |$)"))); };
    // 挂了的时候 gtest 把 QString 打成一串 UTF-16 字节，比 std::string 看得清
    const auto trusting = [](const QByteArray &device) { return "trust " + device.toStdString(); };
    QStringList questions;
    const auto answer = [&](QMessageBox::StandardButton button) {
        QTimer::singleShot(0, &window, [&questions, button] {
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            ASSERT_NE(dialog, nullptr);
            questions << dialog->text();
            dialog->button(button)->click();
        });
    };
    constexpr int kSettleMs = 150;
    control<QPushButton>(window, "nav0")->click();
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    EXPECT_TRUE(withdrawn());

    // 已配对的设备、用共享密钥连进来的（trust=0；老主机不带这一项）：没有入口
    host->consume(session("Laptop", {}));
    EXPECT_TRUE(withdrawn());
    host->consume("@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control,files\n");
    EXPECT_TRUE(withdrawn());
    // trust=1 却不带设备号：是不认 trust 设备号 的旧版主机，界面发不出它认得的命令，也不给入口
    host->consume("@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control,files trust=1\n");
    EXPECT_TRUE(withdrawn());
    // 用密码连进来的临时设备：主页“本设备”卡片和托盘菜单里各有一个入口
    host->consume(session("Laptop", laptop));
    EXPECT_TRUE(offered());
    EXPECT_EQ(trust->text(), QStringLiteral("信任这台设备"));
    snapshot(window, "host-trust");

    // 点了先确认，说清楚后果；取消就什么都不发
    answer(QMessageBox::Cancel);
    trust->click();
    ASSERT_EQ(questions.size(), 1);
    EXPECT_EQ(questions[0], QStringLiteral("信任 Laptop？以后它按设备代码连接本机不用输密码，可以在设备列表里撤销。"));
    QTest::qWait(kSettleMs);
    EXPECT_TRUE(requests().isEmpty());
    // 确认了才发，带着这一台的设备号。主机答成了：状态栏说一声；它随后把 phase 那一行带着 trust=0 再发一遍，入口收起
    cores.write("trusted.txt", "@ui trusted ok=1 name=Laptop id=00112233\n" + session("Laptop", {}));
    answer(QMessageBox::Yes);
    trust->click();
    ASSERT_TRUE(waitUntil([&] { return requests().size() == 1 && withdrawn(); }));
    EXPECT_EQ(requests().constLast().toStdString(), trusting(laptop));
    EXPECT_EQ(message->text(), QStringLiteral("已信任 Laptop"));
    // 结果都说在状态栏里：读屏读到的得是这句话本身，不是一个固定的名字
    auto *spoken = QAccessible::queryAccessibleInterface(message);
    ASSERT_NE(spoken, nullptr);
    EXPECT_EQ(spoken->text(QAccessible::Name), message->text());
    cores.remove("trusted.txt");

    // 确认框开着的时候会话换了人：Laptop 断开，Phone 用密码连进来（新的 phase 行照常进来）。点“信任”发出去的还是
    // 弹框时 Laptop 的设备号；主机认出不是现在这台，回 changed：界面说明没有信任新来的。入口照新的 phase 行，Phone 也能信任
    const QString changed = QStringLiteral("确认时的那台已经断开，换了别的设备连进来，没有信任新来的这台");
    cores.write("trusted.txt", "@ui trusted ok=0 error=changed\n");
    host->consume(session("Laptop", laptop));
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        ASSERT_NE(dialog, nullptr);
        questions << dialog->text();
        host->consume("@ui phase=listening\n" + session("Phone", phone));
        dialog->button(QMessageBox::Yes)->click();
    });
    trust->click();
    ASSERT_TRUE(waitUntil([&] { return message->text() == changed; })) << message->text().toStdString();
    EXPECT_TRUE(questions.constLast().startsWith(QStringLiteral("信任 Laptop？"))) << questions.constLast().toStdString();
    ASSERT_EQ(requests().size(), 2);
    EXPECT_EQ(requests().constLast().toStdString(), trusting(laptop));
    EXPECT_TRUE(offered());
    cores.remove("trusted.txt");
    // 再点一次，确认的就是现在这台：发的是 Phone 的设备号
    cores.write("trusted.txt", "@ui trusted ok=1 name=Phone id=ffeeddcc\n" + session("Phone", {}));
    answer(QMessageBox::Yes);
    trust->click();
    ASSERT_TRUE(waitUntil([&] { return requests().size() == 3 && withdrawn(); }));
    EXPECT_TRUE(questions.constLast().startsWith(QStringLiteral("信任 Phone？"))) << questions.constLast().toStdString();
    EXPECT_EQ(requests().constLast().toStdString(), trusting(phone));
    EXPECT_EQ(message->text(), QStringLiteral("已信任 Phone"));
    cores.remove("trusted.txt");

    // 托盘菜单里的入口同样先确认、带设备号。这回主机说现在没有用密码连进来的会话（假主机本来就没有会话）
    if (trayTrust != nullptr) {
        host->consume(session("Laptop", laptop));
        answer(QMessageBox::Yes);
        window.findChild<QAction *>("trayTrust")->trigger();
        ASSERT_TRUE(waitUntil([&] { return message->text() == QStringLiteral("现在没有用密码连进来的设备，没有可以信任的"); }));
        ASSERT_EQ(requests().size(), 4);
        EXPECT_EQ(requests().constLast().toStdString(), trusting(laptop));
        EXPECT_EQ(questions.size(), 5);
    }
    // 没成的三种原因各说一句；界面不认得的原因也有话说
    host->consume("@ui trusted ok=0 error=old-client\n");
    EXPECT_NE(message->text(), QStringLiteral("现在没有用密码连进来的设备，没有可以信任的"));
    host->consume("@ui trusted ok=0 error=none\n");
    EXPECT_EQ(message->text(), QStringLiteral("现在没有用密码连进来的设备，没有可以信任的"));
    host->consume("@ui trusted ok=0 error=old-client\n");
    EXPECT_EQ(message->text(), QStringLiteral("对方的程序太旧，记不住密钥，没法信任它"));
    host->consume("@ui trusted ok=0 error=store\n");
    EXPECT_EQ(message->text(), QStringLiteral("设备表没能保存，没有信任成功"));
    host->consume("@ui trusted ok=0 error=later\n");
    EXPECT_EQ(message->text(), QStringLiteral("没有信任成功"));

    // 会话结束、主机停了：入口收起
    host->consume(session("Laptop", laptop));
    EXPECT_TRUE(offered());
    host->consume("@ui phase=listening\n");
    EXPECT_TRUE(withdrawn());
    host->consume(session("Laptop", laptop));
    EXPECT_TRUE(offered());
    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    EXPECT_TRUE(withdrawn());
    window.close();
}

// N4 + UI-A4：高级设置 → 安全里的固定密码。设没设由在跑的主机说了算；界面经双输入校验弹窗设置、经二次确认弹窗清除，自己不存
TEST(DesktopFixedPassword, SecurityTabSetsAndClearsItThroughTheRunningHostAndExplainsFailures) {
    const FakeCores cores;
    const QString path = cores.directory.filePath("desktop.ini");
    QSettings settings(path, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    const CoreOutput hostOutput(host);
    auto *message = control<QLabel>(window, "message");
    auto *state = control<QLabel>(window, "fixedState");
    auto *set = control<QPushButton>(window, "setFixed");
    auto *clear = control<QPushButton>(window, "clearFixed");
    auto *numberHost = control<QCheckBox>(window, "numberHost");
    auto *fixedDlg = control<QWidget>(window, "fixedPasswordDialog");
    auto *fp1 = control<QLineEdit>(*fixedDlg, "fixedPass1");
    auto *fp2 = control<QLineEdit>(*fixedDlg, "fixedPass2");
    auto *fpErr = control<QLabel>(*fixedDlg, "fixedPassError");
    auto *saveBtn = control<QPushButton>(*fixedDlg, "saveFixed");
    auto *clearDlg = control<QWidget>(window, "clearFixedConfirm");
    const auto start = [&] {
        control<QPushButton>(window, "startHost")->click();
        return waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); });
    };
    const auto stop = [&] {
        control<ashdesk::CoreProcess>(window, "hostCore")->stop();
        return waitUntil([&] { return !host->busy(); });
    };
    const auto sent = [&](const char *command) { return commandsSeen(hostOutput.text()).contains(QLatin1String(command)); };
    const QString unset = QStringLiteral("未设置");
    const QString isSet = QStringLiteral("已设置");
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav3")->click();

    // 读屏语义保留；状态标签不另设 accessibleName
    EXPECT_FALSE(set->accessibleName().isEmpty());
    EXPECT_FALSE(clear->accessibleName().isEmpty());
    EXPECT_TRUE(state->accessibleName().isEmpty());
    EXPECT_EQ(fp1->echoMode(), QLineEdit::Password);
    EXPECT_EQ(fp2->echoMode(), QLineEdit::Password);

    // 主机没在跑：按钮不可用，提示原因
    EXPECT_FALSE(set->isEnabled());
    EXPECT_FALSE(clear->isEnabled());
    EXPECT_TRUE(state->text().isEmpty());
    EXPECT_EQ(set->toolTip(), QStringLiteral("主机在运行时才能设置固定密码"));
    EXPECT_EQ(clear->toolTip(), set->toolTip());
    // 主机在跑但没开密码连接：一样不可用，原因不同
    numberHost->setChecked(false);
    ASSERT_TRUE(start());
    EXPECT_FALSE(set->isEnabled());
    EXPECT_TRUE(state->text().isEmpty());
    EXPECT_EQ(set->toolTip(), QStringLiteral("这个主机没开密码连接，用不了固定密码"));
    ASSERT_TRUE(stop());
    numberHost->setChecked(true);

    // 主机报未设置：点「设置…」打开双输入校验弹窗，逐类报错并保持「保存」禁用
    ASSERT_TRUE(start());
    ASSERT_TRUE(waitUntil([&] { return state->text() == unset; }));
    EXPECT_TRUE(set->isEnabled());
    EXPECT_EQ(set->text(), QStringLiteral("设置…"));
    EXPECT_TRUE(set->toolTip().isEmpty());
    EXPECT_FALSE(clear->isEnabled());
    set->click();
    ASSERT_FALSE(fixedDlg->isHidden());
    EXPECT_FALSE(saveBtn->isEnabled());

    fp1->setText("short");
    EXPECT_EQ(fpErr->text(), QStringLiteral("长度要在 8～64 个字符之间"));
    EXPECT_FALSE(saveBtn->isEnabled());
    fp1->setText(QStringLiteral("密码123456"));
    EXPECT_EQ(fpErr->text(), QStringLiteral("只能用可打印的英文字符"));
    EXPECT_FALSE(saveBtn->isEnabled());
    fp1->setText(" Summer-2026");
    EXPECT_EQ(fpErr->text(), QStringLiteral("首尾不能是空格"));
    EXPECT_FALSE(saveBtn->isEnabled());
    fp1->setText("1234-5678");
    EXPECT_EQ(fpErr->text(), QStringLiteral("不能只有数字、空格和连字符"));
    EXPECT_FALSE(saveBtn->isEnabled());
    fp1->setText("Summer-2026");
    fp2->setText("Summer-2027");
    EXPECT_EQ(fpErr->text(), QStringLiteral("两次输入不一致"));
    EXPECT_FALSE(saveBtn->isEnabled());
    fp2->setText("Summer-2026");
    EXPECT_TRUE(fpErr->text().isEmpty());
    EXPECT_TRUE(saveBtn->isEnabled());
    snapshot(window, "security-fixed");

    // 保存：发给主机并清空两框（撤销栈也为空）；主机回 set=1 后显示「已设置」「修改…」「清除…」
    saveBtn->click();
    EXPECT_TRUE(fixedDlg->isHidden());
    EXPECT_TRUE(fp1->text().isEmpty());
    EXPECT_TRUE(fp2->text().isEmpty());
    fp1->undo();
    fp2->undo();
    EXPECT_TRUE(fp1->text().isEmpty());
    EXPECT_TRUE(fp2->text().isEmpty());
    ASSERT_TRUE(waitUntil([&] { return state->text() == isSet; }));
    EXPECT_TRUE(sent("password fixed Summer-2026"));
    EXPECT_EQ(message->text(), QStringLiteral("固定密码已设置"));
    EXPECT_EQ(set->text(), QStringLiteral("修改…"));
    EXPECT_TRUE(clear->isEnabled());

    // 清除二次确认（临时密码开着）：点取消不发命令，点清除发 password fixed-clear
    clear->click();
    ASSERT_FALSE(clearDlg->isHidden());
    EXPECT_EQ(control<QLabel>(*clearDlg, "sheetBody")->text(),
              QStringLiteral("清除以后，别人要用临时密码，或者从已信任的设备连进来。"));
    control<QPushButton>(*clearDlg, "cancelClearFixed")->click();
    EXPECT_TRUE(clearDlg->isHidden());
    EXPECT_FALSE(sent("password fixed-clear"));
    clear->click();
    ASSERT_FALSE(clearDlg->isHidden());
    control<QPushButton>(*clearDlg, "confirmClearFixed")->click();
    ASSERT_TRUE(waitUntil([&] { return state->text() == unset; }));
    EXPECT_TRUE(sent("password fixed-clear"));
    EXPECT_EQ(message->text(), QStringLiteral("固定密码已清除"));
    EXPECT_FALSE(clear->isEnabled());

    // 主机报五种错误：原样提示且状态与可用性准确
    const QList<QPair<QByteArray, QString>> failures{
        {"set=0 error=weak", QStringLiteral("固定密码要 8–64 个英文字母、数字或符号，不能只有数字、空格和连字符")},
        {"set=1 error=store", QStringLiteral("固定密码没能存取，原因写在主机日志里（高级设置 → 诊断 → 打包诊断）")},
        {"set=0 error=off", QStringLiteral("这个主机没开密码连接，用不了固定密码")},
        {"set=0 error=renumbered", QStringLiteral("本机换了设备代码，原来的固定密码作废了，请重新设置")},
        {"set=1 error=locked", QStringLiteral("固定密码没有改成（locked）")}};
    for (const auto &[report, text] : failures) {
        host->consume("@ui fixed " + report + "\n");
        const bool off = report.endsWith("error=off");
        EXPECT_EQ(message->text(), text) << report.toStdString();
        EXPECT_EQ(state->text(), off ? QString() : report.startsWith("set=1") ? isSet : unset) << report.toStdString();
        EXPECT_EQ(set->isEnabled(), !off) << report.toStdString();
        EXPECT_EQ(set->toolTip(), off ? text : QString()) << report.toStdString();
    }

    // 配置文件零明文留存
    settings.sync();
    QFile stored(path);
    ASSERT_TRUE(stored.open(QIODevice::ReadOnly));
    EXPECT_FALSE(stored.readAll().contains("Summer"));

    // 主机停了：按钮不可用；带 fixed.txt 重启后报已设置但不误弹提示，弹窗内回车等同点「保存」
    ASSERT_TRUE(stop());
    EXPECT_FALSE(set->isEnabled());
    EXPECT_FALSE(clear->isEnabled());
    EXPECT_TRUE(state->text().isEmpty());
    cores.write("fixed.txt", "1");
    ASSERT_TRUE(start());
    ASSERT_TRUE(waitUntil([&] { return state->text() == isSet; }));
    EXPECT_TRUE(clear->isEnabled());
    EXPECT_TRUE(message->text().isEmpty()) << message->text().toStdString();
    set->click();
    ASSERT_FALSE(fixedDlg->isHidden());
    EXPECT_EQ(control<QLabel>(*fixedDlg, "sheetTitle")->text(), QStringLiteral("修改固定密码"));
    fp1->setText("Winter-2027");
    fp2->setText("Winter-2027");
    QTest::keyClick(fp2, Qt::Key_Return);
    EXPECT_TRUE(fixedDlg->isHidden());
    EXPECT_TRUE(fp1->text().isEmpty());
    ASSERT_TRUE(waitUntil([&] { return sent("password fixed Winter-2027"); }));
    ASSERT_TRUE(stop());
    window.close();
}

TEST(DesktopFixedPassword, ValidationChecksEveryErrorClassAndBoundary) {
    bool onSecond = true;
    EXPECT_TRUE(ashdesk::fixedPasswordError({}, {}, &onSecond).isEmpty());
    EXPECT_FALSE(onSecond);

    // 1. 非可打印 ASCII（中文与控制字符）
    EXPECT_EQ(ashdesk::fixedPasswordError(QStringLiteral("密码123456"), {}, &onSecond),
              QStringLiteral("只能用可打印的英文字符"));
    EXPECT_FALSE(onSecond);
    EXPECT_EQ(ashdesk::fixedPasswordError(QStringLiteral("Summer\t2026"), {}, &onSecond),
              QStringLiteral("只能用可打印的英文字符"));

    // 2. 首尾空格
    EXPECT_EQ(ashdesk::fixedPasswordError(QStringLiteral(" Summer-2026"), {}, &onSecond),
              QStringLiteral("首尾不能是空格"));
    EXPECT_FALSE(onSecond);
    EXPECT_EQ(ashdesk::fixedPasswordError(QStringLiteral("Summer-2026 "), {}, &onSecond),
              QStringLiteral("首尾不能是空格"));

    // 3. 长度边界（7 拒、8 过、64 过、65 拒）
    EXPECT_EQ(ashdesk::fixedPasswordError(QStringLiteral("short-1"), {}, &onSecond),
              QStringLiteral("长度要在 8～64 个字符之间"));
    EXPECT_FALSE(onSecond);
    EXPECT_TRUE(ashdesk::fixedPasswordError(QStringLiteral("Abcd-123"), QStringLiteral("Abcd-123"), &onSecond).isEmpty());
    const QString exact64 = QStringLiteral("A") + QString(63, u'9');
    EXPECT_TRUE(ashdesk::fixedPasswordError(exact64, exact64, &onSecond).isEmpty());
    EXPECT_EQ(ashdesk::fixedPasswordError(exact64 + u'z', {}, &onSecond), QStringLiteral("长度要在 8～64 个字符之间"));

    // 4. 纯数字、空格、连字符
    EXPECT_EQ(ashdesk::fixedPasswordError(QStringLiteral("1234-5678"), {}, &onSecond),
              QStringLiteral("不能只有数字、空格和连字符"));
    EXPECT_FALSE(onSecond);
    EXPECT_EQ(ashdesk::fixedPasswordError(QStringLiteral("1234 5678"), {}, &onSecond),
              QStringLiteral("不能只有数字、空格和连字符"));

    // 5. 两次输入不一致（第二框空时不抢报；非空不等时报在第二框）
    EXPECT_TRUE(ashdesk::fixedPasswordError(QStringLiteral("Summer-2026"), {}, &onSecond).isEmpty());
    EXPECT_EQ(ashdesk::fixedPasswordError(QStringLiteral("Summer-2026"), QStringLiteral("Summer-2027"), &onSecond),
              QStringLiteral("两次输入不一致"));
    EXPECT_TRUE(onSecond);
    EXPECT_EQ(ashdesk::fixedPasswordError({}, QStringLiteral("Summer-2026"), &onSecond),
              QStringLiteral("两次输入不一致"));
    EXPECT_TRUE(onSecond);

    // 与 validFixedPassword 放行集合严格一致
    for (const QString &sample : {QStringLiteral("Summer-2026"), QStringLiteral("a b c d e"),
                                  QStringLiteral("short-1"), QStringLiteral(" Summer-2026"),
                                  QStringLiteral("1234-5678"), QStringLiteral("密码123456"), exact64, exact64 + u'x'}) {
        EXPECT_EQ(ashdesk::fixedPasswordError(sample, sample).isEmpty(), ashdesk::validFixedPassword(sample))
            << sample.toStdString();
    }
}

// N4（号码连接设计 §4.3）：高级设置 → 安全里临时密码的两个开关。两项都存在主机上：界面把改动发给在跑的主机，开关照主机报回来的摆。
// 临时密码关着时主机不出码（@ui password code= 空着），主页收起密码，复制出去的只有号码
TEST(DesktopTempPassword, SwitchesFollowTheRunningHostAndTheHomePageDropsThePasswordWhileItIsOff) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    const CoreOutput hostOutput(host);
    auto *message = control<QLabel>(window, "message");
    auto *temp = control<QCheckBox>(window, "tempPassword");
    auto *keep = control<QCheckBox>(window, "tempKeep");
    auto *number = control<QPushButton>(window, "copyNumber");
    auto *copyBoth = control<QPushButton>(window, "copyBoth");
    auto *password = control<QLabel>(window, "localPassword");
    auto *reveal = control<QPushButton>(window, "showPassword");
    auto *renew = control<QPushButton>(window, "newPassword");
    auto *numberHost = control<QCheckBox>(window, "numberHost");
    const auto start = [&] {
        control<QPushButton>(window, "startHost")->click();
        return waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); });
    };
    const auto stop = [&] {
        host->stop();
        return waitUntil([&] { return !host->busy(); });
    };
    const auto sent = [&](const char *command) { return commandsSeen(hostOutput.text()).count(QLatin1String(command)); };
    // 点一个开关，等主机的答复说出一句话（先把状态栏清掉：存截图时切主题也会说“设置已保存”）
    const auto change = [&](QCheckBox *toggle) {
        window.message({});
        toggle->click();
        return waitUntil([&] { return !message->text().isEmpty(); });
    };
    const QString saved = QStringLiteral("设置已保存");
    const QString bothOff = QStringLiteral("临时密码关着，也没设固定密码：现在只有信任过的设备能用设备代码连进来");
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav3")->click();

    // 两个开关读屏都叫得出名字
    for (QCheckBox *toggle : {temp, keep}) {
        auto *spoken = QAccessible::queryAccessibleInterface(toggle);
        ASSERT_NE(spoken, nullptr);
        EXPECT_FALSE(spoken->text(QAccessible::Name).isEmpty());
    }
    // 主机没在跑：没处改。开关不可用，提示里说为什么
    EXPECT_FALSE(temp->isEnabled());
    EXPECT_FALSE(keep->isEnabled());
    EXPECT_EQ(temp->toolTip(), QStringLiteral("主机在运行时才能设置临时密码"));
    EXPECT_EQ(keep->toolTip(), temp->toolTip());
    // 主机在跑、可是没开号码连接（也就没开连接密码，不报 @ui temp）：一样不可用，原因不同
    numberHost->setChecked(false);
    ASSERT_TRUE(start());
    EXPECT_FALSE(temp->isEnabled());
    EXPECT_FALSE(keep->isEnabled());
    EXPECT_EQ(temp->toolTip(), QStringLiteral("这个主机没开密码连接，用不了临时密码"));
    EXPECT_EQ(keep->toolTip(), temp->toolTip());
    ASSERT_TRUE(stop());
    numberHost->setChecked(true);

    // 主机报临时密码开着、用过就换：开关照着摆，可以改了。主机启动时报的那一条不说“设置已保存”
    ASSERT_TRUE(start());
    ASSERT_TRUE(waitUntil([&] { return temp->isEnabled(); }));
    EXPECT_TRUE(temp->isChecked());
    EXPECT_TRUE(keep->isEnabled());
    EXPECT_FALSE(keep->isChecked());
    EXPECT_TRUE(temp->toolTip().isEmpty());
    EXPECT_TRUE(message->text().isEmpty()) << message->text().toStdString();

    // 用过以后不换：发 password temp keep，主机答了才算
    ASSERT_TRUE(change(keep));
    EXPECT_EQ(message->text(), saved);
    EXPECT_EQ(sent("password temp keep"), 1);
    EXPECT_TRUE(keep->isChecked());
    snapshot(window, "security-temp");

    // 关掉临时密码：主机不出码了。主页收起密码那几样，复制出去的只有号码；“用过以后不换”还是原来的值，只是关着时不可改。
    // 固定密码也没设：状态栏提醒现在只有信任过的设备能连进来
    ASSERT_TRUE(change(temp));
    EXPECT_EQ(message->text(), bothOff);
    EXPECT_EQ(sent("password temp off"), 1);
    EXPECT_FALSE(temp->isChecked());
    EXPECT_TRUE(keep->isChecked());
    EXPECT_FALSE(keep->isEnabled());
    EXPECT_TRUE(password->isHidden());
    EXPECT_TRUE(reveal->isHidden());
    EXPECT_TRUE(renew->isHidden());
    EXPECT_EQ(control<QLabel>(window, "localCode")->text(), "123 456 789");
    EXPECT_EQ(number->toolTip(), QStringLiteral("复制设备代码"));
    EXPECT_EQ(number->property("share").toString(), "123 456 789");
    snapshot(window, "security-temp-off");
    control<QPushButton>(window, "nav0")->click();
    snapshot(window, "home-temp-off");
    control<QPushButton>(window, "nav3")->click();

    // 开回来：主机出一个新码，主页又有密码，复制的又是号码加密码
    ASSERT_TRUE(change(temp));
    EXPECT_EQ(message->text(), saved);
    EXPECT_EQ(sent("password temp on"), 1);
    EXPECT_TRUE(temp->isChecked());
    EXPECT_TRUE(keep->isEnabled());
    EXPECT_TRUE(keep->isChecked());
    EXPECT_FALSE(password->isHidden());
    EXPECT_FALSE(renew->isHidden());
    EXPECT_EQ(control<QPushButton>(window, "copyBoth")->property("share").toString(), QStringLiteral("设备代码 123 456 789，密码 1357 2468"));
    // 改回用过就换
    ASSERT_TRUE(change(keep));
    EXPECT_EQ(message->text(), saved);
    EXPECT_EQ(sent("password temp rotate"), 1);
    EXPECT_FALSE(keep->isChecked());

    // 主机存不下来（error=store）：设置没改，开关照主机报的原值摆回去，状态栏说明
    cores.write("temp-store.txt", "1");
    ASSERT_TRUE(change(temp));
    EXPECT_EQ(message->text(), QStringLiteral("临时密码的设置没能保存，原因写在主机日志里（高级设置 → 诊断 → 打包诊断）"));
    EXPECT_EQ(sent("password temp off"), 2);
    EXPECT_TRUE(temp->isChecked());
    EXPECT_FALSE(password->isHidden());
    cores.remove("temp-store.txt");
    // 界面认不得的原因也不吞掉
    host->consume("@ui temp on=1 keep=0 error=locked\n");
    EXPECT_EQ(message->text(), QStringLiteral("临时密码的设置没有改成（locked）"));
    EXPECT_TRUE(temp->isEnabled());
    // 主机说没开连接密码（error=off，行里是默认值，不是它的设置）：开关收起来，和没报过一样
    host->consume("@ui temp on=1 keep=0 error=off\n");
    EXPECT_EQ(message->text(), QStringLiteral("这个主机没开密码连接，用不了临时密码"));
    EXPECT_FALSE(temp->isEnabled());
    EXPECT_FALSE(keep->isEnabled());
    EXPECT_EQ(temp->toolTip(), message->text());

    // 主机停了：不知道了，开关收回去。重启时主机报它存着的设置（关着、用过以后不换）：开关照摆，不说“设置已保存”，
    // 主页没有密码
    ASSERT_TRUE(stop());
    EXPECT_FALSE(temp->isEnabled());
    EXPECT_FALSE(temp->isChecked());
    cores.write("temp.txt", "off keep");
    cores.write("fixed.txt", "1");
    ASSERT_TRUE(start());
    ASSERT_TRUE(waitUntil([&] { return temp->isEnabled(); }));
    EXPECT_FALSE(temp->isChecked());
    EXPECT_TRUE(keep->isChecked());
    EXPECT_FALSE(keep->isEnabled());
    EXPECT_TRUE(message->text().isEmpty()) << message->text().toStdString();
    EXPECT_TRUE(password->isHidden());
    EXPECT_EQ(number->property("share").toString(), "123 456 789");
    EXPECT_EQ(copyBoth->property("share").toString(), QString());
    // 临时密码关着时清掉固定密码：确认弹窗切为「只有已信任的设备能连进来」，确认后同样提醒；设上了就不提醒
    ASSERT_TRUE(waitUntil([&] { return control<QPushButton>(window, "clearFixed")->isEnabled(); }));
    window.message({});
    control<QPushButton>(window, "clearFixed")->click();
    {
        auto *clearDlg = control<QWidget>(window, "clearFixedConfirm");
        ASSERT_FALSE(clearDlg->isHidden());
        EXPECT_EQ(control<QLabel>(*clearDlg, "sheetBody")->text(),
                  QStringLiteral("清除以后，只有已信任的设备能连进来。"));
        control<QPushButton>(*clearDlg, "confirmClearFixed")->click();
    }
    ASSERT_TRUE(waitUntil([&] { return !message->text().isEmpty(); }));
    EXPECT_EQ(message->text(), bothOff);
    window.message({});
    control<QPushButton>(window, "setFixed")->click();
    {
        auto *fixedDlg = control<QWidget>(window, "fixedPasswordDialog");
        ASSERT_FALSE(fixedDlg->isHidden());
        control<QLineEdit>(*fixedDlg, "fixedPass1")->setText("Summer-2026");
        control<QLineEdit>(*fixedDlg, "fixedPass2")->setText("Summer-2026");
        control<QPushButton>(*fixedDlg, "saveFixed")->click();
    }
    ASSERT_TRUE(waitUntil([&] { return !message->text().isEmpty(); }));
    EXPECT_EQ(message->text(), QStringLiteral("固定密码已设置"));
    ASSERT_TRUE(stop());
    window.close();
}

TEST(DesktopTempPassword, LengthSelectionUpdatesHostAndHomeGroupingAndPersistsAcrossRestart) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    const CoreOutput hostOutput(host);
    auto *message = control<QLabel>(window, "message");
    auto *temp = control<QCheckBox>(window, "tempPassword");
    auto *length = control<QComboBox>(window, "tempLength");
    auto *copyBoth = control<QPushButton>(window, "copyBoth");
    auto *password = control<QLabel>(window, "localPassword");
    auto *reveal = control<QPushButton>(window, "showPassword");
    const auto start = [&] {
        control<QPushButton>(window, "startHost")->click();
        return waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); });
    };
    const auto stop = [&] {
        host->stop();
        return waitUntil([&] { return !host->busy(); });
    };
    const auto sent = [&](const char *command) { return commandsSeen(hostOutput.text()).count(QLatin1String(command)); };
    const auto pickLength = [&](int index) {
        window.message({});
        length->setCurrentIndex(index);
        emit length->activated(index);
        return waitUntil([&] { return !message->text().isEmpty(); });
    };

    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav3")->click();
    EXPECT_FALSE(length->accessibleName().isEmpty());
    EXPECT_FALSE(length->isEnabled());
    EXPECT_EQ(length->currentData().toInt(), 8);
    EXPECT_EQ(length->toolTip(), QStringLiteral("主机在运行时才能设置临时密码"));

    ASSERT_TRUE(start());
    ASSERT_TRUE(waitUntil([&] { return length->isEnabled(); }));
    EXPECT_EQ(length->currentData().toInt(), 8);

    // 切到 6 位：主页按 3+3 分组，隐藏仍固定为 •••• ••••，分享文本可被 parseNumberTarget 还原
    reveal->setChecked(true);
    ASSERT_TRUE(pickLength(0));
    EXPECT_EQ(sent("password temp 6"), 1);
    EXPECT_EQ(message->text(), QStringLiteral("设置已保存"));
    ASSERT_TRUE(waitUntil([&] { return password->text() == QStringLiteral("135 724"); }));
    EXPECT_EQ(copyBoth->property("share").toString(), QStringLiteral("设备代码 123 456 789，密码 135 724"));
    {
        ashdesk::NumberTarget parsed;
        EXPECT_TRUE(ashdesk::parseNumberTarget(copyBoth->property("share").toString(), parsed));
        EXPECT_EQ(parsed.number, "123456789");
        EXPECT_EQ(parsed.password, "135724");
    }
    reveal->setChecked(false);
    EXPECT_EQ(password->text(), QStringLiteral("•••• ••••"));

    // 切到 10 位：主页按 4+4+2 分组，隐藏仍固定为 •••• ••••
    reveal->setChecked(true);
    ASSERT_TRUE(pickLength(2));
    EXPECT_EQ(sent("password temp 10"), 1);
    ASSERT_TRUE(waitUntil([&] { return password->text() == QStringLiteral("1357 2468 90"); }));
    EXPECT_EQ(copyBoth->property("share").toString(), QStringLiteral("设备代码 123 456 789，密码 1357 2468 90"));
    {
        ashdesk::NumberTarget parsed;
        EXPECT_TRUE(ashdesk::parseNumberTarget(copyBoth->property("share").toString(), parsed));
        EXPECT_EQ(parsed.number, "123456789");
        EXPECT_EQ(parsed.password, "1357246890");
    }
    reveal->setChecked(false);
    EXPECT_EQ(password->text(), QStringLiteral("•••• ••••"));

    // 存盘失败（error=store）：下拉回滚为原来的 10 位
    cores.write("temp-store.txt", "1");
    ASSERT_TRUE(pickLength(0));
    EXPECT_EQ(sent("password temp 6"), 2);
    EXPECT_EQ(message->text(), QStringLiteral("临时密码的设置没能保存，原因写在主机日志里（高级设置 → 诊断 → 打包诊断）"));
    EXPECT_EQ(length->currentData().toInt(), 10);
    cores.remove("temp-store.txt");

    // 关掉临时密码：长度下拉置灰但保留 10 位
    window.message({});
    temp->click();
    ASSERT_TRUE(waitUntil([&] { return !length->isEnabled(); }));
    EXPECT_EQ(length->currentData().toInt(), 10);

    // 收到旧版核心不带 len= 的 @ui temp 时，默认归一为 8 位
    host->consume("@ui temp on=1 keep=0\n");
    EXPECT_TRUE(length->isEnabled());
    EXPECT_EQ(length->currentData().toInt(), 8);

    // 主机带 len6 重启：启动即同步为 6 位与 3+3 分组
    ASSERT_TRUE(stop());
    EXPECT_FALSE(length->isEnabled());
    EXPECT_EQ(length->currentData().toInt(), 8);
    cores.write("temp.txt", "len6");
    reveal->setChecked(true);
    ASSERT_TRUE(start());
    ASSERT_TRUE(waitUntil([&] { return length->isEnabled() && length->currentData().toInt() == 6; }));
    ASSERT_TRUE(waitUntil([&] { return password->text() == QStringLiteral("123 456"); }));

    ASSERT_TRUE(stop());
    window.close();
}

// 界面上统一叫“设备代码 / 临时密码 / 固定密码”，中英文都是。主页复制出去的那一句（share）贴回地址栏要认得出设备代码和密码：
// 译文里不能有地址才有的 . : @ /，比如写成 “Device code: …”，parseNumberTarget 就把整句当成地址了
TEST(DesktopTerminology, ChineseAndEnglishScreensUseDeviceCodeOneTimeAndFixedPasswordAndShareParsesBack) {
    const struct Wording {
        int language;
        QRegularExpression old;
        QStringList expected;
        QString share;
    } wordings[]{
        {1, QRegularExpression(QStringLiteral("号码|连接密码")),
         {QStringLiteral("允许用设备代码连接"), QStringLiteral("复制设备代码"), QStringLiteral("复制设备代码和密码"),
          QStringLiteral("本机设备代码"), QStringLiteral("隐藏密码"), QStringLiteral("临时密码或固定密码"),
          QStringLiteral("信任 Laptop？以后它按设备代码连接本机不用输密码，可以在设备列表里撤销。"),
          QStringLiteral("设备代码是 9 位数字"), QStringLiteral("没连上信令服务器，别人暂时用不了本机的设备代码"),
          QStringLiteral("本机换了设备代码，原来的固定密码作废了，请重新设置"), QStringLiteral("这个主机没开密码连接，用不了固定密码"),
          QStringLiteral("这个主机没开密码连接，用不了临时密码")},
         QStringLiteral("设备代码 123 456 789，密码 1234 5678")},
        {2, QRegularExpression(QStringLiteral("\\bnumbers?\\b|connection password"), QRegularExpression::CaseInsensitiveOption),
         {"Allow connecting by device code", "Copy device code", "Copy device code and password",
          "This computer's device code", "Hide password", "One-time or fixed password",
          "Trust Laptop? It can connect to this computer by device code without a password. You can undo this in the device list.",
          "A device code has 9 digits",
          "Not connected to the signaling server. Others can't use this device code for now.",
          "This computer got a new device code, so the old fixed password no longer works. Set it again",
          "This host does not accept passwords, so a fixed password cannot be used",
          "This host does not accept passwords, so a one-time password cannot be used"},
         "Device code 123 456 789, password 1234 5678"}};
    const struct Chinese {
        ~Chinese() { ashdesk::useLanguage(1); }
    } restore;
    constexpr int kPromptPollMs = 20;
    for (const Wording &wording : wordings) {
        ashdesk::useLanguage(wording.language);
        const FakeCores cores;
        QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        window.show();
        auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
        auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
        auto *codeLabel = control<QLabel>(window, "localCode");
        auto *copyBoth = control<QPushButton>(window, "copyBoth");
        auto *address = control<QLineEdit>(window, "address");
        QStringList texts;
        // screenTexts 不收读屏的补充说明，设备代码说明在那里
        const auto collect = [&] {
            texts << screenTexts(window);
            for (const auto *widget : window.findChildren<QWidget *>()) {
                texts << widget->accessibleDescription();
            }
        };
        control<QPushButton>(window, "nav0")->click();
        control<QPushButton>(window, "startHost")->click();
        ASSERT_TRUE(waitUntil([&] { return codeLabel->text() == "123 456 789" && !control<QLabel>(window, "localPassword")->text().isEmpty(); }));
        // 复制出去的那一句照界面语言写，贴回去认得出来。不点“复制”：一点就把这台电脑的剪贴板改了
        const QString share = copyBoth->property("share").toString();
        EXPECT_EQ(share, wording.share);
        ashdesk::NumberTarget target;
        EXPECT_TRUE(ashdesk::parseNumberTarget(share, target)) << share.toStdString();
        EXPECT_EQ(target.number, "123456789");
        EXPECT_EQ(target.password, "12345678");
        collect();

        // 信任这台设备的确认框
        host->consume("@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control trust=1 dev=00112233445566778899aabbccddeeff\n");
        QTimer::singleShot(0, &window, [&texts] {
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            ASSERT_NE(dialog, nullptr);
            texts << screenTexts(*dialog);
            dialog->button(QMessageBox::Cancel)->click();
        });
        control<QPushButton>(window, "trustDevice")->click();
        host->consume("@ui phase=listening\n");

        // 状态栏和提示里的几句：不是 9 位的数字、没连上信令服务器、本机换了设备代码、主机没开密码连接
        control<QPushButton>(window, "nav0")->click();
        address->setText("12345678");
        control<QPushButton>(window, "connect")->click();
        collect();
        for (const char *report : {"@ui number id=123456789 online=0\n", "@ui fixed set=0 error=renumbered\n",
                                   "@ui fixed set=0 error=off\n", "@ui temp on=1 keep=0 error=off\n"}) {
            host->consume(report);
            collect();
        }

        // 按设备代码连、对方要密码时的输入密码浮层
        bool asked = false;
        QTimer poller;
        QObject::connect(&poller, &QTimer::timeout, &window, [&] {
            auto *dialog = window.findChild<QWidget *>("passwordDialog");
            if (dialog == nullptr || !dialog->isVisible()) {
                return;
            }
            asked = true;
            texts << screenTexts(*dialog);
            control<QPushButton>(*dialog, "cancelPassword")->click();
        });
        poller.start(kPromptPollMs);
        address->setText("987 654 321");
        control<QPushButton>(window, "connect")->click();
        ASSERT_TRUE(waitUntil([&] { return asked && !client->busy(); }));
        poller.stop();

        for (const QString &text : std::as_const(texts)) {
            EXPECT_FALSE(text.contains(wording.old)) << text.toStdString();
        }
        for (const QString &text : wording.expected) {
            EXPECT_TRUE(texts.contains(text)) << text.toStdString();
        }
        if (wording.language == 2) {
            expectNoChinese(texts);
        }
        host->stop();
        ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
        window.close();
    }
}

TEST(DesktopNetdiag, ItemsFillInAsTheCoreReportsAndTheRendezvousServerIsRemembered) {
    const FakeCores cores;
    cores.write("netdiag.txt", "@ui diag item=nat ok=1 value=port-restricted\n@ui diag item=udp ok=1 value=reachable\n"
                               "@ui diag item=tcp ok=0 value=blocked\n@ui diag item=portmap ok=0 value=no\\sgateway\n"
                               "@ui diag item=verdict value=relay text=Relay\\sneeded\n");
    const QString path = cores.directory.filePath("desktop.ini");
    {
        QSettings settings(path, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        window.show();
        control<QPushButton>(window, "nav3")->click();
        control<QPushButton>(window, "advNav6")->click();
        auto *results = control<QWidget>(window, "netdiagResults");
        auto *start = control<QPushButton>(window, "startNetdiag");
        auto *note = control<QLabel>(window, "netdiagNote");
        auto *banner = control<QFrame>(window, "netdiagVerdictBanner");
        auto *verdict = control<QLabel>(window, "netdiagVerdict");
        const auto value = [&](const char *item) { return control<QLabel>(window, item)->text(); };
        const auto iconState = [&](const char *item) { return control<ashdesk::DiagStatusIcon>(window, item)->state(); };

        // P-A801-1=A：初始常显 6 行「未检查」+ Off 图标，结论横幅隐藏
        EXPECT_TRUE(results->isVisible());
        EXPECT_TRUE(banner->isHidden());
        EXPECT_EQ(start->text(), QStringLiteral("开始诊断"));
        EXPECT_EQ(note->text(), QStringLiteral("检查 NAT、出站连接和端口映射"));
        for (const char *key : {"nat", "udp", "tcp", "relay_rtt", "portmap", "firewall"}) {
            EXPECT_EQ(value(qPrintable(QStringLiteral("diag-") + key)), QStringLiteral("未检查")) << key;
            EXPECT_EQ(iconState(qPrintable(QStringLiteral("diag-icon-") + key)), ashdesk::DiagStatusIcon::State::Off) << key;
        }

        control<QLineEdit>(window, "rendezvous")->setText(" rdv.example.net:44300 ");
        EXPECT_EQ(settings.value("network/rendezvous").toString(), "rdv.example.net:44300");
        start->click();
        EXPECT_FALSE(start->isEnabled());
        ASSERT_TRUE(waitUntil([&] { return start->isEnabled(); }));
        EXPECT_TRUE(results->isVisible());
        EXPECT_TRUE(banner->isVisible());
        EXPECT_EQ(banner->property("level").toString(), "warn");
        EXPECT_EQ(start->text(), QStringLiteral("重新诊断"));
        EXPECT_EQ(note->text(), QStringLiteral("刚刚检查完"));
        EXPECT_EQ(verdict->text(), "Relay needed");
        EXPECT_EQ(iconState("diag-icon-nat"), ashdesk::DiagStatusIcon::State::Ok);
        EXPECT_EQ(value("diag-nat"), QStringLiteral("port-restricted"));
        EXPECT_EQ(iconState("diag-icon-udp"), ashdesk::DiagStatusIcon::State::Ok);
        EXPECT_EQ(value("diag-udp"), QStringLiteral("reachable"));
        EXPECT_EQ(iconState("diag-icon-tcp"), ashdesk::DiagStatusIcon::State::Bad);
        EXPECT_EQ(value("diag-tcp"), QStringLiteral("blocked"));
        EXPECT_EQ(iconState("diag-icon-portmap"), ashdesk::DiagStatusIcon::State::Bad);
        EXPECT_EQ(value("diag-portmap"), QStringLiteral("no gateway"));
        EXPECT_EQ(iconState("diag-icon-relay_rtt"), ashdesk::DiagStatusIcon::State::Neutral);
        EXPECT_EQ(value("diag-relay_rtt"), QStringLiteral("—"));
        // 防火墙那一项是界面自己查系统规则得来的，这台机器装没装都要有个明确结果
        EXPECT_TRUE(iconState("diag-icon-firewall") == ashdesk::DiagStatusIcon::State::Ok ||
                    iconState("diag-icon-firewall") == ashdesk::DiagStatusIcon::State::Bad);
        EXPECT_TRUE(value("diag-firewall") == QStringLiteral("已放行") ||
                    value("diag-firewall") == QStringLiteral("没有放行主机核心的 AshDesk 规则") ||
                    value("diag-firewall") == QStringLiteral("无法查询"));
        EXPECT_EQ(cores.calls().constLast(), "--netdiag --port 44100 --ui-control --rendezvous rdv.example.net:44300");
        snapshot(window, "netdiag");

        // 核心没给结论就退出了（比如旧核心不认 --netdiag）
        cores.write("netdiag.txt", "usage: adrd_host ...\n");
        control<QLineEdit>(window, "rendezvous")->clear();
        EXPECT_EQ(note->text(), QStringLiteral("网络或传输设置已更改，请重新诊断"));
        start->click();
        ASSERT_TRUE(waitUntil([&] { return start->isEnabled(); }));
        EXPECT_EQ(banner->property("level").toString(), "err");
        EXPECT_EQ(verdict->text(), QStringLiteral("诊断没有完成"));
        EXPECT_EQ(iconState("diag-icon-nat"), ashdesk::DiagStatusIcon::State::Neutral);
        EXPECT_EQ(value("diag-nat"), QStringLiteral("—"));
        // 没填信令服务器：号码连接开着时测的是内置的那一台；关掉号码连接就不测中转
        EXPECT_EQ(cores.calls().constLast(), "--netdiag --port 44100 --ui-control --rendezvous " + ashdesk::signalServer({}));
        control<QCheckBox>(window, "numberHost")->setChecked(false);
        start->click();
        ASSERT_TRUE(waitUntil([&] { return start->isEnabled(); }));
        EXPECT_EQ(cores.calls().constLast(), "--netdiag --port 44100 --ui-control");
        control<QLineEdit>(window, "rendezvous")->setText("rdv.example.net:44300");
        window.close();
    }
    QSettings settings(path, QSettings::IniFormat);
    ashdesk::MainWindow reopened(settings, cores.directory.path(), cores.directory.filePath("data"));
    EXPECT_EQ(control<QLineEdit>(reopened, "rendezvous")->text(), "rdv.example.net:44300");
}

TEST(DesktopNetdiag, VerdictLevelsFallbackAndEnglishTranslationsAndRedactionWork) {
    const FakeCores cores;
    const QString path = cores.directory.filePath("desktop.ini");
    const struct Case {
        QByteArray diagLines;
        const char *level;
        QString chinese;
    } cases[]{
        {"@ui diag item=nat ok=1 value=cone\n@ui diag item=verdict value=direct level=good reason=direct text=x\n",
         "good", QStringLiteral("可以直连：UDP 能出去，NAT 是锥形，经信令打洞就能连上")},
        {"@ui diag item=nat ok=0 value=symmetric\n@ui diag item=verdict value=relay level=warn reason=symmetric text=x\n",
         "warn", QStringLiteral("多半只能中转：本机在对称型 NAT 后面，对端也是对称型时打不通")},
        {"@ui diag item=udp ok=1 value=reachable\n@ui diag item=verdict value=relay level=info reason=nat_unknown text=x\n",
         "info", QStringLiteral("UDP 能出去，但 NAT 类型没测出来：先按中转算，打得通会自动切直连")},
        {"@ui diag item=tcp ok=1 value=reachable\n@ui diag item=verdict value=tcp level=warn reason=tcp_only text=x\n",
         "warn", QStringLiteral("只能 TCP 中转：UDP 出不去，TCP 连得上信令服务")},
        {"@ui diag item=udp ok=0 value=timeout\n@ui diag item=verdict value=unknown level=err reason=unreachable text=x\n",
         "err", QStringLiteral("信令服务连不上：UDP、TCP 都没有回音，检查地址、端口和防火墙")},
        {"@ui diag item=verdict value=unknown level=info reason=no_server text=x\n",
         "info", QStringLiteral("没填信令服务器：判断不了能不能直连，只能在同一个局域网里按地址连")},
    };
    {
        QSettings settings(path, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        window.show();
        control<QPushButton>(window, "nav3")->click();
        control<QPushButton>(window, "advNav6")->click();
        auto *start = control<QPushButton>(window, "startNetdiag");
        auto *banner = control<QFrame>(window, "netdiagVerdictBanner");
        auto *verdict = control<QLabel>(window, "netdiagVerdict");
        auto *note = control<QLabel>(window, "netdiagNote");

        for (const auto &c : cases) {
            cores.write("netdiag.txt", c.diagLines);
            start->click();
            ASSERT_TRUE(waitUntil([&] { return start->isEnabled(); }));
            EXPECT_EQ(banner->property("level").toString(), c.level);
            EXPECT_EQ(verdict->text(), c.chinese);
        }

        // 旧核心未输出 level=/reason= 时按 value/natOk/server 推断四色样式
        cores.write("netdiag.txt", "@ui diag item=nat ok=0 value=unknown\n@ui diag item=verdict value=relay text=Relay\\sonly\n");
        start->click();
        ASSERT_TRUE(waitUntil([&] { return start->isEnabled(); }));
        EXPECT_EQ(banner->property("level").toString(), "info");
        EXPECT_EQ(verdict->text(), QStringLiteral("Relay only"));

        // 跑完带公网 IP 的诊断后修改端口：提示网络或传输设置已更改且不后台静默重跑；导出时公网 IP 脱敏
        cores.write("netdiag.txt",
                    "@ui diag item=nat ok=1 value=公网地址\\s198.51.100.7:54321\n"
                    "@ui diag item=verdict value=direct level=good reason=direct\n");
        start->click();
        ASSERT_TRUE(waitUntil([&] { return start->isEnabled(); }));
        EXPECT_EQ(note->text(), QStringLiteral("刚刚检查完"));
        const qsizetype callsBefore = cores.calls().size();
        control<QSpinBox>(window, "port")->setValue(44101);
        EXPECT_EQ(note->text(), QStringLiteral("网络或传输设置已更改，请重新诊断"));
        EXPECT_EQ(cores.calls().size(), callsBefore);

        const QString archive = cores.directory.filePath("netdiag-redacted.zip");
        ASSERT_EQ(ashdesk::MainWindowTestAccess::exportDiagnostics(window, archive), QString());
        const QString extractDir = cores.directory.filePath("netdiag-unzipped");
        ASSERT_TRUE(QDir().mkpath(extractDir));
        QProcess tar;
        tar.start(ashdesk::zipTool(), {"-xf", archive, "-C", extractDir});
        ASSERT_TRUE(tar.waitForFinished(30000));
        ASSERT_EQ(tar.exitCode(), 0) << tar.readAllStandardError().toStdString();
        QFile hostFile(QDir(extractDir).filePath("ui/host.txt"));
        ASSERT_TRUE(hostFile.open(QIODevice::ReadOnly));
        const QString hostLog = QString::fromUtf8(hostFile.readAll());
        EXPECT_TRUE(hostLog.contains(QStringLiteral("<ipv4-public>:54321"))) << hostLog.toStdString();
        EXPECT_FALSE(hostLog.contains(QStringLiteral("198.51.100.7"))) << hostLog.toStdString();
        window.close();
    }

    // 英文界面下 6 句结论均完整译成英文且无中文残留
    const struct Restore {
        ~Restore() { ashdesk::useLanguage(1); }
    } restore;
    ashdesk::useLanguage(2);
    QSettings settings(path, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav6")->click();
    auto *start = control<QPushButton>(window, "startNetdiag");
    auto *verdict = control<QLabel>(window, "netdiagVerdict");
    const QRegularExpression chinese(QStringLiteral("[\\x{4E00}-\\x{9FFF}]"));
    for (const auto &c : cases) {
        cores.write("netdiag.txt", c.diagLines);
        start->click();
        ASSERT_TRUE(waitUntil([&] { return start->isEnabled(); }));
        EXPECT_FALSE(verdict->text().isEmpty());
        EXPECT_FALSE(verdict->text().contains(chinese)) << verdict->text().toStdString();
    }
    window.close();
}

TEST(DesktopNetdiag, FirewallQueryAnswersForAProgramWithoutARule) {
    QElapsedTimer timer;
    timer.start();
    const ashdesk::FirewallRule rule = ashdesk::hostFirewallRule("C:/no/such/folder/adrd_host.exe");
    std::printf("[ perf ] firewall rule query %.1f ms\n", double(timer.nsecsElapsed()) / 1e6);
#ifdef Q_OS_WIN
    // 规则读得出来就是“没有”；防火墙服务被停掉的机器上读不出来，是“查不了”
    EXPECT_NE(rule, ashdesk::FirewallRule::Allowed);
#else
    EXPECT_EQ(rule, ashdesk::FirewallRule::Unknown);
#endif
}

TEST(DesktopDrivers, ScreenSourceDefaultsToAutoAndShowsStatusRow) {
    const ashdesk::DesktopOptions options;
    EXPECT_FALSE(ashdesk::hostArguments(options).contains("--capture"));
    EXPECT_FALSE(ashdesk::clientArguments({"192.0.2.1", 44100}, options).contains("--capture"));

    QTemporaryDir directory;
    const QString path = directory.filePath("desktop.ini");
    QSettings settings(path, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, directory.path());
    EXPECT_EQ(window.findChild<QCheckBox *>("virtualDisplay"), nullptr);
    auto *chip = control<QLabel>(window, "screenSourceChip");
    EXPECT_EQ(chip->text(), QStringLiteral("现在：真实屏幕"));
    EXPECT_TRUE(control<QLabel>(window, "virtualDisplayNote")->text().contains(QStringLiteral("Ctrl+Alt+F4")));
    window.close();
}

TEST(DesktopDrivers, MissingDriverIsOfferedOncePerHostRunAndWithoutAnInstallScriptTheCommandIsShown) {
    const FakeCores cores;
    cores.write("need-vdisplay.txt", "1");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    auto *start = control<QPushButton>(window, "startHost");
    auto *message = control<QLabel>(window, "message");
    control<QPushButton>(window, "nav0")->click();
    DriverPrompts prompts(window, {QMessageBox::Cancel, QMessageBox::Yes}, "driver-prompt");

    // 假主机报缺虚拟屏驱动后退出。第一次问：取消，界面什么都不做，同时状态行切到缺驱动提示
    start->click();
    ASSERT_TRUE(waitUntil([&] { return prompts.seen.size() == 1 && !host->busy(); }));
    ASSERT_EQ(cores.calls().size(), 1);
    EXPECT_TRUE(prompts.seen[0].contains(QStringLiteral("虚拟屏驱动还没有安装，现在安装？")));
    EXPECT_TRUE(prompts.seen[0].contains(QStringLiteral("安装")));
    EXPECT_FALSE(message->text().contains("install.ps1")) << message->text().toStdString();
    EXPECT_EQ(control<QLabel>(window, "screenSourceChip")->text(), QStringLiteral("没有上线"));
    EXPECT_FALSE(control<QPushButton>(window, "screenSourceInstall")->isHidden());
    // 同一次主机运行里再报一遍（真主机重试打开采集时会）不再问；界面不认识的驱动不问
    host->consume("@ui need driver=vdisplay\n@ui need driver=usb\n");
    QTest::qWait(150);
    EXPECT_EQ(prompts.seen.size(), 1);
    // 驱动在、只是主机没有管理员权限：不问装不装，只说明原因
    host->consume("@ui need admin=vdisplay\n");
    QTest::qWait(150);
    EXPECT_EQ(prompts.seen.size(), 1);
    EXPECT_TRUE(message->text().contains(QStringLiteral("管理员"))) << message->text().toStdString();
    // 驱动装了但设备没启动（更新后待重启）：不是没装，不弹重装，只说明原因
    host->consume("@ui need reboot=vdisplay\n");
    QTest::qWait(150);
    EXPECT_EQ(prompts.seen.size(), 1);
    EXPECT_TRUE(message->text().contains(QStringLiteral("不用重新安装"))) << message->text().toStdString();

    // 再启动主机是新的一次运行，又问。点安装：测试环境里没有 install.ps1，界面不提权，只说要跑哪条命令
    start->click();
    ASSERT_TRUE(waitUntil([&] { return prompts.seen.size() == 2 && !host->busy(); }));
    EXPECT_TRUE(message->text().contains("install.ps1 -Drivers vdisplay")) << message->text().toStdString();
    EXPECT_EQ(cores.calls().size(), 2);
    // 不用 snapshot()：它切主题会存一次设置，状态栏的话就被“设置已保存”换掉了
    const QString snapshots = qEnvironmentVariable("ASHDESK_UI_SNAPSHOT_DIR");
    if (!snapshots.isEmpty()) {
        EXPECT_TRUE(window.grab().save(QDir(snapshots).filePath("driver-no-script.png")));
    }

    // 虚拟声卡是另一个驱动，各问各的
    host->consume("@ui need driver=vaudio\n");
    ASSERT_TRUE(waitUntil([&] { return prompts.seen.size() == 3; }));
    EXPECT_TRUE(prompts.seen[2].contains(QStringLiteral("虚拟声卡驱动还没有安装，放不出对方的麦克风。现在安装？")));
    window.close();
}

TEST(DesktopDrivers, ScreenSourceRowReflectsAllStatesAndFailureLogDialog) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "startHost")->click();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));

    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav0")->click();
    auto *chip = control<QLabel>(window, "screenSourceChip");
    auto *banner = control<QWidget>(window, "screenSourceBanner");
    auto *bannerText = control<QLabel>(window, "screenSourceBannerText");
    auto *adminBtn = control<QPushButton>(window, "screenSourceRestartAdmin");
    auto *whyBtn = control<QPushButton>(window, "screenSourceWhy");

    host->consume("@ui source kind=real\n");
    EXPECT_EQ(chip->text(), QStringLiteral("现在：真实屏幕"));
    EXPECT_TRUE(banner->isHidden());

    host->consume("@ui source kind=virtual\n");
    EXPECT_EQ(chip->text(), QStringLiteral("现在：虚拟屏"));
    EXPECT_TRUE(banner->isHidden());

    host->consume("@ui need admin=vdisplay\n");
    EXPECT_EQ(chip->text(), QStringLiteral("没有上线"));
    EXPECT_FALSE(banner->isHidden());
    EXPECT_EQ(bannerText->text(), QStringLiteral("虚拟屏要以管理员身份运行 AshDesk 才能使用"));
    EXPECT_TRUE(adminBtn->isVisible());

    host->consume("@ui need reboot=vdisplay\n");
    EXPECT_TRUE(bannerText->text().contains(QStringLiteral("需要重启电脑")));
    EXPECT_FALSE(adminBtn->isVisible());

    host->consume("@ui need screen=1\n");
    EXPECT_TRUE(bannerText->text().contains(QStringLiteral("采不到屏幕")));

    host->consume("@ui source kind=offline drv=wait\n");
    EXPECT_EQ(chip->text(), QStringLiteral("正在等待驱动就绪…"));

    // Relaunch elevation must reject non-absolute paths
    EXPECT_FALSE(ashdesk::relaunchElevated(QStringLiteral("relative.exe"), {}));

    // Verify failure banner + "看原因" dialog renders log path and copies to clipboard
    ashdesk::MainWindowTestAccess::triggerDriverFailureForTest(window, QStringLiteral("vdisplay"), 1603);
    EXPECT_EQ(chip->text(), QStringLiteral("没有上线"));
    EXPECT_TRUE(bannerText->text().contains(QStringLiteral("1603")));
    ASSERT_TRUE(whyBtn->isVisible());
    whyBtn->click();
    auto *whyDlg = control<QWidget>(window, "driverWhyDialog");
    ASSERT_FALSE(whyDlg->isHidden());
    EXPECT_TRUE(control<QLabel>(*whyDlg, "driverWhyBody")->text().contains(QStringLiteral("driver-install.log")));
    control<QPushButton>(*whyDlg, "copyDriverLogPath")->click();
    EXPECT_TRUE(QGuiApplication::clipboard()->text().endsWith(QStringLiteral("driver-install.log")));
    control<QPushButton>(*whyDlg, "closeDriverWhy")->click();
    EXPECT_TRUE(whyDlg->isHidden());

    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();

    // English mode screen source + why dialog pass expectNoChinese
    const struct English {
        English() { ashdesk::useLanguage(2); }
        ~English() { ashdesk::useLanguage(1); }
    } english;
    QSettings enSettings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow enWindow(enSettings, cores.directory.path(), cores.directory.filePath("data"));
    enWindow.show();
    control<QPushButton>(enWindow, "nav2")->click();
    control<QPushButton>(enWindow, "basicNav0")->click();
    ashdesk::MainWindowTestAccess::triggerDriverFailureForTest(enWindow, QStringLiteral("vdisplay"), 1603);
    expectNoChinese({
        control<QLabel>(enWindow, "screenSourceChip")->text(),
        control<QLabel>(enWindow, "screenSourceBannerText")->text(),
        control<QPushButton>(enWindow, "screenSourceWhy")->text(),
        control<QPushButton>(enWindow, "screenSourceRetry")->text(),
    });
    control<QPushButton>(enWindow, "screenSourceWhy")->click();
    auto *enWhy = control<QWidget>(enWindow, "driverWhyDialog");
    expectNoChinese({
        control<QLabel>(*enWhy, "driverWhyTitle")->text(),
        control<QLabel>(*enWhy, "driverWhyBody")->text(),
        control<QPushButton>(*enWhy, "copyDriverLogPath")->text(),
        control<QPushButton>(*enWhy, "openDriverLog")->text(),
        control<QPushButton>(*enWhy, "closeDriverWhy")->text(),
    });
    control<QPushButton>(*enWhy, "closeDriverWhy")->click();
    enWindow.close();
}

TEST(DesktopDrivers, AllowForceVirtualOptionAndLiveCommand) {
    const FakeCores cores;
    const QString path = cores.directory.filePath("desktop.ini");
    {
        QSettings fresh(path, QSettings::IniFormat);
        const ashdesk::DesktopOptions def = ashdesk::DesktopOptions::load(fresh);
        EXPECT_TRUE(def.allowForceVirtual);
        EXPECT_FALSE(ashdesk::hostArguments(def).contains(QStringLiteral("--no-force-vd")));
    }

    {
        QSettings settings(path, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        window.show();
        auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
        const CoreOutput hostOutput(host);
        control<QPushButton>(window, "startHost")->click();
        ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
        const qsizetype startedCalls = cores.calls().size();

        control<QPushButton>(window, "nav2")->click();
        control<QPushButton>(window, "basicNav0")->click();
        auto *toggle = control<QCheckBox>(window, "allowForceVirtual");
        EXPECT_TRUE(toggle->isChecked());

        toggle->setChecked(false);
        EXPECT_FALSE(ashdesk::DesktopOptions::load(settings).allowForceVirtual);
        ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command force-vd deny"); }));
        EXPECT_EQ(cores.calls().size(), startedCalls);

        toggle->setChecked(true);
        EXPECT_TRUE(ashdesk::DesktopOptions::load(settings).allowForceVirtual);
        ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command force-vd allow"); }));
        EXPECT_EQ(cores.calls().size(), startedCalls);

        toggle->setChecked(false);
        host->stop();
        ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
        window.close();
    }

    QSettings reloaded(path, QSettings::IniFormat);
    const ashdesk::DesktopOptions after = ashdesk::DesktopOptions::load(reloaded);
    EXPECT_FALSE(after.allowForceVirtual);
    EXPECT_TRUE(ashdesk::hostArguments(after).contains(QStringLiteral("--no-force-vd")));

    // English mode quality page covers allowForceVirtual without Chinese text
    const struct English {
        English() { ashdesk::useLanguage(2); }
        ~English() { ashdesk::useLanguage(1); }
    } english;
    QSettings enSettings(path, QSettings::IniFormat);
    ashdesk::MainWindow enWindow(enSettings, cores.directory.path(), cores.directory.filePath("data"));
    enWindow.show();
    control<QPushButton>(enWindow, "nav2")->click();
    control<QPushButton>(enWindow, "basicNav0")->click();
    expectNoChinese(screenTexts(enWindow));
    enWindow.close();
}

TEST(DesktopDrivers, InstallCommandRunsTheScriptOfTheInstallDirectoryWithQuotedPaths) {
    QTemporaryDir directory;
    const QDir root(directory.path());
    ASSERT_TRUE(root.mkpath("Ash Desk/bin"));
    // 上一级没有 install.ps1 的不是安装出来的布局
    EXPECT_TRUE(ashdesk::installDirectory(root.filePath("Ash Desk/bin")).isEmpty());
    QFile script(root.filePath("Ash Desk/install.ps1"));
    ASSERT_TRUE(script.open(QIODevice::WriteOnly));
    script.close();
    EXPECT_EQ(ashdesk::installDirectory(root.filePath("Ash Desk/bin")), root.filePath("Ash Desk"));

    const ashdesk::ElevatedCommand command = ashdesk::driverInstallCommand("C:/Program Files/AshDesk", "vdisplay");
    EXPECT_EQ(command.program, "powershell.exe");
    // 期望值不能直接写进 EXPECT_EQ：宏把参数转成字符串时，MSVC 会把原始字符串里的反斜杠当转义（C4129）
    const QString parameters = R"(-NoProfile -ExecutionPolicy Bypass -File "C:\Program Files\AshDesk\install.ps1" )"
                               R"(-InPlace -Drivers vdisplay -SkipOpenH264)";
    EXPECT_EQ(command.parameters, parameters);
    EXPECT_TRUE(ashdesk::driverInstallCommand("D:/AshDesk", "vaudio").parameters.endsWith(" -Drivers vaudio -SkipOpenH264"));
}

TEST(DesktopDrivers, CertificateIsTheSingleCerFileInTheDriverFolder) {
#ifndef Q_OS_WIN
    GTEST_SKIP() << "驱动只在 Windows 上装，安装命令里的路径按 Windows 写";
#endif
    const QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const QDir root(directory.path());
    ASSERT_TRUE(root.mkpath("drivers/vdisplay"));
    // 正式签名的驱动包里没有证书：装驱动的命令不带它
    EXPECT_TRUE(ashdesk::driverCertificate(root.path(), "vdisplay").isEmpty());
    EXPECT_FALSE(ashdesk::driverInstallCommand(root.path(), "vdisplay").parameters.contains("-TestCertificate"));
    QFile first(root.filePath("drivers/vdisplay/AshVD.cer"));
    ASSERT_TRUE(first.open(QIODevice::WriteOnly));
    first.close();
    const QString certificate = root.filePath("drivers/vdisplay/AshVD.cer");
    EXPECT_EQ(ashdesk::driverCertificate(root.path(), "vdisplay"), certificate);
    EXPECT_TRUE(ashdesk::driverInstallCommand(root.path(), "vdisplay")
                    .parameters.endsWith(" -TestCertificate " + ashdesk::quotedArgument(QDir::toNativeSeparators(certificate))));
    EXPECT_TRUE(ashdesk::driverCertificate(root.path(), "vaudio").isEmpty());
    // 认不出是哪一张就不带，不替用户挑
    QFile second(root.filePath("drivers/vdisplay/other.cer"));
    ASSERT_TRUE(second.open(QIODevice::WriteOnly));
    second.close();
    EXPECT_TRUE(ashdesk::driverCertificate(root.path(), "vdisplay").isEmpty());
    EXPECT_FALSE(ashdesk::driverInstallCommand(root.path(), "vdisplay").parameters.contains("-TestCertificate"));
}

TEST(DesktopService, KnowsWhichCopyTheServiceRunsFrom) {
    const QString quoted = R"("E:\AshDesk-portable-20261126-0875f46\bin\adrd_svc.exe" service)";
    const QString program = R"(E:\AshDesk-portable-20261126-0875f46\bin\adrd_svc.exe)";
    EXPECT_EQ(ashdesk::serviceProgram(quoted), program);
    // 没加引号的 binPath：到第一个空格为止
    const QString bareProgram = R"(C:\AshDesk\bin\adrd_svc.exe)";
    EXPECT_EQ(ashdesk::serviceProgram(bareProgram + " service"), bareProgram);
    // 和界面程序（这里是测试程序）所在的目录比：大小写、斜杠方向都不算不同
    const QString here = QDir::toNativeSeparators(QCoreApplication::applicationDirPath() + "/adrd_svc.exe");
    const auto line = [](const QString &program) { return QStringLiteral("\"") + program + QStringLiteral("\" service"); };
    EXPECT_TRUE(ashdesk::serviceRunsHere(line(here)));
    EXPECT_TRUE(ashdesk::serviceRunsHere(line(here.toUpper())));
    EXPECT_TRUE(ashdesk::serviceRunsHere(line(QDir::fromNativeSeparators(here))));
    EXPECT_FALSE(ashdesk::serviceRunsHere(quoted));
    // 没装
    EXPECT_FALSE(ashdesk::serviceRunsHere({}));
}

TEST(DesktopService, QuotesOnlyWhatTheWindowsCommandLineWouldSplit) {
    // 期望值放进表里再比：原始字符串直接写进 EXPECT_EQ，MSVC 会把里面的反斜杠当转义（C4129）。
    // 反斜杠只在引号前要成对：结尾的、引号前的翻倍，路径中间的不动
    const std::array<std::pair<QString, QString>, 7> cases{{
        {"--port", "--port"},
        {R"(C:\ProgramData\AshDesk\number.txt)", R"(C:\ProgramData\AshDesk\number.txt)"},
        {"", R"("")"},
        {R"(C:\My Keys\k.txt)", R"("C:\My Keys\k.txt")"},
        {R"(C:\My Keys\)", R"("C:\My Keys\\")"},
        {R"(a"b)", R"("a\"b")"},
        {R"(a\"b)", R"("a\\\"b")"},
    }};
    for (const auto &[argument, quoted] : cases) {
        EXPECT_EQ(ashdesk::quotedArgument(argument), quoted) << argument.toStdString();
    }
}

TEST(DesktopService, HostArgumentsKeepTheSettingsButLiveInTheServiceDirectory) {
#ifndef Q_OS_WIN
    GTEST_SKIP() << "系统服务只在 Windows 上有，参数里的路径按 Windows 写";
#endif
    ashdesk::DesktopOptions options;
    options.hostControl = true;
    const QString directory = QDir::fromNativeSeparators(R"(C:\ProgramData\AshDesk)");
    const QStringList service = ashdesk::serviceHostArguments(options, directory).value_or(QStringList{});
    ASSERT_FALSE(service.isEmpty());
    // 和界面自己起的主机一样，只是 --ui-control 由服务加、号码和日志在服务的目录里
    QStringList expected = ashdesk::hostArguments(options, ashdesk::Pairing::None, {false, R"(C:\ProgramData\AshDesk\number.txt)"});
    expected.removeAll("--ui-control");
    expected << "--log" << R"(C:\ProgramData\AshDesk\host.log)";
    EXPECT_EQ(service, expected);
    EXPECT_TRUE(service.contains("--inject"));
    EXPECT_TRUE(service.contains("--password"));
    EXPECT_FALSE(service.contains("--psk-stored"));
    // 密钥文件 SYSTEM 也读得到
    options.authentication = 1;
    options.keyFile = QDir::fromNativeSeparators(R"(C:\My Keys\k.txt)");
    const QStringList keyed = ashdesk::serviceHostArguments(options, directory).value_or(QStringList{});
    ASSERT_FALSE(keyed.isEmpty());
    EXPECT_EQ(keyed.value(keyed.indexOf("--psk-file") + 1), QFileInfo(options.keyFile).absoluteFilePath());
}

TEST(DesktopService, SettingsTheServiceCannotReadAreRefused) {
    ashdesk::DesktopOptions options;
    const QString directory = QDir::fromNativeSeparators(R"(C:\ProgramData\AshDesk)");
    // 不开号码连接、用存在这个账户里的共享密钥
    options.numberHost = false;
    options.authentication = 0;
    EXPECT_FALSE(ashdesk::serviceHostArguments(options, directory));
    // 二次验证密钥也存在这个账户里
    options.numberHost = true;
    options.totp = 1;
    EXPECT_FALSE(ashdesk::serviceHostArguments(options, directory));
    options.totp = 0;
    EXPECT_TRUE(ashdesk::serviceHostArguments(options, directory));
    // 找不到 ProgramData
    EXPECT_FALSE(ashdesk::serviceHostArguments(options, {}));
}

#ifdef Q_OS_WIN
namespace {

QStringList splitCommandLine(const QString &line) {
    int count = 0;
    const std::wstring text = line.toStdWString();
    LPWSTR *const parts = CommandLineToArgvW(text.c_str(), &count);
    QStringList out;
    for (int i = 0; i < count; ++i) {
        out << QString::fromWCharArray(*std::next(parts, i));
    }
    LocalFree(static_cast<HLOCAL>(parts));
    return out;
}

} // namespace

// 引号套两层：Windows 拆一次得到 -ServiceHostArgs 的值（install.ps1 收到的那一行），服务把这一行接在主机命令行后面再拆一次
TEST(DesktopService, InstallCommandCarriesEveryHostArgumentThroughBothSplits) {
    const QStringList host{"--port", "44100", "--psk-file", R"(C:\My Keys\k.txt)", "--rendezvous", "5.253.17.21:44200",
                           "--forward-allow", "", "--log", R"(C:\ProgramData\AshDesk\host.log)"};
    const ashdesk::ElevatedCommand command = ashdesk::serviceInstallCommand("D:/Ash Desk", host);
    EXPECT_EQ(command.program, "powershell.exe");
    const QStringList outer = splitCommandLine("powershell.exe " + command.parameters);
    const QStringList head{"powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", R"(D:\Ash Desk\install.ps1)",
                           "-InPlace", "-Service", "-AllowSas", "-SkipOpenH264", "-ServiceHostArgs"};
    ASSERT_EQ(outer.size(), head.size() + 1);
    EXPECT_EQ(outer.mid(0, head.size()), head);
    EXPECT_EQ(splitCommandLine("adrd_host.exe " + outer.last()).mid(1), host);
    const ashdesk::ElevatedCommand remove = ashdesk::serviceUninstallCommand("D:/Ash Desk");
    const QString svc = R"(D:\Ash Desk\bin\adrd_svc.exe)";
    EXPECT_EQ(remove.program, svc);
    EXPECT_EQ(remove.parameters, "uninstall");
}

// 第一层是 Windows PowerShell 自己拆的：用同样的命令行跑一个只回显参数的脚本，它收到的必须正好是那一行
TEST(DesktopService, WindowsPowerShellReceivesTheHostArgumentLineIntact) {
    const QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    QFile probe(QDir(directory.path()).filePath("install.ps1"));
    ASSERT_TRUE(probe.open(QIODevice::WriteOnly));
    probe.write("param([switch]$InPlace, [switch]$Service, [switch]$AllowSas, [switch]$SkipOpenH264, [string]$ServiceHostArgs)\r\n"
                "[Console]::OutputEncoding = [Text.Encoding]::UTF8\r\n"
                "[Console]::Out.Write($ServiceHostArgs)\r\n");
    probe.close();
    const QStringList host{"--psk-file", R"(C:\My Keys\k.txt)", "--number-file", R"(C:\ProgramData\AshDesk\number.txt)", "--forward-allow", ""};
    const ashdesk::ElevatedCommand command = ashdesk::serviceInstallCommand(directory.path(), host);
    std::array<wchar_t, MAX_PATH> system{};
    ASSERT_NE(GetSystemDirectoryW(system.data(), MAX_PATH), 0U);
    QProcess shell;
    shell.setProgram(QString::fromWCharArray(system.data()) + R"(\WindowsPowerShell\v1.0\powershell.exe)");
    shell.setNativeArguments(command.parameters);
    // 开发机上从 PowerShell 7 继承来的 PSModulePath 会让 5.1 找不到自带的模块
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.remove("PSModulePath");
    shell.setProcessEnvironment(environment);
    shell.start();
    ASSERT_TRUE(shell.waitForFinished(30000));
    EXPECT_EQ(shell.exitCode(), 0) << shell.readAllStandardError().toStdString();
    const QString received = QString::fromUtf8(shell.readAllStandardOutput());
    EXPECT_EQ(splitCommandLine("adrd_host.exe " + received).mid(1), host) << received.toStdString();
}
#endif

TEST(DesktopService, SecuritySectionShowsAllFourStatesAndInlineErrorsAndConflicts) {
    struct ScopedProgramData {
        QByteArray prior = qgetenv("ProgramData");
        bool had = qEnvironmentVariableIsSet("ProgramData");
        explicit ScopedProgramData(const QString &dir) { qputenv("ProgramData", dir.toUtf8()); }
        ~ScopedProgramData() {
            if (had) qputenv("ProgramData", prior);
            else qunsetenv("ProgramData");
        }
    };
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const ScopedProgramData scopedProgramData(temp.filePath("programdata"));
    const QString fakeInstall = temp.filePath("AshDeskCopy");
    ASSERT_TRUE(QDir().mkpath(fakeInstall + "/bin"));

    QSettings settings(temp.filePath("desktop.ini"), QSettings::IniFormat);
    settings.setValue("serviceName", "AshDeskTestSvc");
    ashdesk::MainWindow window(settings, temp.path(), temp.filePath("data"));
    auto *serviceGroup = control<QWidget>(window, "secServiceGroup");
    EXPECT_TRUE(serviceGroup->isHidden());

    ashdesk::ServiceInspection state;
    bool runnerCalled = false;
    std::function<void(int)> pendingDone;
    ashdesk::ElevatedCommand lastCommand;
    bool lastInstalling = false;

    ashdesk::MainWindowTestAccess::setServiceTestHooks(
        window, fakeInstall, [&](const QString &) { return state; },
        [&](const ashdesk::ElevatedCommand &cmd, bool installing, const std::function<void(int)> &done) {
            runnerCalled = true;
            lastCommand = cmd;
            lastInstalling = installing;
            pendingDone = done;
            return true;
        });

    auto *chip = control<QLabel>(window, "serviceChip");
    auto *primaryBtn = control<QPushButton>(window, "service");
    auto *uninstallBtn = control<QPushButton>(window, "serviceUninstall");
    auto *note = control<QFrame>(window, "serviceNote");
    auto *noteText = control<QLabel>(window, "serviceNoteText");
    auto *installDlg = control<QWidget>(window, "serviceInstallConfirm");
    window.show();
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav3")->click();

    // 1. 未安装
    EXPECT_FALSE(serviceGroup->isHidden());
    EXPECT_EQ(chip->text(), "未安装");
    EXPECT_EQ(chip->property("tone").toString(), "");
    EXPECT_FALSE(primaryBtn->isHidden());
    EXPECT_EQ(primaryBtn->text(), "安装…");
    EXPECT_EQ(primaryBtn->toolTip(), "需要管理员授权");
    EXPECT_TRUE(uninstallBtn->isHidden());
    EXPECT_TRUE(note->isHidden());

    // 2. 运行中（本目录）
    const QString localSvc = QStringLiteral("\"") + QDir::toNativeSeparators(fakeInstall + "/bin/adrd_svc.exe") + QStringLiteral("\" service");
    state = {true, true, localSvc};
    ashdesk::MainWindowTestAccess::setServiceTestHooks(window, fakeInstall, [&](const QString &) { return state; });
    EXPECT_EQ(chip->text(), "运行中");
    EXPECT_EQ(chip->property("tone").toString(), "ok");
    EXPECT_TRUE(primaryBtn->isHidden());
    EXPECT_FALSE(uninstallBtn->isHidden());
    EXPECT_EQ(uninstallBtn->text(), "卸载…");
    EXPECT_TRUE(note->isHidden());

    // 3. 已停止（本目录）
    state = {true, false, localSvc};
    ashdesk::MainWindowTestAccess::setServiceTestHooks(window, fakeInstall, [&](const QString &) { return state; });
    EXPECT_EQ(chip->text(), "已停止");
    EXPECT_EQ(chip->property("tone").toString(), "warn");
    EXPECT_FALSE(primaryBtn->isHidden());
    EXPECT_EQ(primaryBtn->text(), "安装…");
    EXPECT_FALSE(uninstallBtn->isHidden());
    EXPECT_FALSE(note->isHidden());
    EXPECT_EQ(note->property("tone").toString(), "info");
    EXPECT_EQ(noteText->text(), "系统服务已安装但未在运行。");

    // 4. 用的是另一份 AshDesk
    const QString otherSvc = QStringLiteral(R"("D:\Tools\AshDesk\bin\adrd_svc.exe" service)");
    state = {true, true, otherSvc};
    ashdesk::MainWindowTestAccess::setServiceTestHooks(window, fakeInstall, [&](const QString &) { return state; });
    EXPECT_EQ(chip->text(), "用的是另一份 AshDesk");
    EXPECT_EQ(chip->property("tone").toString(), "warn");
    EXPECT_FALSE(primaryBtn->isHidden());
    EXPECT_EQ(primaryBtn->text(), "换成这一份…");
    EXPECT_FALSE(uninstallBtn->isHidden());
    EXPECT_FALSE(note->isHidden());
    EXPECT_EQ(note->property("tone").toString(), "info");
    EXPECT_EQ(noteText->text(), QStringLiteral("系统服务现在用的是 %1").arg(ashdesk::serviceProgram(otherSvc)));

    // 5. 前置密钥/TOTP 冲突拦截：不弹确认框、行内红字提示，调整设置后清除错误
    state = {false, false, {}};
    ashdesk::MainWindowTestAccess::setServiceTestHooks(
        window, fakeInstall, [&](const QString &) { return state; },
        [&](const ashdesk::ElevatedCommand &cmd, bool installing, const std::function<void(int)> &done) {
            runnerCalled = true;
            lastCommand = cmd;
            lastInstalling = installing;
            pendingDone = done;
            return true;
        });
    control<QComboBox>(window, "totp")->setCurrentIndex(1);
    primaryBtn->click();
    EXPECT_TRUE(installDlg->isHidden());
    EXPECT_FALSE(runnerCalled);
    EXPECT_FALSE(note->isHidden());
    EXPECT_EQ(note->property("tone").toString(), "err");
    EXPECT_TRUE(noteText->text().contains("系统服务读不到你账户里存的共享密钥和二次验证密钥，不能安装"));

    control<QComboBox>(window, "totp")->setCurrentIndex(0);
    EXPECT_TRUE(note->isHidden());

    control<QCheckBox>(window, "numberHost")->setChecked(false);
    primaryBtn->click();
    EXPECT_TRUE(installDlg->isHidden());
    EXPECT_FALSE(note->isHidden());
    EXPECT_EQ(note->property("tone").toString(), "err");
    control<QCheckBox>(window, "numberHost")->setChecked(true);
    EXPECT_TRUE(note->isHidden());

    // 6. 安装返回非 0 退出码：行内持久红字报错
    primaryBtn->click();
    ASSERT_FALSE(installDlg->isHidden());
    control<QPushButton>(*installDlg, "confirmServiceInstall")->click();
    EXPECT_TRUE(installDlg->isHidden());
    ASSERT_TRUE(runnerCalled);
    EXPECT_TRUE(lastInstalling);
    ASSERT_TRUE(pendingDone);
    pendingDone(1603);
    EXPECT_FALSE(note->isHidden());
    EXPECT_EQ(note->property("tone").toString(), "err");
    EXPECT_TRUE(noteText->text().contains("系统服务安装失败（退出码 1603）"));
    EXPECT_TRUE(noteText->text().contains("install.ps1 -InPlace -Service"));
}

TEST(DesktopService, GlassModalsOfferOnceAndRespectCancelAndStreamNoticeAndEnglish) {
    struct ScopedProgramData {
        QByteArray prior = qgetenv("ProgramData");
        bool had = qEnvironmentVariableIsSet("ProgramData");
        explicit ScopedProgramData(const QString &dir) { qputenv("ProgramData", dir.toUtf8()); }
        ~ScopedProgramData() {
            if (had) qputenv("ProgramData", prior);
            else qunsetenv("ProgramData");
        }
    };
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const ScopedProgramData scopedProgramData(temp.filePath("programdata"));
    const QString fakeInstall = temp.filePath("AshDeskCopy");
    ASSERT_TRUE(QDir().mkpath(fakeInstall + "/bin"));
    FakeCores cores;

    QSettings settings(temp.filePath("desktop.ini"), QSettings::IniFormat);
    settings.setValue("serviceName", "AshDeskTestSvc");
    ashdesk::MainWindow window(settings, cores.directory.path(), temp.filePath("data"));
    ashdesk::ServiceInspection state;
    int runnerCalls = 0;
    ashdesk::ElevatedCommand lastCommand;
    bool lastInstalling = false;
    std::function<void(int)> lastDone;
    ashdesk::MainWindowTestAccess::setServiceTestHooks(
        window, fakeInstall, [&](const QString &) { return state; },
        [&](const ashdesk::ElevatedCommand &cmd, bool installing, const std::function<void(int)> &done) {
            ++runnerCalls;
            lastCommand = cmd;
            lastInstalling = installing;
            lastDone = done;
            return true;
        });

    auto *installDlg = control<QWidget>(window, "serviceInstallConfirm");
    auto *uninstallDlg = control<QWidget>(window, "serviceUninstallConfirm");
    auto *switchDlg = control<QWidget>(window, "serviceSwitchConfirm");

    // 冲突设置下 offerService() 跳过且不置 service/offered
    control<QComboBox>(window, "totp")->setCurrentIndex(1);
    window.offerService();
    EXPECT_TRUE(installDlg->isHidden());
    EXPECT_FALSE(settings.value("service/offered", false).toBool());

    // 合规后首次 offerService() 弹出玻璃确认框，且不再含“号码”术语
    control<QComboBox>(window, "totp")->setCurrentIndex(0);
    window.offerService();
    ASSERT_FALSE(installDlg->isHidden());
    EXPECT_TRUE(settings.value("service/offered", false).toBool());
    {
        const QList<QLabel *> labels = installDlg->findChildren<QLabel *>();
        const auto hasText = [&](const QString &needle) {
            return std::any_of(labels.begin(), labels.end(), [&](const QLabel *l) { return l->text().contains(needle); });
        };
        EXPECT_TRUE(hasText("装成系统服务？"));
        EXPECT_TRUE(hasText("装好以后，本机的设备代码会换成服务的设备代码。"));
        EXPECT_FALSE(hasText("号码"));
    }
    control<QPushButton>(*installDlg, "cancelServiceInstall")->click();
    EXPECT_TRUE(installDlg->isHidden());
    EXPECT_EQ(runnerCalls, 0);
    window.offerService();
    EXPECT_TRUE(installDlg->isHidden());

    // 正在流式被控时点“安装…”，弹窗提示“安装会先结束当前的远程协助会话。”；确认后先停主机再调提权
    window.show();
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav3")->click();
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return !cores.calls().isEmpty() && control<ashdesk::CoreProcess>(window, "hostCore")->busy(); }));
    ashdesk::MainWindowTestAccess::setHostStreamingPhase(window, "stream");
    control<QPushButton>(window, "service")->click();
    ASSERT_FALSE(installDlg->isHidden());
    {
        const QList<QLabel *> labels = installDlg->findChildren<QLabel *>();
        EXPECT_TRUE(std::any_of(labels.begin(), labels.end(), [](const QLabel *l) {
            return l->text().contains("安装会先结束当前的远程协助会话。");
        }));
    }
    control<QPushButton>(*installDlg, "confirmServiceInstall")->click();
    EXPECT_TRUE(installDlg->isHidden());
    ASSERT_TRUE(waitUntil([&] { return runnerCalls == 1; }));
    EXPECT_TRUE(lastInstalling);
    EXPECT_TRUE(lastCommand.parameters.contains("-Service"));
    ASSERT_TRUE(lastDone);
    lastDone(0);

    // 卸载确认框与取消/确认
    const QString localSvc = QStringLiteral("\"") + QDir::toNativeSeparators(fakeInstall + "/bin/adrd_svc.exe") + QStringLiteral("\" service");
    state = {true, true, localSvc};
    ashdesk::MainWindowTestAccess::setServiceTestHooks(
        window, fakeInstall, [&](const QString &) { return state; },
        [&](const ashdesk::ElevatedCommand &cmd, bool installing, const std::function<void(int)> &done) {
            ++runnerCalls;
            lastCommand = cmd;
            lastInstalling = installing;
            lastDone = done;
            return true;
        });
    control<QPushButton>(window, "serviceUninstall")->click();
    ASSERT_FALSE(uninstallDlg->isHidden());
    {
        const QList<QLabel *> labels = uninstallDlg->findChildren<QLabel *>();
        EXPECT_TRUE(std::any_of(labels.begin(), labels.end(), [](const QLabel *l) {
            return l->text().contains("卸载系统服务？");
        }));
    }
    control<QPushButton>(*uninstallDlg, "cancelServiceUninstall")->click();
    EXPECT_TRUE(uninstallDlg->isHidden());
    EXPECT_EQ(runnerCalls, 1);

    control<QPushButton>(window, "serviceUninstall")->click();
    ASSERT_FALSE(uninstallDlg->isHidden());
    control<QPushButton>(*uninstallDlg, "confirmServiceUninstall")->click();
    EXPECT_TRUE(uninstallDlg->isHidden());
    EXPECT_EQ(runnerCalls, 2);
    EXPECT_FALSE(lastInstalling);
    EXPECT_EQ(lastCommand.parameters, "uninstall");
    state = {false, false, {}};
    lastDone(0);

    // 换成这一份 AshDesk 确认框
    ashdesk::MainWindowTestAccess::setHostStreamingPhase(window, {});
    state = {true, true, R"("D:\Tools\AshDesk\bin\adrd_svc.exe" service)"};
    ashdesk::MainWindowTestAccess::setServiceTestHooks(
        window, fakeInstall, [&](const QString &) { return state; },
        [&](const ashdesk::ElevatedCommand &cmd, bool installing, const std::function<void(int)> &done) {
            ++runnerCalls;
            lastCommand = cmd;
            lastInstalling = installing;
            lastDone = done;
            return true;
        });
    control<QPushButton>(window, "service")->click();
    ASSERT_FALSE(switchDlg->isHidden());
    {
        const QList<QLabel *> labels = switchDlg->findChildren<QLabel *>();
        EXPECT_TRUE(std::any_of(labels.begin(), labels.end(), [](const QLabel *l) {
            return l->text().contains("换成这一份 AshDesk？");
        }));
        EXPECT_TRUE(std::any_of(labels.begin(), labels.end(), [](const QLabel *l) {
            return l->text().contains(QStringLiteral(R"(D:\Tools\AshDesk\bin\adrd_svc.exe)"));
        }));
    }
    control<QPushButton>(*switchDlg, "cancelServiceSwitch")->click();
    EXPECT_EQ(runnerCalls, 2);
    control<QPushButton>(window, "service")->click();
    control<QPushButton>(*switchDlg, "confirmServiceSwitch")->click();
    ASSERT_TRUE(waitUntil([&] { return runnerCalls == 3; }));
    EXPECT_TRUE(lastInstalling);
    ASSERT_TRUE(lastDone);
    lastDone(0);

    // 英文翻译覆盖 DS-07 / DS-A601-01
    struct ChineseRestore {
        ~ChineseRestore() { ashdesk::useLanguage(1); }
    } restore;
    ashdesk::useLanguage(2);
    QSettings enSettings(temp.filePath("desktop_en.ini"), QSettings::IniFormat);
    enSettings.setValue("serviceName", "AshDeskTestSvc");
    ashdesk::MainWindow enWindow(enSettings, temp.path(), temp.filePath("data_en"));
    ashdesk::ServiceInspection enState{true, false, localSvc};
    ashdesk::MainWindowTestAccess::setServiceTestHooks(enWindow, fakeInstall, [&](const QString &) { return enState; });
    EXPECT_EQ(control<QLabel>(enWindow, "serviceChip")->text(), "Stopped");
    EXPECT_EQ(control<QLabel>(enWindow, "serviceNoteText")->text(), "The system service is installed but not running.");
    EXPECT_EQ(control<QPushButton>(enWindow, "service")->text(), "Install…");
    EXPECT_EQ(control<QPushButton>(enWindow, "serviceUninstall")->text(), "Uninstall…");
    enState = {true, true, R"("D:\Tools\AshDesk\bin\adrd_svc.exe" service)"};
    ashdesk::MainWindowTestAccess::setServiceTestHooks(enWindow, fakeInstall, [&](const QString &) { return enState; });
    EXPECT_EQ(control<QLabel>(enWindow, "serviceChip")->text(), "Uses another copy of AshDesk");
    EXPECT_EQ(control<QPushButton>(enWindow, "service")->text(), "Use this copy…");
    control<QPushButton>(enWindow, "service")->click();
    auto *enSwitchDlg = control<QWidget>(enWindow, "serviceSwitchConfirm");
    EXPECT_FALSE(enSwitchDlg->isHidden());
    const QList<QLabel *> enLabels = enSwitchDlg->findChildren<QLabel *>();
    EXPECT_TRUE(std::any_of(enLabels.begin(), enLabels.end(), [](const QLabel *l) {
        return l->text() == "Switch to this copy of AshDesk?";
    }));
}

#ifdef Q_OS_WIN
TEST(DesktopCore, ClientClosesItsViewerThroughTheControlPipe) {
    const QString program = QDir(QCoreApplication::applicationDirPath()).filePath("adrd_client.exe");
    if (!QFileInfo::exists(program)) GTEST_SKIP() << "Standalone UI build has no Windows client";
    QUdpSocket reservation;
    ASSERT_TRUE(reservation.bind(QHostAddress::LocalHost, 0));
    const QString port = QString::number(reservation.localPort());
    ashdesk::CoreProcess client;
    QString output;
    QStringList phases;
    bool launched = false;
    QObject::connect(&client, &ashdesk::CoreProcess::output, &client, [&](const QString &text) { output += text; });
    QObject::connect(&client, &ashdesk::CoreProcess::launched, &client, [&] { launched = true; });
    QObject::connect(&client, &ashdesk::CoreProcess::message, &client, [&](const ashdesk::CoreMessage &message) {
        if (message.topic == "phase") phases << message.value("phase");
    });
    ASSERT_TRUE(client.start(program, {"--host", "127.0.0.1", "--port", port, "--ui-control",
                                      "--no-input", "--no-audio", "--clip", "off", "--files", "off"}));
    // 没有主机在听：真客户端报的是连接前的某个阶段，不会是 stream
    ASSERT_TRUE(waitUntil([&] { return launched && !phases.isEmpty(); })) << output.toStdString();
    for (const QString &phase : std::as_const(phases))
        EXPECT_TRUE(QStringList({"lookup", "handshake", "negotiate", "configure"}).contains(phase)) << phase.toStdString();
    EXPECT_FALSE(output.contains("@ui "));
    client.stop();
    ASSERT_TRUE(waitUntil([&] { return !client.busy(); })) << output.toStdString();
    EXPECT_EQ(client.status(), QStringLiteral("已停止")) << output.toStdString();
    EXPECT_TRUE(output.contains("SUMMARY")) << output.toStdString();
}

// N4：真客户端按号码连、对方没回话就有结论的两种情况，界面那边的流程就是照这两条写的（假核心也是照它们抄的）。
// 记住设备的文件给一个空的临时位置，不读用户自己的那份；信令服务是本机一个只收不答的端口，不连公网
TEST(DesktopCore, ClientByNumberNeedsAPasswordUnlessRememberedAndReadsItFromStdin) {
    const QString program = QDir(QCoreApplication::applicationDirPath()).filePath("adrd_client.exe");
    if (!QFileInfo::exists(program)) {
        GTEST_SKIP() << "Standalone UI build has no Windows client";
    }
    const QTemporaryDir directory;
    const QStringList common{"--ui-control",   "--known-file", directory.filePath("known.dpapi"), "--device-file", directory.filePath("device.dpapi"),
                             "--no-input",     "--no-audio",   "--clip",                          "off",           "--files",
                             "off"};
    QUdpSocket silent;
    ASSERT_TRUE(silent.bind(QHostAddress::LocalHost, 0));
    const QStringList target{"--connect", QStringLiteral("123456789@127.0.0.1:%1").arg(silent.localPort())};
    const auto run = [&](const QStringList &arguments, const QString &typed, QList<ashdesk::CoreMessage> &messages) {
        ashdesk::CoreProcess client;
        int code = -2;
        QObject::connect(&client, &ashdesk::CoreProcess::finished, &client, [&](int exitCode) { code = exitCode; });
        QObject::connect(&client, &ashdesk::CoreProcess::message, &client,
                         [&](const ashdesk::CoreMessage &message) { messages << message; });
        QObject::connect(&client, &ashdesk::CoreProcess::launched, &client, [&] {
            if (!typed.isEmpty()) {
                client.send(typed);
            }
        });
        EXPECT_TRUE(client.start(program, arguments + common));
        EXPECT_TRUE(waitUntil([&] { return code != -2; }));
        return code;
    };
    // 不带密码、对方也没记住这台设备：先问信令服务对方在不在、收不收密码（不叫醒对方）。信令服务一直不答：
    // 问几次、一秒多以后照样报 error=30，退出码 3；在这之前不报任何阶段（界面靠这一点不把试连当成在连）
    constexpr qint64 kRetriedMs = 1000;              // 不答的话客户端要重问，比一次往返长得多
    constexpr qint64 kGaveUpMs = 8000;               // 一直等下去就是坏了
    QList<ashdesk::CoreMessage> needed;
    QElapsedTimer timer;
    timer.start();
    EXPECT_EQ(run(target, {}, needed), 3);
    const qint64 waited = timer.elapsed();
    std::cout << "[ perf ] client without a password gives up on a silent rendezvous server after " << waited << " ms\n";
    EXPECT_GE(waited, kRetriedMs);
    EXPECT_LT(waited, kGaveUpMs);
    ASSERT_EQ(needed.size(), 1);
    EXPECT_EQ(needed[0].topic, "error");
    EXPECT_EQ(needed[0].value("error"), "30");
    EXPECT_FALSE(needed[0].value("text").isEmpty());
    // 问的确实是 --connect 里的那台信令服务，问的是那个号码
    int queries = 0;
    while (silent.hasPendingDatagrams()) {
        const QByteArray query = silent.receiveDatagram().data();
        EXPECT_TRUE(query.contains("123456789")) << query.toHex().toStdString();
        ++queries;
    }
    EXPECT_GE(queries, 1);
    std::cout << "[ info ] " << queries << " lookups sent\n";
    // --password -：密码是界面写进 stdin 的那一行。格式不对（7 位数字）在本地就拒绝：error=31，退出码 3，不去问信令服务
    QList<ashdesk::CoreMessage> malformed;
    EXPECT_EQ(run(target + QStringList{"--password", "-"}, "1234567", malformed), 3);
    ASSERT_EQ(malformed.size(), 1);
    EXPECT_EQ(malformed[0].value("error"), "31");
    EXPECT_FALSE(malformed[0].value("text").isEmpty());
    EXPECT_FALSE(silent.hasPendingDatagrams());
}

TEST(DesktopCore, HostReportsListeningAndATemporaryCodeWritesItsLogAndListsDevices) {
    const QString program = QDir(QCoreApplication::applicationDirPath()).filePath("adrd_host.exe");
    if (!QFileInfo::exists(program)) GTEST_SKIP() << "Standalone UI build has no Windows host";
    QTemporaryDir directory;
    QUdpSocket reservation;
    ASSERT_TRUE(reservation.bind(QHostAddress::LocalHost, 0));
    const QString port = QString::number(reservation.localPort());
    reservation.close();
    const QStringList store{"--device-store", directory.filePath("devices.dpapi")};
    const QString log = ashdesk::coreLogFile(directory.filePath("logs"), "host");
    ashdesk::CoreProcess host;
    QString output;
    QList<ashdesk::CoreMessage> messages;
    QObject::connect(&host, &ashdesk::CoreProcess::output, &host, [&](const QString &text) { output += text; });
    QObject::connect(&host, &ashdesk::CoreProcess::message, &host,
                     [&](const ashdesk::CoreMessage &message) { messages << message; });
    const auto reported = [&](const QString &topic, const QString &key, const QString &value) {
        return std::any_of(messages.cbegin(), messages.cend(), [&](const ashdesk::CoreMessage &message) {
            return message.topic == topic && message.value(key) == value;
        });
    };
    ASSERT_TRUE(host.start(program, QStringList{"--ui-control", "--bind", "127.0.0.1", "--port", port, "--test-pattern",
                                                "160x96", "--tp-cpu", "--encoder", "ae264", "--keep-desktop", "--cleartype",
                                                "--audio", "off", "--clip", "off", "--files", "off", "--takeover-confirm",
                                                "never", "--audit-log", directory.filePath("audit.log"), "--pair-temp",
                                                "--log", log} +
                                        store));
    ASSERT_TRUE(waitUntil([&] { return reported("phase", "phase", "listening") && reported("pair", "temp", "1"); }))
        << output.toStdString();
    const auto pairing = std::find_if(messages.cbegin(), messages.cend(),
                                      [](const ashdesk::CoreMessage &message) { return message.topic == "pair"; });
    EXPECT_TRUE(QRegularExpression("^\\d{6}$").match(pairing->value("code")).hasMatch()) << pairing->value("code").toStdString();
    EXPECT_EQ(pairing->value("ttl"), "600");
    EXPECT_FALSE(output.contains("@ui "));
    host.stop();
    ASSERT_TRUE(waitUntil([&] { return !host.busy(); })) << output.toStdString();
    EXPECT_EQ(host.status(), QStringLiteral("已停止")) << output.toStdString();
    EXPECT_GT(QFileInfo(log).size(), 0);

    // 还没有设备配上：列表是空的，退出码 0，除状态行外不往界面的管道写别的
    ashdesk::CoreProcess list;
    int code = -2;
    int devices = 0;
    QObject::connect(&list, &ashdesk::CoreProcess::finished, &list, [&](int exitCode) { code = exitCode; });
    QObject::connect(&list, &ashdesk::CoreProcess::message, &list, [&](const ashdesk::CoreMessage &message) {
        if (message.topic == "device") ++devices;
    });
    ASSERT_TRUE(list.start(program, QStringList{"--devices", "--ui-control"} + store));
    ASSERT_TRUE(waitUntil([&] { return code != -2; }));
    EXPECT_EQ(code, 0);
    EXPECT_EQ(devices, 0);
}

// 号码连接设计 N3：真的信令服务 + 真的主机。主机登记上以后报本机号码和连接密码，界面要它换一个密码就换。
// N4：两种密码的设置也照界面发的命令改、照格式报回来；真客户端不带密码试连时，信令服务按主机登记的状态给它结论
TEST(DesktopCore, HostReportsItsNumberAndPasswordAndIssuesANewPasswordOnRequest) {
    const QDir programs(QCoreApplication::applicationDirPath());
    const QString program = programs.filePath("adrd_host.exe");
    const QString server = programs.filePath("adrd_rdv.exe");
    const QString client = programs.filePath("adrd_client.exe");
    if (!QFileInfo::exists(program) || !QFileInfo::exists(server) || !QFileInfo::exists(client)) {
        GTEST_SKIP() << "Standalone UI build has no Windows host";
    }
    const QTemporaryDir directory;
    QUdpSocket reservation;
    QUdpSocket hostReservation;
    ASSERT_TRUE(reservation.bind(QHostAddress::LocalHost, 0));
    ASSERT_TRUE(hostReservation.bind(QHostAddress::LocalHost, 0));
    const QString serverPort = QString::number(reservation.localPort());
    const QString hostPort = QString::number(hostReservation.localPort());
    reservation.close();
    hostReservation.close();
    QProcess rendezvous;
    rendezvous.setProcessChannelMode(QProcess::MergedChannels);
    rendezvous.start(server, {"--port", serverPort, "--tcp-port", "0"});
    ASSERT_TRUE(rendezvous.waitForStarted());

    ashdesk::CoreProcess host;
    QString output;
    QStringList numbers;
    QStringList passwords;
    QStringList registered;
    QStringList fixed;                               // N4：每条 @ui fixed 记成 "set值:error值"
    QStringList temps;                               // 每条 @ui temp 记成 "on值:keep值:error值"
    QStringList trusts;                              // 每条 @ui trusted 记成 "ok值:error值"
    QStringList listed;                              // 每条 @ui devices 的 n
    QObject::connect(&host, &ashdesk::CoreProcess::output, &host, [&](const QString &text) { output += text; });
    QObject::connect(&host, &ashdesk::CoreProcess::message, &host, [&](const ashdesk::CoreMessage &message) {
        if (message.topic == "fixed") {
            fixed << message.value("set") + ':' + message.value("error");
        }
        if (message.topic == "trusted") {
            trusts << message.value("ok") + ':' + message.value("error");
        }
        if (message.topic == "temp") {
            temps << message.value("on") + ':' + message.value("keep") + ':' + message.value("error");
        }
        if (message.topic == "devices") {
            listed << message.value("n");
        }
        if (message.topic == "number") {
            numbers << message.value("id");
        }
        if (message.topic == "number" && message.values.contains("online")) {
            registered << message.value("online");
        }
        if (message.topic == "password") {
            passwords << message.value("code");
        }
    });
    const QString numberFile = directory.filePath("number.txt");
    ASSERT_TRUE(host.start(program, {"--ui-control", "--bind", "127.0.0.1", "--port", hostPort, "--test-pattern", "160x96", "--tp-cpu",
                                     "--encoder", "ae264", "--keep-desktop", "--cleartype", "--audio", "off", "--clip", "off",
                                     "--files", "off", "--takeover-confirm", "never", "--rendezvous", "127.0.0.1:" + serverPort,
                                     "--number", "--number-file", numberFile, "--password", "--device-store",
                                     directory.filePath("devices.dpapi"), "--log", ashdesk::coreLogFile(directory.filePath("logs"), "host")}));
    ASSERT_TRUE(waitUntil([&] { return !numbers.isEmpty() && !passwords.isEmpty(); })) << output.toStdString();
    EXPECT_TRUE(QRegularExpression("^[1-9]\\d{8}$").match(numbers.constLast()).hasMatch()) << numbers.constLast().toStdString();
    EXPECT_TRUE(QRegularExpression("^\\d{8}$").match(passwords.constLast()).hasMatch());
    // 号码和证明它归本机的密钥落在交给主机的文件里，不碰用户的 %LOCALAPPDATA%
    QFile stored(numberFile);
    ASSERT_TRUE(stored.open(QIODevice::ReadOnly));
    EXPECT_EQ(QString::fromLatin1(stored.readAll()).trimmed(), numbers.constLast());
    ASSERT_TRUE(waitUntil([&] { return QFileInfo::exists(numberFile + ".key"); }));
    // 登记上了要说一声：号码显示得出来不等于别人找得到
    ASSERT_TRUE(waitUntil([&] { return !registered.isEmpty(); })) << output.toStdString();
    EXPECT_EQ(registered, QStringList{"1"});
    const QString first = passwords.constLast();
    host.send("password new");
    ASSERT_TRUE(waitUntil([&] { return passwords.constLast() != first; })) << output.toStdString();
    EXPECT_TRUE(QRegularExpression("^\\d{8}$").match(passwords.constLast()).hasMatch());
    // N4：界面这一节靠假核心测的那几条命令，在真主机上的答复就是假核心照抄的格式。
    // 启动时报固定密码还没设；8 位数字不算固定密码（weak）；设上、清掉各报一条；设备表是空的
    ASSERT_FALSE(fixed.isEmpty());
    EXPECT_EQ(fixed[0], "0:");
    host.send("password fixed 12345678");
    ASSERT_TRUE(waitUntil([&] { return fixed.size() == 2; })) << output.toStdString();
    EXPECT_EQ(fixed[1], "0:weak");
    host.send("password fixed Summer-2026");
    ASSERT_TRUE(waitUntil([&] { return fixed.size() == 3; })) << output.toStdString();
    EXPECT_EQ(fixed[2], "1:");
    EXPECT_TRUE(QFileInfo::exists(numberFile + ".pw"));
    host.send("password fixed-clear");
    ASSERT_TRUE(waitUntil([&] { return fixed.size() == 4; })) << output.toStdString();
    EXPECT_EQ(fixed[3], "0:");
    host.send("devices");
    ASSERT_TRUE(waitUntil([&] { return !listed.isEmpty(); })) << output.toStdString();
    EXPECT_EQ(listed, QStringList{"0"});
    // 界面信任设备时发的是 trust 设备号；不带的命令行、旧界面照旧能发。现在没有用密码连进来的会话：两种都答 none
    host.send("trust 00112233445566778899aabbccddeeff");
    ASSERT_TRUE(waitUntil([&] { return trusts.size() == 1; })) << output.toStdString();
    EXPECT_EQ(trusts[0], "0:none");
    host.send("trust");
    ASSERT_TRUE(waitUntil([&] { return trusts.size() == 2; })) << output.toStdString();
    EXPECT_EQ(trusts[1], "0:none");

    // 真客户端不带密码、也没被记住时按号码连：先问信令服务（不叫醒主机），在报任何阶段之前以退出码 3 结束。
    // 界面的试连照这几条走：对方收密码 30（去问密码），不在线 26、两种密码都没开 21（这两种不问）
    const auto trial = [&](const QString &target) {
        ashdesk::CoreProcess process;
        int code = -2;
        int phases = 0;
        QString error;
        QObject::connect(&process, &ashdesk::CoreProcess::finished, &process, [&](int exitCode) { code = exitCode; });
        QObject::connect(&process, &ashdesk::CoreProcess::message, &process, [&](const ashdesk::CoreMessage &message) {
            if (message.topic == "phase") {
                ++phases;
            }
            if (message.topic == "error") {
                error = message.value("error");
            }
        });
        EXPECT_TRUE(process.start(client, {"--connect", target + "@127.0.0.1:" + serverPort, "--ui-control", "--known-file",
                                           directory.filePath("known.dpapi"), "--device-file", directory.filePath("device.dpapi"),
                                           "--no-input", "--no-audio", "--clip", "off", "--files", "off"}));
        EXPECT_TRUE(waitUntil([&] { return code != -2; }));
        EXPECT_EQ(code, 3) << target.toStdString();
        EXPECT_EQ(phases, 0) << target.toStdString();
        return error;
    };
    const QString number = numbers.constLast();
    const QString nobody = number == "111111111" ? QStringLiteral("222222222") : QStringLiteral("111111111");
    constexpr qint64 kAnsweredMs = 1000;            // 信令服务答了就用不着等它重问（不答时要一秒多）
    QElapsedTimer timer;
    timer.start();
    EXPECT_EQ(trial(number), "30");
    std::cout << "[ perf ] client without a password learns that the host takes passwords in " << timer.elapsed() << " ms\n";
    EXPECT_LT(timer.elapsed(), kAnsweredMs);
    EXPECT_EQ(trial(nobody), "26");

    // 临时密码的两项设置：启动时报开着、用过就换；改一项报一条。关了以后主机报的密码是空的，开回来出一个新码
    ASSERT_FALSE(temps.isEmpty());
    EXPECT_EQ(temps[0], "1:0:");
    host.send("password temp keep");
    ASSERT_TRUE(waitUntil([&] { return temps.size() == 2; })) << output.toStdString();
    EXPECT_EQ(temps[1], "1:1:");
    host.send("password temp off");
    ASSERT_TRUE(waitUntil([&] { return temps.size() == 3 && passwords.constLast().isEmpty(); })) << output.toStdString();
    EXPECT_EQ(temps[2], "0:1:");
    // 临时密码关了、固定密码也没设：主机在信令服务上不再说收密码，试连报 21。主机改登记要一会儿，先报 30 的再试几次
    constexpr int kRegisterTries = 30;
    constexpr int kRegisterWaitMs = 100;
    QString closed = trial(number);
    for (int i = 0; i < kRegisterTries && closed == "30"; ++i) {
        QTest::qWait(kRegisterWaitMs);
        closed = trial(number);
    }
    EXPECT_EQ(closed, "21");
    host.send("password temp on");
    ASSERT_TRUE(waitUntil([&] { return temps.size() == 4 && !passwords.constLast().isEmpty(); })) << output.toStdString();
    EXPECT_EQ(temps[3], "1:1:");
    EXPECT_TRUE(QRegularExpression("^\\d{8}$").match(passwords.constLast()).hasMatch());
    host.send("password temp rotate");
    ASSERT_TRUE(waitUntil([&] { return temps.size() == 5; })) << output.toStdString();
    EXPECT_EQ(temps[4], "1:0:");
    host.send("password temp 6");
    ASSERT_TRUE(waitUntil([&] { return temps.size() == 6 && passwords.constLast().size() == 6; })) << output.toStdString();
    EXPECT_EQ(temps[5], "1:0:");
    EXPECT_TRUE(QRegularExpression("^\\d{6}$").match(passwords.constLast()).hasMatch());
    host.send("password temp 10");
    ASSERT_TRUE(waitUntil([&] { return temps.size() == 7 && passwords.constLast().size() == 10; })) << output.toStdString();
    EXPECT_EQ(temps[6], "1:0:");
    EXPECT_TRUE(QRegularExpression("^\\d{10}$").match(passwords.constLast()).hasMatch());
    EXPECT_TRUE(QFileInfo::exists(numberFile + ".pwopt"));
    // 明文的固定密码不进主机的输出
    EXPECT_FALSE(output.contains("Summer-2026")) << output.toStdString();
    EXPECT_FALSE(output.contains("@ui "));
    host.stop();
    ASSERT_TRUE(waitUntil([&] { return !host.busy(); })) << output.toStdString();
    rendezvous.kill();
    rendezvous.waitForFinished();
}

// 借鉴设计 A2：真的服务（前台调试）拉起真的主机。界面要按服务管道的 DACL（只给 FILE_GENERIC_READ | FILE_WRITE_DATA）打开，
// QLocalServer 建的管道权限是全的，测不出这一点
TEST(DesktopCore, WindowAttachesToTheRealServiceThroughItsRestrictedPipe) {
    const QString cores = QCoreApplication::applicationDirPath();
    const QString service = QDir(cores).filePath("adrd_svc.exe");
    const QString host = QDir(cores).filePath("adrd_host.exe");
    if (!QFileInfo::exists(service) || !QFileInfo::exists(host)) GTEST_SKIP() << "Standalone UI build has no Windows service";
    const QTemporaryDir directory;
    QUdpSocket reservation;
    ASSERT_TRUE(reservation.bind(QHostAddress::LocalHost, 0));
    const QString port = QString::number(reservation.localPort());
    reservation.close();
    const QString name = QStringLiteral("AshDeskSvcGtest%1").arg(QCoreApplication::applicationPid());
    const QString hostArguments = QStringLiteral("--bind 127.0.0.1 --port %1 --test-pattern 160x96 --tp-cpu --encoder ae264 --keep-desktop "
                                                 "--cleartype --audio off --clip off --files off --takeover-confirm never "
                                                 "--device-store %2 --audit-log %3")
                                      .arg(port, QDir::toNativeSeparators(directory.filePath("devices.dpapi")),
                                           QDir::toNativeSeparators(directory.filePath("audit.log")));
    QProcess supervisor;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("ProgramData", QDir::toNativeSeparators(directory.path()));   // 服务日志写到这里，不进本机的 ProgramData
    supervisor.setProcessEnvironment(environment);
    supervisor.setProcessChannelMode(QProcess::MergedChannels);
    supervisor.start(service, {"run", "--console", "--name", name, "--host-exe", QDir::toNativeSeparators(host), "--host-args", hostArguments});
    ASSERT_TRUE(supervisor.waitForStarted());

    QSettings settings(directory.filePath("desktop.ini"), QSettings::IniFormat);
    settings.setValue("serviceName", name);
    ashdesk::MainWindow window(settings, cores, directory.filePath("data"));
    window.show();
    auto *core = control<ashdesk::CoreProcess>(window, "hostCore");
    auto *hostStatus = control<QLabel>(window, "hostStatus");
    const bool listening = waitUntil([&] { return core->attached() && hostStatus->text() == QStringLiteral("主机运行中"); });
    if (auto *quit = window.findChild<QAction *>("trayQuit")) {
        quit->trigger();
    } else {
        window.close();
    }
    supervisor.kill();
    supervisor.waitForFinished();
    EXPECT_TRUE(listening) << hostStatus->text().toStdString() << "\n" << supervisor.readAll().toStdString();
}

TEST(DesktopCore, NetworkDiagnosticsShowEveryItemAndTheVerdictOfTheRealHost) {
    const QString cores = QCoreApplication::applicationDirPath();
    if (!QFileInfo::exists(QDir(cores).filePath("adrd_host.exe"))) GTEST_SKIP() << "Standalone UI build has no Windows host";
    QTemporaryDir directory;
    QSettings settings(directory.filePath("desktop.ini"), QSettings::IniFormat);
    // 号码连接开着时没填信令服务器会去测内置的那一台：测试不往公网上发包，先关掉
    settings.setValue("host/number", false);
    ashdesk::MainWindow window(settings, cores, directory.filePath("data"));
    window.show();
    auto *start = control<QPushButton>(window, "startNetdiag");
    ASSERT_TRUE(start->isEnabled());
    start->click();
    ASSERT_TRUE(waitUntil([&] { return start->isEnabled(); }));
    // 没填信令服务器：核心每一项都明说没测，结论是判断不了
    for (const char *item : {"nat", "udp", "tcp", "relay_rtt", "portmap", "firewall"}) {
        const auto icon = control<ashdesk::DiagStatusIcon>(window, qPrintable(QStringLiteral("diag-icon-") + item))->state();
        EXPECT_TRUE(icon == ashdesk::DiagStatusIcon::State::Ok || icon == ashdesk::DiagStatusIcon::State::Bad) << item;
        const QString value = control<QLabel>(window, qPrintable(QStringLiteral("diag-") + item))->text();
        EXPECT_FALSE(value.isEmpty()) << item;
        EXPECT_NE(value, QStringLiteral("未检查")) << item;
        EXPECT_NE(value, QStringLiteral("检查中")) << item;
        EXPECT_NE(value, QStringLiteral("等待")) << item;
    }
    const QString verdict = control<QLabel>(window, "netdiagVerdict")->text();
    EXPECT_FALSE(verdict.isEmpty());
    EXPECT_NE(verdict, QStringLiteral("诊断没有完成"));
    window.close();
}

TEST(DesktopCore, HostPerformsNormalCleanupForSplitStopAndClosedParentPipe) {
    const QString program = QDir(QCoreApplication::applicationDirPath()).filePath("adrd_host.exe");
    if (!QFileInfo::exists(program)) GTEST_SKIP() << "Standalone UI build has no Windows host";
    QTemporaryDir directory;
    for (const bool closeOnly : {false, true}) {
        QUdpSocket reservation;
        ASSERT_TRUE(reservation.bind(QHostAddress::LocalHost, 0));
        const QString port = QString::number(reservation.localPort());
        reservation.close();
        QProcess host;
        QString output;
        QStringDecoder decoder(QStringDecoder::Utf8);
        host.setProcessChannelMode(QProcess::MergedChannels);
        host.setWorkingDirectory(QFileInfo(program).absolutePath());
        QObject::connect(&host, &QProcess::readyReadStandardOutput, &host, [&] {
            output += decoder(host.readAllStandardOutput());
        });
        host.start(program, {"--ui-control", "--bind", "127.0.0.1", "--port", port,
                            "--test-pattern", "160x96", "--tp-cpu", "--encoder", "ae264",
                            "--keep-desktop", "--cleartype", "--audio", "off", "--clip", "off",
                            "--files", "off", "--takeover-confirm", "never",
                            "--device-store", directory.filePath("devices.dpapi"),
                            "--audit-log", directory.filePath("audit.log")});
        ASSERT_TRUE(waitUntil([&] { return output.contains(QStringLiteral("等待客户端")); })) << output.toStdString();
        if (!closeOnly) {
            host.write("st");
            host.waitForBytesWritten(1000);
            QTest::qWait(150);
            EXPECT_EQ(host.state(), QProcess::Running);
            host.write("op\n");
        }
        host.closeWriteChannel();
        ASSERT_TRUE(waitUntil([&] { return host.state() == QProcess::NotRunning; })) << output.toStdString();
        EXPECT_EQ(host.exitStatus(), QProcess::NormalExit);
        EXPECT_EQ(host.exitCode(), 0) << output.toStdString();
        EXPECT_TRUE(output.contains(QStringLiteral("主机退出"))) << output.toStdString();
    }
}
#endif

TEST(DesktopLockAfterSession, OptionDefaultsOffPersistsAndPassesLockOnEndToHost) {
    ashdesk::DesktopOptions options;
    EXPECT_FALSE(options.lockAfterSession);
    EXPECT_FALSE(ashdesk::hostArguments(options).contains("--lock-on-end"));
    EXPECT_FALSE(ashdesk::serviceHostArguments(options, QDir::tempPath()).value_or(QStringList{}).contains("--lock-on-end"));

    options.lockAfterSession = true;
    EXPECT_TRUE(ashdesk::hostArguments(options).contains("--lock-on-end"));
    EXPECT_TRUE(ashdesk::serviceHostArguments(options, QDir::tempPath()).value_or(QStringList{}).contains("--lock-on-end"));

    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    {
        QSettings settings(temp.filePath("desktop.ini"), QSettings::IniFormat);
        ashdesk::MainWindow window(settings, temp.path(), temp.filePath("data"));
        auto *toggle = control<QCheckBox>(window, "lockAfterSession");
        EXPECT_FALSE(toggle->isChecked());
        toggle->click();
        EXPECT_TRUE(toggle->isChecked());
        EXPECT_TRUE(settings.value("host/lockAfterSession", false).toBool());
        EXPECT_TRUE(ashdesk::DesktopOptions::load(settings).lockAfterSession);
    }
    {
        QSettings reopened(temp.filePath("desktop.ini"), QSettings::IniFormat);
        ashdesk::MainWindow window(reopened, temp.path(), temp.filePath("data"));
        EXPECT_TRUE(control<QCheckBox>(window, "lockAfterSession")->isChecked());
    }

    struct ChineseRestore {
        ~ChineseRestore() { ashdesk::useLanguage(1); }
    } restore;
    ashdesk::useLanguage(2);
    QSettings enSettings(temp.filePath("desktop_en.ini"), QSettings::IniFormat);
    ashdesk::MainWindow enWindow(enSettings, temp.path(), temp.filePath("data_en"));
    EXPECT_EQ(control<QCheckBox>(enWindow, "lockAfterSession")->text(), "Lock this computer after a session ends");
}

TEST(DesktopLockAfterSession, ToggleUpdatesAppliedArgsAndHostLiveWithoutRestart) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return cores.calls().size() == 1; }));
    EXPECT_FALSE(cores.calls().constFirst().contains("--lock-on-end"));
    EXPECT_FALSE(ashdesk::MainWindowTestAccess::appliedHostArgs(window).contains("--lock-on-end"));

    // 模拟推流中切换开关：实时下发 lock-on-end on、更新 appliedHostArgs_、不弹重启确认框也不重启主机
    ashdesk::MainWindowTestAccess::setHostStreamingPhase(window, "stream");
    auto *toggle = control<QCheckBox>(window, "lockAfterSession");
    toggle->click();
    EXPECT_EQ(QApplication::activeModalWidget(), nullptr);
    EXPECT_EQ(cores.calls().size(), 1);
    EXPECT_TRUE(ashdesk::MainWindowTestAccess::appliedHostArgs(window).contains("--lock-on-end"));
    ASSERT_TRUE(waitUntil([&] {
        return ashdesk::MainWindowTestAccess::hostLogText(window).contains("command lock-on-end on");
    }));

    // 之后在未改主机参数的控件上触发 syncHostSettings()：因为 appliedHostArgs_ 已原地同步，不得误触发重启
    auto *port = control<QSpinBox>(window, "port");
    ASSERT_TRUE(QMetaObject::invokeMethod(port, "editingFinished"));
    QTest::qWait(50);
    EXPECT_EQ(cores.calls().size(), 1);
    EXPECT_EQ(QApplication::activeModalWidget(), nullptr);

    // 推流中关掉开关：同样免重启即时发 lock-on-end off，并移除 appliedHostArgs_ 中的 --lock-on-end
    toggle->click();
    EXPECT_EQ(cores.calls().size(), 1);
    EXPECT_FALSE(ashdesk::MainWindowTestAccess::appliedHostArgs(window).contains("--lock-on-end"));
    ASSERT_TRUE(waitUntil([&] {
        return ashdesk::MainWindowTestAccess::hostLogText(window).contains("command lock-on-end off");
    }));

    // 核心上报 @ui lock_on_end on=1 / on=0 时阻塞信号刷新开关，不回发重复命令
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    const qsizetype logLenBefore = ashdesk::MainWindowTestAccess::hostLogText(window).size();
    host->consume("@ui lock_on_end on=1\n");
    EXPECT_TRUE(toggle->isChecked());
    host->consume("@ui lock_on_end on=0\n");
    EXPECT_FALSE(toggle->isChecked());
    QTest::qWait(50);
    EXPECT_EQ(ashdesk::MainWindowTestAccess::hostLogText(window).mid(logLenBefore).trimmed(), QString());

    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

#ifdef Q_OS_WIN
TEST(DesktopLockAfterSession, ServicePipeSendsLockOnEndAndShowsNonBlockingNotice) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    const QString service = QStringLiteral("AshDeskLockSvcTest%1").arg(QCoreApplication::applicationPid());
    settings.setValue("serviceName", service);
    QLocalServer server;
    ASSERT_TRUE(server.listen(service + ".ui"));
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    ASSERT_TRUE(waitUntil([&] { return server.hasPendingConnections(); }));
    QLocalSocket *pipe = server.nextPendingConnection();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    ASSERT_TRUE(waitUntil([&] { return host->attached(); }));
    const auto received = [&](const QByteArray &line) {
        return waitUntil([&] { return pipe->canReadLine(); }) && pipe->readLine() == line + '\n';
    };

    auto *toggle = control<QCheckBox>(window, "lockAfterSession");
    toggle->click();
    EXPECT_TRUE(received("lock-on-end on"));
    EXPECT_TRUE(ashdesk::MainWindowTestAccess::appliedHostArgs(window).contains("--lock-on-end"));
    EXPECT_EQ(control<QLabel>(window, "message")->text(),
              QStringLiteral("当前已生效；跨系统重启保留需在安全设置中重装系统服务"));
    EXPECT_TRUE(cores.calls().isEmpty());

    // 服务上报状态切换（QSignalBlocker 防回环，不得再往管道发 lock-on-end off）
    pipe->write("@ui lock_on_end on=0\n");
    ASSERT_TRUE(waitUntil([&] { return !toggle->isChecked(); }));
    QTest::qWait(50);
    EXPECT_FALSE(pipe->canReadLine());
}
#endif

TEST(DesktopWhitelist, ValidationMatchesEngineSampleTableAndNormalizesFullWidthDigits) {
    for (const char *valid : {"192.168.1.0/24", "10.0.0.1", "0.0.0.0/0", "0.0.0.0", "2001:db8::/32", "::1",
                              "::ffff:192.168.1.0/120", "482 113 905", "482 113 *", "* 905", "482 * 05", "*"}) {
        EXPECT_EQ(ashdesk::whitelistSourceError(QString::fromUtf8(valid)), QString()) << valid;
    }
    EXPECT_EQ(ashdesk::whitelistSourceError(QStringLiteral("４８２ １１３ *")), QString());
    EXPECT_EQ(ashdesk::normalizeWhitelistRule(QStringLiteral("  ４８２ １１３ *  ")), QStringLiteral("482 113 *"));

    const QString ipv4Err = QStringLiteral("IP 地址每段 0～255，网段 /0～/32");
    for (const char *bad4 : {"10.0.0.300", "192.168.1.0/33", "010.0.0.1", "192.168.1.0/01", "192.168.1"}) {
        EXPECT_EQ(ashdesk::whitelistSourceError(QString::fromUtf8(bad4)), ipv4Err) << bad4;
    }

    EXPECT_EQ(ashdesk::whitelistSourceError(QStringLiteral("2001:db8::/129")), QStringLiteral("IPv6 网段 /0～/128"));
    EXPECT_EQ(ashdesk::whitelistSourceError(QStringLiteral("2001:db8::/")), QStringLiteral("IPv6 网段 /0～/128"));

    const QString syntaxErr = QStringLiteral("写成 IP、网段（如 192.168.1.0/24）或设备代码（可以用 *）");
    for (const char *badSyntax :
         {"", ":::::", "[::1]", "fe80::1%eth0", "012 345 678", "12345678", "123456789*", "0*", "example.com"}) {
        EXPECT_EQ(ashdesk::whitelistSourceError(QString::fromUtf8(badSyntax)), syntaxErr) << badSyntax;
    }
}

TEST(DesktopWhitelist, SecuritySectionShowsEmptyWarningValidatesOnBlurSyncsHostAndKeepsRulesAcrossToggle) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "startHost")->click();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    ASSERT_TRUE(waitUntil([&] { return host->busy() && control<QLabel>(window, "localCode")->text() == QStringLiteral("123 456 789"); }));

    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav3")->click();
    auto *toggle = control<QCheckBox>(window, "whitelistToggle");
    auto *section = control<QWidget>(window, "whitelistSection");
    auto *emptyNote = control<QLabel>(window, "whitelistEmptyNote");
    auto *addBtn = control<QPushButton>(window, "addWhitelistRule");
    EXPECT_FALSE(toggle->isChecked());
    EXPECT_TRUE(section->isHidden());

    toggle->click();
    EXPECT_TRUE(toggle->isChecked());
    EXPECT_FALSE(section->isHidden());
    EXPECT_FALSE(emptyNote->isHidden());
    EXPECT_EQ(emptyNote->text(), QStringLiteral("列表是空的，现在谁都连不进来"));
    ASSERT_TRUE(waitUntil([&] { return ashdesk::MainWindowTestAccess::hostLogText(window).contains("command whitelist apply on"); }));

    addBtn->click();
    auto *source0 = control<QLineEdit>(window, "whitelistSource-0");
    auto *err0 = control<QLabel>(window, "whitelistError-0");
    EXPECT_TRUE(err0->isHidden());
    EXPECT_FALSE(source0->property("invalid").toBool());

    const qsizetype logLenBeforeInvalid = ashdesk::MainWindowTestAccess::hostLogText(window).size();
    source0->setText("10.0.0.300");
    QTest::keyClick(source0, Qt::Key_Return);
    EXPECT_FALSE(err0->isHidden());
    EXPECT_EQ(err0->text(), QStringLiteral("IP 地址每段 0～255，网段 /0～/32"));
    EXPECT_TRUE(source0->property("invalid").toBool());
    EXPECT_FALSE(emptyNote->isHidden());
    QTest::qWait(50);
    EXPECT_FALSE(ashdesk::MainWindowTestAccess::hostLogText(window).mid(logLenBeforeInvalid).contains("whitelist"));

    const qsizetype logLenBeforeValid = ashdesk::MainWindowTestAccess::hostLogText(window).size();
    source0->setText("482 113 *");
    QTest::keyClick(source0, Qt::Key_Return);
    EXPECT_TRUE(err0->isHidden());
    EXPECT_FALSE(source0->property("invalid").toBool());
    EXPECT_TRUE(emptyNote->isHidden());
    ASSERT_TRUE(waitUntil([&] {
        const QString tail = ashdesk::MainWindowTestAccess::hostLogText(window).mid(logLenBeforeValid);
        const qsizetype c = tail.indexOf("command whitelist clear");
        const qsizetype a = tail.indexOf("command whitelist add 482 113 *");
        const qsizetype p = tail.indexOf("command whitelist apply on");
        return c >= 0 && a > c && p > a;
    }));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).whitelistOn, true);
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).whitelist, (QStringList{"482 113 *"}));

    const qsizetype logLenBeforeOff = ashdesk::MainWindowTestAccess::hostLogText(window).size();
    toggle->click();
    EXPECT_FALSE(toggle->isChecked());
    EXPECT_TRUE(section->isHidden());
    ASSERT_TRUE(waitUntil([&] {
        const QString tail = ashdesk::MainWindowTestAccess::hostLogText(window).mid(logLenBeforeOff);
        return tail.contains("command whitelist apply off");
    }));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).whitelistOn, false);
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).whitelist, (QStringList{"482 113 *"}));

    toggle->click();
    EXPECT_TRUE(toggle->isChecked());
    EXPECT_FALSE(section->isHidden());
    EXPECT_TRUE(emptyNote->isHidden());
    EXPECT_EQ(control<QLineEdit>(window, "whitelistSource-0")->text(), QStringLiteral("482 113 *"));

    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopWhitelist, MaxLimitDisablesAddButtonAndDeleteUpdatesEmptyState) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav3")->click();
    control<QCheckBox>(window, "whitelistToggle")->click();
    auto *addBtn = control<QPushButton>(window, "addWhitelistRule");
    auto *emptyNote = control<QLabel>(window, "whitelistEmptyNote");

    for (int i = 0; i < ashdesk::kMaxWhitelistRules; ++i) {
        addBtn->click();
    }
    EXPECT_FALSE(addBtn->isEnabled());
    EXPECT_EQ(addBtn->toolTip(), QStringLiteral("最多添加 64 条来源规则"));

    control<QPushButton>(window, "whitelistDelete-0")->click();
    EXPECT_TRUE(addBtn->isEnabled());
    EXPECT_TRUE(addBtn->toolTip().isEmpty());
    EXPECT_FALSE(emptyNote->isHidden());
    window.close();
}

TEST(DesktopWhitelist, ClientForwardsMyNumberAndShowsNotAllowedFailureCard) {
    const ashdesk::DesktopOptions options;
    const ashdesk::Endpoint endpoint{"192.0.2.9", 44100};
    const ashdesk::NumberTarget target{"987654321", "12345678"};
    EXPECT_TRUE(ashdesk::clientArguments(endpoint, options, {}, "482 113 905").contains("--my-number"));
    EXPECT_TRUE(ashdesk::clientArguments(endpoint, options, {}, "482 113 905").contains("482113905"));
    EXPECT_TRUE(ashdesk::numberArguments(target, options, {}, "482113905").contains("--my-number"));
    EXPECT_TRUE(ashdesk::directArguments(endpoint, false, options, {}, "482113905").contains("--my-number"));
    EXPECT_FALSE(ashdesk::clientArguments(endpoint, options, {}, "012345678").contains("--my-number"));

    const FakeCores cores;
    cores.storeKey();
    QDir().mkpath(cores.directory.filePath("data"));
    {
        QFile numberFile(cores.directory.filePath("data/number.txt"));
        ASSERT_TRUE(numberFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        numberFile.write("482113905\n");
    }
    cores.write("reject.txt", "@ui error=34 text=not\\sallowed\n");

    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QLineEdit>(window, "address")->setText("192.0.2.9:44100");
    control<QPushButton>(window, "connect")->click();

    auto *sheet = control<QWidget>(window, "connectFailedDialog");
    ASSERT_TRUE(waitUntil([&] { return sheet->isVisible(); }));
    EXPECT_EQ(control<QLabel>(*sheet, "dialogTitle")->text(), QStringLiteral("对方不接受这台设备"));
    EXPECT_EQ(control<QLabel>(*sheet, "failBody")->text(),
              QStringLiteral("对方只允许指定的设备或网络连进来。可以把本机的设备代码发给对方，请对方加上。"));
    EXPECT_EQ(control<QWidget>(*sheet, "dialogIcon")->property("tone").toString(), "warn");
    EXPECT_FALSE(control<QPushButton>(*sheet, "retryConnect")->isVisible());
    EXPECT_FALSE(control<QPushButton>(*sheet, "openDiagnostics")->isVisible());
    ASSERT_FALSE(cores.connections().isEmpty());
    EXPECT_TRUE(cores.connections().constLast().contains("--my-number 482113905"))
        << cores.connections().constLast().toStdString();
    control<QPushButton>(*sheet, "closeFail")->click();
    window.close();
}

#ifdef Q_OS_WIN
TEST(DesktopWhitelist, ServicePipeQueriesOnSecurityNavigationAndRefreshesUi) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    const QString service = QStringLiteral("AshDeskWlSvcTest%1").arg(QCoreApplication::applicationPid());
    settings.setValue("serviceName", service);
    QLocalServer server;
    ASSERT_TRUE(server.listen(service + ".ui"));
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    ASSERT_TRUE(waitUntil([&] { return server.hasPendingConnections(); }));
    QLocalSocket *pipe = server.nextPendingConnection();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    ASSERT_TRUE(waitUntil([&] { return host->attached(); }));
    const auto received = [&](const QByteArray &line) {
        return waitUntil([&] { return pipe->canReadLine(); }) && pipe->readLine() == line + '\n';
    };

    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav3")->click();
    EXPECT_TRUE(received("whitelist query"));

    pipe->write("@ui whitelist-item rule=192.168.1.0/24\n@ui whitelist-item rule=482\\s113\\s*\n@ui whitelist on=1 n=2 ok=1\n");
    auto *toggle = control<QCheckBox>(window, "whitelistToggle");
    ASSERT_TRUE(waitUntil([&] { return toggle->isChecked() && window.findChild<QLineEdit *>("whitelistSource-1") != nullptr; }));
    EXPECT_EQ(control<QLineEdit>(window, "whitelistSource-0")->text(), QStringLiteral("192.168.1.0/24"));
    EXPECT_EQ(control<QLineEdit>(window, "whitelistSource-1")->text(), QStringLiteral("482 113 *"));
    EXPECT_TRUE(control<QLabel>(window, "whitelistEmptyNote")->isHidden());
    QTest::qWait(50);
    EXPECT_FALSE(pipe->canReadLine());
    window.close();
}
#endif

TEST(DesktopWhitelist, EnglishCoversWhitelistLabelsAndErrors) {
    const struct English {
        English() { ashdesk::useLanguage(2); }
        ~English() { ashdesk::useLanguage(1); }
    } english;
    QTemporaryDir directory;
    QSettings settings(directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, directory.path());
    window.show();
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav3")->click();
    control<QCheckBox>(window, "whitelistToggle")->click();
    control<QPushButton>(window, "addWhitelistRule")->click();
    auto *source0 = control<QLineEdit>(window, "whitelistSource-0");
    source0->setText("10.0.0.300");
    QTest::keyClick(source0, Qt::Key_Return);

    QStringList texts = screenTexts(window);
    texts << control<QLabel>(window, "whitelistError-0")->text()
          << control<QPushButton>(window, "whitelistDelete-0")->accessibleName()
          << ashdesk::whitelistSourceError(QStringLiteral("2001:db8::/129"))
          << ashdesk::whitelistSourceError(QStringLiteral(":::::"))
          << QCoreApplication::translate("ashdesk", "对方不接受这台设备")
          << QCoreApplication::translate("ashdesk", "对方只允许指定的设备或网络连进来。可以把本机的设备代码发给对方，请对方加上。");
    expectNoChinese(texts);
    window.close();
}

TEST(DesktopTrustedDevices, FormatTrustStateCoversFiveStatesAndPreview) {
    const qint64 now = 1765000000;
    const auto temp = ashdesk::formatTrustState(true, now + 86400, now);
    EXPECT_EQ(temp.text, QStringLiteral("只配这一次 · 连一次或 10 分钟内没连就失效"));
    EXPECT_TRUE(temp.level.isEmpty());

    const auto never = ashdesk::formatTrustState(false, 0, now);
    EXPECT_EQ(never.text, QStringLiteral("永不过期"));
    EXPECT_TRUE(never.level.isEmpty());

    const qint64 eightDays = now + 8 * 86400;
    const auto valid = ashdesk::formatTrustState(false, eightDays, now);
    const QString expectedDate = QDateTime::fromSecsSinceEpoch(eightDays).date().toString(Qt::ISODate);
    EXPECT_EQ(valid.text, QStringLiteral("信任到 ") + expectedDate);
    EXPECT_TRUE(valid.level.isEmpty());

    const auto sevenDays = ashdesk::formatTrustState(false, now + 7 * 86400, now);
    EXPECT_EQ(sevenDays.text, QStringLiteral("7 天后到期"));
    EXPECT_EQ(sevenDays.level, QStringLiteral("warn"));

    const auto fiveHours = ashdesk::formatTrustState(false, now + 5 * 3600, now);
    EXPECT_EQ(fiveHours.text, QStringLiteral("1 天后到期"));
    EXPECT_EQ(fiveHours.level, QStringLiteral("warn"));

    const auto expired = ashdesk::formatTrustState(false, now - 1, now);
    EXPECT_EQ(expired.text, QStringLiteral("信任已到期，再连要输密码"));
    EXPECT_EQ(expired.level, QStringLiteral("err"));

    const QDate today(2026, 12, 7);
    EXPECT_EQ(ashdesk::formatTrustPreview(30, today), QStringLiteral("从今天算起，到 2027-01-06"));
    EXPECT_EQ(ashdesk::formatTrustPreview(90, today), QStringLiteral("从今天算起，到 2027-03-07"));
    EXPECT_EQ(ashdesk::formatTrustPreview(365, today), QStringLiteral("从今天算起，到 2027-12-07"));
    EXPECT_EQ(ashdesk::formatTrustPreview(0, today), QStringLiteral("一直信任，直到你撤销配对"));
}

TEST(DesktopTrustedDevices, PairedRowDisplaysStatesAndTrustPeriodDialogRenewsExpiredAndSkipTotp) {
    const FakeCores cores;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const QByteArray initialDevices =
        QStringLiteral(
            "@ui device id=00112233445566778899aabbccddeeff name=OldLaptop perms=control,files paired=1762000000 temp=0 expires=%1 skip_totp=0\n"
            "@ui device id=112233445566778899aabbccddeeff00 name=SoonPhone perms=control paired=1762000000 temp=0 expires=%2 skip_totp=1\n"
            "@ui device id=2233445566778899aabbccddeeff0011 name=LabBox perms=all paired=1762000000 temp=0 expires=0 skip_totp=0\n"
            "@ui device id=ffeeddccbbaa99887766554433221100 name=TempGuest perms=control paired=1762500000 temp=1 expires=0 skip_totp=0\n")
            .arg(now - 60)
            .arg(now + 5 * 3600)
            .toUtf8();
    cores.write("devices.txt", initialDevices);

    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "devTabPaired")->click();
    auto *allDevices = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    ASSERT_TRUE(waitUntil([&] {
        return findChildWithPrefix<QLabel>(*allDevices, QStringLiteral("deviceTrust-dev_00112233")) != nullptr;
    }));

    auto *expiredLbl = findChildWithPrefix<QLabel>(*allDevices, QStringLiteral("deviceTrust-dev_00112233"));
    auto *soonLbl = findChildWithPrefix<QLabel>(*allDevices, QStringLiteral("deviceTrust-dev_11223344"));
    auto *neverLbl = findChildWithPrefix<QLabel>(*allDevices, QStringLiteral("deviceTrust-dev_22334455"));
    auto *tempLbl = findChildWithPrefix<QLabel>(*allDevices, QStringLiteral("deviceTrust-dev_ffeeddcc"));
    EXPECT_EQ(expiredLbl->text(), QStringLiteral("信任已到期，再连要输密码"));
    EXPECT_EQ(expiredLbl->property("level").toString(), QStringLiteral("err"));
    EXPECT_EQ(soonLbl->text(), QStringLiteral("1 天后到期"));
    EXPECT_EQ(soonLbl->property("level").toString(), QStringLiteral("warn"));
    EXPECT_EQ(neverLbl->text(), QStringLiteral("永不过期"));
    EXPECT_TRUE(neverLbl->property("level").toString().isEmpty());
    EXPECT_EQ(tempLbl->text(), QStringLiteral("只配这一次 · 连一次或 10 分钟内没连就失效"));
    auto *permMore = findChildWithPrefix<QPushButton>(*allDevices, QStringLiteral("deviceMore-dev_00112233"));
    auto *tempMore = findChildWithPrefix<QPushButton>(*allDevices, QStringLiteral("deviceMore-dev_ffeeddcc"));
    EXPECT_NE(openAndFindRowMenuButton(window, permMore, "rowMenuUnpairBtn"), nullptr);
    if (auto *menu = window.findChild<ashdesk::DeviceRowMenu *>("deviceRowMenu")) menu->hide();
    EXPECT_EQ(openAndFindRowMenuButton(window, tempMore, "rowMenuTrustBtn"), nullptr);
    if (auto *menu = window.findChild<ashdesk::DeviceRowMenu *>("deviceRowMenu")) menu->hide();

    ASSERT_TRUE(triggerRowMenuItem(window, permMore, "rowMenuTrustBtn"));
    auto *dlg = control<QWidget>(window, "trustPeriodDialog");
    ASSERT_FALSE(dlg->isHidden());
    EXPECT_EQ(control<QLabel>(*dlg, "trustPeriodCurrent")->text(), QStringLiteral("现在：信任已到期，再连要输密码"));
    auto *combo = control<QComboBox>(*dlg, "trustPeriodCombo");
    auto *preview = control<QLabel>(*dlg, "trustPeriodPreview");
    combo->setCurrentIndex(0);
    EXPECT_EQ(preview->text(), ashdesk::formatTrustPreview(30));
    combo->setCurrentIndex(2);
    EXPECT_EQ(preview->text(), ashdesk::formatTrustPreview(365));
    combo->setCurrentIndex(3);
    EXPECT_EQ(preview->text(), QStringLiteral("一直信任，直到你撤销配对"));
    auto *skipSwitch = control<QCheckBox>(*dlg, "skipTotpSwitch");
    EXPECT_FALSE(skipSwitch->isChecked());
    skipSwitch->click();
    EXPECT_TRUE(skipSwitch->isChecked());

    cores.write("devices.txt",
                "@ui device id=00112233445566778899aabbccddeeff name=OldLaptop perms=control,files paired=1762000000 temp=0 expires=0 skip_totp=1\n");
    control<QPushButton>(*dlg, "saveTrustPeriod")->click();
    EXPECT_TRUE(dlg->isHidden());
    ASSERT_TRUE(waitUntil([&] {
        return allDevices->isEnabled() &&
               cores.calls().contains("--device-trust 00112233445566778899aabbccddeeff never 1");
    }));
    EXPECT_EQ(findChildWithPrefix<QLabel>(*allDevices, QStringLiteral("deviceTrust-dev_00112233"))->text(),
              QStringLiteral("永不过期"));
    EXPECT_EQ(control<QLabel>(window, "message")->text(), QStringLiteral("已更新 OldLaptop 的信任设置"));

    // 运行中主机走控制管道下发 device-trust
    control<QPushButton>(window, "startHost")->click();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    ASSERT_TRUE(waitUntil([&] { return host->busy() && control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    ASSERT_TRUE(triggerRowMenuItem(window,
                                   findChildWithPrefix<QPushButton>(*allDevices, QStringLiteral("deviceMore-dev_00112233")),
                                   "rowMenuTrustBtn"));
    EXPECT_TRUE(skipSwitch->isChecked());
    combo->setCurrentIndex(0);
    skipSwitch->click();
    control<QPushButton>(*dlg, "saveTrustPeriod")->click();
    ASSERT_TRUE(waitUntil([&] {
        return allDevices->isEnabled() &&
               ashdesk::MainWindowTestAccess::hostLogText(window).contains("command device-trust 00112233445566778899aabbccddeeff 30 0");
    }));
    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopTrustedDevices, SixtyFourPermanentDevicesShowTrustedFullDialogAndNavigateToPaired) {
    const FakeCores cores;
    QByteArray sixtyFour;
    for (int i = 0; i < ashdesk::kMaxTrustedDevices; ++i) {
        const QString id = QStringLiteral("%1").arg(i + 1, 32, 16, QLatin1Char('0'));
        sixtyFour += QStringLiteral("@ui device id=%1 name=Dev%2 perms=control paired=1762000000 temp=0 expires=0 skip_totp=0\n")
                         .arg(id)
                         .arg(i)
                         .toUtf8();
    }
    cores.write("devices.txt", sixtyFour);

    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    // 路径 1：尚未拉过设备表时点「配对」，由核心回报 @ui pair full=1 max=64 触发弹窗内满额提示卡
    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "openPairing")->click();
    auto *pairDlg = control<QWidget>(window, "pairingDialog");
    ASSERT_TRUE(waitUntil([&] { return !pairDlg->isHidden() && !control<QWidget>(*pairDlg, "pairFullAlert")->isHidden(); }));
    EXPECT_EQ(control<QLabel>(*pairDlg, "pairFullTitle")->text(), QStringLiteral("已信任的设备满了"));
    control<QPushButton>(*pairDlg, "goToPairedFromFull")->click();
    EXPECT_TRUE(pairDlg->isHidden());
    ASSERT_TRUE(waitUntil([&] {
        return control<QPushButton>(window, "nav1")->isChecked() && control<QPushButton>(window, "devTabPaired")->isChecked() &&
               findChildWithPrefix<QLabel>(window, QStringLiteral("deviceTrust-dev_00000000")) != nullptr &&
               cores.calls().size() >= 3;
    }));

    // 路径 2：已知 64 台长期设备后再点「配对」，不拉起主机直接在弹窗内展示满额提示卡
    const qsizetype callsBefore = cores.calls().size();
    control<QPushButton>(window, "openPairing")->click();
    EXPECT_FALSE(pairDlg->isHidden());
    EXPECT_FALSE(control<QWidget>(*pairDlg, "pairFullAlert")->isHidden());
    EXPECT_EQ(cores.calls().size(), callsBefore);
    control<QPushButton>(*pairDlg, "cancelTrustedFull")->click();
    EXPECT_TRUE(pairDlg->isHidden());
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    if (host->busy()) {
        host->stop();
        ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    }
    window.close();
}

TEST(DesktopTrustedDevices, EnglishCoversTrustedDeviceStatesAndDialogs) {
    const struct English {
        English() { ashdesk::useLanguage(2); }
        ~English() { ashdesk::useLanguage(1); }
    } english;
    const qint64 now = 1765000000;
    QStringList unitTexts{
        ashdesk::formatTrustState(true, now, now).text,
        ashdesk::formatTrustState(false, 0, now).text,
        ashdesk::formatTrustState(false, now + 8 * 86400, now).text,
        ashdesk::formatTrustState(false, now + 7 * 86400, now).text,
        ashdesk::formatTrustState(false, now + 5 * 3600, now).text,
        ashdesk::formatTrustState(false, now - 1, now).text,
        ashdesk::formatTrustPreview(30, QDate(2026, 12, 7)),
        ashdesk::formatTrustPreview(0, QDate(2026, 12, 7)),
    };
    expectNoChinese(unitTexts);

    const FakeCores cores;
    QByteArray sixtyFour;
    for (int i = 0; i < ashdesk::kMaxTrustedDevices; ++i) {
        const QString id = QStringLiteral("%1").arg(i + 1, 32, 16, QLatin1Char('0'));
        sixtyFour += QStringLiteral("@ui device id=%1 name=Dev%2 perms=control paired=1762000000 temp=0 expires=0 skip_totp=0\n")
                         .arg(id)
                         .arg(i)
                         .toUtf8();
    }
    cores.write("devices.txt", sixtyFour);
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "devTabPaired")->click();
    ASSERT_TRUE(waitUntil([&] { return findChildWithPrefix<QLabel>(window, QStringLiteral("deviceTrust-dev_00000000")) != nullptr; }));
    expectNoChinese(screenTexts(window));

    auto *moreFirst = findChildWithPrefix<QPushButton>(window, QStringLiteral("deviceMore-dev_00000000"));
    ASSERT_TRUE(triggerRowMenuItem(window, moreFirst, "rowMenuTrustBtn"));
    expectNoChinese(screenTexts(window));
    control<QPushButton>(window, "cancelTrustPeriod")->click();

    control<QPushButton>(window, "openPairing")->click();
    expectNoChinese(screenTexts(window));
    control<QPushButton>(window, "cancelTrustedFull")->click();
    window.close();
}

TEST(DesktopPermPreset, ParsesFormatsAndSummarizesAllPermissionCounts) {
    EXPECT_EQ(ashdesk::kPermViewOnly, 0x00u);
    EXPECT_EQ(ashdesk::kPermDefaultNewDevice, 0x0Du);
    EXPECT_EQ(ashdesk::kPermAll, 0xFFu);

    EXPECT_EQ(ashdesk::parsePermMask("all"), ashdesk::kPermAll);
    EXPECT_EQ(ashdesk::parsePermMask("view"), ashdesk::kPermViewOnly);
    EXPECT_EQ(ashdesk::parsePermMask(""), ashdesk::kPermViewOnly);
    EXPECT_EQ(ashdesk::parsePermMask("control"), 0x01u);
    EXPECT_EQ(ashdesk::parsePermMask("control,files"), 0x03u);
    EXPECT_EQ(ashdesk::parsePermMask("control,clipboard,audio"), ashdesk::kPermDefaultNewDevice);
    EXPECT_EQ(ashdesk::parsePermMask(" control , unknown , restart "), 0x81u);
    EXPECT_EQ(ashdesk::parsePermMask("control,files,clipboard,audio,mic,curtain,forward,restart"), ashdesk::kPermAll);

    EXPECT_EQ(ashdesk::formatPermSpec(ashdesk::kPermAll), "all");
    EXPECT_EQ(ashdesk::formatPermSpec(ashdesk::kPermViewOnly), "view");
    EXPECT_EQ(ashdesk::formatPermSpec(ashdesk::kPermDefaultNewDevice), "control,clipboard,audio");
    EXPECT_EQ(ashdesk::formatPermSpec(0x81u), "control,restart");

    EXPECT_EQ(ashdesk::permPresetOf(ashdesk::kPermAll), ashdesk::PermPreset::Full);
    EXPECT_EQ(ashdesk::permPresetOf(ashdesk::kPermViewOnly), ashdesk::PermPreset::ViewOnly);
    EXPECT_EQ(ashdesk::permPresetOf(0x01u), ashdesk::PermPreset::Custom);
    EXPECT_EQ(ashdesk::permPresetOf(ashdesk::kPermDefaultNewDevice), ashdesk::PermPreset::Custom);
    EXPECT_EQ(ashdesk::permPresetOf(0xFEu), ashdesk::PermPreset::Custom);

    EXPECT_EQ(ashdesk::formatPermissionButtonSummary(ashdesk::kPermAll), QStringLiteral("完全访问"));
    EXPECT_EQ(ashdesk::formatPermissionTooltip(ashdesk::kPermAll),
              QStringLiteral("控制、传文件、剪贴板、声音、麦克风、隐私幕布、端口转发、重启"));

    EXPECT_EQ(ashdesk::formatPermissionButtonSummary(ashdesk::kPermViewOnly), QStringLiteral("仅看画面"));
    EXPECT_EQ(ashdesk::formatPermissionTooltip(ashdesk::kPermViewOnly), QStringLiteral("仅看画面"));

    EXPECT_EQ(ashdesk::formatPermissionButtonSummary(0x01u), QStringLiteral("控制"));
    EXPECT_EQ(ashdesk::formatPermissionTooltip(0x01u), QStringLiteral("控制"));

    EXPECT_EQ(ashdesk::formatPermissionButtonSummary(0x03u), QStringLiteral("控制 · 传文件"));
    EXPECT_EQ(ashdesk::formatPermissionTooltip(0x03u), QStringLiteral("控制、传文件"));

    EXPECT_EQ(ashdesk::formatPermissionButtonSummary(0x07u), QStringLiteral("控制 · 传文件 · 剪贴板"));
    EXPECT_EQ(ashdesk::formatPermissionTooltip(0x07u), QStringLiteral("控制、传文件、剪贴板"));

    EXPECT_EQ(ashdesk::formatPermissionButtonSummary(0x0Fu), QStringLiteral("控制 · 传文件 · 剪贴板 +1"));
    EXPECT_EQ(ashdesk::formatPermissionTooltip(0x0Fu), QStringLiteral("控制、传文件、剪贴板、声音"));

    const uint8_t five = ashdesk::parsePermMask("control,files,clipboard,audio,restart");
    EXPECT_EQ(ashdesk::formatPermissionButtonSummary(five), QStringLiteral("控制 · 传文件 · 剪贴板 +2"));
    EXPECT_EQ(ashdesk::formatPermissionTooltip(five), QStringLiteral("控制、传文件、剪贴板、声音、重启"));

    EXPECT_EQ(ashdesk::formatPermissionButtonSummary(0x7Fu), QStringLiteral("控制 · 传文件 · 剪贴板 +4"));
    EXPECT_EQ(ashdesk::formatPermissionTooltip(0x7Fu),
              QStringLiteral("控制、传文件、剪贴板、声音、麦克风、隐私幕布、端口转发"));
}

TEST(DesktopPermPreset, PickerSyncsPresetsAndResetsCustomMemoryOnSetPermissions) {
    ashdesk::PermissionPresetPicker picker(2);
    auto *presetFull = control<QPushButton>(picker, "presetFull");
    auto *presetView = control<QPushButton>(picker, "presetView");
    auto *presetCustom = control<QPushButton>(picker, "presetCustom");
    ASSERT_TRUE(presetFull && presetView && presetCustom);
    EXPECT_TRUE(presetFull->isCheckable() && presetView->isCheckable() && presetCustom->isCheckable());

    auto *grid = picker.findChild<QGridLayout *>();
    ASSERT_NE(grid, nullptr);
    EXPECT_EQ(grid->count(), 8);
    EXPECT_EQ(grid->columnCount(), 2);

    std::vector<uint8_t> emitted;
    QObject::connect(&picker, &ashdesk::PermissionPresetPicker::permissionsChanged, &picker,
                     [&](uint8_t mask) { emitted.push_back(mask); });

    const uint8_t initialCustom = ashdesk::parsePermMask("control,files,clipboard");
    picker.setPermissions(initialCustom);
    EXPECT_TRUE(emitted.empty());
    EXPECT_EQ(picker.permissions(), initialCustom);
    EXPECT_EQ(picker.lastCustomMask(), initialCustom);
    EXPECT_TRUE(presetCustom->isChecked());
    EXPECT_FALSE(presetFull->isChecked());
    EXPECT_FALSE(presetView->isChecked());
    EXPECT_TRUE(control<QCheckBox>(picker, "permCheck-control")->isChecked());
    EXPECT_TRUE(control<QCheckBox>(picker, "permCheck-files")->isChecked());
    EXPECT_TRUE(control<QCheckBox>(picker, "permCheck-clipboard")->isChecked());
    EXPECT_FALSE(control<QCheckBox>(picker, "permCheck-audio")->isChecked());

    // 点「完全访问」全勾，再点「自定义」无损恢复上次自定义组合
    presetFull->click();
    EXPECT_EQ(picker.permissions(), ashdesk::kPermAll);
    EXPECT_TRUE(presetFull->isChecked());
    for (const auto &item : ashdesk::permissionItems()) {
        EXPECT_TRUE(control<QCheckBox>(picker, qPrintable(QStringLiteral("permCheck-") + item.key))->isChecked());
    }
    presetCustom->click();
    EXPECT_EQ(picker.permissions(), initialCustom);
    EXPECT_TRUE(presetCustom->isChecked());
    EXPECT_FALSE(control<QCheckBox>(picker, "permCheck-audio")->isChecked());

    // 点「仅看画面」全取消，再点「自定义」无损恢复
    presetView->click();
    EXPECT_EQ(picker.permissions(), ashdesk::kPermViewOnly);
    EXPECT_TRUE(presetView->isChecked());
    for (const auto &item : ashdesk::permissionItems()) {
        EXPECT_FALSE(control<QCheckBox>(picker, qPrintable(QStringLiteral("permCheck-") + item.key))->isChecked());
    }
    presetCustom->click();
    EXPECT_EQ(picker.permissions(), initialCustom);

    // 手动勾满 8 项自动切「完全访问」，再手动全取消自动切「仅看画面」
    for (const char *key : {"audio", "mic", "curtain", "forward", "restart"}) {
        control<QCheckBox>(picker, qPrintable(QStringLiteral("permCheck-") + key))->click();
    }
    EXPECT_EQ(picker.permissions(), ashdesk::kPermAll);
    EXPECT_TRUE(presetFull->isChecked());

    for (const auto &item : ashdesk::permissionItems()) {
        control<QCheckBox>(picker, qPrintable(QStringLiteral("permCheck-") + item.key))->click();
    }
    EXPECT_EQ(picker.permissions(), ashdesk::kPermViewOnly);
    EXPECT_TRUE(presetView->isChecked());
    EXPECT_FALSE(emitted.empty());

    // 每次 setPermissions 重置 lastCustomMask_（不保留上一次交互残留），全开/全关回填 fallbackCustomMask
    picker.setPermissions(ashdesk::kPermAll);
    EXPECT_EQ(picker.lastCustomMask(), ashdesk::kPermDefaultNewDevice);
    EXPECT_TRUE(presetFull->isChecked());
    presetCustom->click();
    EXPECT_EQ(picker.permissions(), ashdesk::kPermDefaultNewDevice);
    EXPECT_TRUE(control<QCheckBox>(picker, "permCheck-control")->isChecked());
    EXPECT_FALSE(control<QCheckBox>(picker, "permCheck-files")->isChecked());
    EXPECT_TRUE(control<QCheckBox>(picker, "permCheck-clipboard")->isChecked());
    EXPECT_TRUE(control<QCheckBox>(picker, "permCheck-audio")->isChecked());

    // 4 列网格与自定义 fallbackCustomMask（非法全 0 / 全 FF 回退到 kPermDefaultNewDevice）
    ashdesk::PermissionPresetPicker picker4(4, 0x03u);
    auto *grid4 = picker4.findChild<QGridLayout *>();
    ASSERT_NE(grid4, nullptr);
    EXPECT_EQ(grid4->columnCount(), 4);
    picker4.setPermissions(ashdesk::kPermViewOnly);
    control<QPushButton>(picker4, "presetCustom")->click();
    EXPECT_EQ(picker4.permissions(), 0x03u);

    ashdesk::PermissionPresetPicker pickerBadFallback(2, ashdesk::kPermAll);
    pickerBadFallback.setPermissions(ashdesk::kPermViewOnly);
    control<QPushButton>(pickerBadFallback, "presetCustom")->click();
    EXPECT_EQ(pickerBadFallback.permissions(), ashdesk::kPermDefaultNewDevice);
}

TEST(DesktopHostPermissions, DefaultDevicePermsAndAllowCurtainSyncWithHostAndArguments) {
    ashdesk::DesktopOptions defaults;
    EXPECT_EQ(defaults.defaultDevicePerms, ashdesk::kPermDefaultNewDevice);
    EXPECT_FALSE(defaults.allowCurtain);
    const QStringList defaultHostArgs = ashdesk::hostArguments(defaults);
    EXPECT_FALSE(defaultHostArgs.contains("--pair-perm"));
    EXPECT_TRUE(defaultHostArgs.contains("--no-curtain"));
    const QTemporaryDir svcDir;
    ashdesk::DesktopOptions svcOpts;
    svcOpts.numberHost = true;
    const auto svcArgs = ashdesk::serviceHostArguments(svcOpts, svcDir.path());
    ASSERT_TRUE(svcArgs.has_value());
    EXPECT_TRUE(svcArgs->contains("--no-curtain"));
    EXPECT_FALSE(svcArgs->contains("--pair-perm"));

    // 非法或缺失 security/defaultDevicePerms 回退 kPermDefaultNewDevice (0x0D)，合法 "view" 保留 0x00
    const FakeCores cores;
    const QString iniPath = cores.directory.filePath("desktop.ini");
    {
        QSettings s(iniPath, QSettings::IniFormat);
        s.setValue("security/defaultDevicePerms", "bogus");
        s.sync();
        EXPECT_EQ(ashdesk::DesktopOptions::load(s).defaultDevicePerms, ashdesk::kPermDefaultNewDevice);
        s.setValue("security/defaultDevicePerms", "control,bogus");
        s.sync();
        EXPECT_EQ(ashdesk::DesktopOptions::load(s).defaultDevicePerms, ashdesk::kPermDefaultNewDevice);
        s.setValue("security/defaultDevicePerms", "view");
        s.sync();
        EXPECT_EQ(ashdesk::DesktopOptions::load(s).defaultDevicePerms, ashdesk::kPermViewOnly);
        s.setValue("security/defaultDevicePerms", "all");
        s.sync();
        EXPECT_EQ(ashdesk::DesktopOptions::load(s).defaultDevicePerms, ashdesk::kPermAll);
        s.setValue("security/defaultDevicePerms", "control,files");
        s.sync();
        EXPECT_EQ(ashdesk::DesktopOptions::load(s).defaultDevicePerms, 0x03u);
        s.remove("security/defaultDevicePerms");
        s.sync();
        EXPECT_EQ(ashdesk::DesktopOptions::load(s).defaultDevicePerms, ashdesk::kPermDefaultNewDevice);
    }

    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    const auto restarted = [&](int calls) { return waitUntil([&] { return cores.calls().size() >= calls; }); };
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(restarted(1));
    EXPECT_TRUE(cores.calls().last().contains("--no-curtain"));
    EXPECT_FALSE(cores.calls().last().contains("--pair-perm"));

    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav4")->click();
    auto *picker = control<ashdesk::PermissionPresetPicker>(window, "defaultPermsPicker");
    auto *grid = picker->findChild<QGridLayout *>();
    ASSERT_NE(grid, nullptr);
    EXPECT_EQ(grid->columnCount(), 4);
    EXPECT_EQ(picker->permissions(), ashdesk::kPermDefaultNewDevice);
    EXPECT_TRUE(picker->findChild<QPushButton *>("presetCustom")->isChecked());
    EXPECT_TRUE(picker->findChild<QCheckBox *>("permCheck-control")->isChecked());
    EXPECT_TRUE(picker->findChild<QCheckBox *>("permCheck-clipboard")->isChecked());
    EXPECT_TRUE(picker->findChild<QCheckBox *>("permCheck-audio")->isChecked());
    EXPECT_FALSE(picker->findChild<QCheckBox *>("permCheck-files")->isChecked());
    auto *allowCurtain = control<QCheckBox>(window, "allowCurtain");
    EXPECT_FALSE(allowCurtain->isChecked());
    EXPECT_EQ(control<QCheckBox>(window, "viewOnly")->text(), QStringLiteral("默认仅查看"));

    picker->findChild<QPushButton *>("presetView")->click();
    ASSERT_TRUE(restarted(2));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).defaultDevicePerms, ashdesk::kPermViewOnly);
    EXPECT_TRUE(cores.calls().last().contains("--pair-perm view"));

    picker->findChild<QPushButton *>("presetCustom")->click();
    ASSERT_TRUE(restarted(3));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).defaultDevicePerms, ashdesk::kPermDefaultNewDevice);
    EXPECT_FALSE(cores.calls().last().contains("--pair-perm"));

    allowCurtain->click();
    ASSERT_TRUE(restarted(4));
    EXPECT_TRUE(ashdesk::DesktopOptions::load(settings).allowCurtain);
    EXPECT_FALSE(cores.calls().last().contains("--no-curtain"));
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopHostPermissions, SessionPermissionsDialogAllowsLiveGrantRevokeAndEnforcesNoCurtain) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    const CoreOutput hostOutput(host);
    auto *hostDetail = control<QLabel>(window, "hostDetail");
    auto *sessionBtn = control<QPushButton>(window, "sessionPermsBtn");
    auto *trustBtn = control<QPushButton>(window, "trustDevice");
    auto *dlg = control<QWidget>(window, "sessionPermDialog");

    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    EXPECT_TRUE(sessionBtn->isHidden());

    host->consume(QStringLiteral(
        "@ui phase=stream peer=192.0.2.7:50000 name=Studio\\sMac perms=control,clipboard,audio trust=1 "
        "dev=00112233445566778899aabbccddeeff\n")
                      .toUtf8());
    EXPECT_TRUE(trustBtn->isVisible());
    EXPECT_TRUE(sessionBtn->isVisible());
    EXPECT_EQ(hostDetail->text(), QStringLiteral("控制、剪贴板、声音"));

    sessionBtn->click();
    ASSERT_TRUE(dlg->isVisible());
    EXPECT_EQ(dlg->accessibleName(), QStringLiteral("Studio Mac 这次会话的权限"));
    EXPECT_TRUE(dlg->findChild<QCheckBox *>("sessionPerm-control")->isChecked());
    EXPECT_TRUE(dlg->findChild<QCheckBox *>("sessionPerm-clipboard")->isChecked());
    EXPECT_TRUE(dlg->findChild<QCheckBox *>("sessionPerm-audio")->isChecked());
    EXPECT_FALSE(dlg->findChild<QCheckBox *>("sessionPerm-files")->isChecked());
    auto *curtainToggle = dlg->findChild<QCheckBox *>("sessionPerm-curtain");
    ASSERT_NE(curtainToggle, nullptr);
    EXPECT_FALSE(curtainToggle->isEnabled());
    EXPECT_EQ(curtainToggle->toolTip(), QStringLiteral("已在设置中关闭「允许对方开隐私幕布」"));

    // 临时放开原本不在默认权限里的 files，并等待 @ui session-perm 即时更新
    dlg->findChild<QCheckBox *>("sessionPerm-files")->click();
    ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command perm +files"); }));
    host->consume("@ui session-perm perms=control,files,clipboard,audio\n");
    EXPECT_TRUE(dlg->findChild<QCheckBox *>("sessionPerm-files")->isChecked());
    EXPECT_EQ(hostDetail->text(), QStringLiteral("控制、传文件、剪贴板、声音"));

    // 收回 clipboard，同样经 @ui session-perm 同步界面与摘要
    dlg->findChild<QCheckBox *>("sessionPerm-clipboard")->click();
    ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command perm -clipboard"); }));
    host->consume("@ui session-perm perms=control,files,audio\n");
    EXPECT_FALSE(dlg->findChild<QCheckBox *>("sessionPerm-clipboard")->isChecked());
    EXPECT_EQ(hostDetail->text(), QStringLiteral("控制、传文件、声音"));

    dlg->findChild<QPushButton *>("closeSessionPerm")->click();
    EXPECT_TRUE(dlg->isHidden());

    // 开启「允许对方开隐私幕布」后重启主机，会中隐私幕布开关恢复可用
    host->consume("@ui phase=listening\n");
    EXPECT_TRUE(sessionBtn->isHidden());
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav4")->click();
    control<QCheckBox>(window, "allowCurtain")->click();
    ASSERT_TRUE(waitUntil([&] { return cores.calls().size() >= 2 && control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    control<QPushButton>(window, "nav0")->click();
    host->consume("@ui phase=stream peer=192.0.2.7:50000 name=Studio\\sMac perms=control,clipboard,audio\n");
    sessionBtn->click();
    ASSERT_TRUE(dlg->isVisible());
    EXPECT_TRUE(curtainToggle->isEnabled());
    EXPECT_TRUE(curtainToggle->toolTip().isEmpty());
    dlg->findChild<QPushButton *>("closeSessionPerm")->click();
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopShortcuts, PlatformIsolationAndIniSanitization) {
    const QTemporaryDir dir;
    const QString ini = dir.filePath("desktop.ini");
    {
        QSettings s(ini, QSettings::IniFormat);
        s.beginGroup("shortcutsWin");
        s.setValue("full", "CA+G");
        s.setValue("stats", "-");
        s.setValue("kill", "-");          // 非法：不可清空
        s.setValue("real", "-");          // 非法：不可清空
        s.setValue("bar", "F");           // 非法：缺修饰键
        s.setValue("focus", "CA+DEL");    // 非法：Windows 系统保留键
        s.setValue("nextTab", "CS+ESC");  // 非法：Windows 系统保留 Esc 组合
        s.setValue("prevTab", "CA+ESC");  // 非法：非保留 Esc 也不可绑定
        s.setValue("saver", "CA+G");      // 重键：与 full=CA+G 冲突
        s.setValue("unknown", "CA+Z");    // 未知动作
        s.endGroup();

        s.beginGroup("shortcutsMac");
        s.setValue("full", "CA+G");
        s.setValue("toggle", "RALT");
        s.setValue("nextMon", "M+Q");     // 非法：macOS 系统保留键
        s.setValue("kill", "CA+F11");     // macOS 无被控端热键
        s.endGroup();
        s.sync();
    }
    const QSettings loadedSettings(ini, QSettings::IniFormat);
    ashdesk::DesktopOptions opts = ashdesk::DesktopOptions::load(loadedSettings);
    EXPECT_EQ(opts.shortcutsWin.value("full"), QStringLiteral("CA+G"));
    EXPECT_EQ(opts.shortcutsWin.value("stats"), QStringLiteral("-"));
    EXPECT_FALSE(opts.shortcutsWin.contains("kill"));
    EXPECT_FALSE(opts.shortcutsWin.contains("real"));
    EXPECT_FALSE(opts.shortcutsWin.contains("bar"));
    EXPECT_FALSE(opts.shortcutsWin.contains("focus"));
    EXPECT_FALSE(opts.shortcutsWin.contains("nextTab"));
    EXPECT_FALSE(opts.shortcutsWin.contains("prevTab"));
    EXPECT_FALSE(opts.shortcutsWin.contains("saver"));
    EXPECT_FALSE(opts.shortcutsWin.contains("unknown"));
    EXPECT_EQ(opts.shortcutsMac.value("full"), QStringLiteral("CA+G"));
    EXPECT_EQ(opts.shortcutsMac.value("toggle"), QStringLiteral("RALT"));
    EXPECT_FALSE(opts.shortcutsMac.contains("nextMon"));
    EXPECT_FALSE(opts.shortcutsMac.contains("kill"));

    // 互换两项快捷键不丢失
    QMap<QString, QString> swapped = ashdesk::sanitizeShortcuts(
        {{QStringLiteral("full"), QStringLiteral("CA+S")}, {QStringLiteral("stats"), QStringLiteral("CA+F")}},
        ashdesk::ShortcutPlatform::Windows);
    EXPECT_EQ(swapped.value("full"), QStringLiteral("CA+S"));
    EXPECT_EQ(swapped.value("stats"), QStringLiteral("CA+F"));

    // 改 Windows 组并存盘时完整保留 macOS 组；默认零 --hotkeys，自定义精确拼出 --hotkeys
    opts.shortcutsWin.insert(QStringLiteral("curtain"), QStringLiteral("-"));
    opts.shortcutsWin.insert(QStringLiteral("kill"), QStringLiteral("CA+F11"));
    {
        QSettings saveSettings(ini, QSettings::IniFormat);
        opts.save(saveSettings);
    }
    const QSettings reloadedSettings(ini, QSettings::IniFormat);
    const ashdesk::DesktopOptions reloaded = ashdesk::DesktopOptions::load(reloadedSettings);
    EXPECT_EQ(reloaded.shortcutsMac.value("toggle"), QStringLiteral("RALT"));
    EXPECT_EQ(reloaded.shortcutsWin.value("curtain"), QStringLiteral("-"));
    EXPECT_EQ(reloaded.shortcutsWin.value("kill"), QStringLiteral("CA+F11"));

    ashdesk::DesktopOptions defaults;
    EXPECT_FALSE(ashdesk::clientArguments({"127.0.0.1", 44100}, defaults).contains("--hotkeys"));
    EXPECT_FALSE(ashdesk::numberArguments({"482113904", {}}, defaults).contains("--hotkeys"));
    EXPECT_FALSE(ashdesk::directArguments({"127.0.0.1", 44100}, false, defaults).contains("--hotkeys"));
    EXPECT_FALSE(ashdesk::hostArguments(defaults).contains("--hotkeys"));
    EXPECT_FALSE(ashdesk::serviceHostArguments(defaults, dir.path()).value_or(QStringList{}).contains("--hotkeys"));

    const QStringList cliArgs = ashdesk::clientArguments({"127.0.0.1", 44100}, reloaded);
    const qsizetype cliIdx = cliArgs.indexOf("--hotkeys");
    ASSERT_GE(cliIdx, 0);
    EXPECT_EQ(cliArgs.value(cliIdx + 1), QStringLiteral("full=CA+G,stats=-"));

    const QStringList hostArgs = ashdesk::hostArguments(reloaded);
    const qsizetype hostIdx = hostArgs.indexOf("--hotkeys");
    ASSERT_GE(hostIdx, 0);
    EXPECT_EQ(hostArgs.value(hostIdx + 1), QStringLiteral("kill=CA+F11,curtain=-"));
    const QStringList svcArgs = ashdesk::serviceHostArguments(reloaded, dir.path()).value_or(QStringList{});
    EXPECT_TRUE(svcArgs.contains("--hotkeys"));
    EXPECT_TRUE(svcArgs.contains(QStringLiteral("kill=CA+F11,curtain=-")));
}

TEST(DesktopShortcuts, ShortcutCaptureButtonModesAndMacWinNormalization) {
    // 1. 普通键盘行：Esc 取消、缺修饰拒绝、有效组合录制
    ashdesk::ShortcutCaptureButton keyBtn(ashdesk::ShortcutKind::Key, ashdesk::ShortcutPlatform::Windows);
    keyBtn.setBinding(QStringLiteral("CA+F"), QStringLiteral("Ctrl+Alt+F"));
    QStringList recorded, rejected;
    int canceled = 0;
    QObject::connect(&keyBtn, &ashdesk::ShortcutCaptureButton::recorded, [&](const QString &s) { recorded << s; });
    QObject::connect(&keyBtn, &ashdesk::ShortcutCaptureButton::rejected, [&](const QString &r) { rejected << r; });
    QObject::connect(&keyBtn, &ashdesk::ShortcutCaptureButton::canceled, [&] { ++canceled; });

    keyBtn.click();
    EXPECT_TRUE(keyBtn.isCapturing());
    EXPECT_EQ(keyBtn.text(), QStringLiteral("按下新的快捷键"));
    {
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(&keyBtn, &esc);
    }
    EXPECT_FALSE(keyBtn.isCapturing());
    EXPECT_EQ(canceled, 1);

    keyBtn.click();
    {
        QKeyEvent bare(QEvent::KeyPress, Qt::Key_G, Qt::NoModifier);
        QApplication::sendEvent(&keyBtn, &bare);
    }
    EXPECT_FALSE(keyBtn.isCapturing());
    EXPECT_EQ(rejected.size(), 1);
    EXPECT_TRUE(rejected.last().contains(QStringLiteral("Ctrl 或 Alt")));

    keyBtn.click();
    {
        QKeyEvent combo(QEvent::KeyPress, Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
        QApplication::sendEvent(&keyBtn, &combo);
    }
    EXPECT_EQ(recorded, QStringList{QStringLiteral("CA+G")});

    keyBtn.click();
    {
        QKeyEvent reservedEsc(QEvent::KeyPress, Qt::Key_Escape, Qt::ControlModifier | Qt::ShiftModifier);
        QApplication::sendEvent(&keyBtn, &reservedEsc);
    }
    EXPECT_EQ(recorded, QStringList({QStringLiteral("CA+G"), QStringLiteral("CS+ESC")}));

    // 2. 数字后缀行、滚轮、按下滚轮
    ashdesk::ShortcutCaptureButton digitBtn(ashdesk::ShortcutKind::Digits, ashdesk::ShortcutPlatform::Windows);
    QString digitSpec;
    QObject::connect(&digitBtn, &ashdesk::ShortcutCaptureButton::recorded, [&](const QString &s) { digitSpec = s; });
    digitBtn.click();
    EXPECT_EQ(digitBtn.text(), QStringLiteral("按下新的修饰键，数字不变"));
    {
        QKeyEvent ev(QEvent::KeyPress, Qt::Key_2, Qt::ControlModifier | Qt::ShiftModifier);
        QApplication::sendEvent(&digitBtn, &ev);
    }
    EXPECT_EQ(digitSpec, QStringLiteral("CS+DIGITS"));

    ashdesk::ShortcutCaptureButton wheelBtn(ashdesk::ShortcutKind::Wheel, ashdesk::ShortcutPlatform::Windows);
    QString wheelSpec, wheelErr;
    QObject::connect(&wheelBtn, &ashdesk::ShortcutCaptureButton::recorded, [&](const QString &s) { wheelSpec = s; });
    QObject::connect(&wheelBtn, &ashdesk::ShortcutCaptureButton::rejected, [&](const QString &r) { wheelErr = r; });
    wheelBtn.click();
    EXPECT_EQ(wheelBtn.text(), QStringLiteral("按住修饰键，滚动滚轮"));
    {
        QWheelEvent noMod(QPointF(10, 10), QPointF(10, 10), {}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(&wheelBtn, &noMod);
    }
    EXPECT_FALSE(wheelErr.isEmpty());
    wheelBtn.click();
    {
        QWheelEvent okMod(QPointF(10, 10), QPointF(10, 10), {}, QPoint(0, 120), Qt::NoButton, Qt::ControlModifier | Qt::AltModifier,
                          Qt::NoScrollPhase, false);
        QApplication::sendEvent(&wheelBtn, &okMod);
    }
    EXPECT_EQ(wheelSpec, QStringLiteral("CA+WHEEL"));

    ashdesk::ShortcutCaptureButton mbtnBtn(ashdesk::ShortcutKind::MiddleClick, ashdesk::ShortcutPlatform::Windows);
    QString mbtnSpec;
    QObject::connect(&mbtnBtn, &ashdesk::ShortcutCaptureButton::recorded, [&](const QString &s) { mbtnSpec = s; });
    mbtnBtn.click();
    EXPECT_EQ(mbtnBtn.text(), QStringLiteral("按住修饰键，按下滚轮"));
    {
        QMouseEvent mid(QEvent::MouseButtonPress, QPointF(10, 10), QPointF(10, 10), Qt::MiddleButton, Qt::MiddleButton,
                        Qt::ControlModifier | Qt::AltModifier);
        QApplication::sendEvent(&mbtnBtn, &mid);
    }
    EXPECT_EQ(mbtnSpec, QStringLiteral("CA+MBTN"));

    // 3. 单右侧修饰键（Windows RCTRL / AltGr 0x021D）与 macOS Control/Meta 反转 + nativeModifiers
    ashdesk::ShortcutCaptureButton toggleWin(ashdesk::ShortcutKind::SingleRightMod, ashdesk::ShortcutPlatform::Windows);
    QStringList winMods;
    QObject::connect(&toggleWin, &ashdesk::ShortcutCaptureButton::recorded, [&](const QString &s) { winMods << s; });
    toggleWin.click();
    {
        QKeyEvent p(QEvent::KeyPress, Qt::Key_Control, Qt::ControlModifier, 0, 0xA3u, 0);
        QKeyEvent r(QEvent::KeyRelease, Qt::Key_Control, Qt::NoModifier, 0, 0xA3u, 0);
        QApplication::sendEvent(&toggleWin, &p);
        QApplication::sendEvent(&toggleWin, &r);
    }
    toggleWin.click();
    {
        QKeyEvent p(QEvent::KeyPress, Qt::Key_Alt, Qt::ControlModifier | Qt::AltModifier, 0x021Du, 0xA5u, 0);
        QKeyEvent r(QEvent::KeyRelease, Qt::Key_Alt, Qt::NoModifier, 0x021Du, 0xA5u, 0);
        QApplication::sendEvent(&toggleWin, &p);
        QApplication::sendEvent(&toggleWin, &r);
    }
    EXPECT_EQ(winMods, QStringList({QStringLiteral("RCTRL"), QStringLiteral("RALT")}));

    ashdesk::ShortcutCaptureButton macKey(ashdesk::ShortcutKind::Key, ashdesk::ShortcutPlatform::Mac);
    QString macSpec;
    QObject::connect(&macKey, &ashdesk::ShortcutCaptureButton::recorded, [&](const QString &s) { macSpec = s; });
    macKey.click();
    {
        // macOS Qt: MetaModifier=物理Ctrl(C), ControlModifier=物理Cmd(M)
        QKeyEvent ev(QEvent::KeyPress, Qt::Key_G, Qt::MetaModifier | Qt::ControlModifier);
        QApplication::sendEvent(&macKey, &ev);
    }
    EXPECT_EQ(macSpec, QStringLiteral("CM+G"));

    ashdesk::ShortcutCaptureButton macToggle(ashdesk::ShortcutKind::SingleRightMod, ashdesk::ShortcutPlatform::Mac);
    QString macRight;
    QObject::connect(&macToggle, &ashdesk::ShortcutCaptureButton::recorded, [&](const QString &s) { macRight = s; });
    macToggle.click();
    {
        QKeyEvent p(QEvent::KeyPress, Qt::Key_Control, Qt::ControlModifier, 0, 0, 0x00000010u);
        QKeyEvent r(QEvent::KeyRelease, Qt::Key_Control, Qt::NoModifier, 0, 0, 0);
        QApplication::sendEvent(&macToggle, &p);
        QApplication::sendEvent(&macToggle, &r);
    }
    EXPECT_EQ(macRight, QStringLiteral("RMETA"));
}

TEST(DesktopShortcuts, ValidationCrossGroupCollisionsAndResetConfirmation) {
    // 平台保留键（Win 6 项 + Mac 6 项）全部拒绝
    for (const char *winReserved : {"CA+DEL", "CS+ESC", "C+ESC", "A+TAB", "A+ESC", "A+F4"}) {
        EXPECT_TRUE(ashdesk::validateShortcutAssignment(QStringLiteral("full"), QLatin1String(winReserved), {},
                                                        ashdesk::ShortcutPlatform::Windows)
                        .contains(QStringLiteral("系统留着的")))
            << winReserved;
    }
    for (const char *macReserved : {"M+Q", "M+TAB", "M+SPACE", "AM+ESC", "CM+Q", "CM+F"}) {
        EXPECT_TRUE(ashdesk::validateShortcutAssignment(QStringLiteral("full"), QLatin1String(macReserved), {},
                                                        ashdesk::ShortcutPlatform::Mac)
                        .contains(QStringLiteral("系统留着的")))
            << macReserved;
    }
    EXPECT_EQ(ashdesk::validateShortcutAssignment(QStringLiteral("full"), QStringLiteral("CA+ESC"), {},
                                                  ashdesk::ShortcutPlatform::Windows),
              QStringLiteral("Esc 不能用作快捷键"));

    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav3")->click();

    auto *resetAll = control<QPushButton>(window, "keysResetAll");
    EXPECT_FALSE(resetAll->isEnabled());
    auto *fullBtn = control<ashdesk::ShortcutCaptureButton>(window, "keyBtn-full");
    auto *monBtn = control<ashdesk::ShortcutCaptureButton>(window, "keyBtn-mon");
    auto *killBtn = control<ashdesk::ShortcutCaptureButton>(window, "keyBtn-kill");

    // 1. full 录制 CA+2 撞上 mon (CA+1…9) -> 点「改用到这里」清空 mon
    fullBtn->click();
    {
        QKeyEvent ev(QEvent::KeyPress, Qt::Key_2, Qt::ControlModifier | Qt::AltModifier);
        QApplication::sendEvent(fullBtn, &ev);
    }
    auto *fullErr = control<QLabel>(window, "keyErr-full");
    auto *fullTake = control<QPushButton>(window, "keyTake-full");
    EXPECT_TRUE(fullErr->isVisible());
    EXPECT_TRUE(fullErr->text().contains(QStringLiteral("切到对方第 N 块显示器")));
    EXPECT_TRUE(fullTake->isVisible());
    EXPECT_EQ(fullBtn->spec(), QStringLiteral("CA+F"));

    fullTake->click();
    EXPECT_EQ(fullBtn->spec(), QStringLiteral("CA+2"));
    EXPECT_EQ(monBtn->spec(), QStringLiteral("-"));
    EXPECT_EQ(monBtn->text(), QStringLiteral("未设置"));
    EXPECT_FALSE(fullErr->isVisible());
    EXPECT_TRUE(resetAll->isEnabled());
    EXPECT_TRUE(control<QPushButton>(window, "keyClear-mon")->isHidden());

    // 2. 撞不可清空的 kill (CA+F12)：拒绝且无「改用到这里」
    fullBtn->click();
    {
        QKeyEvent ev(QEvent::KeyPress, Qt::Key_F12, Qt::ControlModifier | Qt::AltModifier);
        QApplication::sendEvent(fullBtn, &ev);
    }
    EXPECT_TRUE(fullErr->isVisible());
    EXPECT_TRUE(fullErr->text().contains(QStringLiteral("那个动作不能没有键，请换一个")));
    EXPECT_TRUE(fullTake->isHidden());
    EXPECT_EQ(fullBtn->spec(), QStringLiteral("CA+2"));

    // 3. 锁定清空按钮点击无效，保留提示
    auto *killClear = control<QPushButton>(window, "keyClear-kill");
    EXPECT_EQ(killClear->toolTip(), QStringLiteral("不能清空：要靠它拿回自己的电脑"));
    killClear->click();
    EXPECT_EQ(killBtn->spec(), QStringLiteral("CA+F12"));

    // 4. 全部恢复默认确认框（2 项已改：full + mon）
    resetAll->click();
    auto *resetDlg = control<QWidget>(window, "resetShortcutsDialog");
    ASSERT_TRUE(resetDlg->isVisible());
    EXPECT_EQ(resetDlg->findChild<QLabel *>("sheetBody")->text(), QStringLiteral("改过的 2 个快捷键都换回默认键。"));
    resetDlg->findChild<QPushButton *>("cancelResetShortcuts")->click();
    EXPECT_TRUE(resetDlg->isHidden());
    EXPECT_EQ(fullBtn->spec(), QStringLiteral("CA+2"));

    resetAll->click();
    ASSERT_TRUE(resetDlg->isVisible());
    resetDlg->findChild<QPushButton *>("confirmResetShortcuts")->click();
    EXPECT_TRUE(resetDlg->isHidden());
    EXPECT_EQ(fullBtn->spec(), QStringLiteral("CA+F"));
    EXPECT_EQ(monBtn->spec(), QStringLiteral("CA+DIGITS"));
    EXPECT_FALSE(resetAll->isEnabled());
    window.close();
}

TEST(DesktopShortcuts, LiveSyncToClientHostAndServiceWithoutRestart) {
    const FakeCores cores;
    cores.storeKey();
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    const CoreOutput hostOutput(host);
    const CoreOutput clientOutput(client);
    auto *message = control<QLabel>(window, "message");
    auto *vdNote = control<QLabel>(window, "virtualDisplayNote");
    EXPECT_TRUE(vdNote->text().contains(QStringLiteral("Ctrl+Alt+F4")));

    // 1. 起主机并连一个客户端会话
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    control<QLineEdit>(window, "address")->setText(QStringLiteral("127.0.0.1:44100"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return client->busy() && control<QLabel>(window, "clientStatus")->text().startsWith(QStringLiteral("已连接")); }));
    const qsizetype launchedCalls = cores.calls().size();

    // 2. 运行中修改控制端快捷键：即时给客户端发 hotkeys，不重启
    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav3")->click();
    auto *fullBtn = control<ashdesk::ShortcutCaptureButton>(window, "keyBtn-full");
    fullBtn->click();
    {
        QKeyEvent ev(QEvent::KeyPress, Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
        QApplication::sendEvent(fullBtn, &ev);
    }
    ASSERT_TRUE(waitUntil([&] { return clientOutput.text().contains("command hotkeys full=CA+G"); }));
    EXPECT_EQ(cores.calls().size(), launchedCalls);

    // 3. 运行中清空 curtain、修改 real：即时给主机发 hotkeys 且不重启主机，虚拟屏说明实时跟随
    cores.write("hotkeys-busy.txt", "@ui hotkeys busy=curtain\n");
    control<QPushButton>(window, "keyClear-curtain")->click();
    ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command hotkeys kill=CA+F12,curtain=-,real=CA+F4"); }));
    EXPECT_EQ(cores.calls().size(), launchedCalls);
    EXPECT_FALSE(message->text().contains(QStringLiteral("重启主机")));
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "keyBusy-curtain")->isVisible(); }));
    EXPECT_EQ(control<QLabel>(window, "keyBusy-curtain")->text(), QStringLiteral("被其他程序占用，现在不起作用"));

    cores.write("hotkeys-busy.txt", "@ui hotkeys busy=\n");
    auto *realBtn = control<ashdesk::ShortcutCaptureButton>(window, "keyBtn-real");
    realBtn->click();
    {
        QKeyEvent ev(QEvent::KeyPress, Qt::Key_F8, Qt::ControlModifier | Qt::AltModifier);
        QApplication::sendEvent(realBtn, &ev);
    }
    ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command hotkeys kill=CA+F12,curtain=-,real=CA+F8"); }));
    EXPECT_TRUE(vdNote->text().contains(QStringLiteral("Ctrl+Alt+F8")));
    EXPECT_TRUE(control<QLabel>(window, "keyBusy-curtain")->isHidden());
    EXPECT_EQ(cores.calls().size(), launchedCalls);

    // 4. 客户端发 @ui open page=shortcuts -> 切回基础设置 → 快捷键栏
    control<QPushButton>(window, "nav0")->click();
    EXPECT_EQ(control<QStackedWidget>(window, "pages")->currentIndex(), 0);
    client->consume("@ui open page=shortcuts\n");
    EXPECT_EQ(control<QStackedWidget>(window, "pages")->currentIndex(), 2);
    EXPECT_EQ(control<QStackedWidget>(window, "basicStack")->currentIndex(), 3);
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();

#ifdef Q_OS_WIN
    // 5. 模拟系统服务态（service .ui 管道）：重拉代理自动补发 hotkeys，改键走管道热更新不报「要重装服务」
    const QString serviceName = QStringLiteral("AshDeskSvcHotkeyTest%1").arg(QCoreApplication::applicationPid());
    settings.setValue("serviceName", serviceName);
    settings.sync();
    QLocalServer server;
    ASSERT_TRUE(server.listen(serviceName + ".ui"));
    ashdesk::MainWindow svcWindow(settings, cores.directory.path(), cores.directory.filePath("data"));
    svcWindow.show();
    ASSERT_TRUE(waitUntil([&] { return server.hasPendingConnections(); }));
    QLocalSocket *pipe = server.nextPendingConnection();
    ASSERT_TRUE(waitUntil([&] { return control<ashdesk::CoreProcess>(svcWindow, "hostCore")->attached(); }));
    pipe->write("@ui service agent=4242\n");
    QByteArray pipeLog;
    const auto pipeReceived = [&](const QByteArray &expected) {
        return waitUntil([&] {
            pipeLog += pipe->readAll();
            const QList<QByteArray> lines = pipeLog.split('\n');
            for (const QByteArray &ln : lines) {
                if (ln.trimmed() == expected) return true;
            }
            return false;
        });
    };
    EXPECT_TRUE(pipeReceived("hotkeys kill=CA+F12,curtain=-,real=CA+F8"));
    control<QPushButton>(svcWindow, "nav2")->click();
    control<QPushButton>(svcWindow, "basicNav3")->click();
    auto *svcKillBtn = control<ashdesk::ShortcutCaptureButton>(svcWindow, "keyBtn-kill");
    svcKillBtn->click();
    {
        QKeyEvent ev(QEvent::KeyPress, Qt::Key_F11, Qt::ControlModifier | Qt::AltModifier);
        QApplication::sendEvent(svcKillBtn, &ev);
    }
    EXPECT_TRUE(pipeReceived("hotkeys kill=CA+F11,curtain=-,real=CA+F8"));
    EXPECT_FALSE(control<QLabel>(svcWindow, "message")->text().contains(QStringLiteral("重装系统服务")));
    svcWindow.close();
#endif
}

TEST(DesktopShortcuts, NarrowWindowAndEnglishTranslations) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    settings.setValue("appearance/language", 2);
    settings.sync();
    ashdesk::useLanguage(2);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.resize(640, 480);
    window.show();
    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav3")->click();
    QTest::qWait(30);

    auto *scroll = qobject_cast<QScrollArea *>(control<QStackedWidget>(window, "pages")->currentWidget());
    ASSERT_NE(scroll, nullptr);
    EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);
    EXPECT_EQ(control<QPushButton>(window, "keysResetAll")->text(), QStringLiteral("Restore all defaults"));

    auto *fullBtn = control<ashdesk::ShortcutCaptureButton>(window, "keyBtn-full");
    fullBtn->click();
    EXPECT_EQ(fullBtn->text(), QStringLiteral("Press new shortcut"));
    {
        QKeyEvent bare(QEvent::KeyPress, Qt::Key_G, Qt::NoModifier);
        QApplication::sendEvent(fullBtn, &bare);
    }
    EXPECT_EQ(control<QLabel>(window, "keyErr-full")->text(), QStringLiteral("Include Ctrl or Alt so typing won't trigger it"));
    EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);

    fullBtn->click();
    {
        QKeyEvent clash(QEvent::KeyPress, Qt::Key_S, Qt::ControlModifier | Qt::AltModifier);
        QApplication::sendEvent(fullBtn, &clash);
    }
    EXPECT_TRUE(control<QLabel>(window, "keyErr-full")->text().contains(QStringLiteral("is already used for")));
    EXPECT_EQ(control<QPushButton>(window, "keyTake-full")->text(), QStringLiteral("Use it here"));
    EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);
    window.close();
    ashdesk::useLanguage(1);
}

TEST(DesktopNarrowLayout, ModalSheetClampsWithin640x480Viewport) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.resize(640, 480);
    window.show();
    ASSERT_TRUE(waitUntil([&] { return window.isVisible() && window.isNarrowWindow(); }));
    EXPECT_EQ(window.width(), 640);
    EXPECT_EQ(window.height(), 480);

    // 960 px 断点响应式钩子切换幂等准确
    window.resize(960, 600);
    ASSERT_TRUE(waitUntil([&] { return !window.isNarrowWindow(); }));
    window.resize(959, 600);
    ASSERT_TRUE(waitUntil([&] { return window.isNarrowWindow(); }));
    window.resize(640, 480);
    ASSERT_TRUE(waitUntil([&] { return window.width() == 640 && window.height() == 480 && window.isNarrowWindow(); }));

    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    host->consume(QStringLiteral(
        "@ui phase=stream peer=192.0.2.7:50000 name=Studio\\sMac perms=control,clipboard,audio trust=1 "
        "dev=00112233445566778899aabbccddeeff\n")
                      .toUtf8());

    auto *sessionBtn = control<QPushButton>(window, "sessionPermsBtn");
    auto *dlg = control<QWidget>(window, "sessionPermDialog");
    sessionBtn->click();
    ASSERT_TRUE(waitUntil([&] { return dlg->isVisible(); }));

    EXPECT_GE(dlg->width(), 280);
    EXPECT_LE(dlg->width(), window.width() - 32);
    EXPECT_LE(dlg->height(), window.height() - 40);
    EXPECT_TRUE(window.rect().contains(dlg->geometry()));

    auto *scroll = dlg->findChild<QScrollArea *>("sheetScroll", Qt::FindDirectChildrenOnly);
    ASSERT_NE(scroll, nullptr);
    EXPECT_EQ(scroll->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
    EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);

    // 注入确定超过 h - 40 的正文，锁死 640×480 下最大高度限幅与内部纵向滚动触达底部主按钮
    ASSERT_NE(scroll->widget(), nullptr);
    ASSERT_NE(scroll->widget()->layout(), nullptr);
    auto *tallNote = new QLabel(QStringList(24, QStringLiteral("窄窗口弹窗内容溢出滚动验证行")).join(u'\n'));
    tallNote->setWordWrap(true);
    scroll->widget()->layout()->addWidget(tallNote);
    ASSERT_TRUE(waitUntil([&] { return scroll->verticalScrollBar()->maximum() > 0 && dlg->height() <= window.height() - 40; }));

    EXPECT_GE(dlg->width(), 280);
    EXPECT_LE(dlg->width(), window.width() - 32);
    EXPECT_LE(dlg->height(), window.height() - 40);
    EXPECT_TRUE(window.rect().contains(dlg->geometry()));
    EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);

    // 若弹窗偏好宽度超过窗口宽度 - 32（例如较宽配对或更新弹窗），仍严格钳制到 qBound(280, pref, w - 32)
    dlg->setProperty("preferredWidth", 720);
    window.resize(641, 480);
    window.resize(640, 480);
    ASSERT_TRUE(waitUntil([&] { return dlg->width() == window.width() - 32; }));
    EXPECT_TRUE(window.rect().contains(dlg->geometry()));

    auto *closeBtn = dlg->findChild<QPushButton *>("closeSessionPerm");
    ASSERT_NE(closeBtn, nullptr);
    scroll->ensureWidgetVisible(closeBtn);
    QCoreApplication::processEvents();
    const QRect btnInViewport(closeBtn->mapTo(scroll->viewport(), QPoint(0, 0)), closeBtn->size());
    EXPECT_TRUE(scroll->viewport()->rect().contains(btnInViewport));

    closeBtn->click();
    EXPECT_FALSE(dlg->isVisible());
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopNarrowLayout, HomeStacksCardsBelow960AndScrollsWholePageAt640x480) {
    const FakeCores cores;
    const QString iniPath = cores.directory.filePath("desktop.ini");
    {
        QSettings legacy(iniPath, QSettings::IniFormat);
        legacy.setValue("meta/version", 2);
        QList<ashdesk::RecentConnection> entries;
        for (int i = 0; i < 6; ++i) {
            entries.append({QStringLiteral("192.0.2.%1:44100").arg(i + 10), QStringLiteral("Dev-%1").arg(i), QStringLiteral("Office")});
        }
        ashdesk::saveRecent(legacy, entries);
    }
    ASSERT_TRUE(ashdesk::prepareSettings(iniPath).isEmpty());
    QSettings settings(iniPath, QSettings::IniFormat);

    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.resize(1120, 740);
    window.show();
    ASSERT_TRUE(waitUntil([&] { return window.isVisible() && !window.isNarrowWindow(); }));

    auto *me = control<QWidget>(window, "thisDevice");
    auto *peer = control<QWidget>(window, "remoteControl");
    auto *connectBtn = control<QPushButton>(window, "connect");
    const int wideFontPx = connectBtn->fontInfo().pixelSize();
    EXPECT_LT(me->geometry().x(), peer->geometry().x());

    // < 960 px：由左右并排切换为上下单列叠放
    window.resize(959, 600);
    ASSERT_TRUE(waitUntil([&] { return window.isNarrowWindow() && me->geometry().bottom() <= peer->geometry().top() + 2; }));

    // 640×480：字号不缩、无横向滚动、最近列表交由外层 pageScroll 整页纵向滚动
    window.resize(640, 480);
    ASSERT_TRUE(waitUntil([&] { return window.width() == 640 && window.height() == 480; }));
    QTest::qWait(15);
    EXPECT_EQ(connectBtn->fontInfo().pixelSize(), wideFontPx);

    auto *pages = control<QStackedWidget>(window, "pages");
    auto *scroll = qobject_cast<QScrollArea *>(pages->widget(0));
    ASSERT_NE(scroll, nullptr);
    EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);
    EXPECT_GT(scroll->verticalScrollBar()->maximum(), 0);

    auto *homeDevices = control<ashdesk::DeviceCollectionView>(window, "homeDevices");
    EXPECT_TRUE(homeDevices->isNarrowMode());
    EXPECT_TRUE(homeDevices->isVisible());
    EXPECT_GE(homeDevices->height(), 120);

    scroll->ensureWidgetVisible(homeDevices);
    scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
    QCoreApplication::processEvents();
    EXPECT_GT(scroll->verticalScrollBar()->value(), 0);
    window.close();
}

TEST(DesktopNarrowLayout, AllPagesAndTwelveSettingsSubsectionsHaveZeroHorizontalOverflowInChineseAndEnglish) {
    struct LanguageGuard {
        explicit LanguageGuard(int lang) { ashdesk::useLanguage(lang); }
        ~LanguageGuard() { ashdesk::useLanguage(1); }
    };

    for (const int lang : {1, 2}) {
        const LanguageGuard guard(lang);
        const FakeCores cores;
        cores.write("devices.txt",
                    "@ui device id=00112233445566778899aabbccddeeff name=LongOfficeWorkstation perms=all "
                    "paired=1762000000 temp=0 expires=0 skip_totp=0\n");
        cores.write("history.txt",
                    "@ui history seq=1 ts=1765000000 dur=45 name=StudioMac id=00112233445566778899aabbccddeeff "
                    "auth=trusted-device mfa=none result=accepted why=\n");

        QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
        settings.setValue(QStringLiteral("appearance/language"), lang);
        settings.setValue(QStringLiteral("security/whitelistOn"), true);
        settings.setValue(QStringLiteral("security/whitelist"), QStringList{QStringLiteral("192.168.1.0/24")});

        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        window.resize(640, 480);
        window.show();
        ASSERT_TRUE(waitUntil([&] { return window.isVisible() && window.isNarrowWindow(); }));

        auto *pages = control<QStackedWidget>(window, "pages");
        for (int p = 0; p < 5; ++p) {
            control<QPushButton>(window, qPrintable(QStringLiteral("nav%1").arg(p)))->click();
            QCoreApplication::processEvents();
            auto *scroll = qobject_cast<QScrollArea *>(pages->currentWidget());
            ASSERT_NE(scroll, nullptr);
            for (int tick = 0; tick < 10 && scroll->horizontalScrollBar()->maximum() > 0; ++tick) {
                QTest::qWait(15);
            }
            EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0) << "lang=" << lang << " page=" << p;
        }

        // 基础设置 5 个子栏
        control<QPushButton>(window, "nav2")->click();
        QTest::qWait(15);
        auto *basicScroll = qobject_cast<QScrollArea *>(pages->currentWidget());
        auto *basicSubnav = control<QWidget>(window, "basicSubnav");
        auto *basicContent = control<QWidget>(window, "basicContent");
        EXPECT_LT(basicSubnav->height(), 100) << "lang=" << lang;
        EXPECT_GE(basicContent->width(), 460) << "lang=" << lang;
        for (int s = 0; s < 5; ++s) {
            control<QPushButton>(window, qPrintable(QStringLiteral("basicNav%1").arg(s)))->click();
            QTest::qWait(10);
            EXPECT_EQ(basicScroll->horizontalScrollBar()->maximum(), 0) << "lang=" << lang << " basic=" << s;
            EXPECT_GE(basicContent->width(), 460) << "lang=" << lang << " basic=" << s;
        }

        // 高级设置 7 个子栏
        control<QPushButton>(window, "nav3")->click();
        QTest::qWait(15);
        auto *advScroll = qobject_cast<QScrollArea *>(pages->currentWidget());
        auto *advSubnav = control<QWidget>(window, "advSubnav");
        auto *advContent = control<QWidget>(window, "advContent");
        EXPECT_LT(advSubnav->height(), 100) << "lang=" << lang;
        EXPECT_GE(advContent->width(), 460) << "lang=" << lang;
        for (int s = 0; s < 7; ++s) {
            control<QPushButton>(window, qPrintable(QStringLiteral("advNav%1").arg(s)))->click();
            QTest::qWait(10);
            EXPECT_EQ(advScroll->horizontalScrollBar()->maximum(), 0) << "lang=" << lang << " adv=" << s;
            EXPECT_GE(advContent->width(), 460) << "lang=" << lang << " adv=" << s;
        }

        window.close();
    }
}

TEST(DesktopQuality, FrameRatePresetsAndCustomValidationGuardHostRestart) {
    const FakeCores cores;
    const QString ini = cores.directory.filePath("desktop.ini");
    {
        QSettings settings(ini, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        window.show();
        control<QPushButton>(window, "nav2")->click();
        control<QPushButton>(window, "basicNav0")->click();
        control<QPushButton>(window, "startHost")->click();
        ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
        auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
        const auto hostArgs = [&] {
            for (qsizetype i = cores.calls().size() - 1; i >= 0; --i) {
                if (cores.calls()[i].contains("--keep-desktop")) return cores.calls()[i];
            }
            return QString{};
        };
        const auto hostCount = [&] {
            qsizetype n = 0;
            for (const QString &call : cores.calls()) {
                if (call.contains("--keep-desktop")) ++n;
            }
            return n;
        };

        // 点击 120 / 144 立即写盘并重启主机
        control<QPushButton>(window, "fps120")->click();
        ASSERT_TRUE(waitUntil([&] { return hostCount() >= 2 && host->busy() && hostArgs().contains("--fps 120"); }));
        EXPECT_EQ(ashdesk::DesktopOptions::load(settings).fps, 120);

        control<QPushButton>(window, "fps144")->click();
        ASSERT_TRUE(waitUntil([&] { return hostCount() >= 3 && host->busy() && hostArgs().contains("--fps 144"); }));
        EXPECT_EQ(ashdesk::DesktopOptions::load(settings).fps, 144);

        const qsizetype beforeCustom = hostCount();
        control<QPushButton>(window, "fpsCustom")->click();
        auto *input = control<QLineEdit>(window, "fpsCustomInput");
        auto *error = control<QLabel>(window, "fpsError");
        EXPECT_TRUE(input->isVisible());
        EXPECT_EQ(input->text(), QStringLiteral("144"));
        EXPECT_FALSE(error->isVisible());
        EXPECT_EQ(hostCount(), beforeCustom);

        // 非法输入（空串、29、145）标红并显示错误，绝不覆盖配置、不重启主机
        for (const QString &bad : {QString(), QStringLiteral("29"), QStringLiteral("145")}) {
            input->setText(bad);
            QTest::keyClick(input, Qt::Key_Return);
            EXPECT_TRUE(error->isVisible());
            EXPECT_EQ(error->text(), QStringLiteral("帧率要在 30～144 之间"));
            EXPECT_TRUE(input->property("invalid").toBool());
            EXPECT_EQ(ashdesk::DesktopOptions::load(settings).fps, 144);
            EXPECT_EQ(hostCount(), beforeCustom);
        }

        // 输入 90 打字途中不重启；回车后消除错误并重启一次带上 --fps 90
        input->setText(QStringLiteral("90"));
        EXPECT_FALSE(error->isVisible());
        EXPECT_FALSE(input->property("invalid").toBool());
        EXPECT_EQ(hostCount(), beforeCustom);
        QTest::keyClick(input, Qt::Key_Return);
        ASSERT_TRUE(waitUntil([&] { return hostCount() == beforeCustom + 1 && host->busy() && hostArgs().contains("--fps 90"); }));
        EXPECT_EQ(ashdesk::DesktopOptions::load(settings).fps, 90);
        host->stop();
        ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
        window.close();
    }

    // 重开窗口自动选中自定义并回显 90
    QSettings reopenedSettings(ini, QSettings::IniFormat);
    ashdesk::MainWindow reopened(reopenedSettings, cores.directory.path(), cores.directory.filePath("data"));
    EXPECT_TRUE(control<QPushButton>(reopened, "fpsCustom")->isChecked());
    EXPECT_FALSE(control<QLineEdit>(reopened, "fpsCustomInput")->isHidden());
    EXPECT_EQ(control<QLineEdit>(reopened, "fpsCustomInput")->text(), QStringLiteral("90"));
    reopened.close();
}

TEST(DesktopQuality, BitrateSliderUpdatesLabelLiveAndRestartsOnlyOnCommit) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav0")->click();
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    const auto hostArgs = [&] {
        for (qsizetype i = cores.calls().size() - 1; i >= 0; --i) {
            if (cores.calls()[i].contains("--keep-desktop")) return cores.calls()[i];
        }
        return QString{};
    };
    const auto hostCount = [&] {
        qsizetype n = 0;
        for (const QString &call : cores.calls()) {
            if (call.contains("--keep-desktop")) ++n;
        }
        return n;
    };

    auto *slider = control<QSlider>(window, "bitrate");
    auto *valLabel = control<QLabel>(window, "bitrateValue");
    EXPECT_EQ(slider->value(), 30);
    EXPECT_EQ(valLabel->text(), QStringLiteral("30 Mb/s"));

    // 鼠标拖拽途中仅更新数值与存盘，松手后重启一次
    const qsizetype baseCount = hostCount();
    slider->setSliderDown(true);
    slider->setValue(65);
    EXPECT_EQ(valLabel->text(), QStringLiteral("65 Mb/s"));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).bitrate, 65);
    EXPECT_EQ(hostCount(), baseCount);

    slider->setSliderDown(false);
    emit slider->sliderReleased();
    ASSERT_TRUE(waitUntil([&] { return hostCount() == baseCount + 1 && host->busy() && hostArgs().contains("--bitrate 65"); }));

    // 键盘方向键连按 5 次：实时刷新至 70 Mb/s 且不重启；按回车后仅重启一次带 --bitrate 70
    slider->setFocus(Qt::OtherFocusReason);
    for (int i = 0; i < 5; ++i) QTest::keyClick(slider, Qt::Key_Right);
    EXPECT_EQ(slider->value(), 70);
    EXPECT_EQ(valLabel->text(), QStringLiteral("70 Mb/s"));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).bitrate, 70);
    EXPECT_EQ(hostCount(), baseCount + 1);

    QTest::keyClick(slider, Qt::Key_Return);
    ASSERT_TRUE(waitUntil([&] { return hostCount() == baseCount + 2 && host->busy() && hostArgs().contains("--bitrate 70"); }));

    // 会话中（phase=stream）提交码率修改弹确认框；点取消保持会话
    host->consume("@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control\n");
    QTimer::singleShot(0, &window, [] {
        auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        ASSERT_NE(dialog, nullptr);
        dialog->button(QMessageBox::Cancel)->click();
    });
    slider->setFocus(Qt::OtherFocusReason);
    QTest::keyClick(slider, Qt::Key_Right);
    QTest::keyClick(slider, Qt::Key_Return);
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).bitrate, 71);
    EXPECT_TRUE(host->busy());
    EXPECT_EQ(hostCount(), baseCount + 2);
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopQuality, ServiceBannerAndClientPresetsPersistWithoutRestartingHost) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    settings.setValue("security/serviceName", QStringLiteral("AshDeskSvcQualityBannerTest"));
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav0")->click();

    auto *svcNote = control<QWidget>(window, "qualityServiceNote");
    auto *plainNote = control<QLabel>(window, "qualityPlainNote");
    auto *presetNote = control<QLabel>(window, "qualityPresetNote");
    EXPECT_TRUE(svcNote->isHidden());
    EXPECT_TRUE(plainNote->isVisible());
    EXPECT_TRUE(control<QPushButton>(window, "presetBalanced")->isChecked());
    EXPECT_EQ(presetNote->text(), QStringLiteral("画质和帧率兼顾"));

    // 起自启主机并记录调用数；切换画质预设与省流绝不重启主机
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    const qsizetype callsBefore = cores.calls().size();

    control<QPushButton>(window, "presetClear")->click();
    EXPECT_EQ(presetNote->text(), QStringLiteral("画质优先，网速不够时帧率先降"));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).qualityPreset, 0);
    const QStringList clearClientArgs =
        ashdesk::clientArguments(ashdesk::Endpoint{"192.0.2.1", 44100}, ashdesk::DesktopOptions::load(settings));
    ASSERT_TRUE(clearClientArgs.contains("--preset"));
    EXPECT_EQ(clearClientArgs[clearClientArgs.indexOf("--preset") + 1], QStringLiteral("clear"));

    control<QPushButton>(window, "presetSmooth")->click();
    EXPECT_EQ(presetNote->text(), QStringLiteral("帧率优先，网速不够时画质先降"));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).qualityPreset, 2);

    control<QPushButton>(window, "presetBalanced")->click();
    EXPECT_EQ(presetNote->text(), QStringLiteral("画质和帧率兼顾"));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).qualityPreset, 1);

    control<QCheckBox>(window, "metered")->click();
    EXPECT_TRUE(ashdesk::DesktopOptions::load(settings).metered);
    EXPECT_EQ(cores.calls().size(), callsBefore);
    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !control<ashdesk::CoreProcess>(window, "hostCore")->busy(); }));

    // 通过系统服务检查器模拟指向本目录的运行中服务：显示蓝色服务横幅并隐藏普通提示（跨平台 Windows/Linux）
    const QString fakeServiceExe = QDir(cores.directory.path()).filePath(QStringLiteral("bin/adrd_svc"));
    ashdesk::MainWindowTestAccess::setServiceTestHooks(
        window, cores.directory.path(), [&](const QString &) {
            ashdesk::ServiceInspection info;
            info.installed = true;
            info.running = true;
            info.commandLine = QStringLiteral("\"%1\" --service").arg(QDir::toNativeSeparators(fakeServiceExe));
            return info;
        });
    EXPECT_TRUE(svcNote->isVisible());
    EXPECT_TRUE(plainNote->isHidden());

    ashdesk::MainWindowTestAccess::setServiceTestHooks(
        window, cores.directory.path(), [](const QString &) { return ashdesk::ServiceInspection{}; });
    EXPECT_TRUE(svcNote->isHidden());
    EXPECT_TRUE(plainNote->isVisible());
    window.close();

#ifdef Q_OS_WIN
    // Windows 下真实管道附着（host_.attached() == true）同样切为蓝色服务横幅
    const QString service = QStringLiteral("AshDeskSvcQualityTest%1").arg(QCoreApplication::applicationPid());
    settings.setValue("serviceName", service);
    QLocalServer server;
    ASSERT_TRUE(server.listen(service + ".ui"));
    ashdesk::MainWindow svcWindow(settings, cores.directory.path(), cores.directory.filePath("data"));
    svcWindow.show();
    ASSERT_TRUE(waitUntil([&] { return server.hasPendingConnections(); }));
    QLocalSocket *pipe = server.nextPendingConnection();
    pipe->write("@ui service agent=777\n@ui phase=listening\n");
    pipe->flush();
    auto *svcHost = control<ashdesk::CoreProcess>(svcWindow, "hostCore");
    ASSERT_TRUE(waitUntil([&] { return svcHost->attached(); }));
    control<QPushButton>(svcWindow, "nav2")->click();
    control<QPushButton>(svcWindow, "basicNav0")->click();
    EXPECT_TRUE(control<QWidget>(svcWindow, "qualityServiceNote")->isVisible());
    EXPECT_TRUE(control<QLabel>(svcWindow, "qualityPlainNote")->isHidden());
    svcWindow.close();
#endif
}

TEST(DesktopAudio, DefaultsToSystemDefaultAndPassesSelectedDeviceToClientOnly) {
    struct ResetAudioMock {
        ~ResetAudioMock() { ashdesk::setAudioOutputsForTesting(std::nullopt); }
    } resetMock;

    ashdesk::setAudioOutputsForTesting(QList<ashdesk::AudioOutputDevice>{
        {QStringLiteral("id-spk"), QStringLiteral("扬声器 (Realtek)"), true},
        {QStringLiteral("id-usb"), QStringLiteral("耳机 (USB)"), false},
    });

    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    const qsizetype hostCallsBefore = cores.calls().size();

    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav1")->click();
    auto *combo = control<QComboBox>(window, "audioOutput");
    ASSERT_EQ(combo->count(), 3);
    EXPECT_EQ(combo->itemText(0), QStringLiteral("跟随系统"));
    EXPECT_EQ(combo->currentIndex(), 0);
    EXPECT_EQ(combo->itemText(1), QStringLiteral("扬声器 (Realtek)"));
    EXPECT_EQ(combo->itemText(2), QStringLiteral("耳机 (USB)"));

    const ashdesk::Endpoint ep{"192.0.2.1", 44201};
    const ashdesk::NumberTarget num{"123456789", "12345678"};
    EXPECT_FALSE(ashdesk::clientArguments(ep, ashdesk::DesktopOptions::load(settings)).contains("--audio-device"));

    // 选「耳机 (USB)」后立即写盘并传入三大客户端命令，且绝不重启本机被控主机
    combo->setCurrentIndex(2);
    const ashdesk::DesktopOptions chosen = ashdesk::DesktopOptions::load(settings);
    EXPECT_EQ(chosen.audioDevice, QStringLiteral("id-usb"));
    EXPECT_EQ(chosen.audioDeviceName, QStringLiteral("耳机 (USB)"));
    EXPECT_EQ(cores.calls().size(), hostCallsBefore);

    for (const QStringList &args : {ashdesk::clientArguments(ep, chosen), ashdesk::numberArguments(num, chosen),
                                    ashdesk::directArguments(ep, true, chosen)}) {
        const qsizetype idx = args.indexOf("--audio-device");
        ASSERT_GE(idx, 0);
        EXPECT_EQ(args.value(idx + 1), QStringLiteral("id-usb"));
    }
    EXPECT_FALSE(ashdesk::hostArguments(chosen).contains("--audio-device"));
    const auto svcHost = ashdesk::serviceHostArguments(chosen, cores.directory.path());
    ASSERT_TRUE(svcHost.has_value());
    EXPECT_FALSE(svcHost->contains("--audio-device"));
    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !control<ashdesk::CoreProcess>(window, "hostCore")->busy(); }));
    window.close();
}

TEST(DesktopAudio, UnpluggedSavedDevicePreservesPreferenceUntilUserChangesIt) {
    struct ResetAudioMock {
        ~ResetAudioMock() { ashdesk::setAudioOutputsForTesting(std::nullopt); }
    } resetMock;

    ashdesk::setAudioOutputsForTesting(QList<ashdesk::AudioOutputDevice>{
        {QStringLiteral("id-spk"), QStringLiteral("扬声器 (Realtek)"), true},
    });

    const FakeCores cores;
    const QString ini = cores.directory.filePath("desktop.ini");
    {
        QSettings init(ini, QSettings::IniFormat);
        init.setValue("audio/device", QStringLiteral("id-bt"));
        init.setValue("audio/deviceName", QStringLiteral("AirPods"));
        init.sync();
    }

    QSettings settings(ini, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav1")->click();

    auto *combo = control<QComboBox>(window, "audioOutput");
    EXPECT_EQ(combo->currentText(), QStringLiteral("AirPods（未连接）"));
    EXPECT_EQ(combo->currentData().toString(), QStringLiteral("id-bt"));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).audioDevice, QStringLiteral("id-bt"));

    // 耳机重新插回后点开下拉框刷新（showPopup）：文案恢复为干净设备名并保持选中
    ashdesk::setAudioOutputsForTesting(QList<ashdesk::AudioOutputDevice>{
        {QStringLiteral("id-spk"), QStringLiteral("扬声器 (Realtek)"), true},
        {QStringLiteral("id-bt"), QStringLiteral("AirPods"), false},
    });
    combo->showPopup();
    combo->hidePopup();
    EXPECT_EQ(combo->currentText(), QStringLiteral("AirPods"));
    EXPECT_EQ(combo->currentData().toString(), QStringLiteral("id-bt"));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).audioDevice, QStringLiteral("id-bt"));
    window.close();
}

TEST(DesktopAudio, HostAudioSwitchStillRestartsRunningHost) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    const auto hostCount = [&] {
        qsizetype n = 0;
        for (const QString &call : cores.calls()) {
            if (call.contains("--keep-desktop")) ++n;
        }
        return n;
    };
    const qsizetype before = hostCount();

    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav1")->click();
    control<QCheckBox>(window, "audio")->click();
    ASSERT_TRUE(waitUntil([&] { return hostCount() == before + 1; }));
    EXPECT_TRUE(cores.calls().constLast().contains("--audio off"));
    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !control<ashdesk::CoreProcess>(window, "hostCore")->busy(); }));
    window.close();
}

TEST(DesktopHistory, FiltersIncomingAndOutgoingAndConvertsUtcToLocalTime) {
    const FakeCores cores;
    const QDateTime nowLocal = QDateTime::currentDateTime();
    const qint64 todayTs = nowLocal.addSecs(-120).toSecsSinceEpoch();
    const qint64 yesterdayTs = nowLocal.addDays(-1).toSecsSinceEpoch();
    // 确认本机时区格式化：今天 / 昨天 / 本年 / 跨年
    EXPECT_EQ(ashdesk::formatHistoryTime(todayTs, nowLocal),
              QStringLiteral("今天 %1").arg(QDateTime::fromSecsSinceEpoch(todayTs, QTimeZone::LocalTime).toString("HH:mm")));
    EXPECT_EQ(ashdesk::formatHistoryTime(yesterdayTs, nowLocal),
              QStringLiteral("昨天 %1").arg(QDateTime::fromSecsSinceEpoch(yesterdayTs, QTimeZone::LocalTime).toString("HH:mm")));
    const QDateTime fakeToday(QDate(2026, 11, 28), QTime(14, 0), QTimeZone::LocalTime);
    const qint64 sameYearEarlier = QDateTime(QDate(2026, 10, 5), QTime(9, 30), QTimeZone::LocalTime).toSecsSinceEpoch();
    const qint64 prevYearTs = QDateTime(QDate(2025, 12, 1), QTime(9, 30), QTimeZone::LocalTime).toSecsSinceEpoch();
    EXPECT_EQ(ashdesk::formatHistoryTime(sameYearEarlier, fakeToday), QStringLiteral("10 月 5 日"));
    EXPECT_EQ(ashdesk::formatHistoryTime(prevYearTs, fakeToday), QStringLiteral("2025-12-01"));

    // 注入来访（history.txt：正常结束 + 已阻止/输错密码太多次）与发起（outgoing.tsv：已拒绝/主机正忙）
    cores.write("history.txt",
                QStringLiteral("@ui history seq=1 ts=%1 dur=75 name=Alice\\sMac id=305662019 auth=temp-password mfa=none result=normal why=-\n"
                               "@ui history seq=2 ts=%2 dur=-2 name=BadActor id=192.0.2.5 auth=temp-password mfa=none result=blocked why=rate_limit\n")
                    .arg(todayTs)
                    .arg(yesterdayTs)
                    .toUtf8());
    const QString dataDir = cores.directory.filePath("data");
    ashdesk::ConnectionRecord outRec;
    outRec.direction = ashdesk::HistoryDirection::Out;
    outRec.seq = 1;
    outRec.startUtc = todayTs - 30;
    outRec.durationSec = -2;
    outRec.deviceName = QStringLiteral("Workstation");
    outRec.deviceId = QStringLiteral("111 222 333");
    outRec.auth = QStringLiteral("password");
    outRec.mfa = QStringLiteral("none");
    outRec.result = ashdesk::HistoryResult::Rejected;
    outRec.why = QStringLiteral("busy");
    ASSERT_TRUE(ashdesk::saveHistoryTsv(QDir(dataDir).filePath("outgoing.tsv"), {outRec}));

    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), dataDir);
    window.show();
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));

    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav5")->click();
    auto *list = control<QWidget>(window, "historyList");
    ASSERT_TRUE(waitUntil([&] { return list->findChildren<QFrame *>("historyRow", Qt::FindDirectChildrenOnly).size() == 3; }));

    const QList<QFrame *> allRows = list->findChildren<QFrame *>("historyRow", Qt::FindDirectChildrenOnly);
    EXPECT_EQ(allRows[0]->findChild<QLabel *>("historyTime")->text(),
              QStringLiteral("今天 %1").arg(QDateTime::fromSecsSinceEpoch(todayTs, QTimeZone::LocalTime).toString("HH:mm")));
    EXPECT_TRUE(allRows[0]->findChild<QLabel *>("historyDevice")->text().contains(QStringLiteral("Alice Mac")));
    EXPECT_EQ(allRows[1]->findChild<QLabel *>("historyResult")->text(), QStringLiteral("已拒绝"));
    EXPECT_EQ(allRows[1]->findChild<QLabel *>("historyWhy")->text(), QStringLiteral("对方正在和别人连接"));
    auto *chip = allRows[2]->findChild<QLabel *>("historyChip");
    ASSERT_NE(chip, nullptr);
    EXPECT_EQ(chip->text(), QStringLiteral("已阻止"));
    EXPECT_EQ(allRows[2]->findChild<QLabel *>("historyDevice")->text(), QStringLiteral("未知设备 · 192.0.2.5"));
    EXPECT_EQ(allRows[2]->findChild<QLabel *>("historyWhy")->text(), QStringLiteral("输错密码太多次"));

    // 切来访：仅 2 条；切发起：仅 1 条；切全部：3 条
    control<QPushButton>(window, "historyTabIn")->click();
    EXPECT_EQ(list->findChildren<QFrame *>("historyRow", Qt::FindDirectChildrenOnly).size(), 2);
    control<QPushButton>(window, "historyTabOut")->click();
    EXPECT_EQ(list->findChildren<QFrame *>("historyRow", Qt::FindDirectChildrenOnly).size(), 1);
    control<QPushButton>(window, "historyTabAll")->click();
    EXPECT_EQ(list->findChildren<QFrame *>("historyRow", Qt::FindDirectChildrenOnly).size(), 3);
    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !control<ashdesk::CoreProcess>(window, "hostCore")->busy(); }));
    window.close();
}

TEST(DesktopHistory, PaginatesFiftyEntriesOnScrollAndButton) {
    const FakeCores cores;
    const QString dataDir = cores.directory.filePath("data");
    const qint64 baseTs = QDateTime::currentSecsSinceEpoch() - 1000;
    QList<ashdesk::ConnectionRecord> records;
    for (int i = 0; i < 120; ++i) {
        ashdesk::ConnectionRecord rec;
        rec.direction = ashdesk::HistoryDirection::Out;
        rec.seq = quint64(i + 1);
        rec.startUtc = baseTs + i;
        rec.durationSec = 10 + i;
        rec.deviceName = QStringLiteral("Peer-%1").arg(i);
        rec.deviceId = QStringLiteral("10.0.0.%1:44100").arg(i % 250);
        rec.auth = QStringLiteral("password");
        rec.mfa = QStringLiteral("none");
        rec.result = ashdesk::HistoryResult::Normal;
        records.append(rec);
    }
    ASSERT_TRUE(ashdesk::saveHistoryTsv(QDir(dataDir).filePath("outgoing.tsv"), records));

    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), dataDir);
    window.show();
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav5")->click();

    auto *list = control<QWidget>(window, "historyList");
    auto *scroll = control<QScrollArea>(window, "historyScroll");
    auto *loadMore = control<QPushButton>(window, "loadMoreHistory");
    ASSERT_TRUE(waitUntil([&] { return list->findChildren<QFrame *>("historyRow", Qt::FindDirectChildrenOnly).size() == 50; }));
    EXPECT_TRUE(loadMore->isVisible());

    ASSERT_TRUE(waitUntil([&] { return scroll->verticalScrollBar()->maximum() > 0; }));
    scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
    ASSERT_TRUE(waitUntil([&] { return list->findChildren<QFrame *>("historyRow", Qt::FindDirectChildrenOnly).size() == 100; }));
    EXPECT_TRUE(loadMore->isVisible());

    loadMore->click();
    ASSERT_TRUE(waitUntil([&] { return list->findChildren<QFrame *>("historyRow", Qt::FindDirectChildrenOnly).size() == 120; }));
    EXPECT_TRUE(loadMore->isHidden());
    window.close();
}

TEST(DesktopHistory, ExportsAllFilteredRecordsToCsvWithFormulaNeutralization) {
    const FakeCores cores;
    const QString dataDir = cores.directory.filePath("data");
    const qint64 baseTs = QDateTime::currentSecsSinceEpoch() - 500;
    QList<ashdesk::ConnectionRecord> inRecords;
    for (int i = 0; i < 60; ++i) {
        ashdesk::ConnectionRecord rec;
        rec.direction = ashdesk::HistoryDirection::In;
        rec.seq = quint64(i + 1);
        rec.startUtc = baseTs + i;
        rec.durationSec = 30;
        rec.deviceName = i == 59 ? QStringLiteral("=cmd|' /C calc'!A0")
                         : i == 58 ? QStringLiteral("Office, \"Main\"")
                                   : QStringLiteral("Host-%1").arg(i);
        rec.deviceId = QStringLiteral("305662019");
        rec.auth = QStringLiteral("temp-password");
        rec.mfa = QStringLiteral("none");
        rec.result = ashdesk::HistoryResult::Normal;
        inRecords.append(rec);
    }
    ASSERT_TRUE(ashdesk::saveHistoryTsv(QDir(dataDir).filePath("connections.tsv"), inRecords));
    ashdesk::ConnectionRecord outOnly;
    outOnly.direction = ashdesk::HistoryDirection::Out;
    outOnly.seq = 1;
    outOnly.startUtc = baseTs + 100;
    outOnly.durationSec = 15;
    outOnly.deviceName = QStringLiteral("IgnoredOut");
    outOnly.deviceId = QStringLiteral("999888777");
    outOnly.result = ashdesk::HistoryResult::Normal;
    ASSERT_TRUE(ashdesk::saveHistoryTsv(QDir(dataDir).filePath("outgoing.tsv"), {outOnly}));

    const QString csvPath = cores.directory.filePath("exported.csv");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), dataDir);
    ashdesk::MainWindowTestAccess::setHistoryCsvPathPicker(window, [csvPath](const QString &) { return csvPath; });
    window.show();
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav5")->click();
    control<QPushButton>(window, "historyTabIn")->click();
    control<QPushButton>(window, "exportHistoryCsv")->click();

    QFile exported(csvPath);
    ASSERT_TRUE(exported.open(QIODevice::ReadOnly));
    const QByteArray bytes = exported.readAll();
    ASSERT_GE(bytes.size(), 3);
    EXPECT_EQ(bytes.left(3), QByteArray("\xEF\xBB\xBF"));
    const QString text = QString::fromUtf8(bytes.mid(3));
    const QStringList lines = text.split(QStringLiteral("\r\n"), Qt::SkipEmptyParts);
    EXPECT_EQ(lines.size(), 61);
    EXPECT_TRUE(lines[1].contains(QStringLiteral("'=cmd|' /C calc'!A0")));
    EXPECT_TRUE(lines[2].contains(QStringLiteral("\"Office, \"\"Main\"\"\"")));
    EXPECT_FALSE(text.contains(QStringLiteral("IgnoredOut")));
    window.close();
}

TEST(DesktopHistory, ClearsBothDirectionsAfterConfirmation) {
    const FakeCores cores;
    const QString dataDir = cores.directory.filePath("data");
    const qint64 ts = QDateTime::currentSecsSinceEpoch() - 60;
    cores.write("history.txt",
                QStringLiteral("@ui history seq=1 ts=%1 dur=42 name=GuestMac id=305662019 auth=temp-password mfa=none result=normal why=-\n")
                    .arg(ts)
                    .toUtf8());
    ashdesk::ConnectionRecord outRec;
    outRec.direction = ashdesk::HistoryDirection::Out;
    outRec.seq = 1;
    outRec.startUtc = ts;
    outRec.durationSec = 20;
    outRec.deviceName = QStringLiteral("WorkPC");
    outRec.deviceId = QStringLiteral("111222333");
    outRec.result = ashdesk::HistoryResult::Normal;
    ASSERT_TRUE(ashdesk::saveHistoryTsv(QDir(dataDir).filePath("outgoing.tsv"), {outRec}));

    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), dataDir);
    window.show();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    const CoreOutput hostOutput(host);
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));

    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav5")->click();
    auto *list = control<QWidget>(window, "historyList");
    ASSERT_TRUE(waitUntil([&] { return list->findChildren<QFrame *>("historyRow", Qt::FindDirectChildrenOnly).size() == 2; }));

    // 点清空 → 点取消：保留记录不变
    control<QPushButton>(window, "clearHistory")->click();
    auto *dlg = control<QWidget>(window, "clearHistoryDialog");
    ASSERT_TRUE(dlg->isVisible());
    dlg->findChild<QPushButton *>("historyClearCancel")->click();
    EXPECT_FALSE(dlg->isVisible());
    EXPECT_EQ(list->findChildren<QFrame *>("historyRow", Qt::FindDirectChildrenOnly).size(), 2);

    // 再点清空 → 确认清空：清空 outgoing.tsv、向假主机发 history-clear、空态显示、按钮禁用
    control<QPushButton>(window, "clearHistory")->click();
    ASSERT_TRUE(dlg->isVisible());
    dlg->findChild<QPushButton *>("historyClearConfirm")->click();
    ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command history-clear"); }));
    ASSERT_TRUE(waitUntil([&] { return list->findChildren<QFrame *>("historyRow", Qt::FindDirectChildrenOnly).isEmpty(); }));
    EXPECT_TRUE(ashdesk::loadHistoryTsv(QDir(dataDir).filePath("outgoing.tsv"), ashdesk::HistoryDirection::Out).isEmpty());
    EXPECT_TRUE(control<QLabel>(window, "emptyState")->isVisible());
    EXPECT_FALSE(control<QPushButton>(window, "exportHistoryCsv")->isEnabled());
    EXPECT_FALSE(control<QPushButton>(window, "clearHistory")->isEnabled());
    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopHistory, SkipsSilentPasswordPrecheckFromOutgoingHistory) {
    const FakeCores cores;
    const QString dataDir = cores.directory.filePath("data");
    cores.write("password.txt", "secret-pass");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), dataDir);
    window.show();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    auto *pwdDlg = control<QWidget>(window, "passwordDialog");

    // 1. 按号码免密预探返回 error=30 后在密码框点取消：outgoing.tsv 为空
    control<QLineEdit>(window, "address")->setText(QStringLiteral("987 654 321"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return pwdDlg->isVisible() && !client->busy(); }));
    pwdDlg->findChild<QPushButton *>("cancelPassword")->click();
    EXPECT_FALSE(pwdDlg->isVisible());
    EXPECT_TRUE(ashdesk::loadHistoryTsv(QDir(dataDir).filePath("outgoing.tsv"), ashdesk::HistoryDirection::Out).isEmpty());

    // 2. 带着密码直连失败（error=20）：写入一条 发起 · 密码错误
    control<QLineEdit>(window, "address")->setText(QStringLiteral("号码 987 654 321，密码 1111 2222"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return pwdDlg->isVisible() && !client->busy(); }));
    pwdDlg->findChild<QPushButton *>("cancelPassword")->click();

    const QList<ashdesk::ConnectionRecord> out =
        ashdesk::loadHistoryTsv(QDir(dataDir).filePath("outgoing.tsv"), ashdesk::HistoryDirection::Out);
    ASSERT_EQ(out.size(), 1);
    EXPECT_EQ(out[0].direction, ashdesk::HistoryDirection::Out);
    EXPECT_EQ(out[0].result, ashdesk::HistoryResult::WrongAuth);

    // 3. 首次触发二次验证弹窗（error=5 且 lastCode_ 为空）取消不落盘；输入错误动态码后落盘为 WrongAuth + totp
    cores.storeKey();
    cores.write("totp.txt", "246810");
    control<QLineEdit>(window, "address")->setText(QStringLiteral("192.0.2.9:44100"));
    control<QPushButton>(window, "connect")->click();
    auto *code = control<ashdesk::CodeInput>(*pwdDlg, "otp6");
    ASSERT_TRUE(waitUntil([&] { return pwdDlg->isVisible() && code->isVisible() && !client->busy(); }));
    pwdDlg->findChild<QPushButton *>("cancelPassword")->click();
    EXPECT_EQ(ashdesk::loadHistoryTsv(QDir(dataDir).filePath("outgoing.tsv"), ashdesk::HistoryDirection::Out).size(), 1);

    control<QLineEdit>(window, "address")->setText(QStringLiteral("192.0.2.9:44100"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return pwdDlg->isVisible() && code->isVisible() && !client->busy(); }));
    pasteCode(*code, QStringLiteral("135790"));
    control<QPushButton>(*pwdDlg, "submitPassword")->click();
    ASSERT_TRUE(waitUntil([&] {
        return ashdesk::loadHistoryTsv(QDir(dataDir).filePath("outgoing.tsv"), ashdesk::HistoryDirection::Out).size() == 2;
    }));
    pwdDlg->findChild<QPushButton *>("cancelPassword")->click();
    const QList<ashdesk::ConnectionRecord> afterTotp =
        ashdesk::loadHistoryTsv(QDir(dataDir).filePath("outgoing.tsv"), ashdesk::HistoryDirection::Out);
    ASSERT_EQ(afterTotp.size(), 2);
    EXPECT_EQ(afterTotp[0].result, ashdesk::HistoryResult::WrongAuth);
    EXPECT_EQ(afterTotp[0].mfa, QStringLiteral("totp"));
    window.close();
}

TEST(DesktopPairingModal, ShowTabDisplaysCountdownAndRotatesCodeOnExpiryAndThreeFailures) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    CoreOutput hostOutput(host);
    // 预先设定临时密码：开配对弹窗期间不重启主机、不丢临时密码
    host->consume("@ui password code=87654321\n");
    ASSERT_EQ(control<QLabel>(window, "localPassword")->text(), QStringLiteral("8765 4321"));

    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "openPairing")->click();
    auto *dlg = control<QWidget>(window, "pairingDialog");
    ASSERT_TRUE(waitUntil([&] { return dlg->isVisible() && hostOutput.text().contains("command pair open"); }));
    EXPECT_EQ(cores.calls().size(), 1);
    auto *codeLabel = control<QLabel>(*dlg, "showPairCode");
    ASSERT_TRUE(waitUntil([&] { return codeLabel->text() == QStringLiteral("135 792"); }));
    auto *ring = control<ashdesk::CountdownRingWidget>(*dlg, "countdownRing");
    EXPECT_GE(ring->remainingSeconds(), 599);

    // 错满 3 次自动换新码
    host->consume("@ui pair code=904268 ttl=600 temp=0 rotated=fails\n");
    EXPECT_EQ(codeLabel->text(), QStringLiteral("904 268"));
    auto *banner = control<QFrame>(*dlg, "showPairBanner");
    EXPECT_FALSE(banner->isHidden());
    EXPECT_EQ(control<QLabel>(*dlg, "showPairBannerText")->text(), QStringLiteral("输错太多次，已换了新码"));

    // 勾选「只配这一次」发送 pair temp
    control<QCheckBox>(*dlg, "pairOnlyOnce")->click();
    ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command pair temp") && codeLabel->text() == QStringLiteral("246 801"); }));
    EXPECT_TRUE(control<QCheckBox>(*dlg, "pairOnlyOnce")->isChecked());

    // 本机临时密码仍在
    EXPECT_EQ(control<QLabel>(window, "hostStatus")->text(), QStringLiteral("主机运行中"));

    // 关弹窗发送 pair close
    control<QPushButton>(*dlg, "closePairing")->click();
    EXPECT_TRUE(dlg->isHidden());
    ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command pair close"); }));

    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopPairingModal, FullDeviceStoreShowsLimitAlertAndNavigatesToPairedTab) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");

    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "openPairing")->click();
    auto *dlg = control<QWidget>(window, "pairingDialog");
    ASSERT_TRUE(waitUntil([&] { return dlg->isVisible(); }));
    host->consume("@ui pair closed reason=full max=64\n");

    auto *fullAlert = control<QWidget>(*dlg, "pairFullAlert");
    ASSERT_FALSE(fullAlert->isHidden());
    EXPECT_EQ(control<QLabel>(*dlg, "pairFullTitle")->text(), QStringLiteral("已信任的设备满了"));
    EXPECT_TRUE(control<QLabel>(*dlg, "pairFullBody")->text().contains(QStringLiteral("最多 64 台")));

    control<QPushButton>(*dlg, "goToPairedFromFull")->click();
    EXPECT_TRUE(dlg->isHidden());
    EXPECT_EQ(control<QStackedWidget>(window, "pages")->currentIndex(), 1);
    EXPECT_TRUE(control<QPushButton>(window, "devTabPaired")->isChecked());

    control<ashdesk::CoreProcess>(window, "hostCore")->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopPairingModal, EnterTabOtpNavigationPasteTwoStepTotpAndErrorRecovery) {
    const FakeCores cores;
    cores.write("lan.txt", "@ui lan ip=192.168.1.23 port=44100 name=STUDIO-PC pairing=1 temp=0\n");
    cores.write("pair-code.txt", "526017");
    cores.write("totp.txt", "654321");

    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "openPairing")->click();
    auto *dlg = control<QWidget>(window, "pairingDialog");
    ASSERT_FALSE(dlg->isHidden());

    control<QPushButton>(*dlg, "tabEnterCode")->click();
    auto *peerAddr = control<QLineEdit>(*dlg, "pairPeerAddress");
    ASSERT_TRUE(waitUntil([&] { return peerAddr->text() == QStringLiteral("192.168.1.23:44100"); }));

    auto *submitBtn = control<QPushButton>(*dlg, "submitEnterPair");
    EXPECT_FALSE(submitBtn->isEnabled());

    auto *pairInput = control<ashdesk::OtpSixInput>(*dlg, "pairCodeInput");
    pasteCode(*pairInput, QStringLiteral("526 017"));
    EXPECT_EQ(pairInput->code(), QStringLiteral("526017"));
    EXPECT_TRUE(submitBtn->isEnabled());

    // 首次不带 TOTP：展开动态码 6 格并保留配对码
    submitBtn->click();
    auto *totpSection = control<QWidget>(*dlg, "pairTotpSection");
    ASSERT_TRUE(waitUntil([&] { return !totpSection->isHidden() && !submitBtn->isEnabled(); }));
    EXPECT_EQ(pairInput->code(), QStringLiteral("526017"));
    EXPECT_EQ(control<QLabel>(*dlg, "enterPairBannerText")->text(), QStringLiteral("对方开了二次验证，请输入动态码"));

    // 错动态码：仅动态码 6 格标红，改 1 格即清错
    auto *totpInput = control<ashdesk::OtpSixInput>(*dlg, "pairTotpInput");
    pasteCode(*totpInput, QStringLiteral("111111"));
    EXPECT_TRUE(submitBtn->isEnabled());
    submitBtn->click();
    ASSERT_TRUE(waitUntil([&] {
        return control<QLabel>(*dlg, "enterPairBannerText")->text() == QStringLiteral("动态码不对") && submitBtn->isEnabled();
    }));
    EXPECT_FALSE(control<QLineEdit>(*pairInput, "otpDigit0")->property("invalid").toBool());
    EXPECT_TRUE(control<QLineEdit>(*totpInput, "otpDigit0")->property("invalid").toBool());

    QTest::keyClick(control<QLineEdit>(*totpInput, "otpDigit0"), Qt::Key_6);
    EXPECT_FALSE(control<QLineEdit>(*totpInput, "otpDigit0")->property("invalid").toBool());

    // 正确动态码 -> 成功页并将长期设备自动加入收藏设备
    pasteCode(*totpInput, QStringLiteral("654321"));
    submitBtn->click();
    auto *enterSuccess = control<QWidget>(*dlg, "enterPairSuccess");
    ASSERT_TRUE(waitUntil([&] { return !enterSuccess->isHidden(); }));
    EXPECT_EQ(control<QLabel>(*dlg, "enterPairSuccessTitle")->text(), QStringLiteral("已和「STUDIO-PC」配对"));
    control<QPushButton>(*dlg, "enterPairDone")->click();
    EXPECT_TRUE(dlg->isHidden());

    auto *allDevices = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    ASSERT_EQ(allDevices->itemCount(), 1);
    EXPECT_EQ(control<QLabel>(*allDevices, "deviceName-192_168_1_23_44100")->text(), QStringLiteral("STUDIO-PC"));
    EXPECT_EQ(control<QLabel>(*allDevices, "deviceSubtitle-192_168_1_23_44100")->text(),
              QStringLiteral("192.168.1.23:44100"));
    ASSERT_NE(allDevices->starButton(QStringLiteral("192.168.1.23:44100")), nullptr);
    EXPECT_TRUE(allDevices->starButton(QStringLiteral("192.168.1.23:44100"))->isChecked());
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    if (host->busy()) {
        host->stop();
        ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    }
    window.close();
}

TEST(DesktopUpdate, DefaultOffMakesZeroUpdateCalls) {
    // 严格 key=value 清单校验：拒绝 JSON、CRLF 与超大清单，接收纯 ASCII 5 键清单
    const QByteArray validManifest =
        "version=1.5.0\nurl=https://github.com/mrQzs/AshDesk/releases/download/v1.5.0/AshDesk-1.5.0-win64.zip\n"
        "size=123456\nsha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\nmin_version=0.1.0\n";
    ashdesk::ManifestMetadata parsed;
    EXPECT_TRUE(ashdesk::parseKeyValueManifest(validManifest, &parsed));
    EXPECT_EQ(parsed.version, QStringLiteral("1.5.0"));
    EXPECT_EQ(parsed.minVersion, QStringLiteral("0.1.0"));
    EXPECT_FALSE(ashdesk::parseKeyValueManifest("{\"version\":\"1.5.0\"}\n", &parsed));
    EXPECT_FALSE(ashdesk::parseKeyValueManifest(validManifest.trimmed() + "\r\n", &parsed));
    EXPECT_FALSE(ashdesk::parseKeyValueManifest(validManifest + "\xE9", &parsed));
    EXPECT_FALSE(ashdesk::parseKeyValueManifest(QByteArray(ashdesk::kManifestMaxBytes + 1, 'a'), &parsed));

    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    QTest::qWait(30);

    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav4")->click();
    auto *autoCheck = control<QCheckBox>(window, "autoCheckUpdateToggle");
    auto *autoAfter = control<QCheckBox>(window, "autoAfterSessionToggle");
    EXPECT_FALSE(autoCheck->isChecked());
    EXPECT_TRUE(autoAfter->isChecked());
    EXPECT_FALSE(autoCheck->isHidden());
    EXPECT_FALSE(autoAfter->isHidden());
    EXPECT_TRUE(control<QWidget>(window, "updatePill")->isHidden());

    auto &ctrl = ashdesk::MainWindowTestAccess::updateController(window);
    EXPECT_EQ(ctrl.initialDelayIntervalMs(), ashdesk::kInitialCheckDelayMs);
    EXPECT_EQ(ctrl.periodicIntervalMs(), ashdesk::kPeriodicCheckMs);
    EXPECT_EQ(ctrl.retryIntervalMs(), ashdesk::kRetryBackoffMs);
    EXPECT_FALSE(ctrl.initialTimerActive());
    EXPECT_TRUE(cores.calls().filter(QRegularExpression(QStringLiteral("^(check|stage|apply) "))).isEmpty());
    window.close();
}

TEST(DesktopUpdate, ManualCheckDownloadsShowsProgressAndReadyPill) {
    const FakeCores cores;
    cores.write("update-check.txt", "available 1.5.0 0.1.0\n");
    cores.write("update-stage.txt", "progress 42 420 1000\n");
    cores.write("update-stage.hold", "1");

    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav4")->click();

    control<QPushButton>(window, "checkUpdateBtn")->click();
    auto *pill = control<QPushButton>(window, "updatePill");
    ASSERT_TRUE(waitUntil([&] { return pill->isVisible() && pill->text() == QStringLiteral("正在下载新版本 42%"); }));
    EXPECT_FALSE(pill->isEnabled());
    if (auto *trayAct = window.findChild<QAction *>("trayUpdate")) {
        EXPECT_TRUE(trayAct->isVisible());
        EXPECT_FALSE(trayAct->isEnabled());
        EXPECT_EQ(trayAct->text(), QStringLiteral("正在下载新版本 42%"));
    }

    cores.remove("update-stage.hold");
    ASSERT_TRUE(waitUntil([&] { return pill->text() == QStringLiteral("有新版本 · 重启并更新"); }));
    EXPECT_TRUE(pill->isEnabled());
    EXPECT_EQ(control<QLabel>(window, "aboutCheckNote")->text(), QStringLiteral("有新版本：1.5.0"));
    if (auto *trayAct = window.findChild<QAction *>("trayUpdate")) {
        EXPECT_TRUE(trayAct->isVisible());
        EXPECT_TRUE(trayAct->isEnabled());
        EXPECT_EQ(trayAct->text(), QStringLiteral("有新版本，重启并更新"));
    }
    window.close();
}

TEST(DesktopUpdate, NetworkFailureShowsRetryPillWithTooltip) {
    const FakeCores cores;
    cores.write("update-check.txt", "available 1.5.0 0.1.0\n");
    cores.write("update-stage-exit.txt", "1");

    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav4")->click();

    control<QPushButton>(window, "checkUpdateBtn")->click();
    auto *pill = control<QPushButton>(window, "updatePill");
    ASSERT_TRUE(waitUntil([&] { return pill->isVisible() && pill->text() == QStringLiteral("新版本下载失败 · 重试"); }));
    EXPECT_FALSE(pill->toolTip().isEmpty());
    if (auto *trayAct = window.findChild<QAction *>("trayUpdate")) {
        EXPECT_TRUE(trayAct->isVisible());
        EXPECT_EQ(trayAct->text(), QStringLiteral("新版本下载失败，重试"));
    }

    cores.remove("update-stage-exit.txt");
    pill->click();
    ASSERT_TRUE(waitUntil([&] { return pill->text() == QStringLiteral("有新版本 · 重启并更新"); }));
    window.close();
}

TEST(DesktopUpdate, SignatureMismatchDeletesPackageAndShowsAlertModal) {
    const FakeCores cores;
    cores.write("update-check.txt", "available 1.5.0 0.1.0\n");
    cores.write("update-stage-exit.txt", "3");
    ASSERT_TRUE(QDir(cores.directory.path()).mkpath("data/updates"));
    cores.write("data/updates/package.zip", "tampered");

    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav4")->click();

    control<QPushButton>(window, "checkUpdateBtn")->click();
    auto *verifyDlg = control<QWidget>(window, "updateVerifyDialog");
    ASSERT_TRUE(waitUntil([&] { return !verifyDlg->isHidden(); }));
    EXPECT_EQ(control<QLabel>(*verifyDlg, "dialogTitle")->text(), QStringLiteral("没有安装新版本"));
    EXPECT_FALSE(QFileInfo::exists(cores.directory.filePath("data/updates/package.zip")));

    control<QPushButton>(*verifyDlg, "closeVerifyFailedBtn")->click();
    EXPECT_TRUE(verifyDlg->isHidden());
    EXPECT_TRUE(control<QPushButton>(window, "updatePill")->isHidden());

    control<QPushButton>(window, "checkUpdateBtn")->click();
    ASSERT_TRUE(waitUntil([&] { return !verifyDlg->isHidden(); }));
    cores.remove("update-stage-exit.txt");
    control<QPushButton>(*verifyDlg, "retryVerifyFailedBtn")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QPushButton>(window, "updatePill")->text() == QStringLiteral("有新版本 · 重启并更新"); }));
    window.close();
}

TEST(DesktopUpdate, ActiveSessionsPromptListsBothDirectionsAndDefersUntilEnd) {
    const FakeCores cores;
    cores.storeKey();
    cores.write("hold.txt", "1");
    cores.write("update-check.txt", "available 1.5.0 0.1.0\n");

    const QString iniPath = cores.directory.filePath("desktop.ini");
    {
        QSettings legacy(iniPath, QSettings::IniFormat);
        legacy.setValue("meta/version", 2);
        ashdesk::saveRecent(legacy, {{QStringLiteral("192.0.2.9:44100"), QStringLiteral("设计部-工作站"), {}}});
    }
    ASSERT_TRUE(ashdesk::prepareSettings(iniPath).isEmpty());
    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    host->consume("@ui phase=stream peer=192.0.2.7:50000 name=MacBook-Pro perms=control\n");

    control<QLineEdit>(window, "address")->setText(QStringLiteral("192.0.2.9:44100"));
    control<QPushButton>(window, "connect")->click();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    ASSERT_TRUE(waitUntil([&] { return client->busy(); }));

    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav4")->click();
    control<QPushButton>(window, "checkUpdateBtn")->click();
    auto *pill = control<QPushButton>(window, "updatePill");
    ASSERT_TRUE(waitUntil([&] { return pill->text() == QStringLiteral("会话结束后更新"); }));

    // 取消挂起或点击正在等待的胶囊会弹出双会话冲突提示
    pill->click();
    auto *conflictDlg = control<QWidget>(window, "updateConflictDialog");
    ASSERT_FALSE(conflictDlg->isHidden());
    EXPECT_EQ(control<QLabel>(*conflictDlg, "dialogTitle")->text(), QStringLiteral("现在更新会断开 2 个会话"));
    const QString listText = control<QLabel>(*conflictDlg, "sheetBody")->text();
    EXPECT_TRUE(listText.contains(QStringLiteral("设计部-工作站（你在控制它）"))) << listText.toStdString();
    EXPECT_TRUE(listText.contains(QStringLiteral("MacBook-Pro（在控制这台电脑）"))) << listText.toStdString();

    control<QPushButton>(*conflictDlg, "deferUpdateBtn")->click();
    EXPECT_TRUE(conflictDlg->isHidden());
    EXPECT_EQ(pill->text(), QStringLiteral("会话结束后更新"));
    EXPECT_TRUE(host->busy());
    EXPECT_TRUE(client->busy());

    QStringList launchedArgs;
    ashdesk::MainWindowTestAccess::setUpdateApplyLauncher(window, [&](const QString &, const QStringList &args, bool) {
        launchedArgs = args;
        return true;
    });

    // 先结束被控端会话：还有 1 条控制端会话，不触发更新
    host->consume("@ui phase=listening\n");
    QTest::qWait(30);
    EXPECT_TRUE(launchedArgs.isEmpty());

    // 再结束控制端会话：全部归零瞬间自动触发 apply 并记录 pendingTargetVersion
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy() && !launchedArgs.isEmpty(); }));
    EXPECT_EQ(launchedArgs.first(), QStringLiteral("apply"));
    EXPECT_TRUE(launchedArgs.contains(QStringLiteral("--relaunch")));
    EXPECT_EQ(settings.value(QStringLiteral("update/pendingTargetVersion")).toString(), QStringLiteral("1.5.0"));
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
}

TEST(DesktopUpdate, DisconnectAndUpdateSendsHostDisconnectAndStopsClient) {
    const FakeCores cores;
    cores.storeKey();
    cores.write("hold.txt", "1");
    cores.write("update-check.txt", "available 1.5.0 0.1.0\n");

    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    const CoreOutput hostOutput(host);
    host->consume("@ui phase=negotiate peer=192.0.2.7:50000 name=PeerNeg\n");

    control<QLineEdit>(window, "address")->setText(QStringLiteral("192.0.2.9:44100"));
    control<QPushButton>(window, "connect")->click();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    ASSERT_TRUE(waitUntil([&] { return client->busy(); }));

    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav4")->click();
    control<QPushButton>(window, "checkUpdateBtn")->click();
    auto *pill = control<QPushButton>(window, "updatePill");
    ASSERT_TRUE(waitUntil([&] { return pill->text() == QStringLiteral("会话结束后更新"); }));

    // UAC 点「否」取消时不杀会话、不退进程
    ashdesk::MainWindowTestAccess::setUpdateApplyLauncher(window, [](const QString &, const QStringList &, bool) {
        return false;
    });
    pill->click();
    auto *conflictDlg = control<QWidget>(window, "updateConflictDialog");
    ASSERT_FALSE(conflictDlg->isHidden());
    control<QPushButton>(*conflictDlg, "disconnectUpdateBtn")->click();
    EXPECT_TRUE(client->busy());
    EXPECT_TRUE(host->busy());
    EXPECT_FALSE(hostOutput.text().contains("command disconnect"));

    // 允许启动后：向主机发 disconnect、停客户端并记录 apply
    QStringList appliedArgs;
    ashdesk::MainWindowTestAccess::setUpdateApplyLauncher(window, [&](const QString &, const QStringList &args, bool) {
        appliedArgs = args;
        return true;
    });
    control<QPushButton>(*conflictDlg, "disconnectUpdateBtn")->click();
    ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command disconnect") && !client->busy(); }));
    EXPECT_FALSE(appliedArgs.isEmpty());
    EXPECT_EQ(settings.value(QStringLiteral("update/pendingTargetVersion")).toString(), QStringLiteral("1.5.0"));
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
}

TEST(DesktopUpdate, TrayMinimizedAutoAppliesWithoutPromptAndServiceDisconnectFlushesPipe) {
    // 1. P-H601-1 = B：两个开关均开且 0 会话时，主窗口可见停留胶囊等待点击；最小化托盘则直接触发 apply
    {
        const FakeCores cores;
        cores.write("update-check.txt", "available 1.5.0 0.1.0\n");
        QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
        settings.setValue(QStringLiteral("update/autoCheck"), true);
        settings.setValue(QStringLiteral("update/autoAfterSession"), true);
        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        QStringList launched;
        ashdesk::MainWindowTestAccess::setUpdateApplyLauncher(window, [&](const QString &, const QStringList &args, bool) {
            launched = args;
            return true;
        });
        window.show();
        control<QPushButton>(window, "nav2")->click();
        control<QPushButton>(window, "basicNav4")->click();
        control<QPushButton>(window, "checkUpdateBtn")->click();
        auto *pill = control<QPushButton>(window, "updatePill");
        ASSERT_TRUE(waitUntil([&] { return pill->text() == QStringLiteral("有新版本 · 重启并更新"); }));
        EXPECT_TRUE(launched.isEmpty());

        ashdesk::MainWindowTestAccess::setInTray(window, true);
        window.hide();
        control<QPushButton>(window, "checkUpdateBtn")->click();
        ASSERT_TRUE(waitUntil([&] { return !launched.isEmpty(); }));
        EXPECT_EQ(launched.first(), QStringLiteral("apply"));
        window.close();
    }

    // 2. 系统服务运行态下点「断开并更新」：runElevated 路径为本地反斜杠且不因 host_.attached() 卡死退出，并刷新管道发出 disconnect
#ifdef Q_OS_WIN
    const QString svcName = QStringLiteral("AshDeskSvcUpdateTest");
    QLocalServer server;
    ASSERT_TRUE(server.listen(svcName + QStringLiteral(".ui")));
    const FakeCores cores;
    cores.storeKey();
    cores.write("hold.txt", "1");
    cores.write("update-check.txt", "available 1.5.0 0.1.0\n");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    settings.setValue("serviceName", svcName);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    ASSERT_TRUE(waitUntil([&] { return server.hasPendingConnections(); }));
    QLocalSocket *pipe = server.nextPendingConnection();
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    ASSERT_TRUE(waitUntil([&] { return host->attached(); }));
    pipe->write("@ui service agent=4242\n@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control\n");
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text().contains(QStringLiteral("Laptop")); }));

    control<QLineEdit>(window, "address")->setText(QStringLiteral("192.0.2.9:44100"));
    control<QPushButton>(window, "connect")->click();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    ASSERT_TRUE(waitUntil([&] { return client->busy(); }));

    control<QPushButton>(window, "nav2")->click();
    control<QPushButton>(window, "basicNav4")->click();
    control<QPushButton>(window, "checkUpdateBtn")->click();
    auto *pill = control<QPushButton>(window, "updatePill");
    ASSERT_TRUE(waitUntil([&] { return pill->text() == QStringLiteral("会话结束后更新"); }));

    QString appliedUpdater;
    ashdesk::MainWindowTestAccess::setUpdateApplyLauncher(window, [&](const QString &prog, const QStringList &, bool) {
        appliedUpdater = prog;
        return true;
    });
    pill->click();
    auto *conflictDlg = control<QWidget>(window, "updateConflictDialog");
    ASSERT_FALSE(conflictDlg->isHidden());
    control<QPushButton>(*conflictDlg, "disconnectUpdateBtn")->click();

    QByteArray pipeBytes;
    ASSERT_TRUE(waitUntil([&] {
        pipeBytes += pipe->readAll();
        return pipeBytes.contains("disconnect\n") && !client->busy() && !window.isVisible();
    }));
    EXPECT_TRUE(appliedUpdater.contains(u'\\')) << appliedUpdater.toStdString();
#endif
}

TEST(DesktopUpdate, PostUpdateToastShowsForEightSecondsAndOpensReleaseTag) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    settings.setValue(QStringLiteral("update/pendingFromVersion"), QStringLiteral("0.0.9"));
    settings.setValue(QStringLiteral("update/pendingTargetVersion"), QStringLiteral(ASHDESK_VERSION_STRING));

    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    QUrl openedUrl;
    ashdesk::MainWindowTestAccess::setExternalUrlOpener(window, [&](const QUrl &url) { openedUrl = url; });
    window.show();
    QTest::qWait(20);

    auto *toast = control<QWidget>(window, "updateToast");
    EXPECT_FALSE(toast->isHidden());
    EXPECT_EQ(control<QLabel>(*toast, "updateToastText")->text(),
              QStringLiteral("已更新到 %1").arg(QStringLiteral(ASHDESK_VERSION_STRING)));
    EXPECT_TRUE(ashdesk::MainWindowTestAccess::updateToastTimerActive(window));
    EXPECT_EQ(ashdesk::MainWindowTestAccess::updateToastTimerInterval(window), 8000);

    control<QPushButton>(*toast, "updateToastNotes")->click();
    EXPECT_EQ(openedUrl.toString(),
              QStringLiteral("https://github.com/mrQzs/AshDesk/releases/tag/v%1").arg(QStringLiteral(ASHDESK_VERSION_STRING)));

    control<QPushButton>(*toast, "updateToastClose")->click();
    EXPECT_TRUE(toast->isHidden());
    EXPECT_FALSE(ashdesk::MainWindowTestAccess::updateToastTimerActive(window));
    window.close();

    // P-H601-1 = B：未随包提供更新器（macOS/Linux 或无核心环境）时隐藏自动更新开关并跳转发布页
    QTemporaryDir emptyDir;
    QSettings noUpdaterSettings(emptyDir.filePath("empty.ini"), QSettings::IniFormat);
    ashdesk::MainWindow noUpdaterWindow(noUpdaterSettings, emptyDir.path(), emptyDir.filePath("data"));
    QUrl fallbackUrl;
    ashdesk::MainWindowTestAccess::setExternalUrlOpener(noUpdaterWindow, [&](const QUrl &url) { fallbackUrl = url; });
    noUpdaterWindow.show();
    control<QPushButton>(noUpdaterWindow, "nav2")->click();
    control<QPushButton>(noUpdaterWindow, "basicNav4")->click();
    EXPECT_TRUE(control<QCheckBox>(noUpdaterWindow, "autoCheckUpdateToggle")->isHidden());
    EXPECT_TRUE(control<QCheckBox>(noUpdaterWindow, "autoAfterSessionToggle")->isHidden());
    control<QPushButton>(noUpdaterWindow, "checkUpdateBtn")->click();
    EXPECT_EQ(fallbackUrl.toString(), QStringLiteral("https://github.com/mrQzs/AshDesk/releases/latest"));
    noUpdaterWindow.close();
}

// ---------------- Batch 9 D1-01 Steps 1-3: DeviceBook, DeviceCollectionView, ManageGroupsDialog ----------------

TEST(DeviceBookTest, NormalizesCodesEndpointsAndRejectsDecimalIpv4Confusion) {
    EXPECT_EQ(ashdesk::kSettingsVersion, 3);

    const auto spaced = ashdesk::normalizeDeviceKey(QStringLiteral(" 482 113 905 "), 44100);
    EXPECT_TRUE(spaced.valid);
    EXPECT_TRUE(spaced.isCode);
    EXPECT_EQ(spaced.key, QStringLiteral("482113905"));
    EXPECT_EQ(spaced.connectTarget, QStringLiteral("482113905"));

    const auto fullwidth = ashdesk::normalizeDeviceKey(QStringLiteral("４８２-１１３-９０５"), 44100);
    EXPECT_TRUE(fullwidth.valid);
    EXPECT_EQ(fullwidth.key, QStringLiteral("482113905"));

    const auto signaled = ashdesk::normalizeDeviceKey(QStringLiteral("482113905@5.253.17.21:44200"), 44100);
    EXPECT_TRUE(signaled.valid);
    EXPECT_TRUE(signaled.isCode);
    EXPECT_EQ(signaled.key, QStringLiteral("482113905"));

    // Must never allow non-9-digit integers or leading-zero codes to fall through into decimal IPv4
    EXPECT_FALSE(ashdesk::normalizeDeviceKey(QStringLiteral("12345"), 44100).valid);
    EXPECT_FALSE(ashdesk::normalizeDeviceKey(QStringLiteral("012345678"), 44100).valid);
    EXPECT_FALSE(ashdesk::normalizeDeviceKey(QStringLiteral("1234567890"), 44100).valid);

    const auto bareV6 = ashdesk::normalizeDeviceKey(QStringLiteral("2001:db8::1"), 44100);
    EXPECT_TRUE(bareV6.valid);
    EXPECT_FALSE(bareV6.isCode);
    EXPECT_EQ(bareV6.key, QStringLiteral("[2001:db8::1]:44100"));
    EXPECT_EQ(bareV6.connectTarget, QStringLiteral("[2001:db8::1]:44100"));

    const auto upperHost = ashdesk::normalizeDeviceKey(QStringLiteral("StudioHost.LOCAL"), 44100);
    EXPECT_TRUE(upperHost.valid);
    EXPECT_EQ(upperHost.key, QStringLiteral("studiohost.local:44100"));
}

TEST(DeviceBookTest, MergesLegacyRecentDevicesAndEnginePairedByRuleD4AndFallbackInbound) {
    QTemporaryDir dir;
    QSettings legacy(dir.filePath(QStringLiteral("legacy.ini")), QSettings::IniFormat);
    legacy.beginWriteArray(QStringLiteral("recent"), 2);
    legacy.setArrayIndex(0);
    legacy.setValue(QStringLiteral("address"), QStringLiteral("482 113 905"));
    legacy.setValue(QStringLiteral("alias"), QStringLiteral("办公机"));
    legacy.setValue(QStringLiteral("group"), QStringLiteral("公司"));
    legacy.setArrayIndex(1);
    legacy.setValue(QStringLiteral("address"), QStringLiteral("192.0.2.10:44100"));
    legacy.setValue(QStringLiteral("alias"), QString());
    legacy.setValue(QStringLiteral("group"), QString());
    legacy.endArray();

    legacy.beginWriteArray(QStringLiteral("devices"), 2);
    legacy.setArrayIndex(0);
    legacy.setValue(QStringLiteral("name"), QStringLiteral("Workstation"));
    legacy.setValue(QStringLiteral("address"), QStringLiteral("482113905"));
    legacy.setArrayIndex(1);
    legacy.setValue(QStringLiteral("name"), QStringLiteral("NAS"));
    legacy.setValue(QStringLiteral("address"), QStringLiteral("192.0.2.20:44100"));
    legacy.endArray();
    legacy.sync();

    ashdesk::DeviceBook book;
    book.migrateFromLegacy(legacy, 44100, 1762000100);
    EXPECT_EQ(book.records().size(), 3);

    const auto *office = book.findByKey(QStringLiteral("482113905"));
    ASSERT_NE(office, nullptr);
    EXPECT_TRUE(office->favorite);
    EXPECT_TRUE(office->addedManually);
    EXPECT_EQ(office->customName, QStringLiteral("办公机"));
    EXPECT_EQ(office->group, QStringLiteral("公司"));
    EXPECT_GT(office->lastConnectedAt, 0);

    const auto *nas = book.findByKey(QStringLiteral("192.0.2.20:44100"));
    ASSERT_NE(nas, nullptr);
    EXPECT_TRUE(nas->favorite);
    EXPECT_EQ(nas->customName, QStringLiteral("NAS"));
    EXPECT_TRUE(nas->group.isEmpty());

    // Apply engine devices: one matches 9-digit engineName, one is pure inbound phone/Mac
    const QString officeDevId = QStringLiteral("00112233445566778899aabbccddeeff");
    const QString phoneDevId = QStringLiteral("ffeeddccbbaa99887766554433221100");
    book.applyEnginePaired({
        ashdesk::PairedState{officeDevId, QStringLiteral("482113905"), 0x03u, 1762000000, false, 0, false},
        ashdesk::PairedState{phoneDevId, QStringLiteral("Phone"), 0x01u, 1762500000, true, 0, false},
    });
    EXPECT_EQ(book.records().size(), 4);
    office = book.findByKey(QStringLiteral("482113905"));
    ASSERT_NE(office, nullptr);
    ASSERT_TRUE(office->paired.has_value());
    EXPECT_EQ(office->pairedId, officeDevId);
    EXPECT_EQ(office->paired->permsMask, 0x03u);

    const auto *phone = book.findByKey(QStringLiteral("dev:") + phoneDevId);
    ASSERT_NE(phone, nullptr);
    EXPECT_TRUE(phone->isInboundOnly());
    EXPECT_TRUE(phone->connectTarget.isEmpty());
    EXPECT_EQ(phone->displayName(), QStringLiteral("Phone"));

    // Ambiguous remoteName must not bind heuristically; falls back safely to dev:<32hex>
    book.upsertManual(QStringLiteral("198.51.100.1:44100"), 44100, QStringLiteral("Dup1"), {});
    book.upsertManual(QStringLiteral("198.51.100.2:44100"), 44100, QStringLiteral("Dup2"), {});
    book.updateOnlineState(QStringLiteral("198.51.100.1:44100"), true, QStringLiteral("SharedHost"), 1762500100);
    book.updateOnlineState(QStringLiteral("198.51.100.2:44100"), true, QStringLiteral("SharedHost"), 1762500100);
    const QString ambigId = QStringLiteral("11112222333344445555666677778888");
    book.applyEnginePaired({
        ashdesk::PairedState{officeDevId, QStringLiteral("482113905"), 0x03u, 1762000000, false, 0, false},
        ashdesk::PairedState{ambigId, QStringLiteral("SharedHost"), 0x01u, 1762500200, false, 0, false},
    });
    EXPECT_FALSE(book.findByKey(QStringLiteral("198.51.100.1:44100"))->isPaired());
    EXPECT_FALSE(book.findByKey(QStringLiteral("198.51.100.2:44100"))->isPaired());
    EXPECT_NE(book.findByKey(QStringLiteral("dev:") + ambigId), nullptr);
    // Ephemeral unstarred phone entry disappeared once unpaired
    EXPECT_EQ(book.findByKey(QStringLiteral("dev:") + phoneDevId), nullptr);
}

TEST(DeviceBookTest, BackupRestoresWhenPrimaryIsInterruptedAndTransientRecentCapsAtTwelve) {
    QTemporaryDir dir;
    QSettings settings(dir.filePath(QStringLiteral("book.ini")), QSettings::IniFormat);

    // Simulate interrupted primary array write where deviceBook is empty but deviceBookBackup has 2 devices
    settings.beginWriteArray(QStringLiteral("deviceBookBackup"), 2);
    settings.setArrayIndex(0);
    settings.setValue(QStringLiteral("key"), QStringLiteral("482113905"));
    settings.setValue(QStringLiteral("connectTarget"), QStringLiteral("482113905"));
    settings.setValue(QStringLiteral("customName"), QStringLiteral("Studio"));
    settings.setValue(QStringLiteral("group"), QStringLiteral("公司"));
    settings.setValue(QStringLiteral("favorite"), true);
    settings.setValue(QStringLiteral("macAddress"), QStringLiteral("AA:BB:CC:DD:EE:01"));
    settings.setValue(QStringLiteral("peerWakeAllowed"), true);
    settings.setArrayIndex(1);
    settings.setValue(QStringLiteral("key"), QStringLiteral("192.0.2.50:44100"));
    settings.setValue(QStringLiteral("connectTarget"), QStringLiteral("192.0.2.50:44100"));
    settings.setValue(QStringLiteral("addedManually"), true);
    settings.endArray();
    settings.sync();

    ashdesk::DeviceBook book;
    EXPECT_TRUE(book.load(settings));
    EXPECT_EQ(book.records().size(), 2);
    ASSERT_NE(book.findByKey(QStringLiteral("482113905")), nullptr);
    EXPECT_EQ(book.findByKey(QStringLiteral("482113905"))->macAddress, QStringLiteral("AA:BB:CC:DD:EE:01"));
    EXPECT_TRUE(book.findByKey(QStringLiteral("482113905"))->peerWakeAllowed);
    EXPECT_TRUE(book.groups().contains(QStringLiteral("公司")));

    // Save cleans backup keys cleanly
    QString err;
    EXPECT_TRUE(book.save(settings, &err)) << err.toStdString();
    EXPECT_EQ(settings.beginReadArray(QStringLiteral("deviceBookBackup")), 0);
    settings.endArray();

    // Add 20 pure transient connections: starred/manual devices remain intact and transient recent caps at 12
    for (int i = 1; i <= 20; ++i) {
        const QString addr = QStringLiteral("192.0.2.%1:44100").arg(100 + i);
        book.rememberConnect(addr, 44100, 1762600000 + i);
    }
    EXPECT_NE(book.findByKey(QStringLiteral("482113905")), nullptr);
    EXPECT_NE(book.findByKey(QStringLiteral("192.0.2.50:44100")), nullptr);
    // Oldest 8 transient records (101..108) evicted; newest 12 (109..120) retained
    EXPECT_EQ(book.findByKey(QStringLiteral("192.0.2.101:44100")), nullptr);
    EXPECT_EQ(book.findByKey(QStringLiteral("192.0.2.108:44100")), nullptr);
    EXPECT_NE(book.findByKey(QStringLiteral("192.0.2.109:44100")), nullptr);
    EXPECT_NE(book.findByKey(QStringLiteral("192.0.2.120:44100")), nullptr);

    // Search ignores whitespace and hyphens, HomeRecent sorts descending with no group headers
    const auto searchHits = book.query(ashdesk::BookTab::DevicesAll, {}, QStringLiteral("482113"));
    ASSERT_EQ(searchHits.size(), 1);
    EXPECT_EQ(searchHits.front().key, QStringLiteral("482113905"));

    const auto recent = book.query(ashdesk::BookTab::HomeRecent);
    ASSERT_EQ(recent.size(), 12);
    EXPECT_EQ(recent.front().key, QStringLiteral("192.0.2.120:44100"));
    EXPECT_EQ(recent.back().key, QStringLiteral("192.0.2.109:44100"));
}

TEST(DeviceBookTest, ValidatesGroupsEnforcesMaxLengthReservedNameAndAtomicRenameDelete) {
    ashdesk::DeviceBook book;
    EXPECT_TRUE(book.validateGroupName(QStringLiteral("   ")).empty);
    EXPECT_FALSE(book.validateGroupName(QStringLiteral("未分组")).valid);
    EXPECT_FALSE(book.validateGroupName(QStringLiteral("  Ungrouped ")).valid);
    EXPECT_FALSE(book.validateGroupName(QString(21, u'a')).valid);

    EXPECT_TRUE(book.addGroup(QStringLiteral("公司")));
    EXPECT_TRUE(book.addGroup(QStringLiteral("家里")));
    EXPECT_FALSE(book.addGroup(QStringLiteral("公司")));

    book.upsertManual(QStringLiteral("482113905"), 44100, QStringLiteral("OfficePC"), QStringLiteral("公司"));
    EXPECT_EQ(book.groupMemberCount(QStringLiteral("公司")), 1);

    ashdesk::GroupFilterState filter{ashdesk::GroupFilterState::Kind::Named, QStringLiteral("公司")};
    QObject::connect(&book, &ashdesk::DeviceBook::groupRenamed,
                     [&](const QString &oldName, const QString &newName) { filter.onGroupRenamed(oldName, newName); });
    QObject::connect(&book, &ashdesk::DeviceBook::groupDeleted,
                     [&](const QString &deletedName) { filter.onGroupDeleted(deletedName); });

    EXPECT_TRUE(book.renameGroup(QStringLiteral("公司"), QStringLiteral("研发部")));
    EXPECT_EQ(filter.groupName, QStringLiteral("研发部"));
    EXPECT_EQ(book.findByKey(QStringLiteral("482113905"))->group, QStringLiteral("研发部"));

    EXPECT_TRUE(book.deleteGroup(QStringLiteral("研发部")));
    EXPECT_TRUE(filter.isAll());
    EXPECT_TRUE(book.findByKey(QStringLiteral("482113905"))->group.isEmpty());
}

TEST(DeviceBookTest, PairedRevokeGuardFailsFastWhenServiceAgentZeroAndEnforcesTimeoutAndFailClosed) {
    EXPECT_EQ(ashdesk::kRevokeTimeoutMs, 10000);

    ashdesk::DeviceBook book;
    const QString devId = QStringLiteral("00112233445566778899aabbccddeeff");
    book.upsertManual(QStringLiteral("482113905"), 44100, QStringLiteral("Office"), {});
    book.applyEnginePaired({ashdesk::PairedState{devId, QStringLiteral("482113905"), 0x0Fu, 1762000000, false, 0, false}});

    bool attached = true;
    QString agent = QStringLiteral("0");
    bool hostBusy = true;
    QStringList sentCommands;

    ashdesk::PairedRevokeGuard guard(
        &book,
        ashdesk::PairedRevokeGuard::Transport{
            [&] { return attached; },
            [&] { return agent; },
            [&] { return hostBusy; },
            [&](const QString &cmd) {
                sentCommands << cmd;
                return true;
            },
            nullptr,
        });

    // 1. Service agent == "0": fail immediately without sending dropped pipe command
    bool doneOk = true;
    QString doneCode;
    guard.revokePairedAsync(QStringLiteral("482113905"), devId, true,
                            [&](bool ok, const QString &code, const QString &) {
                                doneOk = ok;
                                doneCode = code;
                            });
    EXPECT_FALSE(doneOk);
    EXPECT_EQ(doneCode, QStringLiteral("starting"));
    EXPECT_TRUE(sentCommands.isEmpty());
    EXPECT_TRUE(book.containsKey(QStringLiteral("482113905")));

    // 2. Service agent ready, but no reply arrives within timeout: fail-closed & unlock row
    agent = QStringLiteral("4321");
    QList<bool> busyEvents;
    QObject::connect(&guard, &ashdesk::PairedRevokeGuard::pendingChanged,
                     [&](const QString &, bool busy) { busyEvents.append(busy); });
    bool timedOutCallbackCalled = false;
    guard.revokePairedAsync(
        QStringLiteral("482113905"), devId, true,
        [&](bool ok, const QString &code, const QString &) {
            timedOutCallbackCalled = true;
            doneOk = ok;
            doneCode = code;
        },
        25);
    EXPECT_TRUE(guard.isRevoking(devId));
    EXPECT_EQ(sentCommands.size(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(timedOutCallbackCalled, 1000);
    EXPECT_FALSE(doneOk);
    EXPECT_EQ(doneCode, QStringLiteral("timeout"));
    EXPECT_FALSE(guard.isRevoking(devId));
    EXPECT_EQ(busyEvents, (QList<bool>{true, false}));
    EXPECT_TRUE(book.containsKey(QStringLiteral("482113905")));

    // 3. error=store: fail-closed preserves record
    doneCode.clear();
    guard.revokePairedAsync(QStringLiteral("482113905"), devId, true,
                            [&](bool ok, const QString &code, const QString &) {
                                doneOk = ok;
                                doneCode = code;
                            });
    guard.onHostRevokedReply(devId, false, QStringLiteral("store"));
    EXPECT_FALSE(doneOk);
    EXPECT_EQ(doneCode, QStringLiteral("store"));
    EXPECT_TRUE(book.containsKey(QStringLiteral("482113905")));

    // 4. Real hosts emit an 8-char id= prefix on @ui revoked: match prefix and commit removal on ok=1
    guard.revokePairedAsync(QStringLiteral("482113905"), devId, true,
                            [&](bool ok, const QString &code, const QString &) {
                                doneOk = ok;
                                doneCode = code;
                            });
    guard.onHostRevokedReply(devId.left(8), true, {});
    EXPECT_TRUE(doneOk);
    EXPECT_FALSE(book.containsKey(QStringLiteral("482113905")));

    // 5. Offline runHostTool path: exitCode == 0 accompanied by error=store must STILL fail closed
    const QString offlineKey = book.upsertManual(QStringLiteral("192.0.2.88:44100"), 44100, QStringLiteral("OfflineBox"), {});
    const QString offlineDevId = QStringLiteral("abcdef0123456789abcdef0123456789");
    book.bindPairedId(offlineKey, offlineDevId);
    book.applyEnginePaired({ashdesk::PairedState{offlineDevId, QStringLiteral("OfflineBox"), 0x01u, 1762000100, false, 0, false}});
    attached = false;
    hostBusy = false;
    ashdesk::PairedRevokeGuard offlineGuard(
        &book,
        ashdesk::PairedRevokeGuard::Transport{
            [&] { return false; },
            [&] { return QString(); },
            [&] { return false; },
            nullptr,
            [&](const QStringList &, std::function<void(int, const QString &)> done) {
                done(0, QStringLiteral("store"));
            },
        });
    doneOk = true;
    doneCode.clear();
    offlineGuard.revokePairedAsync(offlineKey, offlineDevId, true,
                                   [&](bool ok, const QString &code, const QString &) {
                                       doneOk = ok;
                                       doneCode = code;
                                   });
    EXPECT_FALSE(doneOk);
    EXPECT_EQ(doneCode, QStringLiteral("store"));
    EXPECT_TRUE(book.containsKey(offlineKey));
}

TEST(DeviceBookTest, AddFromLanPrefersNineDigitCodeFallsBackToEndpointAndLeavesCustomNameEmpty) {
    ashdesk::DeviceBook book;
    const QString codeKey = book.addFromLan(QStringLiteral("615 309 274"), QStringLiteral("192.168.1.41:44100"),
                                            QStringLiteral("小米笔记本"), 44100);
    EXPECT_EQ(codeKey, QStringLiteral("615309274"));
    const ashdesk::DeviceRecord *byCode = book.findByKey(codeKey);
    ASSERT_NE(byCode, nullptr);
    EXPECT_TRUE(byCode->addedManually);
    EXPECT_TRUE(byCode->customName.isEmpty());
    EXPECT_EQ(byCode->remoteName, QStringLiteral("小米笔记本"));
    EXPECT_EQ(byCode->displayName(), QStringLiteral("小米笔记本"));
    EXPECT_EQ(byCode->connectTarget, QStringLiteral("615309274"));

    const QString ipKey = book.addFromLan(QString(), QStringLiteral("192.168.1.55:44200"),
                                          QStringLiteral("NAS-BOX"), 44100);
    EXPECT_EQ(ipKey, QStringLiteral("192.168.1.55:44200"));
    const ashdesk::DeviceRecord *byIp = book.findByKey(ipKey);
    ASSERT_NE(byIp, nullptr);
    EXPECT_TRUE(byIp->addedManually);
    EXPECT_TRUE(byIp->customName.isEmpty());
    EXPECT_EQ(byIp->remoteName, QStringLiteral("NAS-BOX"));

    // Updating an existing named entry from LAN keeps customName intact while refreshing remoteName.
    book.renameAndGroup(codeKey, QStringLiteral("我的笔记本"), QStringLiteral("常用"));
    book.addFromLan(QStringLiteral("615309274"), QStringLiteral("192.168.1.99:44100"),
                    QStringLiteral("小米笔记本 Pro"), 44100);
    const ashdesk::DeviceRecord *updated = book.findByKey(codeKey);
    ASSERT_NE(updated, nullptr);
    EXPECT_EQ(updated->customName, QStringLiteral("我的笔记本"));
    EXPECT_EQ(updated->remoteName, QStringLiteral("小米笔记本 Pro"));
}

TEST(LanDiscoveryControllerTest, ParsesLanMessagesFiltersSelfByCodeAndLocalIp) {
    ashdesk::CoreMessage fullMsg;
    fullMsg.topic = QStringLiteral("lan");
    fullMsg.values.insert(QStringLiteral("ip"), QStringLiteral("192.168.1.41"));
    fullMsg.values.insert(QStringLiteral("port"), QStringLiteral("44100"));
    fullMsg.values.insert(QStringLiteral("code"), QStringLiteral("615309274"));
    fullMsg.values.insert(QStringLiteral("name"), QStringLiteral("小米笔记本"));
    fullMsg.values.insert(QStringLiteral("busy"), QStringLiteral("1"));
    fullMsg.values.insert(QStringLiteral("closed"), QStringLiteral("0"));
    const std::optional<ashdesk::LanDevice> parsed = ashdesk::LanDiscoveryController::parseMessage(fullMsg, 44100);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->ip, QStringLiteral("192.168.1.41"));
    EXPECT_EQ(parsed->port, 44100);
    EXPECT_EQ(parsed->code, QStringLiteral("615309274"));
    EXPECT_EQ(parsed->name, QStringLiteral("小米笔记本"));
    EXPECT_TRUE(parsed->busy);
    EXPECT_FALSE(parsed->closed);
    EXPECT_EQ(parsed->preferredBookKey(), QStringLiteral("615309274"));
    EXPECT_EQ(parsed->displaySubtitle(44100), QStringLiteral("192.168.1.41"));
    EXPECT_EQ(parsed->displaySubtitle(44200), QStringLiteral("192.168.1.41:44100"));

    const FakeCores cores;
    cores.write("lan-list.txt",
                "@ui lan ip=10.10.0.5 port=44100 code=999111222 name=SELF-BY-IP busy=0 closed=0\n"
                "@ui lan ip=192.168.1.88 port=44100 code=123456789 name=SELF-BY-CODE busy=0 closed=0\n"
                "@ui lan ip=192.168.1.41 port=44100 code=615309274 name=REMOTE-PC busy=0 closed=0\n");

    const QFileInfo self(QCoreApplication::applicationFilePath());
    const QString suffix = self.suffix().isEmpty() ? QString() : '.' + self.suffix();
    ashdesk::LanDiscoveryController controller;
    controller.configure(cores.directory.filePath(QStringLiteral("adrd_client") + suffix), 44100);
    controller.setLocalIdentity(QStringLiteral("123456789"), 44100, {QHostAddress(QStringLiteral("10.10.0.5"))});
    controller.setActive(true);
    ASSERT_TRUE(waitUntil([&] { return controller.hasCompletedScan(); }));
    ASSERT_EQ(controller.devices().size(), 1);
    EXPECT_EQ(controller.devices().first().code, QStringLiteral("615309274"));
    EXPECT_EQ(controller.devices().first().name, QStringLiteral("REMOTE-PC"));
    controller.stopImmediately();
}

TEST(DeviceCollectionViewTest, NarrowWindow640x480HidesThumbsAndPermsWithZeroHorizontalScrollbar) {
    ashdesk::DeviceBook book;
    const QString officeKey = book.upsertManual(QStringLiteral("482113905"), 44100,
                                                QStringLiteral("Very Long Remote Workstation Name For Narrow Test"),
                                                QStringLiteral("公司"));
    const QString devId = QStringLiteral("00112233445566778899aabbccddeeff");
    book.applyEnginePaired({ashdesk::PairedState{devId, QStringLiteral("482113905"), 0x0Du, 1762000000, false, 0, false}});
    const QString inboundKey = QStringLiteral("dev:ffeeddccbbaa99887766554433221100");
    book.applyEnginePaired({
        ashdesk::PairedState{devId, QStringLiteral("482113905"), 0x0Du, 1762000000, false, 0, false},
        ashdesk::PairedState{QStringLiteral("ffeeddccbbaa99887766554433221100"), QStringLiteral("iPhone"), 0x01u, 1762500000, true, 0, false},
    });

    QList<ashdesk::DeviceCollectionView::DeviceItem> items;
    for (const ashdesk::DeviceRecord &rec : book.records()) {
        ashdesk::DeviceCollectionView::DeviceItem vm;
        vm.record = rec;
        vm.onlineState = ashdesk::DeviceCollectionView::OnlineState::Online;
        vm.showTrustLine = rec.isPaired();
        vm.trustText = rec.isPaired() ? QStringLiteral("永不过期") : QString();
        items.append(vm);
    }

    ashdesk::DeviceCollectionView view(ashdesk::DeviceCollectionView::Mode::FullDevices);
    view.resize(960, 600);
    view.setItems(items, QStringLiteral("列表里还没有设备"));
    view.show();
    QTest::qWait(20);

    // Wide mode shows perm button & thumb, inbound device has no Connect button but keeps More menu
    EXPECT_NE(view.permButton(officeKey), nullptr);
    EXPECT_NE(view.connectButton(officeKey), nullptr);
    EXPECT_EQ(view.connectButton(inboundKey), nullptr);
    EXPECT_NE(view.moreButton(inboundKey), nullptr);

    // Narrow 640x480 mode: auto hides thumbs & perm summary and keeps horizontal scrollbar maximum == 0 in List & Cards
    view.resize(640, 480);
    QTest::qWait(20);
    EXPECT_TRUE(view.isNarrowMode());
    EXPECT_EQ(view.permButton(officeKey), nullptr);
    EXPECT_EQ(view.scrollArea()->horizontalScrollBar()->maximum(), 0);

    view.setViewMode(ashdesk::DeviceCollectionView::ViewMode::Cards);
    QTest::qWait(20);
    EXPECT_EQ(view.connectButton(inboundKey), nullptr);
    EXPECT_NE(view.moreButton(inboundKey), nullptr);
    EXPECT_EQ(view.scrollArea()->horizontalScrollBar()->maximum(), 0);
    view.close();
}

TEST(ManageGroupsDialogTest, InlineCreateRenameValidationAndDeleteConfirmationUpdateBookAndFilter) {
    ashdesk::DeviceBook book;
    book.upsertManual(QStringLiteral("482113905"), 44100, QStringLiteral("Office"), {});
    ashdesk::GroupFilterState activeFilter;
    QObject::connect(&book, &ashdesk::DeviceBook::groupRenamed,
                     [&](const QString &o, const QString &n) { activeFilter.onGroupRenamed(o, n); });
    QObject::connect(&book, &ashdesk::DeviceBook::groupDeleted,
                     [&](const QString &d) { activeFilter.onGroupDeleted(d); });

    ashdesk::ManageGroupsDialog dlg(&book);
    dlg.resize(420, 380);
    dlg.show();
    QTest::qWait(20);

    // Initially empty
    EXPECT_FALSE(control<QLabel>(dlg, "manageGroupsEmpty")->isHidden());
    EXPECT_EQ(control<QLabel>(dlg, "manageGroupsEmpty")->text(), QStringLiteral("还没有分组"));

    // Create group "公司" (maxLength 20 enforced)
    auto *newBtn = control<QPushButton>(dlg, "newGroupBtn");
    newBtn->click();
    EXPECT_TRUE(dlg.isEditing());
    EXPECT_FALSE(newBtn->isEnabled());
    auto *input = control<QLineEdit>(dlg, "groupEditInput");
    EXPECT_EQ(input->maxLength(), 20);
    input->setText(QStringLiteral("公司"));
    control<QPushButton>(dlg, "groupEditSaveBtn")->click();
    EXPECT_FALSE(dlg.isEditing());
    EXPECT_EQ(book.groups(), QStringList{QStringLiteral("公司")});

    // Rejects reserved "未分组" and duplicate "公司"
    newBtn->click();
    input = control<QLineEdit>(dlg, "groupEditInput");
    auto *saveBtn = control<QPushButton>(dlg, "groupEditSaveBtn");
    auto *errLbl = control<QLabel>(dlg, "groupEditError");
    input->setText(QStringLiteral("未分组"));
    EXPECT_FALSE(saveBtn->isEnabled());
    EXPECT_EQ(errLbl->text(), QStringLiteral("「未分组」不能用作分组名"));

    input->setText(QStringLiteral("公司"));
    EXPECT_FALSE(saveBtn->isEnabled());
    EXPECT_EQ(errLbl->text(), QStringLiteral("已经有叫「公司」的分组了"));
    control<QPushButton>(dlg, "groupEditCancelBtn")->click();

    // Assign a device, select active filter = "公司", rename -> "研发部"
    book.renameAndGroup(QStringLiteral("482113905"), QStringLiteral("Office"), QStringLiteral("公司"));
    activeFilter = {ashdesk::GroupFilterState::Kind::Named, QStringLiteral("公司")};
    control<QPushButton>(dlg, "groupRenameBtn-0")->click();
    EXPECT_FALSE(newBtn->isEnabled());
    control<QLineEdit>(dlg, "groupEditInput")->setText(QStringLiteral("研发部"));
    control<QPushButton>(dlg, "groupEditSaveBtn")->click();
    EXPECT_EQ(activeFilter.groupName, QStringLiteral("研发部"));
    EXPECT_EQ(book.findByKey(QStringLiteral("482113905"))->group, QStringLiteral("研发部"));

    // Delete group: shows member count and resets active filter on confirm
    control<QPushButton>(dlg, "groupDeleteBtn-0")->click();
    EXPECT_TRUE(dlg.isConfirmingDelete());
    EXPECT_EQ(control<QLabel>(dlg, "confirmDangerTitle")->text(), QStringLiteral("删除分组「研发部」？"));
    EXPECT_EQ(control<QLabel>(dlg, "confirmDangerBody")->text(), QStringLiteral("里面的 1 台设备会回到「未分组」。"));
    control<QPushButton>(dlg, "confirmDangerConfirmBtn")->click();
    EXPECT_FALSE(dlg.isConfirmingDelete());
    EXPECT_TRUE(book.groups().isEmpty());
    EXPECT_TRUE(book.findByKey(QStringLiteral("482113905"))->group.isEmpty());
    EXPECT_TRUE(activeFilter.isAll());
    dlg.close();
}

TEST(DesktopDeviceBook, UpgradesLegacyV2IniToV3OnMainWindowLaunch) {
    QTemporaryDir dir;
    const QString iniPath = dir.filePath(QStringLiteral("desktop.ini"));
    {
        QSettings v2(iniPath, QSettings::IniFormat);
        v2.setValue(QStringLiteral("meta/version"), 2);
        v2.beginWriteArray(QStringLiteral("recent"), 2);
        v2.setArrayIndex(0);
        v2.setValue(QStringLiteral("address"), QStringLiteral("482 113 905"));
        v2.setValue(QStringLiteral("alias"), QStringLiteral("办公机"));
        v2.setValue(QStringLiteral("group"), QStringLiteral("公司"));
        v2.setArrayIndex(1);
        v2.setValue(QStringLiteral("address"), QStringLiteral("192.0.2.30:44100"));
        v2.setValue(QStringLiteral("alias"), QString());
        v2.setValue(QStringLiteral("group"), QString());
        v2.endArray();
        v2.beginWriteArray(QStringLiteral("devices"), 1);
        v2.setArrayIndex(0);
        v2.setValue(QStringLiteral("name"), QStringLiteral("Workstation"));
        v2.setValue(QStringLiteral("address"), QStringLiteral("482113905"));
        v2.endArray();
        v2.sync();
    }

    ASSERT_TRUE(ashdesk::prepareSettings(iniPath).isEmpty());
    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, dir.path());
    window.show();

    EXPECT_EQ(settings.value(QStringLiteral("meta/version")).toInt(), ashdesk::kSettingsVersion);
    EXPECT_FALSE(settings.contains(QStringLiteral("recent/size")));
    EXPECT_FALSE(settings.contains(QStringLiteral("devices/size")));

    auto *home = control<ashdesk::DeviceCollectionView>(window, "homeDevices");
    auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    EXPECT_EQ(home->itemCount(), 2);
    EXPECT_EQ(all->itemCount(), 2);
    EXPECT_EQ(control<QLabel>(*home, "deviceName-482113905")->text(), QStringLiteral("办公机"));
    EXPECT_TRUE(home->starButton(QStringLiteral("482113905"))->isChecked());
    window.close();
}

TEST(DesktopDeviceBook, HomeAndDevicesSyncFavoritesViewModeAndSearch) {
    QTemporaryDir dir;
    const QString iniPath = dir.filePath(QStringLiteral("desktop.ini"));
    {
        QSettings settings(iniPath, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, dir.path());
        window.show();
        auto *home = control<ashdesk::DeviceCollectionView>(window, "homeDevices");
        auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");

        // 空态文案
        EXPECT_EQ(control<QLabel>(*home, "collectionEmpty")->text(),
                  QStringLiteral("还没有最近连接的设备，在上方输入设备码即可连接"));
        control<QPushButton>(window, "homeTabFav")->click();
        EXPECT_EQ(control<QLabel>(*home, "collectionEmpty")->text(),
                  QStringLiteral("还没有收藏的设备，在设备列表点击星标即可收藏"));
        control<QPushButton>(window, "homeTabRecent")->click();

        // 添加两台设备后切到全部设备、收藏、首页视图同步
        control<QPushButton>(window, "nav1")->click();
        addDevice(window, QStringLiteral("Studio Mac"), QStringLiteral("482 113 905"));
        addDevice(window, QStringLiteral("NAS"), QStringLiteral("192.0.2.50:44100"));
        ASSERT_EQ(all->itemCount(), 2);

        // 收藏一台并在「收藏」标签页与首页「收藏」实时同步
        all->starButton(QStringLiteral("482113905"))->click();
        control<QPushButton>(window, "devTabFav")->click();
        EXPECT_EQ(all->itemCount(), 1);
        EXPECT_NE(all->rowWidget(QStringLiteral("482113905")), nullptr);

        control<QPushButton>(window, "allDevicesLink"); // ensure exists
        control<QPushButton>(window, "nav0")->click();
        control<QPushButton>(window, "homeTabFav")->click();
        EXPECT_EQ(home->itemCount(), 1);
        EXPECT_NE(home->rowWidget(QStringLiteral("482113905")), nullptr);

        // 切换卡片视图：两端同步并落盘 ui/deviceView=1
        control<QPushButton>(window, "homeViewGrid")->click();
        EXPECT_EQ(home->viewMode(), ashdesk::DeviceCollectionView::ViewMode::Cards);
        EXPECT_EQ(all->viewMode(), ashdesk::DeviceCollectionView::ViewMode::Cards);
        EXPECT_TRUE(control<QPushButton>(window, "devViewGrid")->isChecked());
        EXPECT_EQ(settings.value(QStringLiteral("ui/deviceView")).toInt(), 1);

        // 搜索忽略空格和连字符；无命中显示“没有匹配的设备”
        control<QPushButton>(window, "nav1")->click();
        control<QPushButton>(window, "devTabAll")->click();
        control<QLineEdit>(window, "devSearch")->setText(QStringLiteral("482-113 905"));
        EXPECT_EQ(all->itemCount(), 1);
        control<QLineEdit>(window, "devSearch")->setText(QStringLiteral("nonexistent-device"));
        EXPECT_EQ(all->itemCount(), 0);
        EXPECT_EQ(control<QLabel>(*all, "collectionEmpty")->text(), QStringLiteral("没有匹配的设备"));
        window.close();
    }

    // 重开窗口保持卡片视图模式
    QSettings restored(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow reopened(restored, dir.path());
    EXPECT_EQ(control<ashdesk::DeviceCollectionView>(reopened, "homeDevices")->viewMode(),
              ashdesk::DeviceCollectionView::ViewMode::Cards);
    EXPECT_EQ(control<ashdesk::DeviceCollectionView>(reopened, "allDevices")->viewMode(),
              ashdesk::DeviceCollectionView::ViewMode::Cards);
}

TEST(DesktopDeviceBook, GroupFilterMenuAndManageGroupsDialogLifecycle) {
    QTemporaryDir dir;
    const QString iniPath = dir.filePath(QStringLiteral("desktop.ini"));
    {
        QSettings settings(iniPath, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, dir.path());
        window.show();
        control<QPushButton>(window, "nav1")->click();
        addDevice(window, QStringLiteral("Office PC"), QStringLiteral("482 113 905"));
        addDevice(window, QStringLiteral("Home Box"), QStringLiteral("192.0.2.88:44100"));

        auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
        // 先创建分组「公司」，再通过重命名弹窗将 Office PC 分配到分组「公司」
        ASSERT_TRUE(ashdesk::MainWindowTestAccess::deviceBook(window).addGroup(QStringLiteral("公司")));
        ASSERT_TRUE(triggerRowMenuItem(window, all->moreButton(QStringLiteral("482113905")), "rowMenuRenameBtn"));
        auto *renSheet = control<ashdesk::RenameDeviceSheet>(window, "renameDeviceSheet");
        auto *renCombo = control<QComboBox>(*renSheet, "renGroupCombo");
        const int idx = renCombo->findData(QStringLiteral("公司"));
        ASSERT_GE(idx, 0);
        renCombo->setCurrentIndex(idx);
        control<QPushButton>(*renSheet, "saveRenBtn")->click();

        // 打开分组筛选菜单，选「公司」仅筛出 Office PC
        control<QPushButton>(window, "groupFilterBtn")->click();
        auto *menu = window.findChild<ashdesk::GroupFilterMenu *>("groupFilterMenu");
        ASSERT_NE(menu, nullptr);
        ASSERT_TRUE(menu->isVisible());
        control<QPushButton>(*menu, "groupFilterOpt-0")->click();
        EXPECT_EQ(control<QPushButton>(window, "groupFilterBtn")->text(), QStringLiteral("公司"));
        EXPECT_EQ(all->itemCount(), 1);
        EXPECT_NE(all->rowWidget(QStringLiteral("482113905")), nullptr);

        // 通过分组菜单进入「管理分组」液态玻璃浮层，改名「公司」->「研发部」，筛选同步刷新
        control<QPushButton>(window, "groupFilterBtn")->click();
        control<QPushButton>(*menu, "groupFilterManageBtn")->click();
        EXPECT_TRUE(ashdesk::MainWindowTestAccess::manageGroupsVisible(window));
        auto *mgr = window.findChild<ashdesk::ManageGroupsDialog *>("manageGroupsDialog");
        ASSERT_NE(mgr, nullptr);
        control<QPushButton>(*mgr, "groupRenameBtn-0")->click();
        control<QLineEdit>(*mgr, "groupEditInput")->setText(QStringLiteral("研发部"));
        control<QPushButton>(*mgr, "groupEditSaveBtn")->click();
        EXPECT_EQ(control<QPushButton>(window, "groupFilterBtn")->text(), QStringLiteral("研发部"));
        EXPECT_EQ(all->itemCount(), 1);

        // 删除分组「研发部」并确认：记录退回「未分组」，筛选自动回到「全部分组」
        control<QPushButton>(*mgr, "groupDeleteBtn-0")->click();
        EXPECT_TRUE(mgr->isConfirmingDelete());
        control<QPushButton>(*mgr, "confirmDangerConfirmBtn")->click();
        control<QPushButton>(*mgr, "doneGroupsBtn")->click();
        EXPECT_FALSE(ashdesk::MainWindowTestAccess::manageGroupsVisible(window));
        EXPECT_EQ(control<QPushButton>(window, "groupFilterBtn")->text(), QStringLiteral("全部分组"));
        EXPECT_EQ(all->itemCount(), 2);

        // 在管理分组中新建空分组并筛选：空态显示“这个分组里没有设备”
        control<QPushButton>(window, "groupFilterBtn")->click();
        control<QPushButton>(*menu, "groupFilterManageBtn")->click();
        control<QPushButton>(*mgr, "newGroupBtn")->click();
        control<QLineEdit>(*mgr, "groupEditInput")->setText(QStringLiteral("空组"));
        control<QPushButton>(*mgr, "groupEditSaveBtn")->click();
        control<QPushButton>(*mgr, "doneGroupsBtn")->click();
        control<QPushButton>(window, "groupFilterBtn")->click();
        control<QPushButton>(*menu, "groupFilterOpt-0")->click();
        EXPECT_EQ(all->itemCount(), 0);
        EXPECT_EQ(control<QLabel>(*all, "collectionEmpty")->text(), QStringLiteral("这个分组里没有设备"));
        control<QPushButton>(window, "groupFilterBtn")->click();
        control<QPushButton>(*menu, "groupFilterManageBtn")->click();
        control<QPushButton>(*mgr, "groupDeleteBtn-0")->click();
        control<QPushButton>(*mgr, "confirmDangerConfirmBtn")->click();
        control<QPushButton>(*mgr, "doneGroupsBtn")->click();
        window.close();
    }

    QSettings reopenedSettings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow reopened(reopenedSettings, dir.path());
    const auto &book = ashdesk::MainWindowTestAccess::deviceBook(reopened);
    EXPECT_TRUE(book.groups().isEmpty());
    EXPECT_TRUE(book.findByKey(QStringLiteral("482113905"))->group.isEmpty());
}

TEST(DesktopDeviceBook, NarrowLayout760BreakpointAnd640NoOverflowAcrossAllTabsAndViews) {
    QTemporaryDir dir;
    QSettings settings(dir.filePath(QStringLiteral("desktop.ini")), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, dir.path());
    window.show();
    control<QPushButton>(window, "nav1")->click();
    addDevice(window, QStringLiteral("Long-Studio-Workstation-01"), QStringLiteral("482 113 905"));
    addDevice(window, QStringLiteral("Server-Backup-Rack-02"), QStringLiteral("192.0.2.99:44100"));
    auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    all->starButton(QStringLiteral("482113905"))->click();

    window.resize(640, 480);
    QTest::qWait(30);
    const auto pageHasOverflow = [&] {
        auto *scroll = qobject_cast<QScrollArea *>(control<QStackedWidget>(window, "pages")->currentWidget());
        return !scroll || scroll->horizontalScrollBar()->maximum() > 0;
    };

    // Home page: Recent & Favorites x List & Cards
    control<QPushButton>(window, "nav0")->click();
    for (const char *viewBtn : {"homeViewList", "homeViewGrid"}) {
        control<QPushButton>(window, viewBtn)->click();
        for (const char *tabBtn : {"homeTabRecent", "homeTabFav"}) {
            control<QPushButton>(window, tabBtn)->click();
            QTest::qWait(15);
            EXPECT_FALSE(pageHasOverflow()) << viewBtn << " " << tabBtn;
        }
    }

    // Devices page: All / Favorites / Paired / LAN x List & Cards
    control<QPushButton>(window, "nav1")->click();
    for (const char *viewBtn : {"devViewList", "devViewGrid"}) {
        control<QPushButton>(window, viewBtn)->click();
        for (const char *tabBtn : {"devTabAll", "devTabFav", "devTabPaired", "devTabLan"}) {
            control<QPushButton>(window, tabBtn)->click();
            QTest::qWait(15);
            EXPECT_FALSE(pageHasOverflow()) << viewBtn << " " << tabBtn;
        }
    }
    window.close();
}

TEST(AddTargetValidationTest, RecognisesNineDigitCodeFirstBlocksDecimalIpv4AndChecksIpv6PortsAndDuplicates) {
    ashdesk::DeviceBook book;
    book.upsertManual(QStringLiteral("987654321"), 44100, QStringLiteral("Existing Code"), {});
    book.upsertManual(QStringLiteral("10.0.0.5"), 44100, QStringLiteral("Existing Host"), {});

    // 1. Empty -> valid=false, error=""
    const auto emptyVal = ashdesk::validateAddDeviceTarget(QStringLiteral("   "), 44100, book);
    EXPECT_FALSE(emptyVal.valid);
    EXPECT_TRUE(emptyVal.error.isEmpty());

    // 2. 9-digit device code (spaced/unspaced/full-width) before decimal IPv4
    const auto codeVal = ashdesk::validateAddDeviceTarget(QStringLiteral("４８２-１１３ ９０５"), 44100, book);
    EXPECT_TRUE(codeVal.valid);
    EXPECT_TRUE(codeVal.isCode);
    EXPECT_EQ(codeVal.key, QStringLiteral("482113905"));
    EXPECT_EQ(codeVal.connectTarget, QStringLiteral("482113905"));
    EXPECT_EQ(codeVal.defaultName, QStringLiteral("482 113 905"));

    // 3. Invalid pure digit strings NEVER fall through to decimal IPv4
    for (const char *badDigits : {"12345", "012345678", "1234567890", "012 345 678"}) {
        const auto res = ashdesk::validateAddDeviceTarget(QString::fromLatin1(badDigits), 44100, book);
        EXPECT_FALSE(res.valid) << badDigits;
        EXPECT_TRUE(res.error.contains(QStringLiteral("设备代码是 9 位数字"))) << badDigits;
    }

    // 4. Bare IPv6, bracketed IPv6, rejected bracketed IPv4/host, rejected %zone
    const auto bareV6 = ashdesk::validateAddDeviceTarget(QStringLiteral("2001:db8::1"), 44100, book);
    EXPECT_TRUE(bareV6.valid);
    EXPECT_EQ(bareV6.key, QStringLiteral("[2001:db8::1]:44100"));
    EXPECT_EQ(bareV6.defaultName, QStringLiteral("2001:db8::1"));

    const auto portV6 = ashdesk::validateAddDeviceTarget(QStringLiteral("[2001:db8::1]:44200"), 44100, book);
    EXPECT_TRUE(portV6.valid);
    EXPECT_EQ(portV6.key, QStringLiteral("[2001:db8::1]:44200"));
    EXPECT_EQ(portV6.defaultName, QStringLiteral("[2001:db8::1]:44200"));

    for (const char *badAddr : {"2001:db8::1:44100", "[192.168.1.1]:44100", "[nas]:44100", "fe80::1%eth0", "[fe80::1%251]:44100"}) {
        const auto res = ashdesk::validateAddDeviceTarget(QString::fromLatin1(badAddr), 44100, book);
        EXPECT_FALSE(res.valid) << badAddr;
        EXPECT_TRUE(res.error.contains(QStringLiteral("IPv6 要带端口时加方括号"))) << badAddr;
    }

    // 5. Out-of-range ports
    for (const char *badPort : {"192.168.1.23:0", "192.168.1.23:70000", "[2001:db8::1]:0", "[2001:db8::1]:65536"}) {
        const auto res = ashdesk::validateAddDeviceTarget(QString::fromLatin1(badPort), 44100, book);
        EXPECT_FALSE(res.valid) << badPort;
        EXPECT_EQ(res.error, QStringLiteral("端口要在 1～65535 之间")) << badPort;
    }

    // 6. Duplicate detection
    const auto dupCode = ashdesk::validateAddDeviceTarget(QStringLiteral("987 654 321"), 44100, book);
    EXPECT_FALSE(dupCode.valid);
    EXPECT_EQ(dupCode.error, QStringLiteral("这台设备已经在列表里"));

    const auto dupHost = ashdesk::validateAddDeviceTarget(QStringLiteral("10.0.0.5:44100"), 44100, book);
    EXPECT_FALSE(dupHost.valid);
    EXPECT_EQ(dupHost.error, QStringLiteral("这台设备已经在列表里"));
}

TEST(DesktopDeviceActions, AddDeviceRecognisesNineDigitCodeFirstAndValidatesIpv6PortsAndDuplicates) {
    const FakeCores cores;
    cores.write("probe.txt", "@ui probe addr=482113905@ashdesk.net:44100 online=1 name=OfficeNode busy=0\n"
                             "@ui probe addr=[2001:db8::2]:44100 online=1 busy=0\n");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    ashdesk::MainWindowTestAccess::deviceBook(window).addGroup(QStringLiteral("公司"));

    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "addDevice")->click();
    auto *sheet = control<ashdesk::AddDeviceSheet>(window, "addDeviceSheet");
    ASSERT_TRUE(sheet->isVisible());
    auto *target = control<QLineEdit>(*sheet, "addTargetEdit");
    auto *errBanner = control<QWidget>(*sheet, "addErrorBanner");
    auto *errLabel = control<QLabel>(*sheet, "addErrorLabel");
    auto *confirmBtn = control<QPushButton>(*sheet, "confirmAddBtn");

    // 初始为空无报错且「添加」禁用
    EXPECT_TRUE(errBanner->isHidden());
    EXPECT_FALSE(confirmBtn->isEnabled());

    // 1. 格式错误（含短纯数字、0开头、未加括号带端口 IPv6、给 IPv4 套方括号）
    for (const char *bad : {"12345", "012 345 678", "2001:db8::1:44100", "[192.168.1.1]:44100"}) {
        target->setText(QString::fromLatin1(bad));
        EXPECT_TRUE(errBanner->isVisible()) << bad;
        EXPECT_TRUE(errLabel->text().contains(QStringLiteral("设备代码是 9 位数字"))) << bad;
        EXPECT_FALSE(confirmBtn->isEnabled()) << bad;
    }

    // 2. 端口越界精确报错
    for (const char *badPort : {"192.168.1.23:70000", "[2001:db8::1]:0"}) {
        target->setText(QString::fromLatin1(badPort));
        EXPECT_EQ(errLabel->text(), QStringLiteral("端口要在 1～65535 之间")) << badPort;
        EXPECT_FALSE(confirmBtn->isEnabled()) << badPort;
    }

    // 3. 输入 "482 113 905"（不填名称，选组 "公司"）添加后立即探测
    target->setText(QStringLiteral("482 113 905"));
    EXPECT_TRUE(errBanner->isHidden());
    EXPECT_TRUE(confirmBtn->isEnabled());
    auto *groupCombo = control<QComboBox>(*sheet, "addGroupCombo");
    const int grpIdx = groupCombo->findData(QStringLiteral("公司"));
    ASSERT_GE(grpIdx, 0);
    groupCombo->setCurrentIndex(grpIdx);
    confirmBtn->click();
    EXPECT_FALSE(sheet->isVisible());

    auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    ASSERT_EQ(all->itemCount(), 1);
    EXPECT_EQ(control<QLabel>(*all, "deviceName-482113905")->text(), QStringLiteral("482 113 905"));
    EXPECT_EQ(ashdesk::MainWindowTestAccess::deviceBook(window).findByKey(QStringLiteral("482113905"))->group,
              QStringLiteral("公司"));
    ASSERT_TRUE(waitUntil([&] {
        return !cores.probes().isEmpty() && cores.probes().constLast().contains(QStringLiteral("482113905@"));
    }));

    // 4. 重复输入 "482113905" 拦截
    control<QPushButton>(window, "addDevice")->click();
    target->setText(QStringLiteral("482113905"));
    EXPECT_EQ(errLabel->text(), QStringLiteral("这台设备已经在列表里"));
    EXPECT_FALSE(confirmBtn->isEnabled());

    // 5. 裸 IPv6 "2001:db8::2" 自动规整，再次输入 "[2001:db8::2]:44100" 命中重复
    target->setText(QStringLiteral("2001:db8::2"));
    EXPECT_TRUE(confirmBtn->isEnabled());
    confirmBtn->click();
    ASSERT_NE(all->rowWidget(QStringLiteral("[2001:db8::2]:44100")), nullptr);

    control<QPushButton>(window, "addDevice")->click();
    target->setText(QStringLiteral("[2001:db8::2]:44100"));
    EXPECT_EQ(errLabel->text(), QStringLiteral("这台设备已经在列表里"));
    EXPECT_FALSE(confirmBtn->isEnabled());
    control<QPushButton>(*sheet, "cancelAddBtn")->click();
    window.close();
}

TEST(DesktopDeviceActions, RenameAndGroupSheetUpdatesBothHomeAndDevicesViewsAndBlocksBlankName) {
    QTemporaryDir dir;
    const QString iniPath = dir.filePath(QStringLiteral("desktop.ini"));
    {
        QSettings settings(iniPath, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, dir.path());
        window.show();
        ashdesk::MainWindowTestAccess::deviceBook(window).addGroup(QStringLiteral("工作室"));
        ashdesk::MainWindowTestAccess::deviceBook(window).rememberConnect(QStringLiteral("482113905"), 44100);
        window.findChild<QPushButton *>("nav1")->click();

        auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
        ASSERT_TRUE(triggerRowMenuItem(window, all->moreButton(QStringLiteral("482113905")), "rowMenuRenameBtn"));
        auto *sheet = control<ashdesk::RenameDeviceSheet>(window, "renameDeviceSheet");
        ASSERT_TRUE(sheet->isVisible());
        auto *nameEdit = control<QLineEdit>(*sheet, "renNameEdit");
        auto *saveBtn = control<QPushButton>(*sheet, "saveRenBtn");
        auto *combo = control<QComboBox>(*sheet, "renGroupCombo");

        nameEdit->setText(QStringLiteral("   "));
        EXPECT_FALSE(saveBtn->isEnabled());

        nameEdit->setText(QStringLiteral("渲染主机"));
        EXPECT_TRUE(saveBtn->isEnabled());
        const int idx = combo->findData(QStringLiteral("工作室"));
        ASSERT_GE(idx, 0);
        combo->setCurrentIndex(idx);
        saveBtn->click();
        EXPECT_FALSE(sheet->isVisible());

        EXPECT_EQ(control<QLabel>(*all, "deviceName-482113905")->text(), QStringLiteral("渲染主机"));
        control<QPushButton>(window, "nav0")->click();
        auto *home = control<ashdesk::DeviceCollectionView>(window, "homeDevices");
        EXPECT_EQ(control<QLabel>(*home, "deviceName-482113905")->text(), QStringLiteral("渲染主机"));
        window.close();
    }

    QSettings reopenedSettings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow reopened(reopenedSettings, dir.path());
    const auto *rec = ashdesk::MainWindowTestAccess::deviceBook(reopened).findByKey(QStringLiteral("482113905"));
    ASSERT_NE(rec, nullptr);
    EXPECT_EQ(rec->customName, QStringLiteral("渲染主机"));
    EXPECT_EQ(rec->group, QStringLiteral("工作室"));
}

TEST(DesktopDeviceActions, RowMenuFlipsUpwardNearScrollBottomAndAdaptsItemsToPairedAndNarrowState) {
    const FakeCores cores;
    const QString devId = QStringLiteral("00112233445566778899aabbccddeeff");
    cores.write("devices.txt",
                "@ui device id=00112233445566778899aabbccddeeff name=PairedBox perms=control paired=1762000000 temp=0\n");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.resize(900, 480);
    window.show();

    auto &book = ashdesk::MainWindowTestAccess::deviceBook(window);
    for (int i = 1; i <= 8; ++i) {
        book.upsertManual(QStringLiteral("192.0.2.%1:44100").arg(i), 44100, QStringLiteral("Node-%1").arg(i), {});
    }
    control<QPushButton>(window, "nav1")->click();
    auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    ASSERT_TRUE(waitUntil([&] { return findChildWithPrefix<QPushButton>(*all, QStringLiteral("deviceMore-dev_00112233")) != nullptr; }));

    // 滚到底部点最后一行 ⋯：菜单应向上翻转防裁剪且仍在滚动视口之上
    auto *vbar = all->scrollArea()->verticalScrollBar();
    ASSERT_TRUE(waitUntil([&] { return vbar->maximum() > 0; }));
    vbar->setValue(vbar->maximum());
    QCoreApplication::processEvents();
    QTest::qWait(20);

    auto *lastMore = all->moreButton(QStringLiteral("192.0.2.8:44100"));
    ASSERT_NE(lastMore, nullptr);
    lastMore->click();
    QTest::qWait(10);
    auto *menu = window.findChild<ashdesk::DeviceRowMenu *>("deviceRowMenu");
    ASSERT_NE(menu, nullptr);
    ASSERT_TRUE(menu->isVisible());
    EXPECT_TRUE(menu->isFlippedUp());
    EXPECT_LT(menu->geometry().top(), lastMore->mapToGlobal(QPoint(0, 0)).y());
    // 未配对行：无撤销配对、无信任期限、无权限…
    EXPECT_NE(menu->findChild<QPushButton *>("rowMenuRenameBtn"), nullptr);
    EXPECT_NE(menu->findChild<QPushButton *>("rowMenuRemoveBtn"), nullptr);
    EXPECT_EQ(menu->findChild<QPushButton *>("rowMenuUnpairBtn"), nullptr);
    EXPECT_EQ(menu->findChild<QPushButton *>("rowMenuTrustBtn"), nullptr);
    EXPECT_EQ(menu->findChild<QPushButton *>("rowMenuPermBtn"), nullptr);
    menu->hide();

    // 窄窗 640×480 下已配对行 ⋯ 菜单动态展示 权限… / 信任期限… / 撤销配对 / 从列表移除
    window.resize(640, 480);
    QTest::qWait(30);
    vbar->setValue(0);
    QCoreApplication::processEvents();
    auto *pairedMore = findChildWithPrefix<QPushButton>(*all, QStringLiteral("deviceMore-dev_00112233"));
    ASSERT_NE(pairedMore, nullptr);
    pairedMore->click();
    QTest::qWait(10);
    EXPECT_NE(menu->findChild<QPushButton *>("rowMenuPermBtn"), nullptr);
    EXPECT_NE(menu->findChild<QPushButton *>("rowMenuTrustBtn"), nullptr);
    EXPECT_NE(menu->findChild<QPushButton *>("rowMenuUnpairBtn"), nullptr);
    EXPECT_NE(menu->findChild<QPushButton *>("rowMenuRemoveBtn"), nullptr);
    menu->hide();
    window.close();
}

TEST(DesktopDeviceActions, UnpairKeepsBookEntryWhileRemovingPairedDeviceRevokesFirstAndFailsClosedOnStoreError) {
    // 1. 通讯录设备绑定已配对状态：撤销配对保留记录（变“未配对”）；从列表移除必须先 revoke 成功，error=store 时 Fail-Closed 保留记录
    {
        const FakeCores cores;
        const QString id1 = QStringLiteral("00112233445566778899aabbccddeeff");
        const QString id2 = QStringLiteral("ffeeddccbbaa99887766554433221100");
        const QByteArray bothDevices =
            "@ui device id=00112233445566778899aabbccddeeff name=482113905 perms=control paired=1762000000 temp=0\n"
            "@ui device id=ffeeddccbbaa99887766554433221100 name=192.0.2.66:44100 perms=control paired=1762000000 temp=0\n";
        cores.write("devices.txt", bothDevices);
        QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        window.show();

        auto &book = ashdesk::MainWindowTestAccess::deviceBook(window);
        book.upsertManual(QStringLiteral("482113905"), 44100, QStringLiteral("OfficeNode"), {});
        book.bindPairedId(QStringLiteral("482113905"), id1);
        book.upsertManual(QStringLiteral("192.0.2.66:44100"), 44100, QStringLiteral("RenderBox"), {});
        book.bindPairedId(QStringLiteral("192.0.2.66:44100"), id2);

        control<QPushButton>(window, "startHost")->click();
        auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
        const CoreOutput hostOutput(host);
        ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));

        control<QPushButton>(window, "nav1")->click();
        auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
        ASSERT_TRUE(waitUntil([&] { return all->permButton(QStringLiteral("482113905")) != nullptr; }));

        // 撤销 OfficeNode 配对 -> 确认正文正确、发 revoke、成功后变“未配对”且保留在列表中
        cores.write("devices.txt",
                    "@ui device id=ffeeddccbbaa99887766554433221100 name=192.0.2.66:44100 perms=control paired=1762000000 temp=0\n");
        ASSERT_TRUE(triggerRowMenuItem(window, all->moreButton(QStringLiteral("482113905")), "rowMenuUnpairBtn"));
        auto *danger = control<ashdesk::ConfirmDangerSheet>(window, "deviceDangerSheet");
        EXPECT_EQ(danger->bodyLabel()->text(), QStringLiteral("撤销后，对方再连接这台电脑需要输入密码，已设置的权限会清除。"));
        danger->confirmButton()->click();
        ASSERT_TRUE(waitUntil([&] {
            return control<QLabel>(window, "message")->text() == QStringLiteral("已撤销与「OfficeNode」的配对");
        }));
        EXPECT_NE(all->rowWidget(QStringLiteral("482113905")), nullptr);
        EXPECT_NE(all->findChild<QLabel *>("deviceUnpaired-482113905"), nullptr);
        EXPECT_TRUE(commandsSeen(hostOutput.text()).contains(QStringLiteral("revoke ") + id1));

        // 对 RenderBox 点「从列表移除」-> 确认正文含连带撤配对警示；注入 error=store -> Fail-Closed 保留记录且行恢复可点
        cores.write("revoked.txt", "@ui revoked ok=0 id=ffeeddcc error=store\n");
        ASSERT_TRUE(triggerRowMenuItem(window, all->moreButton(QStringLiteral("192.0.2.66:44100")), "rowMenuRemoveBtn"));
        EXPECT_EQ(danger->bodyLabel()->text(), QStringLiteral("同时会撤销配对，对方再连接这台电脑需要输入密码。"));
        danger->confirmButton()->click();
        ASSERT_TRUE(waitUntil([&] {
            return control<QLabel>(window, "message")->text() ==
                       QStringLiteral("已撤销配对，但设备表没能保存，主机重启后这台设备会回来") &&
                   all->moreButton(QStringLiteral("192.0.2.66:44100")) &&
                   all->moreButton(QStringLiteral("192.0.2.66:44100"))->isEnabled();
        }));
        EXPECT_TRUE(book.containsKey(QStringLiteral("192.0.2.66:44100")));
        EXPECT_NE(all->rowWidget(QStringLiteral("192.0.2.66:44100")), nullptr);

        // 恢复正常 ok=1 -> 再移除 RenderBox，先发 revoke 后彻底从 DeviceBook 移除
        cores.remove("revoked.txt");
        cores.write("devices.txt", {});
        ASSERT_TRUE(triggerRowMenuItem(window, all->moreButton(QStringLiteral("192.0.2.66:44100")), "rowMenuRemoveBtn"));
        danger->confirmButton()->click();
        ASSERT_TRUE(waitUntil([&] {
            return control<QLabel>(window, "message")->text() == QStringLiteral("已移除「RenderBox」") &&
                   !book.containsKey(QStringLiteral("192.0.2.66:44100"));
        }));
        EXPECT_TRUE(commandsSeen(hostOutput.text()).contains(QStringLiteral("revoke ") + id2));

        host->stop();
        ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
        window.close();
    }

    // 2. 系统服务 agent=0（重拉代理期）点移除：立即前置拦截、不发死命令、保留记录并恢复行可点
#ifdef Q_OS_WIN
    {
        const FakeCores cores;
        QLocalServer service;
        const QString svcName = QStringLiteral("AshDeskSvcTestD2D4_%1").arg(QCoreApplication::applicationPid());
        QLocalServer::removeServer(svcName + QStringLiteral(".ui"));
        ASSERT_TRUE(service.listen(svcName + QStringLiteral(".ui")));

        QPointer<QLocalSocket> pipe;
        QByteArray pipeReceived;
        QObject::connect(&service, &QLocalServer::newConnection, &service, [&] {
            pipe = service.nextPendingConnection();
            QObject::connect(pipe, &QLocalSocket::readyRead, pipe, [&] { pipeReceived += pipe->readAll(); });
        });

        QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
        settings.setValue("serviceName", svcName);
        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        window.show();
        ASSERT_TRUE(waitUntil([&] {
            return pipe != nullptr && control<ashdesk::CoreProcess>(window, "hostCore")->attached();
        }));

        const QString id = QStringLiteral("00112233445566778899aabbccddeeff");
        pipe->write("@ui service agent=1001\n@ui device id=00112233445566778899aabbccddeeff name=SvcPeer perms=control paired=1762000000 temp=0\n@ui devices n=1\n");
        control<QPushButton>(window, "nav1")->click();
        auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
        ASSERT_TRUE(waitUntil([&] { return findChildWithPrefix<QPushButton>(*all, QStringLiteral("deviceMore-dev_00112233")) != nullptr; }));

        // 切至 agent=0 重拉期后点「从列表移除」
        pipeReceived.clear();
        pipe->write("@ui service agent=0\n");
        QTest::qWait(30);
        ASSERT_TRUE(triggerRowMenuItem(window,
                                       findChildWithPrefix<QPushButton>(*all, QStringLiteral("deviceMore-dev_00112233")),
                                       "rowMenuRemoveBtn"));
        control<ashdesk::ConfirmDangerSheet>(window, "deviceDangerSheet")->confirmButton()->click();

        EXPECT_EQ(control<QLabel>(window, "message")->text(), QStringLiteral("主机正在启动，稍后再试"));
        EXPECT_FALSE(QString::fromUtf8(pipeReceived).contains(QStringLiteral("revoke ")));
        EXPECT_NE(ashdesk::MainWindowTestAccess::deviceBook(window).findByPairedId(id), nullptr);
        auto *moreAfter = findChildWithPrefix<QPushButton>(*all, QStringLiteral("deviceMore-dev_00112233"));
        ASSERT_NE(moreAfter, nullptr);
        EXPECT_TRUE(moreAfter->isEnabled());
        window.close();
    }
#endif
}

TEST(DesktopDevices, RemovingDeviceForgetsSavedWakeCredential) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto &book = ashdesk::MainWindowTestAccess::deviceBook(window);
    book.upsertManual(QStringLiteral("482113905"), 44100, QStringLiteral("OfficeNode"), {});
    control<QPushButton>(window, "nav1")->click();
    auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    ASSERT_TRUE(waitUntil([&] { return all->moreButton(QStringLiteral("482113905")) != nullptr; }));

    ASSERT_TRUE(triggerRowMenuItem(window, all->moreButton(QStringLiteral("482113905")), "rowMenuRemoveBtn"));
    control<ashdesk::ConfirmDangerSheet>(window, "deviceDangerSheet")->confirmButton()->click();

    ASSERT_TRUE(waitUntil([&] { return !book.containsKey(QStringLiteral("482113905")); }));
    EXPECT_TRUE(cores.calls().contains(
        QStringLiteral("--wol-forget 482113905 --known-dir ") +
        QDir::toNativeSeparators(cores.directory.filePath("data")) + QStringLiteral(" --ui-control")));
    window.close();
}

TEST(DesktopLanDevices, ScansOnlyWhileLanTabIsActiveFiltersSelfAndAlignsAddButtonInSingleRow) {
    const FakeCores cores;
    cores.write("lan-list.txt",
                "@ui lan ip=127.0.0.1 port=44100 code=123456789 name=SELF-PC busy=0 closed=0\n"
                "@ui lan ip=192.168.1.30 port=44100 code=777888999 name=AlreadyAddedPC busy=0 closed=0\n"
                "@ui lan ip=192.168.1.41 port=44100 code=615309274 name=小米笔记本 busy=0 closed=0\n"
                "@ui lan ip=192.168.1.42 port=44200 code= name=NAS busy=1 closed=0\n"
                "@ui lan ip=192.168.1.43 port=44100 code= name=ClosedBox busy=0 closed=1\n");

    const QString iniPath = cores.directory.filePath("desktop.ini");
    {
        QSettings seed(iniPath, QSettings::IniFormat);
        seed.setValue("meta/version", ashdesk::kSettingsVersion);
        ashdesk::DeviceBook seedBook;
        seedBook.upsertManual(QStringLiteral("777888999"), 44100, QStringLiteral("已存设备"), {});
        ASSERT_TRUE(seedBook.save(seed));
    }

    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.resize(960, 680);
    window.show();

    control<QPushButton>(window, "nav1")->click();
    QTest::qWait(50);

    auto *groupBtn = control<QPushButton>(window, "groupFilterBtn");
    EXPECT_TRUE(groupBtn->isVisible());
    EXPECT_EQ(cores.calls().filter(QRegularExpression(QStringLiteral("^--lan-list"))).size(), 0);
    EXPECT_FALSE(ashdesk::MainWindowTestAccess::lanDiscovery(window).isActive());

    control<QPushButton>(window, "devTabLan")->click();
    EXPECT_FALSE(groupBtn->isVisible());
    EXPECT_TRUE(ashdesk::MainWindowTestAccess::lanDiscovery(window).isActive());

    auto *devices = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    ASSERT_TRUE(waitUntil([&] {
        return devices->rowWidget(QStringLiteral("615309274")) != nullptr &&
               devices->rowWidget(QStringLiteral("777888999")) != nullptr &&
               devices->rowWidget(QStringLiteral("192.168.1.42:44200")) != nullptr &&
               devices->rowWidget(QStringLiteral("192.168.1.43:44100")) != nullptr;
    }));

    const QStringList lanCalls = cores.calls().filter(QRegularExpression(QStringLiteral("^--lan-list")));
    ASSERT_GE(lanCalls.size(), 1);
    EXPECT_TRUE(lanCalls.first().contains(QStringLiteral("--port 44100")));
    EXPECT_TRUE(lanCalls.first().contains(QStringLiteral("--ui-control")));

    // Local loopback self host is filtered out.
    EXPECT_EQ(devices->rowWidget(QStringLiteral("123456789")), nullptr);
    EXPECT_EQ(devices->rowWidget(QStringLiteral("127.0.0.1:44100")), nullptr);

    // Already added device has no "+" button, while un-added device aligns "+" and Connect in one row.
    EXPECT_EQ(devices->lanAddButton(QStringLiteral("777888999")), nullptr);
    QPushButton *existingConn = devices->connectButton(QStringLiteral("777888999"));
    QWidget *existingRow = devices->rowWidget(QStringLiteral("777888999"));
    ASSERT_NE(existingConn, nullptr);
    ASSERT_NE(existingRow, nullptr);

    QWidget *newRow = devices->rowWidget(QStringLiteral("615309274"));
    QPushButton *addBtn = devices->lanAddButton(QStringLiteral("615309274"));
    QPushButton *newConn = devices->connectButton(QStringLiteral("615309274"));
    ASSERT_NE(newRow, nullptr);
    ASSERT_NE(addBtn, nullptr);
    ASSERT_NE(newConn, nullptr);
    ASSERT_TRUE(waitUntil([&] { return newConn->width() > 0 && newConn->mapTo(newRow, QPoint(0, 0)).x() > 0; }));
    const int addCenterY = addBtn->mapTo(newRow, QPoint(0, addBtn->height() / 2)).y();
    const int connCenterY = newConn->mapTo(newRow, QPoint(0, newConn->height() / 2)).y();
    EXPECT_LE(std::abs(addCenterY - connCenterY), 1);
    EXPECT_LT(addBtn->mapTo(newRow, QPoint(0, 0)).x(), newConn->mapTo(newRow, QPoint(0, 0)).x());
    EXPECT_EQ(existingConn->mapTo(existingRow, QPoint(0, 0)).x(), newConn->mapTo(newRow, QPoint(0, 0)).x());

    EXPECT_EQ(devices->findChild<QLabel *>(QStringLiteral("deviceSubtitle-615309274"))->text(),
              QStringLiteral("192.168.1.41"));
    EXPECT_EQ(devices->findChild<QLabel *>(QStringLiteral("deviceStatus-615309274"))->text(),
              QStringLiteral("在线 · 局域网"));
    EXPECT_EQ(devices->findChild<QLabel *>(QStringLiteral("deviceUnpaired-615309274"))->text(),
              QStringLiteral("未配对"));

    EXPECT_EQ(devices->findChild<QLabel *>(QStringLiteral("deviceSubtitle-192_168_1_42_44200"))->text(),
              QStringLiteral("192.168.1.42:44200"));
    EXPECT_EQ(devices->findChild<QLabel *>(QStringLiteral("deviceStatus-192_168_1_42_44200"))->text(),
              QStringLiteral("正在被控 · 局域网"));
    EXPECT_NE(devices->connectButton(QStringLiteral("192.168.1.42:44200")), nullptr);

    EXPECT_EQ(devices->findChild<QLabel *>(QStringLiteral("deviceStatus-192_168_1_43_44100"))->text(),
              QStringLiteral("已关闭远程控制"));
    EXPECT_EQ(devices->connectButton(QStringLiteral("192.168.1.43:44100")), nullptr);

    // Search filters LAN items by device code / name / IP cleanly.
    auto *search = control<QLineEdit>(window, "devSearch");
    search->setText(QStringLiteral("615 309"));
    EXPECT_EQ(devices->itemCount(), 1);
    EXPECT_NE(devices->rowWidget(QStringLiteral("615309274")), nullptr);
    search->setText(QStringLiteral("not-found-lan-host"));
    EXPECT_EQ(devices->itemCount(), 0);
    EXPECT_EQ(devices->findChild<QLabel *>(QStringLiteral("collectionEmpty"))->text(),
              QStringLiteral("没有匹配的设备"));
    search->clear();
    EXPECT_EQ(devices->itemCount(), 4);

    // Switching back to All stops LAN polling even across the 5 s refresh window and does not persist LAN hosts.
    control<QPushButton>(window, "devTabAll")->click();
    EXPECT_TRUE(groupBtn->isVisible());
    EXPECT_FALSE(ashdesk::MainWindowTestAccess::lanDiscovery(window).isActive());
    const qsizetype lanCallsAfterSwitch =
        cores.calls().filter(QRegularExpression(QStringLiteral("^--lan-list"))).size();
    QTest::qWait(5200);
    EXPECT_EQ(cores.calls().filter(QRegularExpression(QStringLiteral("^--lan-list"))).size(),
              lanCallsAfterSwitch);

    const auto &book = ashdesk::MainWindowTestAccess::deviceBook(window);
    EXPECT_FALSE(book.containsKey(QStringLiteral("615309274")));
    EXPECT_FALSE(book.containsKey(QStringLiteral("192.168.1.42:44200")));
    window.close();
}

TEST(DesktopLanDevices, AddToBookPersistsByDeviceCodeHidesPlusButtonAndShowsToast) {
    const FakeCores cores;
    cores.write("lan-list.txt",
                "@ui lan ip=192.168.1.41 port=44100 code=615309274 name=小米笔记本 busy=0 closed=0\n"
                "@ui lan ip=192.168.1.50 port=44100 code= name=NAS busy=0 closed=0\n");

    const QString iniPath = cores.directory.filePath("desktop.ini");
    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.resize(960, 680);
    window.show();

    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "devTabLan")->click();
    auto *devices = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    ASSERT_TRUE(waitUntil([&] {
        return devices->lanAddButton(QStringLiteral("615309274")) != nullptr &&
               devices->connectButton(QStringLiteral("192.168.1.50:44100")) != nullptr;
    }));

    devices->lanAddButton(QStringLiteral("615309274"))->click();

    EXPECT_EQ(devices->lanAddButton(QStringLiteral("615309274")), nullptr);
    const auto &book = ashdesk::MainWindowTestAccess::deviceBook(window);
    const ashdesk::DeviceRecord *added = book.findByKey(QStringLiteral("615309274"));
    ASSERT_NE(added, nullptr);
    EXPECT_TRUE(added->addedManually);
    EXPECT_TRUE(added->customName.isEmpty());
    EXPECT_EQ(added->remoteName, QStringLiteral("小米笔记本"));
    EXPECT_EQ(added->displayName(), QStringLiteral("小米笔记本"));

    auto *toast = control<QWidget>(window, "lanToast");
    ASSERT_FALSE(toast->isHidden());
    EXPECT_EQ(control<QLabel>(window, "lanToastText")->text(), QStringLiteral("「小米笔记本」已加入列表"));
    EXPECT_TRUE(ashdesk::MainWindowTestAccess::lanToastTimerActive(window));
    EXPECT_EQ(ashdesk::MainWindowTestAccess::lanToastTimerInterval(window), 4000);
    control<QPushButton>(window, "lanToastDismiss")->click();
    EXPECT_TRUE(toast->isHidden());

    // Confirm persistence in QSettings and visibility in All tab.
    {
        QSettings verifySettings(iniPath, QSettings::IniFormat);
        ashdesk::DeviceBook reloaded;
        ASSERT_TRUE(reloaded.load(verifySettings));
        const ashdesk::DeviceRecord *persisted = reloaded.findByKey(QStringLiteral("615309274"));
        ASSERT_NE(persisted, nullptr);
        EXPECT_TRUE(persisted->customName.isEmpty());
        EXPECT_EQ(persisted->remoteName, QStringLiteral("小米笔记本"));
    }

    control<QPushButton>(window, "devTabAll")->click();
    EXPECT_NE(devices->rowWidget(QStringLiteral("615309274")), nullptr);

    // Deleting the entry and switching back to LAN restores the "+" button.
    ASSERT_TRUE(ashdesk::MainWindowTestAccess::deviceBook(window).removeRecord(QStringLiteral("615309274")));
    control<QPushButton>(window, "devTabLan")->click();
    ASSERT_TRUE(waitUntil([&] { return devices->lanAddButton(QStringLiteral("615309274")) != nullptr; }));

    // Clicking Connect on LAN connects directly by IP:port and pauses LAN scanning while busy.
    cores.write("known.txt", "trusted\n");
    devices->connectButton(QStringLiteral("192.168.1.50:44100"))->click();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    ASSERT_TRUE(waitUntil([&] {
        return client->busy() &&
               !cores.calls().filter(QRegularExpression(QStringLiteral("^--host 192\\.168\\.1\\.50 "))).isEmpty();
    }));
    EXPECT_FALSE(ashdesk::MainWindowTestAccess::lanDiscovery(window).isActive());

    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    window.close();
}

TEST(DesktopHomeCard, ShowsPlaintextPasswordByDefaultAndSplitsCodeAndCombinedCopyWithTimedBadges) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    control<QPushButton>(window, "startHost")->click();
    auto *codeLabel = control<QLabel>(window, "localCode");
    auto *pwLabel = control<QLabel>(window, "localPassword");
    ASSERT_TRUE(waitUntil([&] { return codeLabel->text() == QStringLiteral("123 456 789") && !pwLabel->text().isEmpty(); }));

    // 默认明文，显隐可双向切换
    auto *reveal = control<QPushButton>(window, "showPassword");
    EXPECT_TRUE(reveal->isChecked());
    EXPECT_EQ(pwLabel->text(), QStringLiteral("1234 5678"));
    EXPECT_EQ(reveal->accessibleName(), QStringLiteral("隐藏密码"));
    reveal->click();
    EXPECT_FALSE(reveal->isChecked());
    EXPECT_EQ(pwLabel->text(), QStringLiteral("•••• ••••"));
    EXPECT_EQ(reveal->accessibleName(), QStringLiteral("显示密码"));
    reveal->click();
    EXPECT_EQ(pwLabel->text(), QStringLiteral("1234 5678"));

    // 仅复制设备代码 vs 复制设备代码和密码，气泡互斥并在 2 秒后自动隐藏
    auto *codeTip = control<ashdesk::CopyTipBadge>(window, "copyCodeTip");
    auto *bothTip = control<ashdesk::CopyTipBadge>(window, "copyBothTip");
    EXPECT_TRUE(codeTip->isHidden());
    EXPECT_TRUE(bothTip->isHidden());

    control<QPushButton>(window, "copyNumber")->click();
    ASSERT_TRUE(waitUntil([&] {
        return QGuiApplication::clipboard()->text() == QStringLiteral("123 456 789");
    }));
    EXPECT_FALSE(codeTip->isHidden());
    EXPECT_EQ(codeTip->text(), QStringLiteral("设备代码已复制"));
    EXPECT_TRUE(bothTip->isHidden());

    QTest::qWait(50);
    control<QPushButton>(window, "copyBoth")->click();
    ASSERT_TRUE(waitUntil([&] {
        return QGuiApplication::clipboard()->text() == QStringLiteral("设备代码 123 456 789，密码 1234 5678");
    }));
    EXPECT_TRUE(codeTip->isHidden());
    EXPECT_FALSE(bothTip->isHidden());
    EXPECT_EQ(bothTip->text(), QStringLiteral("设备代码和密码已复制"));

    QTest::qWait(2150);
    EXPECT_TRUE(bothTip->isHidden());

    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopHomeCard, AllowRemoteSwitchKeepsHostRunningSyncsWithServiceAndMapsError35ToPeerOff) {
    // 1. 用户态主机：严禁乐观假关、保持进程不退、落盘失败 Fail-Closed、无密码/固定密码引导及错误码 35 映射
    {
        const FakeCores cores;
        QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        window.show();

        auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
        const CoreOutput hostOutput(host);
        auto *allow = control<QCheckBox>(window, "allowRemote");
        auto *hostStatus = control<QLabel>(window, "hostStatus");
        auto *chip = control<QLabel>(window, "hostModeChip");
        auto *rail = control<ashdesk::RailStatus>(window, "railStatus");

        control<QPushButton>(window, "startHost")->click();
        ASSERT_TRUE(waitUntil([&] { return hostStatus->text() == QStringLiteral("主机运行中") && allow->isEnabled(); }));
        EXPECT_TRUE(allow->isChecked());
        EXPECT_EQ(chip->text(), QStringLiteral("随程序运行 · 锁屏和重启后连不上"));
        EXPECT_FALSE(chip->isHidden());

        // 拨关开关：发送 accept off，收到 @ui accept on=0 后才翻转为已关闭，且主机仍在运行
        allow->click();
        ASSERT_TRUE(waitUntil([&] {
            return commandsSeen(hostOutput.text()).contains(QStringLiteral("accept off")) &&
                   !allow->isChecked() &&
                   hostStatus->text() == QStringLiteral("已关闭远程控制，别人连不进来");
        }));
        EXPECT_TRUE(host->busy());
        EXPECT_TRUE(chip->isHidden());
        EXPECT_EQ(rail->text(), QStringLiteral("已关闭"));

        // 重开并模拟 accept-store.txt 写盘失败 -> Fail-Closed 保持关闭并提醒
        cores.write("accept-store.txt", "1");
        allow->click();
        ASSERT_TRUE(waitUntil([&] {
            return commandsSeen(hostOutput.text()).contains(QStringLiteral("accept on")) &&
                   control<QLabel>(window, "message")->text() == QStringLiteral("远程控制开关没能保存，原因见被控端的日志");
        }));
        EXPECT_FALSE(allow->isChecked());
        EXPECT_EQ(hostStatus->text(), QStringLiteral("已关闭远程控制，别人连不进来"));
        cores.remove("accept-store.txt");

        allow->click();
        ASSERT_TRUE(waitUntil([&] { return allow->isChecked() && hostStatus->text() == QStringLiteral("主机运行中"); }));

        // 密码三态：temp=0 & fixed=0 显示“没有密码”并可点“设置密码”跳转；temp=0 & fixed=1 切换文案
        host->consume("@ui password code=\n@ui temp on=0 keep=0\n@ui fixed set=0\n");
        auto *noPwRow = control<QWidget>(window, "localNoPasswordRow");
        auto *noPwText = control<QLabel>(window, "noPasswordText");
        auto *noPwBtn = control<QPushButton>(window, "noPasswordBtn");
        EXPECT_FALSE(noPwRow->isHidden());
        EXPECT_EQ(noPwText->text(), QStringLiteral("没有密码 · 只有已信任的设备能连"));
        EXPECT_EQ(noPwBtn->text(), QStringLiteral("设置密码"));
        host->consume("@ui fixed set=1\n");
        EXPECT_EQ(noPwText->text(), QStringLiteral("已关闭临时密码 · 使用固定密码连接"));
        EXPECT_EQ(noPwBtn->text(), QStringLiteral("密码设置"));
        noPwBtn->click();
        EXPECT_EQ(control<QStackedWidget>(window, "pages")->currentIndex(), 3);
        EXPECT_EQ(control<QStackedWidget>(window, "advStack")->currentIndex(), 3);

        // 客户端收到 @ui error=35 -> 弹出对方关闭了远程控制（FailReason::PeerOff）
        control<QPushButton>(window, "nav0")->click();
        cores.storeKey();
        cores.write("reject.txt", QStringLiteral("@ui error=35 text=对方关闭了远程控制\n").toUtf8());
        control<QLineEdit>(window, "address")->setText(QStringLiteral("198.51.100.77"));
        control<QPushButton>(window, "connect")->click();
        auto *failDlg = control<QWidget>(window, "connectFailedDialog");
        ASSERT_TRUE(waitUntil([&] { return !failDlg->isHidden(); }));
        EXPECT_EQ(control<QLabel>(*failDlg, "dialogTitle")->text(), QStringLiteral("对方关闭了远程控制"));
        EXPECT_EQ(control<QLabel>(*failDlg, "failBody")->text(),
                  QStringLiteral("对方的 AshDesk 开着，但现在不接受来访。"));
        control<QPushButton>(*failDlg, "closeFail")->click();

        host->stop();
        ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
        window.close();
    }

    // 2. 系统服务管道：发送 accept off 后在收到服务回执前绝不提前乐观翻开关
#ifdef Q_OS_WIN
    {
        const FakeCores cores;
        QLocalServer service;
        const QString svcName = QStringLiteral("AshDeskSvcH1_%1").arg(QCoreApplication::applicationPid());
        QLocalServer::removeServer(svcName + QStringLiteral(".ui"));
        ASSERT_TRUE(service.listen(svcName + QStringLiteral(".ui")));
        QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
        settings.setValue("serviceName", svcName);
        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        window.show();
        ASSERT_TRUE(waitUntil([&] { return service.hasPendingConnections(); }));
        QLocalSocket *pipe = service.nextPendingConnection();
        pipe->write("@ui service agent=4242\n@ui accept on=1\n");
        pipe->flush();
        auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
        auto *allow = control<QCheckBox>(window, "allowRemote");
        ASSERT_TRUE(waitUntil([&] {
            return host->attached() && control<QLabel>(window, "hostModeChip")->text() == QStringLiteral("系统服务 · 锁屏和重启后也能连");
        }));

        QByteArray pipeBuffer;
        const auto pipeReceived = [&](const QByteArray &expected) {
            return waitUntil([&] {
                pipeBuffer.append(pipe->readAll());
                const QList<QByteArray> lines = pipeBuffer.split('\n');
                for (const QByteArray &line : lines) {
                    if (line.trimmed() == expected) return true;
                }
                return false;
            });
        };
        allow->click();
        EXPECT_TRUE(pipeReceived("accept off"));
        // 未收到 @ui accept on=0 前开关保持开启，严禁乐观假关
        EXPECT_TRUE(allow->isChecked());
        EXPECT_EQ(control<QLabel>(window, "hostStatus")->text(), QStringLiteral("主机运行中"));

        pipe->write("@ui accept on=0\n");
        pipe->flush();
        ASSERT_TRUE(waitUntil([&] {
            return !allow->isChecked() &&
                   control<QLabel>(window, "hostStatus")->text() == QStringLiteral("已关闭远程控制，别人连不进来");
        }));
        service.close();
        pipe->disconnectFromServer();
        window.close();
    }
#endif
}

TEST(DesktopHomeCard, OldHostOrServiceWithoutAcceptReportDisablesSwitchWithoutFakeClosed) {
    const FakeCores cores;
    cores.write("no-accept-cap.txt", "1");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    auto *allow = control<QCheckBox>(window, "allowRemote");
    auto *hostStatus = control<QLabel>(window, "hostStatus");
    auto *rail = control<ashdesk::RailStatus>(window, "railStatus");

    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return hostStatus->text() == QStringLiteral("主机运行中"); }));
    ASSERT_TRUE(waitUntil([&] { return !allow->isEnabled(); }));
    EXPECT_TRUE(allow->isChecked());
    EXPECT_TRUE(allow->toolTip().contains(QStringLiteral("版本太旧")));
    EXPECT_EQ(hostStatus->text(), QStringLiteral("主机运行中"));
    EXPECT_NE(rail->text(), QStringLiteral("已关闭"));

    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopSingleInstance, SecondLaunchAndConcurrentRaceActivateSinglePrimary) {
    QTemporaryDir dir;
    const QString cfgDir = dir.filePath(QStringLiteral("cfg"));
    ashdesk::SingleInstance primary(cfgDir);
    ASSERT_TRUE(primary.tryBecomePrimary());

    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    QObject::connect(&primary, &ashdesk::SingleInstance::activated, &window, &ashdesk::MainWindow::restoreFromTray);
    window.hide();
    ASSERT_FALSE(window.isVisible());

    ashdesk::SingleInstance secondary(cfgDir);
    EXPECT_FALSE(secondary.tryBecomePrimary());
    ASSERT_TRUE(waitUntil([&] { return window.isVisible(); }));
    window.close();

    // Concurrent race in a fresh directory: strictly one winner.
    const QString raceDir = dir.filePath(QStringLiteral("race"));
    ashdesk::SingleInstance a(raceDir);
    ashdesk::SingleInstance b(raceDir);
    const bool aWon = a.tryBecomePrimary();
    const bool bWon = b.tryBecomePrimary();
    EXPECT_NE(aWon, bWon);

    // Dead-PID stale lock recovery: orphaned lock file is automatically reaped.
    const QString staleDir = dir.filePath(QStringLiteral("stale"));
    ASSERT_TRUE(QDir().mkpath(staleDir));
    {
        QFile lockFile(QDir(staleDir).filePath(QStringLiteral("ashdesk-ui.lock")));
        ASSERT_TRUE(lockFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const QByteArray payload = QByteArray("99999999\n") +
                                   QCoreApplication::applicationName().toUtf8() + "\n" +
                                   QSysInfo::machineHostName().toUtf8() + "\n";
        lockFile.write(payload);
        lockFile.close();
    }
    ashdesk::SingleInstance recovered(staleDir);
    EXPECT_TRUE(recovered.tryBecomePrimary());
}

TEST(DesktopTray, IdleMenuHidesControlledGroupAndSyncsAllowSwitchAndAdaptiveCopy) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto *tray = window.findChild<QSystemTrayIcon *>("tray");
    if (!tray) GTEST_SKIP() << "no tray on this platform";
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    const CoreOutput hostOutput(host);

    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] {
        return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中") &&
               control<QLabel>(window, "localCode")->text() == QStringLiteral("123 456 789");
    }));

    EXPECT_TRUE(tray->isVisible());
    EXPECT_EQ(tray->toolTip(), QStringLiteral("AshDesk · 主机运行中 · 123 456 789"));
    auto *header = window.findChild<QAction *>("trayHeader");
    ASSERT_NE(header, nullptr);
    EXPECT_TRUE(header->text().contains(QStringLiteral("主机运行中 · 123 456 789")));

    auto *copyAct = window.findChild<QAction *>("trayCopy");
    ASSERT_NE(copyAct, nullptr);
    EXPECT_TRUE(copyAct->isEnabled());
    EXPECT_EQ(copyAct->text(), QStringLiteral("复制设备代码和密码"));
    copyAct->trigger();
    ASSERT_TRUE(waitUntil([&] {
        return QGuiApplication::clipboard()->text() == QStringLiteral("设备代码 123 456 789，密码 1234 5678");
    }));

    for (const char *hiddenWhenIdle : {"trayViewSession", "trayTrust", "trayDisconnect"}) {
        auto *act = window.findChild<QAction *>(QLatin1String(hiddenWhenIdle));
        ASSERT_NE(act, nullptr) << hiddenWhenIdle;
        EXPECT_FALSE(act->isVisible()) << hiddenWhenIdle;
    }
    auto *permsMenu = window.findChild<QMenu *>("trayPermissions");
    ASSERT_NE(permsMenu, nullptr);
    EXPECT_FALSE(permsMenu->menuAction()->isVisible());

    // 关掉临时密码：自适应为「复制设备代码」
    host->consume("@ui temp on=0 keep=0\n@ui password code=\n");
    EXPECT_EQ(copyAct->text(), QStringLiteral("复制设备代码"));
    QTest::qWait(50);
    copyAct->trigger();
    ASSERT_TRUE(waitUntil([&] {
        return QGuiApplication::clipboard()->text() == QStringLiteral("123 456 789");
    }));

    // 托盘关掉允许远程控制 -> 发送 accept off，同步主页开关并保留托盘可见
    auto *trayAllow = window.findChild<QAction *>("trayAllowRemote");
    ASSERT_NE(trayAllow, nullptr);
    EXPECT_TRUE(trayAllow->isChecked());
    trayAllow->trigger();
    ASSERT_TRUE(waitUntil([&] {
        return commandsSeen(hostOutput.text()).contains(QStringLiteral("accept off")) &&
               !trayAllow->isChecked() &&
               !control<QCheckBox>(window, "allowRemote")->isChecked();
    }));
    EXPECT_TRUE(tray->isVisible());
    EXPECT_EQ(tray->toolTip(), QStringLiteral("AshDesk · 已关闭远程控制，别人连不进来"));
    EXPECT_TRUE(header->text().contains(QStringLiteral("已关闭远程控制，别人连不进来")));

    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopTray, ControlledSessionShowsFourActionsCountsSessionAndSurvivesChildDialogInTray) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto *tray = window.findChild<QSystemTrayIcon *>("tray");
    if (!tray) GTEST_SKIP() << "no tray on this platform";
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");

    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));

    // 收进托盘并在后台关闭一个无父级子模态窗：quitOnLastWindowClosed=false 守护不退出应用
    window.close();
    EXPECT_FALSE(window.isVisible());
    EXPECT_FALSE(QGuiApplication::quitOnLastWindowClosed());
    {
        QDialog child;
        QTimer::singleShot(0, &child, &QDialog::accept);
        child.exec();
    }
    QTest::qWait(30);
    EXPECT_TRUE(tray->isVisible());
    EXPECT_TRUE(host->busy());

    host->consume("@ui phase=stream peer=192.0.2.7:50000 name=MacBook-Pro perms=control,files trust=1 dev=00112233445566778899aabbccddeeff\n");
    EXPECT_EQ(tray->toolTip(), QStringLiteral("AshDesk · 1 个会话 · MacBook-Pro 正在控制"));
    auto *menu = window.findChild<QMenu *>("trayMenu");
    ASSERT_NE(menu, nullptr);
    emit menu->aboutToShow();
    auto *secHeader = window.findChild<QAction *>("traySessionHeader");
    ASSERT_NE(secHeader, nullptr);
    EXPECT_TRUE(secHeader->isVisible());
    EXPECT_TRUE(secHeader->text().contains(QStringLiteral("MacBook-Pro 正在控制 · 00:"))) << secHeader->text().toStdString();
    emit menu->aboutToHide();

    for (const char *visibleWhenControlled : {"trayViewSession", "trayTrust", "trayDisconnect"}) {
        auto *act = window.findChild<QAction *>(QLatin1String(visibleWhenControlled));
        ASSERT_NE(act, nullptr) << visibleWhenControlled;
        EXPECT_TRUE(act->isVisible()) << visibleWhenControlled;
    }
    EXPECT_TRUE(window.findChild<QMenu *>("trayPermissions")->menuAction()->isVisible());

    control<QPushButton>(window, "nav1")->click();
    window.findChild<QAction *>("trayViewSession")->trigger();
    EXPECT_TRUE(window.isVisible());
    EXPECT_TRUE(QGuiApplication::quitOnLastWindowClosed());
    EXPECT_EQ(control<QStackedWidget>(window, "pages")->currentIndex(), 0);

    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopTray, TrayQuitWhileHiddenAndServiceAttachedDetachesCleanlyWithoutFlashing) {
#ifndef Q_OS_WIN
    GTEST_SKIP() << "The system service exists only on Windows";
#else
    const FakeCores cores;
    const QString svcName = QStringLiteral("AshDeskSvcTrayQuit%1").arg(QCoreApplication::applicationPid());
    QLocalServer::removeServer(svcName + QStringLiteral(".ui"));
    QLocalServer service;
    ASSERT_TRUE(service.listen(svcName + QStringLiteral(".ui")));

    QPointer<QLocalSocket> pipe;
    QByteArray pipeReceived;
    bool pipeDisconnected = false;
    QObject::connect(&service, &QLocalServer::newConnection, &service, [&] {
        pipe = service.nextPendingConnection();
        QObject::connect(pipe, &QLocalSocket::readyRead, pipe, [&] { pipeReceived += pipe->readAll(); });
        QObject::connect(pipe, &QLocalSocket::disconnected, pipe, [&] { pipeDisconnected = true; });
    });

    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    settings.setValue(QStringLiteral("serviceName"), svcName);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto *tray = window.findChild<QSystemTrayIcon *>("tray");
    if (!tray) GTEST_SKIP() << "no tray on this platform";
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    ASSERT_TRUE(waitUntil([&] { return pipe && host->attached(); }));
    pipe->write("@ui service agent=4242\n@ui phase=listening\n@ui number id=123456789\n");
    pipe->flush();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "localCode")->text() == QStringLiteral("123 456 789"); }));

    window.close();
    EXPECT_FALSE(window.isVisible());
    EXPECT_TRUE(tray->isVisible());
    EXPECT_TRUE(host->attached());
    EXPECT_TRUE(host->busy());

    struct ShowSpy final : public QObject {
        int showCount = 0;
        bool eventFilter(QObject *, QEvent *ev) override {
            if (ev->type() == QEvent::Show) ++showCount;
            return false;
        }
    } showSpy;
    window.installEventFilter(&showSpy);

    auto *quitAct = window.findChild<QAction *>("trayQuit");
    ASSERT_NE(quitAct, nullptr);
    quitAct->trigger();

    EXPECT_FALSE(window.isVisible());
    EXPECT_EQ(showSpy.showCount, 0);
    EXPECT_FALSE(tray->isVisible());
    EXPECT_FALSE(host->busy());
    EXPECT_FALSE(host->attached());
    EXPECT_TRUE(QGuiApplication::quitOnLastWindowClosed());
    ASSERT_TRUE(waitUntil([&] { return pipeDisconnected; }));
    EXPECT_FALSE(pipeReceived.contains("stop\n"));
#endif
}

TEST(DesktopTray, MidSessionPermissionGrantSyncsToTrayMenu) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto *tray = window.findChild<QSystemTrayIcon *>("tray");
    if (!tray) GTEST_SKIP() << "no tray on this platform";
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    const CoreOutput hostOutput(host);
    auto *permissions = window.findChild<QMenu *>("trayPermissions");
    ASSERT_NE(permissions, nullptr);

    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));

    host->consume("@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control type=desktop\n");
    EXPECT_EQ(permissions->actions().size(), 1);
    EXPECT_EQ(control<QLabel>(window, "hostStatus")->text(), QStringLiteral("被控中 · Laptop · 192.0.2.7:50000"));
    EXPECT_EQ(control<QLabel>(window, "hostDetail")->text(), QStringLiteral("控制"));
    auto *pauseBtn = control<QPushButton>(window, "pauseHostInput");
    auto *permsBtn = control<QPushButton>(window, "hostPermsPanel");
    EXPECT_TRUE(pauseBtn->isVisible());
    EXPECT_EQ(pauseBtn->text(), QStringLiteral("暂停对方键鼠"));
    EXPECT_TRUE(permsBtn->isVisible());

    host->consume("@ui stats fps=60 mbps=12.0 rtt_ms=1.0 loss=0.0 path=direct enc=1 cap=1 perms=control,files paused=1 dur=65\n");
    ASSERT_EQ(permissions->actions().size(), 2);
    EXPECT_EQ(permissions->actions()[0]->text(), QStringLiteral("控制"));
    EXPECT_TRUE(permissions->actions()[0]->isChecked());
    EXPECT_EQ(permissions->actions()[1]->text(), QStringLiteral("传文件"));
    EXPECT_TRUE(permissions->actions()[1]->isChecked());
    EXPECT_EQ(pauseBtn->text(), QStringLiteral("恢复对方键鼠"));
    EXPECT_EQ(control<QLabel>(window, "hostDuration")->text(), QStringLiteral("时长 01:05"));
    EXPECT_EQ(control<QLabel>(window, "hostDetail")->text(), QStringLiteral("控制、传文件"));

    pauseBtn->click();
    permsBtn->click();
    ASSERT_TRUE(waitUntil([&] {
        return hostOutput.text().contains("command pause toggle") && hostOutput.text().contains("command hbar perms");
    }));

    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopTray, RevokedPermissionSurvivesMidSessionGrantViaGrantedField) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto *tray = window.findChild<QSystemTrayIcon *>("tray");
    if (!tray) GTEST_SKIP() << "no tray on this platform";
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    const CoreOutput hostOutput(host);
    auto *permissions = window.findChild<QMenu *>("trayPermissions");
    ASSERT_NE(permissions, nullptr);

    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));

    host->consume("@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control,audio\n");
    ASSERT_EQ(permissions->actions().size(), 2);
    QAction *audioAct = permissions->actions()[1];
    EXPECT_EQ(audioAct->text(), QStringLiteral("声音"));
    EXPECT_TRUE(audioAct->isChecked());
    audioAct->trigger();
    ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command perm -audio"); }));
    host->consume("@ui stats fps=60 mbps=10.0 rtt_ms=1.0 loss=0.0 path=direct enc=1 cap=1 perms=control\n");

    // Re-emitting phase=stream with granted= retains revoked audio while exposing newly granted files
    host->consume("@ui phase=stream peer=192.0.2.7:50000 name=Laptop perms=control,files granted=control,files,audio\n");
    ASSERT_EQ(permissions->actions().size(), 3);
    EXPECT_EQ(permissions->actions()[0]->text(), QStringLiteral("控制"));
    EXPECT_TRUE(permissions->actions()[0]->isChecked());
    EXPECT_EQ(permissions->actions()[1]->text(), QStringLiteral("传文件"));
    EXPECT_TRUE(permissions->actions()[1]->isChecked());
    EXPECT_EQ(permissions->actions()[2]->text(), QStringLiteral("声音"));
    EXPECT_FALSE(permissions->actions()[2]->isChecked());
    permissions->actions()[2]->trigger();
    ASSERT_TRUE(waitUntil([&] { return hostOutput.text().contains("command perm +audio"); }));

    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopPresence, OfflineRelativeTimeFormatsEveryBucketAndClampsClockSkew) {
    const qint64 nowNoon = QDateTime(QDate(2026, 6, 15), QTime(14, 0, 0), QTimeZone::LocalTime).toSecsSinceEpoch();
    EXPECT_EQ(ashdesk::formatOfflineStatus(0, nowNoon), QStringLiteral("离线"));
    EXPECT_EQ(ashdesk::formatOfflineStatus(-10, nowNoon), QStringLiteral("离线"));
    // Clock skew (now < lastSeen) clamps cleanly to "离线 · 刚刚"
    EXPECT_EQ(ashdesk::formatOfflineStatus(nowNoon + 120, nowNoon), QStringLiteral("离线 · 刚刚"));
    EXPECT_EQ(ashdesk::formatOfflineStatus(nowNoon - 45, nowNoon), QStringLiteral("离线 · 刚刚"));
    EXPECT_EQ(ashdesk::formatOfflineStatus(nowNoon - 300, nowNoon), QStringLiteral("离线 · 5 分钟前"));
    EXPECT_EQ(ashdesk::formatOfflineStatus(nowNoon - 3 * 3600, nowNoon), QStringLiteral("离线 · 3 小时前"));

    const qint64 yesterdayLate =
        QDateTime(QDate(2026, 6, 14), QTime(22, 30, 0), QTimeZone::LocalTime).toSecsSinceEpoch();
    EXPECT_EQ(ashdesk::formatOfflineStatus(yesterdayLate, nowNoon), QStringLiteral("离线 · 昨天"));
    EXPECT_EQ(ashdesk::formatOfflineStatus(nowNoon - 5 * 86400, nowNoon), QStringLiteral("离线 · 5 天前"));

    const qint64 oldTs = QDateTime(QDate(2026, 5, 10), QTime(12, 0, 0), QTimeZone::LocalTime).toSecsSinceEpoch();
    EXPECT_EQ(ashdesk::formatOfflineStatus(oldTs, nowNoon), QStringLiteral("离线 · 2026-05-10"));
}

TEST(DesktopPresence, PausesWhenMinimizedHiddenOrBlurredCapsIdlePollsAndQueuesProbeNowSerially) {
    using ashdesk::ProbeController;
    ProbeController controller;
    controller.setCustomRendezvousServer(false);
    controller.setPollIntervalsForTest(25, 25, 20);

    int roundsRun = 0;
    int activeRuns = 0;
    int maxConcurrentRuns = 0;
    bool holdFirstBatch = true;
    bool forceSignalUnknown = true;
    bool directOfflineReply = false;
    std::function<void()> releaseHeldBatch;
    QStringList launchedBatches;

    controller.setProbeRunner(
        [&](const QStringList &batch, std::function<void(const ProbeController::ProbeReply &)> onReply,
            std::function<void()> onDone) {
            ++roundsRun;
            ++activeRuns;
            maxConcurrentRuns = std::max(maxConcurrentRuns, activeRuns);
            launchedBatches.append(batch.join(','));
            const auto finish = [&, batch, onReply, onDone] {
                for (const QString &addr : batch) {
                    if (addr.contains(u'@')) {
                        onReply({addr, false, !forceSignalUnknown, false, {}});
                    } else {
                        onReply({addr, !directOfflineReply, true, false, {}});
                    }
                }
                --activeRuns;
                onDone();
            };
            if (holdFirstBatch) {
                holdFirstBatch = false;
                releaseHeldBatch = finish;
                return;
            }
            finish();
        });

    controller.setActiveTargets({QStringLiteral("482113905@ashdesk.net:44100"), QStringLiteral("192.0.2.10:44100")});
    controller.setPollingAllowed(true);
    ASSERT_EQ(roundsRun, 1);

    // Serial guard: urgent probeNow while batch 1 is held does not spawn a second concurrent probe
    controller.probeNow({QStringLiteral("192.0.2.99:44100")}, ProbeController::ProbeReason::UserAddedDevice);
    EXPECT_EQ(roundsRun, 1);
    EXPECT_EQ(maxConcurrentRuns, 1);
    ASSERT_TRUE(releaseHeldBatch);
    releaseHeldBatch();

    ASSERT_TRUE(waitUntil([&] { return roundsRun >= 2; }));
    EXPECT_EQ(maxConcurrentRuns, 1);
    EXPECT_EQ(launchedBatches[1], QStringLiteral("192.0.2.99:44100"));

    // All signal targets known=0 triggers exponential backoff and stops after 3 builtin public idle rounds
    forceSignalUnknown = true;
    const int baseRounds = roundsRun;
    ASSERT_TRUE(waitUntil([&] { return controller.isPausedByIdleCap(); }));
    EXPECT_EQ(controller.idleRounds(), ProbeController::kMaxPublicIdleRounds);
    EXPECT_FALSE(controller.isPollTimerActive());
    const int cappedRounds = roundsRun;
    EXPECT_GE(cappedRounds, baseRounds + ProbeController::kMaxPublicIdleRounds);
    QTest::qWait(80);
    EXPECT_EQ(roundsRun, cappedRounds);

    // Re-activating resets idle cap and backoff; scheduled direct Online -> 1st miss stays Online, 2nd goes Offline
    forceSignalUnknown = false;
    controller.setPollingAllowed(false);
    controller.setPollingAllowed(true);
    EXPECT_EQ(controller.backoffFactor(), 1);
    EXPECT_EQ(controller.entryFor(QStringLiteral("192.0.2.10:44100")).state, ProbeController::PresenceState::Online);
    controller.setPollingAllowed(false);
    EXPECT_FALSE(controller.isPollTimerActive());

    directOfflineReply = true;
    controller.setPollingAllowed(true);
    // 1st scheduled miss keeps Online
    EXPECT_EQ(controller.entryFor(QStringLiteral("192.0.2.10:44100")).state, ProbeController::PresenceState::Online);
    // Wait for 2nd scheduled miss
    const int beforeSecondMiss = roundsRun;
    ASSERT_TRUE(waitUntil([&] { return roundsRun > beforeSecondMiss; }));
    EXPECT_EQ(controller.entryFor(QStringLiteral("192.0.2.10:44100")).state, ProbeController::PresenceState::Offline);

    // Custom rendezvous (10s base) reaches 8x (capped at 60s) on consecutive known=0 rounds,
    // and setActiveTargets while probing_ == true triggers immediate probeAgain_ without probeNow.
    controller.setPollingAllowed(false);
    controller.setCustomRendezvousServer(true);
    controller.setPollIntervalsForTest(20000, 10000, 20);
    forceSignalUnknown = true;
    int heldRuns = 0;
    std::function<void()> releaseTargetSwitch;
    controller.setProbeRunner(
        [&](const QStringList &batch, std::function<void(const ProbeController::ProbeReply &)> onReply,
            std::function<void()> onDone) {
            ++heldRuns;
            launchedBatches.append(batch.join(','));
            const auto finish = [&, batch, onReply, onDone] {
                for (const QString &addr : batch) {
                    onReply({addr, false, !forceSignalUnknown, false, {}});
                }
                onDone();
            };
            if (heldRuns == 1) {
                releaseTargetSwitch = finish;
                return;
            }
            finish();
        });
    controller.setActiveTargets({QStringLiteral("111222333@rdv.example:44100")});
    controller.setPollingAllowed(true);
    ASSERT_EQ(heldRuns, 1);
    controller.setActiveTargets({QStringLiteral("444555666@rdv.example:44100")});
    ASSERT_TRUE(releaseTargetSwitch);
    releaseTargetSwitch();
    ASSERT_TRUE(waitUntil([&] { return heldRuns >= 2; }));
    EXPECT_EQ(launchedBatches.constLast(), QStringLiteral("444555666@rdv.example:44100"));

    // Simulate 3 more all-known=0 rounds to step backoff 2 -> 4 -> 8 (capped at 60000 ms for 10s base)
    for (int step = 0; step < 3; ++step) {
        controller.setActiveTargets({QStringLiteral("%1@rdv.example:44100").arg(700000000 + step)}, true);
    }
    EXPECT_EQ(controller.backoffFactor(), 8);
    EXPECT_EQ(controller.currentPollIntervalMs(), ProbeController::kMaxPollBackoffMs);
    controller.stop();

    // UI 4-layer background pause inside MainWindow (minimize / hide / deactivate)
    QTemporaryDir dir;
    QSettings settings(dir.filePath(QStringLiteral("desktop.ini")), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, dir.path());
    window.show();
    EXPECT_TRUE(ashdesk::MainWindowTestAccess::probeController(window).isPollingAllowed());
    window.showMinimized();
    EXPECT_FALSE(ashdesk::MainWindowTestAccess::probeController(window).isPollingAllowed());
    window.showNormal();
    EXPECT_TRUE(ashdesk::MainWindowTestAccess::probeController(window).isPollingAllowed());
    window.hide();
    EXPECT_FALSE(ashdesk::MainWindowTestAccess::probeController(window).isPollingAllowed());
    window.show();
    EXPECT_TRUE(ashdesk::MainWindowTestAccess::probeController(window).isPollingAllowed());
    QEvent deactivate(QEvent::WindowDeactivate);
    QCoreApplication::sendEvent(&window, &deactivate);
    EXPECT_FALSE(ashdesk::MainWindowTestAccess::probeController(window).isPollingAllowed());
    QEvent activate(QEvent::WindowActivate);
    QCoreApplication::sendEvent(&window, &activate);
    EXPECT_TRUE(ashdesk::MainWindowTestAccess::probeController(window).isPollingAllowed());
    window.close();
}

TEST(DesktopPresence, ConnectButtonShowsSpinnerImmediatelyAndResetsOnCancelOrFinish) {
    const FakeCores cores;
    cores.write("probe.hold", {});
    cores.write("probe.txt",
                QStringLiteral("@ui probe addr=482113905@%1 online=1 name=LabNode busy=0\n")
                    .arg(ashdesk::signalServer(ashdesk::DesktopOptions{}))
                    .toUtf8());
    cores.write("known.txt", "trusted");

    const QString iniPath = cores.directory.filePath("desktop.ini");
    {
        QSettings legacy(iniPath, QSettings::IniFormat);
        legacy.setValue("meta/version", 2);
        ashdesk::saveRecent(legacy, {{"482113905", {}, {}}});
    }
    ASSERT_TRUE(ashdesk::prepareSettings(iniPath).isEmpty());
    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto *home = control<ashdesk::DeviceCollectionView>(window, "homeDevices");
    auto *statusLbl = home->findChild<QLabel *>(QStringLiteral("deviceStatus-482113905"));
    ASSERT_NE(statusLbl, nullptr);
    EXPECT_EQ(statusLbl->text(), QStringLiteral("查询中"));
    EXPECT_EQ(statusLbl->toolTip(), QStringLiteral("正在查询在线状态"));

    cores.remove("probe.hold");
    ASSERT_TRUE(waitUntil([&] {
        auto *lbl = home->findChild<QLabel *>(QStringLiteral("deviceStatus-482113905"));
        return lbl && lbl->text() == QStringLiteral("在线");
    }));

    QPushButton *connBtn = home->connectButton(QStringLiteral("482113905"));
    ASSERT_NE(connBtn, nullptr);
    connBtn->click();

    QPushButton *connectingBtn = home->connectButton(QStringLiteral("482113905"));
    ASSERT_NE(connectingBtn, nullptr);
    EXPECT_EQ(connectingBtn->text(), QStringLiteral("连接中"));
    EXPECT_FALSE(connectingBtn->isEnabled());
    EXPECT_TRUE(connectingBtn->property("aria-busy").toBool());
    EXPECT_FALSE(connectingBtn->icon().isNull());
    EXPECT_TRUE(connectingBtn->accessibleName().startsWith(QStringLiteral("正在连接 ")));
    EXPECT_FALSE(ashdesk::MainWindowTestAccess::probeController(window).isPollingAllowed());

    // Cancel immediately -> button resets back to enabled "连接"
    control<QPushButton>(window, "cancelConnect")->click();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    QPushButton *afterCancelBtn = home->connectButton(QStringLiteral("482113905"));
    ASSERT_NE(afterCancelBtn, nullptr);
    EXPECT_EQ(afterCancelBtn->text(), QStringLiteral("连接"));
    EXPECT_TRUE(afterCancelBtn->isEnabled());
    EXPECT_TRUE(ashdesk::MainWindowTestAccess::probeController(window).isPollingAllowed());

    // Connect again and wait for @ui phase=stream -> lastSeenOnlineAt persists; then stop -> Connect resets
    afterCancelBtn->click();
    ASSERT_TRUE(waitUntil([&] {
        const ashdesk::DeviceRecord *rec = ashdesk::MainWindowTestAccess::deviceBook(window).findByKey("482113905");
        return rec && rec->lastSeenOnlineAt > 0;
    }));
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));

    QPushButton *restoredBtn = home->connectButton(QStringLiteral("482113905"));
    ASSERT_NE(restoredBtn, nullptr);
    EXPECT_EQ(restoredBtn->text(), QStringLiteral("连接"));
    EXPECT_TRUE(restoredBtn->isEnabled());
    EXPECT_TRUE(ashdesk::MainWindowTestAccess::probeController(window).isPollingAllowed());
    window.close();
}

TEST(DesktopWakeOnLan, WakeButtonAppearsOnlyWhenOfflineWithMacAndPeerAllowed) {
    const FakeCores cores;
    cores.write("probe.txt",
                "@ui probe addr=192.0.2.10:44100 online=1 name=OnlineMac busy=0\n"
                "@ui probe addr=192.0.2.11:44100 online=0\n"
                "@ui probe addr=192.0.2.12:44100 online=0\n"
                "@ui probe addr=192.0.2.13:44100 online=0\n");

    const QString iniPath = cores.directory.filePath(QStringLiteral("desktop.ini"));
    {
        ashdesk::DeviceBook book;
        book.upsertManual(QStringLiteral("192.0.2.10:44100"), 44100, QStringLiteral("DevOnline"), {});
        book.updateWakeInfo(QStringLiteral("192.0.2.10:44100"), true, QStringLiteral("AA:BB:CC:DD:EE:01"),
                            QStringLiteral("192.0.2.10/24"));

        book.upsertManual(QStringLiteral("192.0.2.11:44100"), 44100, QStringLiteral("DevNoMac"), {});
        book.updateWakeInfo(QStringLiteral("192.0.2.11:44100"), true, QString(), QString());

        book.upsertManual(QStringLiteral("192.0.2.12:44100"), 44100, QStringLiteral("DevDisallowed"), {});
        book.updateWakeInfo(QStringLiteral("192.0.2.12:44100"), false, QStringLiteral("AA:BB:CC:DD:EE:02"),
                            QStringLiteral("192.0.2.12/24"));
        if (ashdesk::DeviceRecord *dis = book.findMutableByKey(QStringLiteral("192.0.2.12:44100"))) {
            dis->macAddress = QStringLiteral("AA:BB:CC:DD:EE:02");
        }

        book.upsertManual(QStringLiteral("192.0.2.13:44100"), 44100, QStringLiteral("DevWakeable"), {});
        book.updateWakeInfo(QStringLiteral("192.0.2.13:44100"), true, QStringLiteral("AA:BB:CC:DD:EE:03"),
                            QStringLiteral("192.0.2.13/24"));

        QSettings saveSettings(iniPath, QSettings::IniFormat);
        saveSettings.setValue(QStringLiteral("meta/version"), ashdesk::kSettingsVersion);
        ASSERT_TRUE(book.save(saveSettings));
    }

    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav1")->click();
    auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    ASSERT_TRUE(waitUntil([&] {
        auto *lbl = all->findChild<QLabel *>(QStringLiteral("deviceStatus-192_0_2_13_44100"));
        return lbl && lbl->text() == QStringLiteral("离线");
    }));

    EXPECT_EQ(all->connectButton(QStringLiteral("192.0.2.10:44100"))->text(), QStringLiteral("连接"));
    EXPECT_EQ(all->connectButton(QStringLiteral("192.0.2.11:44100"))->text(), QStringLiteral("连接"));
    EXPECT_EQ(all->connectButton(QStringLiteral("192.0.2.12:44100"))->text(), QStringLiteral("连接"));
    QPushButton *wakeBtn = all->connectButton(QStringLiteral("192.0.2.13:44100"));
    ASSERT_NE(wakeBtn, nullptr);
    EXPECT_EQ(wakeBtn->text(), QStringLiteral("唤醒"));
    EXPECT_EQ(wakeBtn->accessibleName(), QStringLiteral("唤醒 DevWakeable"));

    // Simulate receiving @ui wol-info on active client session -> DeviceBook updates metadata
    cores.write("known.txt", "trusted");
    all->connectButton(QStringLiteral("192.0.2.10:44100"))->click();
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    ASSERT_TRUE(waitUntil([&] { return client->busy(); }));
    client->consume("@ui wol-info wake=1 mac=11:22:33:44:55:66 ip=10.0.0.5 prefix=24\n");
    const ashdesk::DeviceRecord *updated =
        ashdesk::MainWindowTestAccess::deviceBook(window).findByKey(QStringLiteral("192.0.2.10:44100"));
    ASSERT_NE(updated, nullptr);
    EXPECT_TRUE(updated->peerWakeAllowed);
    EXPECT_EQ(updated->macAddress, QStringLiteral("11:22:33:44:55:66"));
    EXPECT_EQ(updated->broadcastAddr, QStringLiteral("10.0.0.5/24"));

    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    window.close();
}

TEST(DesktopWakeOnLan, WakeLifecycleUsesSerialProbeNowEvenWhenBlurredAndTransitionsToOnlineOrTimeoutDialog) {
    const QString probeTarget = QStringLiteral("482113905@") + ashdesk::signalServer(ashdesk::DesktopOptions{});
    const FakeCores cores;
    cores.write("probe.txt", QStringLiteral("@ui probe addr=%1 online=0\n").arg(probeTarget).toUtf8());
    cores.write("wake.txt", "@ui wol ok=1 local=0 relay=0 status=no-neighbor\n");

    const QString iniPath = cores.directory.filePath(QStringLiteral("desktop.ini"));
    {
        ashdesk::DeviceBook book;
        book.upsertManual(QStringLiteral("482113905"), 44100, QStringLiteral("OfficeNode"), {});
        book.updateWakeInfo(QStringLiteral("482113905"), true, QStringLiteral("AA:BB:CC:DD:EE:FF"),
                            QStringLiteral("192.168.1.50/24"));
        QSettings saveSettings(iniPath, QSettings::IniFormat);
        saveSettings.setValue(QStringLiteral("meta/version"), ashdesk::kSettingsVersion);
        ASSERT_TRUE(book.save(saveSettings));
    }

    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav1")->click();
    auto *all = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    ASSERT_TRUE(waitUntil([&] {
        QPushButton *btn = all->connectButton(QStringLiteral("482113905"));
        return btn && btn->text() == QStringLiteral("唤醒");
    }));

    // 1. Click "唤醒" -> Sending phase + blur window
    const qsizetype probesBeforeWake = cores.probes().size();
    all->connectButton(QStringLiteral("482113905"))->click();
    EXPECT_EQ(all->findChild<QLabel *>(QStringLiteral("deviceStatus-482113905"))->text(),
              QStringLiteral("正在发送唤醒"));
    QPushButton *sendingBtn = all->connectButton(QStringLiteral("482113905"));
    ASSERT_NE(sendingBtn, nullptr);
    EXPECT_EQ(sendingBtn->text(), QStringLiteral("唤醒中"));
    EXPECT_FALSE(sendingBtn->isEnabled());
    EXPECT_EQ(sendingBtn->accessibleName(), QStringLiteral("正在唤醒 OfficeNode"));

    ASSERT_TRUE(waitUntil([&] {
        for (const QString &call : cores.calls()) {
            if (call.startsWith(QStringLiteral("--wake 482113905 --wol-mac AA:BB:CC:DD:EE:FF"))) return true;
        }
        return false;
    }));

    QEvent deactivate(QEvent::WindowDeactivate);
    QCoreApplication::sendEvent(&window, &deactivate);
    EXPECT_FALSE(ashdesk::MainWindowTestAccess::probeController(window).isPollingAllowed());

    // 2. Advance 3.1s -> Waiting ("等待上线" + "已等 0:03"), still probes serially via probeNow while blurred
    auto &wakeCtrl = ashdesk::MainWindowTestAccess::wakeController(window);
    wakeCtrl.advanceTimeForTest(3100);
    EXPECT_EQ(all->findChild<QLabel *>(QStringLiteral("deviceStatus-482113905"))->text(),
              QStringLiteral("等待上线"));
    auto *elapsedLbl = all->findChild<QLabel *>(QStringLiteral("deviceWakeElapsed-482113905"));
    ASSERT_NE(elapsedLbl, nullptr);
    EXPECT_EQ(elapsedLbl->text(), QStringLiteral("已等 0:03"));
    ASSERT_TRUE(waitUntil([&] { return cores.probes().size() > probesBeforeWake; }));

    // 3. Branch A: peer comes online -> returns immediately to "在线" + "连接"
    cores.write("probe.txt", QStringLiteral("@ui probe addr=%1 online=1 busy=0\n").arg(probeTarget).toUtf8());
    wakeCtrl.advanceTimeForTest(3000);
    ASSERT_TRUE(waitUntil([&] {
        auto *lbl = all->findChild<QLabel *>(QStringLiteral("deviceStatus-482113905"));
        QPushButton *btn = all->connectButton(QStringLiteral("482113905"));
        return lbl && lbl->text() == QStringLiteral("在线") && btn && btn->text() == QStringLiteral("连接") &&
               btn->isEnabled();
    }));

    // 4. Branch B: peer goes offline again, wake times out at 120s -> "没能唤醒" + "看原因" + "重试"
    cores.write("probe.txt", QStringLiteral("@ui probe addr=%1 online=0\n").arg(probeTarget).toUtf8());
    ashdesk::MainWindowTestAccess::probeController(window).probeNow(
        {probeTarget}, ashdesk::ProbeController::ProbeReason::ManualRefresh);
    ASSERT_TRUE(waitUntil([&] {
        QPushButton *btn = all->connectButton(QStringLiteral("482113905"));
        return btn && btn->text() == QStringLiteral("唤醒");
    }));

    all->connectButton(QStringLiteral("482113905"))->click();
    ASSERT_TRUE(waitUntil([&] {
        return wakeCtrl.sessionFor(QStringLiteral("482113905")).lastAckStatus == QLatin1String("no-neighbor");
    }));
    wakeCtrl.advanceTimeForTest(2100);
    wakeCtrl.advanceTimeForTest(120000);
    EXPECT_EQ(all->findChild<QLabel *>(QStringLiteral("deviceStatus-482113905"))->text(),
              QStringLiteral("没能唤醒"));
    auto *whyBtn = all->findChild<QPushButton *>(QStringLiteral("deviceWakeWhy-482113905"));
    ASSERT_NE(whyBtn, nullptr);
    EXPECT_EQ(whyBtn->text(), QStringLiteral("看原因"));
    QPushButton *retryRowBtn = all->connectButton(QStringLiteral("482113905"));
    ASSERT_NE(retryRowBtn, nullptr);
    EXPECT_EQ(retryRowBtn->text(), QStringLiteral("重试"));
    EXPECT_EQ(retryRowBtn->accessibleName(), QStringLiteral("重新唤醒 OfficeNode"));

    // Open "看原因" dialog and click "再试一次" -> back to Sending, then peer reports status=disabled -> no dead Retry UI
    whyBtn->click();
    auto *dlg = window.findChild<ashdesk::WakeFailedDialog *>(QStringLiteral("wakeFailedDialog"));
    ASSERT_NE(dlg, nullptr);
    EXPECT_TRUE(dlg->isVisible());
    EXPECT_FALSE(dlg->retryButton()->isHidden());
    EXPECT_EQ(control<QLabel>(*dlg, "wakeFailedTitle")->text(), QStringLiteral("没能唤醒「OfficeNode」"));
    EXPECT_EQ(control<QLabel>(*dlg, "wakeReason0")->text(),
              QStringLiteral("• 同一局域网里没有开着的 AshDesk 设备可以代发"));
    EXPECT_TRUE(control<QLabel>(*dlg, "wakeReason0")->font().bold());
    EXPECT_EQ(control<QLabel>(*dlg, "wakeReason1")->text(), QStringLiteral("• 对方没开「允许网络唤醒本机」"));
    EXPECT_EQ(control<QLabel>(*dlg, "wakeReason2")->text(), QStringLiteral("• 没有记录对方的网卡地址"));

    cores.write("wake.txt", "@ui wol ok=0 local=0 relay=0 status=disabled\n");
    dlg->retryButton()->click();
    EXPECT_FALSE(dlg->isVisible());
    EXPECT_EQ(all->findChild<QLabel *>(QStringLiteral("deviceStatus-482113905"))->text(),
              QStringLiteral("正在发送唤醒"));

    ASSERT_TRUE(waitUntil([&] {
        const auto s = wakeCtrl.sessionFor(QStringLiteral("482113905"));
        const auto *rec = ashdesk::MainWindowTestAccess::deviceBook(window).findByKey(QStringLiteral("482113905"));
        return s.phase == ashdesk::WakeController::Phase::Failed &&
               s.lastAckStatus == QLatin1String("disabled") &&
               rec && !rec->peerWakeAllowed;
    }));
    EXPECT_EQ(all->connectButton(QStringLiteral("482113905")), nullptr);
    auto *whyDisabledBtn = all->findChild<QPushButton *>(QStringLiteral("deviceWakeWhy-482113905"));
    ASSERT_NE(whyDisabledBtn, nullptr);
    whyDisabledBtn->click();
    EXPECT_TRUE(dlg->isVisible());
    EXPECT_TRUE(dlg->retryButton()->isHidden());
    EXPECT_EQ(control<QLabel>(*dlg, "wakeReason0")->text(), QStringLiteral("• 对方没开「允许网络唤醒本机」"));
    EXPECT_TRUE(control<QLabel>(*dlg, "wakeReason0")->font().bold());
    dlg->closeButton()->click();
    EXPECT_FALSE(dlg->isVisible());
    window.close();
}

TEST(DesktopWakeOnLan, AllowWakeOnLanSwitchTogglesPipeCommandAndDisplaysPowerManagementNote) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath(QStringLiteral("desktop.ini")), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    control<QPushButton>(window, "nav3")->click();
    auto *wolToggle = control<ashdesk::ToggleSwitch>(window, "allowWakeOnLan");
    auto *wolNote = control<QFrame>(window, "wolPowerNote");
    EXPECT_TRUE(wolToggle->isChecked());
    EXPECT_TRUE(wolNote->isHidden());

    ashdesk::DesktopOptions opts;
    EXPECT_TRUE(opts.wakeOnLan);
    EXPECT_FALSE(ashdesk::hostArguments(opts).contains(QStringLiteral("--no-wol")));
    opts.wakeOnLan = false;
    EXPECT_TRUE(ashdesk::hostArguments(opts).contains(QStringLiteral("--no-wol")));

    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    const CoreOutput hostOutput(host);
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "hostStatus")->text() == QStringLiteral("主机运行中"); }));

    cores.write("wol-pm-off.txt", "1");
    wolToggle->click();
    ASSERT_TRUE(waitUntil([&] { return commandsSeen(hostOutput.text()).contains(QStringLiteral("wol off")); }));
    EXPECT_FALSE(ashdesk::DesktopOptions::load(settings).wakeOnLan);
    EXPECT_TRUE(wolNote->isHidden());

    wolToggle->click();
    ASSERT_TRUE(waitUntil([&] { return commandsSeen(hostOutput.text()).contains(QStringLiteral("wol allow")); }));
    ASSERT_TRUE(waitUntil([&] { return !wolNote->isHidden(); }));

    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopServerKey, BuiltInServerDisablesKeyFieldAndCustomServerWarnsWhenEmpty) {
    const FakeCores cores;
    cores.write("netdiag.txt", "@ui diag item=verdict value=direct level=good reason=direct\n");
    cores.write("probe.txt", "@ui probe addr=482113905@rv.example:44200 online=1 busy=0\n");

    const QString iniPath = cores.directory.filePath(QStringLiteral("desktop.ini"));
    {
        ashdesk::DeviceBook book;
        book.upsertManual(QStringLiteral("482113905"), 44100, QStringLiteral("CustomPeer"), {});
        QSettings initSettings(iniPath, QSettings::IniFormat);
        initSettings.setValue(QStringLiteral("meta/version"), ashdesk::kSettingsVersion);
        ASSERT_TRUE(book.save(initSettings));
    }

    {
        QSettings settings(iniPath, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        window.show();
        control<QPushButton>(window, "nav3")->click();

        auto *rv = control<QLineEdit>(window, "rendezvous");
        auto *relay = control<QLineEdit>(window, "relayServer");
        auto *skey = control<QLineEdit>(window, "serverKey");
        auto *acct = control<QLineEdit>(window, "accountServer");
        auto *missingNote = control<QFrame>(window, "serverKeyMissingNote");
        auto *errorNote = control<QFrame>(window, "serverKeyErrorNote");

        EXPECT_TRUE(rv->text().isEmpty());
        EXPECT_EQ(rv->placeholderText(), QStringLiteral("内置服务器"));
        EXPECT_FALSE(skey->isEnabled());
        EXPECT_EQ(skey->placeholderText(), QStringLiteral("内置服务器自动校验，不用填"));
        EXPECT_TRUE(missingNote->isHidden());
        EXPECT_TRUE(errorNote->isHidden());

        ashdesk::DesktopOptions builtinOpts;
        EXPECT_TRUE(ashdesk::isBuiltInServer(QString()));
        EXPECT_TRUE(ashdesk::isBuiltInServer(QStringLiteral("5.253.17.21")));
        EXPECT_TRUE(ashdesk::isBuiltInServer(QStringLiteral("5.253.17.21:44200")));
        EXPECT_FALSE(ashdesk::hostArguments(builtinOpts).contains(QStringLiteral("--server-key")));
        EXPECT_FALSE(ashdesk::numberArguments({QStringLiteral("123456789"), {}}, builtinOpts)
                         .contains(QStringLiteral("--server-key")));

        // Custom signaling without key shows amber missing-key warning
        rv->setText(QStringLiteral("rv.example:44200"));
        EXPECT_TRUE(skey->isEnabled());
        EXPECT_EQ(skey->placeholderText(), QStringLiteral("自建服务器的密钥"));
        EXPECT_FALSE(missingNote->isHidden());
        EXPECT_TRUE(errorNote->isHidden());

        // Filling key, relay, and account server clears warning and persists
        const QString fakeKey = QStringLiteral("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=");
        skey->setText(fakeKey);
        relay->setText(QStringLiteral("relay.example:44200"));
        acct->setText(QStringLiteral("https://acct.example"));
        EXPECT_TRUE(missingNote->isHidden());
        EXPECT_TRUE(errorNote->isHidden());

        // Diagnostics and probe carry --relay and --server-key; redaction hides --server-key / serverKey=
        control<QPushButton>(window, "advNav6")->click();
        control<QPushButton>(window, "startNetdiag")->click();
        ASSERT_TRUE(waitUntil([&] {
            for (const QString &call : cores.calls()) {
                if (call.contains(QStringLiteral("--netdiag")) &&
                    call.contains(QStringLiteral("--relay relay.example:44200")) &&
                    call.contains(QStringLiteral("--server-key ") + fakeKey)) {
                    return true;
                }
            }
            return false;
        }));
        control<QPushButton>(window, "nav1")->click();
        EXPECT_TRUE(waitUntil([&] {
            for (const QString &p : cores.probes()) {
                if (p.contains(QStringLiteral("--relay relay.example:44200")) &&
                    p.contains(QStringLiteral("--server-key ") + fakeKey)) {
                    return true;
                }
            }
            return false;
        }));

        const ashdesk::DesktopOptions loaded = ashdesk::DesktopOptions::load(settings);
        EXPECT_EQ(loaded.rendezvous, QStringLiteral("rv.example:44200"));
        EXPECT_EQ(loaded.relayServer, QStringLiteral("relay.example:44200"));
        EXPECT_EQ(loaded.serverKey, fakeKey);
        EXPECT_EQ(loaded.accountServer, QStringLiteral("https://acct.example"));
        EXPECT_TRUE(ashdesk::hostArguments(loaded).contains(QStringLiteral("--relay")));
        EXPECT_TRUE(ashdesk::hostArguments(loaded).contains(QStringLiteral("--server-key")));
        const auto svcArgs = ashdesk::serviceHostArguments(loaded, cores.directory.filePath("data"));
        ASSERT_TRUE(svcArgs.has_value());
        EXPECT_TRUE(svcArgs->contains(QStringLiteral("--relay")));
        EXPECT_TRUE(svcArgs->contains(QStringLiteral("--server-key")));
        EXPECT_TRUE(ashdesk::numberArguments({QStringLiteral("482113905"), {}}, loaded)
                        .contains(QStringLiteral("--server-key")));

        const QString redactedCmd = ashdesk::redactSecrets(
            QStringLiteral("adrd_client --connect 482113905@rv.example:44200 --server-key ") + fakeKey);
        EXPECT_FALSE(redactedCmd.contains(fakeKey));
        EXPECT_TRUE(redactedCmd.contains(QStringLiteral("<已隐藏>")));
        const QString redactedIni = ashdesk::redactSecrets(QStringLiteral("serverKey=") + fakeKey);
        EXPECT_FALSE(redactedIni.contains(fakeKey));
        window.close();
    }

    // Reopen window -> all 4 fields restore cleanly; clearing rendezvous hides key & omits --server-key
    QSettings reopenedSettings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow reopened(reopenedSettings, cores.directory.path(), cores.directory.filePath("data"));
    reopened.show();
    control<QPushButton>(reopened, "nav3")->click();
    auto *rv = control<QLineEdit>(reopened, "rendezvous");
    auto *skey = control<QLineEdit>(reopened, "serverKey");
    EXPECT_EQ(rv->text(), QStringLiteral("rv.example:44200"));
    EXPECT_EQ(control<QLineEdit>(reopened, "relayServer")->text(), QStringLiteral("relay.example:44200"));
    EXPECT_EQ(skey->text(), QStringLiteral("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="));
    EXPECT_EQ(control<QLineEdit>(reopened, "accountServer")->text(), QStringLiteral("https://acct.example"));

    rv->clear();
    EXPECT_FALSE(skey->isEnabled());
    EXPECT_TRUE(skey->text().isEmpty());
    EXPECT_TRUE(ashdesk::effectiveServerKey(ashdesk::DesktopOptions::load(reopenedSettings)).isEmpty());

    const QString expectedKey = QStringLiteral("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=");
    rv->setText(QStringLiteral("rv.example:44200"));
    EXPECT_TRUE(skey->isEnabled());
    EXPECT_EQ(skey->text(), expectedKey);
    EXPECT_EQ(ashdesk::DesktopOptions::load(reopenedSettings).serverKey, expectedKey);
    reopened.close();
}

TEST(DesktopServerKey, WrongServerKeyShowsFailedOverlayAndOpensNetworkSettingsWithRedField) {
    const FakeCores cores;
    cores.write("presence.txt", "@ui error=36 text=wrong\\sserver\\skey\n");

    QSettings settings(cores.directory.filePath(QStringLiteral("desktop.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("network/rendezvous"), QStringLiteral("rv.example:44200"));
    settings.setValue(QStringLiteral("network/serverKey"),
                      QStringLiteral("BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB="));
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    control<QLineEdit>(window, "address")->setText(QStringLiteral("482 113 905"));
    control<QPushButton>(window, "connect")->click();

    auto *failed = control<QWidget>(window, "connectFailedDialog");
    ASSERT_TRUE(waitUntil([&] { return failed->isVisible(); }));
    EXPECT_EQ(control<QLabel>(*failed, "dialogTitle")->text(), QStringLiteral("服务器密钥不对"));
    auto *openBtn = control<QPushButton>(*failed, "openKeySettings");
    EXPECT_TRUE(openBtn->isVisible());

    openBtn->click();
    EXPECT_FALSE(failed->isVisible());
    EXPECT_EQ(control<QStackedWidget>(window, "pages")->currentIndex(), 3);
    EXPECT_EQ(control<QStackedWidget>(window, "advStack")->currentIndex(), 0);

    auto *skey = control<QLineEdit>(window, "serverKey");
    auto *errorNote = control<QFrame>(window, "serverKeyErrorNote");
    EXPECT_TRUE(skey->property("invalid").toBool());
    EXPECT_FALSE(errorNote->isHidden());
    EXPECT_EQ(control<QLabel>(*errorNote, "serverKeyErrorNoteText")->text(),
              QStringLiteral("服务器密钥不对，已停止连接"));

    skey->setText(QStringLiteral("CCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCC="));
    EXPECT_FALSE(skey->property("invalid").toBool());
    EXPECT_TRUE(errorNote->isHidden());
    window.close();
}

TEST(DesktopServerKey, HostAndServicePipePropagateWrongServerKeyState) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath(QStringLiteral("desktop.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("network/rendezvous"), QStringLiteral("rv.example:44200"));
    settings.setValue(QStringLiteral("network/serverKey"),
                      QStringLiteral("DDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDD="));
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav3")->click();

    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return host->busy(); }));

    auto *skey = control<QLineEdit>(window, "serverKey");
    auto *errorNote = control<QFrame>(window, "serverKeyErrorNote");
    host->consume("@ui server-key ok=0\n");
    EXPECT_TRUE(skey->property("invalid").toBool());
    EXPECT_FALSE(errorNote->isHidden());

    host->consume("@ui server-key ok=1\n");
    EXPECT_FALSE(skey->property("invalid").toBool());
    EXPECT_TRUE(errorNote->isHidden());

    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopConfigImport, ParsesEncodedKeyValueJsonAndIniConfigsAndRejectsCorruptedPayloads) {
    ashdesk::DesktopOptions base;
    base.rendezvous = QStringLiteral("rv.corp.example:44200");
    base.relayServer = QStringLiteral("relay.corp.example:44200");
    base.serverKey = QStringLiteral("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=");
    base.accountServer = QStringLiteral("https://api.corp.example");

    const QString encoded = ashdesk::encodeConfigString(base);
    EXPECT_TRUE(encoded.startsWith(QStringLiteral("ashcfg1_")));
    EXPECT_FALSE(encoded.contains(u'+'));
    EXPECT_FALSE(encoded.contains(u'/'));
    EXPECT_FALSE(encoded.contains(u'='));

    ashdesk::ServerConfigPatch patch;
    ASSERT_TRUE(ashdesk::parseConfigString(encoded, patch));
    EXPECT_EQ(patch.rendezvous, base.rendezvous);
    EXPECT_EQ(patch.relayServer, base.relayServer);
    EXPECT_EQ(patch.serverKey, base.serverKey);
    EXPECT_EQ(patch.accountServer, base.accountServer);
    EXPECT_EQ(ashdesk::abbreviateServerKey(base.serverKey), QStringLiteral("AAAAAAAA…AAAA="));

    // key=value format & clearing rendezvous clears serverKey
    ashdesk::ServerConfigPatch kvPatch;
    ASSERT_TRUE(ashdesk::parseConfigString(
        QStringLiteral("host=rv2.example:44200,key=BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB="), kvPatch));
    EXPECT_EQ(kvPatch.rendezvous, QStringLiteral("rv2.example:44200"));
    EXPECT_EQ(kvPatch.serverKey, QStringLiteral("BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB="));
    EXPECT_FALSE(kvPatch.relayServer.has_value());

    ashdesk::ServerConfigPatch builtinPatch;
    ASSERT_TRUE(ashdesk::parseConfigString(QStringLiteral("{\"rv\":\"\"}"), builtinPatch));
    EXPECT_EQ(builtinPatch.rendezvous, QString());
    EXPECT_EQ(builtinPatch.serverKey, QString());

    // Config files: JSON, INI, and oversized/invalid rejection
    QTemporaryDir tmpDir;
    ASSERT_TRUE(tmpDir.isValid());
    const QString jsonFile = tmpDir.filePath(QStringLiteral("srv.json"));
    {
        QFile f(jsonFile);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("{\"host\":\"rv-file.example:44200\",\"relay\":\"[2001:db8::1]:44200\",\"api\":\"api.example:8443\"}");
    }
    ashdesk::ServerConfigPatch filePatch;
    ASSERT_TRUE(ashdesk::parseConfigFile(jsonFile, filePatch));
    EXPECT_EQ(filePatch.rendezvous, QStringLiteral("rv-file.example:44200"));
    EXPECT_EQ(filePatch.relayServer, QStringLiteral("[2001:db8::1]:44200"));
    EXPECT_EQ(filePatch.accountServer, QStringLiteral("api.example:8443"));

    const QString iniFile = tmpDir.filePath(QStringLiteral("srv.ini"));
    {
        QSettings ini(iniFile, QSettings::IniFormat);
        ini.setValue(QStringLiteral("network/rendezvous"), QStringLiteral("rv-ini.example:44200"));
        ini.setValue(QStringLiteral("network/serverKey"), QStringLiteral("CCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCC="));
        ini.sync();
    }
    ashdesk::ServerConfigPatch iniPatch;
    ASSERT_TRUE(ashdesk::parseConfigFile(iniFile, iniPatch));
    EXPECT_EQ(iniPatch.rendezvous, QStringLiteral("rv-ini.example:44200"));
    EXPECT_EQ(iniPatch.serverKey, QStringLiteral("CCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCC="));

    const QString bigFile = tmpDir.filePath(QStringLiteral("too_big.json"));
    {
        QFile f(bigFile);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(65 * 1024, 'a'));
    }
    EXPECT_FALSE(ashdesk::parseConfigFile(bigFile, filePatch));

    // Reject truncated, unknown B2 fields (proxy/transport/allow_insecure_tls), bad port, bad key, empty object
    EXPECT_FALSE(ashdesk::parseConfigString(encoded.left(encoded.size() - 3), patch));
    EXPECT_FALSE(ashdesk::parseConfigString(QStringLiteral("{}"), patch));
    EXPECT_FALSE(ashdesk::parseConfigString(QStringLiteral("{\"rv\":\"rv.example\",\"proxy\":\"socks5://127.0.0.1:1080\"}"), patch));
    EXPECT_FALSE(ashdesk::parseConfigString(QStringLiteral("{\"rv\":\"rv.example\",\"transport\":\"ws\"}"), patch));
    EXPECT_FALSE(ashdesk::parseConfigString(QStringLiteral("{\"rv\":\"rv.example\",\"allow_insecure_tls\":\"1\"}"), patch));
    EXPECT_FALSE(ashdesk::parseConfigString(QStringLiteral("{\"rv\":\"rv.example:99999\"}"), patch));
    EXPECT_FALSE(ashdesk::parseConfigString(QStringLiteral("{\"rv\":\"rv.example\",\"key\":\"not-a-valid-key\"}"), patch));
}

TEST(DesktopConfigImport, ExtractsConfigFromRenamedExecutableIgnoringBrowserDuplicateSuffixes) {
    ashdesk::DesktopOptions seed;
    seed.rendezvous = QStringLiteral("rv-rename.example:44200");
    seed.serverKey = QStringLiteral("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=");
    const QString ashcfg = ashdesk::encodeConfigString(seed);

    ashdesk::ServerConfigPatch out;
    ASSERT_TRUE(ashdesk::extractConfigFromName(
        QStringLiteral("C:/Users/İsmail/下载目录/ashdesk--%1-- (1).exe").arg(ashcfg), out));
    EXPECT_EQ(out.rendezvous, seed.rendezvous);
    EXPECT_EQ(out.serverKey, seed.serverKey);

    ashdesk::ServerConfigPatch kvOut;
    ASSERT_TRUE(ashdesk::extractConfigFromName(
        QStringLiteral("ashdesk-host=rv-kv.example:44200,key=BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB= (2) - 副本.exe"),
        kvOut));
    EXPECT_EQ(kvOut.rendezvous, QStringLiteral("rv-kv.example:44200"));
    EXPECT_EQ(kvOut.serverKey, QStringLiteral("BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB="));

    ashdesk::ServerConfigPatch bundleOut;
    bool fromPreset = false;
    ASSERT_TRUE(ashdesk::discoverLaunchConfigPatch(
        QStringLiteral("/Users/İsmail/桌面/AshDesk--%1--.app/Contents/MacOS/AshDesk").arg(ashcfg),
        QString(), bundleOut, fromPreset));
    EXPECT_FALSE(fromPreset);
    EXPECT_EQ(bundleOut.rendezvous, seed.rendezvous);

    // P-A102-1 Option A: launch sheet opens on Step 2 confirm, and dismissing once writes digest so it never nags again
    const FakeCores cores;
    QSettings settings(cores.directory.filePath(QStringLiteral("desktop.ini")), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    ASSERT_TRUE(window.offerConfigPatch(out, false));
    auto *dlg = window.findChild<ashdesk::ImportConfigDialog *>(QStringLiteral("importConfigDialogContent"));
    ASSERT_NE(dlg, nullptr);
    EXPECT_TRUE(dlg->isVisible());
    EXPECT_EQ(dlg->currentStep(), 1);
    EXPECT_EQ(control<QLabel>(*dlg, "importConfirmHeading")->text(), QStringLiteral("会改这些设置，其他不变："));
    control<QPushButton>(*dlg, "importConfirmCancel")->click();
    EXPECT_FALSE(dlg->isVisible());
    EXPECT_FALSE(settings.value(QStringLiteral("network/appliedPresetHash")).toString().isEmpty());
    EXPECT_FALSE(window.offerConfigPatch(out, false));
    window.close();
}

TEST(DesktopConfigImport, ImportDialogPreviewsDiffPreservesUnmentionedSettingsAndReconnectsHost) {
    const FakeCores cores;
    const QString iniPath = cores.directory.filePath(QStringLiteral("desktop.ini"));
    QSettings settings(iniPath, QSettings::IniFormat);
    settings.setValue(QStringLiteral("network/rendezvous"), QStringLiteral("old-rv.example:44200"));
    settings.setValue(QStringLiteral("network/relay"), QStringLiteral("keep-relay.example:44200"));
    settings.setValue(QStringLiteral("network/serverKey"), QStringLiteral("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="));
    settings.setValue(QStringLiteral("network/accountServer"), QStringLiteral("https://keep-api.example"));

    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return host->busy() && !cores.calls().isEmpty(); }));
    const qsizetype callsBefore = cores.calls().size();

    control<QPushButton>(window, "importConfig")->click();
    auto *dlg = window.findChild<ashdesk::ImportConfigDialog *>(QStringLiteral("importConfigDialogContent"));
    ASSERT_NE(dlg, nullptr);
    ASSERT_TRUE(dlg->isVisible());
    EXPECT_EQ(dlg->currentStep(), 0);

    // Invalid string -> red border + inline error
    auto *paste = control<QPlainTextEdit>(*dlg, "importConfigPaste");
    paste->setPlainText(QStringLiteral("ashcfg1_broken_truncated"));
    control<QPushButton>(*dlg, "importNext")->click();
    EXPECT_EQ(dlg->currentStep(), 0);
    EXPECT_TRUE(paste->property("invalid").toBool());
    EXPECT_EQ(control<QLabel>(*dlg, "importConfigError")->text(),
              QStringLiteral("看不懂这段配置。确认复制完整，或者改用配置文件"));

    // Valid partial patch (rv + key only)
    const QString newKey = QStringLiteral("12345678ABCDEFGHIJKLMNOPQRSTUVWXYZ0123ABCDE=");
    ashdesk::ServerConfigPatch partial;
    partial.rendezvous = QStringLiteral("new-rv.example:44200");
    partial.serverKey = newKey;
    const QString partialStr = ashdesk::encodeConfigPatch(partial);
    paste->setPlainText(partialStr);
    EXPECT_FALSE(paste->property("invalid").toBool());
    control<QPushButton>(*dlg, "importNext")->click();
    ASSERT_EQ(dlg->currentStep(), 1);
    EXPECT_EQ(control<QLabel>(*dlg, "importConfirmHeading")->text(), QStringLiteral("会改这些设置，其他不变："));
    EXPECT_NE(dlg->findChild<QFrame *>(QStringLiteral("importDiffRow-0")), nullptr);
    EXPECT_NE(dlg->findChild<QFrame *>(QStringLiteral("importDiffRow-1")), nullptr);
    EXPECT_EQ(dlg->findChild<QFrame *>(QStringLiteral("importDiffRow-2")), nullptr);
    EXPECT_EQ(control<QLabel>(*dlg, "importDiffTo-1")->text(), QStringLiteral("12345678…BCDE="));
    EXPECT_TRUE(control<QLabel>(*dlg, "importDiffFrom-0")->font().strikeOut());

    // Back -> Next -> Import
    control<QPushButton>(*dlg, "importBack")->click();
    EXPECT_EQ(dlg->currentStep(), 0);
    control<QPushButton>(*dlg, "importNext")->click();
    ASSERT_EQ(dlg->currentStep(), 1);
    control<QPushButton>(*dlg, "importConfirm")->click();
    ASSERT_EQ(dlg->currentStep(), 2);
    EXPECT_EQ(control<QLabel>(*dlg, "importDoneStatus")->text(),
              QStringLiteral("已导入 2 项设置，正在重新连接服务器"));
    control<QPushButton>(*dlg, "importDone")->click();
    EXPECT_FALSE(dlg->isVisible());

    // Unmentioned fields kept intact; network widgets updated; running host restarted with new --rendezvous and --server-key
    EXPECT_EQ(control<QLineEdit>(window, "rendezvous")->text(), QStringLiteral("new-rv.example:44200"));
    EXPECT_EQ(control<QLineEdit>(window, "relayServer")->text(), QStringLiteral("keep-relay.example:44200"));
    EXPECT_EQ(control<QLineEdit>(window, "serverKey")->text(), newKey);
    EXPECT_EQ(control<QLineEdit>(window, "accountServer")->text(), QStringLiteral("https://keep-api.example"));
    ASSERT_TRUE(waitUntil([&] {
        const QStringList all = cores.calls();
        for (qsizetype i = callsBefore; i < all.size(); ++i) {
            if (all.at(i).contains(QStringLiteral("--rendezvous new-rv.example:44200")) &&
                all.at(i).contains(QStringLiteral("--server-key ") + newKey)) {
                return true;
            }
        }
        return false;
    }));

    // Identical patch shows no-op message + Done button
    control<QPushButton>(window, "importConfig")->click();
    paste->setPlainText(partialStr);
    control<QPushButton>(*dlg, "importNext")->click();
    ASSERT_EQ(dlg->currentStep(), 1);
    EXPECT_EQ(control<QLabel>(*dlg, "importConfirmHeading")->text(),
              QStringLiteral("当前已经是这套设置，无需改动"));
    EXPECT_EQ(control<QPushButton>(*dlg, "importConfirm")->text(), QStringLiteral("完成"));
    control<QPushButton>(*dlg, "importConfirm")->click();
    EXPECT_FALSE(dlg->isVisible());

    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopCrossServer, CrossServerTargetConnectsOnceWithoutModifyingSavedSettings) {
    // Unit parsing & error cases (+ preserved, %3D decoded, @public?key rejected)
    ashdesk::NumberTarget parsed;
    QString err;
    ASSERT_TRUE(ashdesk::parseCrossServerTarget(
        QStringLiteral("482 113 905@rv.example:44200?key=YWJjZGVmZ2hpamtsbW5vcHFyc3R1dnd4eXoxMjM0NTY%3D&relay=[2001:db8::1]:44200"),
        parsed, err));
    EXPECT_EQ(parsed.number, QStringLiteral("482113905"));
    EXPECT_EQ(parsed.server, QStringLiteral("rv.example:44200"));
    EXPECT_EQ(parsed.serverKey, QStringLiteral("YWJjZGVmZ2hpamtsbW5vcHFyc3R1dnd4eXoxMjM0NTY="));
    EXPECT_EQ(parsed.relay, QStringLiteral("[2001:db8::1]:44200"));

    ashdesk::NumberTarget plusKey;
    ASSERT_TRUE(ashdesk::parseCrossServerTarget(
        QStringLiteral("482113905@rv.example?key=A+B/CDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcde="), plusKey, err));
    EXPECT_TRUE(plusKey.serverKey.contains(u'+'));

    EXPECT_FALSE(ashdesk::parseCrossServerTarget(QStringLiteral("482113905@public?key=AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="),
                                                 parsed, err));
    EXPECT_EQ(err, QStringLiteral("服务器密钥格式不对"));

    const FakeCores cores;
    const QString iniPath = cores.directory.filePath(QStringLiteral("desktop.ini"));
    const QString keyA = QStringLiteral("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=");
    const QString keyB = QStringLiteral("BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB=");
    QSettings settings(iniPath, QSettings::IniFormat);
    settings.setValue(QStringLiteral("network/rendezvous"), QStringLiteral("a.example:44200"));
    settings.setValue(QStringLiteral("network/serverKey"), keyA);

    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    control<QLineEdit>(window, "address")->setText(QStringLiteral("987 654 321@b.example:44200?key=") + keyB);
    control<QPushButton>(window, "connect")->click();

    ASSERT_TRUE(waitUntil([&] { return !cores.connections().isEmpty(); }));
    const QString conn1 = cores.connections().last();
    EXPECT_TRUE(conn1.contains(QStringLiteral("--connect 987654321@b.example:44200")));
    EXPECT_TRUE(conn1.contains(QStringLiteral("--server-key ") + keyB));
    auto *connDlg = control<QWidget>(window, "connectingDialog");
    EXPECT_EQ(control<QLabel>(*connDlg, "dialogTitle")->text(), QStringLiteral("987 654 321@b.example:44200"));
    EXPECT_FALSE(control<QLabel>(*connDlg, "dialogTitle")->text().contains(keyB));

    control<QPushButton>(window, "cancelConnect")->click();
    ASSERT_TRUE(waitUntil([&] { return !control<ashdesk::CoreProcess>(window, "clientCore")->busy(); }));

    // Global desktop.ini remains unchanged on server A
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).rendezvous, QStringLiteral("a.example:44200"));
    EXPECT_EQ(ashdesk::DesktopOptions::load(settings).serverKey, keyA);

    // @public uses built-in rendezvous and omits A's --server-key
    const qsizetype beforePub = cores.connections().size();
    control<QLineEdit>(window, "address")->setText(QStringLiteral("987654321@public"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return cores.connections().size() > beforePub; }));
    const QString connPub = cores.connections().last();
    EXPECT_TRUE(connPub.contains(QStringLiteral("--connect 987654321@5.253.17.21:44200")));
    EXPECT_FALSE(connPub.contains(QStringLiteral("--server-key")));
    control<QPushButton>(window, "cancelConnect")->click();
    ASSERT_TRUE(waitUntil([&] { return !control<ashdesk::CoreProcess>(window, "clientCore")->busy(); }));
    window.close();
}

TEST(DesktopCrossServer, CrossServerWithoutKeyShowsWarningAndRequiresConfirmation) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath(QStringLiteral("desktop.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("network/rendezvous"), QStringLiteral("a.example:44200"));
    settings.setValue(QStringLiteral("network/serverKey"), QStringLiteral("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="));

    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto *addr = control<QLineEdit>(window, "address");
    auto *errLbl = control<QLabel>(window, "addressError");
    auto *connBtn = control<QPushButton>(window, "connect");
    addr->setText(QStringLiteral("987 654 321@b.example:44200"));
    EXPECT_FALSE(errLbl->isHidden());
    EXPECT_EQ(errLbl->text(), QStringLiteral("未填写服务器密钥，不校验服务器身份"));
    EXPECT_TRUE(errLbl->property("warn").toBool());
    EXPECT_TRUE(connBtn->isEnabled());

    // Clicking connect opens D-6 modal without launching adrd_client
    connBtn->click();
    auto *confirmDlg = window.findChild<ashdesk::CrossServerConfirmDialog *>(QStringLiteral("crossServerConfirmDialogContent"));
    ASSERT_NE(confirmDlg, nullptr);
    EXPECT_TRUE(confirmDlg->isVisible());
    EXPECT_EQ(control<QLabel>(*confirmDlg, "crossServerConfirmTitle")->text(),
              QStringLiteral("不校验服务器身份继续连接？"));
    EXPECT_TRUE(cores.connections().isEmpty());

    // Cancel aborts launch
    control<QPushButton>(*confirmDlg, "crossServerConfirmCancel")->click();
    EXPECT_FALSE(confirmDlg->isVisible());
    EXPECT_TRUE(cores.connections().isEmpty());

    // Continue launches adrd_client without --server-key
    connBtn->click();
    ASSERT_TRUE(confirmDlg->isVisible());
    control<QPushButton>(*confirmDlg, "crossServerConfirmContinue")->click();
    EXPECT_FALSE(confirmDlg->isVisible());
    ASSERT_TRUE(waitUntil([&] { return !cores.connections().isEmpty(); }));
    const QString conn = cores.connections().last();
    EXPECT_TRUE(conn.contains(QStringLiteral("--connect 987654321@b.example:44200")));
    EXPECT_FALSE(conn.contains(QStringLiteral("--server-key")));
    control<QPushButton>(window, "cancelConnect")->click();
    ASSERT_TRUE(waitUntil([&] { return !control<ashdesk::CoreProcess>(window, "clientCore")->busy(); }));
    window.close();
}

TEST(DesktopProxy, ArgumentsAndServiceBoundary) {
    ashdesk::DesktopOptions offOpts;
    EXPECT_FALSE(ashdesk::isProxyActive(offOpts));
    EXPECT_FALSE(ashdesk::hostArguments(offOpts).contains(QStringLiteral("--proxy")));
    EXPECT_FALSE(ashdesk::numberArguments({QStringLiteral("482113905"), {}}, offOpts).contains(QStringLiteral("--proxy")));
    EXPECT_FALSE(ashdesk::clientArguments({QStringLiteral("192.0.2.10"), 44100}, offOpts).contains(QStringLiteral("--proxy")));
    EXPECT_FALSE(ashdesk::directArguments({QStringLiteral("192.0.2.10"), 44100}, false, offOpts).contains(QStringLiteral("--proxy")));

    // Valid & invalid proxy address formats
    QString norm, err;
    EXPECT_TRUE(ashdesk::validProxyAddress(QStringLiteral("127.0.0.1:1080"), &norm, &err));
    EXPECT_EQ(norm, QStringLiteral("127.0.0.1:1080"));
    EXPECT_TRUE(ashdesk::validProxyAddress(QStringLiteral("[::1]:8080"), &norm, &err));
    EXPECT_EQ(norm, QStringLiteral("[::1]:8080"));
    EXPECT_FALSE(ashdesk::validProxyAddress(QStringLiteral("127.0.0.1"), &norm, &err));
    EXPECT_FALSE(ashdesk::validProxyAddress(QStringLiteral("socks5://127.0.0.1:1080"), &norm, &err));
    EXPECT_FALSE(ashdesk::validProxyAddress(QStringLiteral("127.0.0.1:65536"), &norm, &err));

    // SOCKS5 / HTTP / HTTPS + username + stored password
    for (int ptype : {1, 2, 3}) {
        ashdesk::DesktopOptions opts;
        opts.proxyType = ptype;
        opts.proxyAddress = (ptype == 3) ? QStringLiteral("proxy.example.com:443") : QStringLiteral("127.0.0.1:1080");
        opts.proxyUsername = QStringLiteral("alice");
        opts.proxyPasswordSaved = true;
        ASSERT_TRUE(ashdesk::isProxyActive(opts));

        const QString expectedUri = ashdesk::proxySchemeName(ptype) + QStringLiteral("://") + opts.proxyAddress;
        for (const QStringList &args : {
                 ashdesk::clientArguments({QStringLiteral("127.0.0.1"), 44100}, opts),
                 ashdesk::numberArguments({QStringLiteral("482113905"), {}}, opts),
                 ashdesk::directArguments({QStringLiteral("127.0.0.1"), 44100}, false, opts),
                 ashdesk::hostArguments(opts),
             }) {
            const qsizetype pxIdx = args.indexOf(QStringLiteral("--proxy"));
            ASSERT_GE(pxIdx, 0);
            EXPECT_EQ(args.value(pxIdx + 1), expectedUri);
            const qsizetype uIdx = args.indexOf(QStringLiteral("--proxy-user"));
            ASSERT_GE(uIdx, 0);
            EXPECT_EQ(args.value(uIdx + 1), QStringLiteral("alice"));
            EXPECT_TRUE(args.contains(QStringLiteral("--proxy-pass-stored")));
        }

        // Stored proxy secret cannot run under LocalSystem service; passwordless proxy works normally
        EXPECT_FALSE(ashdesk::serviceHostArguments(opts, QStringLiteral("C:/ProgramData/AshDesk")).has_value());
        opts.proxyPasswordSaved = false;
        const auto svcArgs = ashdesk::serviceHostArguments(opts, QStringLiteral("C:/ProgramData/AshDesk"));
        ASSERT_TRUE(svcArgs.has_value());
        EXPECT_TRUE(svcArgs->contains(QStringLiteral("--proxy")));
    }

    // Netdiag and Probe pass --proxy*
    const FakeCores cores;
    cores.write("netdiag.txt", "@ui diag item=verdict value=tcp level=info reason=proxy\n");
    cores.write("probe.txt", "@ui probe addr=482113905@5.253.17.21:44200 online=1 busy=0\n");
    const QString iniPath = cores.directory.filePath(QStringLiteral("desktop.ini"));
    {
        ashdesk::DeviceBook book;
        book.upsertManual(QStringLiteral("482113905"), 44100, QStringLiteral("ProxyPeer"), {});
        QSettings initSettings(iniPath, QSettings::IniFormat);
        initSettings.setValue(QStringLiteral("meta/version"), ashdesk::kSettingsVersion);
        ASSERT_TRUE(book.save(initSettings));
    }
    QSettings settings(iniPath, QSettings::IniFormat);
    settings.setValue(QStringLiteral("network/proxyType"), 1);
    settings.setValue(QStringLiteral("network/proxyAddress"), QStringLiteral("127.0.0.1:1080"));
    settings.setValue(QStringLiteral("network/proxyUsername"), QStringLiteral("alice"));
    settings.setValue(QStringLiteral("network/proxyPasswordSaved"), true);
    ASSERT_TRUE(QDir(cores.directory.filePath(QStringLiteral("data"))).mkpath(QStringLiteral(".")));
    {
        QFile dpapi(cores.directory.filePath(QStringLiteral("data/proxy.dpapi")));
        ASSERT_TRUE(dpapi.open(QIODevice::WriteOnly));
        dpapi.write("ADPX1:secret");
    }

    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav6")->click();
    control<QPushButton>(window, "startNetdiag")->click();
    ASSERT_TRUE(waitUntil([&] {
        const QStringList calls = cores.calls();
        return std::any_of(calls.cbegin(), calls.cend(), [](const QString &call) {
            return call.contains(QStringLiteral("--netdiag")) &&
                   call.contains(QStringLiteral("--proxy socks5://127.0.0.1:1080")) &&
                   call.contains(QStringLiteral("--proxy-user alice")) &&
                   call.contains(QStringLiteral("--proxy-pass-stored"));
        });
    }));
    control<QPushButton>(window, "nav0")->click();
    ashdesk::MainWindowTestAccess::probeController(window).probeNow(
        {QStringLiteral("482113905@5.253.17.21:44200")}, ashdesk::ProbeController::ProbeReason::ManualRefresh);
    ASSERT_TRUE(waitUntil([&] {
        const QStringList probes = cores.probes();
        return std::any_of(probes.cbegin(), probes.cend(), [](const QString &call) {
            return call.contains(QStringLiteral("--proxy socks5://127.0.0.1:1080")) &&
                   call.contains(QStringLiteral("--proxy-pass-stored"));
        });
    }));
    window.close();
}

TEST(DesktopProxy, SettingsUiAndSecretPipe) {
    const FakeCores cores;
    const QString iniPath = cores.directory.filePath(QStringLiteral("desktop.ini"));
    QSettings settings(iniPath, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto *routeAuto = control<QPushButton>(window, "routeAuto");
    auto *routeRelay = control<QPushButton>(window, "routeRelay");
    EXPECT_TRUE(routeAuto->isChecked());
    EXPECT_TRUE(routeAuto->isEnabled());

    control<QPushButton>(window, "nav3")->click();
    auto *pxOff = control<QPushButton>(window, "proxyOff");
    auto *pxHttp = control<QPushButton>(window, "proxyHttp");
    auto *pxHttps = control<QPushButton>(window, "proxyHttps");
    auto *pxAddr = control<QLineEdit>(window, "proxyAddress");
    auto *pxUser = control<QLineEdit>(window, "proxyUsername");
    auto *pxPass = control<QLineEdit>(window, "proxyPassword");
    auto *pxClear = control<QPushButton>(window, "proxyPasswordClear");
    auto *pxDownNote = control<QFrame>(window, "proxyDownNote");

    EXPECT_TRUE(pxOff->isChecked());
    EXPECT_FALSE(pxAddr->isEnabled());
    EXPECT_FALSE(pxUser->isEnabled());
    EXPECT_FALSE(pxPass->isEnabled());
    EXPECT_TRUE(pxClear->isHidden());

    pxHttp->click();
    EXPECT_TRUE(pxAddr->isEnabled());
    EXPECT_EQ(pxAddr->placeholderText(), QStringLiteral("主机:端口，如 127.0.0.1:8080"));
    pxHttps->click();
    EXPECT_EQ(pxAddr->placeholderText(), QStringLiteral("主机:端口，如 proxy.example.com:443"));

    // Invalid proxy address shows red border + inline error
    pxAddr->setText(QStringLiteral("127.0.0.1"));
    EXPECT_TRUE(pxAddr->property("invalid").toBool());
    EXPECT_FALSE(pxDownNote->isHidden());

    // Valid address clears error, locks home route to 仅中转, and strips pasted socks5:// scheme
    pxAddr->setText(QStringLiteral("socks5://127.0.0.1:1080"));
    EXPECT_EQ(pxAddr->text(), QStringLiteral("127.0.0.1:1080"));
    EXPECT_TRUE(control<QPushButton>(window, "proxySocks5")->isChecked());
    EXPECT_FALSE(pxAddr->property("invalid").toBool());
    EXPECT_TRUE(pxDownNote->isHidden());
    EXPECT_TRUE(routeRelay->isChecked());
    EXPECT_FALSE(routeAuto->isEnabled());
    EXPECT_FALSE(routeRelay->isEnabled());

    // Non-loopback direct IP connection blocked while proxy active (both home input & LAN tab connectDirect)
    control<QLineEdit>(window, "address")->setText(QStringLiteral("198.51.100.42:44100"));
    control<QPushButton>(window, "connect")->click();
    EXPECT_TRUE(cores.connections().isEmpty());

    cores.write("lan.txt", "@ui lan ip=192.168.1.50 port=44100 code= name=LANBox busy=0 closed=0\n");
    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "devTabLan")->click();
    auto *devicesView = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    ASSERT_TRUE(waitUntil([&] { return devicesView->connectButton(QStringLiteral("192.168.1.50:44100")) != nullptr; }));
    devicesView->connectButton(QStringLiteral("192.168.1.50:44100"))->click();
    EXPECT_TRUE(cores.connections().isEmpty());
    control<QPushButton>(window, "nav3")->click();

    // Password goes via stdin to --proxy-secret-set, never into argv or desktop.ini
    pxUser->setText(QStringLiteral("bob"));
    pxPass->setText(QStringLiteral("SuperSecretPx!"));
    emit pxPass->editingFinished();
    ASSERT_TRUE(waitUntil([&] {
        return !pxClear->isHidden() && pxPass->placeholderText() == QStringLiteral("已保存（输入新密码可替换）");
    }));
    EXPECT_TRUE(pxPass->text().isEmpty());
    EXPECT_TRUE(cores.typed().contains(QStringLiteral("SuperSecretPx!")));
    for (const QString &call : cores.calls()) {
        EXPECT_FALSE(call.contains(QStringLiteral("SuperSecretPx!")));
    }
    QFile iniFile(iniPath);
    ASSERT_TRUE(iniFile.open(QIODevice::ReadOnly));
    EXPECT_FALSE(iniFile.readAll().contains("SuperSecretPx!"));

    // Clear password removes proxy.dpapi and resets placeholder
    pxClear->click();
    ASSERT_TRUE(waitUntil([&] {
        return pxClear->isHidden() && pxPass->placeholderText() == QStringLiteral("密码");
    }));

    pxOff->click();
    EXPECT_TRUE(routeAuto->isChecked());
    EXPECT_TRUE(routeAuto->isEnabled());
    window.close();
}

TEST(DesktopProxy, ProxyDownAndAuthErrorStates) {
    const FakeCores cores;
    QSettings settings(cores.directory.filePath(QStringLiteral("desktop.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("network/proxyType"), 1);
    settings.setValue(QStringLiteral("network/proxyAddress"), QStringLiteral("127.0.0.1:1080"));
    settings.setValue(QStringLiteral("network/proxyUsername"), QStringLiteral("alice"));
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    // 1. Client @ui error=37 -> ProxyDown failure card -> 去设置 focuses proxyAddress and lights red banner
    cores.write("presence.txt", "@ui error=37 proxy=127.0.0.1:1080 text=proxy\\sdown\n");
    control<QLineEdit>(window, "address")->setText(QStringLiteral("482 113 905"));
    control<QPushButton>(window, "connect")->click();

    auto *failed = control<QWidget>(window, "connectFailedDialog");
    ASSERT_TRUE(waitUntil([&] { return failed->isVisible(); }));
    EXPECT_EQ(control<QLabel>(*failed, "dialogTitle")->text(), QStringLiteral("连不上代理"));
    EXPECT_EQ(control<QLabel>(*failed, "failBody")->text(),
              QStringLiteral("代理 127.0.0.1:1080 没有回应。检查代理地址，或者先不用代理。"));
    auto *openBtn = control<QPushButton>(*failed, "openKeySettings");
    ASSERT_TRUE(openBtn->isVisible());
    openBtn->click();
    EXPECT_FALSE(failed->isVisible());

    auto *pxAddr = control<QLineEdit>(window, "proxyAddress");
    auto *pxDownNote = control<QFrame>(window, "proxyDownNote");
    EXPECT_TRUE(pxAddr->property("invalid").toBool());
    EXPECT_FALSE(pxDownNote->isHidden());
    EXPECT_EQ(control<QLabel>(*pxDownNote, "proxyDownNoteText")->text(),
              QStringLiteral("连不上代理 127.0.0.1:1080，AshDesk 现在连不上服务器"));

    pxAddr->setText(QStringLiteral("127.0.0.1:1081"));
    EXPECT_FALSE(pxAddr->property("invalid").toBool());
    EXPECT_TRUE(pxDownNote->isHidden());

    // 2. Client @ui error=38 -> ProxyAuth failure card -> 去设置 lights proxyAuthNote; editing user clears
    cores.write("presence.txt", "@ui error=38 text=proxy\\sauth\n");
    control<QPushButton>(window, "nav0")->click();
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return failed->isVisible(); }));
    EXPECT_EQ(control<QLabel>(*failed, "dialogTitle")->text(), QStringLiteral("代理认证失败"));
    EXPECT_EQ(control<QLabel>(*failed, "failBody")->text(),
              QStringLiteral("代理不接受这组用户名和密码。"));
    openBtn->click();

    auto *pxUser = control<QLineEdit>(window, "proxyUsername");
    auto *pxAuthNote = control<QFrame>(window, "proxyAuthNote");
    EXPECT_TRUE(pxUser->property("invalid").toBool());
    EXPECT_FALSE(pxAuthNote->isHidden());
    EXPECT_EQ(control<QLabel>(*pxAuthNote, "proxyAuthNoteText")->text(),
              QStringLiteral("代理认证失败，检查用户名和密码"));

    pxUser->setText(QStringLiteral("charlie"));
    EXPECT_FALSE(pxUser->property("invalid").toBool());
    EXPECT_TRUE(pxAuthNote->isHidden());

    // 3. Host @ui proxy ok=0 / ok=1 propagation
    auto *host = control<ashdesk::CoreProcess>(window, "hostCore");
    control<QPushButton>(window, "startHost")->click();
    ASSERT_TRUE(waitUntil([&] { return host->busy(); }));
    host->consume("@ui proxy ok=0 reason=down addr=127.0.0.1:1081\n");
    EXPECT_FALSE(pxDownNote->isHidden());
    host->consume("@ui proxy ok=0 reason=auth\n");
    EXPECT_TRUE(pxDownNote->isHidden());
    EXPECT_FALSE(pxAuthNote->isHidden());
    host->consume("@ui proxy ok=1\n");
    EXPECT_TRUE(pxAuthNote->isHidden());

    host->stop();
    ASSERT_TRUE(waitUntil([&] { return !host->busy(); }));
    window.close();
}

TEST(DesktopTransport, SwitchesNotesAndPersistence) {
    ashdesk::DesktopOptions def;
    EXPECT_FALSE(def.useWebSocket);
    EXPECT_FALSE(def.disableUdp);
    EXPECT_FALSE(def.allowInsecureTls);
    EXPECT_TRUE(def.lanDiscovery);
    EXPECT_FALSE(ashdesk::hostArguments(def).contains(QStringLiteral("--ws")));
    EXPECT_FALSE(ashdesk::hostArguments(def).contains(QStringLiteral("--disable-udp")));
    EXPECT_FALSE(ashdesk::hostArguments(def).contains(QStringLiteral("--insecure-tls")));
    EXPECT_FALSE(ashdesk::hostArguments(def).contains(QStringLiteral("--no-lan-disc")));
    EXPECT_FALSE(ashdesk::numberArguments({QStringLiteral("482113905"), {}}, def).contains(QStringLiteral("--ws")));

    const FakeCores cores;
    const QString iniPath = cores.directory.filePath(QStringLiteral("desktop.ini"));
    {
        QSettings settings(iniPath, QSettings::IniFormat);
        ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
        window.show();

        auto *routeAuto = control<QPushButton>(window, "routeAuto");
        auto *routeRelay = control<QPushButton>(window, "routeRelay");
        EXPECT_TRUE(routeAuto->isChecked());
        EXPECT_TRUE(routeAuto->isEnabled());

        control<QPushButton>(window, "nav3")->click();
        control<QPushButton>(window, "advNav1")->click();

        auto *ws = control<QCheckBox>(window, "useWebSocket");
        auto *noUdp = control<QCheckBox>(window, "disableUdp");
        auto *insecure = control<QCheckBox>(window, "allowInsecureTls");
        auto *lanDisc = control<QCheckBox>(window, "lanDiscovery");
        auto *tcpNote = control<QFrame>(window, "tcpOnlyNote");
        auto *tcpNoteText = control<QLabel>(window, "tcpOnlyNoteText");
        auto *tlsNote = control<QFrame>(window, "insecureTlsNote");

        EXPECT_TRUE(tcpNote->isHidden());
        EXPECT_TRUE(tlsNote->isHidden());
        EXPECT_TRUE(lanDisc->isChecked());

        noUdp->click();
        EXPECT_FALSE(tcpNote->isHidden());
        EXPECT_EQ(tcpNoteText->text(), QStringLiteral("无法 UDP 打洞，直连成功率下降，更多连接会走中转"));
        EXPECT_TRUE(routeRelay->isChecked());
        EXPECT_FALSE(routeAuto->isEnabled());

        ws->click();
        EXPECT_FALSE(tcpNote->isHidden());
        EXPECT_EQ(tcpNoteText->text(), QStringLiteral("经 WebSocket 走中继，无法建立 P2P 直连，延迟可能升高"));

        insecure->click();
        EXPECT_FALSE(tlsNote->isHidden());

        lanDisc->click();
        EXPECT_FALSE(lanDisc->isChecked());
        window.close();
    }

    QSettings reopenedSettings(iniPath, QSettings::IniFormat);
    const ashdesk::DesktopOptions loaded = ashdesk::DesktopOptions::load(reopenedSettings);
    EXPECT_TRUE(loaded.useWebSocket);
    EXPECT_TRUE(loaded.disableUdp);
    EXPECT_TRUE(loaded.allowInsecureTls);
    EXPECT_FALSE(loaded.lanDiscovery);
    EXPECT_TRUE(ashdesk::hostArguments(loaded).contains(QStringLiteral("--ws")));
    EXPECT_FALSE(ashdesk::hostArguments(loaded).contains(QStringLiteral("--disable-udp")));
    EXPECT_TRUE(ashdesk::hostArguments(loaded).contains(QStringLiteral("--insecure-tls")));
    EXPECT_TRUE(ashdesk::hostArguments(loaded).contains(QStringLiteral("--no-lan-disc")));
    EXPECT_TRUE(ashdesk::numberArguments({QStringLiteral("482113905"), {}}, loaded).contains(QStringLiteral("--ws")));
    EXPECT_TRUE(ashdesk::numberArguments({QStringLiteral("482113905"), {}}, loaded).contains(QStringLiteral("--insecure-tls")));

    // Fake client WS stream reports "已连接 · WebSocket 中转" & tls-fallback toast
    cores.write("known.txt", "trusted\n");
    cores.write("tls-fallback.txt", "1\n");
    ashdesk::MainWindow reopened(reopenedSettings, cores.directory.path(), cores.directory.filePath("data"));
    reopened.show();
    control<QLineEdit>(reopened, "address")->setText(QStringLiteral("482 113 905"));
    control<QPushButton>(reopened, "connect")->click();
    ASSERT_TRUE(waitUntil([&] {
        return control<QLabel>(reopened, "clientStatus")->text() == QStringLiteral("已连接 · WebSocket 中转") &&
               control<QLabel>(reopened, "message")->text() == QStringLiteral("证书校验未通过，本次连接已按设置回退");
    }));
    auto *client = control<ashdesk::CoreProcess>(reopened, "clientCore");
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    reopened.close();
}

TEST(DesktopTransport, LanDiscoveryDisabledAndDirectIpInterception) {
    const FakeCores cores;
    cores.write("lan.txt", "@ui lan ip=192.168.1.50 port=44100 code= name=LANBox busy=0 closed=0\n");

    QSettings settings(cores.directory.filePath(QStringLiteral("desktop.ini")), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.resize(960, 680);
    window.show();

    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "devTabLan")->click();
    auto *devicesView = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    ASSERT_TRUE(waitUntil([&] { return devicesView->rowWidget(QStringLiteral("192.168.1.50:44100")) != nullptr; }));

    // Disabling LAN discovery immediately clears stale discovered rows and shows disabled empty text
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav1")->click();
    control<QCheckBox>(window, "lanDiscovery")->click();
    EXPECT_FALSE(ashdesk::MainWindowTestAccess::lanDiscovery(window).isActive());

    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "devTabLan")->click();
    EXPECT_EQ(devicesView->rowWidget(QStringLiteral("192.168.1.50:44100")), nullptr);
    auto *emptyLabel = control<QLabel>(*devicesView, "collectionEmpty");
    EXPECT_TRUE(emptyLabel->isVisible());
    EXPECT_EQ(emptyLabel->text(), QStringLiteral("已关闭局域网发现"));

    // Turning WebSocket or Disable UDP on blocks non-loopback direct IP connections while keeping loopback allowed
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav1")->click();
    control<QCheckBox>(window, "useWebSocket")->click();
    control<QPushButton>(window, "nav0")->click();
    control<QLineEdit>(window, "address")->setText(QStringLiteral("192.168.1.50:44100"));
    control<QPushButton>(window, "connect")->click();
    EXPECT_TRUE(cores.connections().isEmpty());
    EXPECT_EQ(control<QLabel>(window, "message")->text(),
              QStringLiteral("已开启 WebSocket，暂不支持按 IP 地址直连非本机设备，请改用 9 位设备代码连接"));

    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav1")->click();
    control<QCheckBox>(window, "useWebSocket")->click();
    control<QCheckBox>(window, "disableUdp")->click();
    control<QPushButton>(window, "nav0")->click();
    control<QLineEdit>(window, "address")->setText(QStringLiteral("192.168.1.50:44100"));
    control<QPushButton>(window, "connect")->click();
    EXPECT_TRUE(cores.connections().isEmpty());
    EXPECT_EQ(control<QLabel>(window, "message")->text(),
              QStringLiteral("已禁用 UDP，暂不支持按 IP 地址直连非本机设备，请改用 9 位设备代码连接"));

    // Loopback direct IP remains permitted even with Disable UDP enabled
    cores.write("known.txt", "trusted\n");
    control<QLineEdit>(window, "address")->setText(QStringLiteral("127.0.0.1:44100"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return !cores.connections().isEmpty(); }));
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    window.close();
}

TEST(DesktopTransport, UntrustedTlsErrorNavigatesToTransportSettings) {
    const FakeCores cores;
    cores.write("presence.txt", "@ui error=39 text=certificate\\suntrusted\n");

    QSettings settings(cores.directory.filePath(QStringLiteral("desktop.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("network/useWebSocket"), true);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    control<QLineEdit>(window, "address")->setText(QStringLiteral("482 113 905"));
    control<QPushButton>(window, "connect")->click();

    auto *failed = control<QWidget>(window, "connectFailedDialog");
    ASSERT_TRUE(waitUntil([&] { return failed->isVisible(); }));
    EXPECT_EQ(control<QLabel>(*failed, "dialogTitle")->text(), QStringLiteral("服务器的证书无法验证"));
    auto *openBtn = control<QPushButton>(*failed, "openKeySettings");
    ASSERT_TRUE(openBtn->isVisible());
    openBtn->click();
    EXPECT_FALSE(failed->isVisible());
    EXPECT_EQ(control<QStackedWidget>(window, "pages")->currentIndex(), 3);
    EXPECT_EQ(control<QStackedWidget>(window, "advStack")->currentIndex(), 1);
    window.close();
}

TEST(DesktopTransport, HomeRouteThreeWayAndForcedRelayLock) {
    const ashdesk::NumberTarget numTarget{QStringLiteral("482113905"), {}};
    ashdesk::DesktopOptions defaultOpts;
    EXPECT_FALSE(ashdesk::numberArguments(numTarget, defaultOpts, {}, {}, ashdesk::RouteMode::Auto)
                     .contains(QStringLiteral("--direct-only")));
    EXPECT_FALSE(ashdesk::numberArguments(numTarget, defaultOpts, {}, {}, ashdesk::RouteMode::Auto)
                     .contains(QStringLiteral("--no-direct")));
    EXPECT_TRUE(ashdesk::numberArguments(numTarget, defaultOpts, {}, {}, ashdesk::RouteMode::DirectOnly)
                    .contains(QStringLiteral("--direct-only")));
    EXPECT_TRUE(ashdesk::numberArguments(numTarget, defaultOpts, {}, {}, ashdesk::RouteMode::RelayOnly)
                    .contains(QStringLiteral("--no-direct")));

    const FakeCores cores;
    cores.write("password.txt", "Secret99\n");
    QSettings settings(cores.directory.filePath(QStringLiteral("desktop.ini")), QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto *routeAuto = control<QPushButton>(window, "routeAuto");
    auto *routeDirect = control<QPushButton>(window, "routeDirect");
    auto *routeRelay = control<QPushButton>(window, "routeRelay");
    EXPECT_TRUE(routeAuto->isEnabled());
    EXPECT_TRUE(routeDirect->isEnabled());
    EXPECT_TRUE(routeRelay->isEnabled());
    EXPECT_TRUE(routeAuto->isChecked());

    // 1. DirectOnly -> prompt password (error=30) -> retry retains --direct-only
    routeDirect->click();
    EXPECT_TRUE(routeDirect->isChecked());
    control<QLineEdit>(window, "address")->setText(QStringLiteral("482 113 905"));
    control<QPushButton>(window, "connect")->click();

    auto *pwdSheet = control<QWidget>(window, "passwordDialog");
    ASSERT_TRUE(waitUntil([&] { return pwdSheet->isVisible(); }));
    const qsizetype connsAfterPrecheck = cores.connections().size();
    control<QLineEdit>(*pwdSheet, "passwordEdit")->setText(QStringLiteral("Secret99"));
    control<QPushButton>(*pwdSheet, "submitPassword")->click();
    ASSERT_TRUE(waitUntil([&] { return cores.connections().size() > connsAfterPrecheck; }));
    EXPECT_TRUE(cores.connections().last().contains(QStringLiteral("--direct-only")));
    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));

    // 2. DirectOnly error=24 -> targeted DirectOnly guidance body
    cores.write("presence.txt", "@ui error=24 text=timeout\n");
    control<QPushButton>(window, "connect")->click();
    auto *failed = control<QWidget>(window, "connectFailedDialog");
    ASSERT_TRUE(waitUntil([&] { return failed->isVisible(); }));
    EXPECT_EQ(control<QLabel>(*failed, "failBody")->text(),
              QStringLiteral("仅直连模式下未能打通点对点连接。可把线路改回「自动」经中转连接，或稍后重试。"));
    control<QPushButton>(*failed, "closeFail")->click();
    EXPECT_FALSE(failed->isVisible());

    // 3. RelayOnly + direct IP blocked inline without spawning client; switching back to Auto clears error
    routeRelay->click();
    const qsizetype beforeRelayIp = cores.connections().size();
    control<QLineEdit>(window, "address")->setText(QStringLiteral("192.168.1.23"));
    control<QPushButton>(window, "connect")->click();
    EXPECT_EQ(cores.connections().size(), beforeRelayIp);
    EXPECT_TRUE(control<QLabel>(window, "addressError")->isVisible());
    EXPECT_EQ(control<QLabel>(window, "addressError")->text(),
              QStringLiteral("「仅中转」模式不支持按 IP 地址直连，请改用 9 位设备代码或切回「自动」"));

    routeAuto->click();
    EXPECT_FALSE(control<QLabel>(window, "addressError")->isVisible());

    // 4. WebSocket / Disable UDP locks route to RelayOnly, unlocking returns to Auto
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav1")->click();
    control<QCheckBox>(window, "useWebSocket")->click();
    EXPECT_TRUE(routeRelay->isChecked());
    EXPECT_FALSE(routeAuto->isEnabled());
    EXPECT_FALSE(routeDirect->isEnabled());
    EXPECT_FALSE(routeRelay->isEnabled());

    control<QCheckBox>(window, "useWebSocket")->click();
    EXPECT_TRUE(routeAuto->isChecked());
    EXPECT_TRUE(routeAuto->isEnabled());
    EXPECT_TRUE(routeDirect->isEnabled());
    EXPECT_TRUE(routeRelay->isEnabled());
    window.close();
}

TEST(DesktopArguments, PassesOpenInWindowFlagOnlyWhenRequested) {
    ashdesk::DesktopOptions options;
    const ashdesk::Endpoint ep{"192.0.2.1", 44201};
    const ashdesk::NumberTarget num{QStringLiteral("482113905"), {}};

    EXPECT_FALSE(ashdesk::clientArguments(ep, options).contains(QStringLiteral("--open-in")));
    EXPECT_FALSE(ashdesk::numberArguments(num, options).contains(QStringLiteral("--open-in")));
    EXPECT_FALSE(ashdesk::directArguments(ep, false, options).contains(QStringLiteral("--open-in")));

    const QStringList winClient = ashdesk::clientArguments(ep, options, {}, {}, true);
    const qsizetype cIdx = winClient.indexOf(QStringLiteral("--open-in"));
    ASSERT_GE(cIdx, 0);
    ASSERT_LT(cIdx + 1, winClient.size());
    EXPECT_EQ(winClient[cIdx + 1], QStringLiteral("window"));

    const QStringList winNumber = ashdesk::numberArguments(num, options, {}, {}, ashdesk::RouteMode::Auto, true);
    const qsizetype nIdx = winNumber.indexOf(QStringLiteral("--open-in"));
    ASSERT_GE(nIdx, 0);
    ASSERT_LT(nIdx + 1, winNumber.size());
    EXPECT_EQ(winNumber[nIdx + 1], QStringLiteral("window"));

    const QStringList winDirect = ashdesk::directArguments(ep, false, options, {}, {}, true);
    const qsizetype dIdx = winDirect.indexOf(QStringLiteral("--open-in"));
    ASSERT_GE(dIdx, 0);
    ASSERT_LT(dIdx + 1, winDirect.size());
    EXPECT_EQ(winDirect[dIdx + 1], QStringLiteral("window"));
}

TEST(DesktopMultiSession, SecondConnectionStartsConcurrentlyOnceFirstStreamsAndDuplicateFocusesExisting) {
    const FakeCores cores;
    cores.write("known.txt", "trusted\n");
    cores.write("hold.txt", "1");
    QSettings settings(cores.directory.filePath("desktop.ini"), QSettings::IniFormat);
    {
        ashdesk::DeviceBook seed;
        seed.rememberConnect(QStringLiteral("555 666 777"), 44100);
        seed.save(settings);
    }
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    QTest::qWait(30);

    auto *client1 = control<ashdesk::CoreProcess>(window, "clientCore");
    const CoreOutput out1(client1);
    auto *address = control<QLineEdit>(window, "address");
    auto *connectBtn = control<QPushButton>(window, "connect");

    // 1. Connect to first host (clientCore): connect stays disabled while pre-stream handshaking
    address->setText(QStringLiteral("482 113 905"));
    connectBtn->click();
    ASSERT_TRUE(waitUntil([&] { return cores.connections().size() == 1 && client1->ready(); }));
    EXPECT_EQ(window.activeClientCount(), 1);
    EXPECT_FALSE(connectBtn->isEnabled());
    EXPECT_FALSE(cores.connections().last().contains(QStringLiteral("--open-in")));

    // First session enters stream phase -> connect re-enables for concurrent sessions
    client1->consume("@ui phase=stream path=direct\n");
    ASSERT_TRUE(waitUntil([&] { return connectBtn->isEnabled(); }));

    // 2. Connect to second host concurrently: spawns extraClientCore_1, activeClientCount == 2
    address->setText(QStringLiteral("987 654 321"));
    connectBtn->click();
    ASSERT_TRUE(waitUntil([&] { return cores.connections().size() == 2 && window.activeClientCount() == 2; }));
    auto *client2 = control<ashdesk::CoreProcess>(window, "extraClientCore_1");
    ASSERT_NE(client2, nullptr);
    const CoreOutput out2(client2);
    ASSERT_TRUE(waitUntil([&] { return client2->ready(); }));
    EXPECT_TRUE(client1->busy());
    EXPECT_TRUE(client2->busy());
    client2->consume("@ui phase=stream path=direct\n");
    ASSERT_TRUE(waitUntil([&] { return connectBtn->isEnabled(); }));

    // 3. Duplicate target connect must focus existing slot without spawning a 3rd process
    address->setText(QStringLiteral("482 113 905"));
    connectBtn->click();
    ASSERT_TRUE(waitUntil([&] { return out1.text().contains(QStringLiteral("command focus")); }));
    EXPECT_EQ(cores.connections().size(), 2);
    EXPECT_EQ(window.activeClientCount(), 2);

    address->setText(QStringLiteral("987 654 321"));
    connectBtn->click();
    ASSERT_TRUE(waitUntil([&] { return out2.text().contains(QStringLiteral("command focus")); }));
    EXPECT_EQ(cores.connections().size(), 2);
    EXPECT_EQ(window.activeClientCount(), 2);

    // 4. @ui open page=home restores main window onto home page
    control<QPushButton>(window, "nav1")->click();
    client2->consume("@ui open page=home\n");
    ASSERT_TRUE(waitUntil([&] {
        return control<QStackedWidget>(window, "pages")->currentIndex() == 0;
    }));

    // 5. Row menu "在新窗口中连接" passes --open-in window on Devices/Home menus
    control<QPushButton>(window, "nav1")->click();
    control<QPushButton>(window, "devTabAll")->click();
    auto *devicesView = control<ashdesk::DeviceCollectionView>(window, "allDevices");
    auto *more555 = devicesView->moreButton(QStringLiteral("555666777"));
    ASSERT_NE(more555, nullptr);
    ASSERT_TRUE(triggerRowMenuItem(window, more555, "rowMenuOpenWindowBtn"));
    ASSERT_TRUE(waitUntil([&] { return cores.connections().size() == 3 && window.activeClientCount() == 3; }));
    EXPECT_TRUE(cores.connections().last().contains(QStringLiteral("--open-in window")));
    auto *client3 = control<ashdesk::CoreProcess>(window, "extraClientCore_2");
    ASSERT_NE(client3, nullptr);
    ASSERT_TRUE(waitUntil([&] { return client3->ready(); }));
    client3->consume("@ui phase=stream path=direct\n");
    ASSERT_TRUE(waitUntil([&] { return connectBtn->isEnabled(); }));

    // 6. Stopping primary session leaves extra sessions active (activeClientCount == 2 -> 0)
    client1->stop();
    ASSERT_TRUE(waitUntil([&] { return !client1->busy() && window.activeClientCount() == 2; }));
    client2->stop();
    client3->stop();
    ASSERT_TRUE(waitUntil([&] { return window.activeClientCount() == 0; }));

    // 7. canReplaceEndedClient() preserves primaryClientTargetKey_ for focusExistingClient() dedup
    address->setText(QStringLiteral("482 113 905"));
    connectBtn->click();
    ASSERT_TRUE(waitUntil([&] { return cores.connections().size() == 4 && client1->ready(); }));
    client1->consume("@ui phase=stream path=direct\n@ui error=14 text=ended\n");
    ASSERT_TRUE(waitUntil([&] { return connectBtn->isEnabled(); }));
    address->setText(QStringLiteral("246 813 579"));
    connectBtn->click();
    ASSERT_TRUE(waitUntil([&] { return cores.connections().size() == 5 && client1->ready(); }));
    client1->consume("@ui phase=stream path=direct\n");
    ASSERT_TRUE(waitUntil([&] { return connectBtn->isEnabled(); }));
    const qsizetype beforeFocus = cores.connections().size();
    address->setText(QStringLiteral("246 813 579"));
    connectBtn->click();
    ASSERT_TRUE(waitUntil([&] { return out1.text().count(QStringLiteral("command focus")) >= 2; }));
    EXPECT_EQ(cores.connections().size(), beforeFocus);
    client1->stop();
    ASSERT_TRUE(waitUntil([&] { return window.activeClientCount() == 0; }));
    window.close();

    // 8. English translation check for "Connect in new window"
    const struct English {
        English() { ashdesk::useLanguage(2); }
        ~English() { ashdesk::useLanguage(1); }
    } english;
    QSettings enSettings(cores.directory.filePath("en.ini"), QSettings::IniFormat);
    {
        ashdesk::DeviceBook seed;
        seed.rememberConnect(QStringLiteral("555 666 777"), 44100);
        seed.save(enSettings);
    }
    ashdesk::MainWindow enWindow(enSettings, cores.directory.path(), cores.directory.filePath("en_data"));
    enWindow.show();
    control<QPushButton>(enWindow, "nav1")->click();
    auto *enDevices = control<ashdesk::DeviceCollectionView>(enWindow, "allDevices");
    auto *enMore = enDevices->moreButton(QStringLiteral("555666777"));
    ASSERT_NE(enMore, nullptr);
    QPushButton *enOpenWinBtn = openAndFindRowMenuButton(enWindow, enMore, "rowMenuOpenWindowBtn");
    ASSERT_NE(enOpenWinBtn, nullptr);
    EXPECT_EQ(enOpenWinBtn->text(), QStringLiteral("Connect in new window"));
    expectNoChinese({enOpenWinBtn->text()});
    if (auto *menu = enWindow.findChild<ashdesk::DeviceRowMenu *>("deviceRowMenu")) menu->hide();
    enWindow.close();
}

TEST(DesktopAccountCrypto, BlocksPreloginKdfDowngradeAndDosCeiling) {
    ashdesk::PreloginKdfParams valid;
    valid.salt = QByteArray(16, '\x42');
    EXPECT_TRUE(ashdesk::validatePreloginKdf(valid));

    ashdesk::PreloginKdfParams lowMem = valid;
    lowMem.memoryKib = 8192;
    EXPECT_FALSE(ashdesk::validatePreloginKdf(lowMem));
    EXPECT_FALSE(ashdesk::deriveAccountKeys(QByteArrayView("correct-horse-battery"), lowMem).valid);

    ashdesk::PreloginKdfParams lowIter = valid;
    lowIter.iterations = 1;
    EXPECT_FALSE(ashdesk::validatePreloginKdf(lowIter));
    EXPECT_FALSE(ashdesk::deriveAccountKeys(QByteArrayView("correct-horse-battery"), lowIter).valid);

    ashdesk::PreloginKdfParams dosMem = valid;
    dosMem.memoryKib = 524288;
    EXPECT_FALSE(ashdesk::validatePreloginKdf(dosMem));
    EXPECT_FALSE(ashdesk::deriveAccountKeys(QByteArrayView("correct-horse-battery"), dosMem).valid);

    ashdesk::PreloginKdfParams badSalt = valid;
    badSalt.salt = QByteArray(8, '\x11');
    EXPECT_FALSE(ashdesk::validatePreloginKdf(badSalt));
}

TEST(DesktopAccountCrypto, DerivesDisjointAuthVerifierAndWrapKeyAndRoundTripsEnvelope) {
    ashdesk::PreloginKdfParams params;
    params.salt = QByteArray::fromHex("00112233445566778899aabbccddeeff");
    params.memoryKib = ashdesk::kMinArgon2MemoryKib;
    params.iterations = ashdesk::kMinArgon2Iterations;
    params.parallelism = 1;

    const ashdesk::DerivedAccountKeys keys =
        ashdesk::deriveAccountKeys(QByteArrayView("SecretPassphrase!2026"), params);
    ASSERT_TRUE(keys.valid);
    EXPECT_NE(keys.authVerifier, keys.cfgWrapKey);

    const ashdesk::DerivedAccountKeys again =
        ashdesk::deriveAccountKeys(QByteArrayView("SecretPassphrase!2026"), params);
    ASSERT_TRUE(again.valid);
    EXPECT_EQ(keys.authVerifier, again.authVerifier);
    EXPECT_EQ(keys.cfgWrapKey, again.cfgWrapKey);

    const QByteArray wrapKeyView(reinterpret_cast<const char *>(keys.cfgWrapKey.data()),
                                 static_cast<qsizetype>(keys.cfgWrapKey.size()));
    const QByteArray kCfg = ashdesk::randomBytes(32);
    const QByteArray aad = ashdesk::buildCfgKeyAad(QStringLiteral("acc-uuid-1"), 1);
    const QByteArray sealed = ashdesk::aeadSeal(wrapKeyView, kCfg, aad, params);
    ASSERT_FALSE(sealed.isEmpty());
    EXPECT_TRUE(sealed.startsWith("ADSE"));

    ashdesk::PreloginKdfParams parsedKdf;
    ASSERT_TRUE(ashdesk::parseEnvelopeKdf(sealed, parsedKdf));
    EXPECT_EQ(parsedKdf.salt, params.salt);
    EXPECT_EQ(parsedKdf.memoryKib, params.memoryKib);
    EXPECT_EQ(parsedKdf.iterations, params.iterations);

    const std::optional<QByteArray> opened = ashdesk::aeadOpen(wrapKeyView, sealed, aad);
    ASSERT_TRUE(opened.has_value());
    EXPECT_EQ(*opened, kCfg);

    EXPECT_FALSE(ashdesk::aeadOpen(wrapKeyView, sealed, ashdesk::buildCfgKeyAad(QStringLiteral("acc-uuid-1"), 2))
                     .has_value());
    QByteArray tampered = sealed;
    tampered[tampered.size() - 1] = static_cast<char>(tampered.at(tampered.size() - 1) ^ 0x01);
    EXPECT_FALSE(ashdesk::aeadOpen(wrapKeyView, tampered, aad).has_value());
}

TEST(DesktopAccountSession, PersistsSessionAndEnforcesFailClosedKeystoreAndUrlRules) {
    struct MemoryKeystore final : public ashdesk::ISessionKeystore {
        bool available = true;
        QHash<QString, QByteArray> blobs;
        bool isPersistentAvailable() const override { return available; }
        bool writeBlob(const QString &dir, const QByteArray &blob) override {
            if (!available) return false;
            blobs.insert(dir, blob);
            return true;
        }
        std::optional<QByteArray> readBlob(const QString &dir) override {
            if (!available || !blobs.contains(dir)) return std::nullopt;
            return blobs.value(dir);
        }
        bool clearBlob(const QString &dir) override {
            blobs.remove(dir);
            return true;
        }
    };

    QTemporaryDir dir;
    auto sharedBackend = std::make_shared<MemoryKeystore>();
    struct ProxyKeystore final : public ashdesk::ISessionKeystore {
        std::shared_ptr<MemoryKeystore> inner;
        explicit ProxyKeystore(std::shared_ptr<MemoryKeystore> p) : inner(std::move(p)) {}
        bool isPersistentAvailable() const override { return inner->isPersistentAvailable(); }
        bool writeBlob(const QString &d, const QByteArray &b) override { return inner->writeBlob(d, b); }
        std::optional<QByteArray> readBlob(const QString &d) override { return inner->readBlob(d); }
        bool clearBlob(const QString &d) override { return inner->clearBlob(d); }
    };

    ashdesk::AccountSessionData session;
    session.accountId = QStringLiteral("acc-1");
    session.email = QStringLiteral("alex@example.com");
    session.refreshToken = QStringLiteral("rt-secret");
    session.cachedCfgKey = QByteArray(32, '\x2a');
    session.cfgWrapKey = QByteArray(32, '\x3b');
    session.cfgKeyEnvelope = QByteArrayLiteral("ADSE-stub-envelope");
    session.cfgKeyEpoch = 3;

    {
        ashdesk::AccountSessionStore store(dir.path(), std::make_unique<ProxyKeystore>(sharedBackend));
        EXPECT_TRUE(store.isPersistentAvailable());
        const QString devId1 = store.deviceId();
        EXPECT_FALSE(devId1.isEmpty());
        EXPECT_EQ(store.deviceId(), devId1);
        EXPECT_TRUE(store.saveSession(session, true));
    }

    {
        ashdesk::AccountSessionStore reopened(dir.path(), std::make_unique<ProxyKeystore>(sharedBackend));
        const std::optional<ashdesk::AccountSessionData> loaded = reopened.loadSession();
        ASSERT_TRUE(loaded.has_value());
        EXPECT_EQ(loaded->accountId, session.accountId);
        EXPECT_EQ(loaded->email, session.email);
        EXPECT_EQ(loaded->refreshToken, session.refreshToken);
        EXPECT_EQ(loaded->cachedCfgKey, session.cachedCfgKey);
        EXPECT_EQ(loaded->cfgWrapKey, session.cfgWrapKey);
        EXPECT_EQ(loaded->cfgKeyEnvelope, session.cfgKeyEnvelope);
        EXPECT_EQ(loaded->cfgKeyEpoch, 3u);
        reopened.clearSession();
        EXPECT_FALSE(sharedBackend->blobs.contains(dir.path()));
    }

    // Fail-closed unavailable keystore keeps session in memory only and returns false for persistent save
    sharedBackend->available = false;
    {
        ashdesk::AccountSessionStore failClosed(dir.path(), std::make_unique<ProxyKeystore>(sharedBackend));
        EXPECT_FALSE(failClosed.isPersistentAvailable());
        EXPECT_FALSE(failClosed.saveSession(session, true));
        EXPECT_TRUE(failClosed.loadSession().has_value());
        EXPECT_FALSE(sharedBackend->blobs.contains(dir.path()));
    }

    // Options defaults + effectiveAccountBaseUrl HTTPS guard + diagnostics crash-dump isolation
    QSettings settings(dir.filePath("desktop.ini"), QSettings::IniFormat);
    ashdesk::DesktopOptions options = ashdesk::DesktopOptions::load(settings);
    EXPECT_TRUE(options.accountAutoSync);
    EXPECT_TRUE(options.syncDevices);
    EXPECT_TRUE(options.syncBasic);
    EXPECT_TRUE(options.syncAdvanced);
    EXPECT_FALSE(options.syncSecrets);
    options.syncSecrets = true;
    options.accountServer = QStringLiteral("https://acc.example.com/");
    options.save(settings);
    const ashdesk::DesktopOptions reloaded = ashdesk::DesktopOptions::load(settings);
    EXPECT_TRUE(reloaded.syncSecrets);

    QString urlErr;
    EXPECT_EQ(ashdesk::effectiveAccountBaseUrl(reloaded, &urlErr), QStringLiteral("https://acc.example.com"));
    EXPECT_TRUE(urlErr.isEmpty());

    ashdesk::DesktopOptions httpRemote = reloaded;
    httpRemote.accountServer = QStringLiteral("http://acc.example.com");
    EXPECT_TRUE(ashdesk::effectiveAccountBaseUrl(httpRemote, &urlErr).isEmpty());
    EXPECT_EQ(urlErr, QStringLiteral("账号服务器必须使用 https://"));

    ashdesk::DesktopOptions httpLoopback = reloaded;
    httpLoopback.accountServer = QStringLiteral("http://127.0.0.1:18389/");
    EXPECT_EQ(ashdesk::effectiveAccountBaseUrl(httpLoopback, &urlErr), QStringLiteral("http://127.0.0.1:18389"));

    EXPECT_FALSE(ashdesk::hasCrashDumps({dir.path()}));
    QFile dumpFile(dir.filePath(QStringLiteral("ashdesk-crash-20261208.dmp")));
    ASSERT_TRUE(dumpFile.open(QIODevice::WriteOnly));
    dumpFile.write("minidump");
    dumpFile.close();
    EXPECT_TRUE(ashdesk::hasCrashDumps({dir.path()}));

    QFile sessFile(dir.filePath(QStringLiteral("account_session.dpapi")));
    ASSERT_TRUE(sessFile.open(QIODevice::WriteOnly));
    sessFile.write("protected-session-bytes");
    sessFile.close();
    const QString zipOut = dir.filePath(QStringLiteral("diag.zip"));
    const QString packErr = ashdesk::packDiagnostics(zipOut, {{"data", dir.path()}}, {{"version.txt", "0.1.0"}});
    ASSERT_EQ(packErr, QString());
    QProcess unzip;
    unzip.start(ashdesk::zipTool(), {QStringLiteral("-tf"), zipOut});
    ASSERT_TRUE(unzip.waitForFinished(10000));
    ASSERT_EQ(unzip.exitStatus(), QProcess::NormalExit);
    ASSERT_EQ(unzip.exitCode(), 0);
    const QString listing = QString::fromUtf8(unzip.readAllStandardOutput());
    EXPECT_TRUE(listing.contains(QStringLiteral("ashdesk-crash-20261208.dmp")));
    EXPECT_FALSE(listing.contains(QStringLiteral("account_session.dpapi")));
    EXPECT_FALSE(listing.contains(QStringLiteral("account_device_id")));
}

TEST(DesktopAccountClient, HandlesMetaLoginTokenRefreshReplayRateLimitRevocationAndHttpsEnforcement) {
    QTcpServer server;
    ASSERT_TRUE(server.listen(QHostAddress::LocalHost, 0));

    int preloginCount = 0;
    int devicesCalls = 0;
    bool returnDeviceRevoked = false;
    QStringList seenPaths;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&]() {
        while (QTcpSocket *sock = server.nextPendingConnection()) {
            auto buf = std::make_shared<QByteArray>();
            QObject::connect(sock, &QTcpSocket::readyRead, sock, [&, sock, buf]() {
                buf->append(sock->readAll());
                const qsizetype hdrEnd = buf->indexOf("\r\n\r\n");
                if (hdrEnd < 0) return;
                const QByteArray hdrs = buf->left(hdrEnd);
                int contentLen = 0;
                for (const QByteArray &line : hdrs.split('\n')) {
                    if (line.toLower().startsWith("content-length:")) {
                        contentLen = line.mid(15).trimmed().toInt();
                    }
                }
                if (buf->size() < hdrEnd + 4 + static_cast<qsizetype>(contentLen)) return;
                const QByteArray firstLine = hdrs.split('\n').value(0).trimmed();
                const QList<QByteArray> parts = firstLine.split(' ');
                const QByteArray method = parts.value(0);
                const QByteArray path = parts.value(1);
                seenPaths << QString::fromLatin1(method + " " + path);

                int code = 200;
                QByteArray json("{}");
                if (method == "GET" && path == "/api/v1/account/meta") {
                    json = R"({"service":"ashdesk","api_version":1,"terms_url":"https://acc.example/terms","privacy_url":"https://acc.example/privacy"})";
                } else if (method == "POST" && path == "/api/v1/account/prelogin") {
                    ++preloginCount;
                    json = preloginCount == 1
                               ? R"({"kdf_alg":"argon2id","kdf_salt":"AAECAwQFBgcICQoLDA0ODw==","m":8192,"t":6,"p":4})"
                               : R"({"kdf_alg":"argon2id","kdf_salt":"AAECAwQFBgcICQoLDA0ODw==","m":16384,"t":2,"p":1})";
                } else if (method == "POST" && path == "/api/v1/account/login") {
                    json = R"({"account_id":"acc-1","email":"alex@example.com","cfg_key_epoch":1,"cfg_key_envelope":"QUJD","access_token":"at-1","refresh_token":"rt-1","session_id":"sid-1"})";
                } else if (method == "GET" && path == "/api/v1/account/devices") {
                    ++devicesCalls;
                    if (returnDeviceRevoked) {
                        code = 401;
                        json = R"({"error":"device_revoked"})";
                    } else if (devicesCalls == 1) {
                        code = 401;
                        json = R"({"error":"token_expired"})";
                    } else {
                        json = R"({"devices":[{"device_id":"dev-1","device_name":"Workstation","device_code":"123456789","platform":"windows","last_seen_ms":1762000000000,"is_current":true}]})";
                    }
                } else if (method == "POST" && path == "/api/v1/account/token/refresh") {
                    json = R"({"access_token":"at-2","refresh_token":"rt-2"})";
                } else if (method == "POST" && path == "/api/v1/account/change-password") {
                    code = 401;
                    json = R"({"error":"current_password_wrong"})";
                } else if (method == "POST" && path == "/api/v1/account/send-code") {
                    code = 429;
                    json = R"({"error":"rate_limited","retry_after_sec":180})";
                }

                const QByteArray reply = "HTTP/1.1 " + QByteArray::number(code) + " OK\r\n" +
                                         "Content-Type: application/json\r\nContent-Length: " +
                                         QByteArray::number(json.size()) + "\r\nConnection: close\r\n\r\n" + json;
                sock->write(reply);
                sock->flush();
                sock->disconnectFromHost();
            });
            QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
        }
    });

    ashdesk::AccountClient client;
    int invalidatedCount = 0;
    QString invalidatedReason;
    QObject::connect(&client, &ashdesk::AccountClient::sessionInvalidated, &client, [&](const QString &reason) {
        ++invalidatedCount;
        invalidatedReason = reason;
    });

    // 1. Plaintext non-loopback http:// rejected locally
    {
        ashdesk::DesktopOptions badOpts;
        badOpts.accountServer = QStringLiteral("http://acc.example.com");
        client.applyNetworkOptions(badOpts);
        bool done = false;
        ashdesk::AccountMetaResult meta;
        client.fetchMeta([&](const ashdesk::AccountMetaResult &r) {
            meta = r;
            done = true;
        });
        ASSERT_TRUE(waitUntil([&] { return done; }));
        EXPECT_FALSE(meta.status.ok);
        EXPECT_EQ(meta.status.kind, ashdesk::AccountErrorKind::InvalidConfig);
        EXPECT_EQ(ashdesk::AccountClient::localizedErrorMessage(meta.status),
                  QStringLiteral("账号服务器必须使用 https://"));
    }

    // 2. Point at loopback HTTP mock server
    ashdesk::DesktopOptions localOpts;
    localOpts.accountServer = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
    client.applyNetworkOptions(localOpts);

    {
        bool done = false;
        ashdesk::AccountMetaResult meta;
        client.fetchMeta([&](const ashdesk::AccountMetaResult &r) {
            meta = r;
            done = true;
        });
        ASSERT_TRUE(waitUntil([&] { return done; }));
        ASSERT_TRUE(meta.status.ok);
        EXPECT_EQ(meta.service, QStringLiteral("ashdesk"));
        EXPECT_EQ(meta.apiVersion, 1);
        EXPECT_EQ(meta.termsUrl, QStringLiteral("https://acc.example/terms"));
    }

    // 3. Prelogin KDF downgrade (m=8192) rejected locally; valid (m=16384) succeeds
    {
        bool done = false;
        ashdesk::AccountPreloginResult preBad;
        client.prelogin(QStringLiteral("alex@example.com"), [&](const ashdesk::AccountPreloginResult &r) {
            preBad = r;
            done = true;
        });
        ASSERT_TRUE(waitUntil([&] { return done; }));
        EXPECT_FALSE(preBad.status.ok);
        EXPECT_EQ(preBad.status.errorCode, QStringLiteral("unsafe_kdf_params"));

        done = false;
        ashdesk::AccountPreloginResult preOk;
        client.prelogin(QStringLiteral("alex@example.com"), [&](const ashdesk::AccountPreloginResult &r) {
            preOk = r;
            done = true;
        });
        ASSERT_TRUE(waitUntil([&] { return done; }));
        ASSERT_TRUE(preOk.status.ok);
        EXPECT_EQ(preOk.kdf.memoryKib, 16384u);
    }

    // 4. Login + 401 token_expired automatic refresh & replay
    {
        bool done = false;
        ashdesk::AccountAuthResult auth;
        ashdesk::AccountDevicePayload dev{QStringLiteral("dev-1"), QStringLiteral("Workstation"),
                                         QStringLiteral("123456789"), QStringLiteral("windows")};
        client.login(QStringLiteral("alex@example.com"), QByteArray(32, '\x11'), dev, true,
                     [&](const ashdesk::AccountAuthResult &r) {
                         auth = r;
                         done = true;
                     });
        ASSERT_TRUE(waitUntil([&] { return done; }));
        ASSERT_TRUE(auth.status.ok);
        EXPECT_EQ(client.accessToken(), QStringLiteral("at-1"));

        QString refreshedAccess;
        QObject::connect(&client, &ashdesk::AccountClient::tokensUpdated, &client,
                         [&](const QString &at, const QString &) { refreshedAccess = at; });
        done = false;
        ashdesk::AccountDevicesResult devs;
        client.listDevices([&](const ashdesk::AccountDevicesResult &r) {
            devs = r;
            done = true;
        });
        ASSERT_TRUE(waitUntil([&] { return done; }));
        ASSERT_TRUE(devs.status.ok);
        EXPECT_EQ(refreshedAccess, QStringLiteral("at-2"));
        EXPECT_TRUE(seenPaths.contains(QStringLiteral("POST /api/v1/account/token/refresh")));
        ASSERT_EQ(devs.devices.size(), 1);
        EXPECT_EQ(devs.devices.first().deviceName, QStringLiteral("Workstation"));
        EXPECT_EQ(invalidatedCount, 0);
    }

    // 5. change-password 401 current_password_wrong does NOT invalidate session
    {
        bool done = false;
        ashdesk::AccountChangePasswordResult chg;
        ashdesk::PreloginKdfParams kdf;
        kdf.salt = QByteArray(16, '\x22');
        client.changePassword(QByteArray(32, '\x33'), kdf, QByteArray(32, '\x44'), QByteArrayLiteral("env"),
                              [&](const ashdesk::AccountChangePasswordResult &r) {
                                  chg = r;
                                  done = true;
                              });
        ASSERT_TRUE(waitUntil([&] { return done; }));
        EXPECT_FALSE(chg.status.ok);
        EXPECT_EQ(chg.status.errorCode, QStringLiteral("current_password_wrong"));
        EXPECT_EQ(ashdesk::AccountClient::localizedErrorMessage(chg.status), QStringLiteral("当前密码不对"));
        EXPECT_EQ(invalidatedCount, 0);
    }

    // 6. 429 backoff formatting & 401 device_revoked triggers sessionInvalidated
    {
        bool done = false;
        ashdesk::AccountSendCodeResult sc;
        client.sendCode(QStringLiteral("alex@example.com"), QStringLiteral("register"),
                        [&](const ashdesk::AccountSendCodeResult &r) {
                            sc = r;
                            done = true;
                        });
        ASSERT_TRUE(waitUntil([&] { return done; }));
        EXPECT_EQ(sc.status.kind, ashdesk::AccountErrorKind::RateLimited);
        EXPECT_EQ(ashdesk::AccountClient::localizedErrorMessage(sc.status), QStringLiteral("尝试太频繁，请 3 分钟后再试"));

        returnDeviceRevoked = true;
        done = false;
        ashdesk::AccountDevicesResult devs;
        client.listDevices([&](const ashdesk::AccountDevicesResult &r) {
            devs = r;
            done = true;
        });
        ASSERT_TRUE(waitUntil([&] { return done; }));
        EXPECT_FALSE(devs.status.ok);
        EXPECT_EQ(invalidatedCount, 1);
        EXPECT_EQ(invalidatedReason, QStringLiteral("device_revoked"));
        EXPECT_TRUE(client.accessToken().isEmpty());
        EXPECT_TRUE(client.refreshToken().isEmpty());
    }
}

namespace {

struct MockAccountHttpServer {
    QTcpServer server;
    bool wrongPasswordOnLogin = false;
    bool wrongOldPassOnChange = false;
    bool rejectRegister = false;
    bool allowInvalidResetCode = false;
    int preloginCalls = 0;
    int registerCalls = 0;
    int loginCalls = 0;
    int changePasswordCalls = 0;
    int resetCommitCalls = 0;
    int removeDeviceCalls = 0;
    QByteArray registeredKdfSalt = QByteArray(16, '\x33');
    QByteArray registeredEnv;
    uint32_t cfgKeyEpoch = 1;
    QString email = QStringLiteral("alex@example.com");
    QString accountId = QStringLiteral("acc-ui53-0001");

    MockAccountHttpServer() {
        EXPECT_TRUE(server.listen(QHostAddress::LocalHost, 0));
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            while (QTcpSocket *sock = server.nextPendingConnection()) {
                auto buf = std::make_shared<QByteArray>();
                QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, sock, buf] {
                    buf->append(sock->readAll());
                    const qsizetype hdrEnd = buf->indexOf("\r\n\r\n");
                    if (hdrEnd < 0) return;
                    const QByteArray hdr = buf->left(hdrEnd);
                    qsizetype contentLen = 0;
                    for (const QByteArray &line : hdr.split('\n')) {
                        if (line.toLower().startsWith("content-length:")) {
                            contentLen = line.mid(15).trimmed().toInt();
                        }
                    }
                    if (buf->size() < hdrEnd + 4 + contentLen) return;
                    const QList<QByteArray> parts = hdr.split('\n').first().trimmed().split(' ');
                    const QByteArray method = parts.value(0);
                    const QByteArray path = parts.value(1);
                    const QByteArray bodyBytes = buf->mid(hdrEnd + 4, contentLen);
                    const QJsonObject reqObj = QJsonDocument::fromJson(bodyBytes).object();

                    int code = 200;
                    QByteArray json;
                    if (method == "GET" && path == "/api/v1/account/meta") {
                        json = R"({"service":"ashdesk","api_version":1,"terms_url":"https://acc.example/terms","privacy_url":"https://acc.example/privacy"})";
                    } else if (method == "POST" && path == "/api/v1/account/send-code") {
                        json = R"({"ok":true,"cooldown_sec":60,"ttl_sec":600})";
                    } else if (method == "POST" && path == "/api/v1/account/register") {
                        ++registerCalls;
                        if (rejectRegister) {
                            code = 409;
                            json = R"({"error":"email_exists"})";
                        } else {
                            email = reqObj.value("email").toString(email);
                            registeredEnv = QByteArray::fromBase64(reqObj.value("cfg_key_envelope").toString().toLatin1());
                            const QJsonObject kdf = reqObj.value("kdf").toObject();
                            const QByteArray salt = QByteArray::fromBase64(kdf.value("salt").toString().toLatin1());
                            if (salt.size() == 16) registeredKdfSalt = salt;
                            QJsonObject resp;
                            resp.insert("account_id", accountId);
                            resp.insert("email", email);
                            resp.insert("cfg_key_epoch", static_cast<qint64>(cfgKeyEpoch));
                            resp.insert("cfg_key_envelope", QString::fromLatin1(registeredEnv.toBase64()));
                            resp.insert("access_token", "acc_tok_ui53");
                            resp.insert("refresh_token", "ref_tok_ui53");
                            resp.insert("session_id", "sess_ui53");
                            json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                        }
                    } else if (method == "POST" && path == "/api/v1/account/prelogin") {
                        ++preloginCalls;
                        QJsonObject resp;
                        resp.insert("kdf_alg", "argon2id");
                        resp.insert("kdf_salt", QString::fromLatin1(registeredKdfSalt.toBase64()));
                        resp.insert("m", 16384);
                        resp.insert("t", 2);
                        resp.insert("p", 1);
                        json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                    } else if (method == "POST" && path == "/api/v1/account/login") {
                        ++loginCalls;
                        if (wrongPasswordOnLogin) {
                            code = 401;
                            json = R"({"error":"invalid_credentials","remaining_attempts":4})";
                        } else {
                            QJsonObject resp;
                            resp.insert("account_id", accountId);
                            resp.insert("email", email);
                            resp.insert("cfg_key_epoch", static_cast<qint64>(cfgKeyEpoch));
                            resp.insert("cfg_key_envelope", QString::fromLatin1(registeredEnv.toBase64()));
                            resp.insert("access_token", "acc_tok_login");
                            resp.insert("refresh_token", "ref_tok_login");
                            resp.insert("session_id", "sess_login");
                            json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                        }
                    } else if (method == "POST" && path == "/api/v1/account/token/refresh") {
                        json = R"({"access_token":"acc_tok_refreshed","refresh_token":"ref_tok_refreshed"})";
                    } else if (method == "POST" && path == "/api/v1/account/logout") {
                        json = R"({"ok":true})";
                    } else if (method == "POST" && path == "/api/v1/account/reset-password/verify") {
                        if (allowInvalidResetCode && reqObj.value("code").toString() != "654321") {
                            code = 401;
                            json = R"({"error":"invalid_code","remaining_attempts":3})";
                        } else {
                            json = R"({"reset_ticket":"reset-ticket-1"})";
                        }
                    } else if (method == "POST" && path == "/api/v1/account/reset-password/commit") {
                        ++resetCommitCalls;
                        ++cfgKeyEpoch;
                        registeredEnv = QByteArray::fromBase64(reqObj.value("cfg_key_envelope").toString().toLatin1());
                        QJsonObject resp;
                        resp.insert("account_id", accountId);
                        resp.insert("email", email);
                        resp.insert("cfg_key_epoch", static_cast<qint64>(cfgKeyEpoch));
                        resp.insert("cfg_key_envelope", QString::fromLatin1(registeredEnv.toBase64()));
                        resp.insert("access_token", "acc_tok_reset");
                        resp.insert("refresh_token", "ref_tok_reset");
                        resp.insert("session_id", "sess_reset");
                        json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                    } else if (method == "POST" && path == "/api/v1/account/change-password") {
                        ++changePasswordCalls;
                        if (wrongOldPassOnChange) {
                            code = 401;
                            json = R"({"error":"current_password_wrong"})";
                        } else {
                            registeredEnv = QByteArray::fromBase64(reqObj.value("cfg_key_envelope_new").toString().toLatin1());
                            QJsonObject resp;
                            resp.insert("cfg_key_epoch", static_cast<qint64>(cfgKeyEpoch));
                            json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                        }
                    } else if (method == "GET" && path == "/api/v1/account/devices") {
                        const qint64 now = QDateTime::currentMSecsSinceEpoch();
                        QJsonArray arr;
                        arr.append(QJsonObject{
                            {"device_id", "dev-self"},
                            {"device_name", "ThisWorkstation"},
                            {"device_code", "123456789"},
                            {"platform", "windows"},
                            {"last_seen_ms", now},
                            {"is_current", true},
                        });
                        arr.append(QJsonObject{
                            {"device_id", "dev-peer-2"},
                            {"device_name", "OfficeMac"},
                            {"device_code", ""},
                            {"platform", "macos"},
                            {"last_seen_ms", now - 26LL * 3600 * 1000},
                            {"is_current", false},
                        });
                        json = QJsonDocument(QJsonObject{{"devices", arr}}).toJson(QJsonDocument::Compact);
                    } else if (method == "DELETE" && path.startsWith("/api/v1/account/devices/")) {
                        ++removeDeviceCalls;
                        json = R"({"ok":true})";
                    } else {
                        code = 404;
                        json = R"({"error":"not_found"})";
                    }

                    const QByteArray reply = "HTTP/1.1 " + QByteArray::number(code) + " OK\r\n" +
                                             "Content-Type: application/json\r\nContent-Length: " +
                                             QByteArray::number(json.size()) + "\r\nConnection: close\r\n\r\n" + json;
                    sock->write(reply);
                    sock->flush();
                    sock->disconnectFromHost();
                });
                QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });
    }

    QString baseUrl() const {
        return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
    }
};

struct SharedMemoryKeystore final : public ashdesk::ISessionKeystore {
    struct Backing {
        bool available = true;
        QByteArray blob;
    };
    explicit SharedMemoryKeystore(std::shared_ptr<Backing> b) : backing(std::move(b)) {}
    bool isPersistentAvailable() const override { return backing->available; }
    bool writeBlob(const QString &, const QByteArray &blob) override {
        if (!backing->available) return false;
        backing->blob = blob;
        return true;
    }
    std::optional<QByteArray> readBlob(const QString &) override {
        if (!backing->available || backing->blob.isEmpty()) return std::nullopt;
        return backing->blob;
    }
    bool clearBlob(const QString &) override {
        backing->blob.clear();
        return true;
    }
    std::shared_ptr<Backing> backing;
};

struct ScopedKeystoreFactory {
    explicit ScopedKeystoreFactory(std::shared_ptr<SharedMemoryKeystore::Backing> b) {
        ashdesk::MainWindowTestAccess::setKeystoreFactory(
            [b = std::move(b)]() { return std::make_unique<SharedMemoryKeystore>(b); });
    }
    ~ScopedKeystoreFactory() { ashdesk::MainWindowTestAccess::setKeystoreFactory({}); }
};

void typeOtpDigits(ashdesk::OtpSixInput *otp, const QString &digits) {
    ASSERT_NE(otp, nullptr);
    for (int i = 0; i < digits.size(); ++i) {
        auto *box = otp->findChild<QLineEdit *>(QStringLiteral("otpDigit%1").arg(i));
        ASSERT_NE(box, nullptr);
        box->setFocus(Qt::OtherFocusReason);
        QTest::keyClicks(box, digits.mid(i, 1));
    }
}

} // namespace

TEST(DesktopAccountUi, RegisterRequiresAgreementCountsDownCodeAndSignsInInBothLanguages) {
    MockAccountHttpServer mock;
    const FakeCores cores;
    const QString ini = cores.directory.filePath("desktop.ini");
    {
        QSettings initSettings(ini, QSettings::IniFormat);
        initSettings.setValue("network/accountServer", mock.baseUrl());
        initSettings.sync();
    }

    QSettings settings(ini, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav4")->click();
    ASSERT_EQ(control<QStackedWidget>(window, "pages")->currentIndex(), 4);

    // Register mode requires agreement checked
    control<QPushButton>(window, "accountTabRegister")->click();
    auto *email = control<QLineEdit>(window, "accountEmail");
    auto *pass = control<QLineEdit>(window, "accountPassword");
    auto *sendCode = control<QPushButton>(window, "accountSendCode");
    auto *agree = control<QCheckBox>(window, "accountAgreeTerms");
    auto *submit = control<QPushButton>(window, "accountSubmit");
    auto *regOtp = control<ashdesk::OtpSixInput>(window, "accountRegisterOtp");

    email->setText(QStringLiteral("alex@example.com"));
    pass->setText(QStringLiteral("StrongPass1!"));
    typeOtpDigits(regOtp, QStringLiteral("123456"));
    EXPECT_FALSE(submit->isEnabled());

    sendCode->click();
    ASSERT_TRUE(waitUntil([&] { return !sendCode->isEnabled() && sendCode->text().contains(QStringLiteral("60")); }));

    agree->setChecked(true);
    EXPECT_TRUE(submit->isEnabled());
    submit->click();

    auto *rootStack = control<QStackedWidget>(window, "accountRootStack");
    ASSERT_TRUE(waitUntil([&] { return rootStack->currentIndex() == 1; }));
    EXPECT_EQ(mock.registerCalls, 1);

    auto *nav4 = control<ashdesk::NavButton>(window, "nav4");
    EXPECT_EQ(nav4->avatarInitial(), QStringLiteral("A"));
    EXPECT_TRUE(control<QCheckBox>(window, "accountSyncDevices")->isChecked());
    EXPECT_TRUE(control<QCheckBox>(window, "accountSyncBasic")->isChecked());
    EXPECT_TRUE(control<QCheckBox>(window, "accountSyncAdvanced")->isChecked());
    EXPECT_FALSE(control<QCheckBox>(window, "accountSyncSecrets")->isChecked());

    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "accountDevicesCount")->text().contains(u'2'); }));

    // Narrow < 820px and 640x480 horizontal scroll check
    window.resize(640, 480);
    QTest::qWait(30);
    auto *scroll = qobject_cast<QScrollArea *>(control<QStackedWidget>(window, "pages")->currentWidget());
    ASSERT_NE(scroll, nullptr);
    EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);
    window.close();

    // English language check across logged-out (login, register, forgot) & logged-in & dialogs
    const struct EnglishGuard {
        EnglishGuard() { ashdesk::useLanguage(2); }
        ~EnglishGuard() { ashdesk::useLanguage(1); }
    } english;
    QSettings enSettings(ini, QSettings::IniFormat);
    ashdesk::MainWindow enWin(enSettings, cores.directory.path(), cores.directory.filePath("data_en"));
    enWin.show();
    control<QPushButton>(enWin, "nav4")->click();
    expectNoChinese(screenTexts(enWin));
    control<QPushButton>(enWin, "accountTabRegister")->click();
    expectNoChinese(screenTexts(enWin));
    control<QPushButton>(enWin, "accountForgotLink")->click();
    expectNoChinese(screenTexts(enWin));
    control<QPushButton>(enWin, "accountForgotBack")->click();

    control<QLineEdit>(enWin, "accountEmail")->setText(QStringLiteral("alex@example.com"));
    control<QLineEdit>(enWin, "accountPassword")->setText(QStringLiteral("StrongPass1!"));
    typeOtpDigits(control<ashdesk::OtpSixInput>(enWin, "accountRegisterOtp"), QStringLiteral("123456"));
    control<QCheckBox>(enWin, "accountAgreeTerms")->setChecked(true);
    control<QPushButton>(enWin, "accountSubmit")->click();
    auto *enRoot = control<QStackedWidget>(enWin, "accountRootStack");
    ASSERT_TRUE(waitUntil([&] { return enRoot->currentIndex() == 1; }));
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(enWin, "accountDevicesCount")->text().contains(u'2'); }));
    expectNoChinese(screenTexts(enWin));

    control<QPushButton>(enWin, "accountChangePasswordBtn")->click();
    QTest::qWait(20);
    expectNoChinese(screenTexts(*control<QWidget>(enWin, "accountChangePasswordSheet")));
    control<QPushButton>(enWin, "changePassCancel")->click();

    control<QPushButton>(enWin, "accountLogoutBtn")->click();
    QTest::qWait(20);
    expectNoChinese(screenTexts(*control<QWidget>(enWin, "accountLogoutSheet")));
    control<QPushButton>(enWin, "logoutCancel")->click();
    enWin.close();
}

TEST(DesktopAccountUi, LoginErrorNetworkJumpForgotThreeStepsAndChangePasswordOldProof) {
    MockAccountHttpServer mock;
    // Pre-seed valid envelope on mock server using same kdf params prelogin returns (m=16384, t=2, p=1)
    ashdesk::PreloginKdfParams seedKdf;
    seedKdf.alg = ashdesk::KdfAlgorithm::Argon2id;
    seedKdf.salt = mock.registeredKdfSalt;
    seedKdf.memoryKib = 16384;
    seedKdf.iterations = 2;
    seedKdf.parallelism = 1;
    const ashdesk::DerivedAccountKeys seedKeys = ashdesk::deriveAccountKeys("OldPass123", seedKdf);
    ASSERT_TRUE(seedKeys.valid);
    const QByteArray wrapKey(reinterpret_cast<const char *>(seedKeys.cfgWrapKey.data()),
                             static_cast<qsizetype>(seedKeys.cfgWrapKey.size()));
    const QByteArray kCfg = ashdesk::randomBytes(32);
    mock.registeredEnv = ashdesk::aeadSeal(wrapKey, kCfg, ashdesk::buildCfgKeyAad(mock.accountId, 1), seedKdf);

    const FakeCores cores;
    const QString ini = cores.directory.filePath("desktop.ini");
    {
        QSettings initSettings(ini, QSettings::IniFormat);
        initSettings.setValue("network/accountServer", mock.baseUrl());
        initSettings.sync();
    }

    QSettings settings(ini, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();
    control<QPushButton>(window, "nav4")->click();

    // 1. Wrong password shows error & marks password field invalid (Login does not show/require registration agreement)
    EXPECT_TRUE(control<QWidget>(window, "accountAgreeRow")->isHidden());
    mock.wrongPasswordOnLogin = true;
    control<QLineEdit>(window, "accountEmail")->setText(QStringLiteral("alex@example.com"));
    control<QLineEdit>(window, "accountPassword")->setText(QStringLiteral("WrongPass1"));
    control<QPushButton>(window, "accountSubmit")->click();
    auto *errBanner = control<QFrame>(window, "accountAuthErrorBanner");
    ASSERT_TRUE(waitUntil([&] { return !errBanner->isHidden(); }));
    EXPECT_TRUE(control<QLabel>(window, "accountAuthErrorLabel")->text().contains(QStringLiteral("邮箱或密码不对")));
    EXPECT_TRUE(control<QLineEdit>(window, "accountPassword")->property("invalid").toBool());

    // 2. Unreachable port shows "去设置" jump targeting accountServer
    mock.wrongPasswordOnLogin = false;
    control<QPushButton>(window, "nav3")->click();
    control<QPushButton>(window, "advNav0")->click();
    control<QLineEdit>(window, "accountServer")->setText(QStringLiteral("http://127.0.0.1:1"));
    control<QPushButton>(window, "nav4")->click();
    control<QPushButton>(window, "accountSubmit")->click();
    auto *goSettings = control<QPushButton>(window, "accountErrorSettingsBtn");
    ASSERT_TRUE(waitUntil([&] { return !errBanner->isHidden() && !goSettings->isHidden(); }));
    goSettings->click();
    QTest::qWait(20);
    EXPECT_EQ(control<QStackedWidget>(window, "pages")->currentIndex(), 3);
    EXPECT_EQ(window.focusWidget(), control<QLineEdit>(window, "accountServer"));

    // Restore working server and complete 3-step forgot-password wizard
    control<QLineEdit>(window, "accountServer")->setText(mock.baseUrl());
    control<QPushButton>(window, "nav4")->click();
    control<QPushButton>(window, "accountForgotLink")->click();
    control<QLineEdit>(window, "accountForgotEmail")->setText(QStringLiteral("alex@example.com"));
    control<QPushButton>(window, "accountForgotSendCode")->click();
    auto *fSteps = control<QStackedWidget>(window, "accountForgotStepStack");
    ASSERT_TRUE(waitUntil([&] { return fSteps->currentIndex() == 1; }));
    typeOtpDigits(control<ashdesk::OtpSixInput>(window, "accountForgotOtp"), QStringLiteral("654321"));
    control<QPushButton>(window, "accountForgotVerify")->click();
    ASSERT_TRUE(waitUntil([&] { return fSteps->currentIndex() == 2; }));
    EXPECT_FALSE(control<QFrame>(window, "accountResetWarnBanner")->isHidden());

    control<QLineEdit>(window, "accountForgotNewPassword")->setText(QStringLiteral("NewResetPass1"));
    control<QLineEdit>(window, "accountForgotConfirmPassword")->setText(QStringLiteral("NewResetPass1"));
    control<QPushButton>(window, "accountForgotCommit")->click();
    auto *rootStack = control<QStackedWidget>(window, "accountRootStack");
    ASSERT_TRUE(waitUntil([&] { return rootStack->currentIndex() == 1; }));
    EXPECT_EQ(mock.resetCommitCalls, 1);

    // 3. Change password: confirm mismatch -> server 401 current_password_wrong -> valid change
    control<QPushButton>(window, "accountChangePasswordBtn")->click();
    QTest::qWait(20);
    auto *cpSheet = control<QWidget>(window, "accountChangePasswordSheet");
    ASSERT_FALSE(cpSheet->isHidden());
    auto *cpCur = control<QLineEdit>(window, "changePassCurrent");
    auto *cpNew = control<QLineEdit>(window, "changePassNew");
    auto *cpConf = control<QLineEdit>(window, "changePassConfirm");
    auto *cpErr = control<QLabel>(window, "changePassError");
    auto *cpSubmit = control<QPushButton>(window, "changePassSubmit");

    cpCur->setText(QStringLiteral("NewResetPass1"));
    cpNew->setText(QStringLiteral("FinalPass1"));
    cpConf->setText(QStringLiteral("Mismatch1"));
    cpSubmit->click();
    EXPECT_EQ(cpErr->text(), QStringLiteral("两次输入的新密码不一致"));

    mock.wrongOldPassOnChange = true;
    cpConf->setText(QStringLiteral("FinalPass1"));
    cpSubmit->click();
    ASSERT_TRUE(waitUntil([&] { return !cpErr->isHidden() && cpErr->text() == QStringLiteral("当前密码不对"); }));

    mock.wrongOldPassOnChange = false;
    cpSubmit->click();
    ASSERT_TRUE(waitUntil([&] { return cpSheet->isHidden(); }));
    EXPECT_GE(mock.changePasswordCalls, 2);
    window.close();
}

TEST(DesktopAccountUi, KeepSignedInPersistsCfgWrapKeyAndDisablesWhenKeystoreUnavailable) {
    MockAccountHttpServer mock;
    const FakeCores cores;
    const QString ini = cores.directory.filePath("desktop.ini");
    {
        QSettings initSettings(ini, QSettings::IniFormat);
        initSettings.setValue("network/accountServer", mock.baseUrl());
        initSettings.sync();
    }

    auto backing = std::make_shared<SharedMemoryKeystore::Backing>();
    backing->available = true;
    const ScopedKeystoreFactory ksGuard(backing);

    QByteArray savedWrapKey;
    QByteArray savedEnvelope;
    {
        QSettings s1(ini, QSettings::IniFormat);
        ashdesk::MainWindow w1(s1, cores.directory.path(), cores.directory.filePath("data"));
        w1.show();
        control<QPushButton>(w1, "nav4")->click();
        control<QPushButton>(w1, "accountTabRegister")->click();
        control<QLineEdit>(w1, "accountEmail")->setText(QStringLiteral("alex@example.com"));
        control<QLineEdit>(w1, "accountPassword")->setText(QStringLiteral("KeepSign1!"));
        typeOtpDigits(control<ashdesk::OtpSixInput>(w1, "accountRegisterOtp"), QStringLiteral("123456"));
        auto *keep = control<QCheckBox>(w1, "accountKeepSignedIn");
        EXPECT_TRUE(keep->isEnabled());
        keep->setChecked(true);
        control<QCheckBox>(w1, "accountAgreeTerms")->setChecked(true);
        control<QPushButton>(w1, "accountSubmit")->click();

        auto *rootStack = control<QStackedWidget>(w1, "accountRootStack");
        ASSERT_TRUE(waitUntil([&] { return rootStack->currentIndex() == 1; }));
        auto *ap = ashdesk::MainWindowTestAccess::accountPage(w1);
        ASSERT_NE(ap, nullptr);
        ASSERT_TRUE(ap->currentSession().has_value());
        savedWrapKey = ap->currentSession()->cfgWrapKey;
        savedEnvelope = ap->currentSession()->cfgKeyEnvelope;
        EXPECT_EQ(savedWrapKey.size(), 32);
        EXPECT_FALSE(backing->blob.isEmpty());
        w1.close();
    }

    // Reopen MainWindow -> restores signed-in session + cfgWrapKey/cfgKeyEnvelope automatically
    {
        QSettings s2(ini, QSettings::IniFormat);
        ashdesk::MainWindow w2(s2, cores.directory.path(), cores.directory.filePath("data"));
        w2.show();
        auto *rootStack = control<QStackedWidget>(w2, "accountRootStack");
        EXPECT_EQ(rootStack->currentIndex(), 1);
        auto *ap = ashdesk::MainWindowTestAccess::accountPage(w2);
        ASSERT_NE(ap, nullptr);
        ASSERT_TRUE(ap->currentSession().has_value());
        EXPECT_EQ(ap->currentSession()->cfgWrapKey, savedWrapKey);
        EXPECT_EQ(ap->currentSession()->cfgKeyEnvelope, savedEnvelope);

        // P-UI53-4=A crash dump prompt on exportDiagnostics while signed in
        const QDir dataDir(cores.directory.filePath("data"));
        ASSERT_TRUE(dataDir.mkpath(QStringLiteral(".")));
        {
            QFile dmp(dataDir.filePath(QStringLiteral("ashdesk-crash-20261208.dmp")));
            ASSERT_TRUE(dmp.open(QIODevice::WriteOnly));
            dmp.write("MINIDUMP");
        }
        const QString zipOut = cores.directory.filePath(QStringLiteral("diag-ui53.zip"));
        ashdesk::MainWindowTestAccess::setDiagnosticsFilePicker(w2, [zipOut](const QString &) { return zipOut; });
        ashdesk::MainWindowTestAccess::triggerExportDiagnostics(w2);
        auto *dumpSheet = control<QWidget>(w2, "diagnosticsDumpSheet");
        EXPECT_FALSE(dumpSheet->isHidden());
        control<QPushButton>(w2, "diagDumpContinue")->click();
        EXPECT_TRUE(dumpSheet->isHidden());
        ASSERT_TRUE(QFileInfo::exists(zipOut));
        QProcess unzip;
        unzip.start(ashdesk::zipTool(), {QStringLiteral("-tf"), zipOut});
        ASSERT_TRUE(unzip.waitForFinished(10000));
        ASSERT_EQ(unzip.exitStatus(), QProcess::NormalExit);
        ASSERT_EQ(unzip.exitCode(), 0);
        const QString listing = QString::fromUtf8(unzip.readAllStandardOutput());
        EXPECT_FALSE(listing.contains(QStringLiteral("account_session.dpapi")));
        EXPECT_FALSE(listing.contains(QStringLiteral("account_device_id")));

        // Sign out invokes ISyncCoordinator::onLogoutCleanup and wipes persisted session blob
        struct SpySyncCoordinator final : public ashdesk::ISyncCoordinator {
            void onSyncNowRequested() override {}
            void onSyncToggleChanged(const QString &, bool) override {}
            void onRemoteDeviceRemoved(const QString &) override {}
            void onLogoutCleanup(bool clearSyncedSecrets) override {
                cleanupCalled = true;
                clearedSecrets = clearSyncedSecrets;
            }
            bool cleanupCalled = false;
            bool clearedSecrets = false;
        } spyCoordinator;
        ap->setSyncCoordinator(&spyCoordinator);
        control<QPushButton>(w2, "nav4")->click();
        control<QPushButton>(w2, "accountLogoutBtn")->click();
        QTest::qWait(20);
        auto *clearSecrets = control<QCheckBox>(w2, "logoutClearSecrets");
        EXPECT_FALSE(clearSecrets->isHidden());
        clearSecrets->setChecked(true);
        control<QPushButton>(w2, "logoutConfirm")->click();
        ASSERT_TRUE(waitUntil([&] { return rootStack->currentIndex() == 0; }));
        EXPECT_TRUE(spyCoordinator.cleanupCalled);
        EXPECT_TRUE(spyCoordinator.clearedSecrets);
        EXPECT_TRUE(backing->blob.isEmpty());
        ap->setSyncCoordinator(nullptr);
        w2.close();
    }

    // Unavailable keystore disables KeepSignedIn checkbox + shows notice
    backing->available = false;
    {
        QSettings s3(ini, QSettings::IniFormat);
        ashdesk::MainWindow w3(s3, cores.directory.path(), cores.directory.filePath("data"));
        w3.show();
        control<QPushButton>(w3, "nav4")->click();
        auto *keep = control<QCheckBox>(w3, "accountKeepSignedIn");
        EXPECT_FALSE(keep->isEnabled());
        EXPECT_FALSE(keep->isChecked());
        EXPECT_FALSE(control<QLabel>(w3, "accountKeystoreNotice")->isHidden());
        w3.close();
    }
}

namespace {

struct MockSyncDevicesHttpServer {
    struct StoredSlot {
        QByteArray recordIdRaw;
        QString recordIdHex;
        uint32_t keyEpoch = 1;
        uint64_t version = 1;
        uint64_t syncSeq = 1;
        bool deleted = false;
        qint64 updatedAtMs = 0;
        QString lastMutationId;
        QString updatedByDevice;
        QByteArray ciphertext;
    };

    QTcpServer server;
    uint32_t cfgKeyEpoch = 1;
    uint64_t devSyncSeq = 0;
    uint64_t minRetainedSeq = 0;
    QList<StoredSlot> storedSlots;
    QByteArray lastCapturedBody;
    QString lastCapturedPath;

    MockSyncDevicesHttpServer() {
        EXPECT_TRUE(server.listen(QHostAddress::LocalHost, 0));
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            while (QTcpSocket *sock = server.nextPendingConnection()) {
                auto buf = std::make_shared<QByteArray>();
                QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, sock, buf] {
                    buf->append(sock->readAll());
                    const qsizetype hdrEnd = buf->indexOf("\r\n\r\n");
                    if (hdrEnd < 0) return;
                    const QByteArray hdr = buf->left(hdrEnd);
                    qsizetype contentLen = 0;
                    for (const QByteArray &line : hdr.split('\n')) {
                        if (line.toLower().startsWith("content-length:")) {
                            contentLen = line.mid(15).trimmed().toInt();
                        }
                    }
                    if (buf->size() < hdrEnd + 4 + contentLen) return;
                    const QList<QByteArray> parts = hdr.split('\n').first().trimmed().split(' ');
                    const QByteArray method = parts.value(0);
                    const QByteArray fullPath = parts.value(1);
                    const QByteArray bodyBytes = buf->mid(hdrEnd + 4, contentLen);
                    const QJsonObject reqObj = QJsonDocument::fromJson(bodyBytes).object();

                    int code = 200;
                    QByteArray json;
                    if (method == "GET" && fullPath.startsWith("/api/v1/sync/devices")) {
                        const QUrl u(QString::fromUtf8(fullPath));
                        const QUrlQuery q(u);
                        const uint64_t sinceSeq = q.queryItemValue(QStringLiteral("since_seq")).toULongLong();
                        if (sinceSeq > 0 && sinceSeq < minRetainedSeq) {
                            code = 410;
                            QJsonObject err;
                            err.insert("error", "cursor_expired");
                            err.insert("min_retained_seq", static_cast<qint64>(minRetainedSeq));
                            json = QJsonDocument(err).toJson(QJsonDocument::Compact);
                        } else {
                            QJsonArray arr;
                            for (const StoredSlot &s : std::as_const(storedSlots)) {
                                if (s.syncSeq > sinceSeq) arr.append(slotToJson(s));
                            }
                            QJsonObject resp;
                            resp.insert("cfg_key_epoch", static_cast<qint64>(cfgKeyEpoch));
                            resp.insert("server_seq", static_cast<qint64>(devSyncSeq));
                            resp.insert("min_retained_seq", static_cast<qint64>(minRetainedSeq));
                            resp.insert("has_more", false);
                            resp.insert("items", arr);
                            json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                        }
                    } else if (method == "PUT" && fullPath.startsWith("/api/v1/sync/devices/")) {
                        lastCapturedPath = QString::fromUtf8(fullPath);
                        lastCapturedBody = bodyBytes;
                        const QString hex = QString::fromUtf8(fullPath.mid(21));
                        const QByteArray recIdRaw = QByteArray::fromHex(hex.toLatin1());
                        const uint64_t baseVer = static_cast<uint64_t>(reqObj.value("base_version").toInteger());
                        const QString mutId = reqObj.value("client_mutation_id").toString();
                        const uint32_t reqEpoch = static_cast<uint32_t>(reqObj.value("key_epoch").toInteger());
                        const bool del = reqObj.value("deleted").toBool();
                        const QByteArray ct = QByteArray::fromBase64(reqObj.value("ciphertext_b64").toString().toLatin1());

                        if (reqEpoch != cfgKeyEpoch) {
                            code = 409;
                            QJsonObject err{{"error", "epoch_mismatch"},
                                            {"current_cfg_epoch", static_cast<qint64>(cfgKeyEpoch)}};
                            json = QJsonDocument(err).toJson(QJsonDocument::Compact);
                        } else {
                            StoredSlot *found = nullptr;
                            for (StoredSlot &s : storedSlots) {
                                if (s.recordIdHex == hex) {
                                    found = &s;
                                    break;
                                }
                            }
                            if (!found) {
                                if (baseVer != 0) {
                                    code = 400;
                                    json = R"({"error":"invalid_version"})";
                                } else {
                                    StoredSlot created{recIdRaw,
                                                       hex,
                                                       cfgKeyEpoch,
                                                       1,
                                                       ++devSyncSeq,
                                                       del,
                                                       QDateTime::currentMSecsSinceEpoch(),
                                                       mutId,
                                                       QStringLiteral("dev-A"),
                                                       ct};
                                    storedSlots.append(created);
                                    QJsonObject resp{{"version", 1}, {"sync_seq", static_cast<qint64>(created.syncSeq)}};
                                    json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                                }
                            } else if (found->version == baseVer + 1 && !mutId.isEmpty() &&
                                       found->lastMutationId == mutId) {
                                QJsonObject resp{{"version", static_cast<qint64>(found->version)},
                                                 {"sync_seq", static_cast<qint64>(found->syncSeq)}};
                                json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                            } else if (baseVer != found->version) {
                                code = 409;
                                QJsonObject err{{"error", "version_mismatch"}, {"server_record", slotToJson(*found)}};
                                json = QJsonDocument(err).toJson(QJsonDocument::Compact);
                            } else {
                                found->version += 1;
                                found->syncSeq = ++devSyncSeq;
                                found->deleted = del;
                                found->ciphertext = ct;
                                found->lastMutationId = mutId;
                                QJsonObject resp{{"version", static_cast<qint64>(found->version)},
                                                 {"sync_seq", static_cast<qint64>(found->syncSeq)}};
                                json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                            }
                        }
                    } else if (method == "GET" && fullPath == "/api/v1/account/devices") {
                        json = R"({"devices":[]})";
                    } else if (method == "POST" && fullPath == "/api/v1/account/token/refresh") {
                        json = R"({"access_token":"acc_refreshed","refresh_token":"ref_refreshed"})";
                    } else if (method == "POST" && fullPath == "/api/v1/account/logout") {
                        json = R"({"ok":true})";
                    } else {
                        code = 404;
                        json = R"({"error":"not_found"})";
                    }

                    const QByteArray reply = "HTTP/1.1 " + QByteArray::number(code) + " OK\r\n" +
                                             "Content-Type: application/json\r\nContent-Length: " +
                                             QByteArray::number(json.size()) + "\r\nConnection: close\r\n\r\n" + json;
                    sock->write(reply);
                    sock->flush();
                    sock->disconnectFromHost();
                });
                QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });
    }

    static QJsonObject slotToJson(const StoredSlot &s) {
        return QJsonObject{
            {"record_id", s.recordIdHex},
            {"key_epoch", static_cast<qint64>(s.keyEpoch)},
            {"version", static_cast<qint64>(s.version)},
            {"sync_seq", static_cast<qint64>(s.syncSeq)},
            {"deleted", s.deleted},
            {"updated_at_ms", s.updatedAtMs},
            {"updated_by_device", s.updatedByDevice},
            {"ciphertext_b64", QString::fromLatin1(s.ciphertext.toBase64())},
        };
    }

    QString baseUrl() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()); }
};

} // namespace

TEST(DesktopDeviceSync, ZeroKnowledgePaddingAadTamperAndRollbackRejection) {
    const QByteArray kCfg(32, '\x42');
    const QString accountId = QStringLiteral("11111111-2222-3333-4444-555555555555");

    // 1. Different-length custom names pad to identical ciphertext bucket length and omit plaintext identifiers
    ashdesk::DeviceRecord recShort;
    recShort.key = QStringLiteral("482113905");
    recShort.connectTarget = QStringLiteral("482113905");
    recShort.customName = QStringLiteral("A");
    recShort.group = QStringLiteral("G");

    ashdesk::DeviceRecord recLong = recShort;
    recLong.customName = QStringLiteral("Production Rendering Workstation Node 01");
    recLong.group = QStringLiteral("Studio Team");

    const QByteArray idA = ashdesk::DeviceSyncEngine::computeRecordIdRaw(kCfg, recShort.key);
    const QByteArray ctShort = ashdesk::DeviceSyncEngine::encryptDevicePayload(
        kCfg, accountId, idA, 1, 1, false,
        ashdesk::DeviceSyncEngine::serializeRecordPlaintext(recShort, QStringLiteral("dev-1"), QStringLiteral("HostA")));
    const QByteArray ctLong = ashdesk::DeviceSyncEngine::encryptDevicePayload(
        kCfg, accountId, idA, 1, 1, false,
        ashdesk::DeviceSyncEngine::serializeRecordPlaintext(recLong, QStringLiteral("dev-1"), QStringLiteral("HostA")));
    EXPECT_EQ(ctShort.size(), ctLong.size());
    EXPECT_FALSE(ctShort.contains("482113905"));
    EXPECT_FALSE(ctLong.contains("Production Rendering Workstation"));

    // 2. Swapping record_id or forging deleted=true fails AEAD verification
    ashdesk::SyncDeviceItem validItem;
    validItem.recordIdRaw = idA;
    validItem.recordIdHex = QString::fromLatin1(idA.toHex());
    validItem.keyEpoch = 1;
    validItem.version = 1;
    validItem.syncSeq = 1;
    validItem.deleted = false;
    validItem.ciphertext = ctShort;
    ASSERT_TRUE(ashdesk::DeviceSyncEngine::decryptDeviceItem(kCfg, accountId, validItem).has_value());

    ashdesk::SyncDeviceItem forgedDelete = validItem;
    forgedDelete.deleted = true;
    EXPECT_FALSE(ashdesk::DeviceSyncEngine::decryptDeviceItem(kCfg, accountId, forgedDelete).has_value());

    ashdesk::SyncDeviceItem swappedId = validItem;
    swappedId.recordIdRaw = ashdesk::DeviceSyncEngine::computeRecordIdRaw(kCfg, QStringLiteral("999888777"));
    EXPECT_FALSE(ashdesk::DeviceSyncEngine::decryptDeviceItem(kCfg, accountId, swappedId).has_value());

    // 3. Same-epoch monotonicity rejects stale replay (version <= syncVersion)
    MockSyncDevicesHttpServer mock;
    ashdesk::AccountClient client;
    client.setBaseUrl(mock.baseUrl());
    client.setTokens(QStringLiteral("acc"), QStringLiteral("ref"));

    ashdesk::DeviceBook book;
    book.bindSyncedAccount(accountId);
    book.upsertManual(QStringLiteral("482113905"), 44100, QStringLiteral("NewestLocal"), QStringLiteral("Lab"));
    ashdesk::DeviceRecord *mut = book.findMutableByKey(QStringLiteral("482113905"));
    ASSERT_NE(mut, nullptr);
    mut->syncVersion = 5;
    mut->syncKeyEpoch = 1;
    mut->clearSyncDirty();
    book.setSyncCursor(1, 1);

    // Server replays old version=3 for same epoch=1
    ashdesk::DeviceRecord staleRec = *mut;
    staleRec.customName = QStringLiteral("StaleReplay");
    const QByteArray staleCt = ashdesk::DeviceSyncEngine::encryptDevicePayload(
        kCfg, accountId, idA, 1, 3, false,
        ashdesk::DeviceSyncEngine::serializeRecordPlaintext(staleRec, QStringLiteral("dev-old"), QStringLiteral("Old")));
    mock.devSyncSeq = 1;
    mock.storedSlots.append(
        {idA, QString::fromLatin1(idA.toHex()), 1, 3, ++mock.devSyncSeq, false, 1000, {}, {}, staleCt});

    ashdesk::AccountSessionData sess;
    sess.accountId = accountId;
    sess.email = QStringLiteral("alex@example.com");
    sess.refreshToken = QStringLiteral("ref");
    sess.cachedCfgKey = kCfg;
    sess.cfgKeyEpoch = 1;

    ashdesk::DeviceSyncEngine engine(book, client);
    engine.setSessionContext(&sess, true);
    bool done = false;
    QObject::connect(&engine, &ashdesk::DeviceSyncEngine::syncFinished, &engine, [&](bool) { done = true; });
    engine.syncNow();
    ASSERT_TRUE(waitUntil([&] { return done; }));

    const ashdesk::DeviceRecord *after = book.findByKey(QStringLiteral("482113905"));
    ASSERT_NE(after, nullptr);
    EXPECT_EQ(after->customName, QStringLiteral("NewestLocal"));
    EXPECT_EQ(after->syncVersion, 5u);
}

TEST(DesktopDeviceSync, CrossEpochRotationPreservesTombstonesAndOfflineDirtyFields) {
    MockSyncDevicesHttpServer mock;
    const QByteArray kCfgNew(32, '\x22');
    const QString accountId = QStringLiteral("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee");

    // Device C previously synced at epoch 1 with 2 records: 111222333 (clean) & 444555666 (offline group dirty)
    ashdesk::DeviceBook bookC;
    bookC.bindSyncedAccount(accountId);
    bookC.upsertManual(QStringLiteral("111222333"), 44100, QStringLiteral("CleanPeer"), QStringLiteral("OldGrp"));
    bookC.upsertManual(QStringLiteral("444555666"), 44100, QStringLiteral("SharedPeer"), QStringLiteral("Default"));
    for (const QString &k : {QStringLiteral("111222333"), QStringLiteral("444555666")}) {
        auto *r = bookC.findMutableByKey(k);
        ASSERT_NE(r, nullptr);
        r->syncVersion = 4;
        r->syncKeyEpoch = 1;
        r->clearSyncDirty();
    }
    bookC.setSyncCursor(10, 1);

    // Offline edit on C: changes group of 444555666 to "OfflineGroup"
    ASSERT_TRUE(bookC.renameAndGroup(QStringLiteral("444555666"), QStringLiteral("SharedPeer"), QStringLiteral("OfflineGroup")));

    // Device A rotated epoch 1 -> 2: deleted 111222333 (tombstone version=1) and renamed 444555666 -> "RenamedByA" (version=1)
    mock.cfgKeyEpoch = 2;
    mock.devSyncSeq = 20;
    mock.minRetainedSeq = 21;
    const QByteArray idDel = ashdesk::DeviceSyncEngine::computeRecordIdRaw(kCfgNew, QStringLiteral("111222333"));
    const QByteArray ctDel = ashdesk::DeviceSyncEngine::encryptDevicePayload(
        kCfgNew, accountId, idDel, 2, 1, true,
        ashdesk::DeviceSyncEngine::serializeTombstonePlaintext(QStringLiteral("111222333"), 2000,
                                                               QStringLiteral("dev-A"), QStringLiteral("HostA")));
    mock.storedSlots.append({idDel, QString::fromLatin1(idDel.toHex()), 2, 1, ++mock.devSyncSeq, true, 2000, {},
                             QStringLiteral("dev-A"), ctDel});

    ashdesk::DeviceRecord recA;
    recA.key = QStringLiteral("444555666");
    recA.connectTarget = QStringLiteral("444555666");
    recA.customName = QStringLiteral("RenamedByA");
    recA.group = QStringLiteral("Default");
    const QByteArray idLive = ashdesk::DeviceSyncEngine::computeRecordIdRaw(kCfgNew, QStringLiteral("444555666"));
    const QByteArray ctLive = ashdesk::DeviceSyncEngine::encryptDevicePayload(
        kCfgNew, accountId, idLive, 2, 1, false,
        ashdesk::DeviceSyncEngine::serializeRecordPlaintext(recA, QStringLiteral("dev-A"), QStringLiteral("HostA")));
    mock.storedSlots.append({idLive, QString::fromLatin1(idLive.toHex()), 2, 1, ++mock.devSyncSeq, false, 2000, {},
                             QStringLiteral("dev-A"), ctLive});

    ashdesk::AccountClient client;
    client.setBaseUrl(mock.baseUrl());
    client.setTokens(QStringLiteral("acc"), QStringLiteral("ref"));
    ashdesk::AccountSessionData sessNew;
    sessNew.accountId = accountId;
    sessNew.email = QStringLiteral("alex@example.com");
    sessNew.refreshToken = QStringLiteral("ref");
    sessNew.cachedCfgKey = kCfgNew;
    sessNew.cfgKeyEpoch = 2;

    ashdesk::DeviceSyncEngine engine(bookC, client);
    engine.setLocalDeviceMeta(QStringLiteral("dev-C"), QStringLiteral("HostC"));
    engine.setSessionContext(&sessNew, true);
    bool done = false;
    QObject::connect(&engine, &ashdesk::DeviceSyncEngine::syncFinished, &engine, [&](bool clean) {
        if (clean) done = true;
    });
    engine.syncNow();
    ASSERT_TRUE(waitUntil([&] { return done; }));

    // 111222333 removed via migrated tombstone; 444555666 merged both "RenamedByA" & "OfflineGroup" cleanly at v2!
    EXPECT_EQ(bookC.findByKey(QStringLiteral("111222333")), nullptr);
    const ashdesk::DeviceRecord *merged = bookC.findByKey(QStringLiteral("444555666"));
    ASSERT_NE(merged, nullptr);
    EXPECT_EQ(merged->customName, QStringLiteral("RenamedByA"));
    EXPECT_EQ(merged->group, QStringLiteral("OfflineGroup"));
    EXPECT_EQ(merged->syncVersion, 2u);
    EXPECT_EQ(merged->syncKeyEpoch, 2u);
    EXPECT_TRUE(engine.conflicts().isEmpty());
}

TEST(DesktopDeviceSync, PassiveConnectionTimestampDoesNotTriggerFalseConflict) {
    MockSyncDevicesHttpServer mock;
    const QByteArray kCfg(32, '\x55');
    const QString accountId = QStringLiteral("bbbbbbbb-cccc-dddd-eeee-ffffffffffff");

    ashdesk::DeviceBook book;
    book.bindSyncedAccount(accountId);
    book.upsertManual(QStringLiteral("777888999"), 44100, QStringLiteral("RenderBox"), QStringLiteral("Art"));
    auto *rec = book.findMutableByKey(QStringLiteral("777888999"));
    ASSERT_NE(rec, nullptr);
    rec->syncVersion = 2;
    rec->syncKeyEpoch = 1;
    rec->lastConnectedAt = 1700000000;
    rec->clearSyncDirty();
    book.setSyncCursor(1, 1);

    // Passive connect and online state probes must NOT mark dirty or emit syncMutationOccurred()
    int mutationSignals = 0;
    QObject::connect(&book, &ashdesk::DeviceBook::syncMutationOccurred, &book, [&] { ++mutationSignals; });
    book.rememberConnect(QStringLiteral("777888999"), 44100, 1700005000);
    book.updateOnlineState(QStringLiteral("777888999"), true, QStringLiteral("RenderBoxHost"), 1700005005);
    EXPECT_EQ(book.findByKey(QStringLiteral("777888999"))->dirtyMask, 0u);
    EXPECT_EQ(mutationSignals, 0);

    // Remote renamed to "RenderBox-V2" at version=3 with older timestamp
    ashdesk::DeviceRecord remoteRec;
    remoteRec.key = QStringLiteral("777888999");
    remoteRec.connectTarget = QStringLiteral("777888999");
    remoteRec.customName = QStringLiteral("RenderBox-V2");
    remoteRec.group = QStringLiteral("Art");
    remoteRec.lastConnectedAt = 1700001000;
    const QByteArray idRaw = ashdesk::DeviceSyncEngine::computeRecordIdRaw(kCfg, remoteRec.key);
    const QByteArray ct = ashdesk::DeviceSyncEngine::encryptDevicePayload(
        kCfg, accountId, idRaw, 1, 3, false,
        ashdesk::DeviceSyncEngine::serializeRecordPlaintext(remoteRec, QStringLiteral("dev-A"), QStringLiteral("HostA")));
    mock.devSyncSeq = 1;
    mock.storedSlots.append({idRaw, QString::fromLatin1(idRaw.toHex()), 1, 3, ++mock.devSyncSeq, false, 3000, {},
                             QStringLiteral("dev-A"), ct});

    ashdesk::AccountClient client;
    client.setBaseUrl(mock.baseUrl());
    client.setTokens(QStringLiteral("acc"), QStringLiteral("ref"));
    ashdesk::AccountSessionData sess;
    sess.accountId = accountId;
    sess.email = QStringLiteral("alex@example.com");
    sess.refreshToken = QStringLiteral("ref");
    sess.cachedCfgKey = kCfg;
    sess.cfgKeyEpoch = 1;

    ashdesk::DeviceSyncEngine engine(book, client);
    engine.setSessionContext(&sess, true);
    bool done = false;
    QObject::connect(&engine, &ashdesk::DeviceSyncEngine::syncFinished, &engine, [&](bool) { done = true; });
    engine.syncNow();
    ASSERT_TRUE(waitUntil([&] { return done; }));

    EXPECT_TRUE(engine.conflicts().isEmpty());
    const auto *after = book.findByKey(QStringLiteral("777888999"));
    ASSERT_NE(after, nullptr);
    EXPECT_EQ(after->customName, QStringLiteral("RenderBox-V2"));
    EXPECT_EQ(after->lastConnectedAt, 1700005000);
    EXPECT_EQ(after->syncVersion, 3u);
}

TEST(DesktopDeviceSync, InvalidVersionTriggersSingleRealignmentWithoutInfiniteLoop) {
    MockSyncDevicesHttpServer mock;
    const QByteArray kCfg(32, '\x66');
    const QString accountId = QStringLiteral("cccccccc-dddd-eeee-ffff-111111111111");

    // Client holds stale syncVersion = 8 (ahead of server) and server has version 1
    ashdesk::DeviceBook book;
    book.bindSyncedAccount(accountId);
    book.upsertManual(QStringLiteral("555666777"), 44100, QStringLiteral("LocalEdit"), QStringLiteral("Ops"));
    auto *rec = book.findMutableByKey(QStringLiteral("555666777"));
    ASSERT_NE(rec, nullptr);
    rec->syncVersion = 8;
    rec->syncKeyEpoch = 1;
    rec->syncBase = {};
    rec->syncBase.customName = QStringLiteral("BaseName");
    rec->syncBase.group = QStringLiteral("Ops");
    rec->dirtyMask = ashdesk::DeviceRecord::kDirtyName;
    book.setSyncCursor(1, 1);

    // Server only has empty slots or restored older snapshot v1, returning 400 invalid_version on base_version=8
    ashdesk::AccountClient client;
    client.setBaseUrl(mock.baseUrl());
    client.setTokens(QStringLiteral("acc"), QStringLiteral("ref"));
    ashdesk::AccountSessionData sess;
    sess.accountId = accountId;
    sess.email = QStringLiteral("alex@example.com");
    sess.refreshToken = QStringLiteral("ref");
    sess.cachedCfgKey = kCfg;
    sess.cfgKeyEpoch = 1;

    ashdesk::DeviceSyncEngine engine(book, client);
    engine.setSessionContext(&sess, true);
    int finishedCount = 0;
    bool lastClean = false;
    QString lastNotice;
    QObject::connect(&engine, &ashdesk::DeviceSyncEngine::syncStatusNotice, &engine,
                     [&](const QString &msg) { lastNotice = msg; });
    QObject::connect(&engine, &ashdesk::DeviceSyncEngine::syncFinished, &engine, [&](bool clean) {
        ++finishedCount;
        lastClean = clean;
    });
    engine.syncNow();
    ASSERT_TRUE(waitUntil([&] { return finishedCount == 1; }));
    EXPECT_TRUE(lastClean);
    EXPECT_EQ(lastNotice, QStringLiteral("同步校验异常，正在重新对齐列表"));
    EXPECT_EQ(book.findByKey(QStringLiteral("555666777"))->syncVersion, 1u);
}

TEST(DesktopDeviceSync, SameFieldConflictOpensDialogAndHonorsAllThreeChoices) {
    MockSyncDevicesHttpServer mock;
    const QByteArray kCfg(32, '\x71');
    const QString accountId = QStringLiteral("dddddddd-1111-2222-3333-444444444444");

    // Seed cloud v1 for 482113905 ("BaseWorkstation")
    ashdesk::DeviceRecord remoteBase;
    remoteBase.key = QStringLiteral("482113905");
    remoteBase.connectTarget = QStringLiteral("482113905");
    remoteBase.customName = QStringLiteral("BaseWorkstation");
    remoteBase.group = QStringLiteral("Work");
    const QByteArray idRaw = ashdesk::DeviceSyncEngine::computeRecordIdRaw(kCfg, remoteBase.key);
    const QByteArray ctV1 = ashdesk::DeviceSyncEngine::encryptDevicePayload(
        kCfg, accountId, idRaw, 1, 1, false,
        ashdesk::DeviceSyncEngine::serializeRecordPlaintext(remoteBase, QStringLiteral("dev-M"),
                                                            QStringLiteral("MacBook-Pro")));
    mock.storedSlots.append({idRaw, QString::fromLatin1(idRaw.toHex()), 1, 1, ++mock.devSyncSeq, false, 1000, {},
                             QStringLiteral("dev-M"), ctV1});

    const FakeCores cores;
    const QString ini = cores.directory.filePath("desktop.ini");
    {
        QSettings initS(ini, QSettings::IniFormat);
        initS.setValue("network/accountServer", mock.baseUrl());
        initS.sync();
    }

    QSettings settings(ini, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    ashdesk::AccountSessionData sess;
    sess.accountId = accountId;
    sess.email = QStringLiteral("alex@example.com");
    sess.refreshToken = QStringLiteral("ref_tok");
    sess.cachedCfgKey = kCfg;
    sess.cfgKeyEpoch = 1;
    ashdesk::MainWindowTestAccess::accountClient(window).setTokens(QStringLiteral("acc_tok"), QStringLiteral("ref_tok"));
    auto *ap = ashdesk::MainWindowTestAccess::accountPage(window);
    ASSERT_NE(ap, nullptr);
    ap->setSignedInSession(sess, false);
    ashdesk::MainWindowTestAccess::deviceSync(window).setSessionContext(&sess, true);

    // Sync baseline v1 cleanly
    control<QPushButton>(window, "nav4")->click();
    control<QPushButton>(window, "accountSyncNowBtn")->click();
    auto &book = ashdesk::MainWindowTestAccess::deviceBook(window);
    ASSERT_TRUE(waitUntil([&] {
        const auto *r = book.findByKey(QStringLiteral("482113905"));
        return r && r->syncVersion == 1u;
    }));

    // Peer MacBook-Pro updates cloud to v2 ("RenderNode") while local updates to "OfficePc"
    ashdesk::DeviceRecord peerV2 = remoteBase;
    peerV2.customName = QStringLiteral("RenderNode");
    const QByteArray ctV2 = ashdesk::DeviceSyncEngine::encryptDevicePayload(
        kCfg, accountId, idRaw, 1, 2, false,
        ashdesk::DeviceSyncEngine::serializeRecordPlaintext(peerV2, QStringLiteral("dev-M"),
                                                            QStringLiteral("MacBook-Pro")));
    mock.storedSlots[0].version = 2;
    mock.storedSlots[0].syncSeq = ++mock.devSyncSeq;
    mock.storedSlots[0].ciphertext = ctV2;

    ASSERT_TRUE(book.renameAndGroup(QStringLiteral("482113905"), QStringLiteral("OfficePc"), QStringLiteral("Work")));
    control<QPushButton>(window, "accountSyncNowBtn")->click();

    auto *conflictSheet = control<QWidget>(window, "syncConflictSheet");
    ASSERT_TRUE(waitUntil([&] { return !conflictSheet->isHidden(); }));
    EXPECT_EQ(control<QPushButton>(window, "syncConflictUseRemote")->text(), QStringLiteral("用 MacBook-Pro 的"));

    // 1. "稍后再说" keeps deferred banner visible on AccountPage
    control<QPushButton>(window, "syncConflictLater")->click();
    EXPECT_TRUE(conflictSheet->isHidden());
    auto *banner = control<QFrame>(window, "accountSyncConflictBanner");
    EXPECT_FALSE(banner->isHidden());
    EXPECT_TRUE(control<QLabel>(window, "accountSyncConflictLabel")->text().contains(u'1'));

    // Reopen via banner "处理…" and test "用 MacBook-Pro 的"
    control<QPushButton>(window, "accountSyncConflictResolveBtn")->click();
    ASSERT_FALSE(conflictSheet->isHidden());
    control<QPushButton>(window, "syncConflictUseRemote")->click();
    EXPECT_TRUE(conflictSheet->isHidden());
    EXPECT_TRUE(banner->isHidden());
    EXPECT_EQ(book.findByKey(QStringLiteral("482113905"))->customName, QStringLiteral("RenderNode"));
    EXPECT_EQ(book.findByKey(QStringLiteral("482113905"))->syncVersion, 2u);

    // 2. Create another concurrent conflict (cloud v3 "StudioMac", local "LocalMaster") and choose "用这台的"
    ashdesk::DeviceRecord peerV3 = peerV2;
    peerV3.customName = QStringLiteral("StudioMac");
    const QByteArray ctV3 = ashdesk::DeviceSyncEngine::encryptDevicePayload(
        kCfg, accountId, idRaw, 1, 3, false,
        ashdesk::DeviceSyncEngine::serializeRecordPlaintext(peerV3, QStringLiteral("dev-M"),
                                                            QStringLiteral("MacBook-Pro")));
    mock.storedSlots[0].version = 3;
    mock.storedSlots[0].syncSeq = ++mock.devSyncSeq;
    mock.storedSlots[0].ciphertext = ctV3;

    ASSERT_TRUE(
        book.renameAndGroup(QStringLiteral("482113905"), QStringLiteral("LocalMaster"), QStringLiteral("Work")));
    control<QPushButton>(window, "accountSyncNowBtn")->click();
    ASSERT_TRUE(waitUntil([&] { return !conflictSheet->isHidden(); }));

    control<QPushButton>(window, "syncConflictUseLocal")->click();
    ASSERT_TRUE(waitUntil([&] {
        const auto *r = book.findByKey(QStringLiteral("482113905"));
        return mock.storedSlots[0].version == 4u && r && r->syncVersion == 4u && banner->isHidden();
    }));
    EXPECT_EQ(book.findByKey(QStringLiteral("482113905"))->customName, QStringLiteral("LocalMaster"));
    EXPECT_EQ(book.findByKey(QStringLiteral("482113905"))->syncVersion, 4u);
    EXPECT_TRUE(banner->isHidden());

    // 3. Narrow 640x480 + English translation check on conflict dialog & banner
    window.resize(640, 480);
    QTest::qWait(20);
    auto *scroll = qobject_cast<QScrollArea *>(control<QStackedWidget>(window, "pages")->currentWidget());
    ASSERT_NE(scroll, nullptr);
    EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);
    window.close();

    const struct EnglishGuard {
        EnglishGuard() { ashdesk::useLanguage(2); }
        ~EnglishGuard() { ashdesk::useLanguage(1); }
    } english;
    QSettings enSettings(ini, QSettings::IniFormat);
    ashdesk::MainWindow enWin(enSettings, cores.directory.path(), cores.directory.filePath("data_en"));
    enWin.show();
    ashdesk::DeviceSyncConflict sample;
    sample.key = QStringLiteral("482113905");
    sample.displayTarget = QStringLiteral("Workstation (482 113 905)");
    sample.remoteDeviceName = QStringLiteral("MacBook-Pro");
    sample.localRecord.key = sample.key;
    sample.localRecord.customName = QStringLiteral("LocalMaster");
    sample.remotePayload.key = sample.key;
    sample.remotePayload.customName = QStringLiteral("StudioMac");
    sample.changedFields = {QStringLiteral("name")};
    auto *enDlg = enWin.findChild<ashdesk::SyncConflictDialog *>();
    ASSERT_NE(enDlg, nullptr);
    enDlg->setDeviceConflicts({sample});
    expectNoChinese(screenTexts(*enDlg));
    auto *enAp = ashdesk::MainWindowTestAccess::accountPage(enWin);
    enAp->setPendingSyncConflicts(1);
    expectNoChinese(screenTexts(*control<QFrame>(enWin, "accountSyncConflictBanner")));
    enWin.close();
}

TEST(DesktopDeviceSync, DeleteVsEditConflictAndPairedInMemoryCoexistence) {
    MockSyncDevicesHttpServer mock;
    const QByteArray kCfg(32, '\x82');
    const QString accountId = QStringLiteral("eeeeeeee-1111-2222-3333-444444444444");

    // Pre-sync two records: 123123123 (will be offline-edited) and 456456456 (clean, engine-paired)
    const FakeCores cores;
    const QString ini = cores.directory.filePath("desktop.ini");
    {
        QSettings initS(ini, QSettings::IniFormat);
        initS.setValue("network/accountServer", mock.baseUrl());
        initS.sync();
    }

    QSettings settings(ini, QSettings::IniFormat);
    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath("data"));
    window.show();

    auto &book = ashdesk::MainWindowTestAccess::deviceBook(window);
    book.bindSyncedAccount(accountId);
    const QString devHex = QStringLiteral("00112233445566778899aabbccddeeff");
    book.upsertManual(QStringLiteral("123123123"), 44100, QStringLiteral("Node1"), QStringLiteral("Alpha"));
    book.upsertManual(QStringLiteral("456456456"), 44100, QStringLiteral("PairedNode"), QStringLiteral("Beta"));
    ASSERT_TRUE(book.bindPairedId(QStringLiteral("456456456"), devHex));
    book.applyEnginePaired({ashdesk::PairedState{devHex, QStringLiteral("456456456"), 0x0F, 1700000000, false, 0, false}});

    for (const QString &k : {QStringLiteral("123123123"), QStringLiteral("456456456")}) {
        auto *r = book.findMutableByKey(k);
        ASSERT_NE(r, nullptr);
        r->syncVersion = 1;
        r->syncKeyEpoch = 1;
        r->clearSyncDirty();
    }
    book.setSyncCursor(2, 1);

    // Offline edit on 123123123 while remote deleted both 123123123 and 456456456 at v2
    ASSERT_TRUE(book.renameAndGroup(QStringLiteral("123123123"), QStringLiteral("Node1"), QStringLiteral("EditedOffline")));
    mock.devSyncSeq = 2;
    for (const QString &k : {QStringLiteral("123123123"), QStringLiteral("456456456")}) {
        const QByteArray idRaw = ashdesk::DeviceSyncEngine::computeRecordIdRaw(kCfg, k);
        const QByteArray ct = ashdesk::DeviceSyncEngine::encryptDevicePayload(
            kCfg, accountId, idRaw, 1, 2, true,
            ashdesk::DeviceSyncEngine::serializeTombstonePlaintext(k, 5000, QStringLiteral("dev-R"),
                                                                   QStringLiteral("RemoteMac")));
        mock.storedSlots.append({idRaw, QString::fromLatin1(idRaw.toHex()), 1, 2, ++mock.devSyncSeq, true, 5000, {},
                                 QStringLiteral("dev-R"), ct});
    }

    ashdesk::AccountSessionData sess;
    sess.accountId = accountId;
    sess.email = QStringLiteral("alex@example.com");
    sess.refreshToken = QStringLiteral("ref_tok");
    sess.cachedCfgKey = kCfg;
    sess.cfgKeyEpoch = 1;
    ashdesk::MainWindowTestAccess::accountClient(window).setTokens(QStringLiteral("acc_tok"), QStringLiteral("ref_tok"));
    auto *ap = ashdesk::MainWindowTestAccess::accountPage(window);
    ap->setSignedInSession(sess, false);
    ashdesk::MainWindowTestAccess::deviceSync(window).setSessionContext(&sess, true);

    control<QPushButton>(window, "nav4")->click();
    control<QPushButton>(window, "accountSyncNowBtn")->click();

    // 1. Delete-vs-Edit conflict opens dialog on 123123123
    auto *conflictSheet = control<QWidget>(window, "syncConflictSheet");
    ASSERT_TRUE(waitUntil([&] { return !conflictSheet->isHidden(); }));
    const auto &conflicts = ashdesk::MainWindowTestAccess::deviceSync(window).conflicts();
    ASSERT_EQ(conflicts.size(), 1);
    EXPECT_EQ(conflicts[0].key, QStringLiteral("123123123"));
    EXPECT_TRUE(conflicts[0].remoteDeleted);

    // 2. Clean 456456456 was removed as persisted entry, yet inbound paired dev:<32hex> stays in memory (S3)
    EXPECT_EQ(book.findByKey(QStringLiteral("456456456")), nullptr);
    const auto *inbound = book.findByKey(QStringLiteral("dev:") + devHex);
    ASSERT_NE(inbound, nullptr);
    EXPECT_TRUE(inbound->isInboundOnly());
    EXPECT_TRUE(inbound->isPaired());
    EXPECT_TRUE(inbound->customName.isEmpty());
    EXPECT_TRUE(inbound->group.isEmpty());

    control<QPushButton>(window, "syncConflictLater")->click();
    window.close();
}

TEST(DesktopDeviceSync, FirstLoginReconcilesExistingLocalCloudAndTombstones) {
    MockSyncDevicesHttpServer mock;
    const QByteArray kCfg(32, '\x93');
    const QString accountId = QStringLiteral("ffffffff-1111-2222-3333-444444444444");

    // Cloud has: live 222000222 (group "CloudGrp") and tombstone 333000333
    ashdesk::DeviceRecord cloudLive;
    cloudLive.key = QStringLiteral("222000222");
    cloudLive.connectTarget = QStringLiteral("222000222");
    cloudLive.customName = QStringLiteral("SharedDev");
    cloudLive.group = QStringLiteral("CloudGrp");
    const QByteArray id2 = ashdesk::DeviceSyncEngine::computeRecordIdRaw(kCfg, cloudLive.key);
    const QByteArray ct2 = ashdesk::DeviceSyncEngine::encryptDevicePayload(
        kCfg, accountId, id2, 1, 1, false,
        ashdesk::DeviceSyncEngine::serializeRecordPlaintext(cloudLive, QStringLiteral("dev-A"), QStringLiteral("MacA")));
    mock.storedSlots.append({id2, QString::fromLatin1(id2.toHex()), 1, 1, ++mock.devSyncSeq, false, 1000, {},
                             QStringLiteral("dev-A"), ct2});

    const QByteArray id3 = ashdesk::DeviceSyncEngine::computeRecordIdRaw(kCfg, QStringLiteral("333000333"));
    const QByteArray ct3 = ashdesk::DeviceSyncEngine::encryptDevicePayload(
        kCfg, accountId, id3, 1, 1, true,
        ashdesk::DeviceSyncEngine::serializeTombstonePlaintext(QStringLiteral("333000333"), 1000,
                                                               QStringLiteral("dev-A"), QStringLiteral("MacA")));
    mock.storedSlots.append({id3, QString::fromLatin1(id3.toHex()), 1, 1, ++mock.devSyncSeq, true, 1000, {},
                             QStringLiteral("dev-A"), ct3});

    // Local pre-existing unsynced 3 devices
    ashdesk::DeviceBook book;
    book.upsertManual(QStringLiteral("111000111"), 44100, QStringLiteral("LocalOnly"), QStringLiteral("LocalGrp"));
    book.upsertManual(QStringLiteral("222000222"), 44100, QStringLiteral("SharedDev"), QStringLiteral("DifferentLocalGrp"));
    book.upsertManual(QStringLiteral("333000333"), 44100, QStringLiteral("DeletedOnCloud"), {});

    ashdesk::AccountClient client;
    client.setBaseUrl(mock.baseUrl());
    client.setTokens(QStringLiteral("acc"), QStringLiteral("ref"));
    ashdesk::AccountSessionData sess;
    sess.accountId = accountId;
    sess.email = QStringLiteral("alex@example.com");
    sess.refreshToken = QStringLiteral("ref");
    sess.cachedCfgKey = kCfg;
    sess.cfgKeyEpoch = 1;

    ashdesk::DeviceSyncEngine engine(book, client);
    engine.setSessionContext(&sess, true);
    bool done = false;
    QObject::connect(&engine, &ashdesk::DeviceSyncEngine::syncFinished, &engine, [&](bool) { done = true; });
    engine.syncNow();
    ASSERT_TRUE(waitUntil([&] { return done; }));

    // 111000111 uploaded cleanly; 222000222 & 333000333 entered conflicts without silent discard/overwrite
    EXPECT_EQ(book.findByKey(QStringLiteral("111000111"))->syncVersion, 1u);
    ASSERT_EQ(engine.conflicts().size(), 2);
    EXPECT_NE(book.findByKey(QStringLiteral("222000222")), nullptr);
    EXPECT_NE(book.findByKey(QStringLiteral("333000333")), nullptr);
}

namespace {

struct SharedMemoryVaultKeystore final : public ashdesk::IVaultKeystore {
    struct Backing {
        bool available = true;
        QByteArray vaultBlob;
        QByteArray secKeyBlob;
    };
    explicit SharedMemoryVaultKeystore(std::shared_ptr<Backing> b) : backing(std::move(b)) {}
    bool isPersistentAvailable() const override { return backing->available; }
    bool writeVaultBlob(const QString &, const QByteArray &blob) override {
        if (!backing->available) return false;
        backing->vaultBlob = blob;
        return true;
    }
    std::optional<QByteArray> readVaultBlob(const QString &) override {
        if (!backing->available || backing->vaultBlob.isEmpty()) return std::nullopt;
        return backing->vaultBlob;
    }
    bool clearVaultBlob(const QString &) override {
        backing->vaultBlob.clear();
        return true;
    }
    bool writeSecKeyBlob(const QString &, const QByteArray &blob) override {
        if (!backing->available) return false;
        backing->secKeyBlob = blob;
        return true;
    }
    std::optional<QByteArray> readSecKeyBlob(const QString &) override {
        if (!backing->available || backing->secKeyBlob.isEmpty()) return std::nullopt;
        return backing->secKeyBlob;
    }
    bool clearSecKeyBlob(const QString &) override {
        backing->secKeyBlob.clear();
        return true;
    }
    std::shared_ptr<Backing> backing;
};

struct ScopedVaultKeystoreFactory {
    explicit ScopedVaultKeystoreFactory(std::shared_ptr<SharedMemoryVaultKeystore::Backing> b) {
        ashdesk::MainWindowTestAccess::setVaultKeystoreFactory(
            [b = std::move(b)]() { return std::make_unique<SharedMemoryVaultKeystore>(b); });
    }
    ~ScopedVaultKeystoreFactory() { ashdesk::MainWindowTestAccess::setVaultKeystoreFactory({}); }
};

} // namespace

TEST(DesktopSecretsCrypto, DualEnvelopeUnlocksByPassphraseOr16CharNormalizedRecoveryCode) {
    const QString accountId = QStringLiteral("11112222-3333-4444-5555-666677778888");
    const QByteArray kSec = ashdesk::randomBytes(32);

    const QString recovery = ashdesk::generateRecoveryCode();
    EXPECT_EQ(recovery.size(), 19); // XXXX-XXXX-XXXX-XXXX
    const auto recEntropy = ashdesk::normalizeRecoveryCode(recovery);
    ASSERT_TRUE(recEntropy.has_value());
    EXPECT_EQ(recEntropy->size(), 10);

    // Lowercase, spaces, hyphens, and ambiguous O/I/L characters normalize to identical entropy
    QString messy = recovery.toLower();
    messy.replace(u'-', QStringLiteral("  "));
    const auto messyEntropy = ashdesk::normalizeRecoveryCode(messy);
    ASSERT_TRUE(messyEntropy.has_value());
    EXPECT_EQ(*messyEntropy, *recEntropy);

    const auto ambig = ashdesk::normalizeRecoveryCode(QStringLiteral("o0il-11oo-00ll-iiii"));
    const auto canonical = ashdesk::normalizeRecoveryCode(QStringLiteral("0011-1100-0011-1111"));
    ASSERT_TRUE(ambig.has_value());
    ASSERT_TRUE(canonical.has_value());
    EXPECT_EQ(*ambig, *canonical);

    ashdesk::PreloginKdfParams pwKdf;
    pwKdf.alg = ashdesk::KdfAlgorithm::Argon2id;
    pwKdf.salt = ashdesk::randomBytes(16);
    pwKdf.memoryKib = 16384;
    pwKdf.iterations = 2;
    pwKdf.parallelism = 1;

    ashdesk::PreloginKdfParams rcKdf = pwKdf;
    rcKdf.salt = ashdesk::randomBytes(16);

    const QByteArray envPw = ashdesk::sealSecretsEnvelope(
        QByteArrayView("MySyncPassphrase10"), pwKdf, kSec, accountId, 1, ashdesk::kSecEnvelopeSlotPassphrase);
    const QByteArray envRc = ashdesk::sealSecretsEnvelope(
        *recEntropy, rcKdf, kSec, accountId, 1, ashdesk::kSecEnvelopeSlotRecovery);
    ASSERT_FALSE(envPw.isEmpty());
    ASSERT_FALSE(envRc.isEmpty());

    const auto decPw = ashdesk::openSecretsEnvelope(
        QByteArrayView("MySyncPassphrase10"), envPw, accountId, 1, ashdesk::kSecEnvelopeSlotPassphrase);
    const auto decRc = ashdesk::openSecretsEnvelope(
        *messyEntropy, envRc, accountId, 1, ashdesk::kSecEnvelopeSlotRecovery);
    ASSERT_TRUE(decPw.has_value());
    ASSERT_TRUE(decRc.has_value());
    EXPECT_EQ(*decPw, kSec);
    EXPECT_EQ(*decRc, kSec);

    // Swapping slotType in AAD fails closed
    EXPECT_FALSE(
        ashdesk::openSecretsEnvelope(QByteArrayView("MySyncPassphrase10"), envPw, accountId, 1,
                                     ashdesk::kSecEnvelopeSlotRecovery)
            .has_value());

    // Sec proof verifier & HMAC
    const QByteArray proofKey = ashdesk::deriveSecProofKey(kSec);
    const QByteArray proofVerifier = ashdesk::computeSecProofVerifier(kSec);
    EXPECT_EQ(proofKey.size(), 32);
    EXPECT_EQ(QCryptographicHash::hash(proofKey, QCryptographicHash::Sha256), proofVerifier);
    EXPECT_EQ(ashdesk::computeSecProofHmac(kSec, 2).size(), 32);
}

TEST(DesktopSecretsCrypto, RejectsSyncPassphraseMatchingAccountPasswordViaRestoredEnvelope) {
    const QString accountId = QStringLiteral("22223333-4444-5555-6666-777788889999");
    ashdesk::PreloginKdfParams acctKdf;
    acctKdf.alg = ashdesk::KdfAlgorithm::Argon2id;
    acctKdf.salt = ashdesk::randomBytes(16);
    acctKdf.memoryKib = 16384;
    acctKdf.iterations = 2;
    acctKdf.parallelism = 1;

    const ashdesk::DerivedAccountKeys acctKeys = ashdesk::deriveAccountKeys("AccountSecret99!", acctKdf);
    ASSERT_TRUE(acctKeys.valid);
    const QByteArray wrapKey(reinterpret_cast<const char *>(acctKeys.cfgWrapKey.data()),
                             static_cast<qsizetype>(acctKeys.cfgWrapKey.size()));
    const QByteArray kCfg = ashdesk::randomBytes(32);
    const QByteArray cfgEnv = ashdesk::aeadSeal(wrapKey, kCfg, ashdesk::buildCfgKeyAad(accountId, 1), acctKdf);

    // Simulate keeping signed in where plaintext account password is NOT in memory; only cfgKeyEnvelope is restored
    auto backing = std::make_shared<SharedMemoryKeystore::Backing>();
    QTemporaryDir dir;
    {
        ashdesk::AccountSessionStore store(dir.path(), std::make_unique<SharedMemoryKeystore>(backing));
        ashdesk::AccountSessionData s;
        s.accountId = accountId;
        s.email = QStringLiteral("alex@example.com");
        s.refreshToken = QStringLiteral("ref_tok");
        s.cachedCfgKey = kCfg;
        s.cfgWrapKey = wrapKey;
        s.cfgKeyEnvelope = cfgEnv;
        s.cfgKeyEpoch = 1;
        ASSERT_TRUE(store.saveSession(s, true));
    }

    ashdesk::AccountSessionStore restoredStore(dir.path(), std::make_unique<SharedMemoryKeystore>(backing));
    const auto restored = restoredStore.loadSession();
    ASSERT_TRUE(restored.has_value());
    EXPECT_TRUE(ashdesk::decryptCfgEnvelopeWithPassword(
                    QByteArrayView("AccountSecret99!"), restored->cfgKeyEnvelope, restored->accountId,
                    restored->cfgKeyEpoch, restored->email)
                    .has_value());
    EXPECT_FALSE(ashdesk::decryptCfgEnvelopeWithPassword(
                     QByteArrayView("DistinctSyncPass99!"), restored->cfgKeyEnvelope, restored->accountId,
                     restored->cfgKeyEpoch, restored->email)
                     .has_value());
}

TEST(DesktopCredentialVault, EnforcesNoDiskFallbackWithoutKeystoreAndReconnectsOnceOnError30) {
    const FakeCores cores;
    const QString ini = cores.directory.filePath("desktop.ini");
    const QString dataPath = cores.directory.filePath("data");

    // 1. Unavailable vault keystore (Linux simulation): no .enc written and Remember checkbox disabled
    auto backing = std::make_shared<SharedMemoryVaultKeystore::Backing>();
    backing->available = false;
    const ScopedVaultKeystoreFactory vaultGuard(backing);
    {
        QSettings sNoKs(ini, QSettings::IniFormat);
        ashdesk::MainWindow wNoKs(sNoKs, cores.directory.path(), dataPath);
        wNoKs.show();
        control<QLineEdit>(wNoKs, "address")->setText(QStringLiteral("123 456 789"));
        control<QPushButton>(wNoKs, "connect")->click();
        auto *pwdSheet = control<QWidget>(wNoKs, "passwordDialog");
        ASSERT_TRUE(waitUntil([&] { return !pwdSheet->isHidden(); }));
        control<QLineEdit>(wNoKs, "passwordEdit")->setText(QStringLiteral("SavedFixed1!"));
        EXPECT_FALSE(control<QCheckBox>(wNoKs, "rememberPassword")->isEnabled());
        EXPECT_FALSE(QFileInfo::exists(QDir(dataPath).filePath(QStringLiteral("credentials.enc"))));
        control<QPushButton>(wNoKs, "cancelPassword")->click();
        wNoKs.close();
    }

    // 2. Available vault keystore + remember fixed password + auto-reconnect on error=30 + halt on error=20
    backing->available = true;
    cores.write("password.txt", "SavedFixed1!");
    QSettings s(ini, QSettings::IniFormat);
    ashdesk::MainWindow window(s, cores.directory.path(), dataPath);
    window.show();

    auto &book = ashdesk::MainWindowTestAccess::deviceBook(window);
    book.upsertManual(QStringLiteral("123456789"), 44100, QStringLiteral("OfficeBox"), {});

    control<QLineEdit>(window, "address")->setText(QStringLiteral("123 456 789"));
    control<QPushButton>(window, "connect")->click();
    auto *pwdSheet = control<QWidget>(window, "passwordDialog");
    ASSERT_TRUE(waitUntil([&] { return !pwdSheet->isHidden(); }));

    // 6-digit temporary numeric password disables Remember checkbox
    auto *pwdEdit = control<QLineEdit>(window, "passwordEdit");
    auto *remCheck = control<QCheckBox>(window, "rememberPassword");
    pwdEdit->setText(QStringLiteral("123456"));
    EXPECT_FALSE(remCheck->isEnabled());

    // Valid fixed password enables Remember checkbox; check & connect
    pwdEdit->setText(QStringLiteral("SavedFixed1!"));
    EXPECT_TRUE(remCheck->isEnabled());
    remCheck->setChecked(true);
    control<QPushButton>(window, "submitPassword")->click();

    auto *client = control<ashdesk::CoreProcess>(window, "clientCore");
    ASSERT_TRUE(waitUntil([&] {
        return client->ready() && ashdesk::MainWindowTestAccess::credentialVault(window)->hasFixedPassword(
                                     QStringLiteral("123456789"));
    }));
    // Stop active stream session cleanly
    control<QPushButton>(window, "cancelConnect")->click();
    if (client->busy()) {
        client->stop();
        ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));
    }

    // Reconnect: error=30 automatically feeds saved password once with --password - without popping passwordDialog
    const qsizetype connBefore = cores.connections().size();
    control<QLineEdit>(window, "address")->setText(QStringLiteral("123 456 789"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] {
        return client->ready() && cores.connections().size() >= connBefore + 2 && pwdSheet->isHidden() &&
               cores.typed().contains(QStringLiteral("SavedFixed1!"));
    }));
    EXPECT_TRUE(cores.typed().contains(QStringLiteral("SavedFixed1!")));

    client->stop();
    ASSERT_TRUE(waitUntil([&] { return !client->busy(); }));

    // Remote changed fixed password -> error=20 stops after 1 auto-try and pops passwordDialog with rejection note
    cores.write("password.txt", "RotatedPass9!");
    control<QLineEdit>(window, "address")->setText(QStringLiteral("123 456 789"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return !pwdSheet->isHidden(); }));
    EXPECT_EQ(control<QLabel>(window, "passwordReasonText")->text(), QStringLiteral("保存的固定密码已不对，请重新输入"));
    control<QPushButton>(window, "cancelPassword")->click();

    // Remote disabled fixed password (error=32 KindOff) -> stops after 1 auto-try with rejection note
    cores.write("wrong.txt", "@ui error=32 text=password\\skind\\soff\n");
    control<QLineEdit>(window, "address")->setText(QStringLiteral("123 456 789"));
    control<QPushButton>(window, "connect")->click();
    ASSERT_TRUE(waitUntil([&] { return !pwdSheet->isHidden(); }));
    EXPECT_EQ(control<QLabel>(window, "passwordReasonText")->text(), QStringLiteral("保存的固定密码已不对，请重新输入"));
    control<QPushButton>(window, "cancelPassword")->click();
    cores.remove("wrong.txt");

    // Device menu "清除已保存的密码" removes entry from vault
    control<QPushButton>(window, "nav1")->click();
    QTest::qWait(20);
    auto *moreBtn = window.findChild<QPushButton *>();
    for (QPushButton *btn : window.findChildren<QPushButton *>()) {
        if (btn->property("role").toString() == QLatin1String("rowMore")) {
            moreBtn = btn;
            break;
        }
    }
    ASSERT_NE(moreBtn, nullptr);
    moreBtn->click();
    auto *clearBtn = control<QPushButton>(window, "rowMenuClearSavedPasswordBtn");
    clearBtn->click();
    EXPECT_FALSE(ashdesk::MainWindowTestAccess::credentialVault(window)->hasFixedPassword(QStringLiteral("123456789")));

    // Verify ADCV / ADSK serialization roundtrip, purgeCloudSyncedEntries(), and UnavailableVaultKeystore behavior
    {
        auto *vault = ashdesk::MainWindowTestAccess::credentialVault(window);
        vault->setFixedPassword(QStringLiteral("555666777"), QByteArrayLiteral("LocalKeep!"), false);
        vault->setFixedPassword(QStringLiteral("888999000"), QByteArrayLiteral("CloudSecret!"), true);
        EXPECT_TRUE(vault->saveCachedSecKey(QStringLiteral("acct-rt"), 2, QByteArray(32, '\x42')));
        EXPECT_TRUE(vault->save());

        ashdesk::CredentialVault reloaded(dataPath, std::make_unique<SharedMemoryVaultKeystore>(backing));
        ASSERT_TRUE(reloaded.load());
        EXPECT_EQ(reloaded.fixedPassword(QStringLiteral("555666777")), QByteArrayLiteral("LocalKeep!"));
        EXPECT_EQ(reloaded.fixedPassword(QStringLiteral("888999000")), QByteArrayLiteral("CloudSecret!"));
        const auto loadedKey = reloaded.loadCachedSecKey(QStringLiteral("acct-rt"));
        ASSERT_TRUE(loadedKey.has_value());
        EXPECT_EQ(loadedKey->secKeyEpoch, 2U);
        EXPECT_EQ(loadedKey->kSec, QByteArray(32, '\x42'));

        reloaded.purgeCloudSyncedEntries();
        EXPECT_EQ(reloaded.fixedPassword(QStringLiteral("555666777")), QByteArrayLiteral("LocalKeep!"));
        EXPECT_FALSE(reloaded.hasFixedPassword(QStringLiteral("888999000")));

        reloaded.clearCachedSecKey();
        EXPECT_FALSE(reloaded.loadCachedSecKey(QStringLiteral("acct-rt")).has_value());

        auto unavailKs = std::make_shared<SharedMemoryVaultKeystore::Backing>();
        unavailKs->available = false;
        ashdesk::CredentialVault memOnly(dataPath, std::make_unique<SharedMemoryVaultKeystore>(unavailKs));
        EXPECT_FALSE(memOnly.isPersistentAvailable());
        EXPECT_FALSE(memOnly.saveCachedSecKey(QStringLiteral("acct-rt"), 1, QByteArray(32, '\x11')));
        EXPECT_TRUE(unavailKs->secKeyBlob.isEmpty());
    }
    window.close();
}

struct MockSecretsSyncServer {
    struct StoredSecretSlot {
        QByteArray secretIdRaw;
        QString secretIdHex;
        uint32_t keyEpoch = 1;
        uint64_t version = 1;
        uint64_t syncSeq = 1;
        bool deleted = false;
        qint64 updatedAtMs = 0;
        QString updatedByDevice;
        QByteArray ciphertext;
    };

    QTcpServer server;
    QString accountId = QStringLiteral("11111111-2222-3333-4444-555555555555");
    QString email = QStringLiteral("sec@example.com");
    bool envelopeConfigured = false;
    bool forceNextSetupEpochMismatch = false;
    bool rejectClearPassword = false;
    bool lastPutHadExpectedEpoch = false;
    uint32_t lastPutExpectedEpoch = 0;
    uint32_t lastPutNewEpoch = 0;
    bool lastPutHadOldProofKeys = false;
    uint32_t secKeyEpoch = 0;
    QJsonObject kdfObj;
    QByteArray passphraseEnvelope;
    QByteArray recoveryEnvelope;
    QByteArray secProofVerifier;
    QByteArray lastOldSecProofKey;
    QByteArray lastSecProofHmac;
    QByteArray lastNewSecProofVerifier;
    QJsonArray lastRotatedItems;
    QByteArray accountAuthSalt = QByteArray(16, '\x55');
    QByteArray expectedAccountAuthVerifier;
    uint64_t serverSeq = 0;
    QList<StoredSecretSlot> items;
    QSet<QString> conflictOnPutHexes;
    QHash<QString, uint64_t> lastPutBaseVersions;
    QHash<QString, QStringList> putMutationIdsByHex;
    QString transientFailOnceHex;

    MockSecretsSyncServer() {
        EXPECT_TRUE(server.listen(QHostAddress::LocalHost, 0));
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            while (QTcpSocket *sock = server.nextPendingConnection()) {
                auto buf = std::make_shared<QByteArray>();
                QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, sock, buf] {
                    buf->append(sock->readAll());
                    const qsizetype hdrEnd = buf->indexOf("\r\n\r\n");
                    if (hdrEnd < 0) return;
                    const QByteArray hdr = buf->left(hdrEnd);
                    qsizetype contentLen = 0;
                    for (const QByteArray &line : hdr.split('\n')) {
                        if (line.toLower().startsWith("content-length:")) {
                            contentLen = line.mid(15).trimmed().toInt();
                        }
                    }
                    if (buf->size() < hdrEnd + 4 + contentLen) return;
                    const QList<QByteArray> parts = hdr.split('\n').first().trimmed().split(' ');
                    const QByteArray method = parts.value(0);
                    const QByteArray fullPath = parts.value(1);
                    const QByteArray bodyBytes = buf->mid(hdrEnd + 4, contentLen);
                    const QJsonObject reqObj = QJsonDocument::fromJson(bodyBytes).object();

                    int code = 200;
                    QByteArray json;
                    if (method == "POST" && fullPath == "/api/v1/account/prelogin") {
                        QJsonObject resp;
                        resp.insert("kdf_alg", "argon2id");
                        resp.insert("kdf_salt", QString::fromLatin1(accountAuthSalt.toBase64()));
                        resp.insert("m", 65536);
                        resp.insert("t", 3);
                        resp.insert("p", 1);
                        json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                    } else if (method == "POST" && fullPath == "/api/v1/account/token/refresh") {
                        json = R"({"access_token":"acc_sec_tok","refresh_token":"ref_sec_tok"})";
                    } else if (method == "GET" && fullPath == "/api/v1/account/devices") {
                        json = R"({"devices":[]})";
                    } else if (method == "GET" && fullPath == "/api/v1/sync/secrets/envelope") {
                        if (!envelopeConfigured) {
                            code = 404;
                            QJsonObject err{{"error", "not_configured"}, {"configured", false}};
                            if (secKeyEpoch > 0) {
                                err.insert("current_sec_key_epoch", static_cast<qint64>(secKeyEpoch));
                            }
                            json = QJsonDocument(err).toJson(QJsonDocument::Compact);
                        } else {
                            QJsonObject resp;
                            resp.insert("configured", true);
                            resp.insert("sec_key_epoch", static_cast<qint64>(secKeyEpoch));
                            resp.insert("kdf", kdfObj);
                            resp.insert("passphrase_envelope", QString::fromLatin1(passphraseEnvelope.toBase64()));
                            resp.insert("recovery_envelope", QString::fromLatin1(recoveryEnvelope.toBase64()));
                            json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                        }
                    } else if (method == "PUT" && fullPath == "/api/v1/sync/secrets/envelope") {
                        const uint32_t newEpoch = static_cast<uint32_t>(reqObj.value("sec_key_epoch").toInteger());
                        lastPutNewEpoch = newEpoch;
                        lastPutHadExpectedEpoch = reqObj.contains("expected_epoch");
                        lastPutExpectedEpoch = lastPutHadExpectedEpoch
                            ? static_cast<uint32_t>(reqObj.value("expected_epoch").toInteger())
                            : 0;
                        lastPutHadOldProofKeys =
                            reqObj.contains("old_sec_proof_key") || reqObj.contains("sec_proof_hmac");
                        const QByteArray optOldKey =
                            QByteArray::fromBase64(reqObj.value("old_sec_proof_key").toString().toLatin1());
                        const QByteArray optHmac =
                            QByteArray::fromBase64(reqObj.value("sec_proof_hmac").toString().toLatin1());
                        if (forceNextSetupEpochMismatch) {
                            forceNextSetupEpochMismatch = false;
                            code = 409;
                            QJsonObject err{{"error", "epoch_mismatch"},
                                            {"current_sec_key_epoch", static_cast<qint64>(secKeyEpoch > 0 ? secKeyEpoch : 1)}};
                            json = QJsonDocument(err).toJson(QJsonDocument::Compact);
                        } else if (lastPutHadOldProofKeys && (optOldKey.size() != 32 || optHmac.size() != 32)) {
                            code = 401;
                            json = R"({"error":"proof_invalid"})";
                        } else if (secKeyEpoch > 0 &&
                                   (!lastPutHadExpectedEpoch || lastPutExpectedEpoch != secKeyEpoch ||
                                    newEpoch != secKeyEpoch + 1)) {
                            code = 409;
                            QJsonObject err{{"error", "epoch_mismatch"},
                                            {"current_sec_key_epoch", static_cast<qint64>(secKeyEpoch)}};
                            json = QJsonDocument(err).toJson(QJsonDocument::Compact);
                        } else {
                            if (lastPutHadExpectedEpoch) {
                                lastOldSecProofKey = optOldKey;
                                lastSecProofHmac = optHmac;
                                lastRotatedItems = reqObj.value("items").toArray();
                            }
                            lastNewSecProofVerifier =
                                QByteArray::fromBase64(reqObj.value("new_sec_proof_verifier").toString().toLatin1());
                            envelopeConfigured = true;
                            secKeyEpoch = newEpoch;
                            kdfObj = reqObj.value("kdf").toObject();
                            passphraseEnvelope =
                                QByteArray::fromBase64(reqObj.value("passphrase_envelope").toString().toLatin1());
                            recoveryEnvelope =
                                QByteArray::fromBase64(reqObj.value("recovery_envelope").toString().toLatin1());
                            secProofVerifier = lastNewSecProofVerifier;
                            QJsonObject resp{{"sec_key_epoch", static_cast<qint64>(secKeyEpoch)}};
                            json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                        }
                    } else if (method == "GET" && fullPath.startsWith("/api/v1/sync/secrets")) {
                        const QUrl u(QString::fromUtf8(fullPath));
                        const QUrlQuery q(u);
                        const uint64_t sinceSeq = q.queryItemValue(QStringLiteral("since_seq")).toULongLong();
                        QJsonArray arr;
                        for (const StoredSecretSlot &s : std::as_const(items)) {
                            if (s.syncSeq > sinceSeq) {
                                QJsonObject it;
                                it.insert("secret_id", s.secretIdHex);
                                it.insert("key_epoch", static_cast<qint64>(s.keyEpoch));
                                it.insert("version", static_cast<qint64>(s.version));
                                it.insert("sync_seq", static_cast<qint64>(s.syncSeq));
                                it.insert("deleted", s.deleted);
                                it.insert("updated_at_ms", s.updatedAtMs);
                                it.insert("updated_by_device", s.updatedByDevice);
                                it.insert("ciphertext_b64", QString::fromLatin1(s.ciphertext.toBase64()));
                                arr.append(it);
                            }
                        }
                        QJsonObject resp;
                        resp.insert("sec_key_epoch", static_cast<qint64>(secKeyEpoch));
                        resp.insert("server_seq", static_cast<qint64>(serverSeq));
                        resp.insert("min_retained_seq", 0);
                        resp.insert("has_more", false);
                        resp.insert("items", arr);
                        json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                    } else if (method == "PUT" && fullPath.startsWith("/api/v1/sync/secrets/")) {
                        const QString hex = QString::fromUtf8(fullPath.mid(21));
                        const uint64_t baseVer = static_cast<uint64_t>(reqObj.value("base_version").toInteger());
                        const QString mutId = reqObj.value("client_mutation_id").toString();
                        lastPutBaseVersions.insert(hex, baseVer);
                        putMutationIdsByHex[hex].append(mutId);
                        if (!transientFailOnceHex.isEmpty() && transientFailOnceHex == hex) {
                            transientFailOnceHex.clear();
                            code = 503;
                            json = R"({"error":"server_unavailable"})";
                        } else if (conflictOnPutHexes.contains(hex)) {
                            code = 409;
                            json = R"({"error":"version_conflict"})";
                        } else {
                            StoredSecretSlot slot;
                            slot.secretIdHex = hex;
                            slot.secretIdRaw = QByteArray::fromHex(hex.toLatin1());
                            slot.keyEpoch = static_cast<uint32_t>(reqObj.value("key_epoch").toInteger());
                            slot.version = baseVer + 1;
                            slot.syncSeq = ++serverSeq;
                            slot.deleted = reqObj.value("deleted").toBool();
                            slot.ciphertext = QByteArray::fromBase64(reqObj.value("ciphertext_b64").toString().toLatin1());
                            bool replaced = false;
                            for (StoredSecretSlot &existing : items) {
                                if (existing.secretIdHex == hex) {
                                    existing = slot;
                                    replaced = true;
                                    break;
                                }
                            }
                            if (!replaced) items.append(slot);
                            QJsonObject resp{{"version", static_cast<qint64>(slot.version)},
                                             {"sync_seq", static_cast<qint64>(slot.syncSeq)}};
                            json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                        }
                    } else if (method == "DELETE" && fullPath == "/api/v1/sync/secrets") {
                        const QByteArray gotVer =
                            QByteArray::fromBase64(reqObj.value("auth_verifier").toString().toLatin1());
                        if (rejectClearPassword ||
                            (!expectedAccountAuthVerifier.isEmpty() && gotVer != expectedAccountAuthVerifier)) {
                            code = 401;
                            json = R"({"error":"wrong_password"})";
                        } else {
                            envelopeConfigured = false;
                            passphraseEnvelope.clear();
                            recoveryEnvelope.clear();
                            items.clear();
                            json = R"({"ok":true})";
                        }
                    } else {
                        json = R"({"ok":true})";
                    }

                    QByteArray reply;
                    reply.append("HTTP/1.1 ").append(QByteArray::number(code)).append(" OK\r\n");
                    reply.append("Content-Type: application/json\r\n");
                    reply.append("Content-Length: ").append(QByteArray::number(json.size())).append("\r\n");
                    reply.append("Connection: close\r\n\r\n");
                    reply.append(json);
                    sock->write(reply);
                    sock->disconnectFromHost();
                    buf->clear();
                });
                QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });
    }

    QString baseUrl() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()); }
};

TEST(DesktopSecretsUi, SetupWizardHandlesConcurrentRaceRecoveryProofAndAuthenticatedClear) {
    FakeCores cores;
    QTemporaryDir home;
    QSettings settings(home.filePath(QStringLiteral("ui.ini")), QSettings::IniFormat);
    const ScopedKeystoreFactory memKs(std::make_shared<SharedMemoryKeystore::Backing>());
    const ScopedVaultKeystoreFactory vaultKs(std::make_shared<SharedMemoryVaultKeystore::Backing>());

    MockSecretsSyncServer srv;
    ashdesk::PreloginKdfParams acctKdf;
    acctKdf.alg = ashdesk::KdfAlgorithm::Argon2id;
    acctKdf.salt = srv.accountAuthSalt;
    acctKdf.memoryKib = 65536;
    acctKdf.iterations = 3;
    acctKdf.parallelism = 1;
    const ashdesk::DerivedAccountKeys acctKeys =
        ashdesk::deriveAccountKeys(QByteArrayLiteral("AccountPass123!"), acctKdf);
    const QByteArray wrapKey(reinterpret_cast<const char *>(acctKeys.cfgWrapKey.data()),
                             static_cast<qsizetype>(acctKeys.cfgWrapKey.size()));
    srv.expectedAccountAuthVerifier = QByteArray(reinterpret_cast<const char *>(acctKeys.authVerifier.data()),
                                                 static_cast<qsizetype>(acctKeys.authVerifier.size()));

    const QByteArray kCfg(32, '\x44');
    const QByteArray cfgEnv = ashdesk::aeadSeal(wrapKey, kCfg,
                                                ashdesk::buildCfgKeyAad(srv.accountId, 1), acctKdf);

    ashdesk::DesktopOptions opts;
    opts.accountServer = srv.baseUrl();
    opts.save(settings);

    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath(QStringLiteral("data")));
    window.show();
    auto *ap = ashdesk::MainWindowTestAccess::accountPage(window);
    ASSERT_NE(ap, nullptr);
    ashdesk::MainWindowTestAccess::accountClient(window).setTokens(QStringLiteral("acc"), QStringLiteral("ref"));

    ashdesk::AccountSessionData sess;
    sess.accountId = srv.accountId;
    sess.email = srv.email;
    sess.cfgKeyEpoch = 1;
    sess.cfgKeyEnvelope = cfgEnv;
    sess.cfgWrapKey = wrapKey;
    sess.refreshToken = QStringLiteral("ref");
    ap->setSignedInSession(sess, false);
    ashdesk::MainWindowTestAccess::secretsSync(window).setSessionContext(&sess, false, true);

    // 1. Concurrent setup race (409 epoch_mismatch): simulate another device already configuring epoch 1
    srv.forceNextSetupEpochMismatch = true;
    const QByteArray otherSecKey(32, '\x77');
    ashdesk::PreloginKdfParams otherKdf = acctKdf;
    otherKdf.salt = QByteArray(16, '\x66');
    const QByteArray otherPassEnv = ashdesk::sealSecretsEnvelope(
        QByteArrayLiteral("SyncPassAlpha9!"), otherKdf, otherSecKey, srv.accountId, 1, ashdesk::kSecEnvelopeSlotPassphrase);
    const QString otherRecCode = ashdesk::generateRecoveryCode();
    const auto otherRecEntropy = ashdesk::normalizeRecoveryCode(otherRecCode);
    ASSERT_TRUE(otherRecEntropy.has_value());
    const QByteArray otherRecEnv = ashdesk::sealSecretsEnvelope(
        *otherRecEntropy, otherKdf, otherSecKey, srv.accountId, 1, ashdesk::kSecEnvelopeSlotRecovery);

    auto *secToggle = control<ashdesk::ToggleSwitch>(window, "accountSyncSecrets");
    secToggle->setChecked(true);

    auto *setupDlg = ashdesk::MainWindowTestAccess::secretsSetupDialog(window);
    ASSERT_NE(setupDlg, nullptr);
    ASSERT_TRUE(waitUntil([&] { return setupDlg->isVisible(); }));
    setupDlg->setClipboardClearDelayMs(150);

    // Verify promise bar + account-password match rejection + short passphrase rejection
    control<QLineEdit>(window, "secSetupPass")->setText(QStringLiteral("short"));
    control<QLineEdit>(window, "secSetupConfirm")->setText(QStringLiteral("short"));
    control<QPushButton>(window, "secSetupNext")->click();
    EXPECT_TRUE(control<QLabel>(window, "secSetupError")->text().contains(QStringLiteral("至少需要 10 位")));

    control<QLineEdit>(window, "secSetupPass")->setText(QStringLiteral("AccountPass123!"));
    control<QLineEdit>(window, "secSetupConfirm")->setText(QStringLiteral("AccountPass123!"));
    control<QPushButton>(window, "secSetupNext")->click();
    ASSERT_TRUE(waitUntil([&] {
        return control<QLabel>(window, "secSetupError")->text().contains(QStringLiteral("不能和账号密码相同"));
    }));

    control<QLineEdit>(window, "secSetupPass")->setText(QStringLiteral("MyVaultSync99!"));
    control<QLineEdit>(window, "secSetupConfirm")->setText(QStringLiteral("MyVaultSync99!"));
    control<QPushButton>(window, "secSetupNext")->click();
    ASSERT_TRUE(waitUntil([&] { return !control<QLabel>(window, "secSetupRecoveryCode")->text().isEmpty(); }));

    // Save file warning & copy clipboard auto-clear
    const QString savedTxt = home.filePath(QStringLiteral("rec.txt"));
    setupDlg->setSaveFilePicker([savedTxt](const QString &) { return savedTxt; });
    control<QPushButton>(window, "secSetupSaveFile")->click();
    EXPECT_TRUE(QFileInfo::exists(savedTxt));
    control<QPushButton>(window, "secSetupCopyCode")->click();
    EXPECT_FALSE(QGuiApplication::clipboard()->text().isEmpty());
    ASSERT_TRUE(waitUntil([&] { return QGuiApplication::clipboard()->text().isEmpty(); }));

    // Before clicking finish, mock server flips envelopeConfigured=true for concurrent race
    srv.envelopeConfigured = true;
    srv.secKeyEpoch = 1;
    srv.kdfObj = QJsonObject{{"alg", "argon2id"},
                             {"salt", QString::fromLatin1(otherKdf.salt.toBase64())},
                             {"m", 65536},
                             {"t", 3},
                             {"p", 1}};
    srv.passphraseEnvelope = otherPassEnv;
    srv.recoveryEnvelope = otherRecEnv;

    EXPECT_FALSE(control<QPushButton>(window, "secSetupFinish")->isEnabled());
    control<QCheckBox>(window, "secSetupSavedCheck")->setChecked(true);
    EXPECT_TRUE(control<QPushButton>(window, "secSetupFinish")->isEnabled());
    control<QPushButton>(window, "secSetupFinish")->click();

    // Concurrent race falls back directly to SecretsUnlockDialog!
    auto *unlockDlg = ashdesk::MainWindowTestAccess::secretsUnlockDialog(window);
    ASSERT_TRUE(waitUntil([&] { return unlockDlg->isVisible(); }));

    // 2. Test 5-attempt cooldown on UnlockDialog
    for (int i = 0; i < 5; ++i) {
        control<QLineEdit>(window, "secUnlockPass")->setText(QStringLiteral("WrongPassphrase1!"));
        control<QPushButton>(window, "secUnlockSubmit")->click();
        if (i < 4) {
            ASSERT_TRUE(waitUntil([&] { return control<QPushButton>(window, "secUnlockSubmit")->isEnabled(); }));
            EXPECT_EQ(control<QLabel>(window, "secUnlockError")->text(), QStringLiteral("同步口令不对"));
        }
    }
    ASSERT_TRUE(waitUntil([&] {
        return control<QLabel>(window, "secUnlockError")->text().contains(QStringLiteral("秒后再试"));
    }));
    EXPECT_FALSE(control<QPushButton>(window, "secUnlockSubmit")->isEnabled());

    // 3. Recovery Reset wizard (normalized recovery code with lowercase/spaces -> epoch 2 proof HMAC + rotated items)
    auto *vault = ashdesk::MainWindowTestAccess::credentialVault(window);
    {
        ashdesk::SecretEntry rotateEntry;
        rotateEntry.itemKey = ashdesk::CredentialVault::itemKeyForFixedPassword(QStringLiteral("111222333"));
        rotateEntry.secretValue = QByteArrayLiteral("SecretToRotate");
        rotateEntry.fromCloudSync = false;
        rotateEntry.dirty = true;
        vault->upsertEntry(rotateEntry, false);
    }

    control<QPushButton>(window, "secUnlockUseRecovery")->click();
    auto *recDlg = ashdesk::MainWindowTestAccess::secretsRecoveryDialog(window);
    ASSERT_TRUE(waitUntil([&] { return recDlg->isVisible(); }));
    QString noisyRecCode = otherRecCode.toLower();
    noisyRecCode.remove('-');
    noisyRecCode.insert(4, ' ');
    control<QLineEdit>(window, "secRecoveryInput")->setText(noisyRecCode);
    control<QPushButton>(window, "secRecoveryVerify")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLineEdit>(window, "secRecoveryNewPass")->isVisible(); }));

    control<QLineEdit>(window, "secRecoveryNewPass")->setText(QStringLiteral("ResetSyncPass88!"));
    control<QLineEdit>(window, "secRecoveryConfirmPass")->setText(QStringLiteral("ResetSyncPass88!"));
    control<QPushButton>(window, "secRecoveryStep2Next")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QCheckBox>(window, "secRecoverySavedCheck")->isVisible(); }));

    control<QCheckBox>(window, "secRecoverySavedCheck")->setChecked(true);
    control<QPushButton>(window, "secRecoveryFinish")->click();
    ASSERT_TRUE(waitUntil([&] { return srv.secKeyEpoch == 2 && ashdesk::MainWindowTestAccess::secretsSync(window).isUnlocked(); }));

    EXPECT_EQ(srv.lastOldSecProofKey, ashdesk::deriveSecProofKey(otherSecKey));
    EXPECT_EQ(srv.lastSecProofHmac, ashdesk::computeSecProofHmac(otherSecKey, 2));
    EXPECT_FALSE(srv.lastNewSecProofVerifier.isEmpty());
    ASSERT_EQ(srv.lastRotatedItems.size(), 1);
    EXPECT_EQ(srv.lastRotatedItems[0].toObject().value("key_epoch").toInt(), 2);

    // 4. Authenticated cloud clear: 401 wrong password rejected, then 200 clears cloud & turns off syncSecrets
    ashdesk::MainWindowTestAccess::secretsSync(window).clearRuntimeKey();
    secToggle->setChecked(true);
    ASSERT_TRUE(waitUntil([&] { return unlockDlg->isVisible(); }));
    control<QPushButton>(window, "secUnlockClearCloud")->click();
    auto *clearDlg = ashdesk::MainWindowTestAccess::secretsClearDialog(window);
    ASSERT_TRUE(waitUntil([&] { return clearDlg->isVisible(); }));

    control<QLineEdit>(window, "secClearAccountPass")->setText(QStringLiteral("WrongAccountPass"));
    control<QPushButton>(window, "secClearConfirm")->click();
    ASSERT_TRUE(waitUntil([&] { return control<QLabel>(window, "secClearError")->text() == QStringLiteral("账号密码不对"); }));
    EXPECT_TRUE(srv.envelopeConfigured);

    control<QLineEdit>(window, "secClearAccountPass")->setText(QStringLiteral("AccountPass123!"));
    control<QPushButton>(window, "secClearConfirm")->click();
    ASSERT_TRUE(waitUntil([&] { return !srv.envelopeConfigured && !clearDlg->isVisible(); }));
    EXPECT_FALSE(secToggle->isChecked());
    window.close();
}

TEST(DesktopSecretsUi, RejectsSwappedTargetKeyPreservesLocalEntryAndHonorsLogoutPurge) {
    FakeCores cores;
    cores.storeKey();
    QTemporaryDir home;
    QSettings settings(home.filePath(QStringLiteral("ui.ini")), QSettings::IniFormat);
    const ScopedKeystoreFactory memKs(std::make_shared<SharedMemoryKeystore::Backing>());
    const ScopedVaultKeystoreFactory vaultKs(std::make_shared<SharedMemoryVaultKeystore::Backing>());

    MockSecretsSyncServer srv;
    srv.envelopeConfigured = true;
    srv.secKeyEpoch = 1;
    const QByteArray kSec(32, '\x91');
    ashdesk::PreloginKdfParams kdf;
    kdf.alg = ashdesk::KdfAlgorithm::Argon2id;
    kdf.salt = QByteArray(16, '\x12');
    kdf.memoryKib = 65536;
    kdf.iterations = 3;
    kdf.parallelism = 1;
    srv.kdfObj = QJsonObject{{"alg", "argon2id"},
                             {"salt", QString::fromLatin1(kdf.salt.toBase64())},
                             {"m", 65536},
                             {"t", 3},
                             {"p", 1}};
    srv.passphraseEnvelope = ashdesk::sealSecretsEnvelope(
        QByteArrayLiteral("SyncPass999!"), kdf, kSec, srv.accountId, 1, ashdesk::kSecEnvelopeSlotPassphrase);
    srv.recoveryEnvelope = ashdesk::sealSecretsEnvelope(
        QByteArray(10, '\x5a'), kdf, kSec, srv.accountId, 1, ashdesk::kSecEnvelopeSlotRecovery);

    // Prepare padded normal item ("fpw:222333444") + proxy item + psk item + swapped-target honeypot item!
    ashdesk::SecretEntry cloudFpw;
    cloudFpw.itemKey = ashdesk::CredentialVault::itemKeyForFixedPassword(QStringLiteral("222333444"));
    cloudFpw.secretValue = QByteArrayLiteral("CloudPass222");
    const QByteArray cloudFpwCt =
        ashdesk::SecretsSyncEngine::sealSecretEntryCiphertext(cloudFpw, false, srv.accountId, kSec, 1, 1);
    EXPECT_EQ((cloudFpwCt.size() - (6 + ashdesk::kAeadNonceBytes + ashdesk::kAeadTagBytes)) % 256, 0);

    ashdesk::SecretEntry cloudProxy;
    cloudProxy.itemKey = ashdesk::CredentialVault::itemKeyForProxy();
    cloudProxy.secretValue = QByteArrayLiteral("ProxyCloudPass");
    const QByteArray cloudProxyCt =
        ashdesk::SecretsSyncEngine::sealSecretEntryCiphertext(cloudProxy, false, srv.accountId, kSec, 1, 1);

    ashdesk::SecretEntry cloudPsk;
    cloudPsk.itemKey = ashdesk::CredentialVault::itemKeyForPsk();
    cloudPsk.secretValue = QByteArray(32, '\x2b');
    const QByteArray cloudPskCt =
        ashdesk::SecretsSyncEngine::sealSecretEntryCiphertext(cloudPsk, false, srv.accountId, kSec, 1, 1);

    // Swapped target_key honeypot: slot id = HMAC("fpw:999888777") with matching AAD, but JSON item_key = "fpw:111222333"!
    const QByteArray spoofSlotId =
        ashdesk::SecretsSyncEngine::computeSecretIdRaw(kSec, QStringLiteral("fpw:999888777"));
    const QByteArray spoofAad =
        ashdesk::SecretsSyncEngine::buildSecretItemAad(srv.accountId, spoofSlotId, 1, 1, false);
    const QByteArray spoofJson = R"({"item_key":"fpw:111222333","kind":"fixed_password","target_key":"111222333","secret_b64":"SG9uZXlwb3Qh"})";
    const QByteArray spoofCt =
        ashdesk::aeadSeal(kSec, ashdesk::SecretsSyncEngine::padSecretPlaintext256(spoofJson), spoofAad);

    // Conflicting cloud entry against local non-cloud "fpw:333444555"
    ashdesk::SecretEntry conflictCloudFpw;
    conflictCloudFpw.itemKey = ashdesk::CredentialVault::itemKeyForFixedPassword(QStringLiteral("333444555"));
    conflictCloudFpw.secretValue = QByteArrayLiteral("RemoteShouldNotClobber");
    const QByteArray conflictCt =
        ashdesk::SecretsSyncEngine::sealSecretEntryCiphertext(conflictCloudFpw, false, srv.accountId, kSec, 1, 1);

    srv.serverSeq = 5;
    srv.items = {
        {ashdesk::SecretsSyncEngine::computeSecretIdRaw(kSec, cloudFpw.itemKey),
         ashdesk::SecretsSyncEngine::computeSecretIdHex(kSec, cloudFpw.itemKey), 1, 1, 1, false, 100, QStringLiteral("other"), cloudFpwCt},
        {ashdesk::SecretsSyncEngine::computeSecretIdRaw(kSec, cloudProxy.itemKey),
         ashdesk::SecretsSyncEngine::computeSecretIdHex(kSec, cloudProxy.itemKey), 1, 1, 2, false, 101, QStringLiteral("other"), cloudProxyCt},
        {ashdesk::SecretsSyncEngine::computeSecretIdRaw(kSec, cloudPsk.itemKey),
         ashdesk::SecretsSyncEngine::computeSecretIdHex(kSec, cloudPsk.itemKey), 1, 1, 3, false, 102, QStringLiteral("other"), cloudPskCt},
        {spoofSlotId, QString::fromLatin1(spoofSlotId.toHex()), 1, 1, 4, false, 103, QStringLiteral("evil"), spoofCt},
        {ashdesk::SecretsSyncEngine::computeSecretIdRaw(kSec, conflictCloudFpw.itemKey),
         ashdesk::SecretsSyncEngine::computeSecretIdHex(kSec, conflictCloudFpw.itemKey), 1, 1, 5, false, 104, QStringLiteral("other"), conflictCt},
    };

    ashdesk::DesktopOptions opts;
    opts.accountServer = srv.baseUrl();
    opts.syncSecrets = true;
    opts.save(settings);

    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath(QStringLiteral("data")));
    window.show();
    auto *vault = ashdesk::MainWindowTestAccess::credentialVault(window);
    ASSERT_NE(vault, nullptr);
    {
        ashdesk::SecretEntry localReal;
        localReal.itemKey = ashdesk::CredentialVault::itemKeyForFixedPassword(QStringLiteral("111222333"));
        localReal.secretValue = QByteArrayLiteral("LocalRealPass");
        localReal.fromCloudSync = false;
        vault->upsertEntry(localReal, false);

        ashdesk::SecretEntry localKeep;
        localKeep.itemKey = ashdesk::CredentialVault::itemKeyForFixedPassword(QStringLiteral("333444555"));
        localKeep.secretValue = QByteArrayLiteral("LocalKeepPass");
        localKeep.fromCloudSync = false;
        vault->upsertEntry(localKeep, false);
    }

    auto *ap = ashdesk::MainWindowTestAccess::accountPage(window);
    ashdesk::MainWindowTestAccess::accountClient(window).setTokens(QStringLiteral("acc"), QStringLiteral("ref"));
    ashdesk::AccountSessionData sess;
    sess.accountId = srv.accountId;
    sess.email = srv.email;
    sess.cfgKeyEpoch = 1;
    ap->setSignedInSession(sess, false);

    // Note cores.storeKey() already created psk.dpapi on disk (with non-cloud bytes) BEFORE sync!
    // First test: remove psk.dpapi temporarily to verify fresh import & PSK flag, then restore for R7 test.
    ASSERT_TRUE(QFile::remove(cores.directory.filePath(QStringLiteral("data/psk.dpapi"))));

    auto &secSync = ashdesk::MainWindowTestAccess::secretsSync(window);
    secSync.setSessionContext(&sess, true, false);
    secSync.setUnlockedKey(kSec, 1, true);
    secSync.syncNow();

    ASSERT_TRUE(waitUntil([&] {
        return vault->findEntry(cloudFpw.itemKey) != nullptr && vault->pskImportedFromCloud();
    }));

    // Honeypot swapped target rejected, local 111222333 and 333444555 untouched!
    EXPECT_EQ(vault->fixedPassword(QStringLiteral("111222333")), QByteArrayLiteral("LocalRealPass"));
    EXPECT_EQ(vault->fixedPassword(QStringLiteral("333444555")), QByteArrayLiteral("LocalKeepPass"));
    EXPECT_EQ(vault->fixedPassword(QStringLiteral("222333444")), QByteArrayLiteral("CloudPass222"));
    EXPECT_NE(vault->findEntry(cloudProxy.itemKey), nullptr);
    EXPECT_NE(vault->findEntry(cloudPsk.itemKey), nullptr);

    // Verify tombstone push uses base_version >= 1 (NOT hardcoded 0) and reuses identical client_mutation_id across retry!
    const QString cloudFpwHex = ashdesk::SecretsSyncEngine::computeSecretIdHex(kSec, cloudFpw.itemKey);
    srv.transientFailOnceHex = cloudFpwHex;
    ASSERT_TRUE(vault->removeFixedPassword(QStringLiteral("222333444")));
    secSync.syncNow();
    ASSERT_TRUE(waitUntil([&] { return srv.putMutationIdsByHex.value(cloudFpwHex).size() == 1; }));
    // Retry after transient 503 must reuse the exact same client_mutation_id and send base_version == 1
    secSync.syncNow();
    ASSERT_TRUE(waitUntil([&] { return srv.putMutationIdsByHex.value(cloudFpwHex).size() == 2; }));
    EXPECT_EQ(srv.lastPutBaseVersions.value(cloudFpwHex), 1ULL);
    EXPECT_EQ(srv.putMutationIdsByHex.value(cloudFpwHex).at(0), srv.putMutationIdsByHex.value(cloudFpwHex).at(1));

    // Wait until fake_core --psk-import wrote data/psk.dpapi
    const QString diskPskPath = cores.directory.filePath(QStringLiteral("data/psk.dpapi"));
    ASSERT_TRUE(waitUntil([&] { return QFileInfo::exists(diskPskPath); }));

    // Verify AccountLogoutDialog shows PSK retention notice & R7 logout purge preserves local entries & psk.dpapi
    control<QPushButton>(window, "accountLogoutBtn")->click();
    auto *pskNotice = control<QLabel>(window, "logoutPskRetainedNotice");
    EXPECT_TRUE(pskNotice->isVisible());
    EXPECT_EQ(pskNotice->text(), QStringLiteral("已导入到核心的共享密钥会留在本机"));
    control<QCheckBox>(window, "logoutClearSecrets")->setChecked(true);
    control<QPushButton>(window, "logoutConfirm")->click();

    EXPECT_EQ(vault->findEntry(cloudFpw.itemKey), nullptr);
    EXPECT_EQ(vault->findEntry(cloudProxy.itemKey), nullptr);
    EXPECT_EQ(vault->findEntry(cloudPsk.itemKey), nullptr);
    EXPECT_FALSE(vault->loadCachedSecKey(srv.accountId).has_value());
    EXPECT_EQ(vault->fixedPassword(QStringLiteral("111222333")), QByteArrayLiteral("LocalRealPass"));
    EXPECT_EQ(vault->fixedPassword(QStringLiteral("333444555")), QByteArrayLiteral("LocalKeepPass"));
    EXPECT_TRUE(QFileInfo::exists(diskPskPath));

    // Re-login after R7 logout with surviving different psk.dpapi on disk -> MUST show PSK conflict dialog, NOT overwrite!
    const QByteArray localSurvivorRaw(32, '\x3c');
    {
        QFile f(diskPskPath);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("ADPSK1:" + localSurvivorRaw.toHex());
    }
    ashdesk::MainWindowTestAccess::accountClient(window).setTokens(QStringLiteral("acc"), QStringLiteral("ref"));
    ap->setSignedInSession(sess, false);
    secSync.setSessionContext(&sess, true, false);
    secSync.setUnlockedKey(kSec, 1, true);
    secSync.syncNow();

    auto *pskConflictDlg = ashdesk::MainWindowTestAccess::secretsPskConflictDialog(window);
    ASSERT_NE(pskConflictDlg, nullptr);
    ASSERT_TRUE(waitUntil([&] { return pskConflictDlg->isVisible(); }));
    {
        QFile f(diskPskPath);
        ASSERT_TRUE(f.open(QIODevice::ReadOnly));
        EXPECT_EQ(f.readAll(), QByteArray("ADPSK1:" + localSurvivorRaw.toHex()));
    }
    window.close();
}

TEST(DesktopSecretsUi, ResetupAfterAuthenticatedClearPreservesEpochAndLocalizedErrors) {
    {
        ashdesk::AccountApiStatus proofSt;
        proofSt.errorCode = QStringLiteral("proof_invalid");
        const QString proofMsg = ashdesk::AccountClient::localizedErrorMessage(proofSt);
        EXPECT_FALSE(proofMsg.isEmpty());
        EXPECT_NE(proofMsg, QCoreApplication::translate("ashdesk", "连不上账号服务器，检查网络后再试"));

        ashdesk::AccountApiStatus epochSt;
        epochSt.errorCode = QStringLiteral("epoch_mismatch");
        const QString epochMsg = ashdesk::AccountClient::localizedErrorMessage(epochSt);
        EXPECT_FALSE(epochMsg.isEmpty());
        EXPECT_NE(epochMsg, proofMsg);
        EXPECT_NE(epochMsg, QCoreApplication::translate("ashdesk", "连不上账号服务器，检查网络后再试"));
    }

    FakeCores cores;
    QTemporaryDir home;
    QSettings settings(home.filePath(QStringLiteral("ui.ini")), QSettings::IniFormat);
    const ScopedKeystoreFactory memKs(std::make_shared<SharedMemoryKeystore::Backing>());
    const ScopedVaultKeystoreFactory vaultKs(std::make_shared<SharedMemoryVaultKeystore::Backing>());

    MockSecretsSyncServer srv;
    ashdesk::PreloginKdfParams acctKdf;
    acctKdf.alg = ashdesk::KdfAlgorithm::Argon2id;
    acctKdf.salt = srv.accountAuthSalt;
    acctKdf.memoryKib = 65536;
    acctKdf.iterations = 3;
    acctKdf.parallelism = 1;
    const ashdesk::DerivedAccountKeys acctKeys =
        ashdesk::deriveAccountKeys(QByteArrayLiteral("AccountPass123!"), acctKdf);
    const QByteArray wrapKey(reinterpret_cast<const char *>(acctKeys.cfgWrapKey.data()),
                             static_cast<qsizetype>(acctKeys.cfgWrapKey.size()));
    srv.expectedAccountAuthVerifier = QByteArray(reinterpret_cast<const char *>(acctKeys.authVerifier.data()),
                                                 static_cast<qsizetype>(acctKeys.authVerifier.size()));

    const QByteArray kCfg(32, '\x44');
    const QByteArray cfgEnv = ashdesk::aeadSeal(wrapKey, kCfg,
                                                ashdesk::buildCfgKeyAad(srv.accountId, 1), acctKdf);

    // Seed configured secrets at epoch 2, then clear via DELETE /api/v1/sync/secrets before re-setup
    const QByteArray oldSecKey(32, '\x61');
    srv.envelopeConfigured = true;
    srv.secKeyEpoch = 2;
    srv.kdfObj = QJsonObject{{"alg", "argon2id"},
                             {"salt", QString::fromLatin1(acctKdf.salt.toBase64())},
                             {"m", 65536},
                             {"t", 3},
                             {"p", 1}};
    srv.passphraseEnvelope = ashdesk::sealSecretsEnvelope(
        QByteArrayLiteral("OldPassEpoch2!"), acctKdf, oldSecKey, srv.accountId, 2, ashdesk::kSecEnvelopeSlotPassphrase);
    srv.recoveryEnvelope = ashdesk::sealSecretsEnvelope(
        QByteArray(10, '\x2c'), acctKdf, oldSecKey, srv.accountId, 2, ashdesk::kSecEnvelopeSlotRecovery);

    ashdesk::DesktopOptions opts;
    opts.accountServer = srv.baseUrl();
    opts.save(settings);

    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath(QStringLiteral("data")));
    window.show();
    auto *ap = ashdesk::MainWindowTestAccess::accountPage(window);
    ASSERT_NE(ap, nullptr);
    ashdesk::MainWindowTestAccess::accountClient(window).setTokens(QStringLiteral("acc"), QStringLiteral("ref"));

    ashdesk::AccountSessionData sess;
    sess.accountId = srv.accountId;
    sess.email = srv.email;
    sess.cfgKeyEpoch = 1;
    sess.cfgKeyEnvelope = cfgEnv;
    sess.cfgWrapKey = wrapKey;
    sess.refreshToken = QStringLiteral("ref");
    ap->setSignedInSession(sess, false);
    ashdesk::MainWindowTestAccess::secretsSync(window).setSessionContext(&sess, false, true);

    auto *secToggle = control<ashdesk::ToggleSwitch>(window, "accountSyncSecrets");
    secToggle->setChecked(true);
    auto *unlockDlg = ashdesk::MainWindowTestAccess::secretsUnlockDialog(window);
    ASSERT_TRUE(waitUntil([&] { return unlockDlg->isVisible(); }));

    control<QPushButton>(window, "secUnlockClearCloud")->click();
    auto *clearDlg = ashdesk::MainWindowTestAccess::secretsClearDialog(window);
    ASSERT_TRUE(waitUntil([&] { return clearDlg->isVisible(); }));
    control<QLineEdit>(window, "secClearAccountPass")->setText(QStringLiteral("AccountPass123!"));
    control<QPushButton>(window, "secClearConfirm")->click();
    ASSERT_TRUE(waitUntil([&] { return !srv.envelopeConfigured && !clearDlg->isVisible() && !secToggle->isChecked(); }));
    EXPECT_EQ(srv.secKeyEpoch, 2u);

    // Re-enabling after authenticated clear must carry current_sec_key_epoch=2 -> expected_epoch=2, sec_key_epoch=3, no proof keys
    secToggle->setChecked(true);
    auto *setupDlg = ashdesk::MainWindowTestAccess::secretsSetupDialog(window);
    ASSERT_NE(setupDlg, nullptr);
    ASSERT_TRUE(waitUntil([&] { return setupDlg->isVisible(); }));

    control<QLineEdit>(window, "secSetupPass")->setText(QStringLiteral("FreshSyncPass3!"));
    control<QLineEdit>(window, "secSetupConfirm")->setText(QStringLiteral("FreshSyncPass3!"));
    control<QPushButton>(window, "secSetupNext")->click();
    ASSERT_TRUE(waitUntil([&] { return !control<QLabel>(window, "secSetupRecoveryCode")->text().isEmpty(); }));

    control<QCheckBox>(window, "secSetupSavedCheck")->setChecked(true);
    control<QPushButton>(window, "secSetupFinish")->click();
    ASSERT_TRUE(waitUntil([&] {
        return srv.envelopeConfigured && srv.secKeyEpoch == 3u &&
               ashdesk::MainWindowTestAccess::secretsSync(window).isUnlocked();
    }));

    EXPECT_TRUE(srv.lastPutHadExpectedEpoch);
    EXPECT_EQ(srv.lastPutExpectedEpoch, 2u);
    EXPECT_EQ(srv.lastPutNewEpoch, 3u);
    EXPECT_FALSE(srv.lastPutHadOldProofKeys);
    EXPECT_EQ(ashdesk::MainWindowTestAccess::credentialVault(window)->localSecEpoch(), 3u);
    window.close();
}

TEST(DesktopSettingsSyncCodec, EnforcesWhitelistExcludesHostPermsPreservesCrossOsShortcutsAndUnknownFields) {
    ashdesk::DesktopOptions opts;
    opts.theme = 0;
    opts.fps = 60;
    opts.allowInsecureTls = false;
    opts.accountServer = QStringLiteral("https://acc.trusted.example");
    opts.allowForceVirtual = false;
    opts.totp = 2;
    opts.confirm = 2;
    opts.viewOnly = true;
    opts.shortcutsWin.insert(QStringLiteral("full"), QStringLiteral("CA+G"));

    const QJsonObject injectedBasic{
        {"schema_version", 1},
        {"theme", 2},
        {"material", 3},
        {"fps", 120},
        {"kbdMode", 0},
        {"localIme", true},
        {"allowInsecureTls", true},
        {"accountServer", "https://evil.example"},
        {"allowForceVirtual", true},
        {"allowForceVirtualDisplay", true},
        {"keyFile", "C:\\secret.key"},
        {"screenshotDir", "C:\\shots"},
        {"recordDir", "C:\\recs"},
        {"totp", 0},
        {"confirm", 0},
        {"viewOnly", false},
        {"futureFlag", 1},
        {"shortcuts_mac", QJsonObject{{"full", "AM+M"}}},
    };
    opts.keyFile = QStringLiteral("D:\\local.key");
    opts.screenshotDir = QStringLiteral("D:\\shots");
    opts.recordDir = QStringLiteral("D:\\recs");
    QJsonObject unknownBasic;
    ASSERT_TRUE(ashdesk::SettingsSyncCodec::applyBasicJson(injectedBasic, opts, &unknownBasic,
                                                            ashdesk::ShortcutPlatform::Windows));
    EXPECT_EQ(opts.theme, 2);
    EXPECT_EQ(opts.material, 3);
    EXPECT_EQ(opts.fps, 120);
    // kbdMode / localIme bidirectional invariant preserved (kbdMode == 0 => localIme == false)
    EXPECT_EQ(opts.kbdMode, 0);
    EXPECT_FALSE(opts.localIme);
    // Hard-excluded security, permission, local path, and P-X03-1=A viewOnly fields remain completely untouched
    EXPECT_FALSE(opts.allowInsecureTls);
    EXPECT_EQ(opts.accountServer, QStringLiteral("https://acc.trusted.example"));
    EXPECT_FALSE(opts.allowForceVirtual);
    EXPECT_EQ(opts.keyFile, QStringLiteral("D:\\local.key"));
    EXPECT_EQ(opts.screenshotDir, QStringLiteral("D:\\shots"));
    EXPECT_EQ(opts.recordDir, QStringLiteral("D:\\recs"));
    EXPECT_EQ(opts.totp, 2);
    EXPECT_EQ(opts.confirm, 2);
    EXPECT_TRUE(opts.viewOnly);
    // Win shortcut untouched; Mac shortcut and unknown future field preserved losslessly on re-export
    EXPECT_EQ(opts.shortcutsWin.value(QStringLiteral("full")), QStringLiteral("CA+G"));
    EXPECT_EQ(opts.shortcutsMac.value(QStringLiteral("full")), QStringLiteral("AM+M"));
    EXPECT_EQ(unknownBasic.value(QStringLiteral("futureFlag")).toInt(), 1);
    EXPECT_FALSE(unknownBasic.contains(QStringLiteral("allowInsecureTls")));
    EXPECT_FALSE(unknownBasic.contains(QStringLiteral("allowForceVirtualDisplay")));
    EXPECT_FALSE(unknownBasic.contains(QStringLiteral("keyFile")));

    const QJsonObject reExportedBasic = ashdesk::SettingsSyncCodec::exportBasicJson(opts, unknownBasic);
    EXPECT_EQ(reExportedBasic.value(QStringLiteral("material")).toInt(), 3);
    EXPECT_EQ(reExportedBasic.value(QStringLiteral("shortcuts_win")).toObject().value(QStringLiteral("full")).toString(),
              QStringLiteral("CA+G"));
    EXPECT_EQ(reExportedBasic.value(QStringLiteral("shortcuts_mac")).toObject().value(QStringLiteral("full")).toString(),
              QStringLiteral("AM+M"));
    EXPECT_EQ(reExportedBasic.value(QStringLiteral("futureFlag")).toInt(), 1);
    EXPECT_FALSE(reExportedBasic.contains(QStringLiteral("allowInsecureTls")));
    EXPECT_FALSE(reExportedBasic.contains(QStringLiteral("viewOnly")));

    // Partial localIme: false without kbdMode also updates kbdMode == 0
    {
        ashdesk::DesktopOptions partialOpts;
        ASSERT_TRUE(ashdesk::SettingsSyncCodec::applyBasicJson(QJsonObject{{"schema_version", 1}, {"localIme", false}},
                                                                partialOpts));
        EXPECT_FALSE(partialOpts.localIme);
        EXPECT_EQ(partialOpts.kbdMode, 0);
    }

    // Advanced whitelist excludes accountServer & allowInsecureTls even when present in remote JSON
    const QJsonObject injectedAdv{
        {"schema_version", 1},
        {"rendezvous", "sig.example.com:44200"},
        {"proxyType", 2},
        {"proxyAddress", "127.0.0.1:8080"},
        {"proxyUsername", "alice"},
        {"useWebSocket", true},
        {"allowInsecureTls", true},
        {"accountServer", "https://evil.example"},
    };
    QJsonObject unknownAdv;
    ASSERT_TRUE(ashdesk::SettingsSyncCodec::applyAdvancedJson(injectedAdv, opts, &unknownAdv));
    EXPECT_EQ(opts.rendezvous, QStringLiteral("sig.example.com:44200"));
    EXPECT_EQ(opts.proxyType, 2);
    EXPECT_EQ(opts.proxyAddress, QStringLiteral("127.0.0.1:8080"));
    EXPECT_TRUE(opts.useWebSocket);
    EXPECT_FALSE(opts.allowInsecureTls);
    EXPECT_EQ(opts.accountServer, QStringLiteral("https://acc.trusted.example"));

    // Cross-category swap, wrong accountId, wrong epoch, wrong version, and ciphertext tamper all fail closed via AAD/AEAD
    const QString acctId = QStringLiteral("11111111-2222-3333-4444-555555555555");
    const QByteArray kCfg(32, '\x3a');
    const QByteArray basicCt = ashdesk::SettingsSyncCodec::sealPayload(
        reExportedBasic, acctId, ashdesk::SettingsCategory::Basic, kCfg, 1, 1);
    QJsonObject decoded;
    EXPECT_EQ(ashdesk::SettingsSyncCodec::openPayload(basicCt, acctId, ashdesk::SettingsCategory::Advanced, kCfg, 1, 1,
                                                      decoded),
              ashdesk::SettingsParseStatus::DecryptFailed);
    EXPECT_EQ(ashdesk::SettingsSyncCodec::openPayload(basicCt, QStringLiteral("22222222-2222-3333-4444-555555555555"),
                                                      ashdesk::SettingsCategory::Basic, kCfg, 1, 1, decoded),
              ashdesk::SettingsParseStatus::DecryptFailed);
    EXPECT_EQ(ashdesk::SettingsSyncCodec::openPayload(basicCt, acctId, ashdesk::SettingsCategory::Basic, kCfg, 2, 1,
                                                      decoded),
              ashdesk::SettingsParseStatus::DecryptFailed);
    EXPECT_EQ(ashdesk::SettingsSyncCodec::openPayload(basicCt, acctId, ashdesk::SettingsCategory::Basic, kCfg, 1, 2,
                                                      decoded),
              ashdesk::SettingsParseStatus::DecryptFailed);
    QByteArray tamperedCt = basicCt;
    tamperedCt[tamperedCt.size() - 1] = static_cast<char>(tamperedCt[tamperedCt.size() - 1] ^ 0xFF);
    EXPECT_EQ(ashdesk::SettingsSyncCodec::openPayload(tamperedCt, acctId, ashdesk::SettingsCategory::Basic, kCfg, 1, 1,
                                                      decoded),
              ashdesk::SettingsParseStatus::DecryptFailed);

    // schemaVersion > 1 (both AAD header and inner JSON) & non-numeric schema_version fail closed
    QJsonObject futureRaw{{"schema_version", 2}, {"fps", 90}};
    EXPECT_FALSE(ashdesk::SettingsSyncCodec::applyBasicJson(futureRaw, opts));
    EXPECT_FALSE(ashdesk::SettingsSyncCodec::applyBasicJson(QJsonObject{{"schema_version", "2"}, {"fps", 90}}, opts));
    EXPECT_FALSE(ashdesk::SettingsSyncCodec::applyAdvancedJson(QJsonObject{{"schema_version", "bad"}}, opts));
    const QByteArray futureAad =
        ashdesk::SettingsSyncCodec::buildAad(acctId, ashdesk::SettingsCategory::Basic, 1, 1, 2);
    const QByteArray futureSealed =
        ashdesk::aeadSeal(kCfg, QJsonDocument(futureRaw).toJson(QJsonDocument::Compact), futureAad);
    uint16_t svOut = 0;
    EXPECT_EQ(ashdesk::SettingsSyncCodec::openPayload(futureSealed, acctId, ashdesk::SettingsCategory::Basic, kCfg, 1,
                                                      2, decoded, &svOut),
              ashdesk::SettingsParseStatus::UnsupportedFutureSchema);
    EXPECT_EQ(svOut, 2);
    EXPECT_EQ(ashdesk::SettingsSyncCodec::openPayload(basicCt, acctId, ashdesk::SettingsCategory::Basic, kCfg, 1, 1,
                                                      decoded, &svOut, 2),
              ashdesk::SettingsParseStatus::UnsupportedFutureSchema);
    const QByteArray nonNumSealed = ashdesk::aeadSeal(
        kCfg, QJsonDocument(QJsonObject{{"schema_version", "1"}}).toJson(QJsonDocument::Compact),
        ashdesk::SettingsSyncCodec::buildAad(acctId, ashdesk::SettingsCategory::Basic, 1, 1, 3));
    EXPECT_EQ(ashdesk::SettingsSyncCodec::openPayload(nonNumSealed, acctId, ashdesk::SettingsCategory::Basic, kCfg, 1,
                                                      3, decoded),
              ashdesk::SettingsParseStatus::MalformedJson);

    // isAllBasicDefault & isAllAdvancedDefault ignore unrelated non-synced local fields
    ashdesk::DesktopOptions defCheck;
    defCheck.viewOnly = true;
    defCheck.allowInsecureTls = true;
    EXPECT_TRUE(ashdesk::SettingsSyncCodec::isAllBasicDefault(defCheck, ashdesk::ShortcutPlatform::Windows));
    EXPECT_TRUE(ashdesk::SettingsSyncCodec::isAllAdvancedDefault(defCheck));
    defCheck.fps = 120;
    defCheck.rendezvous = QStringLiteral("custom.example:44200");
    EXPECT_FALSE(ashdesk::SettingsSyncCodec::isAllBasicDefault(defCheck, ashdesk::ShortcutPlatform::Windows));
    EXPECT_FALSE(ashdesk::SettingsSyncCodec::isAllAdvancedDefault(defCheck));

    // settingDisplayLabel & formatSettingValue (material 0..3, Undefined, kbdMode, grabKeys, deviceView)
    EXPECT_EQ(ashdesk::SettingsSyncCodec::settingDisplayLabel(QStringLiteral("fps")), QStringLiteral("帧率上限"));
    EXPECT_EQ(ashdesk::SettingsSyncCodec::formatSettingValue(QStringLiteral("material"), 0), QStringLiteral("实色"));
    EXPECT_EQ(ashdesk::SettingsSyncCodec::formatSettingValue(QStringLiteral("material"), 1), QStringLiteral("磨砂"));
    EXPECT_EQ(ashdesk::SettingsSyncCodec::formatSettingValue(QStringLiteral("material"), 2), QStringLiteral("液态玻璃"));
    EXPECT_EQ(ashdesk::SettingsSyncCodec::formatSettingValue(QStringLiteral("material"), 3), QStringLiteral("色散"));
    EXPECT_EQ(ashdesk::SettingsSyncCodec::formatSettingValue(QStringLiteral("kbdMode"), 0), QStringLiteral("按键位"));
    EXPECT_EQ(ashdesk::SettingsSyncCodec::formatSettingValue(QStringLiteral("kbdMode"), 1), QStringLiteral("按字符"));
    EXPECT_EQ(ashdesk::SettingsSyncCodec::formatSettingValue(QStringLiteral("grabKeys"), 0), QStringLiteral("仅全屏时给对方"));
    EXPECT_EQ(ashdesk::SettingsSyncCodec::formatSettingValue(QStringLiteral("deviceView"), 1), QStringLiteral("卡片"));
    EXPECT_EQ(ashdesk::SettingsSyncCodec::formatSettingValue(QStringLiteral("theme"), QJsonValue::Undefined),
              QStringLiteral("默认"));

    // mergeThreeWay: non-overlapping merge, same-key conflict, empty baseJson, hardExcludedKeys stripped
    const QJsonObject base{{"schema_version", 1}, {"fps", 60}, {"theme", 0}, {"audio", true}};
    const QJsonObject loc{{"schema_version", 1}, {"fps", 90}, {"theme", 0}, {"audio", true}, {"allowInsecureTls", true}};
    const QJsonObject rem{{"schema_version", 1}, {"fps", 60}, {"theme", 2}, {"audio", true}};
    const auto mergedClean = ashdesk::SettingsSyncCodec::mergeThreeWay(ashdesk::SettingsCategory::Basic, loc, rem, base,
                                                                       QStringLiteral("MacMini"));
    EXPECT_TRUE(mergedClean.conflicts.isEmpty());
    EXPECT_EQ(mergedClean.mergedJson.value(QStringLiteral("fps")).toInt(), 90);
    EXPECT_EQ(mergedClean.mergedJson.value(QStringLiteral("theme")).toInt(), 2);
    EXPECT_FALSE(mergedClean.mergedJson.contains(QStringLiteral("allowInsecureTls")));

    const QJsonObject remConflict{{"schema_version", 1}, {"fps", 144}, {"theme", 2}, {"audio", true}};
    const auto mergedConflict = ashdesk::SettingsSyncCodec::mergeThreeWay(ashdesk::SettingsCategory::Basic, loc,
                                                                          remConflict, base, QStringLiteral("MacMini"));
    ASSERT_EQ(mergedConflict.conflicts.size(), 1);
    EXPECT_EQ(mergedConflict.conflicts[0].key, QStringLiteral("fps"));
    EXPECT_TRUE(mergedConflict.conflicts[0].summaryLine.contains(QStringLiteral("MacMini")));

    const auto emptyBaseCmp = ashdesk::SettingsSyncCodec::mergeThreeWay(ashdesk::SettingsCategory::Basic, loc,
                                                                        remConflict, {}, QStringLiteral("MacMini"));
    EXPECT_GE(emptyBaseCmp.conflicts.size(), 2);
}

struct MockX03SyncServer {
    struct SettingSlot {
        uint64_t version = 0;
        uint32_t cfgKeyEpoch = 1;
        uint16_t schemaVersion = 1;
        qint64 updatedAtMs = 1000;
        QString updatedByDevice = QStringLiteral("dev-remote");
        QString updatedByDeviceName = QStringLiteral("RemotePC");
        QByteArray ciphertext;
        QString lastMutationId;
    };

    struct DevSlot {
        QByteArray recordIdRaw;
        QString recordIdHex;
        uint32_t keyEpoch = 1;
        uint64_t version = 1;
        uint64_t syncSeq = 1;
        bool deleted = false;
        QByteArray ciphertext;
    };

    QTcpServer server;
    QString accountId = QStringLiteral("11111111-2222-3333-4444-555555555555");
    QString email = QStringLiteral("x03@example.com");
    uint32_t cfgKeyEpoch = 1;
    QByteArray cfgKeyEnvelope;
    SettingSlot basicSlot;
    SettingSlot advSlot;
    uint64_t devSyncSeq = 0;
    uint64_t minRetainedSeq = 0;
    QList<DevSlot> devSlots;
    QList<ashdesk::AccountDeviceInfo> accountDevices;
    bool forceStaleCursorOnce = false;
    int rotateCalls = 0;
    QStringList callLog;
    bool rejectRevokedToken = false;
    QString revokedToken = QStringLiteral("tok_devB");

    MockX03SyncServer() {
        EXPECT_TRUE(server.listen(QHostAddress::LocalHost, 0));
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            while (QTcpSocket *sock = server.nextPendingConnection()) {
                auto buf = std::make_shared<QByteArray>();
                QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, sock, buf] {
                    buf->append(sock->readAll());
                    const qsizetype hdrEnd = buf->indexOf("\r\n\r\n");
                    if (hdrEnd < 0) return;
                    const QByteArray hdr = buf->left(hdrEnd);
                    qsizetype contentLen = 0;
                    QByteArray authHdr;
                    for (const QByteArray &line : hdr.split('\n')) {
                        if (line.toLower().startsWith("content-length:")) {
                            contentLen = line.mid(15).trimmed().toInt();
                        } else if (line.toLower().startsWith("authorization:")) {
                            authHdr = line.mid(14).trimmed();
                        }
                    }
                    if (buf->size() < hdrEnd + 4 + contentLen) return;
                    const QList<QByteArray> parts = hdr.split('\n').first().trimmed().split(' ');
                    const QByteArray method = parts.value(0);
                    const QByteArray fullPath = parts.value(1);
                    const QByteArray bodyBytes = buf->mid(hdrEnd + 4, contentLen);
                    const QJsonObject reqObj = QJsonDocument::fromJson(bodyBytes).object();
                    callLog.append(QString::fromUtf8(method) + u' ' + QString::fromUtf8(fullPath));

                    int code = 200;
                    QByteArray json;
                    if (rejectRevokedToken && authHdr == ("Bearer " + revokedToken.toUtf8())) {
                        code = 401;
                        json = R"({"error":"device_revoked"})";
                    } else if (method == "GET" && fullPath == "/api/v1/account/meta") {
                        json = R"({"service":"ashdesk","api_version":1})";
                    } else if (method == "POST" && fullPath == "/api/v1/account/token/refresh") {
                        json = R"({"access_token":"acc_x03","refresh_token":"ref_x03"})";
                    } else if (method == "GET" && fullPath == "/api/v1/account/devices") {
                        QJsonArray arr;
                        for (const auto &d : std::as_const(accountDevices)) {
                            arr.append(QJsonObject{{"device_id", d.deviceId},
                                                   {"device_name", d.deviceName},
                                                   {"device_code", d.deviceCode},
                                                   {"platform", d.platform},
                                                   {"last_seen_ms", d.lastSeenMs},
                                                   {"is_current", d.isCurrent}});
                        }
                        json = QJsonDocument(QJsonObject{{"devices", arr}}).toJson(QJsonDocument::Compact);
                    } else if (method == "DELETE" && fullPath.startsWith("/api/v1/account/devices/")) {
                        const QString devId = QString::fromUtf8(fullPath.mid(24));
                        for (qsizetype i = accountDevices.size() - 1; i >= 0; --i) {
                            if (accountDevices[i].deviceId == devId) accountDevices.removeAt(i);
                        }
                        rejectRevokedToken = true;
                        json = R"({"ok":true})";
                    } else if (method == "GET" && fullPath.startsWith("/api/v1/sync/devices")) {
                        const QUrl u(QString::fromUtf8(fullPath));
                        const QUrlQuery q(u);
                        const uint64_t sinceSeq = q.queryItemValue(QStringLiteral("since_seq")).toULongLong();
                        if (sinceSeq > 0 && sinceSeq < minRetainedSeq) {
                            code = 410;
                            json = QJsonDocument(QJsonObject{{"error", "cursor_expired"},
                                                             {"min_retained_seq", static_cast<qint64>(minRetainedSeq)}})
                                       .toJson(QJsonDocument::Compact);
                        } else {
                            QJsonArray arr;
                            for (const DevSlot &s : std::as_const(devSlots)) {
                                if (s.syncSeq > sinceSeq) {
                                    arr.append(QJsonObject{{"record_id", s.recordIdHex},
                                                           {"key_epoch", static_cast<qint64>(s.keyEpoch)},
                                                           {"version", static_cast<qint64>(s.version)},
                                                           {"sync_seq", static_cast<qint64>(s.syncSeq)},
                                                           {"deleted", s.deleted},
                                                           {"updated_at_ms", 1000},
                                                           {"ciphertext_b64", QString::fromLatin1(s.ciphertext.toBase64())}});
                                }
                            }
                            QJsonObject resp{{"cfg_key_epoch", static_cast<qint64>(cfgKeyEpoch)},
                                             {"cfg_key_envelope", QString::fromLatin1(cfgKeyEnvelope.toBase64())},
                                             {"server_seq", static_cast<qint64>(devSyncSeq)},
                                             {"min_retained_seq", static_cast<qint64>(minRetainedSeq)},
                                             {"has_more", false},
                                             {"items", arr}};
                            json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                        }
                    } else if (method == "PUT" && fullPath.startsWith("/api/v1/sync/devices/")) {
                        const QString hex = QString::fromUtf8(fullPath.mid(21));
                        const uint32_t ep = static_cast<uint32_t>(reqObj.value("key_epoch").toInteger());
                        const uint64_t bv = static_cast<uint64_t>(reqObj.value("base_version").toInteger());
                        if (ep != cfgKeyEpoch) {
                            code = 409;
                            json = QJsonDocument(QJsonObject{{"error", "epoch_mismatch"},
                                                             {"current_cfg_epoch", static_cast<qint64>(cfgKeyEpoch)},
                                                             {"cfg_key_envelope", QString::fromLatin1(cfgKeyEnvelope.toBase64())}})
                                       .toJson(QJsonDocument::Compact);
                        } else {
                            DevSlot slot{QByteArray::fromHex(hex.toLatin1()), hex, ep, bv + 1, ++devSyncSeq,
                                         reqObj.value("deleted").toBool(),
                                         QByteArray::fromBase64(reqObj.value("ciphertext_b64").toString().toLatin1())};
                            bool found = false;
                            for (DevSlot &s : devSlots) {
                                if (s.recordIdHex == hex) {
                                    s = slot;
                                    found = true;
                                    break;
                                }
                            }
                            if (!found) devSlots.append(slot);
                            json = QJsonDocument(QJsonObject{{"version", static_cast<qint64>(slot.version)},
                                                             {"sync_seq", static_cast<qint64>(slot.syncSeq)}})
                                       .toJson(QJsonDocument::Compact);
                        }
                    } else if (method == "GET" && (fullPath == "/api/v1/sync/settings/basic" ||
                                                   fullPath == "/api/v1/sync/settings/advanced")) {
                        const SettingSlot &slot = fullPath.endsWith("advanced") ? advSlot : basicSlot;
                        if (slot.version == 0) {
                            code = 404;
                            json = QJsonDocument(QJsonObject{{"error", "not_found"},
                                                             {"cfg_key_epoch", static_cast<qint64>(cfgKeyEpoch)}})
                                       .toJson(QJsonDocument::Compact);
                        } else {
                            QJsonObject resp{{"version", static_cast<qint64>(slot.version)},
                                             {"cfg_key_epoch", static_cast<qint64>(slot.cfgKeyEpoch)},
                                             {"schema_version", static_cast<int>(slot.schemaVersion)},
                                             {"updated_at_ms", slot.updatedAtMs},
                                             {"updated_by_device", slot.updatedByDevice},
                                             {"updated_by_device_name", slot.updatedByDeviceName},
                                             {"cfg_key_envelope", QString::fromLatin1(cfgKeyEnvelope.toBase64())},
                                             {"ciphertext_b64", QString::fromLatin1(slot.ciphertext.toBase64())}};
                            json = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                        }
                    } else if (method == "PUT" && (fullPath == "/api/v1/sync/settings/basic" ||
                                                   fullPath == "/api/v1/sync/settings/advanced")) {
                        SettingSlot &slot = fullPath.endsWith("advanced") ? advSlot : basicSlot;
                        const uint32_t reqEpoch = static_cast<uint32_t>(reqObj.value("cfg_key_epoch").toInteger());
                        const uint64_t bv = static_cast<uint64_t>(reqObj.value("base_version").toInteger());
                        const QString mutId = reqObj.value("client_mutation_id").toString();
                        if (reqEpoch != cfgKeyEpoch) {
                            code = 409;
                            json = QJsonDocument(QJsonObject{{"error", "epoch_mismatch"},
                                                             {"cfg_key_epoch", static_cast<qint64>(cfgKeyEpoch)},
                                                             {"cfg_key_envelope", QString::fromLatin1(cfgKeyEnvelope.toBase64())}})
                                       .toJson(QJsonDocument::Compact);
                        } else if (bv == slot.version || (slot.version == bv + 1 && !mutId.isEmpty() && slot.lastMutationId == mutId)) {
                            if (bv == slot.version) {
                                slot.version = bv + 1;
                                slot.cfgKeyEpoch = reqEpoch;
                                slot.schemaVersion = static_cast<uint16_t>(reqObj.value("schema_version").toInt(1));
                                slot.lastMutationId = mutId;
                                slot.ciphertext = QByteArray::fromBase64(reqObj.value("ciphertext_b64").toString().toLatin1());
                            }
                            json = QJsonDocument(QJsonObject{{"version", static_cast<qint64>(slot.version)},
                                                             {"cfg_key_epoch", static_cast<qint64>(slot.cfgKeyEpoch)}})
                                       .toJson(QJsonDocument::Compact);
                        } else {
                            code = 409;
                            QJsonObject srvRec{{"version", static_cast<qint64>(slot.version)},
                                               {"cfg_key_epoch", static_cast<qint64>(slot.cfgKeyEpoch)},
                                               {"schema_version", static_cast<int>(slot.schemaVersion)},
                                               {"updated_at_ms", slot.updatedAtMs},
                                               {"updated_by_device", slot.updatedByDevice},
                                               {"updated_by_device_name", slot.updatedByDeviceName},
                                               {"ciphertext_b64", QString::fromLatin1(slot.ciphertext.toBase64())}};
                            json = QJsonDocument(QJsonObject{{"error", "version_mismatch"}, {"server_record", srvRec}})
                                       .toJson(QJsonDocument::Compact);
                        }
                    } else if (method == "POST" && fullPath == "/api/v1/sync/rotate-cfg-key") {
                        ++rotateCalls;
                        const uint32_t baseEp = static_cast<uint32_t>(reqObj.value("base_cfg_epoch").toInteger());
                        const uint64_t baseDev = static_cast<uint64_t>(reqObj.value("base_dev_sync_seq").toInteger());
                        const uint64_t baseBV = static_cast<uint64_t>(reqObj.value("base_basic_version").toInteger());
                        const uint64_t baseAV = static_cast<uint64_t>(reqObj.value("base_advanced_version").toInteger());
                        if (forceStaleCursorOnce) {
                            forceStaleCursorOnce = false;
                            code = 409;
                            json = R"({"error":"stale_cursor"})";
                        } else if (baseEp != cfgKeyEpoch || baseDev != devSyncSeq || baseBV != basicSlot.version ||
                                   baseAV != advSlot.version) {
                            code = 409;
                            json = R"({"error":"stale_cursor"})";
                        } else {
                            cfgKeyEpoch = baseEp + 1;
                            cfgKeyEnvelope = QByteArray::fromBase64(reqObj.value("cfg_key_envelope").toString().toLatin1());
                            basicSlot.version = 1;
                            basicSlot.cfgKeyEpoch = cfgKeyEpoch;
                            basicSlot.ciphertext =
                                QByteArray::fromBase64(reqObj.value("basic_ciphertext_b64").toString().toLatin1());
                            advSlot.version = 1;
                            advSlot.cfgKeyEpoch = cfgKeyEpoch;
                            advSlot.ciphertext =
                                QByteArray::fromBase64(reqObj.value("advanced_ciphertext_b64").toString().toLatin1());
                            devSlots.clear();
                            const uint64_t firstNewSeq = devSyncSeq + 1;
                            const QJsonArray devs = reqObj.value("devices").toArray();
                            for (const QJsonValue &v : devs) {
                                const QJsonObject o = v.toObject();
                                const QString hex = o.value("record_id").toString();
                                devSlots.append({QByteArray::fromHex(hex.toLatin1()), hex, cfgKeyEpoch, 1, ++devSyncSeq,
                                                 o.value("deleted").toBool(),
                                                 QByteArray::fromBase64(o.value("ciphertext_b64").toString().toLatin1())});
                            }
                            minRetainedSeq = devs.isEmpty() ? (devSyncSeq + 1) : firstNewSeq;
                            json = QJsonDocument(QJsonObject{{"cfg_key_epoch", static_cast<qint64>(cfgKeyEpoch)}})
                                       .toJson(QJsonDocument::Compact);
                        }
                    } else {
                        json = R"({"ok":true})";
                    }

                    QByteArray reply;
                    reply.append("HTTP/1.1 ").append(QByteArray::number(code)).append(" OK\r\n");
                    reply.append("Content-Type: application/json\r\n");
                    reply.append("Content-Length: ").append(QByteArray::number(json.size())).append("\r\n");
                    reply.append("Connection: close\r\n\r\n");
                    reply.append(json);
                    sock->write(reply);
                    sock->disconnectFromHost();
                    buf->clear();
                });
                QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });
    }

    QString baseUrl() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()); }
};

TEST(DesktopSettingsSync, FirstLoginAdoptsCloudSilentlyWhenDefaultAndRejectsCrossCategorySwapOrHigherSchema) {
    FakeCores cores;
    QTemporaryDir home;
    QSettings settings(home.filePath(QStringLiteral("ui.ini")), QSettings::IniFormat);
    const ScopedKeystoreFactory memKs(std::make_shared<SharedMemoryKeystore::Backing>());

    MockX03SyncServer srv;
    const QByteArray kCfg(32, '\x21');
    const QByteArray wrapKey(32, '\x22');
    srv.cfgKeyEnvelope = ashdesk::aeadSeal(wrapKey, kCfg, ashdesk::buildCfgKeyAad(srv.accountId, 1));

    ashdesk::DesktopOptions remoteOpts;
    remoteOpts.theme = 2;
    remoteOpts.fps = 120;
    remoteOpts.rendezvous = QStringLiteral("cloud-sig.example.com:44200");
    srv.basicSlot = {1, 1, 1, 1000, QStringLiteral("dev-r"), QStringLiteral("RemotePC"),
                     ashdesk::SettingsSyncCodec::sealPayload(
                         ashdesk::SettingsSyncCodec::exportBasicJson(remoteOpts), srv.accountId,
                         ashdesk::SettingsCategory::Basic, kCfg, 1, 1),
                     {}};
    srv.advSlot = {1, 1, 1, 1000, QStringLiteral("dev-r"), QStringLiteral("RemotePC"),
                   ashdesk::SettingsSyncCodec::sealPayload(
                       ashdesk::SettingsSyncCodec::exportAdvancedJson(remoteOpts), srv.accountId,
                       ashdesk::SettingsCategory::Advanced, kCfg, 1, 1),
                   {}};

    ashdesk::DesktopOptions localInit;
    localInit.accountServer = srv.baseUrl();
    localInit.save(settings);

    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath(QStringLiteral("data")));
    window.show();
    auto *ap = ashdesk::MainWindowTestAccess::accountPage(window);
    ashdesk::MainWindowTestAccess::accountClient(window).setTokens(QStringLiteral("acc"), QStringLiteral("ref"));

    ashdesk::AccountSessionData sess;
    sess.accountId = srv.accountId;
    sess.email = srv.email;
    sess.cachedCfgKey = kCfg;
    sess.cfgWrapKey = wrapKey;
    sess.cfgKeyEnvelope = srv.cfgKeyEnvelope;
    sess.cfgKeyEpoch = 1;
    ap->setSignedInSession(sess, false);

    // 1. Default local settings silently adopt cloud settings without conflict dialog
    auto *conflictDlg = window.findChild<ashdesk::SyncConflictDialog *>();
    auto &setSync = ashdesk::MainWindowTestAccess::settingsSync(window);
    setSync.setSessionContext(&sess, true, true, false);
    setSync.syncNow();
    ASSERT_TRUE(waitUntil([&] {
        return control<QComboBox>(window, "theme")->currentIndex() == 2 &&
               control<QLineEdit>(window, "rendezvous")->text() == QStringLiteral("cloud-sig.example.com:44200");
    }));
    if (conflictDlg) { EXPECT_FALSE(conflictDlg->isVisible()); }

    // 2. Inject Basic ciphertext into Advanced slot -> AAD category mismatch fails closed!
    srv.advSlot.version = 2;
    srv.advSlot.ciphertext = srv.basicSlot.ciphertext;
    setSync.syncNow();
    ASSERT_TRUE(waitUntil([&] {
        return control<QLabel>(window, "accountSyncErrorLabel")->text() == QStringLiteral("云端设置校验失败，未修改本机设置");
    }));
    EXPECT_EQ(control<QLineEdit>(window, "rendezvous")->text(), QStringLiteral("cloud-sig.example.com:44200"));

    // 3. Higher schema_version = 2 fails closed with read-only upgrade prompt
    srv.advSlot.version = 3;
    srv.advSlot.schemaVersion = 2;
    setSync.syncNow();
    ASSERT_TRUE(waitUntil([&] {
        return control<QLabel>(window, "accountSyncWarningLabel")->text() ==
               QStringLiteral("云端设置由更新版本的 AshDesk 保存，升级后再同步");
    }));
    window.close();
}

TEST(DesktopSettingsSync, SameKeyConflictShowsReadableDiffAndProxyPreflightRespectsAuthAndReachability) {
    FakeCores cores;
    QTemporaryDir home;
    QSettings settings(home.filePath(QStringLiteral("ui.ini")), QSettings::IniFormat);
    const ScopedKeystoreFactory memKs(std::make_shared<SharedMemoryKeystore::Backing>());
    const ScopedVaultKeystoreFactory vaultKs(std::make_shared<SharedMemoryVaultKeystore::Backing>());

    MockX03SyncServer srv;
    const QByteArray kCfg(32, '\x31');
    const QByteArray wrapKey(32, '\x32');
    srv.cfgKeyEnvelope = ashdesk::aeadSeal(wrapKey, kCfg, ashdesk::buildCfgKeyAad(srv.accountId, 1));

    ashdesk::DesktopOptions baseOpts;
    srv.basicSlot = {1, 1, 1, 1000, QStringLiteral("dev-r"), QStringLiteral("MacBook-Pro"),
                     ashdesk::SettingsSyncCodec::sealPayload(
                         ashdesk::SettingsSyncCodec::exportBasicJson(baseOpts), srv.accountId,
                         ashdesk::SettingsCategory::Basic, kCfg, 1, 1),
                     {}};
    srv.advSlot = {1, 1, 1, 1000, QStringLiteral("dev-r"), QStringLiteral("MacBook-Pro"),
                   ashdesk::SettingsSyncCodec::sealPayload(
                       ashdesk::SettingsSyncCodec::exportAdvancedJson(baseOpts), srv.accountId,
                       ashdesk::SettingsCategory::Advanced, kCfg, 1, 1),
                   {}};

    ashdesk::DesktopOptions localInit;
    localInit.accountServer = srv.baseUrl();
    localInit.save(settings);

    ashdesk::MainWindow window(settings, cores.directory.path(), cores.directory.filePath(QStringLiteral("data")));
    window.show();
    auto *ap = ashdesk::MainWindowTestAccess::accountPage(window);
    ashdesk::MainWindowTestAccess::accountClient(window).setTokens(QStringLiteral("acc"), QStringLiteral("ref"));
    ashdesk::AccountSessionData sess;
    sess.accountId = srv.accountId;
    sess.email = srv.email;
    sess.cachedCfgKey = kCfg;
    sess.cfgWrapKey = wrapKey;
    sess.cfgKeyEnvelope = srv.cfgKeyEnvelope;
    sess.cfgKeyEpoch = 1;
    ap->setSignedInSession(sess, false);

    auto &setSync = ashdesk::MainWindowTestAccess::settingsSync(window);
    setSync.setSessionContext(&sess, true, true, false);
    setSync.syncNow();
    ASSERT_TRUE(waitUntil([&] { return setSync.syncedVersion(ashdesk::SettingsCategory::Basic) == 1; }));

    // 1. Both sides edit fps (local 90 vs remote 120) -> conflict dialog pops
    control<QPushButton>(window, "fpsCustom")->click();
    control<QLineEdit>(window, "fpsCustomInput")->setText(QStringLiteral("90"));
    setSync.notifyLocalOptionsChanged();

    ashdesk::DesktopOptions remBasicOpts;
    remBasicOpts.fps = 120;
    srv.basicSlot.version = 2;
    srv.basicSlot.ciphertext = ashdesk::SettingsSyncCodec::sealPayload(
        ashdesk::SettingsSyncCodec::exportBasicJson(remBasicOpts), srv.accountId,
        ashdesk::SettingsCategory::Basic, kCfg, 1, 2);

    setSync.syncNow();
    auto *conflictDlg = window.findChild<ashdesk::SyncConflictDialog *>();
    ASSERT_NE(conflictDlg, nullptr);
    ASSERT_TRUE(waitUntil([&] { return conflictDlg->isVisible(); }));
    const QString allTxt = screenTexts(*conflictDlg).join(u'\n');
    EXPECT_TRUE(allTxt.contains(QStringLiteral("两台设备的设置不一样")));
    EXPECT_TRUE(allTxt.contains(QStringLiteral("帧率上限")));
    EXPECT_TRUE(allTxt.contains(QStringLiteral("120 FPS")));
    conflictDlg->useRemoteButton()->click();
    ASSERT_TRUE(waitUntil([&] { return !conflictDlg->isVisible() && control<QPushButton>(window, "fps120")->isChecked(); }));

    // 2. Sync proxy requiring password while secrets is NOT unlocked -> held back + amber hint
    ashdesk::DesktopOptions authProxyOpts;
    authProxyOpts.proxyType = 2;
    authProxyOpts.proxyAddress = QStringLiteral("127.0.0.1:8080");
    authProxyOpts.proxyUsername = QStringLiteral("alice");
    srv.advSlot.version = 2;
    srv.advSlot.ciphertext = ashdesk::SettingsSyncCodec::sealPayload(
        ashdesk::SettingsSyncCodec::exportAdvancedJson(authProxyOpts), srv.accountId,
        ashdesk::SettingsCategory::Advanced, kCfg, 1, 2);
    setSync.syncNow();
    ASSERT_TRUE(waitUntil([&] {
        return control<QLabel>(window, "accountSyncWarningLabel")
            ->text()
            .contains(QStringLiteral("需要密码，解锁「密码与密钥」后再启用"));
    }));
    EXPECT_TRUE(control<QLineEdit>(window, "proxyAddress")->text().isEmpty());

    // 3. Sync unreachable proxy 127.0.0.1:1 -> 3s preflight rejects applying proxy + shows unreachable warning
    ashdesk::DesktopOptions badProxyOpts;
    badProxyOpts.proxyType = 2;
    badProxyOpts.proxyAddress = QStringLiteral("127.0.0.1:1");
    srv.advSlot.version = 3;
    srv.advSlot.ciphertext = ashdesk::SettingsSyncCodec::sealPayload(
        ashdesk::SettingsSyncCodec::exportAdvancedJson(badProxyOpts), srv.accountId,
        ashdesk::SettingsCategory::Advanced, kCfg, 1, 3);
    setSync.syncNow();
    ASSERT_TRUE(waitUntil([&] {
        return control<QLabel>(window, "accountSyncWarningLabel")
            ->text()
            .contains(QStringLiteral("连不上账号服务器，已暂不启用"));
    }));
    EXPECT_TRUE(control<QLineEdit>(window, "proxyAddress")->text().isEmpty());
    window.close();
}

TEST(DesktopSettingsSync, RemovingDeviceSyncsFirstRotatesCfgKeyPreservesOfflineDirtyEditsAndKeepsRecoveryCode) {
    FakeCores coresA, coresC;
    QTemporaryDir homeA, homeC;
    QSettings settingsA(homeA.filePath(QStringLiteral("uiA.ini")), QSettings::IniFormat);
    QSettings settingsC(homeC.filePath(QStringLiteral("uiC.ini")), QSettings::IniFormat);
    const ScopedKeystoreFactory memKs(std::make_shared<SharedMemoryKeystore::Backing>());

    MockX03SyncServer srv;
    const QByteArray kCfg1(32, '\x41');
    const QByteArray wrapKey(32, '\x42');
    srv.cfgKeyEnvelope = ashdesk::aeadSeal(wrapKey, kCfg1, ashdesk::buildCfgKeyAad(srv.accountId, 1));

    // Also prepare D1-03 secrets recovery envelope to prove recovery code keeps working after K_cfg rotation!
    const QByteArray kSec(32, '\x73');
    const QString recCode = ashdesk::generateRecoveryCode();
    const auto recEntropy = ashdesk::normalizeRecoveryCode(recCode);
    ASSERT_TRUE(recEntropy.has_value());
    ashdesk::PreloginKdfParams kdf;
    kdf.alg = ashdesk::KdfAlgorithm::Argon2id;
    kdf.salt = QByteArray(16, '\x51');
    kdf.memoryKib = 65536;
    kdf.iterations = 3;
    kdf.parallelism = 1;
    const QByteArray secRecEnv = ashdesk::sealSecretsEnvelope(
        *recEntropy, kdf, kSec, srv.accountId, 1, ashdesk::kSecEnvelopeSlotRecovery);

    ashdesk::DesktopOptions baseOpts;
    baseOpts.accountServer = srv.baseUrl();
    baseOpts.save(settingsA);
    baseOpts.save(settingsC);

    srv.basicSlot = {1, 1, 1, 1000, QStringLiteral("dev-A"), QStringLiteral("DevA"),
                     ashdesk::SettingsSyncCodec::sealPayload(
                         ashdesk::SettingsSyncCodec::exportBasicJson(baseOpts), srv.accountId,
                         ashdesk::SettingsCategory::Basic, kCfg1, 1, 1),
                     {}};
    srv.advSlot = {1, 1, 1, 1000, QStringLiteral("dev-A"), QStringLiteral("DevA"),
                   ashdesk::SettingsSyncCodec::sealPayload(
                       ashdesk::SettingsSyncCodec::exportAdvancedJson(baseOpts), srv.accountId,
                       ashdesk::SettingsCategory::Advanced, kCfg1, 1, 1),
                   {}};
    srv.accountDevices = {
        {QStringLiteral("dev-A"), QStringLiteral("DevA"), QStringLiteral("111222333"), QStringLiteral("windows"), 1000, true},
        {QStringLiteral("dev-B"), QStringLiteral("LostLaptop"), QStringLiteral("444555666"), QStringLiteral("macos"), 900, false},
    };

    ashdesk::MainWindow winA(settingsA, coresA.directory.path(), coresA.directory.filePath(QStringLiteral("data")));
    ashdesk::MainWindow winC(settingsC, coresC.directory.path(), coresC.directory.filePath(QStringLiteral("data")));
    winA.show();
    winC.show();

    ashdesk::AccountSessionData sess;
    sess.accountId = srv.accountId;
    sess.email = srv.email;
    sess.cachedCfgKey = kCfg1;
    sess.cfgWrapKey = wrapKey;
    sess.cfgKeyEnvelope = srv.cfgKeyEnvelope;
    sess.cfgKeyEpoch = 1;

    ashdesk::MainWindowTestAccess::accountClient(winA).setTokens(QStringLiteral("accA"), QStringLiteral("refA"));
    ashdesk::MainWindowTestAccess::accountClient(winC).setTokens(QStringLiteral("accC"), QStringLiteral("refC"));
    ashdesk::MainWindowTestAccess::accountPage(winA)->setSignedInSession(sess, false);
    ashdesk::MainWindowTestAccess::accountPage(winC)->setSignedInSession(sess, false);
    ashdesk::MainWindowTestAccess::deviceSync(winA).setSessionContext(&sess, true);
    ashdesk::MainWindowTestAccess::deviceSync(winC).setSessionContext(&sess, true);
    ashdesk::MainWindowTestAccess::settingsSync(winA).setSessionContext(&sess, true, true, false);
    ashdesk::MainWindowTestAccess::settingsSync(winC).setSessionContext(&sess, true, true, false);
    // Simulate winA also had secrets sync enabled so DS-X03-01 banner triggers on device removal
    ashdesk::MainWindowTestAccess::secretsSync(winA).setSessionContext(&sess, true, false);
    ashdesk::MainWindowTestAccess::secretsSync(winA).setUnlockedKey(kSec, 1, true);

    // Sync baseline on both winA & winC
    ashdesk::MainWindowTestAccess::deviceSync(winA).syncNow();
    ashdesk::MainWindowTestAccess::settingsSync(winA).syncNow();
    ashdesk::MainWindowTestAccess::deviceSync(winC).syncNow();
    ashdesk::MainWindowTestAccess::settingsSync(winC).syncNow();
    ASSERT_TRUE(waitUntil([&] {
        return ashdesk::MainWindowTestAccess::settingsSync(winC).syncedVersion(ashdesk::SettingsCategory::Basic) == 1 &&
               !ashdesk::MainWindowTestAccess::settingsSync(winC).isSyncing() &&
               !ashdesk::MainWindowTestAccess::deviceSync(winC).isSyncing() &&
               ashdesk::MainWindowTestAccess::settingsSync(winA).syncedVersion(ashdesk::SettingsCategory::Basic) == 1 &&
               !ashdesk::MainWindowTestAccess::settingsSync(winA).isSyncing() &&
               !ashdesk::MainWindowTestAccess::deviceSync(winA).isSyncing();
    }));

    // Device C goes offline and modifies theme=2 + adds a device group
    control<QComboBox>(winC, "theme")->setCurrentIndex(2);
    ashdesk::MainWindowTestAccess::deviceBook(winC).addGroup(QStringLiteral("OfflineGroup"));
    ashdesk::MainWindowTestAccess::settingsSync(winC).notifyLocalOptionsChanged();

    // Device A removes LostLaptop (dev-B), hitting one 409 stale_cursor before atomic rotate-cfg-key succeeds at epoch=2
    control<QPushButton>(winA, "nav4")->click();
    ashdesk::MainWindowTestAccess::accountPage(winA)->refreshSignedInDevices();
    ASSERT_TRUE(waitUntil([&] {
        for (auto *btn : winA.findChildren<QPushButton *>()) {
            if (btn->text() == QStringLiteral("移除")) return true;
        }
        return false;
    }));
    srv.forceStaleCursorOnce = true;
    srv.callLog.clear();
    for (auto *btn : winA.findChildren<QPushButton *>()) {
        if (btn->text() == QStringLiteral("移除")) {
            btn->click();
            break;
        }
    }
    ASSERT_TRUE(waitUntil([&] {
        return srv.cfgKeyEpoch == 2 && srv.rotateCalls >= 2 &&
               ashdesk::MainWindowTestAccess::accountPage(winA)->currentSession()->cfgKeyEpoch == 2;
    }));

    // Verify M1: syncFull (since_seq=0) + settings GET ran BEFORE rotate-cfg-key!
    const qsizetype rotIdx = srv.callLog.indexOf(QStringLiteral("POST /api/v1/sync/rotate-cfg-key"));
    const qsizetype devFullIdx = srv.callLog.indexOf(QStringLiteral("GET /api/v1/sync/devices?since_seq=0&limit=256"));
    EXPECT_GE(devFullIdx, 0);
    EXPECT_GT(rotIdx, devFullIdx);

    // Verify DS-X03-01 banner displayed on Device A & old K_cfg (epoch=1) cannot decrypt new epoch=2 ciphertext!
    EXPECT_TRUE(control<QFrame>(winA, "accountRemovedSecretsHintBanner")->isVisible());
    EXPECT_TRUE(control<QLabel>(winA, "accountRemovedSecretsHintText")->text().contains(QStringLiteral("LostLaptop")));
    QJsonObject oldDecode;
    EXPECT_EQ(ashdesk::SettingsSyncCodec::openPayload(srv.basicSlot.ciphertext, srv.accountId,
                                                      ashdesk::SettingsCategory::Basic, kCfg1, 2, 1, oldDecode),
              ashdesk::SettingsParseStatus::DecryptFailed);

    // Verify Device B's revoked token gets 401
    {
        ashdesk::AccountClient revokedClient;
        revokedClient.setBaseUrl(srv.baseUrl());
        revokedClient.setTokens(srv.revokedToken, QStringLiteral("refB"));
        ashdesk::AccountApiStatus revStatus;
        bool doneRev = false;
        revokedClient.getSyncSettings(ashdesk::SettingsCategory::Basic,
                                      [&](const ashdesk::SyncSettingResult &r) {
                                          revStatus = r.status;
                                          doneRev = true;
                                      });
        ASSERT_TRUE(waitUntil([&] { return doneRev; }));
        EXPECT_EQ(revStatus.httpStatus, 401);
        EXPECT_EQ(revStatus.errorCode, QStringLiteral("device_revoked"));
    }

    // Device C reconnects: unwraps epoch=2 via cfgWrapKey, keeps theme=2 + OfflineGroup via cross-epoch merge!
    ashdesk::MainWindowTestAccess::deviceSync(winC).syncNow();
    ashdesk::MainWindowTestAccess::settingsSync(winC).syncNow();
    ASSERT_TRUE(waitUntil([&] {
        return srv.basicSlot.version == 2 &&
               ashdesk::MainWindowTestAccess::deviceBook(winC).groups().contains(QStringLiteral("OfflineGroup"));
    }));
    EXPECT_EQ(control<QComboBox>(winC, "theme")->currentIndex(), 2);

    // D1-03 original 16-char recovery code STILL unlocks K_sec!
    const auto openedSec =
        ashdesk::openSecretsEnvelope(*recEntropy, secRecEnv, srv.accountId, 1, ashdesk::kSecEnvelopeSlotRecovery);
    ASSERT_TRUE(openedSec.has_value());
    EXPECT_EQ(*openedSec, kSec);

    winA.close();
    winC.close();
}

int main(int argc, char **argv) {
    if (argc > 1 && std::strcmp(argv[1], "--process-fixture") == 0) {
        std::puts("ready");
        std::fflush(stdout);
        char command[16]{};
        if (!std::fgets(command, sizeof command, stdin) || std::strcmp(command, "stop\n") != 0) return 2;
        std::puts("clean exit");
        return 0;
    }
    if (argc > 1 && std::strcmp(argv[1], "--process-failure") == 0) {
        std::fputs("fixture failed\n", stderr);
        return 23;
    }
    ::testing::InitGoogleTest(&argc, argv);
    if (::testing::GTEST_FLAG(list_tests)) return RUN_ALL_TESTS();
    // 开发机上装着真的系统服务 AshDeskSvc：不改名的话，测试里的窗口一转事件循环就接到它的界面管道上，
    // 之后点的吊销、信任、设固定密码都会发给真的主机。设置里自己写了 serviceName 的用例（扮服务的那两个）不受影响
    qputenv("ASHDESK_SERVICE_NAME", "AshDeskSvcUiTests");
    QApplication application(argc, argv);
    QApplication::setStyle("Fusion");
    return RUN_ALL_TESTS();
}
