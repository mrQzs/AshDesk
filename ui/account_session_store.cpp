#include "account_session_store.h"

#include "e2ee_crypto.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincrypt.h>
#elif defined(Q_OS_MACOS)
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#endif

namespace ashdesk {
namespace {

constexpr int kSessionRecordVersion = 1;

QString deviceIdPath(const QString &dataDirectory) {
    return QDir(dataDirectory).filePath(QStringLiteral("account_device_id"));
}

#ifdef Q_OS_WIN
QString dpapiSessionPath(const QString &dataDirectory) {
    return QDir(dataDirectory).filePath(QStringLiteral("account_session.dpapi"));
}

class WinDpapiSessionKeystore final : public ISessionKeystore {
public:
    bool isPersistentAvailable() const override { return true; }

    bool writeBlob(const QString &dataDirectory, const QByteArray &blob) override {
        if (dataDirectory.isEmpty() || blob.isEmpty()) return false;
        QDir().mkpath(dataDirectory);

        DATA_BLOB in{};
        in.cbData = static_cast<DWORD>(blob.size());
        in.pbData = reinterpret_cast<BYTE *>(const_cast<char *>(blob.constData()));
        DATA_BLOB out{};
        if (!CryptProtectData(&in, L"AshDeskAccountSession", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
                              &out)) {
            return false;
        }
        QSaveFile file(dpapiSessionPath(dataDirectory));
        bool ok = file.open(QIODevice::WriteOnly);
        if (ok) {
            const qsizetype len = static_cast<qsizetype>(out.cbData);
            ok = file.write(reinterpret_cast<const char *>(out.pbData), len) == len && file.commit();
        }
        LocalFree(out.pbData);
        return ok;
    }

    std::optional<QByteArray> readBlob(const QString &dataDirectory) override {
        if (dataDirectory.isEmpty()) return std::nullopt;
        QFile file(dpapiSessionPath(dataDirectory));
        if (!file.exists() || !file.open(QIODevice::ReadOnly)) return std::nullopt;
        QByteArray protectedBytes = file.readAll();
        if (protectedBytes.isEmpty()) return std::nullopt;

        DATA_BLOB in{};
        in.cbData = static_cast<DWORD>(protectedBytes.size());
        in.pbData = reinterpret_cast<BYTE *>(protectedBytes.data());
        DATA_BLOB out{};
        if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
            return std::nullopt;
        }
        QByteArray plain(reinterpret_cast<const char *>(out.pbData), static_cast<qsizetype>(out.cbData));
        secureWipe(out.pbData, static_cast<size_t>(out.cbData));
        LocalFree(out.pbData);
        return plain;
    }

    bool clearBlob(const QString &dataDirectory) override {
        if (dataDirectory.isEmpty()) return true;
        const QString path = dpapiSessionPath(dataDirectory);
        if (!QFile::exists(path)) return true;
        {
            QFile file(path);
            if (file.open(QIODevice::ReadWrite)) {
                const qint64 sz = file.size();
                if (sz > 0 && sz <= 1024 * 1024) {
                    const QByteArray zeros(static_cast<qsizetype>(sz), '\0');
                    file.seek(0);
                    file.write(zeros);
                    file.flush();
                }
            }
        }
        return QFile::remove(path);
    }
};
#elif defined(Q_OS_MACOS)
template <typename T>
struct CfScoped {
    T ref = nullptr;
    ~CfScoped() {
        if (ref) CFRelease(ref);
    }
    CfScoped() = default;
    explicit CfScoped(T r) : ref(r) {}
    CfScoped(const CfScoped &) = delete;
    CfScoped &operator=(const CfScoped &) = delete;
};

QByteArray keychainAccountName(const QString &dataDirectory) {
    const QString canonical = QFileInfo(dataDirectory).absoluteFilePath();
    return QByteArrayLiteral("acct_") + QCryptographicHash::hash(canonical.toUtf8(), QCryptographicHash::Sha256).toHex().left(16);
}

CfScoped<CFStringRef> makeCfString(const char *utf8) {
    return CfScoped<CFStringRef>(CFStringCreateWithCString(kCFAllocatorDefault, utf8, kCFStringEncodingUTF8));
}

class MacKeychainSessionKeystore final : public ISessionKeystore {
public:
    bool isPersistentAvailable() const override {
        const CfScoped<CFStringRef> service = makeCfString("com.ashdesk.AshDesk.account");
        const CfScoped<CFStringRef> account = makeCfString("probe");
        const void *keys[] = {kSecClass, kSecAttrService, kSecAttrAccount, kSecReturnAttributes};
        const void *vals[] = {kSecClassGenericPassword, service.ref, account.ref, kCFBooleanTrue};
        const CfScoped<CFDictionaryRef> query(CFDictionaryCreate(
            kCFAllocatorDefault, keys, vals, 4, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
        CFTypeRef result = nullptr;
        const OSStatus st = SecItemCopyMatching(query.ref, &result);
        if (result) CFRelease(result);
        return st == errSecSuccess || st == errSecItemNotFound;
    }

    bool writeBlob(const QString &dataDirectory, const QByteArray &blob) override {
        if (dataDirectory.isEmpty() || blob.isEmpty()) return false;
        const QByteArray acct = keychainAccountName(dataDirectory);
        const CfScoped<CFStringRef> service = makeCfString("com.ashdesk.AshDesk.account");
        const CfScoped<CFStringRef> account = makeCfString(acct.constData());
        const CfScoped<CFDataRef> valueData(CFDataCreate(
            kCFAllocatorDefault, reinterpret_cast<const UInt8 *>(blob.constData()), static_cast<CFIndex>(blob.size())));

        const void *queryKeys[] = {kSecClass, kSecAttrService, kSecAttrAccount};
        const void *queryVals[] = {kSecClassGenericPassword, service.ref, account.ref};
        const CfScoped<CFDictionaryRef> query(CFDictionaryCreate(
            kCFAllocatorDefault, queryKeys, queryVals, 3, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));

        const void *updKeys[] = {kSecValueData};
        const void *updVals[] = {valueData.ref};
        const CfScoped<CFDictionaryRef> updateAttrs(CFDictionaryCreate(
            kCFAllocatorDefault, updKeys, updVals, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));

        OSStatus st = SecItemUpdate(query.ref, updateAttrs.ref);
        if (st == errSecItemNotFound) {
            const void *addKeys[] = {kSecClass, kSecAttrService, kSecAttrAccount, kSecAttrAccessible, kSecValueData};
            const void *addVals[] = {kSecClassGenericPassword, service.ref, account.ref,
                                     kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly, valueData.ref};
            const CfScoped<CFDictionaryRef> addDict(CFDictionaryCreate(
                kCFAllocatorDefault, addKeys, addVals, 5, &kCFTypeDictionaryKeyCallBacks,
                &kCFTypeDictionaryValueCallBacks));
            st = SecItemAdd(addDict.ref, nullptr);
        }
        return st == errSecSuccess;
    }

    std::optional<QByteArray> readBlob(const QString &dataDirectory) override {
        if (dataDirectory.isEmpty()) return std::nullopt;
        const QByteArray acct = keychainAccountName(dataDirectory);
        const CfScoped<CFStringRef> service = makeCfString("com.ashdesk.AshDesk.account");
        const CfScoped<CFStringRef> account = makeCfString(acct.constData());
        const void *keys[] = {kSecClass, kSecAttrService, kSecAttrAccount, kSecReturnData, kSecMatchLimit};
        const void *vals[] = {kSecClassGenericPassword, service.ref, account.ref, kCFBooleanTrue, kSecMatchLimitOne};
        const CfScoped<CFDictionaryRef> query(CFDictionaryCreate(
            kCFAllocatorDefault, keys, vals, 5, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
        CFTypeRef result = nullptr;
        const OSStatus st = SecItemCopyMatching(query.ref, &result);
        if (st != errSecSuccess || !result) {
            if (result) CFRelease(result);
            return std::nullopt;
        }
        const CfScoped<CFTypeRef> holder(result);
        if (CFGetTypeID(result) != CFDataGetTypeID()) return std::nullopt;
        const auto dataRef = static_cast<CFDataRef>(result);
        const CFIndex len = CFDataGetLength(dataRef);
        if (len <= 0) return std::nullopt;
        return QByteArray(reinterpret_cast<const char *>(CFDataGetBytePtr(dataRef)), static_cast<qsizetype>(len));
    }

    bool clearBlob(const QString &dataDirectory) override {
        if (dataDirectory.isEmpty()) return true;
        const QByteArray acct = keychainAccountName(dataDirectory);
        const CfScoped<CFStringRef> service = makeCfString("com.ashdesk.AshDesk.account");
        const CfScoped<CFStringRef> account = makeCfString(acct.constData());
        const void *keys[] = {kSecClass, kSecAttrService, kSecAttrAccount};
        const void *vals[] = {kSecClassGenericPassword, service.ref, account.ref};
        const CfScoped<CFDictionaryRef> query(CFDictionaryCreate(
            kCFAllocatorDefault, keys, vals, 3, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
        const OSStatus st = SecItemDelete(query.ref);
        return st == errSecSuccess || st == errSecItemNotFound;
    }
};
#else
class NullSessionKeystore final : public ISessionKeystore {
public:
    bool isPersistentAvailable() const override { return false; }
    bool writeBlob(const QString &, const QByteArray &) override { return false; }
    std::optional<QByteArray> readBlob(const QString &) override { return std::nullopt; }
    bool clearBlob(const QString &) override { return true; }
};
#endif

} // namespace

bool AccountSessionData::isValid() const {
    return !accountId.trimmed().isEmpty() && !email.trimmed().isEmpty() && !refreshToken.isEmpty() &&
           cachedCfgKey.size() == kAccountKeyBytes && cfgWrapKey.size() == kAccountKeyBytes && cfgKeyEpoch >= 1;
}

void AccountSessionData::wipe() {
    accountId.clear();
    email.clear();
    refreshToken.clear();
    secureWipe(cachedCfgKey);
    secureWipe(cfgWrapKey);
    cfgKeyEnvelope.clear();
    cfgKeyEpoch = 0;
}

std::unique_ptr<ISessionKeystore> createPlatformSessionKeystore() {
#ifdef Q_OS_WIN
    return std::make_unique<WinDpapiSessionKeystore>();
#elif defined(Q_OS_MACOS)
    return std::make_unique<MacKeychainSessionKeystore>();
#else
    return std::make_unique<NullSessionKeystore>();
#endif
}

AccountSessionStore::AccountSessionStore(QString dataDirectory, std::unique_ptr<ISessionKeystore> keystore)
    : dataDirectory_(std::move(dataDirectory)),
      keystore_(keystore ? std::move(keystore) : createPlatformSessionKeystore()) {}

AccountSessionStore::~AccountSessionStore() {
    if (memorySession_) {
        memorySession_->wipe();
        memorySession_.reset();
    }
}

bool AccountSessionStore::isPersistentAvailable() const {
    return keystore_ && keystore_->isPersistentAvailable();
}

QString AccountSessionStore::deviceId() {
    const QString path = deviceIdPath(dataDirectory_);
    if (!dataDirectory_.isEmpty()) {
        QFile file(path);
        if (file.exists() && file.open(QIODevice::ReadOnly)) {
            const QString existing = QString::fromUtf8(file.readAll()).trimmed();
            if (!existing.isEmpty() && existing.size() <= 64) {
                return existing;
            }
        }
    }
    const QString generated = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!dataDirectory_.isEmpty()) {
        QDir().mkpath(dataDirectory_);
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
            const QByteArray bytes = generated.toUtf8();
            if (file.write(bytes) == bytes.size()) {
                file.commit();
            }
        }
    }
    return generated;
}

QByteArray AccountSessionStore::serializeSession(const AccountSessionData &session) {
    if (!session.isValid()) return {};
    QJsonObject obj;
    obj.insert(QStringLiteral("v"), kSessionRecordVersion);
    obj.insert(QStringLiteral("accountId"), session.accountId);
    obj.insert(QStringLiteral("email"), session.email);
    obj.insert(QStringLiteral("refreshToken"), session.refreshToken);
    obj.insert(QStringLiteral("cachedCfgKey"), QString::fromLatin1(session.cachedCfgKey.toBase64()));
    obj.insert(QStringLiteral("cfgWrapKey"), QString::fromLatin1(session.cfgWrapKey.toBase64()));
    obj.insert(QStringLiteral("cfgKeyEnvelope"), QString::fromLatin1(session.cfgKeyEnvelope.toBase64()));
    obj.insert(QStringLiteral("cfgKeyEpoch"), static_cast<qint64>(session.cfgKeyEpoch));
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

std::optional<AccountSessionData> AccountSessionStore::deserializeSession(const QByteArray &raw) {
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    const QJsonObject obj = doc.object();
    if (obj.value(QStringLiteral("v")).toInt() != kSessionRecordVersion) return std::nullopt;

    AccountSessionData out;
    out.accountId = obj.value(QStringLiteral("accountId")).toString().trimmed();
    out.email = obj.value(QStringLiteral("email")).toString().trimmed();
    out.refreshToken = obj.value(QStringLiteral("refreshToken")).toString();
    out.cachedCfgKey = QByteArray::fromBase64(obj.value(QStringLiteral("cachedCfgKey")).toString().toLatin1());
    out.cfgWrapKey = QByteArray::fromBase64(obj.value(QStringLiteral("cfgWrapKey")).toString().toLatin1());
    out.cfgKeyEnvelope = QByteArray::fromBase64(obj.value(QStringLiteral("cfgKeyEnvelope")).toString().toLatin1());
    const qint64 epoch = obj.value(QStringLiteral("cfgKeyEpoch")).toInteger();
    if (epoch < 1 || epoch > 0xFFFFFFFFLL) {
        out.wipe();
        return std::nullopt;
    }
    out.cfgKeyEpoch = static_cast<uint32_t>(epoch);
    if (!out.isValid()) {
        out.wipe();
        return std::nullopt;
    }
    return out;
}

bool AccountSessionStore::saveSession(const AccountSessionData &session, bool keepSignedIn) {
    if (!session.isValid()) return false;
    memorySession_ = session;
    loadedFromDisk_ = true;
    if (!keepSignedIn) {
        keepSignedIn_ = false;
        if (keystore_) keystore_->clearBlob(dataDirectory_);
        return true;
    }
    if (!isPersistentAvailable()) {
        keepSignedIn_ = false;
        return false;
    }
    QByteArray serialized = serializeSession(session);
    const bool written = !serialized.isEmpty() && keystore_->writeBlob(dataDirectory_, serialized);
    secureWipe(serialized);
    keepSignedIn_ = written;
    return written;
}

std::optional<AccountSessionData> AccountSessionStore::loadSession() {
    if (memorySession_ && memorySession_->isValid()) {
        return memorySession_;
    }
    if (loadedFromDisk_) return std::nullopt;
    loadedFromDisk_ = true;
    if (!isPersistentAvailable()) return std::nullopt;

    std::optional<QByteArray> blob = keystore_->readBlob(dataDirectory_);
    if (!blob.has_value()) return std::nullopt;
    std::optional<AccountSessionData> parsed = deserializeSession(*blob);
    secureWipe(*blob);
    if (!parsed.has_value()) return std::nullopt;

    memorySession_ = parsed;
    keepSignedIn_ = true;
    return memorySession_;
}

bool AccountSessionStore::updateRefreshToken(const QString &refreshToken) {
    if (refreshToken.isEmpty() || !memorySession_ || !memorySession_->isValid()) return false;
    memorySession_->refreshToken = refreshToken;
    if (!keepSignedIn_) return true;
    return saveSession(*memorySession_, true);
}

bool AccountSessionStore::updateConfigKeyState(const QByteArray &cachedCfgKey, const QByteArray &cfgWrapKey,
                                               const QByteArray &cfgKeyEnvelope, uint32_t cfgKeyEpoch) {
    if (cachedCfgKey.size() != kAccountKeyBytes || cfgWrapKey.size() != kAccountKeyBytes || cfgKeyEpoch < 1 ||
        !memorySession_) {
        return false;
    }
    memorySession_->cachedCfgKey = cachedCfgKey;
    memorySession_->cfgWrapKey = cfgWrapKey;
    memorySession_->cfgKeyEnvelope = cfgKeyEnvelope;
    memorySession_->cfgKeyEpoch = cfgKeyEpoch;
    if (!keepSignedIn_) return true;
    return saveSession(*memorySession_, true);
}

void AccountSessionStore::clearSession() {
    if (memorySession_) {
        memorySession_->wipe();
        memorySession_.reset();
    }
    keepSignedIn_ = false;
    loadedFromDisk_ = true;
    if (keystore_) {
        keystore_->clearBlob(dataDirectory_);
    }
}

} // namespace ashdesk
