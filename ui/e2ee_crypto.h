#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace ashdesk {

enum class KdfAlgorithm : uint8_t {
    Argon2id = 1,
};

struct PreloginKdfParams {
    KdfAlgorithm alg = KdfAlgorithm::Argon2id;
    QByteArray salt;
    uint32_t memoryKib = 32768;
    uint32_t iterations = 6;
    uint32_t parallelism = 4;
};

constexpr uint32_t kMinArgon2MemoryKib = 16384;
constexpr uint32_t kMaxArgon2MemoryKib = 262144;
constexpr uint32_t kMinArgon2Iterations = 2;
constexpr uint32_t kMaxArgon2Iterations = 10;
constexpr uint32_t kMinArgon2Parallelism = 1;
constexpr uint32_t kMaxArgon2Parallelism = 16;
constexpr qsizetype kKdfSaltBytes = 16;
constexpr qsizetype kAccountKeyBytes = 32;
constexpr qsizetype kAeadNonceBytes = 24;
constexpr qsizetype kAeadTagBytes = 16;

struct DerivedAccountKeys {
    std::array<uint8_t, 32> authVerifier{};
    std::array<uint8_t, 32> cfgWrapKey{};
    bool valid = false;

    DerivedAccountKeys() = default;
    ~DerivedAccountKeys();
    DerivedAccountKeys(const DerivedAccountKeys &) = default;
    DerivedAccountKeys &operator=(const DerivedAccountKeys &) = default;
    DerivedAccountKeys(DerivedAccountKeys &&other) noexcept;
    DerivedAccountKeys &operator=(DerivedAccountKeys &&other) noexcept;

    void wipe();
};

void secureWipe(void *data, size_t size);
void secureWipe(QByteArray &buffer);

QByteArray randomBytes(qsizetype count);

bool validatePreloginKdf(const PreloginKdfParams &params);

QByteArray hmacSha256(QByteArrayView key, QByteArrayView data);
QByteArray hkdfSha256(QByteArrayView ikm, QByteArrayView salt, QByteArrayView info, qsizetype outLength = 32);

DerivedAccountKeys deriveAccountKeys(QByteArrayView passwordUtf8, const PreloginKdfParams &params);

QByteArray buildCfgKeyAad(const QString &accountId, uint32_t cfgKeyEpoch);

// "ADSE" v1 XChaCha20-Poly1305 encrypted envelope (with optional KDF metadata header).
QByteArray aeadSeal(QByteArrayView key32, QByteArrayView plaintext, QByteArrayView aad,
                    const std::optional<PreloginKdfParams> &kdfHeader = std::nullopt);
std::optional<QByteArray> aeadOpen(QByteArrayView key32, QByteArrayView sealed, QByteArrayView aad);
bool parseEnvelopeKdf(QByteArrayView sealed, PreloginKdfParams &outParams);

// D1-03 secrets E2EE helpers: 16-char (80-bit) Crockford Base32 recovery code, K_sec proof, dual envelopes.
inline constexpr uint8_t kSecEnvelopeSlotPassphrase = 1;
inline constexpr uint8_t kSecEnvelopeSlotRecovery = 2;

QString generateRecoveryCode();
std::optional<QByteArray> normalizeRecoveryCode(const QString &input);
QByteArray deriveSecProofKey(QByteArrayView secKey32);
QByteArray computeSecProofVerifier(QByteArrayView secKey32);
QByteArray computeSecProofHmac(QByteArrayView secKey32, uint32_t newEpoch);
QByteArray buildSecretsEnvelopeAad(const QString &accountId, uint32_t secKeyEpoch, uint8_t slotType);
QByteArray sealSecretsEnvelope(QByteArrayView secretUtf8OrEntropy, const PreloginKdfParams &kdf,
                               QByteArrayView secKey32, const QString &accountId, uint32_t secKeyEpoch,
                               uint8_t slotType);
std::optional<QByteArray> openSecretsEnvelope(QByteArrayView secretUtf8OrEntropy, QByteArrayView envelope,
                                              const QString &accountId, uint32_t secKeyEpoch, uint8_t slotType);
std::optional<QByteArray> decryptCfgEnvelopeWithPassword(QByteArrayView candidatePasswordUtf8,
                                                       QByteArrayView cfgKeyEnvelope, const QString &accountId,
                                                       uint32_t cfgKeyEpoch, const QString &email = {});

} // namespace ashdesk
