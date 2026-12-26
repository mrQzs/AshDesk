#pragma once

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QMap>
#include <QSet>
#include <QSettings>
#include <QStringList>
#include <QtGlobal>
#include <array>
#include <cstdint>
#include <optional>
#include <variant>

namespace ashdesk {

inline constexpr uint8_t kPermViewOnly = 0x00u;
// 控制 | 剪贴板 | 声音：主机不带 --pair-perm 时引擎给新设备的权限（等于它就不传参数），也是「自定义」的起始勾选
inline constexpr uint8_t kPermDefaultNewDevice = 0x0Du;
inline constexpr uint8_t kPermAll = 0xFFu;
// 新设备出厂默认全部权限（2026-12-13 定）
inline constexpr uint8_t kPermFactoryDefault = kPermAll;
inline constexpr int kPermissionCount = 8;
// 画质预设（quality/preset）的最大号，见 DesktopOptions::qualityPreset
inline constexpr int kQualityPresetLast = 5;

enum class ShortcutPlatform { Windows, Mac };
enum class ShortcutKind { Key, Digits, Wheel, MiddleClick, SingleRightMod };

struct ShortcutRowSpec {
    QString id;              // "full", "bar", ..., "kill", "curtain", "real"
    QString groupHead;       // "控制别人时" / "被控时" / ""
    QString subGroup;        // "画面" / "显示器" / "标签" / "键盘和鼠标" / "声音和网络" / ""
    QString label;           // tr(...) 源中文
    QString defaultWin;      // ASCII 规范码；不支持为空串
    QString defaultMac;      // ASCII 规范码；被控行为空串
    ShortcutKind kind = ShortcutKind::Key;
    int digitCount = 0;      // preset=3, mon=9
    bool host = false;
    bool keep = false;       // kill=true, real=true
};

ShortcutPlatform currentShortcutPlatform();
const QList<ShortcutRowSpec> &shortcutCatalog();
const ShortcutRowSpec *findShortcutRow(const QString &id);
QString shortcutDefaultSpec(const QString &id, ShortcutPlatform platform = currentShortcutPlatform());
QString formatShortcutSpec(const QString &id, const QString &spec, ShortcutPlatform platform = currentShortcutPlatform());
QString missingShortcutModifierError(ShortcutPlatform platform, bool allowSingleRightMod);
QStringList expandedShortcutKeys(const QString &id, const QString &spec, ShortcutPlatform platform);
// 校验录制出的规范码：空串表示通过；不通过返回本地化错误；冲突时 *conflictIds 返回所有相交行 id，*canTake 表示能否抢用
QString validateShortcutAssignment(const QString &id, const QString &spec,
                                   const QMap<QString, QString> &overrides, ShortcutPlatform platform,
                                   QStringList *conflictIds = nullptr, bool *canTake = nullptr);
QMap<QString, QString> sanitizeShortcuts(const QMap<QString, QString> &raw, ShortcutPlatform platform);
QString serializeHotkeysArg(const QMap<QString, QString> &overrides, ShortcutPlatform platform, bool hostOnly,
                            bool includeDefaults = false);

struct Endpoint {
    QString host;
    int port = 44100;
    QString address() const;
};

struct DesktopOptions {
    int theme = 0;
    int material = 2;
    // 降低透明度：开着时照实色画，material 记的档位不动，关掉就回到原来的材质
    bool reduceTransparency = false;
    bool reduceMotion = false;
    int authentication = 0;
    QString keyFile;
    int port = 44100;
    int fps = 60;
    int bitrate = 30;
    // 控制别人时画质预设（quality/preset）。号按加进来的先后排，不按高低：以前存的、同步来的 0–3 意思不变。
    // 0 = 高清（码率上限 30M），1 = 清晰（15M，默认），2 = 流畅（6M），3 = 极帧（黑白、最省流量；对方做不了时客户端自己退成省流），
    // 4 = 极清（不限码率），5 = 超清（60M）。12-13 以前 0、1、2 叫清晰 / 均衡 / 流畅，只是改了名字。
    int qualityPreset = 1;
    bool audio = true;
    bool microphone = false;
    // 控制别人时播放设备（audio/device 与 audio/deviceName）：空 = 跟随系统
    QString audioDevice;
    QString audioDeviceName;
    bool clipboard = true;
    bool files = true;   /* 文件复制粘贴默认开（用户实测默认关导致主机→客户端粘贴无反应） */
    // 新通过配对/密码连入的设备的默认权限，存在 security/defaultDevicePerms
    uint8_t defaultDevicePerms = kPermFactoryDefault;
    // 允许对方开隐私幕布：默认开（关掉时给主机传 --no-curtain 全局屏蔽）
    bool allowCurtain = true;
    // 控制别人时系统快捷键去向（input/grabKeys）：0 = 仅全屏时给对方，1 = 对方，2 = 本机
    int grabKeys = 0;
    // 控制别人时键盘映射模式（input/kbdMode）：1 = 按字符（默认），0 = 按键位
    int kbdMode = 1;
    // 控制别人时输入法联动（input/localIme）：true = 本机输入法（与 按字符 配对），false = 对方输入法（与 按键位 配对）
    bool localIme = true;
    bool viewOnly = false;
    bool metered = false;
    // V6-05：控制别人时截图与录像保存目录（空 = 使用系统默认 图片\AshDesk / 视频\AshDesk）
    QString screenshotDir;
    QString recordDir;
    // 混合模式（引擎 docs/混合模式-视频与无损文字tile.md）：画面照旧视频编码，像文字的 tile 再用无损编码随帧发一份。
    // 默认开；关掉就是纯视频（--no-text-tiles），文字边缘会跟着色度采样和量化发虚
    bool textTiles = true;
    // 全彩 4:4:4（控制别人时，客户端带 --yuv444）。默认关：要两边的显卡都支持，码率也高。
    // 设置页的开关等设计稿补上再加；会话里可以在工具栏临时开关
    bool yuv444 = false;
    // 允许键盘与鼠标控制：默认开；关掉时主机不带 --inject，所有设备都只能看
    bool hostControl = true;
    // 会话结束后锁定这台电脑（--lock-on-end），默认关
    bool lockAfterSession = false;
    // 无头与虚拟屏生命周期由主机按需自动管理（B2-01）：界面保留命令行兼容能力，不暴露手动开关
    // 允许对方强制用虚拟屏（X-04）：默认开启，关闭时主机带 --no-force-vd
    bool allowForceVirtual = true;
    int language = 0;
    // 主机二次验证：0 关、1 配对时、2 配对和每次会话
    int totp = 0;
    // 信令服务器（主机:端口）：号码连接和网络诊断都用它，空 = 内置的那一台（signalServer）
    QString rendezvous;
    // 中继服务器（主机:端口）：空 = 跟随信令服务器
    QString relayServer;
    // 自建服务器公钥（43/44 字符 Base64/Base64URL 或 64 位 HEX）；连接内置服务器时忽略并由核心使用内置公钥
    QString serverKey;
    // 账号服务器地址（供配置分发与后续账号同步读取，空 = 默认）
    QString accountServer;
    // UI-5.3：账号与端到端配置同步开关（accountSync/*；密码与密钥硬编码默认关闭）
    bool accountAutoSync = true;
    bool syncDevices = true;
    bool syncBasic = true;
    bool syncAdvanced = true;
    bool syncSecrets = false;
    // AshDesk 联网代理（0 不使用、1 SOCKS5、2 HTTP、3 HTTPS；真凭据仅存于数据目录 proxy.dpapi）
    int proxyType = 0;
    QString proxyAddress;
    QString proxyUsername;
    bool proxyPasswordSaved = false;
    // 传输选项（A2-01）：默认均为现有行为（false/false/false/true），不加额外命令行参数
    bool useWebSocket = false;
    bool disableUdp = false;
    bool allowInsecureTls = false;
    bool lanDiscovery = true;
    // 号码连接（号码连接设计 N3）：启动主机时向信令服务器登记本机号码，并开连接密码
    bool numberHost = true;
    // 有人来连时：0 凭据（连接密码、固定密码、已配对的设备、共享密钥）对了就直接连，不在本机问（默认，用户 11-26 定的）；
    // 1 电脑前有人才要在本机点同意、没人直接连；2 每次都要点同意
    int confirm = 0;
    // 会话持续确认（C2-02）：只对用临时密码连进来的会话周期再确认。0 = 不确认，1 = 30 分钟（默认），2 = 1 小时
    int reconfirm = 1;
    // 端口转发，空 / 0 = 不开：主机肯去连的目标白名单（主机:端口[,…]）；
    // 客户端的转发规则（本地端口=主机:端口[,…]）和 SOCKS5 入口端口。写法由核心校验
    QString forwardAllow;
    QString forward;
    int socks5 = 0;
    // 访问白名单（「只允许这些来源连接」）：默认关，关掉时保留已保存的规则列表
    bool whitelistOn = false;
    QStringList whitelist;
    // 允许网络唤醒本机（--no-wol 反向控制，默认开启；同局域网在线节点可代发）
    bool wakeOnLan = true;
    // 端口映射（落地清单 #13e）：让路由器给这台电脑开一个外网端口。会改路由器上的映射表，默认关。
    // 真正的开关在被控端那边（portmap.opt，主机带 --port-map-saved），这里记用户上回的选择，主机报上来的为准；
    // portMapAsked：经中转没打通直连时问过一次要不要开了（点了「打开」或「不用了」，或自己拨过开关）
    bool portMap = false;
    bool portMapAsked = false;
    // 拨了开关、被控端还没照这个报回来（命令没处发、发了丢了）：存着，界面重开、系统服务的代理重启后报上来时补发
    bool portMapPending = false;
    // 自定义快捷键：Windows 与 macOS 分组独立存盘，仅存非默认项（"-" 表示已清空）
    QMap<QString, QString> shortcutsWin;
    QMap<QString, QString> shortcutsMac;
    // 按被控设备记住是否交换 Control 和 Command（[swapCtrlCmd]，上限 256 条）
    QMap<QString, bool> swapCtrlCmdByPeer;
    QStringList swapCtrlCmdOrder;
    // 自动更新（H6-01：默认关闭自动检查，默认开启会话结束后自动更新）
    bool autoCheckUpdate = false;
    bool autoUpdateAfterSession = true;
    // 设备列表视图模式（ui/deviceView：0 = 列表，1 = 卡片）
    int deviceView = 0;

    const QMap<QString, QString> &shortcuts(ShortcutPlatform platform = currentShortcutPlatform()) const {
        return platform == ShortcutPlatform::Mac ? shortcutsMac : shortcutsWin;
    }
    QMap<QString, QString> &shortcutsRef(ShortcutPlatform platform = currentShortcutPlatform()) {
        return platform == ShortcutPlatform::Mac ? shortcutsMac : shortcutsWin;
    }
    QString shortcutSpec(const QString &id, ShortcutPlatform platform = currentShortcutPlatform()) const;
    QString shortcutText(const QString &id, ShortcutPlatform platform = currentShortcutPlatform()) const;
    std::optional<bool> swapCtrlCmdForPeer(const QString &peerKey) const;
    void setSwapCtrlCmdForPeer(const QString &peerKey, bool on);

    static DesktopOptions load(const QSettings &settings);
    void save(QSettings &settings) const;
};

constexpr int kMaxSwapCtrlCmdPeers = 256;
// 规范化被控设备标识键：9 位设备代码取纯数字串，直连地址取小写 主机:端口
QString normalizePeerKey(const QString &target);

// 主机带着哪种配对窗口启动：Device 配对新设备，Temporary 临时口令（配上的设备只管一次会话）
enum class Pairing { None, Device, Temporary };
// 主页单次连接的线路选择（A2-01 Step 4，不落盘）
enum class RouteMode { Auto = 0, DirectOnly = 1, RelayOnly = 2 };

// 认 主机[:端口]。认不出时 error 说是端口不在 1～65535，还是写法不对
bool parseEndpoint(const QString &text, int defaultPort, Endpoint &endpoint, QString &error);
// 校验并规整当前有效的账号服务器基准地址（空 = 内置默认地址，非回环地址强校验 https://）
QString effectiveAccountBaseUrl(const DesktopOptions &options, QString *error = nullptr);
// AshDesk 联网代理地址校验（必填 1..65535 端口，支持 主机:端口 与 [IPv6]:端口，禁止协议头/空白/路径/查询串）
QString proxySchemeName(int proxyType);
bool validProxyAddress(const QString &text, QString *normalized = nullptr, QString *error = nullptr);
std::optional<int> stripProxySchemePrefix(QString &addressText);
bool isProxyActive(const DesktopOptions &options);
bool isLoopbackHost(const QString &host);
void appendProxyArguments(QStringList &arguments, const DesktopOptions &options, const QString &proxyStorePath = {});
void appendTransportArguments(QStringList &arguments, const DesktopOptions &options);
// totp：主机要二次验证时用户输入的验证码，空 = 不带（有码时带 --totp -，码由调用方在核心起来后写进它的 stdin，先于密码）；myNumber：本机 9 位设备代码（可选，供对方访问白名单校验）。
// options.language 定下的界面语言不是中文时带 --lang en（判定同 useLanguage）
QStringList clientArguments(const Endpoint &endpoint, const DesktopOptions &options, const QString &totp = {},
                            const QString &myNumber = {}, bool openInNewWindow = false);
void appendOpenInWindowOption(QStringList &arguments, bool openInNewWindow);

// 「主机允许转发到」（主机的 --forward-allow）合不合规则，同核心的 proto/common/adp_fwd.c（fw_parse_one、fw_addr_safe），
// 两边的单测用同一张样本表：逗号分隔的 主机:端口，最多 16 条；端口 1–65535；IPv6 写在方括号里、不带 %作用域；
// 主机名是可见 ASCII，不能有 *；不能是未指定地址、组播、广播、链路本地（169.254.169.254 这类云主机元数据也在里面）、fd00:ec2::254。
// 空串合规，就是不允许对方转发到任何目标。list 里不能有空白（设置页存之前去掉）。不合规时 error 拿到给用户看的原因
bool validForwardAllow(const QString &list, QString *error = nullptr);

// 客户端转发规则和主机允许目标各自的条数上限（见 docs/核心接口.md §3）
constexpr int kMaxForwardRules = 16;

// 一条客户端端口转发规则（本地监听端口 → 对方 主机:端口）
struct ForwardRule {
    QString localPort;
    QString remoteTarget;
    bool operator==(const ForwardRule &other) const {
        return localPort == other.localPort && remoteTarget == other.remoteTarget;
    }
    bool operator!=(const ForwardRule &other) const { return !(*this == other); }
};

// 拆开 / 拼回逗号分隔的客户端转发规则串（"本地端口=主机:端口,..."），不改动底层配置键和参数格式
QList<ForwardRule> splitForwardRules(const QString &serialized);
QString joinForwardRules(const QList<ForwardRule> &rules);
// 用 QTcpServer 试探 127.0.0.1:port 此时能不能监听（立即关闭）；port 为 0 时返回 false
bool isLocalTcpPortAvailable(quint16 port);
// 校验一条客户端转发规则，合规返回空串；不合规时返回给用户看的原因，并把 errorOnTarget 标成是否错在目标框。
// exemptOccupiedPorts 用于豁免本程序当前正在监听转发的端口，避免会话期间误报已被占用
QString validateClientRule(const ForwardRule &rule, const QSet<quint16> &usedPorts, bool *errorOnTarget = nullptr,
                             const QSet<quint16> &exemptOccupiedPorts = {});
// 校验一条主机允许转发的目标（主机:端口）；合规返回空串，否则返回给用户看的原因
QString validateForwardAllowTarget(const QString &target);

// 访问白名单条数与单条规则长度上限
constexpr int kMaxWhitelistRules = 64;
constexpr qsizetype kMaxWhitelistRuleLength = 47;
// 去首尾空白并把全角数字规整为半角数字
QString normalizeWhitelistRule(const QString &text);
// 校验一条访问白名单规则（IPv4/IPv6 单地址或 CIDR、含 * 的 9 位设备代码）；合规返回空串，否则返回设计稿定稿的三句错误提示之一
QString whitelistSourceError(const QString &text);

// 信任设备期限与展示（D7-01：默认 90 天，剩余 <= 7 天警告，上限 64 台长期设备）
constexpr int kMaxTrustedDevices = 64;
constexpr int kDefaultTrustDays = 90;
constexpr int kTrustExpiringSoonDays = 7;

struct TrustDisplay {
    QString text;
    QString level; // "", "warn", "err"
    bool operator==(const TrustDisplay &other) const { return text == other.text && level == other.level; }
    bool operator!=(const TrustDisplay &other) const { return !(*this == other); }
};

TrustDisplay formatTrustState(bool temp, qint64 expiresUnix, qint64 nowUnix);
QString formatTrustPreview(int days, const QDate &today = QDate::currentDate());

// 主机启动参数还要知道的两件事：数据目录里有没有存过共享密钥、号码存在哪个文件
struct HostStore {
    bool storedKey = true;
    QString numberFile;
};
// 号码连接开着时带 --rendezvous、--number、--password（配对窗口和连接密码只能开一个，带配对窗口时不带 --password）；
// 这时没存过共享密钥也能启动（不带 --psk-stored），因为对方靠密码或已配对的设备密钥进来。
// 允许转发到不合规（手改过配置文件）时不带 --forward-allow：带了主机起不来，不带就是一个都不允许
QStringList hostArguments(const DesktopOptions &options, Pairing pairing = Pairing::None, const HostStore &store = {});
// 装成系统服务时服务里那个主机的参数：同 hostArguments，号码文件和日志放在 directory（SYSTEM 用的 ProgramData\AshDesk），
// 加密凭据统一放在 <directory>\secrets（由 --data-dir 指定）；--ui-control 由服务自己加
std::optional<QStringList> serviceHostArguments(const DesktopOptions &options, const QString &directory,
                                                bool storedKey = false);

// ---------------- 号码连接（号码连接设计 N3） ----------------
// 设置里填的信令服务器；没填就是内置的那一台
QString signalServer(const DesktopOptions &options);
// 界面按什么算内置服务器（空串、45.89.232.241 或 45.89.232.241:44200），与引擎保持一致
bool isBuiltInServer(QStringView rendezvous);
// 自定义服务器模式下返回去掉首尾空白的服务器密钥；内置服务器模式下返回空串（由核心自动使用内置公钥）
QString effectiveServerKey(const DesktopOptions &options);
// 认用户输入的号码：数字之间可以有空格和连字符，全角数字当半角。返回 1 = 是号码（number 收到 9 位半角数字）；
// 0 = 含别的字符，按地址处理；-1 = 只有数字和分隔符，但不是 9 位或以 0 开头
int parseNumber(const QString &text, QString &number);
// 设备簿里的连接目标是设备代码（含「代码@服务器」），不是 IP 地址
bool isDeviceCodeTarget(const QString &connectTarget);
// 临时密码位数只认 6、8（默认）、10 位纯数字（7、9、11+ 位在本地即拒绝）
constexpr inline bool isTempPasswordDigits(qsizetype count) noexcept { return count == 6 || count == 8 || count == 10; }
// 123456789 → “123 456 789”；482917 → “482 917”；12345678 → “1234 5678”；4829173560 → “4829 1735 60”
QString groupDigits(const QString &digits);
// 固定密码合不合规则（同核心的 adp_password_kind，proto/common/adp_dev.h）：8–64 个可打印 ASCII 字符（0x20–0x7E），
// 不以空格开头或结尾，至少有一个不是数字、空格、连字符
bool validFixedPassword(const QString &text);
// 认对方的连接密码（号码连接设计 §4.3），返回规整后的密码，两种都不是返回空：
//   临时密码：6 / 8 / 10 位数字，中间可以有空格、连字符，全角数字当半角 → 6 / 8 / 10 位半角数字；
//   固定密码：只去掉首尾空白，其余原样
QString parsePassword(const QString &text);
// 按号码连的对象：号码，和（已经知道的话）对方的连接密码。密码是 parsePassword 规整过的
struct NumberTarget {
    QString number = {};
    QString password = {};
    QString server = {};
    QString relay = {};
    QString serverKey = {};
    bool publicServer = false;
};

struct ServerConfigPatch {
    std::optional<QString> rendezvous;
    std::optional<QString> relayServer;
    std::optional<QString> serverKey;
    std::optional<QString> accountServer;

    bool empty() const {
        return !rendezvous.has_value() && !relayServer.has_value() && !serverKey.has_value() &&
               !accountServer.has_value();
    }
    bool operator==(const ServerConfigPatch &other) const {
        return rendezvous == other.rendezvous && relayServer == other.relayServer &&
               serverKey == other.serverKey && accountServer == other.accountServer;
    }
    bool operator!=(const ServerConfigPatch &other) const { return !(*this == other); }
};

struct ConfigChangeItem {
    QString label;
    QString oldDisplay;
    QString newDisplay;
    bool operator==(const ConfigChangeItem &other) const {
        return label == other.label && oldDisplay == other.oldDisplay && newDisplay == other.newDisplay;
    }
    bool operator!=(const ConfigChangeItem &other) const { return !(*this == other); }
};

bool validServerKey(const QString &key);
QString abbreviateServerKey(const QString &key);
QString encodeConfigString(const DesktopOptions &options);
QString encodeConfigPatch(const ServerConfigPatch &patch);
bool parseConfigString(const QString &text, ServerConfigPatch &patch);
bool parseConfigFile(const QString &filePath, ServerConfigPatch &patch);
bool extractConfigFromName(const QString &fileOrDirName, ServerConfigPatch &patch);
QString configPatchDigest(const ServerConfigPatch &patch);
QList<ConfigChangeItem> computeConfigChanges(const DesktopOptions &current, const ServerConfigPatch &patch);
void applyConfigPatch(DesktopOptions &options, const ServerConfigPatch &patch);
bool discoverLaunchConfigPatch(const QString &applicationFilePath, const QString &presetFilePath,
                               ServerConfigPatch &patch, bool &fromServicePreset);
bool serviceMatchesServerOptions(const QString &serviceCmdLine, const DesktopOptions &options);

bool parseCrossServerTarget(const QString &text, NumberTarget &target, QString &error);
bool crossServerNeedsKeyWarning(const NumberTarget &target, const DesktopOptions &options);
QString canonicalCrossServerTarget(const NumberTarget &target);
QString formatConnectTargetDisplay(const QString &rawTarget);
// 号码和连接密码写在一起（对方点一下本机号码复制出来的就是这样）：一共 15 / 17 / 19 位数字，前 9 位是号码、后 6 / 8 / 10 位是密码。
// 数字之间可以夹着空格、标点和文字，全角数字当半角；带着地址里才有的 . : @ / 就不是。是的话返回 true
bool parseNumberTarget(const QString &text, NumberTarget &target);
// 主页地址栏里写的能不能拿去连（认法同 MainWindow::connectToAddress：先认“号码 + 密码”整句，再认号码，再认地址），
// 不能就返回给用户看的原因：不是 9 位的设备代码、端口不在 1～65535、地址写法不对。空着、能连都返回空串
QString validateConnectInput(const QString &text, int defaultPort);
// 按号码连：--connect 号码@信令服务器，不带地址和共享密钥；别的选项同 clientArguments。
// 有密码时再带 --password -：密码本身不进命令行，核心起来以后从 stdin 读一行（界面写给它）。
// 没密码时不带 --password：对方信任过这台设备才连得上，否则核心报 error=30 马上退出。totp 同 clientArguments
QStringList numberArguments(const NumberTarget &target, const DesktopOptions &options, const QString &totp = {},
                            const QString &myNumber = {}, RouteMode route = RouteMode::Auto,
                            bool openInNewWindow = false);
// 按地址连、按号码认（docs/CrossDesk借鉴设计.md CD10）：没存过共享密钥、也没选密钥文件时按地址连走这条。
// --host 地址 --port 端口 --by-number：核心从对方的局域网发现应答里拿号码，对方信任过这台设备就直接连，没有就报要密码（error=30）；
// 有密码时再带 --password -（同 numberArguments）。totp / myNumber 同 clientArguments
QStringList directArguments(const Endpoint &endpoint, bool password, const DesktopOptions &options, const QString &totp = {},
                            const QString &myNumber = {}, bool openInNewWindow = false);
// 当本机同时开着允许被控主机时，为交换控制方向补充本机可达地址与本机名（V6-04）
void appendLocalHostOptions(QStringList &arguments, const QString &localHost, const QString &localName = {});
// 只留数字，全角数字换成半角
QString asciiDigits(const QString &text);

// ---------------- 没连上（设计稿 DS-04：「输入密码」「连接失败」两张浮层） ----------------
// 问到密码或动态码就能再连：「输入密码」浮层上说的原因
enum class PasswordReason { Needed, Wrong, Replaced, Spent, Untrusted, Format, KindOff, CodeNeeded, CodeWrong };
// 再问密码也没用：「连接失败」浮层上说的原因
enum class FailureReason { OnlyTrusted, NotAllowed, PeerOff, RateLimited, Rejected, Offline, AddressSilent, SignalSilent, PeerSilent, Handshake, KeyWrong, ProxyDown, ProxyAuth, TlsUntrusted, Display };
// 客户端核心退出以后接着做什么：问密码、说明为什么连不上，或者什么都不做（std::monostate，好好退出的）
using ClientFailure = std::variant<std::monostate, PasswordReason, FailureReason>;
// exitCode：核心的退出码（3 = 被拒，要人改了再连；没起来是 -1）；errorCode：它最后报的 @ui error=，没报过是 0；
// numbered：这次按号码认（按设备代码连，或没存共享密钥时按地址连），问到密码就能再连；withCode：这次带了动态码。
// 5（要动态码，或动态码不对）、2（对方不再信任这台设备）哪种连法都问；20、22、25、29、30、31、32 按号码认时问密码
ClientFailure classifyClientFailure(int exitCode, int errorCode, bool numbered, bool withCode);
// @ui error=23（试得太频繁）要等几秒：先看 wait=；没有就取说明里的第一个数，说的是“分钟”就乘 60。至少 1 秒
int retryWaitSeconds(const QString &wait, const QString &text);
// 身份的加密导出、导入（docs/CrossDesk借鉴设计.md CD13），交给客户端核心：--identity-export / --identity-import 文件
// --identity-dir 数据目录 --ui-control；口令不进命令行，核心起来以后从 stdin 读一行
QStringList identityArguments(bool out, const QString &file, const QString &dataDirectory);
// 唤醒离线设备（--wake <目标> --wol-mac <MAC> [--wol-sub <IPv4/prefix>] [--rendezvous <srv>] [--known-dir <dir>] --ui-control）
QStringList wakeArguments(const QString &target, const QString &mac, const QString &subnetCidr,
                          const QString &rendezvous, const QString &dataDirectory);
QStringList wakeForgetArguments(const QString &target, const QString &dataDirectory);
bool isValidMacAddress(const QString &mac);

// 界面配置的格式版本：存储结构变化时加一，并在 prepareSettings 里迁移旧版本
// 版本 2：最近连接从一串地址改为带别名、分组的数组
// 版本 3：统一设备通讯录 deviceBook 与有序分组 deviceGroups（合并 v2 recent 与 devices）
constexpr int kSettingsVersion = 3;

// 打开界面配置之前调用：读不懂（格式错误、版本比本程序新或不是数字）的文件改名为 <文件>.bad-<时间> 留档，
// 随后从默认值开始；能读的旧版本迁移后写上当前版本号。返回需要告诉用户的话，正常时为空
QString prepareSettings(const QString &fileName);

struct RecentConnection {
    QString address;
    QString alias;
    QString group;
    qint64 lastSeen = 0;
};

// 按上次已知在线时间生成状态文案；lastSeenSecs <= 0 时退回 "离线"，nowSecs < lastSeenSecs（时钟回拨）按 "离线 · 刚刚"
QString formatOfflineStatus(qint64 lastSeenSecs, qint64 nowSecs = QDateTime::currentSecsSinceEpoch());

// 最近连接兼作地址簿：未命名、未分组的记录最多留 kRecentLimit 条，起过别名或分过组的不会被新连接挤掉
constexpr qsizetype kRecentLimit = 12;
QList<RecentConnection> loadRecent(QSettings &settings);
void saveRecent(QSettings &settings, const QList<RecentConnection> &recent);
void rememberRecent(QList<RecentConnection> &recent, const QString &address);

// 按 DesktopOptions::language（0 跟随系统、1 中文、2 English）装界面和 Qt 自带对话框的翻译，可重复调用
void useLanguage(int language);

// 格式化截图 / 录像保存位置展示文案（空时返回本地化默认路径：图片\AshDesk / 视频\AshDesk）
QString displaySaveDir(const QString &customDir, bool isVideo);

// ---------------- 设备与会话权限（8 位掩码与三档预设） ----------------
enum class PermPreset { Full, ViewOnly, Custom };

struct PermissionItem {
    uint8_t bit;
    const char *key;
    const char *label;
};

const std::array<PermissionItem, kPermissionCount> &permissionItems();
// 解析 "all" / "view" / 逗号分隔键名（未知词或空项忽略）
uint8_t parsePermMask(const QString &spec);
// 0xFF -> "all"；0x00 -> "view"；其余按固定顺序逗号拼接
QString formatPermSpec(uint8_t mask);
PermPreset permPresetOf(uint8_t mask);
// "完全访问" / "仅看画面" / "A · B · C" / "A · B · C +N"
QString formatPermissionButtonSummary(uint8_t mask);
// 按 "、" 拼接全部已开项；0 项为 "仅看画面"
QString formatPermissionTooltip(uint8_t mask);

} // namespace ashdesk
