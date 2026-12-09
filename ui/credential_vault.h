#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QList>
#include <QObject>
#include <QString>
#include <cstdint>
#include <memory>
#include <optional>

namespace ashdesk {

struct SecretEntry {
    QString itemKey; // "fpw:<canonicalKey>" | "proxy:default" | "psk:default"
    QByteArray secretValue;
    bool fromCloudSync = false;
    qint64 updatedAt = 0;
    uint64_t syncVersion = 0;
    uint32_t syncSecEpoch = 0;
    bool dirty = false;
    QString pendingMutationId;
    bool readOnlyHigherSchema = false;
    QByteArray rawRemoteJson;

    SecretEntry() = default;
    ~SecretEntry();
    SecretEntry(const SecretEntry &) = default;
    SecretEntry &operator=(const SecretEntry &) = default;
    SecretEntry(SecretEntry &&other) noexcept;
    SecretEntry &operator=(SecretEntry &&other) noexcept;

    void wipe();
};

class IVaultKeystore {
public:
    virtual ~IVaultKeystore() = default;
    virtual bool isPersistentAvailable() const = 0;
    virtual bool writeVaultBlob(const QString &dataDirectory, const QByteArray &blob) = 0;
    virtual std::optional<QByteArray> readVaultBlob(const QString &dataDirectory) = 0;
    virtual bool clearVaultBlob(const QString &dataDirectory) = 0;
    virtual bool writeSecKeyBlob(const QString &dataDirectory, const QByteArray &blob) = 0;
    virtual std::optional<QByteArray> readSecKeyBlob(const QString &dataDirectory) = 0;
    virtual bool clearSecKeyBlob(const QString &dataDirectory) = 0;
};

std::unique_ptr<IVaultKeystore> createPlatformVaultKeystore();

class CredentialVault final : public QObject {
    Q_OBJECT
public:
    explicit CredentialVault(QString dataDirectory, std::unique_ptr<IVaultKeystore> keystore = nullptr,
                             QObject *parent = nullptr);
    ~CredentialVault() override;

    bool isPersistentAvailable() const;
    bool load();
    bool save() const;

    static QString itemKeyForFixedPassword(const QString &canonicalTargetKey);
    static QString itemKeyForProxy();
    static QString itemKeyForPsk();

    bool setFixedPassword(const QString &canonicalTargetKey, QByteArrayView passwordUtf8, bool fromCloudSync = false);
    std::optional<QByteArray> fixedPassword(const QString &canonicalTargetKey) const;
    bool hasFixedPassword(const QString &canonicalTargetKey) const;
    bool removeFixedPassword(const QString &canonicalTargetKey);

    const QList<SecretEntry> &entries() const { return entries_; }
    const SecretEntry *findEntry(const QString &itemKey) const;
    SecretEntry *findMutableEntry(const QString &itemKey);
    void upsertEntry(const SecretEntry &entry, bool emitMutation = true);
    bool removeEntry(const QString &itemKey, bool emitMutation = true);
    void clearAll();
    void purgeCloudSyncedEntries();

    // Sync ledger metadata stored alongside credentials vault
    const QString &secretsAccountId() const { return secretsAccountId_; }
    uint64_t localSecretsSyncSeq() const { return localSecretsSyncSeq_; }
    uint32_t localSecEpoch() const { return localSecEpoch_; }
    const QStringList &pendingTombstoneKeys() const { return pendingTombstoneKeys_; }
    bool pskImportedFromCloud() const { return pskImportedFromCloud_; }

    bool bindSyncedAccount(const QString &accountId);
    void setSyncCursor(uint64_t seq, uint32_t secEpoch);
    void setPskImportedFromCloud(bool imported);
    void addPendingTombstoneKey(const QString &itemKey);
    void removePendingTombstoneKey(const QString &itemKey);
    void resetSyncState();

    // K_sec persistence (<dataDir>/secrets_key.enc on DPAPI/Keychain, memory-only otherwise)
    struct CachedSecKey {
        QString accountId;
        uint32_t secKeyEpoch = 0;
        QByteArray kSec;
        CachedSecKey() = default;
        CachedSecKey(const CachedSecKey &) = default;
        CachedSecKey(CachedSecKey &&) noexcept = default;
        CachedSecKey &operator=(const CachedSecKey &) = default;
        CachedSecKey &operator=(CachedSecKey &&) noexcept = default;
        ~CachedSecKey();
        void wipe();
    };
    bool saveCachedSecKey(const QString &accountId, uint32_t secKeyEpoch, QByteArrayView kSec);
    std::optional<CachedSecKey> loadCachedSecKey(const QString &expectedAccountId) const;
    void clearCachedSecKey();

signals:
    void vaultChanged();
    void secretMutationOccurred();

private:
    QByteArray serializeVault() const;
    bool deserializeVault(const QByteArray &raw);

    QString dataDirectory_;
    std::unique_ptr<IVaultKeystore> keystore_;
    QList<SecretEntry> entries_;
    QString secretsAccountId_;
    uint64_t localSecretsSyncSeq_ = 0;
    uint32_t localSecEpoch_ = 0;
    QStringList pendingTombstoneKeys_;
    bool pskImportedFromCloud_ = false;
    std::optional<CachedSecKey> memorySecKey_;
};

} // namespace ashdesk
