#include "credential_vault.h"

#include "e2ee_crypto.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QSaveFile>
#include <QUuid>
#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dpapi.h>
#elif defined(Q_OS_MACOS)
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#endif

namespace ashdesk {
namespace {

constexpr char kVaultMagic[4] = {'A', 'D', 'C', 'V'};
constexpr quint32 kVaultFormatVersion = 1;
constexpr char kSecKeyMagic[4] = {'A', 'D', 'S', 'K'};
constexpr quint32 kSecKeyFormatVersion = 1;

#ifdef Q_OS_WIN

class WindowsVaultKeystore final : public IVaultKeystore {
public:
    bool isPersistentAvailable() const override { return true; }

    bool writeVaultBlob(const QString &dir, const QByteArray &blob) override {
        return protectFile(QDir(dir).filePath(QStringLiteral("credentials.enc")), blob);
    }
    std::optional<QByteArray> readVaultBlob(const QString &dir) override {
        return unprotectFile(QDir(dir).filePath(QStringLiteral("credentials.enc")));
    }
    bool clearVaultBlob(const QString &dir) override {
        return removeIfExists(QDir(dir).filePath(QStringLiteral("credentials.enc")));
    }
    bool writeSecKeyBlob(const QString &dir, const QByteArray &blob) override {
        return protectFile(QDir(dir).filePath(QStringLiteral("secrets_key.enc")), blob);
    }
    std::optional<QByteArray> readSecKeyBlob(const QString &dir) override {
        return unprotectFile(QDir(dir).filePath(QStringLiteral("secrets_key.enc")));
    }
    bool clearSecKeyBlob(const QString &dir) override {
        return removeIfExists(QDir(dir).filePath(QStringLiteral("secrets_key.enc")));
    }

private:
    static bool protectFile(const QString &path, const QByteArray &plaintext) {
        if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
        DATA_BLOB inBlob{};
        inBlob.pbData = plaintext.isEmpty() ? nullptr
                                            : reinterpret_cast<BYTE *>(const_cast<char *>(plaintext.constData()));
        inBlob.cbData = static_cast<DWORD>(plaintext.size());
        DATA_BLOB outBlob{};
        if (!CryptProtectData(&inBlob, L"AshDeskVault", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
                              &outBlob)) {
            return false;
        }
        QSaveFile file(path);
        const bool ok = file.open(QIODevice::WriteOnly) &&
                        file.write(reinterpret_cast<const char *>(outBlob.pbData),
                                   static_cast<qint64>(outBlob.cbData)) == static_cast<qint64>(outBlob.cbData) &&
                        file.commit();
        LocalFree(outBlob.pbData);
        return ok;
    }

    static std::optional<QByteArray> unprotectFile(const QString &path) {
        QFile file(path);
        if (!file.exists() || !file.open(QIODevice::ReadOnly)) return std::nullopt;
        const QByteArray enc = file.readAll();
        if (enc.isEmpty()) return std::nullopt;

        DATA_BLOB inBlob{};
        inBlob.pbData = reinterpret_cast<BYTE *>(const_cast<char *>(enc.constData()));
        inBlob.cbData = static_cast<DWORD>(enc.size());
        DATA_BLOB outBlob{};
        if (!CryptUnprotectData(&inBlob, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
            return std::nullopt;
        }
        QByteArray plain(reinterpret_cast<const char *>(outBlob.pbData), static_cast<qsizetype>(outBlob.cbData));
        SecureZeroMemory(outBlob.pbData, outBlob.cbData);
        LocalFree(outBlob.pbData);
        return plain;
    }

    static bool removeIfExists(const QString &path) {
        if (!QFile::exists(path)) return true;
        return QFile::remove(path);
    }
};

#elif defined(Q_OS_MACOS)

class MacVaultKeystore final : public IVaultKeystore {
public:
    MacVaultKeystore() { available_ = probeKeychain(); }
    bool isPersistentAvailable() const override { return available_; }

    bool writeVaultBlob(const QString &dir, const QByteArray &blob) override {
        return writeItem(QStringLiteral("com.ashdesk.AshDesk.credentials"), accountName(dir), blob);
    }
    std::optional<QByteArray> readVaultBlob(const QString &dir) override {
        return readItem(QStringLiteral("com.ashdesk.AshDesk.credentials"), accountName(dir));
    }
    bool clearVaultBlob(const QString &dir) override {
        return clearItem(QStringLiteral("com.ashdesk.AshDesk.credentials"), accountName(dir));
    }
    bool writeSecKeyBlob(const QString &dir, const QByteArray &blob) override {
        return writeItem(QStringLiteral("com.ashdesk.AshDesk.secrets-key"), accountName(dir), blob);
    }
    std::optional<QByteArray> readSecKeyBlob(const QString &dir) override {
        return readItem(QStringLiteral("com.ashdesk.AshDesk.secrets-key"), accountName(dir));
    }
    bool clearSecKeyBlob(const QString &dir) override {
        return clearItem(QStringLiteral("com.ashdesk.AshDesk.secrets-key"), accountName(dir));
    }

private:
    static QString accountName(const QString &dir) {
        const QString canonical = QFileInfo(dir).absoluteFilePath();
        return QStringLiteral("vault_") +
               QString::fromLatin1(
                   QCryptographicHash::hash(canonical.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
    }
    static CFStringRef toCf(const QString &s) {
        const QByteArray utf8 = s.toUtf8();
        return CFStringCreateWithBytes(kCFAllocatorDefault, reinterpret_cast<const UInt8 *>(utf8.constData()),
                                       utf8.size(), kCFStringEncodingUTF8, false);
    }

    static bool probeKeychain() {
        const QString svc = QStringLiteral("com.ashdesk.AshDesk.probe-vault");
        const QString acct = QStringLiteral("probe");
        const QByteArray payload("ok");
        if (!writeItem(svc, acct, payload)) return false;
        const auto back = readItem(svc, acct);
        clearItem(svc, acct);
        return back.has_value() && *back == payload;
    }

    static bool writeItem(const QString &service, const QString &account, const QByteArray &blob) {
        CFStringRef cfSvc = toCf(service);
        CFStringRef cfAcct = toCf(account);
        CFDataRef cfData = CFDataCreate(kCFAllocatorDefault, reinterpret_cast<const UInt8 *>(blob.constData()),
                                        blob.size());
        CFMutableDictionaryRef query =
            CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
                                      &kCFTypeDictionaryValueCallBacks);
        CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
        CFDictionarySetValue(query, kSecAttrService, cfSvc);
        CFDictionarySetValue(query, kSecAttrAccount, cfAcct);

        CFMutableDictionaryRef attrs =
            CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
                                      &kCFTypeDictionaryValueCallBacks);
        CFDictionarySetValue(attrs, kSecValueData, cfData);

        OSStatus st = SecItemUpdate(query, attrs);
        if (st == errSecItemNotFound) {
            CFDictionarySetValue(query, kSecValueData, cfData);
            CFDictionarySetValue(query, kSecAttrAccessible, kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly);
            st = SecItemAdd(query, nullptr);
        }
        CFRelease(attrs);
        CFRelease(query);
        CFRelease(cfData);
        CFRelease(cfAcct);
        CFRelease(cfSvc);
        return st == errSecSuccess;
    }

    static std::optional<QByteArray> readItem(const QString &service, const QString &account) {
        CFStringRef cfSvc = toCf(service);
        CFStringRef cfAcct = toCf(account);
        CFMutableDictionaryRef query =
            CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
                                      &kCFTypeDictionaryValueCallBacks);
        CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
        CFDictionarySetValue(query, kSecAttrService, cfSvc);
        CFDictionarySetValue(query, kSecAttrAccount, cfAcct);
        CFDictionarySetValue(query, kSecReturnData, kCFBooleanTrue);
        CFDictionarySetValue(query, kSecMatchLimit, kSecMatchLimitOne);

        CFTypeRef outRef = nullptr;
        const OSStatus st = SecItemCopyMatching(query, &outRef);
        CFRelease(query);
        CFRelease(cfAcct);
        CFRelease(cfSvc);
        if (st != errSecSuccess || !outRef) return std::nullopt;
        CFDataRef dataRef = static_cast<CFDataRef>(outRef);
        QByteArray out(reinterpret_cast<const char *>(CFDataGetBytePtr(dataRef)),
                       static_cast<qsizetype>(CFDataGetLength(dataRef)));
        CFRelease(outRef);
        return out;
    }

    static bool clearItem(const QString &service, const QString &account) {
        CFStringRef cfSvc = toCf(service);
        CFStringRef cfAcct = toCf(account);
        CFMutableDictionaryRef query =
            CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
                                      &kCFTypeDictionaryValueCallBacks);
        CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
        CFDictionarySetValue(query, kSecAttrService, cfSvc);
        CFDictionarySetValue(query, kSecAttrAccount, cfAcct);
        const OSStatus st = SecItemDelete(query);
        CFRelease(query);
        CFRelease(cfAcct);
        CFRelease(cfSvc);
        return st == errSecSuccess || st == errSecItemNotFound;
    }

    bool available_ = false;
};

#else

class UnavailableVaultKeystore final : public IVaultKeystore {
public:
    bool isPersistentAvailable() const override { return false; }
    bool writeVaultBlob(const QString &, const QByteArray &) override { return false; }
    std::optional<QByteArray> readVaultBlob(const QString &) override { return std::nullopt; }
    bool clearVaultBlob(const QString &) override { return true; }
    bool writeSecKeyBlob(const QString &, const QByteArray &) override { return false; }
    std::optional<QByteArray> readSecKeyBlob(const QString &) override { return std::nullopt; }
    bool clearSecKeyBlob(const QString &) override { return true; }
};

#endif

} // namespace

SecretEntry::~SecretEntry() { wipe(); }

SecretEntry::SecretEntry(SecretEntry &&other) noexcept
    : itemKey(std::move(other.itemKey)), secretValue(std::move(other.secretValue)),
      fromCloudSync(other.fromCloudSync), updatedAt(other.updatedAt), syncVersion(other.syncVersion),
      syncSecEpoch(other.syncSecEpoch), dirty(other.dirty), pendingMutationId(std::move(other.pendingMutationId)),
      readOnlyHigherSchema(other.readOnlyHigherSchema), rawRemoteJson(std::move(other.rawRemoteJson)) {
    other.wipe();
}

SecretEntry &SecretEntry::operator=(SecretEntry &&other) noexcept {
    if (this != &other) {
        wipe();
        itemKey = std::move(other.itemKey);
        secretValue = std::move(other.secretValue);
        fromCloudSync = other.fromCloudSync;
        updatedAt = other.updatedAt;
        syncVersion = other.syncVersion;
        syncSecEpoch = other.syncSecEpoch;
        dirty = other.dirty;
        pendingMutationId = std::move(other.pendingMutationId);
        readOnlyHigherSchema = other.readOnlyHigherSchema;
        rawRemoteJson = std::move(other.rawRemoteJson);
        other.wipe();
    }
    return *this;
}

void SecretEntry::wipe() {
    secureWipe(secretValue);
    secureWipe(rawRemoteJson);
}

CredentialVault::CachedSecKey::~CachedSecKey() { wipe(); }

void CredentialVault::CachedSecKey::wipe() { secureWipe(kSec); }

std::unique_ptr<IVaultKeystore> createPlatformVaultKeystore() {
#ifdef Q_OS_WIN
    return std::make_unique<WindowsVaultKeystore>();
#elif defined(Q_OS_MACOS)
    return std::make_unique<MacVaultKeystore>();
#else
    return std::make_unique<UnavailableVaultKeystore>();
#endif
}

CredentialVault::CredentialVault(QString dataDirectory, std::unique_ptr<IVaultKeystore> keystore, QObject *parent)
    : QObject(parent), dataDirectory_(std::move(dataDirectory)),
      keystore_(keystore ? std::move(keystore) : createPlatformVaultKeystore()) {}

CredentialVault::~CredentialVault() {
    for (SecretEntry &e : entries_) e.wipe();
    entries_.clear();
    if (memorySecKey_.has_value()) memorySecKey_->wipe();
}

bool CredentialVault::isPersistentAvailable() const {
    return keystore_ && keystore_->isPersistentAvailable();
}

bool CredentialVault::load() {
    if (!isPersistentAvailable()) return false;
    const std::optional<QByteArray> blob = keystore_->readVaultBlob(dataDirectory_);
    if (!blob.has_value() || blob->isEmpty()) return false;
    QByteArray copy = *blob;
    const bool ok = deserializeVault(copy);
    secureWipe(copy);
    if (ok) emit vaultChanged();
    return ok;
}

bool CredentialVault::save() const {
    if (!isPersistentAvailable()) return false;
    QByteArray raw = serializeVault();
    const bool ok = keystore_->writeVaultBlob(dataDirectory_, raw);
    secureWipe(raw);
    return ok;
}

QString CredentialVault::itemKeyForFixedPassword(const QString &canonicalTargetKey) {
    return QStringLiteral("fpw:") + canonicalTargetKey.trimmed().toLower();
}

QString CredentialVault::itemKeyForProxy() { return QStringLiteral("proxy:default"); }

QString CredentialVault::itemKeyForPsk() { return QStringLiteral("psk:default"); }

bool CredentialVault::setFixedPassword(const QString &canonicalTargetKey, QByteArrayView passwordUtf8,
                                       bool fromCloudSync) {
    const QString key = itemKeyForFixedPassword(canonicalTargetKey);
    if (canonicalTargetKey.trimmed().isEmpty() || passwordUtf8.isEmpty()) return false;

    SecretEntry entry;
    if (const SecretEntry *existing = findEntry(key)) {
        entry = *existing;
    }
    entry.itemKey = key;
    entry.secretValue = QByteArray(passwordUtf8.constData(), passwordUtf8.size());
    entry.fromCloudSync = fromCloudSync;
    entry.updatedAt = QDateTime::currentMSecsSinceEpoch();
    entry.dirty = true;
    if (entry.pendingMutationId.isEmpty()) {
        entry.pendingMutationId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    removePendingTombstoneKey(key);
    upsertEntry(entry, true);
    entry.wipe();
    save();
    return true;
}

std::optional<QByteArray> CredentialVault::fixedPassword(const QString &canonicalTargetKey) const {
    const SecretEntry *e = findEntry(itemKeyForFixedPassword(canonicalTargetKey));
    if (!e || e->secretValue.isEmpty()) return std::nullopt;
    return e->secretValue;
}

bool CredentialVault::hasFixedPassword(const QString &canonicalTargetKey) const {
    return fixedPassword(canonicalTargetKey).has_value();
}

bool CredentialVault::removeFixedPassword(const QString &canonicalTargetKey) {
    const QString key = itemKeyForFixedPassword(canonicalTargetKey);
    if (!removeEntry(key, true)) return false;
    save();
    return true;
}

const SecretEntry *CredentialVault::findEntry(const QString &itemKey) const {
    for (const SecretEntry &e : entries_) {
        if (e.itemKey == itemKey) return &e;
    }
    return nullptr;
}

SecretEntry *CredentialVault::findMutableEntry(const QString &itemKey) {
    for (SecretEntry &e : entries_) {
        if (e.itemKey == itemKey) return &e;
    }
    return nullptr;
}

void CredentialVault::upsertEntry(const SecretEntry &entry, bool emitMutation) {
    for (SecretEntry &e : entries_) {
        if (e.itemKey == entry.itemKey) {
            e.wipe();
            e = entry;
            emit vaultChanged();
            if (emitMutation) emit secretMutationOccurred();
            return;
        }
    }
    entries_.append(entry);
    emit vaultChanged();
    if (emitMutation) emit secretMutationOccurred();
}

bool CredentialVault::removeEntry(const QString &itemKey, bool emitMutation) {
    for (qsizetype i = 0; i < entries_.size(); ++i) {
        if (entries_[i].itemKey == itemKey) {
            const bool synced = entries_[i].syncVersion > 0;
            entries_[i].wipe();
            entries_.removeAt(i);
            if (synced && emitMutation) {
                addPendingTombstoneKey(itemKey);
            }
            emit vaultChanged();
            if (emitMutation) emit secretMutationOccurred();
            return true;
        }
    }
    return false;
}

void CredentialVault::clearAll() {
    for (SecretEntry &e : entries_) e.wipe();
    entries_.clear();
    resetSyncState();
    if (keystore_) keystore_->clearVaultBlob(dataDirectory_);
    emit vaultChanged();
}

void CredentialVault::purgeCloudSyncedEntries() {
    bool removedAny = false;
    for (qsizetype i = entries_.size() - 1; i >= 0; --i) {
        if (entries_[i].fromCloudSync) {
            entries_[i].wipe();
            entries_.removeAt(i);
            removedAny = true;
        } else {
            entries_[i].syncVersion = 0;
            entries_[i].syncSecEpoch = 0;
            entries_[i].dirty = false;
            entries_[i].pendingMutationId.clear();
        }
    }
    resetSyncState();
    if (isPersistentAvailable()) save();
    if (removedAny) emit vaultChanged();
}

bool CredentialVault::bindSyncedAccount(const QString &accountId) {
    if (secretsAccountId_ == accountId) return false;
    secretsAccountId_ = accountId;
    localSecretsSyncSeq_ = 0;
    localSecEpoch_ = 0;
    pendingTombstoneKeys_.clear();
    for (SecretEntry &e : entries_) {
        e.syncVersion = 0;
        e.syncSecEpoch = 0;
        e.dirty = false;
        e.pendingMutationId.clear();
    }
    if (isPersistentAvailable()) save();
    return true;
}

void CredentialVault::setSyncCursor(uint64_t seq, uint32_t secEpoch) {
    localSecretsSyncSeq_ = seq;
    localSecEpoch_ = secEpoch;
}

void CredentialVault::setPskImportedFromCloud(bool imported) { pskImportedFromCloud_ = imported; }

void CredentialVault::addPendingTombstoneKey(const QString &itemKey) {
    if (!itemKey.isEmpty() && !pendingTombstoneKeys_.contains(itemKey)) {
        pendingTombstoneKeys_.append(itemKey);
    }
}

void CredentialVault::removePendingTombstoneKey(const QString &itemKey) { pendingTombstoneKeys_.removeAll(itemKey); }

void CredentialVault::resetSyncState() {
    secretsAccountId_.clear();
    localSecretsSyncSeq_ = 0;
    localSecEpoch_ = 0;
    pendingTombstoneKeys_.clear();
    for (SecretEntry &e : entries_) {
        e.syncVersion = 0;
        e.syncSecEpoch = 0;
        e.dirty = false;
        e.pendingMutationId.clear();
    }
}

bool CredentialVault::saveCachedSecKey(const QString &accountId, uint32_t secKeyEpoch, QByteArrayView kSec) {
    if (accountId.isEmpty() || secKeyEpoch == 0 || kSec.size() != kAccountKeyBytes) return false;
    CachedSecKey copy;
    copy.accountId = accountId;
    copy.secKeyEpoch = secKeyEpoch;
    copy.kSec = QByteArray(kSec.constData(), kSec.size());
    memorySecKey_ = copy;
    if (!isPersistentAvailable()) {
        copy.wipe();
        return false;
    }

    QByteArray raw;
    QDataStream ds(&raw, QIODevice::WriteOnly);
    ds.setVersion(QDataStream::Qt_6_5);
    ds.writeRawData(kSecKeyMagic, sizeof(kSecKeyMagic));
    ds << kSecKeyFormatVersion << accountId << static_cast<quint32>(secKeyEpoch) << copy.kSec;
    copy.wipe();
    const bool ok = keystore_->writeSecKeyBlob(dataDirectory_, raw);
    secureWipe(raw);
    return ok;
}

std::optional<CredentialVault::CachedSecKey> CredentialVault::loadCachedSecKey(const QString &expectedAccountId) const {
    if (expectedAccountId.isEmpty()) return std::nullopt;
    if (memorySecKey_.has_value() && memorySecKey_->accountId == expectedAccountId &&
        memorySecKey_->kSec.size() == kAccountKeyBytes) {
        return memorySecKey_;
    }
    if (!isPersistentAvailable()) return std::nullopt;
    const std::optional<QByteArray> raw = keystore_->readSecKeyBlob(dataDirectory_);
    if (!raw.has_value() || raw->size() < 8) return std::nullopt;
    QDataStream ds(*raw);
    ds.setVersion(QDataStream::Qt_6_5);
    char magic[4]{};
    quint32 ver = 0;
    if (ds.readRawData(magic, sizeof(magic)) != sizeof(magic)) return std::nullopt;
    if (std::memcmp(magic, kSecKeyMagic, sizeof(kSecKeyMagic)) != 0) return std::nullopt;
    ds >> ver;
    if (ver != kSecKeyFormatVersion) return std::nullopt;
    CachedSecKey out;
    quint32 ep = 0;
    ds >> out.accountId >> ep >> out.kSec;
    out.secKeyEpoch = ep;
    if (ds.status() != QDataStream::Ok || out.accountId != expectedAccountId ||
        out.kSec.size() != kAccountKeyBytes || out.secKeyEpoch == 0) {
        out.wipe();
        return std::nullopt;
    }
    return out;
}

void CredentialVault::clearCachedSecKey() {
    if (memorySecKey_.has_value()) {
        memorySecKey_->wipe();
        memorySecKey_.reset();
    }
    if (keystore_) keystore_->clearSecKeyBlob(dataDirectory_);
}

QByteArray CredentialVault::serializeVault() const {
    QByteArray out;
    QDataStream ds(&out, QIODevice::WriteOnly);
    ds.setVersion(QDataStream::Qt_6_5);
    ds.writeRawData(kVaultMagic, sizeof(kVaultMagic));
    ds << kVaultFormatVersion << secretsAccountId_ << static_cast<quint64>(localSecretsSyncSeq_)
       << static_cast<quint32>(localSecEpoch_) << pendingTombstoneKeys_ << pskImportedFromCloud_
       << static_cast<quint32>(entries_.size());
    for (const SecretEntry &e : entries_) {
        ds << e.itemKey << e.secretValue << e.fromCloudSync << static_cast<qint64>(e.updatedAt)
           << static_cast<quint64>(e.syncVersion) << static_cast<quint32>(e.syncSecEpoch) << e.dirty
           << e.pendingMutationId << e.readOnlyHigherSchema << e.rawRemoteJson;
    }
    return out;
}

bool CredentialVault::deserializeVault(const QByteArray &raw) {
    if (raw.size() < 8) return false;
    QDataStream ds(raw);
    ds.setVersion(QDataStream::Qt_6_5);
    char magic[4]{};
    if (ds.readRawData(magic, sizeof(magic)) != sizeof(magic)) return false;
    if (std::memcmp(magic, kVaultMagic, sizeof(kVaultMagic)) != 0) return false;
    quint32 ver = 0;
    ds >> ver;
    if (ver != kVaultFormatVersion) return false;

    QString acct;
    quint64 seq = 0;
    quint32 epoch = 0;
    QStringList tombs;
    bool pskImp = false;
    quint32 count = 0;
    ds >> acct >> seq >> epoch >> tombs >> pskImp >> count;
    if (ds.status() != QDataStream::Ok || count > 2048) return false;

    QList<SecretEntry> loaded;
    loaded.reserve(static_cast<qsizetype>(count));
    for (quint32 i = 0; i < count; ++i) {
        SecretEntry e;
        qint64 upd = 0;
        quint64 sv = 0;
        quint32 se = 0;
        ds >> e.itemKey >> e.secretValue >> e.fromCloudSync >> upd >> sv >> se >> e.dirty >> e.pendingMutationId >>
            e.readOnlyHigherSchema >> e.rawRemoteJson;
        if (ds.status() != QDataStream::Ok) {
            for (SecretEntry &x : loaded) x.wipe();
            return false;
        }
        e.updatedAt = upd;
        e.syncVersion = sv;
        e.syncSecEpoch = se;
        loaded.append(std::move(e));
    }
    for (SecretEntry &x : entries_) x.wipe();
    entries_ = std::move(loaded);
    secretsAccountId_ = acct;
    localSecretsSyncSeq_ = seq;
    localSecEpoch_ = epoch;
    pendingTombstoneKeys_ = tombs;
    pskImportedFromCloud_ = pskImp;
    return true;
}

} // namespace ashdesk
