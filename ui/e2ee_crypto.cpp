#include "e2ee_crypto.h"

#include "monocypher.h"

#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <cstring>
#include <vector>

namespace ashdesk {
namespace {

constexpr char kEnvelopeMagic[4] = {'A', 'D', 'S', 'E'};
constexpr uint8_t kEnvelopeVersion = 1;
constexpr uint8_t kFlagHasKdfHeader = 0x01;
constexpr qsizetype kBaseHeaderBytes = 6;   // magic[4] + version[1] + flags[1]
constexpr qsizetype kKdfHeaderBytes = 29;   // alg[1] + mem[4] + iter[4] + par[4] + salt[16]

void appendBe32(QByteArray &out, uint32_t value) {
    out.append(static_cast<char>((value >> 24U) & 0xFFU));
    out.append(static_cast<char>((value >> 16U) & 0xFFU));
    out.append(static_cast<char>((value >> 8U) & 0xFFU));
    out.append(static_cast<char>(value & 0xFFU));
}

uint32_t readBe32(const uint8_t *p) {
    return (static_cast<uint32_t>(p[0]) << 24U) | (static_cast<uint32_t>(p[1]) << 16U) |
           (static_cast<uint32_t>(p[2]) << 8U) | static_cast<uint32_t>(p[3]);
}

QByteArray toByteArray(QByteArrayView view) {
    return QByteArray(view.constData(), view.size());
}

bool parseEnvelopeLayout(QByteArrayView sealed, qsizetype &headerLenOut, std::optional<PreloginKdfParams> *kdfOut) {
    if (sealed.size() < kBaseHeaderBytes + kAeadNonceBytes + kAeadTagBytes) return false;
    const auto *raw = reinterpret_cast<const uint8_t *>(sealed.constData());
    if (std::memcmp(raw, kEnvelopeMagic, sizeof(kEnvelopeMagic)) != 0) return false;
    if (raw[4] != kEnvelopeVersion) return false;
    const uint8_t flags = raw[5];
    if ((flags & ~kFlagHasKdfHeader) != 0) return false;

    qsizetype headerLen = kBaseHeaderBytes;
    if ((flags & kFlagHasKdfHeader) != 0) {
        if (sealed.size() < kBaseHeaderBytes + kKdfHeaderBytes + kAeadNonceBytes + kAeadTagBytes) return false;
        PreloginKdfParams params;
        params.alg = static_cast<KdfAlgorithm>(raw[headerLen]);
        params.memoryKib = readBe32(raw + headerLen + 1);
        params.iterations = readBe32(raw + headerLen + 5);
        params.parallelism = readBe32(raw + headerLen + 9);
        params.salt = QByteArray(reinterpret_cast<const char *>(raw + headerLen + 13), kKdfSaltBytes);
        if (!validatePreloginKdf(params)) return false;
        if (kdfOut) *kdfOut = std::move(params);
        headerLen += kKdfHeaderBytes;
    } else if (kdfOut) {
        kdfOut->reset();
    }
    headerLenOut = headerLen;
    return true;
}

} // namespace

DerivedAccountKeys::~DerivedAccountKeys() {
    wipe();
}

DerivedAccountKeys::DerivedAccountKeys(DerivedAccountKeys &&other) noexcept
    : authVerifier(other.authVerifier), cfgWrapKey(other.cfgWrapKey), valid(other.valid) {
    other.wipe();
}

DerivedAccountKeys &DerivedAccountKeys::operator=(DerivedAccountKeys &&other) noexcept {
    if (this != &other) {
        wipe();
        authVerifier = other.authVerifier;
        cfgWrapKey = other.cfgWrapKey;
        valid = other.valid;
        other.wipe();
    }
    return *this;
}

void DerivedAccountKeys::wipe() {
    secureWipe(authVerifier.data(), authVerifier.size());
    secureWipe(cfgWrapKey.data(), cfgWrapKey.size());
    valid = false;
}

void secureWipe(void *data, size_t size) {
    if (data && size > 0) {
        crypto_wipe(data, size);
    }
}

void secureWipe(QByteArray &buffer) {
    if (!buffer.isEmpty()) {
        crypto_wipe(buffer.data(), static_cast<size_t>(buffer.size()));
    }
    buffer.clear();
}

QByteArray randomBytes(qsizetype count) {
    if (count <= 0) return {};
    QByteArray out(count, Qt::Uninitialized);
    QRandomGenerator *rng = QRandomGenerator::system();
    qsizetype offset = 0;
    while (offset < count) {
        const quint32 word = rng->generate();
        const qsizetype chunk = std::min<qsizetype>(4, count - offset);
        std::memcpy(out.data() + offset, &word, static_cast<size_t>(chunk));
        offset += chunk;
    }
    return out;
}

bool validatePreloginKdf(const PreloginKdfParams &params) {
    return params.alg == KdfAlgorithm::Argon2id && params.salt.size() == kKdfSaltBytes &&
           params.memoryKib >= kMinArgon2MemoryKib && params.memoryKib <= kMaxArgon2MemoryKib &&
           params.iterations >= kMinArgon2Iterations && params.iterations <= kMaxArgon2Iterations &&
           params.parallelism >= kMinArgon2Parallelism && params.parallelism <= kMaxArgon2Parallelism;
}

QByteArray hmacSha256(QByteArrayView key, QByteArrayView data) {
    return QMessageAuthenticationCode::hash(toByteArray(data), toByteArray(key), QCryptographicHash::Sha256);
}

QByteArray hkdfSha256(QByteArrayView ikm, QByteArrayView salt, QByteArrayView info, qsizetype outLength) {
    if (outLength <= 0 || outLength > 255 * 32) return {};
    QByteArray effectiveSalt = toByteArray(salt);
    if (effectiveSalt.isEmpty()) {
        effectiveSalt = QByteArray(32, '\0');
    }
    QByteArray prk = hmacSha256(effectiveSalt, ikm);

    QByteArray okm;
    okm.reserve(outLength);
    QByteArray prev;
    uint8_t counter = 1;
    while (okm.size() < outLength) {
        QMessageAuthenticationCode mac(QCryptographicHash::Sha256, prk);
        if (!prev.isEmpty()) mac.addData(prev);
        if (!info.isEmpty()) mac.addData(toByteArray(info));
        const char counterByte = static_cast<char>(counter);
        mac.addData(QByteArrayView(&counterByte, 1));
        prev = mac.result();
        const qsizetype take = std::min<qsizetype>(prev.size(), outLength - okm.size());
        okm.append(prev.constData(), take);
        ++counter;
    }
    secureWipe(prk);
    secureWipe(prev);
    return okm;
}

DerivedAccountKeys deriveAccountKeys(QByteArrayView passwordUtf8, const PreloginKdfParams &params) {
    DerivedAccountKeys result;
    if (!validatePreloginKdf(params) || passwordUtf8.size() > 1024) {
        return result;
    }
    const size_t workBytes = static_cast<size_t>(params.memoryKib) * 1024ULL;
    std::vector<uint8_t> workArea(workBytes);
    std::array<uint8_t, 32> masterKey{};

    crypto_argon2_config config{};
    config.algorithm = CRYPTO_ARGON2_ID;
    config.nb_blocks = params.memoryKib;
    config.nb_passes = params.iterations;
    config.nb_lanes = params.parallelism;

    crypto_argon2_inputs inputs{};
    inputs.pass = passwordUtf8.isEmpty() ? reinterpret_cast<const uint8_t *>("")
                                         : reinterpret_cast<const uint8_t *>(passwordUtf8.constData());
    inputs.salt = reinterpret_cast<const uint8_t *>(params.salt.constData());
    inputs.pass_size = static_cast<uint32_t>(passwordUtf8.size());
    inputs.salt_size = static_cast<uint32_t>(params.salt.size());

    crypto_argon2(masterKey.data(), static_cast<uint32_t>(masterKey.size()), workArea.data(), config, inputs,
                  crypto_argon2_no_extras);

    const QByteArrayView masterView(reinterpret_cast<const char *>(masterKey.data()),
                                    static_cast<qsizetype>(masterKey.size()));
    QByteArray authBytes = hkdfSha256(masterView, {}, QByteArrayView("ashdesk-account-auth-v1"), 32);
    QByteArray wrapBytes = hkdfSha256(masterView, {}, QByteArrayView("ashdesk-cfg-wrap-v1"), 32);

    secureWipe(masterKey.data(), masterKey.size());
    secureWipe(workArea.data(), workArea.size());

    if (authBytes.size() == 32 && wrapBytes.size() == 32) {
        std::memcpy(result.authVerifier.data(), authBytes.constData(), 32);
        std::memcpy(result.cfgWrapKey.data(), wrapBytes.constData(), 32);
        result.valid = true;
    }
    secureWipe(authBytes);
    secureWipe(wrapBytes);
    return result;
}

QByteArray buildCfgKeyAad(const QString &accountId, uint32_t cfgKeyEpoch) {
    return QByteArray("ashdesk:cfg-key:v1:") + accountId.toUtf8() + QByteArray(":") +
           QByteArray::number(static_cast<qulonglong>(cfgKeyEpoch));
}

QByteArray aeadSeal(QByteArrayView key32, QByteArrayView plaintext, QByteArrayView aad,
                    const std::optional<PreloginKdfParams> &kdfHeader) {
    if (key32.size() != kAccountKeyBytes) return {};
    if (kdfHeader.has_value() && !validatePreloginKdf(*kdfHeader)) return {};

    QByteArray out;
    out.append(kEnvelopeMagic, sizeof(kEnvelopeMagic));
    out.append(static_cast<char>(kEnvelopeVersion));
    out.append(static_cast<char>(kdfHeader.has_value() ? kFlagHasKdfHeader : 0));
    if (kdfHeader.has_value()) {
        out.append(static_cast<char>(kdfHeader->alg));
        appendBe32(out, kdfHeader->memoryKib);
        appendBe32(out, kdfHeader->iterations);
        appendBe32(out, kdfHeader->parallelism);
        out.append(kdfHeader->salt);
    }

    QByteArray fullAad = out;
    fullAad.append(aad.constData(), aad.size());

    const QByteArray nonce = randomBytes(kAeadNonceBytes);
    QByteArray mac(kAeadTagBytes, Qt::Uninitialized);
    QByteArray ciphertext(plaintext.size(), Qt::Uninitialized);

    const uint8_t *ptPtr =
        plaintext.isEmpty() ? nullptr : reinterpret_cast<const uint8_t *>(plaintext.constData());
    uint8_t *ctPtr = ciphertext.isEmpty() ? nullptr : reinterpret_cast<uint8_t *>(ciphertext.data());
    const uint8_t *aadPtr =
        fullAad.isEmpty() ? nullptr : reinterpret_cast<const uint8_t *>(fullAad.constData());

    crypto_aead_lock(ctPtr, reinterpret_cast<uint8_t *>(mac.data()),
                     reinterpret_cast<const uint8_t *>(key32.constData()),
                     reinterpret_cast<const uint8_t *>(nonce.constData()), aadPtr,
                     static_cast<size_t>(fullAad.size()), ptPtr, static_cast<size_t>(plaintext.size()));

    out.append(nonce);
    out.append(mac);
    out.append(ciphertext);
    return out;
}

std::optional<QByteArray> aeadOpen(QByteArrayView key32, QByteArrayView sealed, QByteArrayView aad) {
    if (key32.size() != kAccountKeyBytes) return std::nullopt;
    qsizetype headerLen = 0;
    if (!parseEnvelopeLayout(sealed, headerLen, nullptr)) return std::nullopt;

    QByteArray fullAad(sealed.constData(), headerLen);
    fullAad.append(aad.constData(), aad.size());

    const qsizetype nonceOff = headerLen;
    const qsizetype macOff = nonceOff + kAeadNonceBytes;
    const qsizetype ctOff = macOff + kAeadTagBytes;
    const qsizetype ctLen = sealed.size() - ctOff;

    QByteArray plaintext(ctLen, Qt::Uninitialized);
    uint8_t *ptPtr = plaintext.isEmpty() ? nullptr : reinterpret_cast<uint8_t *>(plaintext.data());
    const uint8_t *ctPtr =
        ctLen == 0 ? nullptr : reinterpret_cast<const uint8_t *>(sealed.constData() + ctOff);
    const uint8_t *aadPtr =
        fullAad.isEmpty() ? nullptr : reinterpret_cast<const uint8_t *>(fullAad.constData());

    const int rc = crypto_aead_unlock(
        ptPtr, reinterpret_cast<const uint8_t *>(sealed.constData() + macOff),
        reinterpret_cast<const uint8_t *>(key32.constData()),
        reinterpret_cast<const uint8_t *>(sealed.constData() + nonceOff), aadPtr,
        static_cast<size_t>(fullAad.size()), ctPtr, static_cast<size_t>(ctLen));
    if (rc != 0) {
        secureWipe(plaintext);
        return std::nullopt;
    }
    return plaintext;
}

bool parseEnvelopeKdf(QByteArrayView sealed, PreloginKdfParams &outParams) {
    qsizetype headerLen = 0;
    std::optional<PreloginKdfParams> parsed;
    if (!parseEnvelopeLayout(sealed, headerLen, &parsed) || !parsed.has_value()) {
        return false;
    }
    outParams = std::move(*parsed);
    return true;
}

namespace {

constexpr const char kCrockfordAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
constexpr qsizetype kRecoveryEntropyBytes = 10;
constexpr qsizetype kRecoveryCodeChars = 16;

QByteArray accountIdBytes16Helper(const QString &accountId) {
    const QUuid uuid = QUuid::fromString(accountId);
    if (!uuid.isNull()) return uuid.toRfc4122();
    return QCryptographicHash::hash(accountId.toUtf8(), QCryptographicHash::Sha256).left(16);
}

QByteArray deriveSecretsWrapKey(QByteArrayView secretBytes, const PreloginKdfParams &params) {
    if (!validatePreloginKdf(params) || secretBytes.size() > 1024) return {};
    const size_t workBytes = static_cast<size_t>(params.memoryKib) * 1024ULL;
    std::vector<uint8_t> workArea(workBytes);
    std::array<uint8_t, 32> masterKey{};

    crypto_argon2_config config{};
    config.algorithm = CRYPTO_ARGON2_ID;
    config.nb_blocks = params.memoryKib;
    config.nb_passes = params.iterations;
    config.nb_lanes = params.parallelism;

    crypto_argon2_inputs inputs{};
    inputs.pass = secretBytes.isEmpty() ? reinterpret_cast<const uint8_t *>("")
                                        : reinterpret_cast<const uint8_t *>(secretBytes.constData());
    inputs.salt = reinterpret_cast<const uint8_t *>(params.salt.constData());
    inputs.pass_size = static_cast<uint32_t>(secretBytes.size());
    inputs.salt_size = static_cast<uint32_t>(params.salt.size());

    crypto_argon2(masterKey.data(), static_cast<uint32_t>(masterKey.size()), workArea.data(), config, inputs,
                  crypto_argon2_no_extras);

    const QByteArrayView masterView(reinterpret_cast<const char *>(masterKey.data()),
                                    static_cast<qsizetype>(masterKey.size()));
    QByteArray wrapKey = hkdfSha256(masterView, {}, QByteArrayView("ashdesk-sec-wrap-v1"), 32);

    secureWipe(masterKey.data(), masterKey.size());
    secureWipe(workArea.data(), workArea.size());
    return wrapKey;
}

} // namespace

QString generateRecoveryCode() {
    QByteArray entropy = randomBytes(kRecoveryEntropyBytes);
    QString encoded;
    encoded.reserve(kRecoveryCodeChars + 3);
    int bitBuffer = 0;
    int bitCount = 0;
    int emitted = 0;
    for (const char byte : std::as_const(entropy)) {
        bitBuffer = (bitBuffer << 8) | static_cast<uint8_t>(byte);
        bitCount += 8;
        while (bitCount >= 5) {
            bitCount -= 5;
            const int idx = (bitBuffer >> bitCount) & 0x1F;
            if (emitted > 0 && (emitted % 4) == 0) encoded.append(u'-');
            encoded.append(QChar::fromLatin1(kCrockfordAlphabet[idx]));
            ++emitted;
        }
    }
    secureWipe(entropy);
    return encoded;
}

std::optional<QByteArray> normalizeRecoveryCode(const QString &input) {
    QString clean;
    clean.reserve(kRecoveryCodeChars);
    for (const QChar ch : input) {
        if (ch.isSpace() || ch == u'-') continue;
        QChar upper = ch.toUpper();
        if (upper == u'O') upper = u'0';
        else if (upper == u'I' || upper == u'L') upper = u'1';
        clean.append(upper);
    }
    if (clean.size() != kRecoveryCodeChars) return std::nullopt;

    QByteArray entropy;
    entropy.reserve(kRecoveryEntropyBytes);
    int bitBuffer = 0;
    int bitCount = 0;
    for (const QChar ch : clean) {
        const char latin = ch.toLatin1();
        const char *pos = std::find(kCrockfordAlphabet, kCrockfordAlphabet + 32, latin);
        if (pos == kCrockfordAlphabet + 32) {
            secureWipe(entropy);
            return std::nullopt;
        }
        const int val = static_cast<int>(pos - kCrockfordAlphabet);
        bitBuffer = (bitBuffer << 5) | val;
        bitCount += 5;
        if (bitCount >= 8) {
            bitCount -= 8;
            entropy.append(static_cast<char>((bitBuffer >> bitCount) & 0xFF));
        }
    }
    if (entropy.size() != kRecoveryEntropyBytes) {
        secureWipe(entropy);
        return std::nullopt;
    }
    return entropy;
}

QByteArray deriveSecProofKey(QByteArrayView secKey32) {
    if (secKey32.size() != kAccountKeyBytes) return {};
    return hkdfSha256(secKey32, {}, QByteArrayView("ashdesk-sec-proof-v1"), 32);
}

QByteArray computeSecProofVerifier(QByteArrayView secKey32) {
    QByteArray proofKey = deriveSecProofKey(secKey32);
    if (proofKey.size() != kAccountKeyBytes) return {};
    const QByteArray verifier = QCryptographicHash::hash(proofKey, QCryptographicHash::Sha256);
    secureWipe(proofKey);
    return verifier;
}

QByteArray computeSecProofHmac(QByteArrayView secKey32, uint32_t newEpoch) {
    QByteArray proofKey = deriveSecProofKey(secKey32);
    if (proofKey.size() != kAccountKeyBytes) return {};
    const QByteArray msg = QByteArray("envelope:") + QByteArray::number(static_cast<qulonglong>(newEpoch));
    const QByteArray mac = hmacSha256(proofKey, msg);
    secureWipe(proofKey);
    return mac;
}

QByteArray buildSecretsEnvelopeAad(const QString &accountId, uint32_t secKeyEpoch, uint8_t slotType) {
    QByteArray aad;
    aad.reserve(39);
    aad.append("ashdesk-sec-env-v1", 18);
    aad.append(accountIdBytes16Helper(accountId));
    const quint32 beEpoch = qToBigEndian(static_cast<quint32>(secKeyEpoch));
    aad.append(reinterpret_cast<const char *>(&beEpoch), 4);
    aad.append(static_cast<char>(slotType));
    return aad;
}

QByteArray sealSecretsEnvelope(QByteArrayView secretUtf8OrEntropy, const PreloginKdfParams &kdf,
                               QByteArrayView secKey32, const QString &accountId, uint32_t secKeyEpoch,
                               uint8_t slotType) {
    if (secKey32.size() != kAccountKeyBytes || !validatePreloginKdf(kdf)) return {};
    QByteArray wrapKey = deriveSecretsWrapKey(secretUtf8OrEntropy, kdf);
    if (wrapKey.size() != kAccountKeyBytes) return {};
    const QByteArray aad = buildSecretsEnvelopeAad(accountId, secKeyEpoch, slotType);
    const QByteArray sealed = aeadSeal(wrapKey, secKey32, aad, kdf);
    secureWipe(wrapKey);
    return sealed;
}

std::optional<QByteArray> openSecretsEnvelope(QByteArrayView secretUtf8OrEntropy, QByteArrayView envelope,
                                              const QString &accountId, uint32_t secKeyEpoch, uint8_t slotType) {
    PreloginKdfParams kdf;
    if (!parseEnvelopeKdf(envelope, kdf) || !validatePreloginKdf(kdf)) return std::nullopt;
    QByteArray wrapKey = deriveSecretsWrapKey(secretUtf8OrEntropy, kdf);
    if (wrapKey.size() != kAccountKeyBytes) return std::nullopt;
    const QByteArray aad = buildSecretsEnvelopeAad(accountId, secKeyEpoch, slotType);
    std::optional<QByteArray> opened = aeadOpen(wrapKey, envelope, aad);
    secureWipe(wrapKey);
    if (!opened.has_value() || opened->size() != kAccountKeyBytes) {
        if (opened.has_value()) secureWipe(*opened);
        return std::nullopt;
    }
    return opened;
}

std::optional<QByteArray> decryptCfgEnvelopeWithPassword(QByteArrayView candidatePasswordUtf8,
                                                       QByteArrayView cfgKeyEnvelope, const QString &accountId,
                                                       uint32_t cfgKeyEpoch, const QString &email) {
    PreloginKdfParams kdf;
    if (!parseEnvelopeKdf(cfgKeyEnvelope, kdf) || !validatePreloginKdf(kdf)) return std::nullopt;
    DerivedAccountKeys keys = deriveAccountKeys(candidatePasswordUtf8, kdf);
    if (!keys.valid) {
        keys.wipe();
        return std::nullopt;
    }
    const QByteArrayView wrapView(reinterpret_cast<const char *>(keys.cfgWrapKey.data()),
                                  static_cast<qsizetype>(keys.cfgWrapKey.size()));
    std::optional<QByteArray> opened = aeadOpen(wrapView, cfgKeyEnvelope, buildCfgKeyAad(accountId, cfgKeyEpoch));
    if (!opened.has_value() && !email.trimmed().isEmpty()) {
        opened = aeadOpen(wrapView, cfgKeyEnvelope,
                          QByteArray("ashdesk:cfg-key:v1:") + email.trimmed().toLower().toUtf8());
    }
    if (!opened.has_value()) {
        opened = aeadOpen(wrapView, cfgKeyEnvelope, QByteArray());
    }
    keys.wipe();
    return opened;
}

} // namespace ashdesk
