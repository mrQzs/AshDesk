#include "desktop_options.h"
#include "device_book.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibraryInfo>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTranslator>
#include <QUrl>
#include <algorithm>
#include <array>
#include <limits>
#include <utility>

namespace ashdesk {

namespace {

uint8_t loadDefaultDevicePerms(const QSettings &settings) {
    if (!settings.contains("security/defaultDevicePerms")) return kPermFactoryDefault;
    const QString raw = settings.value("security/defaultDevicePerms").toString().trimmed();
    if (raw.isEmpty()) return kPermFactoryDefault;
    if (raw == QLatin1String("all")) return kPermAll;
    if (raw == QLatin1String("view")) return kPermViewOnly;
    const auto &items = permissionItems();
    uint8_t mask = kPermViewOnly;
    for (const QString &part : raw.split(u',', Qt::SkipEmptyParts)) {
        const QString key = part.trimmed();
        const auto it = std::find_if(items.begin(), items.end(), [&](const PermissionItem &item) {
            return key == QLatin1String(item.key);
        });
        if (it == items.end()) return kPermFactoryDefault;
        mask = static_cast<uint8_t>(mask | it->bit);
    }
    return mask == kPermViewOnly ? kPermFactoryDefault : mask;
}

} // namespace

QString Endpoint::address() const {
    const bool bracketed = host.startsWith(QLatin1Char('[')) && host.endsWith(QLatin1Char(']'));
    return (!bracketed && host.contains(':') ? '[' + host + ']' : host) + ':' + QString::number(port);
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
    options.qualityPreset = std::clamp(settings.value("quality/preset", 1).toInt(), 0, kQualityPresetLast);
    options.audio = settings.value("audio/enabled", true).toBool();
    options.microphone = settings.value("audio/microphone", false).toBool();
    options.audioDevice = settings.value("audio/device").toString().trimmed();
    options.audioDeviceName = settings.value("audio/deviceName").toString().trimmed();
    options.clipboard = settings.value("security/clipboard", true).toBool();
    options.files = settings.value("security/files", true).toBool();
    options.defaultDevicePerms = loadDefaultDevicePerms(settings);
    options.allowCurtain = settings.value("security/allowCurtain", true).toBool();
    options.grabKeys = std::clamp(settings.value("input/grabKeys", 0).toInt(), 0, 2);
    const QString kbdModeText = settings.value("input/kbdMode", "char").toString().trimmed().toLower();
    options.kbdMode = (kbdModeText == QLatin1String("key")) ? 0 : 1;
    // 本机输入法仅字符模式可用，对方输入法要求键位模式：保持双向不变量 localIme == (kbdMode == 1)
    options.localIme = settings.contains("input/kbdMode")
                           ? (options.kbdMode == 1)
                           : settings.value("input/localIme", true).toBool();
    if (!options.localIme) options.kbdMode = 0;
    options.viewOnly = settings.value("security/viewOnly", false).toBool();
    options.metered = settings.value("quality/metered", false).toBool();
    options.screenshotDir = settings.value("quality/screenshotDir").toString().trimmed();
    options.recordDir = settings.value("quality/recordDir").toString().trimmed();
    options.textTiles = settings.value("quality/textTiles", true).toBool();
    options.yuv444 = settings.value("quality/yuv444", false).toBool();
    options.hostControl = settings.value("security/hostControl", true).toBool();
    options.lockAfterSession = settings.value("host/lockAfterSession", false).toBool();
    options.allowForceVirtual = settings.value("host/allowForceVirtual", true).toBool();
    options.language = std::clamp(settings.value("appearance/language", 0).toInt(), 0, 2);
    options.totp = std::clamp(settings.value("security/totp", 0).toInt(), 0, 2);
    options.rendezvous = settings.value("network/rendezvous").toString();
    options.relayServer = settings.value("network/relay").toString().trimmed();
    options.serverKey = settings.value("network/serverKey").toString().trimmed();
    options.accountServer = settings.value("network/accountServer").toString().trimmed();
    options.accountAutoSync = settings.value("accountSync/autoSync", true).toBool();
    options.syncDevices = settings.value("accountSync/devices", true).toBool();
    options.syncBasic = settings.value("accountSync/basic", true).toBool();
    options.syncAdvanced = settings.value("accountSync/advanced", true).toBool();
    options.syncSecrets = settings.value("accountSync/secrets", false).toBool();
    options.proxyType = std::clamp(settings.value("network/proxyType", 0).toInt(), 0, 3);
    options.proxyAddress = settings.value("network/proxyAddress").toString().trimmed();
    options.proxyUsername = settings.value("network/proxyUsername").toString().trimmed();
    options.proxyPasswordSaved = settings.value("network/proxyPasswordSaved", false).toBool();
    options.useWebSocket = settings.value("network/useWebSocket", false).toBool();
    options.disableUdp = settings.value("network/disableUdp", false).toBool();
    options.allowInsecureTls = settings.value("network/allowInsecureTls", false).toBool();
    options.lanDiscovery = settings.value("network/lanDiscovery", true).toBool();
    options.numberHost = settings.value("host/number", true).toBool();
    // 11-26 起三档，存在 security/confirmMode。以前的 security/confirm 只有两档（0 电脑前有人时询问、1 每次都询问）：
    // 选过“每次都询问”的照旧，其余按新的默认（不问）
    options.confirm = settings.contains("security/confirmMode") ? std::clamp(settings.value("security/confirmMode").toInt(), 0, 2)
                      : settings.value("security/confirm", 0).toInt() == 1 ? 2 : 0;
    options.reconfirm = std::clamp(settings.value("security/reconfirm", 1).toInt(), 0, 2);
    options.forwardAllow = settings.value("network/forwardAllow").toString();
    options.forward = settings.value("network/forward").toString();
    options.socks5 = std::clamp(settings.value("network/socks5", 0).toInt(), 0, 65535);
    options.whitelistOn = settings.value("security/whitelistOn", false).toBool();
    options.whitelist = settings.value("security/whitelist").toStringList();
    options.wakeOnLan = settings.value("network/wakeOnLan", true).toBool();
    options.portMap = settings.value("network/portMap", false).toBool();
    options.portMapAsked = settings.value("network/portMapAsked", false).toBool();
    options.portMapPending = settings.value("network/portMapPending", false).toBool();
    auto loadShortcutGroup = [&](const char *group, ShortcutPlatform platform) {
        QMap<QString, QString> raw;
        auto &mutableSettings = const_cast<QSettings &>(settings);
        mutableSettings.beginGroup(QLatin1String(group));
        const QStringList keys = mutableSettings.childKeys();
        for (const QString &k : keys) {
            raw.insert(k, mutableSettings.value(k).toString());
        }
        mutableSettings.endGroup();
        return sanitizeShortcuts(raw, platform);
    };
    options.shortcutsWin = loadShortcutGroup("shortcutsWin", ShortcutPlatform::Windows);
    options.shortcutsMac = loadShortcutGroup("shortcutsMac", ShortcutPlatform::Mac);
    {
        auto &mutableSettings = const_cast<QSettings &>(settings);
        mutableSettings.beginGroup(QStringLiteral("swapCtrlCmd"));
        for (const QString &encoded : mutableSettings.childKeys()) {
            const QString key = normalizePeerKey(QUrl::fromPercentEncoding(encoded.toUtf8()));
            if (key.isEmpty()) continue;
            options.setSwapCtrlCmdForPeer(key, mutableSettings.value(encoded).toBool());
        }
        mutableSettings.endGroup();
    }
    options.autoCheckUpdate = settings.value("update/autoCheck", false).toBool();
    options.autoUpdateAfterSession = settings.value("update/autoAfterSession", true).toBool();
    options.deviceView = std::clamp(settings.value("ui/deviceView", 0).toInt(), 0, 1);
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
    settings.setValue("quality/preset", qualityPreset);
    settings.setValue("audio/enabled", audio);
    settings.setValue("audio/microphone", microphone);
    settings.setValue("audio/device", audioDevice.trimmed());
    settings.setValue("audio/deviceName", audioDeviceName.trimmed());
    settings.setValue("security/clipboard", clipboard);
    settings.setValue("security/files", files);
    settings.setValue("security/defaultDevicePerms", formatPermSpec(defaultDevicePerms));
    settings.setValue("security/allowCurtain", allowCurtain);
    settings.setValue("input/grabKeys", grabKeys);
    settings.setValue("input/kbdMode", kbdMode == 0 ? QStringLiteral("key") : QStringLiteral("char"));
    settings.setValue("input/localIme", localIme);
    settings.setValue("security/viewOnly", viewOnly);
    settings.setValue("quality/metered", metered);
    settings.setValue("quality/screenshotDir", screenshotDir.trimmed());
    settings.setValue("quality/recordDir", recordDir.trimmed());
    settings.setValue("quality/textTiles", textTiles);
    settings.setValue("quality/yuv444", yuv444);
    settings.setValue("security/hostControl", hostControl);
    settings.setValue("host/lockAfterSession", lockAfterSession);
    settings.setValue("host/allowForceVirtual", allowForceVirtual);
    settings.setValue("appearance/language", language);
    settings.setValue("security/totp", totp);
    settings.setValue("network/rendezvous", rendezvous);
    settings.setValue("network/relay", relayServer.trimmed());
    settings.setValue("network/serverKey", serverKey.trimmed());
    settings.setValue("network/accountServer", accountServer.trimmed());
    settings.setValue("accountSync/autoSync", accountAutoSync);
    settings.setValue("accountSync/devices", syncDevices);
    settings.setValue("accountSync/basic", syncBasic);
    settings.setValue("accountSync/advanced", syncAdvanced);
    settings.setValue("accountSync/secrets", syncSecrets);
    settings.setValue("network/proxyType", std::clamp(proxyType, 0, 3));
    settings.setValue("network/proxyAddress", proxyAddress.trimmed());
    settings.setValue("network/proxyUsername", proxyUsername.trimmed());
    settings.setValue("network/proxyPasswordSaved", proxyPasswordSaved);
    settings.setValue("network/useWebSocket", useWebSocket);
    settings.setValue("network/disableUdp", disableUdp);
    settings.setValue("network/allowInsecureTls", allowInsecureTls);
    settings.setValue("network/lanDiscovery", lanDiscovery);
    settings.setValue("host/number", numberHost);
    settings.setValue("security/confirmMode", confirm);
    settings.remove("security/confirm");
    settings.setValue("security/reconfirm", std::clamp(reconfirm, 0, 2));
    settings.setValue("network/forwardAllow", forwardAllow);
    settings.setValue("network/forward", forward);
    settings.setValue("network/socks5", socks5);
    settings.setValue("security/whitelistOn", whitelistOn);
    settings.setValue("security/whitelist", whitelist);
    settings.setValue("network/wakeOnLan", wakeOnLan);
    settings.setValue("network/portMap", portMap);
    settings.setValue("network/portMapAsked", portMapAsked);
    settings.setValue("network/portMapPending", portMapPending);
    auto saveShortcutGroup = [&](const char *group, const QMap<QString, QString> &map) {
        settings.beginGroup(QLatin1String(group));
        settings.remove(QString());
        for (auto it = map.cbegin(); it != map.cend(); ++it) {
            settings.setValue(it.key(), it.value());
        }
        settings.endGroup();
    };
    saveShortcutGroup("shortcutsWin", shortcutsWin);
    saveShortcutGroup("shortcutsMac", shortcutsMac);
    settings.beginGroup(QStringLiteral("swapCtrlCmd"));
    settings.remove(QString());
    for (auto it = swapCtrlCmdByPeer.cbegin(); it != swapCtrlCmdByPeer.cend(); ++it) {
        const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(it.key()));
        settings.setValue(encoded, it.value());
    }
    settings.endGroup();
    settings.setValue("update/autoCheck", autoCheckUpdate);
    settings.setValue("update/autoAfterSession", autoUpdateAfterSession);
    settings.setValue("ui/deviceView", deviceView);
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
    arguments << "--clip" << (options.clipboard ? "all" : "off");
    arguments << "--files" << (options.files ? "both" : "off");
    arguments << "--metered" << (options.metered ? "on" : "auto");
    if (!options.screenshotDir.trimmed().isEmpty()) {
        arguments << QStringLiteral("--shot-dir") << QDir::toNativeSeparators(options.screenshotDir.trimmed());
    }
    if (!options.recordDir.trimmed().isEmpty()) {
        arguments << QStringLiteral("--record-dir") << QDir::toNativeSeparators(options.recordDir.trimmed());
    }
    constexpr std::array<const char *, kQualityPresetLast + 1> kQualityPresets{"clear", "balanced", "smooth", "jizhen", "max", "ultra"};
    arguments << "--preset" << kQualityPresets[static_cast<size_t>(std::clamp(options.qualityPreset, 0, kQualityPresetLast))];
    if (!options.audio) arguments << "--no-audio";
    if (options.microphone) arguments << "--mic";
    if (!options.audioDevice.trimmed().isEmpty()) arguments << "--audio-device" << options.audioDevice.trimmed();
    if (options.viewOnly) arguments << "--no-input";
    if (options.yuv444) arguments << "--yuv444";   // 全彩 4:4:4 是看画面的这一边要的，主机照两边都支持的编
#ifdef Q_OS_MACOS
    if (options.grabKeys == 0) arguments << "--grab-keys" << "fullscreen";
    else if (options.grabKeys == 1) arguments << "--grab-keys" << "always";
#else
    if (options.grabKeys == 1) arguments << "--grab-keys" << "always";
    else if (options.grabKeys == 2) arguments << "--grab-keys" << "off";
#endif
    // 客户端只有中文和英文：界面不是中文就用英文，和 useLanguage 里没有译文退回英文是同一条规则
    if (interfaceLocale(options.language).language() != QLocale::Chinese) arguments << "--lang" << "en";
    const ShortcutPlatform platform = currentShortcutPlatform();
    const QString hotkeys = serializeHotkeysArg(options.shortcuts(platform), platform, false);
    if (!hotkeys.isEmpty()) arguments << "--hotkeys" << hotkeys;
    arguments << "--kbd-mode" << (options.kbdMode == 0 ? "scancode" : "unicode");
    if (options.localIme) arguments << "--local-ime";
    if (options.theme == 1) arguments << "--theme" << "light";
    else if (options.theme == 2) arguments << "--theme" << "dark";
    if (options.reduceTransparency || options.material == 0) arguments << "--glass" << "solid";
    else if (options.material == 1) arguments << "--glass" << "frost";
    if (options.reduceMotion) arguments << "--reduce-motion";
    arguments << "--prefs";
    appendProxyArguments(arguments, options);
    appendTransportArguments(arguments, options);
}

void addSwapCtrlCmdOption(QStringList &arguments, const DesktopOptions &options, const QString &peerTarget) {
    if (const std::optional<bool> swap = options.swapCtrlCmdForPeer(peerTarget)) {
        arguments << "--swap-ctrl-cmd" << (*swap ? "on" : "off");
    }
}
} // namespace

QStringList clientArguments(const Endpoint &endpoint, const DesktopOptions &options, const QString &totp,
                            const QString &myNumber, bool openInNewWindow) {
    QStringList arguments{"--host", endpoint.host, "--port", QString::number(endpoint.port), "--ui-control"};
    addAuthentication(arguments, options);
    if (!totp.isEmpty()) {
        arguments << "--totp" << "-";
    }
    addClientOptions(arguments, options, myNumber);
    addSwapCtrlCmdOption(arguments, options, endpoint.address());
    appendOpenInWindowOption(arguments, openInNewWindow);
    return arguments;
}

QString signalServer(const DesktopOptions &options) {
    const QString server = options.rendezvous.trimmed();
    // 内置的信令服务器（号码连接设计 §9 第 4 条）
    return server.isEmpty() ? QStringLiteral("45.89.232.241:44200") : server;
}

bool isBuiltInServer(QStringView rendezvous) {
    const QString s = rendezvous.toString().trimmed();
    return s.isEmpty() || s == QLatin1String("45.89.232.241") || s == QLatin1String("45.89.232.241:44200");
}

QString effectiveServerKey(const DesktopOptions &options) {
    return isBuiltInServer(options.rendezvous) ? QString() : options.serverKey.trimmed();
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

bool isDeviceCodeTarget(const QString &connectTarget) {
    QString number;
    return connectTarget.contains(u'@') || parseNumber(connectTarget, number) > 0;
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
    QString error;
    if (text.contains(u'@')) {
        parseCrossServerTarget(text, target, error);
        return error;
    }
    Endpoint endpoint;
    parseEndpoint(text, defaultPort, endpoint, error);
    return error;
}

QStringList numberArguments(const NumberTarget &target, const DesktopOptions &options, const QString &totp,
                            const QString &myNumber, RouteMode route, bool openInNewWindow) {
    QStringList arguments;
    if (target.publicServer) {
        arguments << QStringLiteral("--connect") << target.number + QStringLiteral("@45.89.232.241:44200");
    } else if (!target.server.isEmpty()) {
        arguments << QStringLiteral("--connect") << target.number + u'@' + target.server;
        const bool sameGlobal = (target.server == signalServer(options));
        const QString relay = !target.relay.isEmpty() ? target.relay
                                                      : (sameGlobal ? options.relayServer.trimmed() : QString());
        if (!relay.isEmpty()) {
            arguments << QStringLiteral("--relay") << relay;
        }
        const QString skey = !target.serverKey.isEmpty() ? target.serverKey
                                                         : (sameGlobal ? effectiveServerKey(options) : QString());
        if (!skey.isEmpty() && !isBuiltInServer(target.server)) {
            arguments << QStringLiteral("--server-key") << skey;
        }
    } else {
        arguments << QStringLiteral("--connect") << target.number + u'@' + signalServer(options);
        if (!options.relayServer.trimmed().isEmpty()) {
            arguments << QStringLiteral("--relay") << options.relayServer.trimmed();
        }
        if (const QString serverKey = effectiveServerKey(options); !serverKey.isEmpty()) {
            arguments << QStringLiteral("--server-key") << serverKey;
        }
    }
    if (!target.password.isEmpty()) {
        arguments << "--password" << "-";
    }
    arguments << "--ui-control";
    if (!totp.isEmpty()) {
        arguments << "--totp" << "-";
    }
    addClientOptions(arguments, options, myNumber);
    if (!isProxyActive(options) && !options.useWebSocket && !options.disableUdp) {
        if (route == RouteMode::DirectOnly) {
            arguments << QStringLiteral("--direct-only");
        } else if (route == RouteMode::RelayOnly) {
            arguments << QStringLiteral("--no-direct");
        }
    }
    addSwapCtrlCmdOption(arguments, options, target.number);
    appendOpenInWindowOption(arguments, openInNewWindow);
    return arguments;
}

QStringList directArguments(const Endpoint &endpoint, bool password, const DesktopOptions &options, const QString &totp,
                            const QString &myNumber, bool openInNewWindow) {
    QStringList arguments{"--host", endpoint.host, "--port", QString::number(endpoint.port), "--by-number"};
    if (password) {
        arguments << "--password" << "-";
    }
    arguments << "--ui-control";
    if (!totp.isEmpty()) {
        arguments << "--totp" << "-";
    }
    addClientOptions(arguments, options, myNumber);
    addSwapCtrlCmdOption(arguments, options, endpoint.address());
    appendOpenInWindowOption(arguments, openInNewWindow);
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
    {21, FailureReason::OnlyTrusted},   {34, FailureReason::NotAllowed},     {35, FailureReason::PeerOff},
    {23, FailureReason::RateLimited},   {4, FailureReason::Rejected},        {26, FailureReason::Offline},
    {33, FailureReason::AddressSilent}, {27, FailureReason::SignalSilent},   {24, FailureReason::PeerSilent},
    {3, FailureReason::PeerSilent},     {1, FailureReason::Handshake},       {10, FailureReason::Handshake},
    {28, FailureReason::Handshake},     {36, FailureReason::KeyWrong},        {37, FailureReason::ProxyDown},
    {38, FailureReason::ProxyAuth},     {39, FailureReason::TlsUntrusted}};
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

bool isValidMacAddress(const QString &mac) {
    static const QRegularExpression re(QStringLiteral("^([0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2}$"));
    const QString s = mac.trimmed();
    if (!re.match(s).hasMatch()) return false;
    const QString hex = QString(s).remove(u':').remove(u'-').toLower();
    return hex != QLatin1String("000000000000") && hex != QLatin1String("ffffffffffff");
}

QStringList wakeArguments(const QString &target, const QString &mac, const QString &subnetCidr,
                          const QString &rendezvous, const QString &dataDirectory) {
    QStringList args{QStringLiteral("--wake"), target.trimmed(), QStringLiteral("--wol-mac"), mac.trimmed()};
    if (!subnetCidr.trimmed().isEmpty()) {
        args << QStringLiteral("--wol-sub") << subnetCidr.trimmed();
    }
    if (!rendezvous.trimmed().isEmpty()) {
        args << QStringLiteral("--rendezvous") << rendezvous.trimmed();
    }
    if (!dataDirectory.trimmed().isEmpty()) {
        args << QStringLiteral("--known-dir") << QDir::toNativeSeparators(dataDirectory);
    }
    args << QStringLiteral("--ui-control");
    return args;
}

QStringList wakeForgetArguments(const QString &target, const QString &dataDirectory) {
    QString key = target.trimmed();
    const qsizetype at = key.indexOf(u'@');
    if (at > 0) {
        key.truncate(at);
    } else {
        QString number;
        if (parseNumber(key, number) > 0) {
            key = number;
        } else {
            Endpoint endpoint;
            QString error;
            if (parseEndpoint(key, 44100, endpoint, error)) key = endpoint.host;
        }
    }
    return {QStringLiteral("--wol-forget"), key, QStringLiteral("--known-dir"),
            QDir::toNativeSeparators(dataDirectory), QStringLiteral("--ui-control")};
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

// QHostAddress 放过 "1:2:3:4:5:6:7:8::" 这种 :: 前面已经写满 8 组的地址，引擎（inet_pton）不收：:: 至少要替掉一组
static bool doubleColonReplacesAGroup(const QString &addr) {
    if (!addr.contains(QLatin1String("::"))) return true;
    qsizetype groups = 0;
    for (const QString &part : addr.split(u':', Qt::SkipEmptyParts)) groups += part.contains(u'.') ? 2 : 1;
    return groups <= 7;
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
        if (!ip.setAddress(addrPart) || !doubleColonReplacesAGroup(addrPart)) return errSyntax;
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
    if (options.reconfirm != 1) {
        arguments << "--reconfirm" << (options.reconfirm == 0 ? "0" : "60");
    }
    // 号码连接开着、又没存过共享密钥：不带 --psk-stored（带了核心会因为没有密钥退出），对方靠连接密码或已配对的设备密钥进来
    if (!options.numberHost || options.authentication == 1 || store.storedKey) {
        addAuthentication(arguments, options);
    }
    if (options.numberHost) {
        arguments << "--rendezvous" << signalServer(options) << "--number";
        if (!options.relayServer.trimmed().isEmpty()) {
            arguments << "--relay" << options.relayServer.trimmed();
        }
        if (const QString serverKey = effectiveServerKey(options); !serverKey.isEmpty()) {
            arguments << "--server-key" << serverKey;
        }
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
    arguments << "--fps" << QString::number(options.fps);
    arguments << "--bitrate" << QString::number(options.bitrate);
    // 混合模式默认开（核心自己的默认就是开），只在用户关掉时带选项
    if (!options.textTiles) arguments << "--no-text-tiles";
    arguments << "--audio" << (options.audio ? "auto" : "off");
    arguments << "--clip" << (options.clipboard ? "all" : "off");
    arguments << "--files" << (options.files ? "both" : "off");
    if (options.hostControl) arguments << "--inject";
    if (options.defaultDevicePerms != kPermDefaultNewDevice) {
        arguments << "--pair-perm" << formatPermSpec(options.defaultDevicePerms);
    }
    if (!options.allowCurtain) arguments << "--no-curtain";
    if (!options.allowForceVirtual) arguments << "--no-force-vd";
    if (options.lockAfterSession) arguments << "--lock-on-end";
    if (!options.wakeOnLan) arguments << "--no-wol";
    // 端口映射开不开由被控端自己存（portmap.opt），运行中发 port-map on|off 改：参数固定，拨开关不用重启主机、不用重装系统服务
    arguments << "--port-map-saved";
    const QString hostHotkeys = serializeHotkeysArg(options.shortcutsWin, ShortcutPlatform::Windows, true);
    if (!hostHotkeys.isEmpty()) arguments << "--hotkeys" << hostHotkeys;
    appendProxyArguments(arguments, options);
    appendTransportArguments(arguments, options);
    if (!options.lanDiscovery) arguments << QStringLiteral("--no-lan-disc");
    return arguments;
}

std::optional<QStringList> serviceHostArguments(const DesktopOptions &options, const QString &directory, bool storedKey) {
    if (directory.isEmpty()) {
        return std::nullopt;
    }
    const QDir data(directory);
    QStringList arguments =
        hostArguments(options, Pairing::None, HostStore{storedKey, QDir::toNativeSeparators(data.filePath("number.txt"))});
    arguments.removeAll("--ui-control");
    return arguments << "--data-dir" << QDir::toNativeSeparators(data.filePath("secrets"))
                     << "--log" << QDir::toNativeSeparators(data.filePath("host.log"));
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
    if (version < 3) {
        DeviceBook book;
        book.load(settings);
        const int defaultPort = std::clamp(settings.value("network/port", 44100).toInt(), 1, 65535);
        book.migrateFromLegacy(settings, defaultPort);
        if (!book.save(settings)) return false;
        settings.remove("recent");
        settings.remove("devices");
    }
    settings.setValue("meta/version", kSettingsVersion);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

QList<RecentConnection> loadRecent(QSettings &settings) {
    QList<RecentConnection> recent;
    const int count = settings.beginReadArray("recent");
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        const QString address = settings.value("address").toString();
        if (!address.isEmpty())
            recent.append({address, settings.value("alias").toString(), settings.value("group").toString(),
                           settings.value("lastSeen").toLongLong()});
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
        if (recent[i].lastSeen > 0) settings.setValue("lastSeen", recent[i].lastSeen);
        else settings.remove("lastSeen");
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

namespace {

bool isShortcutRowSupported(const ShortcutRowSpec &row, ShortcutPlatform platform) {
    return !(platform == ShortcutPlatform::Mac ? row.defaultMac : row.defaultWin).isEmpty();
}

QString defaultForPlatform(const ShortcutRowSpec &row, ShortcutPlatform platform) {
    return platform == ShortcutPlatform::Mac ? row.defaultMac : row.defaultWin;
}

bool isSingleRightModifierSpec(const QString &spec) {
    return spec == QLatin1String("RCTRL") || spec == QLatin1String("RALT") ||
           spec == QLatin1String("RSHIFT") || spec == QLatin1String("RMETA");
}

bool parseComboParts(const QString &spec, QString &modsOut, QString &keyOut) {
    const qsizetype plus = spec.indexOf(u'+');
    if (plus <= 0 || plus + 1 >= spec.size()) return false;
    const QString rawMods = spec.left(plus);
    const QString key = spec.mid(plus + 1);
    QString canonicalMods;
    for (const QChar order : {u'C', u'A', u'S', u'M'}) {
        if (rawMods.contains(order)) canonicalMods += order;
    }
    if (canonicalMods.isEmpty() || canonicalMods.size() != rawMods.size()) return false;
    modsOut = canonicalMods;
    keyOut = key;
    return true;
}

bool isValidKeyToken(const QString &key) {
    if (key.size() == 1) {
        const QChar c = key.front();
        return (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9');
    }
    if (key.startsWith(u'F')) {
        // 同引擎：F 后首位 1–9、可再跟一位数字、值 1–24；不接受前导零、符号、空白（\z 不放过结尾换行）
        static const QRegularExpression kFunctionKey(QStringLiteral("\\AF([1-9]|1[0-9]|2[0-4])\\z"));
        return kFunctionKey.match(key).hasMatch();
    }
    static const QSet<QString> kNamedKeys{
        QStringLiteral("ENTER"),     QStringLiteral("SPACE"),    QStringLiteral("TAB"),
        QStringLiteral("BACKSPACE"), QStringLiteral("INS"),      QStringLiteral("DEL"),
        QStringLiteral("HOME"),      QStringLiteral("END"),      QStringLiteral("PGUP"),
        QStringLiteral("PGDN"),      QStringLiteral("UP"),       QStringLiteral("DOWN"),
        QStringLiteral("LEFT"),      QStringLiteral("RIGHT"),    QStringLiteral("MINUS"),
        QStringLiteral("EQUAL"),     QStringLiteral("LBRACKET"), QStringLiteral("RBRACKET"),
        QStringLiteral("BACKSLASH"), QStringLiteral("SEMICOLON"),QStringLiteral("QUOTE"),
        QStringLiteral("COMMA"),     QStringLiteral("PERIOD"),   QStringLiteral("SLASH"),
        QStringLiteral("GRAVE"),
    };
    return kNamedKeys.contains(key);
}

bool isReservedSpec(const QString &canonicalSpec, ShortcutPlatform platform) {
    if (platform == ShortcutPlatform::Mac) {
        static const QSet<QString> kMacReserved{
            QStringLiteral("M+Q"), QStringLiteral("M+TAB"), QStringLiteral("M+SPACE"),
            QStringLiteral("AM+ESC"), QStringLiteral("CM+Q"), QStringLiteral("CM+F"),
        };
        return kMacReserved.contains(canonicalSpec);
    }
    static const QSet<QString> kWinReserved{
        QStringLiteral("CA+DEL"), QStringLiteral("CS+ESC"), QStringLiteral("C+ESC"),
        QStringLiteral("A+TAB"),  QStringLiteral("A+ESC"),  QStringLiteral("A+F4"),
    };
    return kWinReserved.contains(canonicalSpec);
}

bool isValidSpecSyntax(const ShortcutRowSpec &row, const QString &rawSpec, QString &canonicalSpecOut) {
    const QString s = rawSpec.trimmed().toUpper();
    if (s == QLatin1String("-")) {
        if (row.keep) return false;
        canonicalSpecOut = QStringLiteral("-");
        return true;
    }
    if (row.kind == ShortcutKind::SingleRightMod && isSingleRightModifierSpec(s)) {
        canonicalSpecOut = s;
        return true;
    }
    QString mods, key;
    if (!parseComboParts(s, mods, key)) return false;
    if (row.kind == ShortcutKind::Digits) {
        if (key != QLatin1String("DIGITS")) return false;
    } else if (row.kind == ShortcutKind::Wheel) {
        if (key != QLatin1String("WHEEL")) return false;
    } else if (row.kind == ShortcutKind::MiddleClick) {
        if (key != QLatin1String("MBTN")) return false;
    } else {
        if (!isValidKeyToken(key)) return false;
    }
    canonicalSpecOut = mods + u'+' + key;
    return true;
}

bool hasRequiredMods(const QString &canonicalSpec, ShortcutPlatform platform) {
    if (isSingleRightModifierSpec(canonicalSpec)) return true;
    const QString mods = canonicalSpec.left(canonicalSpec.indexOf(u'+'));
    return platform == ShortcutPlatform::Mac
               ? (mods.contains(u'C') || mods.contains(u'A') || mods.contains(u'M'))
               : (mods.contains(u'C') || mods.contains(u'A'));
}

QString formatKeyTokenDisplay(const QString &key) {
    if (key == QLatin1String("ESC")) return QStringLiteral("Esc");
    if (key == QLatin1String("ENTER")) return QStringLiteral("Enter");
    if (key == QLatin1String("SPACE")) return QStringLiteral("Space");
    if (key == QLatin1String("TAB")) return QStringLiteral("Tab");
    if (key == QLatin1String("BACKSPACE")) return QStringLiteral("Backspace");
    if (key == QLatin1String("INS")) return QStringLiteral("Ins");
    if (key == QLatin1String("DEL")) return QStringLiteral("Del");
    if (key == QLatin1String("HOME")) return QStringLiteral("Home");
    if (key == QLatin1String("END")) return QStringLiteral("End");
    if (key == QLatin1String("PGUP")) return QStringLiteral("PgUp");
    if (key == QLatin1String("PGDN")) return QStringLiteral("PgDn");
    if (key == QLatin1String("UP")) return QStringLiteral("↑");
    if (key == QLatin1String("DOWN")) return QStringLiteral("↓");
    if (key == QLatin1String("LEFT")) return QStringLiteral("←");
    if (key == QLatin1String("RIGHT")) return QStringLiteral("→");
    if (key == QLatin1String("MINUS")) return QStringLiteral("-");
    if (key == QLatin1String("EQUAL")) return QStringLiteral("=");
    if (key == QLatin1String("LBRACKET")) return QStringLiteral("[");
    if (key == QLatin1String("RBRACKET")) return QStringLiteral("]");
    if (key == QLatin1String("BACKSLASH")) return QStringLiteral("\\");
    if (key == QLatin1String("SEMICOLON")) return QStringLiteral(";");
    if (key == QLatin1String("QUOTE")) return QStringLiteral("'");
    if (key == QLatin1String("COMMA")) return QStringLiteral(",");
    if (key == QLatin1String("PERIOD")) return QStringLiteral(".");
    if (key == QLatin1String("SLASH")) return QStringLiteral("/");
    if (key == QLatin1String("GRAVE")) return QStringLiteral("`");
    return key;
}

} // namespace

ShortcutPlatform currentShortcutPlatform() {
#ifdef Q_OS_MACOS
    return ShortcutPlatform::Mac;
#else
    return ShortcutPlatform::Windows;
#endif
}

const QList<ShortcutRowSpec> &shortcutCatalog() {
    static const QList<ShortcutRowSpec> kCatalog{
        {QStringLiteral("full"), QStringLiteral("控制别人时"), QStringLiteral("画面"), QStringLiteral("全屏"),
         QStringLiteral("CA+F"), QStringLiteral("CA+F"), ShortcutKind::Key, 0, false, false},
        {QStringLiteral("bar"), {}, {}, QStringLiteral("全屏时隐藏或找回工具栏"),
         QStringLiteral("CA+H"), QStringLiteral("CA+H"), ShortcutKind::Key, 0, false, false},
        {QStringLiteral("stats"), {}, {}, QStringLiteral("显示或隐藏统计浮层"),
         QStringLiteral("CA+S"), QStringLiteral("CA+S"), ShortcutKind::Key, 0, false, false},
        {QStringLiteral("focus"), {}, {}, QStringLiteral("把焦点移到工具栏（Esc 回到画面）"),
         QStringLiteral("CA+T"), QStringLiteral("CA+T"), ShortcutKind::Key, 0, false, false},
        {QStringLiteral("preset"), {}, {}, QStringLiteral("画质：高清 / 清晰 / 流畅"),
         QStringLiteral("CAS+DIGITS"), QStringLiteral("CAS+DIGITS"), ShortcutKind::Digits, 3, false, false},
        {QStringLiteral("zoom"), {}, {}, QStringLiteral("放大或缩小画面"),
         QStringLiteral("CA+WHEEL"), QStringLiteral("CA+WHEEL"), ShortcutKind::Wheel, 0, false, false},
        {QStringLiteral("zoomReset"), {}, {}, QStringLiteral("画面恢复原来的大小"),
         QStringLiteral("CA+MBTN"), QStringLiteral("CA+MBTN"), ShortcutKind::MiddleClick, 0, false, false},

        {QStringLiteral("mon"), {}, QStringLiteral("显示器"), QStringLiteral("切到对方第 N 块显示器"),
         QStringLiteral("CA+DIGITS"), QStringLiteral("CA+DIGITS"), ShortcutKind::Digits, 9, false, false},
        {QStringLiteral("nextMon"), {}, {}, QStringLiteral("换到对方的下一块显示器"),
         QStringLiteral("CA+D"), QStringLiteral("CA+D"), ShortcutKind::Key, 0, false, false},

        {QStringLiteral("prevTab"), {}, QStringLiteral("标签"), QStringLiteral("上一个标签"),
         QStringLiteral("CA+PGUP"), QStringLiteral("CA+PGUP"), ShortcutKind::Key, 0, false, false},
        {QStringLiteral("nextTab"), {}, {}, QStringLiteral("下一个标签"),
         QStringLiteral("CA+PGDN"), QStringLiteral("CA+PGDN"), ShortcutKind::Key, 0, false, false},

        {QStringLiteral("toggle"), {}, QStringLiteral("键盘和鼠标"), QStringLiteral("切换按键去向"),
         QStringLiteral("RCTRL"), QStringLiteral("RMETA"), ShortcutKind::SingleRightMod, 0, false, false},
        {QStringLiteral("cad"), {}, {}, QStringLiteral("发送 Ctrl+Alt+Del"),
         QStringLiteral("CA+END"), QStringLiteral("CA+END"), ShortcutKind::Key, 0, false, false},
        {QStringLiteral("mouse"), {}, {}, QStringLiteral("游戏模式下放开或锁回鼠标"),
         QStringLiteral("CAS+M"), QStringLiteral("CAS+M"), ShortcutKind::Key, 0, false, false},
        {QStringLiteral("files"), {}, {}, QStringLiteral("取回对方复制的文件"),
         QString(), QStringLiteral("CA+V"), ShortcutKind::Key, 0, false, false},

        {QStringLiteral("mic"), {}, QStringLiteral("声音和网络"), QStringLiteral("麦克风静音或恢复"),
         QStringLiteral("CAS+V"), QStringLiteral("CAS+V"), ShortcutKind::Key, 0, false, false},
        {QStringLiteral("saver"), {}, {}, QStringLiteral("打开或关闭省流"),
         QStringLiteral("CA+M"), QStringLiteral("CA+M"), ShortcutKind::Key, 0, false, false},

        {QStringLiteral("kill"), QStringLiteral("被控时"), QStringLiteral("被控时"), QStringLiteral("立即断开对方"),
         QStringLiteral("CA+F12"), QString(), ShortcutKind::Key, 0, true, true},
        {QStringLiteral("curtain"), {}, {}, QStringLiteral("开关隐私幕布"),
         QStringLiteral("CA+P"), QString(), ShortcutKind::Key, 0, true, false},
        {QStringLiteral("real"), {}, {}, QStringLiteral("恢复真实屏幕"),
         QStringLiteral("CA+F4"), QString(), ShortcutKind::Key, 0, true, true},
    };
    return kCatalog;
}

const ShortcutRowSpec *findShortcutRow(const QString &id) {
    for (const ShortcutRowSpec &row : shortcutCatalog()) {
        if (row.id == id) return &row;
    }
    return nullptr;
}

QString shortcutDefaultSpec(const QString &id, ShortcutPlatform platform) {
    const ShortcutRowSpec *row = findShortcutRow(id);
    return row ? defaultForPlatform(*row, platform) : QString();
}

QString formatShortcutSpec(const QString &id, const QString &spec, ShortcutPlatform platform) {
    const QString s = spec.trimmed().toUpper();
    if (s.isEmpty() || s == QLatin1String("-")) {
        return QCoreApplication::translate("ashdesk", "未设置");
    }
    if (s == QLatin1String("RCTRL")) {
        return platform == ShortcutPlatform::Mac ? QCoreApplication::translate("ashdesk", "右 ⌃")
                                                 : QCoreApplication::translate("ashdesk", "右 Ctrl");
    }
    if (s == QLatin1String("RALT")) {
        return platform == ShortcutPlatform::Mac ? QCoreApplication::translate("ashdesk", "右 ⌥")
                                                 : QCoreApplication::translate("ashdesk", "右 Alt");
    }
    if (s == QLatin1String("RSHIFT")) {
        return platform == ShortcutPlatform::Mac ? QCoreApplication::translate("ashdesk", "右 ⇧")
                                                 : QCoreApplication::translate("ashdesk", "右 Shift");
    }
    if (s == QLatin1String("RMETA")) {
        return platform == ShortcutPlatform::Mac ? QCoreApplication::translate("ashdesk", "右 ⌘")
                                                 : QCoreApplication::translate("ashdesk", "右 Win");
    }
    QString mods, key;
    if (!parseComboParts(s, mods, key)) return spec;
    QStringList parts;
    if (platform == ShortcutPlatform::Mac) {
        if (mods.contains(u'C')) parts << QStringLiteral("⌃");
        if (mods.contains(u'A')) parts << QStringLiteral("⌥");
        if (mods.contains(u'S')) parts << QStringLiteral("⇧");
        if (mods.contains(u'M')) parts << QStringLiteral("⌘");
    } else {
        if (mods.contains(u'C')) parts << QStringLiteral("Ctrl");
        if (mods.contains(u'A')) parts << QStringLiteral("Alt");
        if (mods.contains(u'S')) parts << QStringLiteral("Shift");
        if (mods.contains(u'M')) parts << QStringLiteral("Win");
    }
    const ShortcutRowSpec *row = findShortcutRow(id);
    QString keyText;
    if (key == QLatin1String("DIGITS")) {
        keyText = (row && row->digitCount == 3) ? QStringLiteral("1 / 2 / 3") : QStringLiteral("1…9");
    } else if (key == QLatin1String("WHEEL")) {
        keyText = QCoreApplication::translate("ashdesk", "滚轮");
    } else if (key == QLatin1String("MBTN")) {
        keyText = QCoreApplication::translate("ashdesk", "按下滚轮");
    } else {
        keyText = formatKeyTokenDisplay(key);
    }
    if (platform == ShortcutPlatform::Mac) {
        return parts.join(QString()) + keyText;
    }
    parts << keyText;
    return parts.join(u'+');
}

QString missingShortcutModifierError(ShortcutPlatform platform, bool allowSingleRightMod) {
    QString base = platform == ShortcutPlatform::Mac
                       ? QCoreApplication::translate("ashdesk", "要带 ⌃、⌥ 或 ⌘，不然打字时会碰到")
                       : QCoreApplication::translate("ashdesk", "要带 Ctrl 或 Alt，不然打字时会碰到");
    if (allowSingleRightMod) {
        const QString example = platform == ShortcutPlatform::Mac ? QStringLiteral("⌘") : QStringLiteral("Ctrl");
        base += QCoreApplication::translate("ashdesk", "；也可以只用一个右侧的修饰键，例如右 %1").arg(example);
    }
    return base;
}

QStringList expandedShortcutKeys(const QString &id, const QString &spec, ShortcutPlatform platform) {
    Q_UNUSED(platform);
    const QString s = spec.trimmed().toUpper();
    if (s.isEmpty() || s == QLatin1String("-")) return {};
    if (isSingleRightModifierSpec(s)) return {s};
    QString mods, key;
    if (!parseComboParts(s, mods, key)) return {};
    if (key == QLatin1String("DIGITS")) {
        const ShortcutRowSpec *row = findShortcutRow(id);
        const int count = row && row->digitCount > 0 ? row->digitCount : 9;
        QStringList out;
        out.reserve(count);
        for (int i = 1; i <= count; ++i) {
            out << mods + u'+' + QString::number(i);
        }
        return out;
    }
    return {mods + u'+' + key};
}

QString validateShortcutAssignment(const QString &id, const QString &spec,
                                   const QMap<QString, QString> &overrides, ShortcutPlatform platform,
                                   QStringList *conflictIds, bool *canTake) {
    if (conflictIds) conflictIds->clear();
    if (canTake) *canTake = false;
    const ShortcutRowSpec *row = findShortcutRow(id);
    if (!row || !isShortcutRowSupported(*row, platform)) {
        return QCoreApplication::translate("ashdesk", "无效的快捷键动作");
    }
    QString canonical;
    if (!isValidSpecSyntax(*row, spec, canonical)) {
        // ESC 不在引擎可绑键表里，但系统保留组合（CS+ESC / C+ESC / A+ESC / AM+ESC）需明确按系统保留键拒绝
        QString mods, key;
        if ((row->kind == ShortcutKind::Key || row->kind == ShortcutKind::SingleRightMod) &&
            parseComboParts(spec.trimmed().toUpper(), mods, key) && key == QLatin1String("ESC")) {
            const QString candidate = mods + QStringLiteral("+ESC");
            if (isReservedSpec(candidate, platform)) {
                return QCoreApplication::translate("ashdesk", "%1 是系统留着的，不能用")
                    .arg(formatShortcutSpec(id, candidate, platform));
            }
            return QCoreApplication::translate("ashdesk", "Esc 不能用作快捷键");
        }
        return missingShortcutModifierError(platform, row->kind == ShortcutKind::SingleRightMod);
    }
    if (canonical == QLatin1String("-")) {
        QString otherEscapeSlot;
        if (id == QLatin1String("mouse")) {
            otherEscapeSlot = QStringLiteral("toggle");
        } else if (id == QLatin1String("toggle")) {
            otherEscapeSlot = QStringLiteral("mouse");
        }
        if (!otherEscapeSlot.isEmpty() &&
            overrides.value(otherEscapeSlot, shortcutDefaultSpec(otherEscapeSlot, platform)) == QLatin1String("-")) {
            return QCoreApplication::translate("ashdesk", "mouse 与 toggle 不可同时清空");
        }
        return {};
    }
    if (!hasRequiredMods(canonical, platform)) {
        return missingShortcutModifierError(platform, row->kind == ShortcutKind::SingleRightMod);
    }
    const QString display = formatShortcutSpec(id, canonical, platform);
    if (isReservedSpec(canonical, platform)) {
        return QCoreApplication::translate("ashdesk", "%1 是系统留着的，不能用").arg(display);
    }
    const QStringList candidateKeys = expandedShortcutKeys(id, canonical, platform);
    const QSet<QString> candidateSet(candidateKeys.cbegin(), candidateKeys.cend());
    QStringList hits;
    QString firstLabel;
    QString keepLabel;
    for (const ShortcutRowSpec &other : shortcutCatalog()) {
        if (other.id == id || !isShortcutRowSupported(other, platform)) continue;
        const QString otherSpec = overrides.contains(other.id) ? overrides.value(other.id) : defaultForPlatform(other, platform);
        const QStringList otherKeys = expandedShortcutKeys(other.id, otherSpec, platform);
        bool intersects = false;
        for (const QString &k : otherKeys) {
            if (candidateSet.contains(k)) {
                intersects = true;
                break;
            }
        }
        if (!intersects) continue;
        hits << other.id;
        const QString otherName = QCoreApplication::translate("ashdesk", other.label.toUtf8().constData());
        if (firstLabel.isEmpty()) firstLabel = otherName;
        if (other.keep && keepLabel.isEmpty()) keepLabel = otherName;
    }
    if (hits.isEmpty()) return {};
    if (conflictIds) *conflictIds = hits;
    if (!keepLabel.isEmpty()) {
        if (canTake) *canTake = false;
        return QCoreApplication::translate("ashdesk", "%1 已经用在「%2」上。那个动作不能没有键，请换一个")
            .arg(display, keepLabel);
    }
    if (canTake) *canTake = true;
    return QCoreApplication::translate("ashdesk", "%1 已经用在「%2」上").arg(display, firstLabel);
}

QMap<QString, QString> sanitizeShortcuts(const QMap<QString, QString> &raw, ShortcutPlatform platform) {
    QList<const ShortcutRowSpec *> supported;
    for (const ShortcutRowSpec &row : shortcutCatalog()) {
        if (isShortcutRowSupported(row, platform)) supported.append(&row);
    }
    // 第一轮：先校验语法、修饰键与保留键；若有效且与默认值不同，记入候选覆盖
    QMap<QString, QString> overrides;
    for (const ShortcutRowSpec *row : supported) {
        if (!raw.contains(row->id)) continue;
        QString canonical;
        if (!isValidSpecSyntax(*row, raw.value(row->id), canonical)) continue;
        if (canonical != QLatin1String("-")) {
            if (!hasRequiredMods(canonical, platform) || isReservedSpec(canonical, platform)) continue;
        }
        if (canonical != defaultForPlatform(*row, platform)) {
            overrides.insert(row->id, canonical);
        }
    }
    // 第二轮：定点消解任何重键（支持互换键位；不可清空的 keep 行优先保留，被剔除项回退默认后继续收敛）
    const auto conflicts = [&](const QString &idA, const QString &specA, const QString &idB, const QString &specB) {
        if (idA == idB) return false;
        const QStringList keysA = expandedShortcutKeys(idA, specA, platform);
        const QStringList keysB = expandedShortcutKeys(idB, specB, platform);
        for (const QString &k : keysA) {
            if (keysB.contains(k)) return true;
        }
        return false;
    };
    bool changed = true;
    while (changed) {
        changed = false;
        // 若某个候选覆盖与任意未覆盖行的默认键冲突，先剔除该覆盖（keep 行保留优先）
        for (const ShortcutRowSpec *row : supported) {
            if (!overrides.contains(row->id)) continue;
            const QString cand = overrides.value(row->id);
            for (const ShortcutRowSpec *other : supported) {
                if (other->id == row->id || overrides.contains(other->id)) continue;
                if (conflicts(row->id, cand, other->id, defaultForPlatform(*other, platform))) {
                    overrides.remove(row->id);
                    changed = true;
                    break;
                }
            }
            if (changed) break;
        }
        if (changed) continue;
        // 检查两个候选覆盖之间的冲突：优先保留 keep 行或目录在先的项
        QList<const ShortcutRowSpec *> ordered = supported;
        std::stable_partition(ordered.begin(), ordered.end(), [](const ShortcutRowSpec *r) { return r->keep; });
        for (qsizetype i = 0; i < ordered.size() && !changed; ++i) {
            const ShortcutRowSpec *a = ordered[i];
            if (!overrides.contains(a->id)) continue;
            for (qsizetype j = i + 1; j < ordered.size(); ++j) {
                const ShortcutRowSpec *b = ordered[j];
                if (!overrides.contains(b->id)) continue;
                if (conflicts(a->id, overrides.value(a->id), b->id, overrides.value(b->id))) {
                    overrides.remove(b->id);
                    changed = true;
                    break;
                }
            }
        }
    }
    return overrides;
}

QString serializeHotkeysArg(const QMap<QString, QString> &overrides, ShortcutPlatform platform, bool hostOnly,
                            bool includeDefaults) {
    QStringList parts;
    for (const ShortcutRowSpec &row : shortcutCatalog()) {
        if (row.host != hostOnly || !isShortcutRowSupported(row, platform)) continue;
        const QString defSpec = defaultForPlatform(row, platform);
        const QString spec = overrides.value(row.id, defSpec);
        if (includeDefaults || spec != defSpec) {
            parts << (row.id + u'=' + spec);
        }
    }
    return parts.join(u',');
}

QString DesktopOptions::shortcutSpec(const QString &id, ShortcutPlatform platform) const {
    const QMap<QString, QString> &map = shortcuts(platform);
    return map.contains(id) ? map.value(id) : shortcutDefaultSpec(id, platform);
}

QString DesktopOptions::shortcutText(const QString &id, ShortcutPlatform platform) const {
    return formatShortcutSpec(id, shortcutSpec(id, platform), platform);
}

QString normalizePeerKey(const QString &target) {
    const QString trimmed = target.trimmed();
    if (trimmed.isEmpty()) return {};
    QString number;
    if (parseNumber(trimmed, number) > 0) return number;
    Endpoint endpoint;
    QString error;
    if (parseEndpoint(trimmed, 44100, endpoint, error)) {
        return endpoint.address().toLower();
    }
    return trimmed.toLower();
}

std::optional<bool> DesktopOptions::swapCtrlCmdForPeer(const QString &peerKey) const {
    const QString key = normalizePeerKey(peerKey);
    if (key.isEmpty() || !swapCtrlCmdByPeer.contains(key)) return std::nullopt;
    return swapCtrlCmdByPeer.value(key);
}

void DesktopOptions::setSwapCtrlCmdForPeer(const QString &peerKey, bool on) {
    const QString key = normalizePeerKey(peerKey);
    if (key.isEmpty()) return;
    swapCtrlCmdByPeer.insert(key, on);
    swapCtrlCmdOrder.removeAll(key);
    swapCtrlCmdOrder.append(key);
    while (swapCtrlCmdByPeer.size() > kMaxSwapCtrlCmdPeers) {
        const QString oldest = !swapCtrlCmdOrder.isEmpty() ? swapCtrlCmdOrder.takeFirst() : swapCtrlCmdByPeer.firstKey();
        swapCtrlCmdByPeer.remove(oldest);
    }
}

QString formatOfflineStatus(qint64 lastSeenSecs, qint64 nowSecs) {
    if (lastSeenSecs <= 0) {
        return QCoreApplication::translate("ashdesk", "离线");
    }
    const qint64 diff = std::max<qint64>(0, nowSecs - lastSeenSecs);
    if (diff < 60) {
        return QCoreApplication::translate("ashdesk", "离线 · 刚刚");
    }
    if (diff < 3600) {
        return QCoreApplication::translate("ashdesk", "离线 · %1 分钟前").arg(diff / 60);
    }
    const QDateTime lastDt = QDateTime::fromSecsSinceEpoch(lastSeenSecs).toLocalTime();
    const QDateTime nowDt = QDateTime::fromSecsSinceEpoch(std::max(lastSeenSecs, nowSecs)).toLocalTime();
    const qint64 days = lastDt.date().daysTo(nowDt.date());
    if (days == 1) {
        return QCoreApplication::translate("ashdesk", "离线 · 昨天");
    }
    if (diff < 86400) {
        return QCoreApplication::translate("ashdesk", "离线 · %1 小时前").arg(diff / 3600);
    }
    if (days <= 29) {
        return QCoreApplication::translate("ashdesk", "离线 · %1 天前").arg(std::max<qint64>(2, days));
    }
    return QCoreApplication::translate("ashdesk", "离线 · %1")
        .arg(lastDt.date().toString(QStringLiteral("yyyy-MM-dd")));
}

namespace {

constexpr qint64 kMaxConfigFileBytes = 64 * 1024;

bool isHexChar(QChar c) {
    return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f') || (c >= u'A' && c <= u'F');
}

bool validAccountServer(const QString &raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return true;
    for (const QChar c : s) {
        if (c.isSpace() || c < QChar(0x21) || c > QChar(0x7E)) {
            return false;
        }
    }
    if (s.contains(QLatin1String("://"))) {
        const QUrl url(s, QUrl::StrictMode);
        if (!url.isValid()) return false;
        const QString scheme = url.scheme().toLower();
        if (scheme != QLatin1String("http") && scheme != QLatin1String("https")) return false;
        if (url.host().isEmpty() || !url.userInfo().isEmpty() || !url.fragment().isEmpty()) return false;
        const int port = url.port(-1);
        return port == -1 || (port >= 1 && port <= 65535);
    }
    if (s.contains(u'/') || s.contains(u'?') || s.contains(u'#') || s.contains(u'@')) {
        return false;
    }
    Endpoint ep;
    QString err;
    return parseEndpoint(s, 443, ep, err);
}

bool finalizeServerConfigPatch(ServerConfigPatch &patch) {
    if (patch.empty()) return false;

    if (patch.rendezvous.has_value()) {
        const QString rv = patch.rendezvous->trimmed();
        if (!rv.isEmpty()) {
            Endpoint ep;
            QString err;
            if (!parseEndpoint(rv, 44200, ep, err)) return false;
        }
        patch.rendezvous = rv;
    }
    if (patch.relayServer.has_value()) {
        const QString relay = patch.relayServer->trimmed();
        if (!relay.isEmpty()) {
            Endpoint ep;
            QString err;
            if (!parseEndpoint(relay, 44200, ep, err)) return false;
        }
        patch.relayServer = relay;
    }
    if (patch.serverKey.has_value()) {
        const QString skey = patch.serverKey->trimmed();
        if (!skey.isEmpty() && !validServerKey(skey)) return false;
        patch.serverKey = skey;
    }
    if (patch.accountServer.has_value()) {
        const QString api = patch.accountServer->trimmed();
        if (!api.isEmpty() && !validAccountServer(api)) return false;
        patch.accountServer = api;
    }
    if (patch.rendezvous.has_value() && isBuiltInServer(*patch.rendezvous)) {
        patch.serverKey = QString();
    }
    return !patch.empty();
}

bool parseConfigJsonObject(const QJsonObject &obj, ServerConfigPatch &patch) {
    if (obj.isEmpty()) return false;
    ServerConfigPatch out;
    bool hasRv = false;
    bool hasHost = false;
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        if (!it.value().isString()) return false;
        const QString key = it.key();
        const QString val = it.value().toString();
        if (key == QLatin1String("rv")) {
            if (hasHost && out.rendezvous != val.trimmed()) return false;
            hasRv = true;
            out.rendezvous = val;
        } else if (key == QLatin1String("host")) {
            if (hasRv && out.rendezvous != val.trimmed()) return false;
            hasHost = true;
            out.rendezvous = val;
        } else if (key == QLatin1String("relay")) {
            out.relayServer = val;
        } else if (key == QLatin1String("key")) {
            out.serverKey = val;
        } else if (key == QLatin1String("api")) {
            out.accountServer = val;
        } else {
            return false;
        }
    }
    if (!finalizeServerConfigPatch(out)) return false;
    patch = std::move(out);
    return true;
}

bool parseConfigKeyValueString(const QString &trimmed, ServerConfigPatch &patch) {
    if (!trimmed.contains(QLatin1String("host=")) && !trimmed.contains(QLatin1String("rv="))) {
        return false;
    }
    const QStringList parts = trimmed.split(QRegularExpression(QStringLiteral("[,;]")), Qt::SkipEmptyParts);
    if (parts.isEmpty()) return false;

    ServerConfigPatch out;
    bool hasRvOrHost = false;
    for (const QString &rawPart : parts) {
        const QString part = rawPart.trimmed();
        const qsizetype eq = part.indexOf(u'=');
        if (eq <= 0) return false;
        const QString k = part.left(eq).trimmed();
        const QString v = part.mid(eq + 1).trimmed();
        if (k == QLatin1String("rv") || k == QLatin1String("host")) {
            if (hasRvOrHost && out.rendezvous != v) return false;
            hasRvOrHost = true;
            out.rendezvous = v;
        } else if (k == QLatin1String("relay")) {
            if (out.relayServer.has_value()) return false;
            out.relayServer = v;
        } else if (k == QLatin1String("key")) {
            if (out.serverKey.has_value()) return false;
            out.serverKey = v;
        } else if (k == QLatin1String("api")) {
            if (out.accountServer.has_value()) return false;
            out.accountServer = v;
        } else {
            return false;
        }
    }
    if (!hasRvOrHost || !finalizeServerConfigPatch(out)) return false;
    patch = std::move(out);
    return true;
}

bool decodePercentPreservingPlus(const QString &input, QString &output) {
    const QByteArray raw = input.toUtf8();
    QByteArray decoded;
    decoded.reserve(raw.size());
    for (qsizetype i = 0; i < raw.size(); ++i) {
        if (raw.at(i) == '%') {
            if (i + 2 >= raw.size()) return false;
            auto hexVal = [](char ch) -> int {
                if (ch >= '0' && ch <= '9') return ch - '0';
                if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
                if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
                return -1;
            };
            const int hi = hexVal(raw.at(i + 1));
            const int lo = hexVal(raw.at(i + 2));
            if (hi < 0 || lo < 0) return false;
            decoded.append(static_cast<char>((hi << 4) | lo));
            i += 2;
        } else {
            decoded.append(raw.at(i));
        }
    }
    output = QString::fromUtf8(decoded);
    return true;
}

QString stripDownloadDuplicatesAndSuffix(QString name) {
    static const QRegularExpression kSuffixRe(
        QStringLiteral(R"re((?:\.(?:exe|zip|app)|\(\d+\)|-\s*(?:副本|Copy))\s*$)re"),
        QRegularExpression::CaseInsensitiveOption);
    name = name.trimmed();
    for (int i = 0; i < 16; ++i) {
        QString next = name;
        next.replace(kSuffixRe, QString());
        next = next.trimmed();
        if (next == name) break;
        name = next;
    }
    return name;
}

bool parseCliOptionValue(const QStringList &args, const QString &flag, QString &out) {
    for (qsizetype i = 0; i < args.size(); ++i) {
        const QString &arg = args.at(i);
        if (arg == flag && i + 1 < args.size()) {
            out = args.at(i + 1).trimmed();
            return true;
        }
        const QString eqPrefix = flag + u'=';
        if (arg.startsWith(eqPrefix)) {
            out = arg.mid(eqPrefix.size()).trimmed();
            return true;
        }
    }
    return false;
}

bool extractHostArgsServerOptions(const QStringList &args, QString &rv, QString &relay, QString &skey) {
    bool found = false;
    found |= parseCliOptionValue(args, QStringLiteral("--rendezvous"), rv);
    found |= parseCliOptionValue(args, QStringLiteral("--relay"), relay);
    found |= parseCliOptionValue(args, QStringLiteral("--server-key"), skey);
    return found;
}

} // namespace

bool validServerKey(const QString &key) {
    const QString trimmed = key.trimmed();
    if (trimmed.isEmpty()) return false;
    for (const QChar c : trimmed) {
        if (c.unicode() > 127) return false;
    }
    if (trimmed.size() == 64) {
        return std::all_of(trimmed.cbegin(), trimmed.cend(), isHexChar);
    }
    if (trimmed.size() != 43 && trimmed.size() != 44) return false;
    if (trimmed.size() == 43 && trimmed.contains(u'=')) return false;
    if (trimmed.size() == 44 && (!trimmed.endsWith(u'=') || trimmed.first(43).contains(u'='))) return false;

    const bool urlSafe = trimmed.contains(u'-') || trimmed.contains(u'_');
    if (urlSafe && (trimmed.contains(u'+') || trimmed.contains(u'/'))) return false;

    const auto opts = (urlSafe ? QByteArray::Base64UrlEncoding : QByteArray::Base64Encoding) |
                      QByteArray::AbortOnBase64DecodingErrors;
    const auto decoded = QByteArray::fromBase64Encoding(trimmed.toLatin1(), opts);
    return decoded.decodingStatus == QByteArray::Base64DecodingStatus::Ok && decoded.decoded.size() == 32;
}

QString abbreviateServerKey(const QString &key) {
    const QString k = key.trimmed();
    if (k.size() <= 16) return k;
    return k.left(8) + QStringLiteral("…") + k.right(5);
}

QString encodeConfigPatch(const ServerConfigPatch &patch) {
    ServerConfigPatch normalized = patch;
    if (!normalized.empty() && !finalizeServerConfigPatch(normalized)) return {};
    if (normalized.serverKey.has_value() && !normalized.serverKey->isEmpty()) {
        const QString key = normalized.serverKey->trimmed();
        QByteArray keyBytes;
        if (key.size() == 64) {
            keyBytes = QByteArray::fromHex(key.toLatin1());
        } else {
            const QByteArray encodedKey = key.toLatin1();
            const bool urlSafe = key.contains(u'-') || key.contains(u'_');
            const auto options = (urlSafe ? QByteArray::Base64UrlEncoding : QByteArray::Base64Encoding) |
                                 QByteArray::AbortOnBase64DecodingErrors;
            const auto decoded = QByteArray::fromBase64Encoding(encodedKey, options);
            if (decoded.decodingStatus != QByteArray::Base64DecodingStatus::Ok) return {};
            keyBytes = decoded.decoded;
        }
        if (keyBytes.size() != 32) return {};
        normalized.serverKey = QString::fromLatin1(
            keyBytes.toBase64(QByteArray::Base64Encoding | QByteArray::OmitTrailingEquals));
    }

    QByteArray compact("{");
    bool first = true;
    auto append = [&compact, &first](const char *key, const std::optional<QString> &value) {
        if (!value.has_value()) return;
        if (!first) compact.append(',');
        compact.append('"');
        compact.append(key);
        compact.append("\":");
        const QJsonArray singleValue{value->trimmed()};
        const QByteArray serialized = QJsonDocument(singleValue).toJson(QJsonDocument::Compact);
        compact.append(serialized.mid(1, serialized.size() - 2));
        first = false;
    };
    append("rv", normalized.rendezvous);
    append("relay", normalized.relayServer);
    append("key", normalized.serverKey);
    append("api", normalized.accountServer);
    if (first) compact.append("\"rv\":\"\"");
    compact.append('}');
    const QByteArray b64 = compact.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    return QStringLiteral("ashcfg1_") + QString::fromLatin1(b64);
}

QString encodeConfigString(const DesktopOptions &options) {
    ServerConfigPatch patch;
    if (!options.rendezvous.trimmed().isEmpty()) patch.rendezvous = options.rendezvous.trimmed();
    if (!options.relayServer.trimmed().isEmpty()) patch.relayServer = options.relayServer.trimmed();
    if (const QString skey = effectiveServerKey(options); !skey.isEmpty()) patch.serverKey = skey;
    if (!options.accountServer.trimmed().isEmpty()) patch.accountServer = options.accountServer.trimmed();
    if (patch.empty()) patch.rendezvous = QString();
    return encodeConfigPatch(patch);
}

bool parseConfigString(const QString &text, ServerConfigPatch &patch) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) return false;

    if (trimmed.startsWith(QLatin1String("ashcfg1_"))) {
        const QString payload = trimmed.mid(8);
        if (payload.isEmpty()) return false;
        for (const QChar c : payload) {
            if (c.unicode() > 127) return false;
        }
        const bool hasStd = payload.contains(u'+') || payload.contains(u'/');
        const bool hasUrl = payload.contains(u'-') || payload.contains(u'_');
        if (hasStd && hasUrl) return false;
        const auto opts = (hasStd ? QByteArray::Base64Encoding : QByteArray::Base64UrlEncoding) |
                          QByteArray::AbortOnBase64DecodingErrors;
        const auto decoded = QByteArray::fromBase64Encoding(payload.toLatin1(), opts);
        if (decoded.decodingStatus != QByteArray::Base64DecodingStatus::Ok || decoded.decoded.isEmpty()) {
            return false;
        }
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(decoded.decoded, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) return false;
        return parseConfigJsonObject(doc.object(), patch);
    }

    if (trimmed.startsWith(u'{')) {
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(trimmed.toUtf8(), &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) return false;
        return parseConfigJsonObject(doc.object(), patch);
    }

    return parseConfigKeyValueString(trimmed, patch);
}

bool parseConfigFile(const QString &filePath, ServerConfigPatch &patch) {
    const QFileInfo info(filePath);
    if (!info.exists() || !info.isFile() || info.size() <= 0 || info.size() > kMaxConfigFileBytes) {
        return false;
    }
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QByteArray bytes = file.read(kMaxConfigFileBytes + 1);
    if (bytes.isEmpty() || bytes.size() > kMaxConfigFileBytes || bytes.contains('\0')) return false;

    const QString content = QString::fromUtf8(bytes);
    if (parseConfigString(content, patch)) return true;

    QSettings ini(filePath, QSettings::IniFormat);
    if (ini.status() != QSettings::NoError) return false;

    ServerConfigPatch out;
    auto readOpt = [&ini](const char *key1, const char *key2 = nullptr, const char *key3 = nullptr) -> std::optional<QString> {
        if (ini.contains(QLatin1String(key1))) return ini.value(QLatin1String(key1)).toString();
        if (key2 && ini.contains(QLatin1String(key2))) return ini.value(QLatin1String(key2)).toString();
        if (key3 && ini.contains(QLatin1String(key3))) return ini.value(QLatin1String(key3)).toString();
        return std::nullopt;
    };
    out.rendezvous = readOpt("network/rendezvous", "rv", "host");
    out.relayServer = readOpt("network/relay", "network/relayServer", "relay");
    out.serverKey = readOpt("network/serverKey", "key");
    out.accountServer = readOpt("network/accountServer", "api");
    if (!finalizeServerConfigPatch(out)) return false;
    patch = std::move(out);
    return true;
}

bool extractConfigFromName(const QString &fileOrDirName, ServerConfigPatch &patch) {
    QString raw = fileOrDirName.trimmed();
    if (raw.isEmpty()) return false;
    const qsizetype slash = std::max(raw.lastIndexOf(u'/'), raw.lastIndexOf(u'\\'));
    if (slash >= 0) {
        raw = raw.mid(slash + 1);
    }
    const QString base = stripDownloadDuplicatesAndSuffix(raw);
    if (base.isEmpty()) return false;

    static const QRegularExpression kAshcfgRe(QStringLiteral(R"re(--(ashcfg1_[A-Za-z0-9_-]+)--(?=\s*$|-))re"));
    const QRegularExpressionMatch m1 = kAshcfgRe.match(base);
    if (m1.hasMatch() && parseConfigString(m1.captured(1), patch)) {
        return true;
    }

    static const QRegularExpression kAnyAshcfgRe(QStringLiteral(R"re(--(ashcfg1_[A-Za-z0-9_-]+)--)re"));
    const QRegularExpressionMatch m1b = kAnyAshcfgRe.match(base);
    if (m1b.hasMatch() && parseConfigString(m1b.captured(1), patch)) {
        return true;
    }

    static const QRegularExpression kKvRe(QStringLiteral(R"re(-((?:host|rv)=.+)$)re"));
    const QRegularExpressionMatch m2 = kKvRe.match(base);
    if (m2.hasMatch() && parseConfigString(m2.captured(1), patch)) {
        return true;
    }
    return false;
}

QString configPatchDigest(const ServerConfigPatch &patch) {
    if (patch.empty()) return {};
    return QString::fromLatin1(
        QCryptographicHash::hash(encodeConfigPatch(patch).toUtf8(), QCryptographicHash::Sha256).toHex());
}

QList<ConfigChangeItem> computeConfigChanges(const DesktopOptions &current, const ServerConfigPatch &patch) {
    QList<ConfigChangeItem> items;
    auto fmtRendezvous = [](const QString &v) {
        const QString s = v.trimmed();
        return s.isEmpty() ? QCoreApplication::translate("ashdesk", "内置服务器") : s;
    };
    auto fmtRelay = [](const QString &v) {
        const QString s = v.trimmed();
        return s.isEmpty() ? QCoreApplication::translate("ashdesk", "自动") : s;
    };
    auto fmtKey = [](const QString &v) {
        const QString s = v.trimmed();
        return s.isEmpty() ? QCoreApplication::translate("ashdesk", "未填写") : abbreviateServerKey(s);
    };
    auto fmtApi = [](const QString &v) {
        const QString s = v.trimmed();
        return s.isEmpty() ? QCoreApplication::translate("ashdesk", "默认") : s;
    };

    if (patch.rendezvous.has_value()) {
        const QString next = patch.rendezvous->trimmed();
        const QString prev = current.rendezvous.trimmed();
        if (next != prev) {
            items.append({QCoreApplication::translate("ashdesk", "信令服务器"), fmtRendezvous(prev), fmtRendezvous(next)});
        }
    }
    if (patch.relayServer.has_value()) {
        const QString next = patch.relayServer->trimmed();
        const QString prev = current.relayServer.trimmed();
        if (next != prev) {
            items.append({QCoreApplication::translate("ashdesk", "中继服务器"), fmtRelay(prev), fmtRelay(next)});
        }
    }
    if (patch.serverKey.has_value()) {
        const QString next = patch.serverKey->trimmed();
        const QString prev = effectiveServerKey(current);
        if (next != prev) {
            items.append({QCoreApplication::translate("ashdesk", "服务器密钥"), fmtKey(prev), fmtKey(next)});
        }
    }
    if (patch.accountServer.has_value()) {
        const QString next = patch.accountServer->trimmed();
        const QString prev = current.accountServer.trimmed();
        if (next != prev) {
            items.append({QCoreApplication::translate("ashdesk", "账号服务器"), fmtApi(prev), fmtApi(next)});
        }
    }
    return items;
}

void applyConfigPatch(DesktopOptions &options, const ServerConfigPatch &patch) {
    if (patch.rendezvous.has_value()) options.rendezvous = patch.rendezvous->trimmed();
    if (patch.relayServer.has_value()) options.relayServer = patch.relayServer->trimmed();
    if (patch.serverKey.has_value()) options.serverKey = patch.serverKey->trimmed();
    if (patch.accountServer.has_value()) options.accountServer = patch.accountServer->trimmed();
    if (patch.rendezvous.has_value() && isBuiltInServer(*patch.rendezvous)) {
        options.serverKey.clear();
    }
}

bool discoverLaunchConfigPatch(const QString &applicationFilePath, const QString &presetFilePath,
                               ServerConfigPatch &patch, bool &fromServicePreset) {
    fromServicePreset = false;
    QString normalized = applicationFilePath;
    normalized.replace(u'\\', u'/');
    const QStringList segs = normalized.split(u'/', Qt::SkipEmptyParts);
    if (!segs.isEmpty() && extractConfigFromName(segs.last(), patch)) {
        return true;
    }
    if (segs.size() >= 2 && extractConfigFromName(segs.at(segs.size() - 2), patch)) {
        return true;
    }
    // macOS .app bundle: .../[<Parent>/]<BundleName>.app/Contents/MacOS/<Binary>
    if (segs.size() >= 4 && segs.at(segs.size() - 2) == QLatin1String("MacOS") &&
        segs.at(segs.size() - 3) == QLatin1String("Contents")) {
        if (extractConfigFromName(segs.at(segs.size() - 4), patch)) {
            return true;
        }
        if (segs.size() >= 5 && extractConfigFromName(segs.at(segs.size() - 5), patch)) {
            return true;
        }
    }

    if (!presetFilePath.isEmpty() && parseConfigFile(presetFilePath, patch)) {
        fromServicePreset = true;
        return true;
    }
    return false;
}

bool serviceMatchesServerOptions(const QString &serviceCmdLine, const DesktopOptions &options) {
    const QString trimmed = serviceCmdLine.trimmed();
    if (trimmed.isEmpty()) return false;
    const QStringList tokens = QProcess::splitCommand(trimmed);
    if (tokens.isEmpty()) return false;

    QString svcRv, svcRelay, svcKey;
    QString hostArgsStr;
    bool hasAny = extractHostArgsServerOptions(tokens, svcRv, svcRelay, svcKey);
    if (parseCliOptionValue(tokens, QStringLiteral("--host-args"), hostArgsStr) && !hostArgsStr.isEmpty()) {
        hasAny |= extractHostArgsServerOptions(QProcess::splitCommand(hostArgsStr), svcRv, svcRelay, svcKey);
    }
    if (!hasAny && !isBuiltInServer(options.rendezvous)) return false;

    const QString wantRv = isBuiltInServer(options.rendezvous) ? QString() : options.rendezvous.trimmed();
    const QString gotRv = isBuiltInServer(svcRv) ? QString() : svcRv.trimmed();
    if (gotRv != wantRv) return false;
    if (svcRelay.trimmed() != options.relayServer.trimmed()) return false;
    if (svcKey.trimmed() != effectiveServerKey(options)) return false;
    return true;
}

bool parseCrossServerTarget(const QString &text, NumberTarget &target, QString &error) {
    const QString trimmed = text.trimmed();
    const qsizetype atPos = trimmed.indexOf(u'@');
    if (atPos < 0) {
        error = QCoreApplication::translate("ashdesk", "地址写法不对");
        return false;
    }

    NumberTarget parsed;
    const QString left = trimmed.left(atPos);
    if (parseNumber(left, parsed.number) != 1) {
        error = QCoreApplication::translate("ashdesk", "设备代码是 9 位数字");
        return false;
    }

    const QString right = trimmed.mid(atPos + 1);
    const qsizetype qPos = right.indexOf(u'?');
    const QString hostPart = (qPos >= 0 ? right.left(qPos) : right).trimmed();
    const QString queryPart = qPos >= 0 ? right.mid(qPos + 1) : QString();

    if (hostPart.compare(QLatin1String("public"), Qt::CaseInsensitive) == 0) {
        parsed.publicServer = true;
        parsed.server = QStringLiteral("45.89.232.241:44200");
    } else {
        Endpoint ep;
        if (!parseEndpoint(hostPart, 44200, ep, error)) {
            return false;
        }
        parsed.publicServer = false;
        parsed.server = ep.address();
    }

    if (qPos >= 0) {
        if (queryPart.isEmpty()) {
            error = QCoreApplication::translate("ashdesk", "地址写法不对");
            return false;
        }
        const QStringList pairs = queryPart.split(u'&', Qt::KeepEmptyParts);
        bool seenKey = false;
        bool seenRelay = false;
        for (const QString &pair : pairs) {
            if (pair.isEmpty()) {
                error = QCoreApplication::translate("ashdesk", "地址写法不对");
                return false;
            }
            const qsizetype eq = pair.indexOf(u'=');
            if (eq <= 0) {
                error = QCoreApplication::translate("ashdesk", "地址写法不对");
                return false;
            }
            const QString paramName = pair.left(eq);
            QString decodedVal;
            if (!decodePercentPreservingPlus(pair.mid(eq + 1), decodedVal) || decodedVal.trimmed().isEmpty()) {
                error = (paramName == QLatin1String("key"))
                            ? QCoreApplication::translate("ashdesk", "服务器密钥格式不对")
                            : QCoreApplication::translate("ashdesk", "地址写法不对");
                return false;
            }
            if (paramName == QLatin1String("key")) {
                if (seenKey || parsed.publicServer || !validServerKey(decodedVal)) {
                    error = QCoreApplication::translate("ashdesk", "服务器密钥格式不对");
                    return false;
                }
                seenKey = true;
                parsed.serverKey = decodedVal.trimmed();
            } else if (paramName == QLatin1String("relay")) {
                if (seenRelay || parsed.publicServer) {
                    error = QCoreApplication::translate("ashdesk", "地址写法不对");
                    return false;
                }
                Endpoint relayEp;
                if (!parseEndpoint(decodedVal, 44200, relayEp, error)) {
                    return false;
                }
                seenRelay = true;
                parsed.relay = relayEp.address();
            } else {
                error = QCoreApplication::translate("ashdesk", "地址写法不对");
                return false;
            }
        }
    }

    error.clear();
    target = std::move(parsed);
    return true;
}

bool crossServerNeedsKeyWarning(const NumberTarget &target, const DesktopOptions &options) {
    if (target.server.isEmpty() || target.publicServer || isBuiltInServer(target.server)) {
        return false;
    }
    if (!target.serverKey.isEmpty()) {
        return false;
    }
    if (target.server == signalServer(options) && !effectiveServerKey(options).isEmpty()) {
        return false;
    }
    return true;
}

QString canonicalCrossServerTarget(const NumberTarget &target) {
    if (target.number.isEmpty()) return {};
    if (target.publicServer) {
        return target.number + QStringLiteral("@public");
    }
    if (target.server.isEmpty()) {
        return target.number;
    }
    QString out = target.number + u'@' + target.server;
    QStringList query;
    if (!target.serverKey.isEmpty()) {
        query << (QStringLiteral("key=") + QString::fromLatin1(QUrl::toPercentEncoding(target.serverKey, "+/")));
    }
    if (!target.relay.isEmpty()) {
        query << (QStringLiteral("relay=") + QString::fromLatin1(QUrl::toPercentEncoding(target.relay, "[]:.-_")));
    }
    if (!query.isEmpty()) {
        out += u'?' + query.join(u'&');
    }
    return out;
}

QString formatConnectTargetDisplay(const QString &rawTarget) {
    const QString trimmed = rawTarget.trimmed();
    const qsizetype atPos = trimmed.indexOf(u'@');
    if (atPos <= 0) return trimmed;
    const QString left = trimmed.left(atPos);
    const QString right = trimmed.mid(atPos + 1);
    const qsizetype qPos = right.indexOf(u'?');
    const QString host = (qPos >= 0 ? right.left(qPos) : right).trimmed();
    QString digits;
    const QString formattedLeft = (parseNumber(left, digits) == 1) ? groupDigits(digits) : left.trimmed();
    return formattedLeft + u'@' + host;
}

QString proxySchemeName(int proxyType) {
    switch (proxyType) {
    case 1: return QStringLiteral("socks5");
    case 2: return QStringLiteral("http");
    case 3: return QStringLiteral("https");
    default: return {};
    }
}

#ifndef ASHDESK_BUILTIN_ACCOUNT_URL
#define ASHDESK_BUILTIN_ACCOUNT_URL "https://ashdesk.com"
#endif

QString effectiveAccountBaseUrl(const DesktopOptions &options, QString *error) {
    auto fail = [&](const QString &msg) -> QString {
        if (error) *error = msg;
        return {};
    };
    QString raw = options.accountServer.trimmed();
    if (raw.isEmpty()) {
        raw = QStringLiteral(ASHDESK_BUILTIN_ACCOUNT_URL).trimmed();
    }
    if (raw.isEmpty()) {
        if (error) error->clear();
        return {};
    }
    while (raw.endsWith(u'/')) raw.chop(1);
    const QUrl url(raw, QUrl::StrictMode);
    if (!url.isValid() || url.host().trimmed().isEmpty() || !url.userInfo().isEmpty() || url.hasQuery() ||
        url.hasFragment()) {
        return fail(QCoreApplication::translate("ashdesk", "地址写法不对"));
    }
    const QString scheme = url.scheme().toLower();
    if (scheme == QLatin1String("http")) {
        if (!isLoopbackHost(url.host())) {
            return fail(QCoreApplication::translate("ashdesk", "账号服务器必须使用 https://"));
        }
    } else if (scheme != QLatin1String("https")) {
        return fail(QCoreApplication::translate("ashdesk", "地址写法不对"));
    }
    if (error) error->clear();
    return url.toString(QUrl::RemoveUserInfo | QUrl::RemoveQuery | QUrl::RemoveFragment);
}

std::optional<int> stripProxySchemePrefix(QString &addressText) {
    const QString s = addressText.trimmed();
    const struct {
        QLatin1String prefix;
        int type;
    } prefixes[] = {
        {QLatin1String("socks5h://"), 1},
        {QLatin1String("socks5://"), 1},
        {QLatin1String("https://"), 3},
        {QLatin1String("http://"), 2},
    };
    for (const auto &entry : prefixes) {
        if (s.startsWith(entry.prefix, Qt::CaseInsensitive)) {
            addressText = s.mid(entry.prefix.size()).trimmed();
            return entry.type;
        }
    }
    return std::nullopt;
}

bool validProxyAddress(const QString &text, QString *normalized, QString *error) {
    const QString s = text.trimmed();
    const QString formatErr = QCoreApplication::translate("ashdesk", "写成 主机:端口，如 127.0.0.1:1080；IPv6 写成 [::1]:1080");
    const QString portErr = QCoreApplication::translate("ashdesk", "端口要在 1～65535 之间");
    auto fail = [&](const QString &msg) {
        if (error) *error = msg;
        return false;
    };

    if (s.isEmpty() || s.contains(QLatin1String("://")) || s.contains(u'/') || s.contains(u'?') ||
        s.contains(u'#') || s.contains(u'@') || s.contains(u'%')) {
        return fail(formatErr);
    }
    for (const QChar c : s) {
        if (c.isSpace() || c < QChar(0x21) || c > QChar(0x7E)) {
            return fail(formatErr);
        }
    }

    QString hostPart;
    QString portPart;
    if (s.startsWith(u'[')) {
        const qsizetype close = s.indexOf(u']');
        if (close <= 1 || close + 1 >= s.size() || s.at(close + 1) != u':') {
            return fail(formatErr);
        }
        hostPart = s.mid(1, close - 1);
        portPart = s.mid(close + 2);
        QHostAddress addr;
        if (!addr.setAddress(hostPart) || addr.protocol() != QAbstractSocket::IPv6Protocol) {
            return fail(formatErr);
        }
    } else {
        const qsizetype colon = s.lastIndexOf(u':');
        if (colon <= 0 || s.left(colon).contains(u':')) {
            return fail(formatErr);
        }
        hostPart = s.left(colon);
        portPart = s.mid(colon + 1);
        if (hostPart.size() > 255 || hostPart.contains(u'*') || hostPart.contains(u'[') || hostPart.contains(u']')) {
            return fail(formatErr);
        }
        Endpoint ep;
        QString epErr;
        if (!parseEndpoint(hostPart, 1080, ep, epErr)) {
            return fail(formatErr);
        }
    }

    bool ok = false;
    const int port = portPart.toInt(&ok);
    if (portPart.isEmpty() || !std::all_of(portPart.cbegin(), portPart.cend(), [](QChar c) { return c >= u'0' && c <= u'9'; }) ||
        !ok || port < 1 || port > 65535) {
        return fail(portErr);
    }

    if (normalized) {
        Endpoint normEp;
        QString normErr;
        if (parseEndpoint(s, port, normEp, normErr)) {
            *normalized = normEp.address();
        } else {
            *normalized = s;
        }
    }
    if (error) error->clear();
    return true;
}

bool isProxyActive(const DesktopOptions &options) {
    return options.proxyType >= 1 && options.proxyType <= 3 && validProxyAddress(options.proxyAddress);
}

bool isLoopbackHost(const QString &host) {
    const QString h = host.trimmed();
    if (h.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0) {
        return true;
    }
    QHostAddress addr;
    return addr.setAddress(h) && addr.isLoopback();
}

void appendProxyArguments(QStringList &arguments, const DesktopOptions &options, const QString &proxyStorePath) {
    const QString scheme = proxySchemeName(options.proxyType);
    QString normAddr;
    if (scheme.isEmpty() || !validProxyAddress(options.proxyAddress, &normAddr)) {
        return;
    }
    arguments << QStringLiteral("--proxy") << (scheme + QStringLiteral("://") + normAddr);
    if (!options.proxyUsername.trimmed().isEmpty()) {
        arguments << QStringLiteral("--proxy-user") << options.proxyUsername.trimmed();
    }
    if (options.proxyPasswordSaved) {
        arguments << QStringLiteral("--proxy-pass-stored");
        if (!proxyStorePath.trimmed().isEmpty()) {
            arguments << QStringLiteral("--proxy-store") << proxyStorePath.trimmed();
        }
    }
}

void appendTransportArguments(QStringList &arguments, const DesktopOptions &options) {
    if (options.useWebSocket) {
        arguments << QStringLiteral("--ws");
    } else if (options.disableUdp) {
        arguments << QStringLiteral("--disable-udp");
    }
    if (options.allowInsecureTls) {
        arguments << QStringLiteral("--insecure-tls");
    }
}

void appendLocalHostOptions(QStringList &arguments, const QString &localHost, const QString &localName) {
    const QString cleanHost = localHost.trimmed();
    if (cleanHost.isEmpty()) return;
    arguments << QStringLiteral("--local-host") << cleanHost;
    const QString cleanName = localName.trimmed().isEmpty() ? QStringLiteral("AshDesk") : localName.trimmed();
    arguments << QStringLiteral("--local-name") << cleanName;
}

void appendOpenInWindowOption(QStringList &arguments, bool openInNewWindow) {
    if (openInNewWindow) {
        arguments << QStringLiteral("--open-in") << QStringLiteral("window");
    }
}

QString displaySaveDir(const QString &customDir, bool isVideo) {
    const QString clean = customDir.trimmed();
    const QString defaultParent = QStandardPaths::writableLocation(
        isVideo ? QStandardPaths::MoviesLocation : QStandardPaths::PicturesLocation);
    const QString defaultFull = defaultParent.isEmpty()
                                    ? QString()
                                    : QDir::cleanPath(QDir(defaultParent).filePath(QStringLiteral("AshDesk")));
    const QString normCustom = QDir::cleanPath(QDir::fromNativeSeparators(clean));
#ifdef Q_OS_WIN
    const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
    if (!clean.isEmpty() && (defaultFull.isEmpty() || QString::compare(normCustom, defaultFull, cs) != 0)) {
        return QDir::toNativeSeparators(clean);
    }
    return QDir::toNativeSeparators(isVideo ? QCoreApplication::translate("ashdesk", "视频/AshDesk")
                                            : QCoreApplication::translate("ashdesk", "图片/AshDesk"));
}

} // namespace ashdesk
