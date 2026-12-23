#include "settings_sync_codec.h"

#include "e2ee_crypto.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QSet>
#include <QUuid>
#include <QtEndian>
#include <algorithm>

namespace ashdesk {
namespace {

constexpr char kSettingsAadPrefix[] = "ashdesk-cfg-v1";

QByteArray accountId16Bytes(const QString &accountId) {
    const QUuid uuid = QUuid::fromString(accountId.trimmed());
    if (!uuid.isNull()) {
        return uuid.toRfc4122();
    }
    return QCryptographicHash::hash(accountId.toUtf8(), QCryptographicHash::Sha256).left(16);
}

const QSet<QString> &hardExcludedKeys() {
    static const QSet<QString> keys{
        QStringLiteral("accountServer"),
        QStringLiteral("allowInsecureTls"),
        QStringLiteral("allowForceVirtual"),
        QStringLiteral("allowForceVirtualDisplay"),
        QStringLiteral("virtualDisplay"),
        QStringLiteral("keyFile"),
        QStringLiteral("screenshotDir"),
        QStringLiteral("recordDir"),
        QStringLiteral("audioDevice"),
        QStringLiteral("audioDeviceName"),
        QStringLiteral("port"),
        QStringLiteral("forwardAllow"),
        QStringLiteral("forward"),
        QStringLiteral("socks5"),
        QStringLiteral("authentication"),
        QStringLiteral("confirm"),
        QStringLiteral("reconfirm"),
        QStringLiteral("totp"),
        QStringLiteral("numberHost"),
        QStringLiteral("hostControl"),
        QStringLiteral("clipboard"),
        QStringLiteral("files"),
        QStringLiteral("defaultDevicePerms"),
        QStringLiteral("allowCurtain"),
        QStringLiteral("lockAfterSession"),
        QStringLiteral("whitelistOn"),
        QStringLiteral("whitelist"),
        QStringLiteral("wakeOnLan"),
        QStringLiteral("portMap"),
        QStringLiteral("portMapAsked"),
        QStringLiteral("portMapPending"),
        QStringLiteral("viewOnly"),
        QStringLiteral("proxyPasswordSaved"),
        QStringLiteral("accountAutoSync"),
        QStringLiteral("syncDevices"),
        QStringLiteral("syncBasic"),
        QStringLiteral("syncAdvanced"),
        QStringLiteral("syncSecrets"),
    };
    return keys;
}

const QSet<QString> &basicWhitelistKeys() {
    static const QSet<QString> keys{
        QStringLiteral("theme"),
        QStringLiteral("material"),
        QStringLiteral("reduceTransparency"),
        QStringLiteral("reduceMotion"),
        QStringLiteral("language"),
        QStringLiteral("deviceView"),
        QStringLiteral("fps"),
        QStringLiteral("bitrate"),
        QStringLiteral("qualityPreset"),
        QStringLiteral("textTiles"),
        QStringLiteral("yuv444"),
        QStringLiteral("metered"),
        QStringLiteral("audio"),
        QStringLiteral("microphone"),
        QStringLiteral("grabKeys"),
        QStringLiteral("kbdMode"),
        QStringLiteral("localIme"),
        QStringLiteral("autoCheckUpdate"),
        QStringLiteral("autoUpdateAfterSession"),
        QStringLiteral("shortcuts_win"),
        QStringLiteral("shortcuts_mac"),
    };
    return keys;
}

const QSet<QString> &advancedWhitelistKeys() {
    static const QSet<QString> keys{
        QStringLiteral("rendezvous"),
        QStringLiteral("relayServer"),
        QStringLiteral("serverKey"),
        QStringLiteral("proxyType"),
        QStringLiteral("proxyAddress"),
        QStringLiteral("proxyUsername"),
        QStringLiteral("useWebSocket"),
        QStringLiteral("disableUdp"),
        QStringLiteral("lanDiscovery"),
    };
    return keys;
}

QJsonObject shortcutsToJson(const QMap<QString, QString> &map) {
    QJsonObject obj;
    for (auto it = map.cbegin(); it != map.cend(); ++it) {
        obj.insert(it.key(), it.value());
    }
    return obj;
}

QMap<QString, QString> jsonToSanitizedShortcuts(const QJsonObject &obj, ShortcutPlatform platform) {
    QMap<QString, QString> raw;
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        if (it.value().isString()) {
            raw.insert(it.key(), it.value().toString());
        }
    }
    return sanitizeShortcuts(raw, platform);
}

QString formatBoolText(bool on) {
    return on ? QCoreApplication::translate("ashdesk", "开启") : QCoreApplication::translate("ashdesk", "关闭");
}

QString formatShortcutMapSummary(const QJsonValue &val) {
    if (!val.isObject()) return QCoreApplication::translate("ashdesk", "默认");
    const QJsonObject obj = val.toObject();
    if (obj.isEmpty()) return QCoreApplication::translate("ashdesk", "默认");
    return QCoreApplication::translate("ashdesk", "已自定义 %1 项").arg(obj.size());
}

std::optional<int> parseJsonSchemaVersion(const QJsonObject &obj) {
    if (!obj.contains(QStringLiteral("schema_version"))) {
        return static_cast<int>(kSettingsSyncSchemaVersion);
    }
    const QJsonValue val = obj.value(QStringLiteral("schema_version"));
    if (!val.isDouble()) return std::nullopt;
    const double d = val.toDouble();
    if (d < 1.0 || d > 65535.0 || static_cast<double>(static_cast<int>(d)) != d) {
        return std::nullopt;
    }
    return static_cast<int>(d);
}

} // namespace

QByteArray SettingsSyncCodec::buildAad(const QString &accountId, SettingsCategory category, uint32_t cfgKeyEpoch,
                                       uint16_t schemaVersion, uint64_t targetVersion) {
    QByteArray aad;
    aad.reserve(14 + 16 + 1 + 4 + 2 + 8);
    aad.append(kSettingsAadPrefix, static_cast<qsizetype>(sizeof(kSettingsAadPrefix) - 1));
    aad.append(accountId16Bytes(accountId));
    aad.append(static_cast<char>(static_cast<uint8_t>(category)));

    char epochBuf[4]{};
    qToBigEndian(cfgKeyEpoch, epochBuf);
    aad.append(epochBuf, 4);

    char schemaBuf[2]{};
    qToBigEndian(schemaVersion, schemaBuf);
    aad.append(schemaBuf, 2);

    char verBuf[8]{};
    qToBigEndian(targetVersion, verBuf);
    aad.append(verBuf, 8);
    return aad;
}

QByteArray SettingsSyncCodec::sealPayload(const QJsonObject &payload, const QString &accountId,
                                          SettingsCategory category, QByteArrayView kCfg32, uint32_t cfgKeyEpoch,
                                          uint64_t targetVersion) {
    QJsonObject docObj = payload;
    docObj.insert(QStringLiteral("schema_version"), static_cast<int>(kSettingsSyncSchemaVersion));
    const QByteArray plain = QJsonDocument(docObj).toJson(QJsonDocument::Compact);
    const QByteArray aad = buildAad(accountId, category, cfgKeyEpoch, kSettingsSyncSchemaVersion, targetVersion);
    return aeadSeal(kCfg32, plain, aad);
}

SettingsParseStatus SettingsSyncCodec::openPayload(QByteArrayView ciphertext, const QString &accountId,
                                                   SettingsCategory category, QByteArrayView kCfg32,
                                                   uint32_t cfgKeyEpoch, uint64_t targetVersion,
                                                   QJsonObject &payloadOut, uint16_t *schemaVersionOut,
                                                   uint16_t aadSchemaVersion) {
    if (schemaVersionOut) *schemaVersionOut = kSettingsSyncSchemaVersion;
    if (aadSchemaVersion > kSettingsSyncSchemaVersion) {
        if (schemaVersionOut) *schemaVersionOut = aadSchemaVersion;
        return SettingsParseStatus::UnsupportedFutureSchema;
    }
    if (aadSchemaVersion == 0) {
        return SettingsParseStatus::MalformedJson;
    }
    if (ciphertext.isEmpty() || ciphertext.size() > kSettingsMaxCiphertextBytes || kCfg32.size() != 32 ||
        cfgKeyEpoch == 0) {
        return SettingsParseStatus::DecryptFailed;
    }

    const QByteArray aad = buildAad(accountId, category, cfgKeyEpoch, aadSchemaVersion, targetVersion);
    const std::optional<QByteArray> plainOpt = aeadOpen(kCfg32, ciphertext, aad);
    if (!plainOpt.has_value()) {
        return SettingsParseStatus::DecryptFailed;
    }

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(*plainOpt, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return SettingsParseStatus::MalformedJson;
    }

    const QJsonObject obj = doc.object();
    const std::optional<int> sv = parseJsonSchemaVersion(obj);
    if (!sv.has_value()) {
        return SettingsParseStatus::MalformedJson;
    }
    if (schemaVersionOut) *schemaVersionOut = static_cast<uint16_t>(*sv);
    if (*sv > static_cast<int>(kSettingsSyncSchemaVersion)) {
        return SettingsParseStatus::UnsupportedFutureSchema;
    }

    payloadOut = obj;
    return SettingsParseStatus::Ok;
}

bool SettingsSyncCodec::isHardExcludedKey(const QString &key) {
    return hardExcludedKeys().contains(key);
}

QJsonObject SettingsSyncCodec::exportBasicJson(const DesktopOptions &options, const QJsonObject &unknownFields) {
    QJsonObject obj;
    for (auto it = unknownFields.constBegin(); it != unknownFields.constEnd(); ++it) {
        if (it.key() == QLatin1String("schema_version") || isHardExcludedKey(it.key()) ||
            basicWhitelistKeys().contains(it.key()) || advancedWhitelistKeys().contains(it.key())) {
            continue;
        }
        obj.insert(it.key(), it.value());
    }

    obj.insert(QStringLiteral("schema_version"), static_cast<int>(kSettingsSyncSchemaVersion));
    obj.insert(QStringLiteral("theme"), std::clamp(options.theme, 0, 2));
    obj.insert(QStringLiteral("material"), std::clamp(options.material, 0, 3));
    obj.insert(QStringLiteral("reduceTransparency"), options.reduceTransparency);
    obj.insert(QStringLiteral("reduceMotion"), options.reduceMotion);
    obj.insert(QStringLiteral("language"), std::clamp(options.language, 0, 2));
    obj.insert(QStringLiteral("deviceView"), std::clamp(options.deviceView, 0, 1));
    obj.insert(QStringLiteral("fps"), std::clamp(options.fps, 30, 144));
    obj.insert(QStringLiteral("bitrate"), std::clamp(options.bitrate, 5, 100));
    obj.insert(QStringLiteral("qualityPreset"), std::clamp(options.qualityPreset, 0, kQualityPresetLast));
    obj.insert(QStringLiteral("textTiles"), options.textTiles);
    obj.insert(QStringLiteral("yuv444"), options.yuv444);
    obj.insert(QStringLiteral("metered"), options.metered);
    obj.insert(QStringLiteral("audio"), options.audio);
    obj.insert(QStringLiteral("microphone"), options.microphone);
    obj.insert(QStringLiteral("grabKeys"), std::clamp(options.grabKeys, 0, 2));
    obj.insert(QStringLiteral("kbdMode"), std::clamp(options.kbdMode, 0, 1));
    obj.insert(QStringLiteral("localIme"), options.localIme);
    obj.insert(QStringLiteral("autoCheckUpdate"), options.autoCheckUpdate);
    obj.insert(QStringLiteral("autoUpdateAfterSession"), options.autoUpdateAfterSession);
    obj.insert(QStringLiteral("shortcuts_win"), shortcutsToJson(options.shortcutsWin));
    obj.insert(QStringLiteral("shortcuts_mac"), shortcutsToJson(options.shortcutsMac));
    return obj;
}

bool SettingsSyncCodec::applyBasicJson(const QJsonObject &json, DesktopOptions &options,
                                       QJsonObject *unknownFieldsOut, ShortcutPlatform currentOs) {
    const std::optional<int> sv = parseJsonSchemaVersion(json);
    if (!sv.has_value() || *sv > static_cast<int>(kSettingsSyncSchemaVersion)) {
        return false;
    }

    QJsonObject preservedUnknown;
    for (auto it = json.constBegin(); it != json.constEnd(); ++it) {
        const QString &k = it.key();
        if (k == QLatin1String("schema_version") || isHardExcludedKey(k) || advancedWhitelistKeys().contains(k)) {
            continue;
        }
        if (!basicWhitelistKeys().contains(k)) {
            preservedUnknown.insert(k, it.value());
        }
    }
    if (unknownFieldsOut) *unknownFieldsOut = preservedUnknown;

    auto readInt = [&](const QString &k, int lo, int hi, int &dest) {
        if (json.contains(k) && json.value(k).isDouble()) {
            dest = std::clamp(json.value(k).toInt(), lo, hi);
        }
    };
    auto readBool = [&](const QString &k, bool &dest) {
        if (json.contains(k) && json.value(k).isBool()) {
            dest = json.value(k).toBool();
        }
    };

    readInt(QStringLiteral("theme"), 0, 2, options.theme);
    readInt(QStringLiteral("material"), 0, 3, options.material);
    readBool(QStringLiteral("reduceTransparency"), options.reduceTransparency);
    readBool(QStringLiteral("reduceMotion"), options.reduceMotion);
    readInt(QStringLiteral("language"), 0, 2, options.language);
    readInt(QStringLiteral("deviceView"), 0, 1, options.deviceView);
    readInt(QStringLiteral("fps"), 30, 144, options.fps);
    readInt(QStringLiteral("bitrate"), 5, 100, options.bitrate);
    readInt(QStringLiteral("qualityPreset"), 0, kQualityPresetLast, options.qualityPreset);   // 12-12 及以前的版本收到 3–5（极帧、极清、超清）都夹成 2（流畅）
    readBool(QStringLiteral("textTiles"), options.textTiles);
    readBool(QStringLiteral("yuv444"), options.yuv444);
    readBool(QStringLiteral("metered"), options.metered);
    readBool(QStringLiteral("audio"), options.audio);
    readBool(QStringLiteral("microphone"), options.microphone);
    readInt(QStringLiteral("grabKeys"), 0, 2, options.grabKeys);
    const bool hasKbd = json.contains(QStringLiteral("kbdMode")) && json.value(QStringLiteral("kbdMode")).isDouble();
    const bool hasIme = json.contains(QStringLiteral("localIme")) && json.value(QStringLiteral("localIme")).isBool();
    if (hasKbd) {
        options.kbdMode = std::clamp(json.value(QStringLiteral("kbdMode")).toInt(), 0, 1);
        options.localIme = (options.kbdMode == 1);
    } else if (hasIme) {
        options.localIme = json.value(QStringLiteral("localIme")).toBool();
        options.kbdMode = options.localIme ? 1 : 0;
    }
    readBool(QStringLiteral("autoCheckUpdate"), options.autoCheckUpdate);
    readBool(QStringLiteral("autoUpdateAfterSession"), options.autoUpdateAfterSession);

    if (json.contains(QStringLiteral("shortcuts_win")) && json.value(QStringLiteral("shortcuts_win")).isObject()) {
        options.shortcutsWin =
            jsonToSanitizedShortcuts(json.value(QStringLiteral("shortcuts_win")).toObject(), ShortcutPlatform::Windows);
    }
    if (json.contains(QStringLiteral("shortcuts_mac")) && json.value(QStringLiteral("shortcuts_mac")).isObject()) {
        options.shortcutsMac =
            jsonToSanitizedShortcuts(json.value(QStringLiteral("shortcuts_mac")).toObject(), ShortcutPlatform::Mac);
    }
    (void)currentOs;
    return true;
}

QJsonObject SettingsSyncCodec::exportAdvancedJson(const DesktopOptions &options, const QJsonObject &unknownFields) {
    QJsonObject obj;
    for (auto it = unknownFields.constBegin(); it != unknownFields.constEnd(); ++it) {
        if (it.key() == QLatin1String("schema_version") || isHardExcludedKey(it.key()) ||
            basicWhitelistKeys().contains(it.key()) || advancedWhitelistKeys().contains(it.key())) {
            continue;
        }
        obj.insert(it.key(), it.value());
    }

    obj.insert(QStringLiteral("schema_version"), static_cast<int>(kSettingsSyncSchemaVersion));
    obj.insert(QStringLiteral("rendezvous"), options.rendezvous.trimmed());
    obj.insert(QStringLiteral("relayServer"), options.relayServer.trimmed());
    obj.insert(QStringLiteral("serverKey"), options.serverKey.trimmed());
    obj.insert(QStringLiteral("proxyType"), std::clamp(options.proxyType, 0, 3));
    obj.insert(QStringLiteral("proxyAddress"), options.proxyAddress.trimmed());
    obj.insert(QStringLiteral("proxyUsername"), options.proxyUsername.trimmed());
    obj.insert(QStringLiteral("useWebSocket"), options.useWebSocket);
    obj.insert(QStringLiteral("disableUdp"), options.disableUdp);
    obj.insert(QStringLiteral("lanDiscovery"), options.lanDiscovery);
    return obj;
}

bool SettingsSyncCodec::applyAdvancedJson(const QJsonObject &json, DesktopOptions &options,
                                          QJsonObject *unknownFieldsOut) {
    const std::optional<int> sv = parseJsonSchemaVersion(json);
    if (!sv.has_value() || *sv > static_cast<int>(kSettingsSyncSchemaVersion)) {
        return false;
    }

    QJsonObject preservedUnknown;
    for (auto it = json.constBegin(); it != json.constEnd(); ++it) {
        const QString &k = it.key();
        if (k == QLatin1String("schema_version") || isHardExcludedKey(k) || basicWhitelistKeys().contains(k)) {
            continue;
        }
        if (!advancedWhitelistKeys().contains(k)) {
            preservedUnknown.insert(k, it.value());
        }
    }
    if (unknownFieldsOut) *unknownFieldsOut = preservedUnknown;

    if (json.contains(QStringLiteral("rendezvous")) && json.value(QStringLiteral("rendezvous")).isString()) {
        const QString v = json.value(QStringLiteral("rendezvous")).toString().trimmed();
        Endpoint ep;
        QString err;
        if (v.isEmpty() || parseEndpoint(v, 44200, ep, err)) {
            options.rendezvous = v;
        }
    }
    if (json.contains(QStringLiteral("relayServer")) && json.value(QStringLiteral("relayServer")).isString()) {
        const QString v = json.value(QStringLiteral("relayServer")).toString().trimmed();
        Endpoint ep;
        QString err;
        if (v.isEmpty() || parseEndpoint(v, 44200, ep, err)) {
            options.relayServer = v;
        }
    }
    if (json.contains(QStringLiteral("serverKey")) && json.value(QStringLiteral("serverKey")).isString()) {
        const QString v = json.value(QStringLiteral("serverKey")).toString().trimmed();
        if (v.isEmpty() || validServerKey(v)) {
            options.serverKey = v;
        }
    }
    if (json.contains(QStringLiteral("proxyType")) && json.value(QStringLiteral("proxyType")).isDouble()) {
        options.proxyType = std::clamp(json.value(QStringLiteral("proxyType")).toInt(), 0, 3);
    }
    if (json.contains(QStringLiteral("proxyAddress")) && json.value(QStringLiteral("proxyAddress")).isString()) {
        const QString v = json.value(QStringLiteral("proxyAddress")).toString().trimmed();
        QString normalized;
        QString err;
        if (v.isEmpty()) {
            options.proxyAddress.clear();
        } else if (validProxyAddress(v, &normalized, &err)) {
            options.proxyAddress = normalized;
        }
    }
    if (json.contains(QStringLiteral("proxyUsername")) && json.value(QStringLiteral("proxyUsername")).isString()) {
        const QString v = json.value(QStringLiteral("proxyUsername")).toString().trimmed();
        if (v.toUtf8().size() <= 255) {
            options.proxyUsername = v;
        }
    }
    if (json.contains(QStringLiteral("useWebSocket")) && json.value(QStringLiteral("useWebSocket")).isBool()) {
        options.useWebSocket = json.value(QStringLiteral("useWebSocket")).toBool();
    }
    if (json.contains(QStringLiteral("disableUdp")) && json.value(QStringLiteral("disableUdp")).isBool()) {
        options.disableUdp = json.value(QStringLiteral("disableUdp")).toBool();
    }
    if (json.contains(QStringLiteral("lanDiscovery")) && json.value(QStringLiteral("lanDiscovery")).isBool()) {
        options.lanDiscovery = json.value(QStringLiteral("lanDiscovery")).toBool();
    }
    return true;
}

bool SettingsSyncCodec::isAllBasicDefault(const DesktopOptions &options, ShortcutPlatform currentOs) {
    const DesktopOptions def;
    return options.theme == def.theme && options.material == def.material &&
           options.reduceTransparency == def.reduceTransparency && options.reduceMotion == def.reduceMotion &&
           options.language == def.language && options.deviceView == def.deviceView && options.fps == def.fps &&
           options.bitrate == def.bitrate && options.qualityPreset == def.qualityPreset &&
           options.textTiles == def.textTiles && options.yuv444 == def.yuv444 && options.metered == def.metered &&
           options.audio == def.audio && options.microphone == def.microphone && options.grabKeys == def.grabKeys &&
           options.kbdMode == def.kbdMode && options.localIme == def.localIme &&
           options.autoCheckUpdate == def.autoCheckUpdate &&
           options.autoUpdateAfterSession == def.autoUpdateAfterSession && options.shortcuts(currentOs).isEmpty();
}

bool SettingsSyncCodec::isAllAdvancedDefault(const DesktopOptions &options) {
    const DesktopOptions def;
    return options.rendezvous.trimmed() == def.rendezvous && options.relayServer.trimmed() == def.relayServer &&
           options.serverKey.trimmed() == def.serverKey && options.proxyType == def.proxyType &&
           options.proxyAddress.trimmed() == def.proxyAddress && options.proxyUsername.trimmed() == def.proxyUsername &&
           options.useWebSocket == def.useWebSocket && options.disableUdp == def.disableUdp &&
           options.lanDiscovery == def.lanDiscovery;
}

QString SettingsSyncCodec::settingDisplayLabel(const QString &key) {
    if (key == QLatin1String("theme")) return QCoreApplication::translate("ashdesk", "外观");
    if (key == QLatin1String("material")) return QCoreApplication::translate("ashdesk", "玻璃材质");
    if (key == QLatin1String("reduceTransparency")) return QCoreApplication::translate("ashdesk", "降低透明度");
    if (key == QLatin1String("reduceMotion")) return QCoreApplication::translate("ashdesk", "降低动效");
    if (key == QLatin1String("language")) return QCoreApplication::translate("ashdesk", "语言");
    if (key == QLatin1String("deviceView")) return QCoreApplication::translate("ashdesk", "设备视图");
    if (key == QLatin1String("fps")) return QCoreApplication::translate("ashdesk", "帧率上限");
    if (key == QLatin1String("bitrate")) return QCoreApplication::translate("ashdesk", "码率上限");
    if (key == QLatin1String("qualityPreset")) return QCoreApplication::translate("ashdesk", "画质预设");
    if (key == QLatin1String("textTiles")) return QCoreApplication::translate("ashdesk", "文字清晰增强");
    if (key == QLatin1String("yuv444")) return QCoreApplication::translate("ashdesk", "全彩 4:4:4");
    if (key == QLatin1String("metered")) return QCoreApplication::translate("ashdesk", "省流模式");
    if (key == QLatin1String("audio")) return QCoreApplication::translate("ashdesk", "同步播放声音");
    if (key == QLatin1String("microphone")) return QCoreApplication::translate("ashdesk", "同步麦克风");
    if (key == QLatin1String("grabKeys")) return QCoreApplication::translate("ashdesk", "系统快捷键");
    if (key == QLatin1String("kbdMode")) return QCoreApplication::translate("ashdesk", "键盘映射");
    if (key == QLatin1String("localIme")) return QCoreApplication::translate("ashdesk", "输入法联动");
    if (key == QLatin1String("autoCheckUpdate")) return QCoreApplication::translate("ashdesk", "自动检查更新");
    if (key == QLatin1String("autoUpdateAfterSession")) {
        return QCoreApplication::translate("ashdesk", "会话结束后自动更新");
    }
    if (key == QLatin1String("shortcuts_win") || key == QLatin1String("shortcuts_mac")) {
        return QCoreApplication::translate("ashdesk", "快捷键");
    }
    if (key == QLatin1String("rendezvous")) return QCoreApplication::translate("ashdesk", "信令服务器");
    if (key == QLatin1String("relayServer")) return QCoreApplication::translate("ashdesk", "中继服务器");
    if (key == QLatin1String("serverKey")) return QCoreApplication::translate("ashdesk", "服务器密钥");
    if (key == QLatin1String("proxyType")) return QCoreApplication::translate("ashdesk", "联网代理类型");
    if (key == QLatin1String("proxyAddress")) return QCoreApplication::translate("ashdesk", "代理地址");
    if (key == QLatin1String("proxyUsername")) return QCoreApplication::translate("ashdesk", "代理用户名");
    if (key == QLatin1String("useWebSocket")) return QCoreApplication::translate("ashdesk", "使用 WebSocket");
    if (key == QLatin1String("disableUdp")) return QCoreApplication::translate("ashdesk", "禁用 UDP");
    if (key == QLatin1String("lanDiscovery")) return QCoreApplication::translate("ashdesk", "局域网发现");
    return key;
}

QString SettingsSyncCodec::formatSettingValue(const QString &key, const QJsonValue &value) {
    if (value.isUndefined() || value.isNull()) {
        return QCoreApplication::translate("ashdesk", "默认");
    }
    if (value.isBool()) {
        return formatBoolText(value.toBool());
    }
    if (key == QLatin1String("theme")) {
        const int v = value.toInt();
        if (v == 1) return QCoreApplication::translate("ashdesk", "浅色");
        if (v == 2) return QCoreApplication::translate("ashdesk", "深色");
        return QCoreApplication::translate("ashdesk", "跟随系统");
    }
    if (key == QLatin1String("material")) {
        const int v = value.toInt();
        if (v == 0) return QCoreApplication::translate("ashdesk", "实色");
        if (v == 1) return QCoreApplication::translate("ashdesk", "磨砂");
        if (v == 3) return QCoreApplication::translate("ashdesk", "色散");
        return QCoreApplication::translate("ashdesk", "液态玻璃");
    }
    if (key == QLatin1String("kbdMode")) {
        return value.toInt() == 0 ? QCoreApplication::translate("ashdesk", "按键位")
                                  : QCoreApplication::translate("ashdesk", "按字符");
    }
    if (key == QLatin1String("grabKeys")) {
        const int v = value.toInt();
        if (v == 1) return QCoreApplication::translate("ashdesk", "对方");
        if (v == 2) return QCoreApplication::translate("ashdesk", "本机");
        return QCoreApplication::translate("ashdesk", "仅全屏时给对方");
    }
    if (key == QLatin1String("deviceView")) {
        return value.toInt() == 1 ? QCoreApplication::translate("ashdesk", "卡片")
                                  : QCoreApplication::translate("ashdesk", "列表");
    }
    if (key == QLatin1String("language")) {
        const int v = value.toInt();
        if (v == 1) return QCoreApplication::translate("ashdesk", "简体中文");
        if (v == 2) return QStringLiteral("English");
        return QCoreApplication::translate("ashdesk", "跟随系统");
    }
    if (key == QLatin1String("qualityPreset")) {
        const int v = value.toInt();
        if (v == 0) return QCoreApplication::translate("ashdesk", "高清");
        if (v == 2) return QCoreApplication::translate("ashdesk", "流畅");
        if (v == 3) return QCoreApplication::translate("ashdesk", "极帧");
        if (v == 4) return QCoreApplication::translate("ashdesk", "极清");
        if (v == 5) return QCoreApplication::translate("ashdesk", "超清");
        return QCoreApplication::translate("ashdesk", "清晰");
    }
    if (key == QLatin1String("fps")) {
        return QStringLiteral("%1 FPS").arg(value.toInt());
    }
    if (key == QLatin1String("bitrate")) {
        return QStringLiteral("%1 Mb/s").arg(value.toInt());
    }
    if (key == QLatin1String("proxyType")) {
        const int v = value.toInt();
        if (v == 1) return QStringLiteral("SOCKS5");
        if (v == 2) return QStringLiteral("HTTP");
        if (v == 3) return QStringLiteral("HTTPS");
        return QCoreApplication::translate("ashdesk", "不使用");
    }
    if (key == QLatin1String("shortcuts_win") || key == QLatin1String("shortcuts_mac")) {
        return formatShortcutMapSummary(value);
    }
    if (key == QLatin1String("serverKey")) {
        const QString s = value.toString().trimmed();
        return s.isEmpty() ? QCoreApplication::translate("ashdesk", "默认") : abbreviateServerKey(s);
    }
    if (value.isString()) {
        const QString s = value.toString().trimmed();
        return s.isEmpty() ? QCoreApplication::translate("ashdesk", "默认") : s;
    }
    if (value.isDouble()) {
        return QString::number(value.toInt());
    }
    return {};
}

SettingsMergeResult SettingsSyncCodec::mergeThreeWay(SettingsCategory, const QJsonObject &localJson,
                                                     const QJsonObject &remoteJson, const QJsonObject &baseJson,
                                                     const QString &remoteDeviceName) {
    SettingsMergeResult out;
    out.mergedJson = localJson;
    out.mergedJson.insert(QStringLiteral("schema_version"), static_cast<int>(kSettingsSyncSchemaVersion));

    QSet<QString> allKeys;
    for (auto it = localJson.constBegin(); it != localJson.constEnd(); ++it) allKeys.insert(it.key());
    for (auto it = remoteJson.constBegin(); it != remoteJson.constEnd(); ++it) allKeys.insert(it.key());
    for (auto it = baseJson.constBegin(); it != baseJson.constEnd(); ++it) allKeys.insert(it.key());
    allKeys.remove(QStringLiteral("schema_version"));

    const QString peerName =
        remoteDeviceName.trimmed().isEmpty() ? QCoreApplication::translate("ashdesk", "另一台设备") : remoteDeviceName;

    for (const QString &k : allKeys) {
        if (isHardExcludedKey(k)) {
            out.mergedJson.remove(k);
            continue;
        }
        const bool inLocal = localJson.contains(k);
        const bool inRemote = remoteJson.contains(k);
        const QJsonValue vLocal = localJson.value(k);
        const QJsonValue vRemote = remoteJson.value(k);

        if (baseJson.isEmpty()) {
            if (inLocal == inRemote && vLocal == vRemote) {
                if (inLocal) out.mergedJson.insert(k, vLocal);
                continue;
            }
            SettingsSettingConflict c;
            c.key = k;
            c.label = settingDisplayLabel(k);
            c.localDisplay = formatSettingValue(k, vLocal);
            c.remoteDisplay = formatSettingValue(k, vRemote);
            c.summaryLine = QCoreApplication::translate("ashdesk", "这台电脑：%1 · %2：%3")
                                .arg(c.localDisplay, peerName, c.remoteDisplay);
            out.conflicts.append(std::move(c));
            continue;
        }

        const bool inBase = baseJson.contains(k);
        const QJsonValue vBase = baseJson.value(k);
        const bool localChanged = (inLocal != inBase) || (inLocal && vLocal != vBase);
        const bool remoteChanged = (inRemote != inBase) || (inRemote && vRemote != vBase);

        if (localChanged && !remoteChanged) {
            if (inLocal) out.mergedJson.insert(k, vLocal);
            else out.mergedJson.remove(k);
            out.hasLocalChanges = true;
        } else if (!localChanged && remoteChanged) {
            if (inRemote) out.mergedJson.insert(k, vRemote);
            else out.mergedJson.remove(k);
            out.hasRemoteChanges = true;
        } else if (localChanged && remoteChanged) {
            if (inLocal == inRemote && vLocal == vRemote) {
                if (inLocal) out.mergedJson.insert(k, vLocal);
            } else {
                SettingsSettingConflict c;
                c.key = k;
                c.label = settingDisplayLabel(k);
                c.localDisplay = formatSettingValue(k, vLocal);
                c.remoteDisplay = formatSettingValue(k, vRemote);
                c.summaryLine = QCoreApplication::translate("ashdesk", "这台电脑：%1 · %2：%3")
                                    .arg(c.localDisplay, peerName, c.remoteDisplay);
                out.conflicts.append(std::move(c));
            }
        }
    }
    return out;
}

} // namespace ashdesk
