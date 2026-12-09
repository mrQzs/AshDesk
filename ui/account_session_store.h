#pragma once

#include <QByteArray>
#include <QString>
#include <cstdint>
#include <memory>
#include <optional>

namespace ashdesk {

struct AccountSessionData {
    QString accountId;
    QString email;
    QString refreshToken;
    QByteArray cachedCfgKey;
    QByteArray cfgWrapKey;
    QByteArray cfgKeyEnvelope;
    uint32_t cfgKeyEpoch = 0;

    bool isValid() const;
    void wipe();
};

class ISessionKeystore {
public:
    virtual ~ISessionKeystore() = default;
    virtual bool isPersistentAvailable() const = 0;
    virtual bool writeBlob(const QString &dataDirectory, const QByteArray &blob) = 0;
    virtual std::optional<QByteArray> readBlob(const QString &dataDirectory) = 0;
    virtual bool clearBlob(const QString &dataDirectory) = 0;
};

std::unique_ptr<ISessionKeystore> createPlatformSessionKeystore();

class AccountSessionStore {
public:
    explicit AccountSessionStore(QString dataDirectory, std::unique_ptr<ISessionKeystore> keystore = nullptr);
    ~AccountSessionStore();

    bool isPersistentAvailable() const;
    QString deviceId();

    bool saveSession(const AccountSessionData &session, bool keepSignedIn);
    std::optional<AccountSessionData> loadSession();
    bool updateRefreshToken(const QString &refreshToken);
    bool updateConfigKeyState(const QByteArray &cachedCfgKey, const QByteArray &cfgWrapKey,
                              const QByteArray &cfgKeyEnvelope, uint32_t cfgKeyEpoch);
    bool isKeepingSignedIn() const { return keepSignedIn_; }
    void clearSession();

    static QByteArray serializeSession(const AccountSessionData &session);
    static std::optional<AccountSessionData> deserializeSession(const QByteArray &raw);

private:
    QString dataDirectory_;
    std::unique_ptr<ISessionKeystore> keystore_;
    std::optional<AccountSessionData> memorySession_;
    bool keepSignedIn_ = false;
    bool loadedFromDisk_ = false;
};

} // namespace ashdesk
