#pragma once

#include "desktop_options.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <cstdint>
#include <optional>

namespace ashdesk {

enum class SettingsCategory : uint8_t {
    Basic = 1,
    Advanced = 2,
};

inline constexpr uint16_t kSettingsSyncSchemaVersion = 1;
inline constexpr qsizetype kSettingsMaxCiphertextBytes = 32768;

enum class SettingsParseStatus {
    Ok = 0,
    DecryptFailed,
    MalformedJson,
    UnsupportedFutureSchema,
};

struct SettingsSettingConflict {
    QString key;
    QString label;
    QString localDisplay;
    QString remoteDisplay;
    QString summaryLine;
};

struct SettingsMergeResult {
    QJsonObject mergedJson;
    QList<SettingsSettingConflict> conflicts;
    bool hasLocalChanges = false;
    bool hasRemoteChanges = false;
};

struct SettingsSyncCodec final {
    static QByteArray buildAad(const QString &accountId, SettingsCategory category, uint32_t cfgKeyEpoch,
                               uint16_t schemaVersion, uint64_t targetVersion);

    static QByteArray sealPayload(const QJsonObject &payload, const QString &accountId, SettingsCategory category,
                                  QByteArrayView kCfg32, uint32_t cfgKeyEpoch, uint64_t targetVersion);

    static SettingsParseStatus openPayload(QByteArrayView ciphertext, const QString &accountId,
                                           SettingsCategory category, QByteArrayView kCfg32, uint32_t cfgKeyEpoch,
                                           uint64_t targetVersion, QJsonObject &payloadOut,
                                           uint16_t *schemaVersionOut = nullptr,
                                           uint16_t aadSchemaVersion = kSettingsSyncSchemaVersion);

    static bool isHardExcludedKey(const QString &key);

    static QJsonObject exportBasicJson(const DesktopOptions &options, const QJsonObject &unknownFields = {});
    static bool applyBasicJson(const QJsonObject &json, DesktopOptions &options, QJsonObject *unknownFieldsOut = nullptr,
                               ShortcutPlatform currentOs = currentShortcutPlatform());

    static QJsonObject exportAdvancedJson(const DesktopOptions &options, const QJsonObject &unknownFields = {});
    static bool applyAdvancedJson(const QJsonObject &json, DesktopOptions &options,
                                  QJsonObject *unknownFieldsOut = nullptr);

    static bool isAllBasicDefault(const DesktopOptions &options,
                                  ShortcutPlatform currentOs = currentShortcutPlatform());
    static bool isAllAdvancedDefault(const DesktopOptions &options);

    static QString settingDisplayLabel(const QString &key);
    static QString formatSettingValue(const QString &key, const QJsonValue &value);

    static SettingsMergeResult mergeThreeWay(SettingsCategory category, const QJsonObject &localJson,
                                             const QJsonObject &remoteJson, const QJsonObject &baseJson,
                                             const QString &remoteDeviceName = {});
};

} // namespace ashdesk
