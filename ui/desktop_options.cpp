#include "desktop_options.h"

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QFileInfo>
#include <QLibraryInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTranslator>
#include <QUrl>
#include <algorithm>
#include <limits>
#include <utility>

namespace ashdesk {

namespace {

uint8_t loadDefaultDevicePerms(const QSettings &settings) {
    if (!settings.contains("security/defaultDevicePerms")) return kPermDefaultNewDevice;
    const QString raw = settings.value("security/defaultDevicePerms").toString().trimmed();
    if (raw.isEmpty()) return kPermDefaultNewDevice;
    if (raw == QLatin1String("all")) return kPermAll;
    if (raw == QLatin1String("view")) return kPermViewOnly;
    const auto &items = permissionItems();
    uint8_t mask = kPermViewOnly;
    for (const QString &part : raw.split(u',', Qt::SkipEmptyParts)) {
        const QString key = part.trimmed();
        const auto it = std::find_if(items.begin(), items.end(), [&](const PermissionItem &item) {
            return key == QLatin1String(item.key);
        });
        if (it == items.end()) return kPermDefaultNewDevice;
        mask = static_cast<uint8_t>(mask | it->bit);
    }
    return mask == kPermViewOnly ? kPermDefaultNewDevice : mask;
}

} // namespace

QString Endpoint::address() const {
    return (host.contains(':') ? '[' + host + ']' : host) + ':' + QString::number(port);
}

DesktopOptions DesktopOptions::load(const QSettings &settings) {
    DesktopOptions options;
    options.theme = std::clamp(settings.value("appearance/theme", 0).toInt(), 0, 2);
    options.material = std::clamp(settings.value("appearance/material", 2).toInt(), 0, 3);
    options.reduceTransparency = settings.value("appearance/reduceTransparency", false).toBool();
    options.reduceMotion = settings.value("appearance/reduceMotion", false).toBool();
    options.authentication = std::clamp(settings.value("security/authentication", 0).toInt(), 0, 1);
    options.keyFile = settings.value("security/keyFile").toString();
    options.port = std::clamp(settings.value("network/port", 44100).toInt(), 1, 65535);
    options.fps = std::clamp(settings.value("quality/fps", 60).toInt(), 30, 144);
    options.bitrate = std::clamp(settings.value("quality/bitrate", 30).toInt(), 5, 100);
    options.audio = settings.value("audio/enabled", true).toBool();
    options.microphone = settings.value("audio/microphone", false).toBool();
    options.clipboard = settings.value("security/clipboard", true).toBool();
    options.files = settings.value("security/files", true).toBool();
    options.defaultDevicePerms = loadDefaultDevicePerms(settings);
    options.allowCurtain = settings.value("security/allowCurtain", false).toBool();
    options.viewOnly = settings.value("security/viewOnly", false).toBool();
    options.metered = settings.value("quality/metered", false).toBool();
    options.textTiles = settings.value("quality/textTiles", true).toBool();
    options.yuv444 = settings.value("quality/yuv444", false).toBool();
    options.hostControl = settings.value("security/hostControl", false).toBool();
    options.lockAfterSession = settings.value("host/lockAfterSession", false).toBool();
    options.virtualDisplay = settings.value("host/virtualDisplay", false).toBool();
    options.language = std::clamp(settings.value("appearance/language", 0).toInt(), 0, 2);
    options.totp = std::clamp(settings.value("security/totp", 0).toInt(), 0, 2);
    options.rendezvous = settings.value("network/rendezvous").toString();
    options.numberHost = settings.value("host/number", true).toBool();
    // 11-26 起三档，存在 security/confirmMode。以前的 security/confirm 只有两档（0 电脑前有人时询问、1 每次都询问）：
    // 选过“每次都询问”的照旧，其余按新的默认（不问）
    options.confirm = settings.contains("security/confirmMode") ? std::clamp(settings.value("security/confirmMode").toInt(), 0, 2)
                      : settings.value("security/confirm", 0).toInt() == 1 ? 2 : 0;
    options.forwardAllow = settings.value("network/forwardAllow").toString();
    options.forward = settings.value("network/forward").toString();
    options.socks5 = std::clamp(settings.value("network/socks5", 0).toInt(), 0, 65535);
    options.whitelistOn = settings.value("security/whitelistOn", false).toBool();
    options.whitelist = settings.value("security/whitelist").toStringList();
    return options;
}

void DesktopOptions::save(QSettings &settings) const {
    settings.setValue("appearance/theme", theme);
    settings.setValue("appearance/material", material);
    settings.setValue("appearance/reduceTransparency", reduceTransparency);
    settings.setValue("appearance/reduceMotion", reduceMotion);
    settings.setValue("security/authentication", authentication);
    settings.setValue("security/keyFile", keyFile);
    settings.setValue("network/port", port);
    settings.setValue("quality/fps", fps);
    settings.setValue("quality/bitrate", bitrate);
    settings.setValue("audio/enabled", audio);
    settings.setValue("audio/microphone", microphone);
    settings.setValue("security/clipboard", clipboard);
    settings.setValue("security/files", files);
    settings.setValue("security/defaultDevicePerms", formatPermSpec(defaultDevicePerms));
    settings.setValue("security/allowCurtain", allowCurtain);
    settings.setValue("security/viewOnly", viewOnly);
    settings.setValue("quality/metered", metered);
    settings.setValue("quality/textTiles", textTiles);
    settings.setValue("quality/yuv444", yuv444);
    settings.setValue("security/hostControl", hostControl);
    settings.setValue("host/lockAfterSession", lockAfterSession);
    settings.setValue("host/virtualDisplay", virtualDisplay);
    settings.setValue("appearance/language", language);
    settings.setValue("security/totp", totp);
    settings.setValue("network/rendezvous", rendezvous);
    settings.setValue("host/number", numberHost);
    settings.setValue("security/confirmMode", confirm);
    settings.remove("security/confirm");
    settings.setValue("network/forwardAllow", forwardAllow);
    settings.setValue("network/forward", forward);
    settings.setValue("network/socks5", socks5);
    settings.setValue("security/whitelistOn", whitelistOn);
    settings.setValue("security/whitelist", whitelist);
    settings.sync();
}

// 主机[:端口]，裸的 IPv6 地址补上方括号再认
static bool readEndpoint(QString address, int defaultPort, Endpoint &endpoint) {
    QHostAddress ip;
    if (ip.setAddress(address) && ip.protocol() == QAbstractSocket::IPv6Protocol)
        address = '[' + address + ']';
    const QUrl url("tcp://" + address, QUrl::StrictMode);
    const int port = url.port(defaultPort);
    if (address.isEmpty() || !url.isValid() || url.host().isEmpty() ||
        !url.userInfo().isEmpty() || !url.path().isEmpty() || url.hasQuery() ||
        url.hasFragment() || address.contains(QRegularExpression("\\s")) ||
        port < 1 || port > 65535) {
        return false;
    }
    endpoint = {url.host(), port};
    return true;
}

bool parseEndpoint(const QString &text, int defaultPort, Endpoint &endpoint, QString &error) {
    const QString address = text.trimmed();
    if (readEndpoint(address, defaultPort, endpoint)) {
        error.clear();
        return true;
    }
    // 主机写对了、只是端口不在 1～65535 时单说端口。带端口的 IPv6 要在方括号里，不然分不清哪个冒号后面是端口
    static const QRegularExpression hostPort(QStringLiteral("^(\\[[^\\[\\]]+\\]|[^:\\[\\]]+):(\\d+)$"));
    const QRegularExpressionMatch parts = hostPort.match(address);
    Endpoint host;
    error = parts.hasMatch() && readEndpoint(parts.captured(1), defaultPort, host)
                ? QCoreApplication::translate("ashdesk", "端口要在 1～65535 之间")
                : QCoreApplication::translate("ashdesk", "地址写成 主机 或 主机:端口；IPv6 要带端口时加方括号，如 [2001:db8::1]:44100");
    return false;
}

static void addAuthentication(QStringList &arguments, const DesktopOptions &options) {
    if (options.authentication == 1) arguments << "--psk-file" << QFileInfo(options.keyFile).absoluteFilePath();
    else arguments << "--psk-stored";
}

static QLocale interfaceLocale(int language);

namespace {

constexpr qsizetype kNumberDigits = 9;
constexpr qsizetype kNumberGroup = 3;
constexpr qsizetype kPasswordGroup = 4;
// 固定密码的长度和字符范围，同 proto/common/adp_dev.h 的 adp_password_kind
constexpr qsizetype kFixedPasswordMin = 8;
constexpr qsizetype kFixedPasswordMax = 64;
constexpr char16_t kPrintableFirst = 0x20;
constexpr char16_t kPrintableLast = 0x7E;
constexpr QStringView kAddressMarks = u".:@/";   // 地址里才有的字符：有它们的文字不当成“号码 + 密码”
// 全角数字 ０–９
constexpr char16_t kFullWidthZero = 0xFF10;
constexpr char16_t kFullWidthNine = 0xFF19;

// 只留数字，全角数字换成半角；*plain = 除了数字只有空格和连字符
QString digitsOf(const QString &text, bool *plain) {
    QString digits;
    *plain = true;
    for (const QChar c : text) {
        if (c >= u'0' && c <= u'9') {
            digits += c;
        } else if (c >= QChar(kFullWidthZero) && c <= QChar(kFullWidthNine)) {
            digits += QChar(c.unicode() - kFullWidthZero + u'0');
        } else if (!c.isSpace() && c != u'-') {
            *plain = false;
        }
    }
    return digits;
}

// 客户端两种连法共用的选项
void addClientOptions(QStringList &arguments, const DesktopOptions &options, const QString &myNumber) {
    QString cleanNumber;
    if (!myNumber.trimmed().isEmpty() && parseNumber(myNumber, cleanNumber) > 0) {
        arguments << "--my-number" << cleanNumber;
    }
    if (!options.forward.isEmpty()) arguments << "--forward" << options.forward;
    if (options.socks5 != 0) arguments << "--socks5" << QString::number(options.socks5);
    arguments << "--clip" << (options.clipboard ? "text" : "off");
    arguments << "--files" << (options.files ? "both" : "off");
    arguments << "--metered" << (options.metered ? "on" : "auto");
    if (!options.audio) arguments << "--no-audio";
    if (options.microphone) arguments << "--mic";
    if (options.viewOnly) arguments << "--no-input";
    if (options.yuv444) arguments << "--yuv444";   // 全彩 4:4:4 是看画面的这一边要的，主机照两边都支持的编
    // 客户端只有中文和英文：界面不是中文就用英文，和 useLanguage 里没有译文退回英文是同一条规则
    if (interfaceLocale(options.language).language() != QLocale::Chinese) arguments << "--lang" << "en";
}
} // namespace

QStringList clientArguments(const Endpoint &endpoint, const DesktopOptions &options, const QString &totp,
                            const QString &myNumber) {
    QStringList arguments{"--host", endpoint.host, "--port", QString::number(endpoint.port), "--ui-control"};
    addAuthentication(arguments, options);
    if (!totp.isEmpty()) {
        arguments << "--totp" << totp;
    }
    addClientOptions(arguments, options, myNumber);
    return arguments;
}

QString signalServer(const DesktopOptions &options) {
    const QString server = options.rendezvous.trimmed();
    // 内置的信令服务器（号码连接设计 §9 第 4 条）
    return server.isEmpty() ? QStringLiteral("5.253.17.21:44200") : server;
}

int parseNumber(const QString &text, QString &number) {
    bool plain = false;
    const QString digits = digitsOf(text, &plain);
    if (!plain || digits.isEmpty()) {
        return 0;
    }
    if (digits.size() != kNumberDigits || digits.front() == u'0') {
        return -1;
    }
    number = digits;
    return 1;
}

QString groupDigits(const QString &digits) {
    const qsizetype group = (digits.size() == 6 || digits.size() == kNumberDigits) ? kNumberGroup : kPasswordGroup;
    QString grouped;
    for (qsizetype i = 0; i < digits.size(); i += group) {
        if (i != 0) {
            grouped += u' ';
        }
        grouped += digits.mid(i, group);
    }
    return grouped;
}

bool validFixedPassword(const QString &text) {
    if (text.size() < kFixedPasswordMin || text.size() > kFixedPasswordMax || text.front() == u' ' || text.back() == u' ') {
        return false;
    }
    bool mixed = false;                          // 有不是数字、空格、连字符的字符
    for (const QChar c : text) {
        if (c < QChar(kPrintableFirst) || c > QChar(kPrintableLast)) {
            return false;
        }
        mixed = mixed || ((c < u'0' || c > u'9') && c != u' ' && c != u'-');
    }
    return mixed;
}

QString parsePassword(const QString &text) {
    bool plain = false;
    const QString digits = digitsOf(text, &plain);
    if (plain && isTempPasswordDigits(digits.size())) {
        return digits;
    }
    const QString fixed = text.trimmed();
    return validFixedPassword(fixed) ? fixed : QString();
}

bool parseNumberTarget(const QString &text, NumberTarget &target) {
    if (std::any_of(text.cbegin(), text.cend(), [](QChar c) { return kAddressMarks.contains(c); })) {
        return false;
    }
    bool plain = false;
    const QString digits = digitsOf(text, &plain);
    if (!isTempPasswordDigits(digits.size() - kNumberDigits) || digits.front() == u'0') {
        return false;
    }
    target.number = digits.first(kNumberDigits);
    target.password = digits.sliced(kNumberDigits);
    return true;
}

QString validateConnectInput(const QString &text, int defaultPort) {
    if (text.trimmed().isEmpty()) {
        return {};
    }
    NumberTarget target;
    if (parseNumberTarget(text, target)) {
        return {};
    }
    const int numbered = parseNumber(text, target.number);
    if (numbered != 0) {
        return numbered > 0 ? QString() : QCoreApplication::translate("ashdesk", "设备代码是 9 位数字");
    }
    Endpoint endpoint;
    QString error;
    parseEndpoint(text, defaultPort, endpoint, error);
    return error;
}

QStringList numberArguments(const NumberTarget &target, const DesktopOptions &options, const QString &totp,
                            const QString &myNumber) {
    QStringList arguments{"--connect", target.number + u'@' + signalServer(options)};
    if (!target.password.isEmpty()) {
        arguments << "--password" << "-";
    }
    arguments << "--ui-control";
    if (!totp.isEmpty()) {
        arguments << "--totp" << totp;
    }
    addClientOptions(arguments, options, myNumber);
    return arguments;
}

QStringList directArguments(const Endpoint &endpoint, bool password, const DesktopOptions &options, const QString &totp,
                            const QString &myNumber) {
    QStringList arguments{"--host", endpoint.host, "--port", QString::number(endpoint.port), "--by-number"};
    if (password) {
        arguments << "--password" << "-";
    }
    arguments << "--ui-control";
    if (!totp.isEmpty()) {
        arguments << "--totp" << totp;
    }
    addClientOptions(arguments, options, myNumber);
    return arguments;
}

QString asciiDigits(const QString &text) {
    bool plain = false;
    return digitsOf(text, &plain);
}

namespace {

constexpr int kExitRejected = 3;               // 客户端核心的退出码：连接被明确拒绝，要人改了再连
constexpr int kCodeRejected = 5;               // 主机要动态码，或者给的动态码不对
constexpr int kDeviceRevoked = 2;              // 主机不再信任这台设备（记住的密钥被吊销了）
// 按号码认时问到密码就能再连的几种（docs/核心接口.md 的 20–32）
constexpr std::pair<int, PasswordReason> kPasswordReasons[] = {
    {30, PasswordReason::Needed},    {20, PasswordReason::Wrong},  {22, PasswordReason::Replaced}, {25, PasswordReason::Spent},
    {29, PasswordReason::Untrusted}, {31, PasswordReason::Format}, {32, PasswordReason::KindOff}};
// 问了也没用的几种；不在表里的（解码、显示出错，核心异常退出、没起来）都算本机没法显示画面
constexpr std::pair<int, FailureReason> kFailureReasons[] = {
    {21, FailureReason::OnlyTrusted},   {34, FailureReason::NotAllowed},     {23, FailureReason::RateLimited},
    {4, FailureReason::Rejected},       {26, FailureReason::Offline},        {33, FailureReason::AddressSilent},
    {27, FailureReason::SignalSilent},  {24, FailureReason::PeerSilent},     {3, FailureReason::PeerSilent},
    {1, FailureReason::Handshake},      {10, FailureReason::Handshake},      {28, FailureReason::Handshake}};
constexpr int kSecondsPerMinute = 60;

} // namespace

ClientFailure classifyClientFailure(int exitCode, int errorCode, bool numbered, bool withCode) {
    if (exitCode == 0) {
        return std::monostate{};
    }
    if (exitCode == kExitRejected) {
        if (errorCode == kCodeRejected) {
            return withCode ? PasswordReason::CodeWrong : PasswordReason::CodeNeeded;
        }
        if (errorCode == kDeviceRevoked) {
            return PasswordReason::Untrusted;
        }
        for (const auto &[code, reason] : kPasswordReasons) {
            if (numbered && code == errorCode) {
                return reason;
            }
        }
    }
    for (const auto &[code, reason] : kFailureReasons) {
        if (code == errorCode) {
            return reason;
        }
    }
    return FailureReason::Display;
}

int retryWaitSeconds(const QString &wait, const QString &text) {
    bool ok = false;
    const int seconds = wait.toInt(&ok);
    if (ok && seconds > 0) {
        return seconds;
    }
    // 不带 wait= 的核心：秒数只写在说明里。最多认 9 位，乘 60 也装得下
    static const QRegularExpression number(QStringLiteral("[0-9]{1,9}"));
    const QRegularExpressionMatch found = number.match(text);
    const qint64 value = found.hasMatch() ? found.captured().toLongLong() : 0;
    const qint64 scaled = text.contains(QStringLiteral("分钟")) ? value * kSecondsPerMinute : value;
    return int(std::clamp<qint64>(scaled, 1, std::numeric_limits<int>::max()));
}

QStringList identityArguments(bool out, const QString &file, const QString &dataDirectory) {
    return {out ? "--identity-export" : "--identity-import", QDir::toNativeSeparators(file), "--identity-dir",
            QDir::toNativeSeparators(dataDirectory), "--ui-control"};
}

namespace {

constexpr qsizetype kForwardItemMax = 299;        // 核心一条规则的缓冲是 300 字节（含结尾的 0）
constexpr qsizetype kForwardHostMax = 255;        // 主机名的缓冲是 256 字节
constexpr char16_t kVisibleFirst = 0x21;          // 主机名只收可见 ASCII
constexpr char16_t kVisibleLast = 0x7E;

bool allAsciiDigits(const QString &text) {
    return !text.isEmpty() && std::all_of(text.cbegin(), text.cend(), [](QChar c) { return c >= u'0' && c <= u'9'; });
}

// 同核心的 fw_addr_safe（填的是 IP 字面量时）：未指定（0.0.0.0/8、::）、组播、广播、链路本地（169.254/16、fe80::/10）、
// fd00:ec2::254 不让填。::ffff:a.b.c.d 按里面的 IPv4 判
bool forwardAddressSafe(const QHostAddress &address) {
    bool v4 = false;
    const quint32 ip = address.toIPv4Address(&v4);
    if (v4) return (ip >> 24) != 0 && (ip >> 16) != 0xA9FEu && (ip >> 28) != 0xEu && ip != 0xFFFFFFFFu;
    static const QHostAddress kEc2Metadata(QStringLiteral("fd00:ec2::254"));
    const Q_IPV6ADDR a = address.toIPv6Address();
    return address != QHostAddress(QHostAddress::AnyIPv6) && a[0] != 0xFF && !(a[0] == 0xFE && (a[1] & 0xC0) == 0x80) &&
           address != kEc2Metadata;
}

// 一条 主机:端口 哪里不对，合规时返回空串。同核心的 fw_parse_one：按最后一个冒号拆
QString forwardRuleProblem(const QString &item) {
    const QString format = QCoreApplication::translate("ashdesk", "目标写成 主机:端口，IPv6 加方括号");
    const QString risky = QCoreApplication::translate("ashdesk", "不能填写通配符、未指定地址或链路本地元数据地址");
    static const QRegularExpression digits(QStringLiteral("^[0-9]+$"));
    const qsizetype colon = item.lastIndexOf(u':');
    if (colon < 0 || item.size() > kForwardItemMax || !digits.match(item.mid(colon + 1)).hasMatch()) return format;
    bool ok = false;
    const uint port = item.mid(colon + 1).toUInt(&ok);
    if (!ok || port < 1 || port > 65535) return QCoreApplication::translate("ashdesk", "端口要在 1～65535 之间");
    QString host = item.left(colon);
    const bool bracketed = host.size() >= 3 && host.front() == u'[' && host.back() == u']';
    if (bracketed) host = host.mid(1, host.size() - 2);
    if (host.isEmpty() || host.size() > kForwardHostMax ||
        std::any_of(host.cbegin(), host.cend(), [](QChar c) { return c < QChar(kVisibleFirst) || c > QChar(kVisibleLast); }))
        return format;
    if (host.contains(u'*')) return risky;
    QHostAddress literal;
    if (bracketed) {
        // [127.0.0.1]、[nas] 这类方括号里不是 IPv6 的不收；带作用域（%网卡号）的也不收
        if (host.contains(u'%') || !literal.setAddress(host) || literal.protocol() != QAbstractSocket::IPv6Protocol) return format;
    } else if (host.contains(u':') || host.contains(u'[') || host.contains(u']')) {
        return format;
    } else if (!literal.setAddress(host)) {
        return {};                                // 域名：主机解析出来以后自己判
    }
    return forwardAddressSafe(literal) ? QString() : risky;
}

} // namespace

bool validForwardAllow(const QString &list, QString *error) {
    QString problem;
    if (!list.isEmpty()) {
        const QStringList items = list.split(u',');   // 空的一项（多余的逗号）也算一条，不合规
        if (items.size() > kMaxForwardRules) {
            problem = QCoreApplication::translate("ashdesk", "最多填写 %1 个允许转发的目标").arg(kMaxForwardRules);
        }
        for (qsizetype i = 0; i < items.size() && problem.isEmpty(); ++i) problem = forwardRuleProblem(items[i]);
    }
    if (error) *error = problem;
    return problem.isEmpty();
}

QList<ForwardRule> splitForwardRules(const QString &serialized) {
    QList<ForwardRule> rules;
    const QStringList items = serialized.split(u',');
    for (const QString &raw : items) {
        const QString item = raw.trimmed();
        if (item.isEmpty()) {
            continue;
        }
        const qsizetype eq = item.indexOf(u'=');
        if (eq >= 0) {
            rules.append({item.left(eq).trimmed(), item.mid(eq + 1).trimmed()});
        } else if (item.contains(u':')) {
            rules.append({QString(), item});
        } else {
            rules.append({item, QString()});
        }
    }
    return rules;
}

QString joinForwardRules(const QList<ForwardRule> &rules) {
    QStringList parts;
    parts.reserve(rules.size());
    for (const ForwardRule &rule : rules) {
        const QString local = rule.localPort.trimmed();
        const QString target = rule.remoteTarget.trimmed();
        if (local.isEmpty() || target.isEmpty()) {
            continue;
        }
        parts.append(local + u'=' + target);
    }
    return parts.join(u',');
}

bool isLocalTcpPortAvailable(quint16 port) {
    if (port == 0) {
        return false;
    }
    QTcpServer probe;
    if (!probe.listen(QHostAddress::LocalHost, port)) {
        return false;
    }
    probe.close();
    return true;
}

QString validateClientRule(const ForwardRule &rule, const QSet<quint16> &usedPorts, bool *errorOnTarget,
                             const QSet<quint16> &exemptOccupiedPorts) {
    if (errorOnTarget) {
        *errorOnTarget = false;
    }
    const QString local = rule.localPort.trimmed();
    bool ok = false;
    const uint port = allAsciiDigits(local) ? local.toUInt(&ok) : 0;
    if (!ok || port < 1 || port > 65535) {
        return QCoreApplication::translate("ashdesk", "端口要在 1～65535 之间");
    }
    const auto localPort = static_cast<quint16>(port);
    if (usedPorts.contains(localPort)) {
        return QCoreApplication::translate("ashdesk", "本机端口重复");
    }
    if (!exemptOccupiedPorts.contains(localPort) && !isLocalTcpPortAvailable(localPort)) {
        return QCoreApplication::translate("ashdesk", "本机端口已被占用");
    }
    const QString targetProblem = forwardRuleProblem(rule.remoteTarget.trimmed());
    if (!targetProblem.isEmpty()) {
        if (errorOnTarget) {
            *errorOnTarget = true;
        }
        return targetProblem;
    }
    return {};
}

QString validateForwardAllowTarget(const QString &target) {
    return forwardRuleProblem(target.trimmed());
}

QString normalizeWhitelistRule(const QString &text) {
    QString s = text.trimmed();
    for (QChar &c : s) {
        if (c >= QChar(kFullWidthZero) && c <= QChar(kFullWidthNine)) {
            c = QChar(c.unicode() - kFullWidthZero + u'0');
        }
    }
    return s;
}

QString whitelistSourceError(const QString &text) {
    const QString errIpv4 = QCoreApplication::translate("ashdesk", "IP 地址每段 0～255，网段 /0～/32");
    const QString errIpv6Prefix = QCoreApplication::translate("ashdesk", "IPv6 网段 /0～/128");
    const QString errSyntax = QCoreApplication::translate("ashdesk", "写成 IP、网段（如 192.168.1.0/24）或设备代码（可以用 *）");

    const QString s = normalizeWhitelistRule(text);
    if (s.isEmpty() || s.size() > kMaxWhitelistRuleLength) return errSyntax;
    for (const QChar c : s) {
        if (c < QChar(kPrintableFirst) || c > QChar(kPrintableLast)) return errSyntax;
        if (c == u'[' || c == u']' || c == u'%') return errSyntax;
    }
    if (s.count(u'/') > 1) return errSyntax;
    const qsizetype slash = s.indexOf(u'/');
    const bool hasSlash = slash >= 0;
    const QString addrPart = hasSlash ? s.left(slash) : s;
    const QString pfxPart = hasSlash ? s.mid(slash + 1) : QString();
    if (addrPart.isEmpty()) return errSyntax;

    if (addrPart.contains(u':')) {
        if (addrPart.contains(u' ') || pfxPart.contains(u' ')) return errSyntax;
        QHostAddress ip;
        if (!ip.setAddress(addrPart)) return errSyntax;
        if (hasSlash) {
            if (!allAsciiDigits(pfxPart)) return errIpv6Prefix;
            if (pfxPart.size() > 1 && pfxPart.front() == u'0') return errIpv6Prefix;
            bool ok = false;
            const uint p = pfxPart.toUInt(&ok);
            if (!ok || p > 128) return errIpv6Prefix;
        }
        return {};
    }

    if (addrPart.contains(u'.')) {
        const bool onlyIpv4Chars = std::all_of(s.cbegin(), s.cend(), [](QChar c) {
            return (c >= u'0' && c <= u'9') || c == u'.' || c == u'/';
        });
        if (!onlyIpv4Chars) return errSyntax;
        const QStringList octets = addrPart.split(u'.');
        if (octets.size() != 4) return errIpv4;
        for (const QString &oct : octets) {
            if (oct.isEmpty() || oct.size() > 3) return errIpv4;
            if (oct.size() > 1 && oct.front() == u'0') return errIpv4;
            bool ok = false;
            const uint val = oct.toUInt(&ok);
            if (!ok || val > 255) return errIpv4;
        }
        if (hasSlash) {
            if (!allAsciiDigits(pfxPart) || pfxPart.size() > 2) return errIpv4;
            if (pfxPart.size() > 1 && pfxPart.front() == u'0') return errIpv4;
            bool ok = false;
            const uint p = pfxPart.toUInt(&ok);
            if (!ok || p > 32) return errIpv4;
        }
        QHostAddress ip;
        if (!ip.setAddress(addrPart) || ip.protocol() != QAbstractSocket::IPv4Protocol) return errIpv4;
        return {};
    }

    if (hasSlash) return errSyntax;
    qsizetype digits = 0;
    bool hasStar = false;
    QChar firstNonSpace;
    for (const QChar c : s) {
        if (c == u' ') continue;
        if (firstNonSpace.isNull()) firstNonSpace = c;
        if (c >= u'0' && c <= u'9') {
            ++digits;
        } else if (c == u'*') {
            hasStar = true;
        } else {
            return errSyntax;
        }
    }
    if (firstNonSpace.isNull()) return errSyntax;
    if (!hasStar) {
        if (digits != kNumberDigits || firstNonSpace == u'0') return errSyntax;
    } else {
        if (digits >= kNumberDigits || firstNonSpace == u'0') return errSyntax;
    }
    return {};
}

TrustDisplay formatTrustState(bool temp, qint64 expiresUnix, qint64 nowUnix) {
    if (temp) {
        return {QCoreApplication::translate("ashdesk", "只配这一次 · 连一次或 10 分钟内没连就失效"), {}};
    }
    if (expiresUnix <= 0) {
        return {QCoreApplication::translate("ashdesk", "永不过期"), {}};
    }
    const qint64 remaining = expiresUnix - nowUnix;
    if (remaining <= 0) {
        return {QCoreApplication::translate("ashdesk", "信任已到期，再连要输密码"), QStringLiteral("err")};
    }
    constexpr qint64 kSecondsPerDay = 86400;
    const qint64 daysLeft = (remaining + kSecondsPerDay - 1) / kSecondsPerDay;
    if (daysLeft <= kTrustExpiringSoonDays) {
        return {QCoreApplication::translate("ashdesk", "%n 天后到期", nullptr, int(daysLeft)), QStringLiteral("warn")};
    }
    const QString date = QDateTime::fromSecsSinceEpoch(expiresUnix).date().toString(Qt::ISODate);
    return {QCoreApplication::translate("ashdesk", "信任到 %1").arg(date), {}};
}

QString formatTrustPreview(int days, const QDate &today) {
    if (days <= 0) {
        return QCoreApplication::translate("ashdesk", "一直信任，直到你撤销配对");
    }
    return QCoreApplication::translate("ashdesk", "从今天算起，到 %1").arg(today.addDays(days).toString(Qt::ISODate));
}

QStringList hostArguments(const DesktopOptions &options, Pairing pairing, const HostStore &store) {
    QStringList arguments{"--port", QString::number(options.port), "--ui-control",
                          "--keep-desktop", "--takeover-confirm",
                          options.confirm == 2 ? "always" : options.confirm == 1 ? "attended" : "never",
                          "--takeover-default", "deny", "--control-indicator"};
    // 号码连接开着、又没存过共享密钥：不带 --psk-stored（带了核心会因为没有密钥退出），对方靠连接密码或已配对的设备密钥进来
    if (!options.numberHost || options.authentication == 1 || store.storedKey) {
        addAuthentication(arguments, options);
    }
    if (options.numberHost) {
        arguments << "--rendezvous" << signalServer(options) << "--number";
        if (!store.numberFile.isEmpty()) {
            arguments << "--number-file" << store.numberFile;
        }
        if (pairing == Pairing::None) {
            arguments << "--password";
        }
    }
    if (options.totp != 0) arguments << "--totp" << (options.totp == 1 ? "pair" : "session");
    if (pairing != Pairing::None) arguments << (pairing == Pairing::Device ? "--pair" : "--pair-temp");
    if (!options.forwardAllow.isEmpty() && validForwardAllow(options.forwardAllow)) arguments << "--forward-allow" << options.forwardAllow;
    if (options.virtualDisplay) arguments << "--capture" << "idd";
    arguments << "--fps" << QString::number(options.fps);
    arguments << "--bitrate" << QString::number(options.bitrate);
    // 混合模式默认开（核心自己的默认就是开），只在用户关掉时带选项
    if (!options.textTiles) arguments << "--no-text-tiles";
    arguments << "--audio" << (options.audio ? "auto" : "off");
    arguments << "--clip" << (options.clipboard ? "text" : "off");
    arguments << "--files" << (options.files ? "both" : "off");
    if (options.hostControl) arguments << "--inject";
    if (options.defaultDevicePerms != kPermDefaultNewDevice) {
        arguments << "--pair-perm" << formatPermSpec(options.defaultDevicePerms);
    }
    if (!options.allowCurtain) arguments << "--no-curtain";
    if (options.lockAfterSession) arguments << "--lock-on-end";
    return arguments;
}

std::optional<QStringList> serviceHostArguments(const DesktopOptions &options, const QString &directory) {
    const QDir data(directory);
    QStringList arguments = hostArguments(options, Pairing::None, HostStore{false, QDir::toNativeSeparators(data.filePath("number.txt"))});
    if (directory.isEmpty() || arguments.contains("--psk-stored") || arguments.contains("--totp")) {
        return std::nullopt;
    }
    arguments.removeAll("--ui-control");
    return arguments << "--log" << QDir::toNativeSeparators(data.filePath("host.log"));
}

static bool upgradeSettings(const QString &fileName);

QString prepareSettings(const QString &fileName) {
    if (upgradeSettings(fileName)) return {};
    const QString backup = fileName + ".bad-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
    if (!QFile::rename(fileName, backup))
        return QCoreApplication::translate("ashdesk", "配置文件 %1 无法读取，也无法备份；修改设置会覆盖它")
            .arg(QDir::toNativeSeparators(fileName));
    return QCoreApplication::translate("ashdesk", "配置无法读取，已备份为 %1 并恢复默认设置")
        .arg(QDir::toNativeSeparators(backup));
}

// 能读懂就迁移到当前版本并写上版本号；没有版本号的是版本 1
static bool upgradeSettings(const QString &fileName) {
    QSettings settings(fileName, QSettings::IniFormat);
    bool numeric = true;
    const int version = settings.value("meta/version", 1).toInt(&numeric);
    if (settings.status() != QSettings::NoError || !numeric || version < 1 || version > kSettingsVersion) return false;
    if (version < 2) {
        QList<RecentConnection> recent;
        for (const QString &address : settings.value("connections/recent").toStringList()) recent.append({address, {}, {}});
        settings.remove("connections/recent");
        saveRecent(settings, recent);
    }
    settings.setValue("meta/version", kSettingsVersion);
    return true;
}

QList<RecentConnection> loadRecent(QSettings &settings) {
    QList<RecentConnection> recent;
    const int count = settings.beginReadArray("recent");
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        const QString address = settings.value("address").toString();
        if (!address.isEmpty())
            recent.append({address, settings.value("alias").toString(), settings.value("group").toString()});
    }
    settings.endArray();
    return recent;
}

void saveRecent(QSettings &settings, const QList<RecentConnection> &recent) {
    settings.remove("recent");
    settings.beginWriteArray("recent", int(recent.size()));
    for (int i = 0; i < recent.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue("address", recent[i].address);
        settings.setValue("alias", recent[i].alias);
        settings.setValue("group", recent[i].group);
    }
    settings.endArray();
    settings.sync();
}

void rememberRecent(QList<RecentConnection> &recent, const QString &address) {
    RecentConnection entry{address, {}, {}};
    const auto known = std::find_if(recent.begin(), recent.end(),
                                    [&](const RecentConnection &item) { return item.address == address; });
    if (known != recent.end()) {
        entry = *known;
        recent.erase(known);
    }
    recent.prepend(entry);
    qsizetype unnamed = 0;
    for (auto it = recent.begin(); it != recent.end();)
        it = it->alias.isEmpty() && it->group.isEmpty() && ++unnamed > kRecentLimit ? recent.erase(it) : it + 1;
}

void useLanguage(int language) {
    static QTranslator texts;
    static QTranslator qtTexts;
    QCoreApplication::removeTranslator(&texts);
    QCoreApplication::removeTranslator(&qtTexts);
    const QLocale locale = interfaceLocale(language);
    // 源文字是中文；暂无译文的语言退回英文
    const QString resources = QStringLiteral(":/i18n");
    if (locale.language() != QLocale::Chinese &&
        (texts.load(locale, "ashdesk", "_", resources) || texts.load(QLocale(QLocale::English), "ashdesk", "_", resources)))
        QCoreApplication::installTranslator(&texts);
    if (qtTexts.load(locale, "qtbase", "_", QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        QCoreApplication::installTranslator(&qtTexts);
}

// 跟随系统看的是界面显示语言（uiLanguages 首项），不是区域格式；也不能把整个 uiLanguages 交给 load，
// 中文系统常把英文列在第二位，会因为没有 ashdesk_zh 而选中英文
static QLocale interfaceLocale(int language) {
    return language == 1   ? QLocale(QLocale::Chinese, QLocale::China)
           : language == 2 ? QLocale(QLocale::English, QLocale::UnitedStates)
                           : QLocale(QLocale::system().uiLanguages().value(0));
}

const std::array<PermissionItem, kPermissionCount> &permissionItems() {
    static const std::array<PermissionItem, kPermissionCount> kItems{{
        {0x01u, "control",   QT_TRANSLATE_NOOP("ashdesk", "控制")},
        {0x02u, "files",     QT_TRANSLATE_NOOP("ashdesk", "传文件")},
        {0x04u, "clipboard", QT_TRANSLATE_NOOP("ashdesk", "剪贴板")},
        {0x08u, "audio",     QT_TRANSLATE_NOOP("ashdesk", "声音")},
        {0x10u, "mic",       QT_TRANSLATE_NOOP("ashdesk", "麦克风")},
        {0x20u, "curtain",   QT_TRANSLATE_NOOP("ashdesk", "隐私幕布")},
        {0x40u, "forward",   QT_TRANSLATE_NOOP("ashdesk", "端口转发")},
        {0x80u, "restart",   QT_TRANSLATE_NOOP("ashdesk", "重启")},
    }};
    return kItems;
}

uint8_t parsePermMask(const QString &spec) {
    const QString trimmed = spec.trimmed();
    if (trimmed == QLatin1String("all")) return kPermAll;
    if (trimmed.isEmpty() || trimmed == QLatin1String("view")) return kPermViewOnly;
    uint8_t mask = kPermViewOnly;
    const auto &items = permissionItems();
    const QStringList parts = trimmed.split(u',', Qt::SkipEmptyParts);
    for (const QString &raw : parts) {
        const QString key = raw.trimmed();
        for (const PermissionItem &item : items) {
            if (key == QLatin1String(item.key)) {
                mask = static_cast<uint8_t>(mask | item.bit);
                break;
            }
        }
    }
    return mask;
}

QString formatPermSpec(uint8_t mask) {
    if (mask == kPermAll) return QStringLiteral("all");
    if (mask == kPermViewOnly) return QStringLiteral("view");
    QStringList keys;
    for (const PermissionItem &item : permissionItems()) {
        if ((mask & item.bit) != 0) keys << QLatin1String(item.key);
    }
    return keys.isEmpty() ? QStringLiteral("view") : keys.join(u',');
}

PermPreset permPresetOf(uint8_t mask) {
    if (mask == kPermAll) return PermPreset::Full;
    if (mask == kPermViewOnly) return PermPreset::ViewOnly;
    return PermPreset::Custom;
}

QString formatPermissionButtonSummary(uint8_t mask) {
    if (mask == kPermAll) return QCoreApplication::translate("ashdesk", "完全访问");
    if (mask == kPermViewOnly) return QCoreApplication::translate("ashdesk", "仅看画面");
    QStringList on;
    for (const PermissionItem &item : permissionItems()) {
        if ((mask & item.bit) != 0) on << QCoreApplication::translate("ashdesk", item.label);
    }
    if (on.size() <= 3) return on.join(QStringLiteral(" · "));
    return QCoreApplication::translate("ashdesk", "%1 · %2 · %3 +%4")
        .arg(on[0], on[1], on[2])
        .arg(on.size() - 3);
}

QString formatPermissionTooltip(uint8_t mask) {
    if (mask == kPermViewOnly) return QCoreApplication::translate("ashdesk", "仅看画面");
    QStringList labels;
    for (const PermissionItem &item : permissionItems()) {
        if ((mask & item.bit) != 0) labels << QCoreApplication::translate("ashdesk", item.label);
    }
    return labels.join(QCoreApplication::translate("ashdesk", "、"));
}

} // namespace ashdesk
