#pragma once

#include "account_client.h"
#include "account_page.h"
#include "account_session_store.h"
#include "audio_devices.h"
#include "config_import_dialog.h"
#include "connection_history.h"
#include "controls.h"
#include "core_process.h"
#include "credential_vault.h"
#include "desktop_options.h"
#include "device_book.h"
#include "device_collection_view.h"
#include "device_dialogs.h"
#include "device_sync.h"
#include "driver_install.h"
#include "install_dialog.h"
#include "lan_discovery_controller.h"
#include "manage_groups_dialog.h"
#include "probe_controller.h"
#include "secrets_passphrase_dialogs.h"
#include "secrets_sync.h"
#include "settings_sync.h"
#include "sync_conflict_dialog.h"
#include "sync_coordinator.h"
#include "update_controller.h"
#include "wake_controller.h"
#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QIcon>
#include <QMainWindow>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

class QAbstractButton;
class QAction;
class QBoxLayout;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QMenu;
class QProcess;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QSystemTrayIcon;
class QVBoxLayout;

namespace ashdesk {

class GlassPanel;
class GlassSurface;
class PairingDialog;
class QrCodeWidget;
struct InstallerUiTestAccess;
struct MainWindowTestAccess;

// 「取消」以后等客户端核心自己退出多久，过了就强行终止（fail-closed：不能界面上取消了，核心还在后台接着连）。
// 核心在 --ui-control 下每 100 ms 看一次 stdin，看到 stop 或 stdin 关了就关窗口收尾，好好的客户端 1 s 内就退了；
// 留 3 倍，机器忙、收尾慢一点的不至于被误杀
constexpr std::chrono::milliseconds kCancelGrace{3000};

class MainWindow final : public QMainWindow {
    Q_OBJECT
    friend struct InstallerUiTestAccess;
    friend struct MainWindowTestAccess;
public:
    // dataDirectory：核心的数据目录（设备表、二次验证密钥；界面在它的 logs 子目录里放核心日志），默认和核心的 adp_store_path 一致
    // （Windows %LOCALAPPDATA%\AshDesk、macOS ~/Library/Application Support/AshDesk）；coreDirectory 默认见 main_window.cpp 的 defaultCoreDirectory
    explicit MainWindow(QSettings &settings, const QString &coreDirectory = {}, const QString &dataDirectory = {},
                        QWidget *parent = nullptr);
    ~MainWindow() override;
    bool isNarrowWindow() const { return narrowWindow_; }
    void message(const QString &text);
    // 程序一打开就调：号码连接开着时让本机上线，主页马上有号码和密码（RustDesk、ToDesk 都是打开就有）。
    // 主机归系统服务管时接上服务的那一个，不另起；关了“允许用本机号码连接”就什么都不做
    void goOnline();
    // goOnline 之后调：从安装包或绿色包第一次打开、系统服务还没装时问一次要不要装（关掉远程桌面以后、锁屏、登录界面、
    // 重启后没人登录都能连，靠的是它）。只问一次，以后在高级设置 → 安全 → 系统服务里装卸
    void offerService();
    bool offerConfigPatch(const ServerConfigPatch &patch, bool fromServicePreset = false);
    void setRemoteControlAllowed(bool allowed);
    int activeClientCount() const;
public slots:
    void restoreFromTray();

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool event(QEvent *event) override;
    void changeEvent(QEvent *event) override;
    // 浮层开着时按 Esc：连接中的等于点「取消」，输入密码、连接失败的等于点「取消」「关闭」
    void keyPressEvent(QKeyEvent *event) override;
    // 浮层开着时 Tab 只在露着的那一张里转
    bool focusNextPrevChild(bool next) override;
    // 主页的地址栏：离开时校验，点进空框或按 Alt+↓ 打开历史，Esc 收起
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // 基础设置、高级设置左边子导航的各栏，顺序同设计稿
    enum class BasicSection { Quality, Audio, Appearance, Shortcuts, About };
    enum class AdvancedSection { Network, Transport, PortForwarding, Security, Permissions, ConnectionHistory, Diagnostics };

    QWidget *buildHome();
    QWidget *buildDevices();
    QWidget *buildBasicSettings();
    QWidget *buildAdvancedSettings();
    QWidget *buildAccount();
    // 两页设置共用的架子：标题、左边子导航（sections：栏名和图标）、右边内容面板、页脚。返回每一栏放控件的那一列；
    // prefix 是控件名的前缀（<prefix>Nav0…、<prefix>Stack）
    QList<QVBoxLayout *> buildSettingsPage(QWidget *page, const QString &title, const QString &navigationName,
                                           const QString &prefix, const QList<QPair<QString, QString>> &sections);
    void openBasicSection(BasicSection section);
    void openAdvancedSection(AdvancedSection section);
    void buildAboutSection(QVBoxLayout *about);
    QString updaterProgram() const;
    void syncUpdateUi();
    void onUpdateStagedReady();
    void onUpdateActionTriggered();
    QStringList activeUpdateSessions() const;
    void showUpdateConflictSheet(const QStringList &sessions);
    void showUpdateVerifyAlert(const QString &detail);
    void triggerApplyUpdate(bool disconnectSessions);
    void checkDeferredUpdateOnSessionEnd();
    void checkPostUpdateStatus();
    void showPostUpdateToast(const QString &version);
    void hidePostUpdateToast();
    void showLanToast(const QString &text);
    void hideLanToast();
    void repositionFloatingUpdateWidgets();
    void openExternalUrl(const QUrl &url);
    void buildShortcutsSection(QVBoxLayout *shortcuts);
    void refreshShortcutsUi();
    void refreshVirtualDisplayNote();
    void updateScreenSourceUi();
    void showDriverFailureWhy(int code, const QDateTime &when);
    void restartAsAdministrator();
    static QString driverInstallLogPath();
    void attemptShortcutUpdate(const QString &id, const QString &spec);
    void applyShortcutChange(bool clientChanged, bool hostChanged);
    void syncHotkeysToHost();
    void buildPortForwardingSection(QVBoxLayout *forwarding);
    void addClientForwardRow(const ForwardRule &rule = {}, bool focusLocal = false);
    void removeClientForwardRow(QWidget *container);
    void reindexClientForwardRows();
    void updateClientForwardButtons();
    void revalidateClientForwarding(bool saveChanges);
    void addAllowForwardRow(const QString &target = {}, bool focusInput = false);
    void removeAllowForwardRow(QWidget *container);
    void reindexAllowForwardRows();
    void updateAllowForwardState();
    void revalidateAllowForwarding(bool syncHost);
    void addWhitelistRow(const QString &rule = {}, bool focusInput = false);
    void removeWhitelistRow(QWidget *container);
    void reindexWhitelistRows();
    void updateWhitelistState();
    void revalidateWhitelist(bool syncHost);
    void syncWhitelistToHost();
    void finishWhitelistSync();
    void queryHostWhitelist();
    bool isSecuritySectionVisible() const;
    bool isHistorySectionVisible() const;
    void applyQueriedWhitelist(bool on, const QStringList &rules);
    void buildTray();
    void updateTray();
    void updateTraySessionDuration();
    void copyDeviceCode();
    void copyCodeAndPassword();
    void bindSettings();
    void saveOptions();
    // 被控端设置（主机的启动参数）变了就让它生效：界面自己起的主机重启（会话里先问），接着的是系统服务的主机时
    // 只提示要重装服务（stop 只会断开界面，再起就是第二个主机抢端口）。参数没变什么都不做
    void syncHostSettings();
    void applyTheme();
    void showPage(int index);
    // 主页远程控制卡片（设计稿 MainConnectInput.dc.html）。「连接」在没装核心、正在连、地址栏空着或报着错时不能点
    void updateConnectState();
    // 照 validateConnectInput 校验地址栏，不对就把框标红、下面写原因；返回能不能连
    bool checkAddressInput();
    // 点「连接」或在地址栏回车：先校验，这次的「仅查看」取卡片上的开关
    void submitAddress();
    // 地址栏下面（放不下就上面）最近连过的 5 台：点一行只填进地址栏，不连
    void openHistoryPopup();
    void closeHistoryPopup();
    // 地址栏有焦点或历史开着时才在 qApp 上看鼠标按在哪：按在这两样外面就收起历史、让地址栏失焦（失焦时校验）。
    // 按钮都只接受 Tab 焦点，侧栏、状态栏又不在页面的滚动区里，不这样的话点它们地址栏不会失焦
    void watchPresses();
    // 客户端核心这次用的选项：「仅查看」用这次连接定下的 sessionViewOnly_，别的同设置
    DesktopOptions effectiveClientOptions() const;
    QString effectiveLocalNumber() const;
    QString directIpBlockedMessage(const QString &host) const;
    // totp：主机要二次验证时用户填的动态码，空 = 不带
    void connectToAddress(const QString &address, const QString &totp = {}, bool skipBusyConfirm = false,
                          bool openInNewWindow = false);
    bool confirmConnectIfBusy(const QString &displayTarget, const QString &probeKey,
                              std::function<void()> onConfirmed, bool forceBusy = false);
    void connectToCrossServer(const NumberTarget &target, const QString &totp = {}, bool allowUnkeyed = false,
                              bool openInNewWindow = false);
    // 按号码连（号码连接设计 N3 / N4）。target 里没有密码：先不带密码试一次，对方信任过这台设备就直接连上；
    // 核心说要密码（error=30）或对方不再信任这台设备（29），clientFinished 里问到密码再带着它来一次
    void connectToNumber(const NumberTarget &target, const QString &totp = {}, bool openInNewWindow = false);
    void connectDirect(const Endpoint &endpoint, const QString &password, const QString &totp = {},
                       bool openInNewWindow = false);
    // 照这次的连法（按号码、按地址按号码认、按地址用共享密钥）再连同一个目标：问到了密码、动态码，或点了「重试」。
    // 密码框问的是另一路连接（slotRetry_）时连它
    void connectAgain(const QString &password, const QString &totp);
    // 要密码的原因是「要密码」「不再信任」、这一轮还没试过存着的固定密码：带上它再连一次，不弹框，返回 true。
    // 试过了还是要密码：记下「存的不对了」，密码框里照这个说
    bool retryWithSavedPassword(PasswordReason asked, const QString &targetKey);
    void clearSlotRetry();
    bool canReplaceEndedClient() const;
    bool hasConnectingClient() const;
    QString canonicalSessionTargetKey(const QString &raw) const;
    // 连着这台的会话窗口切到前面；relayed 给了就报那个会话现在是不是走中转（UDP、TCP、WebSocket）
    bool focusExistingClient(const QString &targetKey, bool *relayed = nullptr);
    void registerSessionTarget(CoreProcess *source, const QString &resolvedTargetKey);
    QStringList withLocalHostOptions(QStringList arguments, bool numberConnection) const;
    void launchClient(const QStringList &arguments);
    // 遮罩里一次只露一张：连接中、输入密码、连接失败。遮罩没开就打开，记下焦点在哪
    void showSheet(GlassPanel *sheet);
    // 收起遮罩，焦点还回打开前的地方
    void closeOverlay();
    // 浮层头上写的目标：“最近”里起的别名或设备列表里的名字，没有就是空的
    QString pendingName() const;
    QString targetName(const QString &address) const;
    // 连接中浮层（设计稿 MainConnecting.dc.html）：客户端核心起来就打开，报了 stream、退出了或点了「取消」就关
    void buildConnecting();
    void openConnecting();
    // 照 clientPhase_ 摆各步：报到的这一步在转，它前面的都打勾（跳过的也算做完了），后面的还没到
    void showConnectingPhase();
    // 「取消」：关浮层、回主页、停客户端核心；它退出时不问密码、动态码，也不算连接失败
    void cancelConnecting();
    // 「输入密码」浮层（设计稿 MainPassword.dc.html）：核心没连上、问到密码或动态码就能再连时打开，reason 是那一句原因。
    // 要动态码时带着密码来的，密码留在框里（遮着），只补动态码；没带密码的（信任过的设备、共享密钥）只问动态码
    void buildPasswordSheet();
    void askPassword(PasswordReason reason);
    // 「连接」能不能点：要密码的框里是合格式的密码，要动态码的 6 格都填了
    void updatePasswordReady();
    void submitPassword();
    // 「连接失败」浮层（设计稿 MainConnectFailed.dc.html）：再问密码也没用时打开
    void buildFailureSheet();
    void showFailure(FailureReason reason);
    // 输入密码点「取消」、连接失败点「关闭」、按 Esc：收起浮层、清掉这次的密码和动态码，回主页，焦点放进地址栏
    void dismissSheet();
    // 清掉记着的密码、动态码，连同浮层上填着的
    void forgetCredentials();
    // 把这次连的地址记进“最近”
    void rememberPending();
    // “最近”里的一条拿去问在线状态时的写法：号码要带上信令服务器
    QString probeAddress(const QString &address) const;
    // 主页“本设备”卡片：主机报了号码就显示号码和连接密码，否则显示机器名和地址
    void showLocal();
    void startHost(Pairing pairing);
    // 接上系统服务的主机；接上了返回 true
    bool attachHost();
    HostStore hostStore() const;
    bool authenticationReady();
    bool totpReady();
    QString coreProgram(bool host) const;
    QString coreLog(const QString &name) const;
    void updateProcesses();
    void showStatus();
    // 侧栏最下面的连接状态该是哪一种
    RailStatus::State railState() const;
    struct ClientSlot {
        CoreProcess *process = nullptr;
        QStringList logLines;
        QString targetKey;
        QStringList targetAliases;
        QString peerKey;
        QString address;
        QString number;
        QString password;
        QString lastCode;
        QString phase;
        QString path;
        QString error;
        int errorCode = 0;
        bool numberTrial = false;
        bool streamed = false;
        bool ws = false;
        bool userCancelled = false;
        bool outgoingRecorded = false;
        quint64 outgoingSeq = 0;
        qint64 outgoingStartUtc = 0;
        // 没连上、要密码时照原样再连一次用：按地址按号码认的、跨服务器的目标（它的密码不留在这里），是不是开在新窗口
        Endpoint directEndpoint;
        NumberTarget crossTarget;
        bool openInNewWindow = false;
        // 密码框里勾了「记住」：连上（stream）时把这一路的密码存成这个目标的固定密码
        QString rememberKey;
    };
    struct ClientLaunchMeta {
        QString targetKey;
        QString peerKey;
        QString address;
        QString number;
        Endpoint directEndpoint;
        NumberTarget crossTarget;
        QString password;
        QString totp;
        bool numberTrial = false;
        bool openInNewWindow = false;
    };
    void launchClientWithMeta(QStringList arguments, const ClientLaunchMeta &meta);
    // 另一路连接（第一路的会话还开着时起的）没连上、要密码：和第一路一样先试存着的固定密码，不行就弹密码框问它
    void askPasswordForSlot(PasswordReason asked, ClientLaunchMeta target);
    void handleOpenPageRequest(const QString &page);
    void handleClientPrefMessage(const CoreMessage &message, const QString &peerKey);
    bool handleClientSwitchMessage(CoreProcess *sourceClient, const CoreMessage &message);
    void clientMessage(const CoreMessage &message);
    void extraClientMessage(ClientSlot *slot, const CoreMessage &message);
    void hostMessage(const CoreMessage &message);
    void clientFinished(int code);
    void extraClientFinished(ClientSlot *slot, int code);
    void hostFinished();
    void clearHostSession();
    void offerDriver(const QString &driver);
    void installDriver(const QString &driver);
    void driverInstalled(const QString &driver, int code);
    void installService();
    void uninstallService();
    void switchService(const QString &commandLine);
    void openServiceInstallSheet();
    void performServiceInstall();
    void launchServiceInstall();
    void performServiceUninstall();
    void serviceChanged(bool installing, int code);
    void showService();
    QString effectiveInstallDirectory() const;
    bool isInstalledAtCurrentDir(const QString &directory) const;
    void openInstallDialog();
    QString serviceDataDirectory() const;
    void stageServiceSecretsForElevation() const;
    void cleanStagedServiceSecrets() const;
    bool syncServiceSecretsIfInstalled();
    ServiceInspection inspectCurrentService() const;
    bool isServiceFromHere(const QString &commandLine) const;
    bool runServiceElevated(const ElevatedCommand &command, bool installing);
    void listSessionPermissions();
    // “信任这台设备”（号码连接设计 §4.5）：确认以后让主机把正连着的、用密码连进来的设备转成长期设备。
    // 发的是弹确认框那一刻那台的设备号（trust 设备号）：确认框开着时会话换了人，主机不会信任新来的那台
    void trustPeer();
    void showTrusted(const CoreMessage &trusted);
    // 高级设置 → 安全 → 固定密码那一行：设没设、几个控件能不能用
    void showFixed();
    void fixedReported(const CoreMessage &fixed);
    // 高级设置 → 安全 → 临时密码那两个开关：开不开、用过以后换不换，跟着主机报的 @ui temp 走
    void showTemp();
    void tempReported(const CoreMessage &temp);
    // V6-03 M1: 会话结束后锁定开关切换走实时管道下发并原地同步 appliedHostArgs_，不触发 syncHostSettings() 重启
    void toggleLockAfterSession(bool on);
    void lockOnEndReported(const CoreMessage &reply);
    void toggleAllowWakeOnLan(bool on);
    void wolHostReported(const CoreMessage &reply);
    // 端口映射（#13e）：开关走实时管道（port-map on|off），被控端存、报回 @ui portmap，开关照它摆
    void togglePortMap(bool on);
    bool sendPortMap();
    void portMapReported(const CoreMessage &reply);
    void updatePortMapUi();
    std::pair<QString, const char *> portMapStatus() const;
    void updateServerKeyState();
    void startWakeForKey(const QString &key);
    void openWakeFailedDialog(const QString &key);
    void acceptReported(const CoreMessage &reply);
    void updateAllowRemoteControl();
    void resetAcceptCapability();
    void chooseSaveDir(bool isVideo);
    void updateSaveDirLabels();
    // 临时密码关着、也没设固定密码时的一句提醒（别人只能用信任过的设备连进来）；不是这样时为空
    QString passwordsOffNotice() const;
    void showPairing(const CoreMessage &pairing);
    void openPairingDialog();
    void closePairingSheet();
    void startLanScan();
    void startClientPair(const Endpoint &endpoint, const QString &pairCode, const QString &totpCode);
    // 跑一次查完 / 改完就退出的主机核心命令：它报来的每行状态交给 report（可空），退出码交给 done（没跑起来是 -1）
    void runHostTool(const QStringList &arguments, const std::function<void(const CoreMessage &)> &report,
                     const std::function<void(int)> &done);
    // input 非空时核心一起来就把它当一行写进 stdin（口令这类不进命令行的）
    void runCoreTool(const QString &program, const QStringList &arguments, const std::function<void(const CoreMessage &)> &report,
                     const std::function<void(int)> &done, const QString &input = {});
    // 身份的加密导出、导入（docs/CrossDesk借鉴设计.md CD13）：用液态玻璃弹窗问口令，经 stdin 交给客户端核心做
    void openExportIdentity();
    void closeExportIdentity();
    void updateExportIdentityReady();
    void submitExportIdentity();
    void startImportIdentity();
    void openImportIdentity(const QString &file);
    void closeImportIdentity();
    void submitImportIdentity();
    void runIdentityTransfer(bool out, const QString &file, const QString &passphrase);
    // 6 个安全弹窗（UI-A4）：二次验证确认与二维码、设置/修改固定密码、清除固定密码确认、导出/导入身份
    void buildSecuritySheets();
    void openFixedPasswordSheet();
    void closeFixedPasswordSheet();
    void updateFixedPasswordSheet();
    void submitFixedPassword();
    void openClearFixedSheet();
    void startTotpSetup();
    void cancelTotpKey();
    void finishTotpKey();
    void updateTotpButton();
    QString totpStorePath() const;
    bool isConnectionSheetVisible() const;
    QStringList collectViewportProbeTargets() const;
    void syncProbeTargets(bool forceProbeNew = false);
    void updatePresencePolling();
    void onProbeTargetsUpdated(const QStringList &addrs);
    void persistLastSeenIfNeeded(bool forceImmediate);
    static DeviceCollectionView::OnlineState toViewOnlineState(ProbeController::PresenceState state);
    // 已配对设备：主机在跑（自己起的或接着系统服务的）时设备表在它手里，列表、吊销、改权限都经控制管道问它
    // （devices / revoke / device-perm）；没在跑时另起一个查完 / 改完就退出的主机核心
    void refreshPaired();
    void showPaired(const QList<CoreMessage> &devices);
    void refreshPairedTrustStates();
    void openTrustPeriodDialog(const QString &id, const QString &name, qint64 expiresUnix, bool skipTotp);
    void saveFavoriteDevice(const QString &name, const QString &rawAddress);
    void refreshDeviceViews();
    void updateLanDiscoveryState();
    const LanDevice *findLanDeviceByKey(const QString &key) const;
    QList<DeviceCollectionView::DeviceItem> buildLanCollectionItems(const QString &searchQuery) const;
    QList<DeviceCollectionView::DeviceItem> buildCollectionItems(const QList<DeviceRecord> &records, bool showTrustLine) const;
    QString currentHomeEmptyMessage() const;
    QString currentDevicesEmptyMessage() const;
    void setDeviceViewMode(int viewMode);
    void updateGroupFilterButton();
    void openManageGroupsDialog();
    void openRowMoreMenu(const QString &key, const QPoint &globalPos, QWidget *anchorButton);
    void openRowContextMenu(DeviceCollectionView *view, const QString &key, const QPoint &globalPos, bool canConnect);
    DeviceRowMenuOptions rowMenuOptions(const DeviceRecord &record) const;
    void promptRenameAndGroup(const QString &key);
    void promptCustomLabel(const QString &key);
    void openRenameSheet(const QString &key, RenameDeviceSheet::Purpose purpose);
    void promptUnpairDevice(const QString &key);
    void promptRemoveDevice(const QString &key);
    // 不带配对的一条从设备簿里删掉：先让核心忘掉它的唤醒凭据，成功了才删，失败就留着并提示
    void removeUnpairedDevice(const QString &key, const QString &doneMessage);
    void forgetRecentDevice(const QString &key);
    void copyDeviceId(const QString &key);
    // route：这一次连接用的线路（右键「通过中转连接」）；不给就按首页的线路选择（不是首页时自动）
    void connectToRecordKey(const QString &key, bool fromHome, bool openInNewWindow = false,
                            std::optional<RouteMode> route = std::nullopt);
    QString canonicalTargetKey(const QString &raw) const;
    void commitBitrateIfChanged();
    void updateQualityServiceNote();
    void refreshAudioOutputs();
    QString outgoingHistoryPath() const;
    QString incomingHistoryPath() const;
    QString currentOutgoingTargetName() const;
    QString currentOutgoingTargetId() const;
    void requestIncomingHistory(int offset = 0);
    void rebuildHistoryView(bool resetPage = true);
    void renderHistoryRows(bool resetPage);
    void exportHistoryToCsv();
    void openClearHistoryDialog();
    void confirmClearHistory();
    QString qualityPresetDescription(int preset) const;
    void applyResponsiveLayout();
    void setNarrowMode(bool narrow);
    void clampModalSheets();
    void openDevicePermissionsDialog(const QString &id, const QString &name, const QString &permsSpec);
    void openSessionPermissionsDialog();
    void refreshSessionPermDialog();
    // command：{"revoke", 设备号} 或 {"device-perm", 设备号, 权限} 或 {"device-trust", 设备号, 期限, skip}
    void changePaired(const QStringList &command, const QString &succeeded, const QString &failed);
    // 在跑的主机对 revoke / device-perm / device-trust 的答复
    void pairedChanged(const CoreMessage &result);
    void runNetdiag();
    void showDiagItem(const QString &item, bool ok, const QString &value);
    void setNetdiagVerdict(const QString &level, const QString &text);
    struct NetdiagInputs {
        int port = 44100;
        QString server;
        QString relay;
        QString serverKey;
        int proxyType = 0;
        QString proxyAddress;
        QString proxyUsername;
        bool proxyPasswordSaved = false;
        bool useWebSocket = false;
        bool disableUdp = false;
        bool allowInsecureTls = false;
        bool operator==(const NetdiagInputs &other) const {
            return port == other.port && server == other.server && relay == other.relay &&
                   serverKey == other.serverKey && proxyType == other.proxyType &&
                   proxyAddress == other.proxyAddress && proxyUsername == other.proxyUsername &&
                   proxyPasswordSaved == other.proxyPasswordSaved && useWebSocket == other.useWebSocket &&
                   disableUdp == other.disableUdp && allowInsecureTls == other.allowInsecureTls;
        }
        bool operator!=(const NetdiagInputs &other) const { return !(*this == other); }
    };
    NetdiagInputs currentNetdiagInputs() const;
    QString exportDiagnosticsTo(const QString &target, bool includeCrashDumps = false);
    void addDevice();
    QPushButton *iconButton(const QString &text, const QString &name, const char *role, const QString &symbol);
    void exportDiagnostics();
    void setupTotp();
    void showTotp(const QString &uri, const QString &pendingPath);

    void openImportConfigDialog();
    void applyImportedServerConfig(const ServerConfigPatch &patch, bool fromServicePreset, const QString &presetDigest);
    void dismissImportPresetDigest(const QString &presetDigest);
    void updateProxyUiState();
    void updateTransportNotes();
    void updateRouteLockState();
    void refreshProxySecretStatus();
    void commitProxyPassword(const QString &secret);
    void buildAccountSheets();
    void restoreAccountSession();
    void updateAccountRailBadge();
    void updateRememberPasswordState();
    void openAccountServerSettings();
    void openAccountChangePassword();
    void openAccountLogout();
    void performAccountLogout(bool clearSyncedSecrets, std::function<void()> onLocalCleared = {});
    void applyCloudProxySecretToCore(const QByteArray &secretUtf8, bool clearing);
    void applyCloudPskToCore(const QByteArray &pskRaw);
    void syncLocalPskFromCore(std::function<void()> onDone = {});
    void openSecretsSetupDialog(uint32_t currentEpoch = 0);
    void openSecretsUnlockDialog(const SecretsEnvelopeResponse &envelope, bool epochChanged,
                                 const QString &overrideNotice = {});
    void openSecretsRecoveryResetDialog();
    void openSecretsClearConfirmDialog();
    void openSecretsPskConflictDialog(const QByteArray &localPskRaw, const QByteArray &cloudPskRaw,
                                      uint64_t remoteVersion);
    void onAccountSessionEstablished(const AccountSessionData &session, bool keepSignedIn);
    void onAccountSessionCleared();
    void onAccountSyncOptionChanged(const QString &category, bool enabled);
    void openDeviceSyncConflictDialog();
    void openActiveSyncConflictDialog();
    void applySyncedDesktopOptions(const DesktopOptions &next);
    void applyCfgKeyUpgrade(const QByteArray &newKCfg, const QByteArray &newEnvelope, uint32_t newEpoch);
    void startKeyRotationTransaction(const QString &removedDeviceName, int attempt = 0);
    void pickAndExportDiagnostics(bool includeCrashDumps = false);

    QSettings &settings_;
    DesktopOptions options_;
    QString coreDirectory_;
    QString dataDirectory_;
    QString committedAccountServer_;
    std::unique_ptr<AccountSessionStore> accountSessionStore_;
    std::unique_ptr<CredentialVault> credentialVault_;
    AccountClient accountClient_;
    AccountPage *accountPage_ = nullptr;
    GlassPanel *accountChangePasswordSheet_ = nullptr;
    AccountChangePasswordDialog *accountChangePasswordDialog_ = nullptr;
    GlassPanel *accountLogoutSheet_ = nullptr;
    AccountLogoutDialog *accountLogoutDialog_ = nullptr;
    GlassPanel *accountServerChangeSheet_ = nullptr;
    QLabel *accountServerChangeBody_ = nullptr;
    QPushButton *accountServerChangeCancel_ = nullptr;
    QPushButton *accountServerChangeConfirm_ = nullptr;
    QString pendingAccountServer_;
    GlassPanel *diagnosticsDumpSheet_ = nullptr;
    QLabel *diagDumpBody_ = nullptr;
    QPushButton *diagDumpCancel_ = nullptr;
    QPushButton *diagDumpLogsOnly_ = nullptr;
    QPushButton *diagDumpLogout_ = nullptr;
    QPushButton *diagDumpContinue_ = nullptr;
    GlassPanel *syncConflictSheet_ = nullptr;
    SyncConflictDialog *syncConflictDialog_ = nullptr;
    GlassPanel *secretsSetupSheet_ = nullptr;
    SecretsSetupDialog *secretsSetupDialog_ = nullptr;
    GlassPanel *secretsUnlockSheet_ = nullptr;
    SecretsUnlockDialog *secretsUnlockDialog_ = nullptr;
    GlassPanel *secretsRecoverySheet_ = nullptr;
    SecretsRecoveryResetDialog *secretsRecoveryDialog_ = nullptr;
    GlassPanel *secretsClearSheet_ = nullptr;
    SecretsClearConfirmDialog *secretsClearDialog_ = nullptr;
    GlassPanel *secretsPskConflictSheet_ = nullptr;
    SecretsPskConflictDialog *secretsPskConflictDialog_ = nullptr;
    bool pendingEnableSecretsAfterUnlock_ = false;
    bool deviceConflictsDeferred_ = false;
    bool settingsConflictsDeferred_ = false;
    bool deferredHostSettingsSync_ = false;
    bool keyRotationInFlight_ = false;
    QString pendingRemovedDeviceName_;
    enum class ConflictDialogSource { None, Devices, Settings };
    ConflictDialogSource activeConflictSource_ = ConflictDialogSource::None;
    std::function<QString(const QString &suggestedName)> diagnosticsFilePicker_;
#ifdef ASHDESK_BUILD_TESTS
    inline static std::function<std::unique_ptr<ISessionKeystore>()> testKeystoreFactory_{};
    inline static std::function<std::unique_ptr<IVaultKeystore>()> testVaultKeystoreFactory_{};
#endif
    QString pendingAddress_;
    // 这次是按号码连的：号码（9 位数字）；按地址连时为空
    QString pendingNumber_;
    NumberTarget pendingCrossTarget_;
    NumberTarget pendingCrossConfirmTarget_;
    QString pendingCrossConfirmTotp_;
    bool pendingCrossConfirmOpenWindow_ = false;
    // 这次是按地址、按号码认连的（没存过共享密钥，CD10）：地址；别的连法时 host 为空
    Endpoint pendingDirect_;
    // 这次按号码连要给客户端核心的密码：核心起来以后写进它的 stdin（launched），随即清空
    QString pendingPassword_;
    // 同上，动态码：--totp - 让核心从 stdin 读码（先于密码），不进命令行
    QString pendingTotp_;
    // 旧会话停在终态卡片（@ui error=14）时，主窗口点新连接先经 stop() 优雅退出旧客户端，再带着这里的参数与密码重拉
    std::optional<QStringList> pendingClientLaunch_;
    QString pendingClientPassword_;
    QString pendingClientTotp_;
    QString pendingClientTargetKey_;
    // 这次连接带的密码（规整过的）、动态码。核心说要动态码时密码接着用，没连上点「重试」时密码也接着用；
    // 说密码不对、连上了、关掉浮层时清掉（forgetCredentials）
    QString lastPassword_, lastCode_;
    // 这次连接报过 stream（第一帧上了屏）：那以后核心退出不算没连上，不弹浮层（一次性密码断了线的 25 除外）
    bool streamed_ = false;
    bool inPasswordRetryFlow_ = false;
    // 密码框问的是另一路连接（第一路的会话还开着）：连谁；要动态码时还有刚才那个对了的密码。
    // 提交时照它再起一路，点「取消」、第一路自己要问密码时清掉
    std::optional<ClientLaunchMeta> slotRetry_;
    bool autoTriedSavedPassword_ = false;
    bool savedPasswordRejected_ = false;
    bool pendingRememberFixedPassword_ = false;
    QString pendingRememberTargetKey_;
    // 按号码连、没带密码的那次试连：核心报了阶段（对方认得这台设备）才算真的在连，那时才记进“最近”、在状态栏报阶段
    bool numberTrial_ = false;
    // 这次连接要不要只看画面（--no-input）：主页、“最近”列表发起时取卡片上的「仅查看」，设备列表发起时取设置里的
    // 「默认仅查看」；问到密码、验证码以后再连的那一次沿用它
    bool sessionViewOnly_;
    RouteMode sessionRoute_ = RouteMode::Auto;
    RouteMode activeRoute_ = RouteMode::Auto;
    bool routeLocked_ = false;
    // 地址栏下面正报着错：报着错时每改一个字都再校验一次，改对或删空就收起
    bool addressErrorShown_ = false;
    bool addressWarnShown_ = false;
    FailureReason lastFailureReason_ = FailureReason::Display;
    QString proxyDownAddr_;
    bool proxyAuthFailed_ = false;
    bool proxySecretPending_ = false;
    bool clientWs_ = false;
    // 点了「取消」、客户端核心还没退出
    bool userCancelled_ = false;
    // 主机核心报来的本机号码、当前的连接密码；主机停了就清空
    QString hostNumber_, hostPassword_;
    // 主机报的号码在信令服务器上登记上了没有（@ui number 的 online=）；刚起来、换了号码还没报 online= 时为空
    std::optional<bool> hostOnline_;
    // 允许远程控制（D-3）：只认主机报回来的 @ui accept on=0|1，严禁乐观假关
    bool hostAccepting_ = true;
    bool hostAcceptSupported_ = false;
    bool hostAcceptCapabilityTimedOut_ = false;
    bool acceptAckInFlight_ = false;
    bool lastAcceptCommandOn_ = true;
    std::optional<bool> offlinePendingAccept_;
    QTimer acceptProbeTimer_;
    QTimer acceptAckTimer_;
    bool importAfterHostStop_ = false;
    bool restartHostAfterImport_ = false;
    QString pendingImportFile_, pendingImportPassphrase_;
    QColor homeTextColor_{17, 24, 39}, homeMutedColor_{107, 114, 128};
    // 主机报的固定密码设没设（@ui fixed）；没报过（主机没在跑、没开连接密码）时为空
    std::optional<bool> hostFixed_;
    // 界面刚发了设置 / 清除固定密码，下一条 @ui fixed 是它的结果
    bool fixedAsked_ = false;
    // 主机报的临时密码开不开（@ui temp on=），没报过时为空；用过以后换不换（keep=1 不换）
    std::optional<bool> hostTempOn_;
    bool hostTempKeep_ = false;
    int hostTempLen_ = 8;
    // 界面刚发了改临时密码设置的命令，下一条 @ui temp 是它的结果
    bool tempAsked_ = false;
    // 正连着的、可以点“信任这台设备”的临时设备的设备号（phase 行 trust=1 时的 dev=）；空 = 现在没有可以信任的
    QString hostTrustDevice_;
    // 在跑的主机正在答复 devices：攒到 @ui devices 那一行再一起画
    QList<CoreMessage> pairedListing_;
    QList<CoreMessage> latestEnginePaired_;
    int permanentPairedCount_ = 0;
    QTimer pairedTrustTimer_;
    // 发给在跑的主机的 device-perm / device-trust 成了、没成各说什么（吊销走 revokeGuard_）
    QString pairedSucceeded_;
    QString pairedFailed_;
    DeviceBook deviceBook_;
    DeviceSyncEngine deviceSync_;
    SecretsSyncEngine secretsSync_;
    SettingsSyncEngine settingsSync_;
    std::unique_ptr<ISyncCoordinator> syncCoordinator_;
    PairedRevokeGuard *revokeGuard_ = nullptr;
    QSet<QString> revokingKeys_;
    ProbeController probeController_;
    WakeController wakeController_;
    bool hostWolPmOk_ = true;
    // 被控端最近一次报的端口映射（@ui portmap）；known = 这个主机报过。主机停了就清掉
    struct HostPortMap {
        bool known = false;
        bool on = false;
        QString state, ip, port, why;
    } hostPortMap_;
    // 用户的选择还没对上（options_.portMapPending）时，对这个被控端已经发过一次命令：在路上的旧报告不再招来补发
    bool portMapResent_ = false;
    // 接着的是旧版装的系统服务（主机参数里没有 --port-map-saved，或报了 error=unmanaged）：开关管不了它
    bool portMapUnmanaged_ = false;
    // 这次连接走中转，对方说开端口映射也许能直连（客户端 @ui path-hint）
    bool clientPortMapHint_ = false;
    QString connectingRecordKey_;
    bool windowFocused_ = true;
    bool pairedLoading_ = false;
    QElapsedTimer restoreGuardTimer_;
    QTimer restoreGuardPollTimer_;
    qint64 lastLastSeenSaveMs_ = 0;
    bool lastSeenSaveDirty_ = false;
    bool whitelistQueryPending_ = false;
    QStringList whitelistQueried_;
    bool hostWhitelistSynced_ = false;
    // 一轮同步里发出去的 whitelist add 还有几条没等到答复，等齐了才决定 apply 还是回显
    int whitelistAddsPending_ = 0;
    bool whitelistAddFailed_ = false;
    QString whitelistApplyCommand_;
    CoreProcess client_, host_;
    QList<ClientSlot *> extraClients_;
    ClientSlot *connectingSlot_ = nullptr;
    QString primaryClientTargetKey_;
    QStringList primaryClientTargetAliases_;
    quint64 nextExtraClientId_ = 0;
    // 两个核心最近的输出，打诊断包时用（appendUiLog）；核心重新启动时清空
    QStringList clientLogLines_, hostLogLines_;
    // 核心最近一次报来的状态（@ui 行）；对应的核心退出或重新启动时清空
    QString clientPhase_, clientPath_, clientError_;
    int clientErrorCode_ = 0;
    // 报 error=23（试得太频繁）时要等几秒
    int clientErrorWait_ = 0;
    // 客户端核心上一次的退出码，重新启动时归零：不是 0 时状态栏留着它退出的原因
    int clientExit_ = 0;
    QString hostPhase_, hostPeer_, hostPeerName_, hostSessionType_;
    // 主机 stats 里的线路（direct / relay / tcp）；hostPeerDirect_：手里的 hostPeer_ 是在直连时拿到的（中转时它是服务器的地址，
    // TCP 中转时是本机回环上的隧道口）；hostPeerAwaitPath_：hostPeer_ 是本界面看着发来、当时还不知道线路的，之后头一条 stats 的线路定它是不是直连的
    QString hostPath_;
    bool hostPeerDirect_ = false;
    bool hostPeerAwaitPath_ = false;
    QString pendingSwitchId_;
    QPointer<CoreProcess> pendingSwitchClient_;
    bool switchPrepared_ = false;
    bool hostPaused_ = false;
    quint64 hostDurationSec_ = 0;
    // 会话开始时设备有的权限，和此刻还有效的（主机这边会话中收回的不在其中）
    QStringList hostGranted_, hostPerms_;
    // 主机核心正在停止、停下后要带着这种配对窗口重新启动
    std::optional<Pairing> hostRestart_;
    // 最近一次启动主机核心带的配对窗口：补装虚拟屏驱动后照原样再启动
    Pairing hostPairing_ = Pairing::None;
    // 正在运行的主机是按哪些参数起的（hostArguments，不含 --log）；接着系统服务时是接上那会儿的设置算出来的
    QStringList appliedHostArgs_;
    // 这次主机运行里已经问过要不要装的驱动；这次界面运行里装成功过的驱动（用法见 offerDriver）
    QStringList offeredDrivers_, installedDrivers_;
    bool returnToPairingAfterPerm_ = false;
    bool pairingSucceededThisOpen_ = false;
    QPointer<CoreProcess> lanScanTool_;
    QPointer<CoreProcess> pairTool_;
    // 装了系统服务时主机归服务管（A2）：host_ 接到服务的管道上。没接上时每 2 s 试一次；
    // serviceAgent_ 是服务报的代理进程号，"0" = 服务正在（重新）拉起它
    QString serviceName_, serviceAgent_;
    QTimer serviceTimer_;
    // 装卸系统服务的提权脚本正在跑；装之前先停自己起的主机（占着端口和号码），停下后接着装
    bool serviceBusy_ = false, serviceUninstalling_ = false, serviceAfterStop_ = false, onlineAfterService_ = false;
    bool pendingHostTotpReset_ = false;
    QString serviceError_;
    QLabel *serviceChip_ = nullptr;
    QPushButton *servicePrimaryBtn_ = nullptr;
    QPushButton *serviceUninstallBtn_ = nullptr;
    QFrame *serviceNote_ = nullptr;
    IconView *serviceNoteIcon_ = nullptr;
    QLabel *serviceNoteText_ = nullptr;
    QPushButton *installToMachineBtn_ = nullptr;
    GlassPanel *installSheet_ = nullptr;
    InstallDialog *installDialog_ = nullptr;
    GlassPanel *serviceInstallSheet_ = nullptr;
    QLabel *serviceInstallBody_ = nullptr;
    IconView *serviceInstallInfoIcon_ = nullptr;
    QPushButton *cancelServiceInstall_ = nullptr;
    GlassPanel *serviceUninstallSheet_ = nullptr;
    QPushButton *cancelServiceUninstall_ = nullptr;
    GlassPanel *serviceSwitchSheet_ = nullptr;
    QLabel *serviceSwitchBody_ = nullptr;
    QPushButton *cancelServiceSwitch_ = nullptr;
#ifdef ASHDESK_BUILD_TESTS
    QString serviceInstallDirOverride_;
    std::function<bool(const QString &)> installedChecker_;
    std::function<ServiceInspection(const QString &)> serviceInspector_;
    std::function<bool(const ElevatedCommand &, bool, const std::function<void(int)> &)> serviceElevatedRunner_;
    std::function<bool(const ElevatedCommand &, const std::function<void(int)> &)> serviceSecretsSyncRunner_;
    std::function<void(const QUrl &)> externalUrlOpener_;
    std::function<bool(const QString &, const QStringList &, bool)> updateApplyLauncher_;
#endif
    bool netdiagRunning_ = false;
    bool netdiagCompleted_ = false;
    NetdiagInputs lastNetdiagInputs_;
    QStringList netdiagReported_;
    QHash<QString, bool> netdiagReportedOk_;
    QStringList netdiagSummary_;
    bool closing_ = false;
    // 主机核心在跑时关窗口是收进托盘；托盘菜单的“退出”才走确认退出
    bool inTray_ = false;
    bool exiting_ = false;
    bool trayControlled_ = false;
    QSystemTrayIcon *tray_ = nullptr;
    QAction *trayHeader_ = nullptr;
    IconView *trayHeaderBrand_ = nullptr;
    HostStatusDot *trayHeaderDot_ = nullptr;
    QLabel *trayHostStateLabel_ = nullptr;
    QAction *trayCopy_ = nullptr;
    QAction *traySessionSep_ = nullptr;
    QAction *traySessionHeader_ = nullptr;
    HostStatusDot *traySessionDot_ = nullptr;
    QLabel *traySessionLabel_ = nullptr;
    QAction *trayViewSession_ = nullptr;
    QAction *trayDisconnect_ = nullptr;
    QAction *trayTrust_ = nullptr;
    QMenu *trayPermissions_ = nullptr;
    QAction *trayAllowRemote_ = nullptr;
    QAction *trayUpdate_ = nullptr;
    QTimer trayDurationTimer_;
    QElapsedTimer hostSessionClock_;
    QElapsedTimer lastTrayClick_;
    QString lastTrayTooltip_;
    int appearance_ = -1;
    GlassSurface *surface_ = nullptr;
    GlassPanel *status_ = nullptr;
    IconView *logo_ = nullptr;
    IconView *addressErrorIcon_ = nullptr;
    QObject *pressWatcher_ = nullptr;
    QList<QPair<QPointer<QAbstractButton>, QString>> icons_;
    QList<NavButton *> navigation_;
    RailStatus *railStatus_ = nullptr;
    QStackedWidget *pages_ = nullptr;
    QStackedWidget *advStack_ = nullptr;
    // 主页的两张卡片、两页设置的子导航和内容面板：窗口窄了改成上下排（resizeEvent），子导航那时不再定宽
    bool narrowWindow_ = false;
    bool compactSettings_ = false;
    QBoxLayout *homeTop_ = nullptr;
    struct SettingsSubnavEntry {
        QBoxLayout *wrap = nullptr;
        GlassPanel *subnav = nullptr;
        QWidget *body = nullptr;
        FlowLayout *flow = nullptr;
        QList<NavButton *> buttons;
    };
    QList<SettingsSubnavEntry> settingsWraps_;
    QLineEdit *address_ = nullptr;
    QLineEdit *keyFile_ = nullptr;
    QLineEdit *rendezvous_ = nullptr;
    QLineEdit *relayServer_ = nullptr;
    QLineEdit *serverKey_ = nullptr;
    QLineEdit *accountServer_ = nullptr;
    QFrame *serverKeyMissingNote_ = nullptr;
    IconView *serverKeyMissingIcon_ = nullptr;
    QFrame *serverKeyErrorNote_ = nullptr;
    IconView *serverKeyErrorIcon_ = nullptr;
    bool serverKeyWrong_ = false;
    QButtonGroup *proxyTypeGroup_ = nullptr;
    QBoxLayout *proxyTypeRow_ = nullptr;
    QLineEdit *proxyAddressEdit_ = nullptr;
    QFrame *proxyDownNote_ = nullptr;
    IconView *proxyDownIcon_ = nullptr;
    QLabel *proxyDownNoteText_ = nullptr;
    QLineEdit *proxyUserEdit_ = nullptr;
    QLineEdit *proxyPassEdit_ = nullptr;
    QPushButton *proxyPassClear_ = nullptr;
    QFrame *proxyAuthNote_ = nullptr;
    IconView *proxyAuthIcon_ = nullptr;
    QLabel *proxyAuthNoteText_ = nullptr;
    QButtonGroup *routeGroup_ = nullptr;
    QPushButton *routeAuto_ = nullptr;
    QPushButton *routeDirect_ = nullptr;
    QPushButton *routeRelay_ = nullptr;
    QCheckBox *wsSwitch_ = nullptr;
    QCheckBox *disableUdpSwitch_ = nullptr;
    QFrame *tcpOnlyNote_ = nullptr;
    IconView *tcpOnlyNoteIcon_ = nullptr;
    QLabel *tcpOnlyNoteText_ = nullptr;
    QCheckBox *insecureTlsSwitch_ = nullptr;
    QFrame *insecureTlsNote_ = nullptr;
    IconView *insecureTlsNoteIcon_ = nullptr;
    QLabel *insecureTlsNoteText_ = nullptr;
    QCheckBox *lanDiscSwitch_ = nullptr;
    struct ShortcutUiRow {
        QString id;
        bool host = false;
        bool keep = false;
        QLabel *busy = nullptr;
        QPushButton *reset = nullptr;
        ShortcutCaptureButton *button = nullptr;
        QPushButton *clear = nullptr;
        QWidget *errRow = nullptr;
        QLabel *errText = nullptr;
        QPushButton *take = nullptr;
        QString pendingSpec;
        QStringList pendingConflicts;
    };
    QList<ShortcutUiRow> shortcutRows_;
    QSet<QString> hostBusyKeys_;
    QPushButton *keysResetAll_ = nullptr;
    enum class ScreenSourceState {
        Real,
        Virtual,
        Offline,
        NeedDriver,
        Installing,
        InstallFailed,
        InstallReady,
        NeedAdmin,
        NeedReboot,
        Waiting,
    };
    ScreenSourceState screenSourceState_ = ScreenSourceState::Real;
    int lastDriverFailCode_ = 0;
    QDateTime lastDriverFailTime_;
    QLabel *sourceChip_ = nullptr;
    QFrame *sourceBanner_ = nullptr;
    IconView *sourceBannerIcon_ = nullptr;
    QLabel *sourceBannerText_ = nullptr;
    QPushButton *sourceInstallBtn_ = nullptr;
    QPushButton *sourceRetryBtn_ = nullptr;
    QPushButton *sourceWhyBtn_ = nullptr;
    QPushButton *sourceRestartAdminBtn_ = nullptr;
    GlassPanel *driverWhySheet_ = nullptr;
    QLabel *driverWhyBody_ = nullptr;
    QPushButton *copyDriverLogPath_ = nullptr;
    QPushButton *openDriverLog_ = nullptr;
    QPushButton *closeDriverWhy_ = nullptr;
    QLabel *virtualDisplayNote_ = nullptr;
    struct ClientForwardRow {
        QWidget *container = nullptr;
        QLineEdit *local = nullptr;
        IconView *arrow = nullptr;
        QLineEdit *target = nullptr;
        QPushButton *remove = nullptr;
        QLabel *error = nullptr;
        bool localTouched = false;
        bool targetTouched = false;
        bool hasError = false;
    };
    struct AllowForwardRow {
        QWidget *container = nullptr;
        QLineEdit *target = nullptr;
        QPushButton *remove = nullptr;
        QLabel *error = nullptr;
        bool touched = false;
        bool hasError = false;
    };
    struct WhitelistRow {
        QWidget *container = nullptr;
        QLineEdit *source = nullptr;
        QPushButton *remove = nullptr;
        QLabel *error = nullptr;
        bool touched = false;
        bool hasError = false;
    };
    QVBoxLayout *clientRulesLayout_ = nullptr;
    QPushButton *addForwardRule_ = nullptr;
    QLineEdit *socks5Edit_ = nullptr;
    QLabel *socks5Error_ = nullptr;
    bool socks5Touched_ = false;
    bool socks5HasError_ = false;
    QVBoxLayout *allowRulesLayout_ = nullptr;
    QLabel *allowEmptyLabel_ = nullptr;
    QPushButton *addAllowTarget_ = nullptr;
    QList<ClientForwardRow> clientForwardRows_;
    QList<AllowForwardRow> allowForwardRows_;
    QCheckBox *whitelistToggle_ = nullptr;
    QWidget *whitelistSection_ = nullptr;
    QFrame *whitelistEmptyBanner_ = nullptr;
    IconView *whitelistEmptyIcon_ = nullptr;
    QLabel *whitelistEmptyNote_ = nullptr;
    QVBoxLayout *whitelistRulesLayout_ = nullptr;
    QPushButton *addWhitelistRule_ = nullptr;
    QList<WhitelistRow> whitelistRows_;
    // 当前正在进行的客户端会话传给 adrd_client 的转发 / SOCKS5 端口：设置页试探 127.0.0.1 占用时豁免它们，
    // 收到 @ui fwd ok=0 或 clientFinished 时清空
    QSet<quint16> activeClientForwardPorts_;
    QString activePeerKey_;
    QColor forwardTextColor_, forwardMutedColor_;
    QComboBox *theme_ = nullptr;
    QComboBox *material_ = nullptr;
    QComboBox *language_ = nullptr;
    QButtonGroup *credGroup_ = nullptr;
    QPushButton *credStored_ = nullptr;
    QPushButton *credFile_ = nullptr;
    QPushButton *browseKey_ = nullptr;
    QWidget *serviceSection_ = nullptr;
    QVBoxLayout *serviceLayout_ = nullptr;
    QVBoxLayout *passwordGroupLayout_ = nullptr;
    QComboBox *totp_ = nullptr;
    QComboBox *confirm_ = nullptr;
    QComboBox *reconfirm_ = nullptr;
    QSpinBox *port_ = nullptr;
    QWidget *qualityHostGroup_ = nullptr;
    QWidget *qualityClientGroup_ = nullptr;
    QButtonGroup *fpsGroup_ = nullptr;
    QLineEdit *fpsCustomInput_ = nullptr;
    QLabel *fpsError_ = nullptr;
    QSlider *bitrateSlider_ = nullptr;
    QLabel *bitrateValue_ = nullptr;
    int lastSyncedBitrate_ = 30;
    QFrame *qualityServiceNote_ = nullptr;
    IconView *qualityServiceIcon_ = nullptr;
    QLabel *qualityPlainNote_ = nullptr;
    QButtonGroup *qualityPresetGroup_ = nullptr;
    QBoxLayout *qualityPresetRow_ = nullptr;
    QLabel *qualityPresetNote_ = nullptr;
    QCheckBox *reduceTransparency_ = nullptr;
    QCheckBox *reduceMotion_ = nullptr;
    QWidget *audioHostGroup_ = nullptr;
    QWidget *audioClientGroup_ = nullptr;
    QCheckBox *audio_ = nullptr;
    QCheckBox *microphone_ = nullptr;
    QComboBox *audioOutput_ = nullptr;
    QCheckBox *clipboard_ = nullptr;
    QCheckBox *files_ = nullptr;
    QCheckBox *allowCurtain_ = nullptr;
    QCheckBox *allowForceVirtual_ = nullptr;
    QCheckBox *viewOnly_ = nullptr;
    QCheckBox *metered_ = nullptr;
    QLabel *shotDirLabel_ = nullptr;
    QLabel *recordDirLabel_ = nullptr;
    QPushButton *changeShotDirBtn_ = nullptr;
    QPushButton *changeRecordDirBtn_ = nullptr;
    QCheckBox *textTiles_ = nullptr;
    QCheckBox *hostControl_ = nullptr;
    PermissionPresetPicker *defaultPermsPicker_ = nullptr;
    QCheckBox *lockAfterSession_ = nullptr;
    QCheckBox *allowWakeOnLan_ = nullptr;
    QFrame *wolPowerNote_ = nullptr;
    IconView *wolPowerNoteIcon_ = nullptr;
    QCheckBox *portMapSwitch_ = nullptr;
    QFrame *portMapNote_ = nullptr;
    IconView *portMapNoteIcon_ = nullptr;
    QIcon portMapOkIcon_;
    QLabel *portMapNoteText_ = nullptr;
    QFrame *portMapAsk_ = nullptr;
    IconView *portMapAskIcon_ = nullptr;
    QCheckBox *numberHost_ = nullptr;
    QCheckBox *tempPassword_ = nullptr;
    QComboBox *tempLength_ = nullptr;
    QCheckBox *tempKeep_ = nullptr;
    QLabel *message_ = nullptr;
    QLabel *addressError_ = nullptr;
    QWidget *addressErrorRow_ = nullptr;
    QPushButton *historyButton_ = nullptr;
    QFrame *historyPopup_ = nullptr;
    QCheckBox *connectViewOnly_ = nullptr;
    // 盖住整个窗口的遮罩，所有玻璃浮层都在它正中，一次只露一张
    QWidget *modalOverlay_ = nullptr;
    QList<GlassPanel *> allSheets_;
    GlassPanel *connectingDialog_ = nullptr;
    IconView *connectingIcon_ = nullptr;
    QLabel *connectingTitle_ = nullptr;
    QLabel *connectingTarget_ = nullptr;
    QPushButton *cancelConnect_ = nullptr;
    // 浮层上的各步，顺序同 main_window.cpp 的 kConnectPhases
    QList<QWidget *> connectSteps_;
    GlassPanel *passwordSheet_ = nullptr;
    IconView *passwordIcon_ = nullptr;
    QLabel *passwordTitle_ = nullptr;
    QLabel *passwordTarget_ = nullptr;
    QWidget *passwordNote_ = nullptr;
    IconView *passwordNoteIcon_ = nullptr;
    QLabel *passwordNoteText_ = nullptr;
    QWidget *passwordField_ = nullptr;
    QLineEdit *passwordEdit_ = nullptr;
    QPushButton *revealPassword_ = nullptr;
    QCheckBox *rememberPasswordCheck_ = nullptr;
    QWidget *codeField_ = nullptr;
    CodeInput *codeInput_ = nullptr;
    QPushButton *submitPassword_ = nullptr;
    GlassPanel *failureSheet_ = nullptr;
    QWidget *failureBadge_ = nullptr;
    IconView *failureIcon_ = nullptr;
    QLabel *failureTitle_ = nullptr;
    QLabel *failureTarget_ = nullptr;
    QLabel *failureBody_ = nullptr;
    QPushButton *closeFailure_ = nullptr;
    QPushButton *retryConnect_ = nullptr;
    QPushButton *openDiagnostics_ = nullptr;
    QPushButton *openKeySettings_ = nullptr;
    // 安全栏 6 个液态玻璃弹窗（DS-06）
    GlassPanel *totpReplaceSheet_ = nullptr;
    QPushButton *cancelTotpReplace_ = nullptr;
    GlassPanel *totpKeySheet_ = nullptr;
    QrCodeWidget *totpQr_ = nullptr;
    QLabel *totpSecretLabel_ = nullptr;
    QPushButton *copyTotp_ = nullptr;
    QLabel *totpError_ = nullptr;
    QPushButton *finishTotpKey_ = nullptr;
    QTimer totpCopyTimer_;
    QPointer<QProcess> totpProcess_;
    QString totpPendingPath_;
    QString totpRawSecret_;
    GlassPanel *fixedPasswordSheet_ = nullptr;
    QLabel *fixedSheetTitle_ = nullptr;
    QLineEdit *fixedPass1_ = nullptr;
    QLineEdit *fixedPass2_ = nullptr;
    QWidget *fixedPassErrorRow_ = nullptr;
    IconView *fixedPassErrorIcon_ = nullptr;
    QLabel *fixedPassError_ = nullptr;
    QPushButton *saveFixed_ = nullptr;
    GlassPanel *clearFixedSheet_ = nullptr;
    QLabel *clearFixedBody_ = nullptr;
    QPushButton *cancelClearFixed_ = nullptr;
    GlassPanel *exportIdentitySheet_ = nullptr;
    QLineEdit *exportPass1_ = nullptr;
    QLineEdit *exportPass2_ = nullptr;
    QWidget *exportErrorRow_ = nullptr;
    IconView *exportErrorIcon_ = nullptr;
    QLabel *exportError_ = nullptr;
    QPushButton *confirmExport_ = nullptr;
    GlassPanel *importIdentitySheet_ = nullptr;
    IconView *importFileIcon_ = nullptr;
    QLabel *importFileLabel_ = nullptr;
    QLineEdit *importPass_ = nullptr;
    IconView *importWarnIcon_ = nullptr;
    QWidget *importErrorRow_ = nullptr;
    IconView *importErrorIcon_ = nullptr;
    QLabel *importError_ = nullptr;
    QPushButton *cancelImport_ = nullptr;
    QPushButton *confirmImport_ = nullptr;
    QString importFilePath_;
    bool importRunning_ = false;
    GlassPanel *trustPeriodSheet_ = nullptr;
    QLabel *trustPeriodTitle_ = nullptr;
    QLabel *trustPeriodCurrent_ = nullptr;
    QComboBox *trustPeriodCombo_ = nullptr;
    QLabel *trustPeriodPreview_ = nullptr;
    QCheckBox *skipTotpSwitch_ = nullptr;
    QPushButton *cancelTrustPeriod_ = nullptr;
    QPushButton *saveTrustPeriod_ = nullptr;
    QString trustDialogDeviceId_, trustDialogDeviceName_;
    GlassPanel *pairingSheet_ = nullptr;
    PairingDialog *pairingDialog_ = nullptr;
    GlassPanel *devicePermSheet_ = nullptr;
    QLabel *devicePermTitle_ = nullptr;
    QLabel *devicePermNote_ = nullptr;
    PermissionPresetPicker *devicePermPicker_ = nullptr;
    QPushButton *cancelPerm_ = nullptr;
    QPushButton *savePerm_ = nullptr;
    QString permDialogDeviceId_;
    GlassPanel *sessionPermSheet_ = nullptr;
    QLabel *sessionPermTitle_ = nullptr;
    QLabel *sessionPermNote_ = nullptr;
    QHash<QString, QCheckBox *> sessionPermToggles_;
    QPushButton *closeSessionPerm_ = nullptr;
    GlassPanel *resetShortcutsSheet_ = nullptr;
    QLabel *resetShortcutsBody_ = nullptr;
    QPushButton *cancelResetShortcuts_ = nullptr;
    QPushButton *confirmResetShortcuts_ = nullptr;
    GlassPanel *manageGroupsSheet_ = nullptr;
    ManageGroupsDialog *manageGroupsDialog_ = nullptr;
    GlassPanel *addDeviceSheet_ = nullptr;
    AddDeviceSheet *addDeviceDialog_ = nullptr;
    GlassPanel *renameDeviceSheet_ = nullptr;
    RenameDeviceSheet *renameDeviceDialog_ = nullptr;
    GlassPanel *dangerConfirmSheet_ = nullptr;
    ConfirmDangerSheet *dangerConfirmDialog_ = nullptr;
    GlassPanel *wakeFailedSheet_ = nullptr;
    WakeFailedDialog *wakeFailedDialog_ = nullptr;
    std::function<void()> pendingDangerAction_;
    DeviceRowMenu *deviceRowMenu_ = nullptr;
    GlassPanel *clearHistorySheet_ = nullptr;
    QPushButton *cancelClearHistory_ = nullptr;
    QPushButton *confirmClearHistory_ = nullptr;
    QList<ConnectionRecord> incomingHistory_;
    QList<ConnectionRecord> incomingHistoryBatch_;
    QList<ConnectionRecord> outgoingHistory_;
    QList<ConnectionRecord> filteredHistory_;
    bool historyQueryPending_ = false;
    int historyQueryOffset_ = 0;
    bool hostHistorySynced_ = false;
    bool outgoingAttemptActive_ = false;
    bool outgoingTrialAttempt_ = false;
    bool outgoingRecorded_ = false;
    quint64 outgoingActiveSeq_ = 0;
    quint64 nextOutgoingSeq_ = 1;
    quint64 pairedGeneration_ = 0;
    qint64 outgoingStartUtc_ = 0;
    int historyFilter_ = 0;
    int visibleHistoryCount_ = kHistoryPageSize;
    bool historyRefreshing_ = false;
    QBoxLayout *historyTop_ = nullptr;
    QButtonGroup *historyFilterGroup_ = nullptr;
    QPushButton *exportHistoryCsv_ = nullptr;
    QPushButton *clearHistory_ = nullptr;
    QScrollArea *historyScroll_ = nullptr;
    QWidget *historyListWidget_ = nullptr;
    QVBoxLayout *historyRowsLayout_ = nullptr;
    QLabel *historyEmpty_ = nullptr;
    QPushButton *loadMoreHistory_ = nullptr;
    UpdateController updateController_;
    QLabel *aboutVersionLabel_ = nullptr;
    QLabel *aboutCheckNote_ = nullptr;
    QPushButton *checkUpdateBtn_ = nullptr;
    QWidget *autoCheckUpdateRow_ = nullptr;
    QCheckBox *autoCheckUpdateToggle_ = nullptr;
    QWidget *autoAfterSessionRow_ = nullptr;
    QCheckBox *autoAfterSessionToggle_ = nullptr;
    QPushButton *updatePill_ = nullptr;
    QProgressBar *updatePillBar_ = nullptr;
    GlassPanel *updateToast_ = nullptr;
    IconView *updateToastIcon_ = nullptr;
    QLabel *updateToastText_ = nullptr;
    QPushButton *updateToastNotes_ = nullptr;
    QPushButton *updateToastClose_ = nullptr;
    QTimer updateToastTimer_;
    int updateToastRemainingMs_ = 8000;
    GlassPanel *lanToast_ = nullptr;
    IconView *lanToastIcon_ = nullptr;
    QLabel *lanToastText_ = nullptr;
    QPushButton *lanToastDismiss_ = nullptr;
    QTimer lanToastTimer_;
    int lanToastRemainingMs_ = 4000;
    GlassPanel *updateConflictSheet_ = nullptr;
    IconView *updateConflictIcon_ = nullptr;
    QLabel *updateConflictTitle_ = nullptr;
    QLabel *updateConflictList_ = nullptr;
    QPushButton *cancelUpdateConflict_ = nullptr;
    QPushButton *disconnectUpdateBtn_ = nullptr;
    QPushButton *deferUpdateBtn_ = nullptr;
    GlassPanel *updateVerifySheet_ = nullptr;
    IconView *updateVerifyIcon_ = nullptr;
    QLabel *updateVerifyBody_ = nullptr;
    QPushButton *closeVerifyFailedBtn_ = nullptr;
    QPushButton *retryVerifyFailedBtn_ = nullptr;
    // 仅供测试注入的非阻塞文件选择器（空时走系统 QFileDialog）
    std::function<QString(bool out)> identityFilePicker_;
    std::function<QString(const QString &suggestedName)> historyCsvPathPicker_;
    std::function<QString()> configFilePicker_;
    std::function<QString(bool isVideo)> saveDirPicker_;
    GlassPanel *importConfigSheet_ = nullptr;
    ImportConfigDialog *importConfigDialog_ = nullptr;
    GlassPanel *crossServerConfirmSheet_ = nullptr;
    CrossServerConfirmDialog *crossServerConfirmDialog_ = nullptr;
    GlassPanel *busyConfirmSheet_ = nullptr;
    QLabel *busyConfirmBody_ = nullptr;
    QPushButton *busyConfirmCancel_ = nullptr;
    QPushButton *busyConfirmConnect_ = nullptr;
    std::function<void()> pendingBusyAction_;
    // 琥珀、红、蓝信息三种警示/状态图标，跟着主题换色
    QIcon warnIcon_, errorIcon_, infoIcon_, alertIcon_;
    // 遮罩打开前焦点在哪，关上时还回去
    QPointer<QWidget> focusBeforeModal_;
    QCheckBox *allowRemote_ = nullptr;
    QLabel *localName_ = nullptr;
    QLabel *localAddress_ = nullptr;
    QLabel *localCode_ = nullptr;
    QLabel *localPassword_ = nullptr;
    QWidget *localNumber_ = nullptr;
    QWidget *passwordRow_ = nullptr;
    QWidget *noPasswordRow_ = nullptr;
    QLabel *noPasswordText_ = nullptr;
    QPushButton *noPasswordBtn_ = nullptr;
    QPushButton *copyNumber_ = nullptr;
    CopyTipBadge *copyCodeTip_ = nullptr;
    QPushButton *showPassword_ = nullptr;
    QPushButton *copyBoth_ = nullptr;
    QPushButton *newPassword_ = nullptr;
    CopyTipBadge *copyBothTip_ = nullptr;
    HostStatusDot *hostStatusDot_ = nullptr;
    QLabel *clientStatus_ = nullptr;
    QLabel *hostStatus_ = nullptr;
    QLabel *hostPeerLines_ = nullptr;
    QLabel *hostModeChip_ = nullptr;
    enum class HostCardLinkTarget { Permissions, Security };
    HostCardLinkTarget hostCardLinkTarget_ = HostCardLinkTarget::Permissions;
    QPushButton *hostCardLink_ = nullptr;
    QLabel *hostDetail_ = nullptr;
    QLabel *hostSessionDuration_ = nullptr;
    QLabel *fixedState_ = nullptr;
    QLabel *netdiagNote_ = nullptr;
    QFrame *netdiagVerdictBanner_ = nullptr;
    QLabel *netdiagVerdict_ = nullptr;
    QHash<QString, DiagStatusIcon *> netdiagIcons_;
    QHash<QString, QLabel *> netdiagValues_;
    QWidget *netdiagResults_ = nullptr;
    QPushButton *connect_ = nullptr;
    QPushButton *startHost_ = nullptr;
    QPushButton *openPairing_ = nullptr;
    QPushButton *addDeviceBtn_ = nullptr;
    QPushButton *trustDevice_ = nullptr;
    QPushButton *sessionPermsBtn_ = nullptr;
    QPushButton *pauseHostInputBtn_ = nullptr;
    QPushButton *setFixed_ = nullptr;
    QPushButton *clearFixed_ = nullptr;
    QPushButton *totpSetup_ = nullptr;
    QPushButton *importConfig_ = nullptr;
    QPushButton *netdiag_ = nullptr;
    int homeTab_ = 0; // 0 = Recent, 1 = Favorites
    QButtonGroup *homeTabGroup_ = nullptr;
    QLineEdit *homeSearch_ = nullptr;
    QButtonGroup *homeViewGroup_ = nullptr;
    QPushButton *allDevicesLink_ = nullptr;
    DeviceCollectionView *homeDevicesView_ = nullptr;
    int devTab_ = 0; // 0 = All, 1 = Favorites, 2 = Paired, 3 = Lan
    QButtonGroup *devTabGroup_ = nullptr;
    QPushButton *groupFilterBtn_ = nullptr;
    GroupFilterMenu *groupFilterMenu_ = nullptr;
    GroupFilterState groupFilter_;
    QLineEdit *devSearch_ = nullptr;
    QButtonGroup *devViewGroup_ = nullptr;
    DeviceCollectionView *devicesView_ = nullptr;
    LanDiscoveryController lanDiscovery_;
};

} // namespace ashdesk
