#include "account_client.h"

#include <QAuthenticator>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QUrl>
#include <algorithm>
#include <limits>
#include <memory>
#include <utility>

#if QT_CONFIG(ssl)
#include <QSslError>
#endif

namespace ashdesk {
namespace {

constexpr int kDefaultHttpTimeoutMs = 10000;
constexpr int kLogoutHttpTimeoutMs = 3000;

uint32_t clampUint32(qint64 value) {
    return static_cast<uint32_t>(std::clamp<qint64>(value, 0, static_cast<qint64>(std::numeric_limits<uint32_t>::max())));
}

QString normalizeValidAccountUrl(const QString &rawInput, QString *errorOut = nullptr) {
    QString raw = rawInput.trimmed();
    while (raw.endsWith(u'/')) raw.chop(1);
    if (raw.isEmpty()) {
        if (errorOut) *errorOut = QCoreApplication::translate("ashdesk", "连不上账号服务器，检查网络后再试");
        return {};
    }
    const QUrl url(raw, QUrl::StrictMode);
    if (!url.isValid() || url.host().trimmed().isEmpty() || !url.userInfo().isEmpty() || url.hasQuery() ||
        url.hasFragment()) {
        if (errorOut) *errorOut = QCoreApplication::translate("ashdesk", "地址写法不对");
        return {};
    }
    const QString scheme = url.scheme().toLower();
    if (scheme == QLatin1String("http")) {
        if (!isLoopbackHost(url.host())) {
            if (errorOut) *errorOut = QCoreApplication::translate("ashdesk", "账号服务器必须使用 https://");
            return {};
        }
    } else if (scheme != QLatin1String("https")) {
        if (errorOut) *errorOut = QCoreApplication::translate("ashdesk", "地址写法不对");
        return {};
    }
    if (errorOut) errorOut->clear();
    return url.toString(QUrl::RemoveUserInfo | QUrl::RemoveQuery | QUrl::RemoveFragment);
}

// A configured (type 1-3) but unusable proxy is reported through errorOut; falling back to a direct
// connection would leak account traffic the user meant to route through the proxy.
QNetworkProxy buildOutboundProxy(const DesktopOptions &options, QString *errorOut) {
    errorOut->clear();
    if (options.proxyType < 1 || options.proxyType > 3) {
        return QNetworkProxy(QNetworkProxy::NoProxy);
    }
    QString normAddr;
    Endpoint ep;
    QString err;
    if (!validProxyAddress(options.proxyAddress, &normAddr) || !parseEndpoint(normAddr, 0, ep, err) ||
        ep.port <= 0) {
        *errorOut = QCoreApplication::translate("ashdesk", "代理地址无效，已停止账号请求，请到设置里检查代理");
        return QNetworkProxy(QNetworkProxy::NoProxy);
    }
    const QNetworkProxy::ProxyType type =
        (options.proxyType == 1) ? QNetworkProxy::Socks5Proxy : QNetworkProxy::HttpProxy;
    QNetworkProxy proxy(type, ep.host, static_cast<quint16>(ep.port));
    if (!options.proxyUsername.trimmed().isEmpty()) {
        proxy.setUser(options.proxyUsername.trimmed());
    }
    return proxy;
}

} // namespace

AccountClient::AccountClient(QObject *parent) : QObject(parent) {
    connectProxyAuthentication(&nam_);
}

void AccountClient::connectProxyAuthentication(QNetworkAccessManager *nam) {
    // The password lives only in memory for the lifetime of the answer; without one the 407 surfaces to the caller.
    QObject::connect(nam, &QNetworkAccessManager::proxyAuthenticationRequired, this,
                     [this](const QNetworkProxy &proxy, QAuthenticator *auth) {
                         if (!proxyPasswordProvider_ || proxy.user().isEmpty()) return;
                         const QByteArray password = proxyPasswordProvider_();
                         if (password.isEmpty()) return;
                         auth->setUser(proxy.user());
                         auth->setPassword(QString::fromUtf8(password));
                     });
}

void AccountClient::applyNetworkOptions(const DesktopOptions &options) {
    allowInsecureTls_ = options.allowInsecureTls;
    nam_.setProxy(buildOutboundProxy(options, &proxyError_));
    configError_.clear();
    baseUrl_ = effectiveAccountBaseUrl(options, &configError_);
}

void AccountClient::setProxyPasswordProvider(std::function<QByteArray()> provider) {
    proxyPasswordProvider_ = std::move(provider);
}

void AccountClient::setBaseUrl(const QString &baseUrl) {
    configError_.clear();
    baseUrl_ = normalizeValidAccountUrl(baseUrl, &configError_);
}

void AccountClient::setTokens(const QString &accessToken, const QString &refreshToken) {
    accessToken_ = accessToken;
    refreshToken_ = refreshToken;
}

void AccountClient::clearTokens() {
    accessToken_.clear();
    refreshToken_.clear();
}

QString AccountClient::currentPlatformTag() {
#ifdef Q_OS_WIN
    return QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("macos");
#else
    return QStringLiteral("linux");
#endif
}

QString AccountClient::localizedErrorMessage(const AccountApiStatus &status) {
    if (status.errorCode == QLatin1String("invalid_credentials")) {
        return QCoreApplication::translate("ashdesk", "邮箱或密码不对");
    }
    if (status.errorCode == QLatin1String("current_password_wrong")) {
        return QCoreApplication::translate("ashdesk", "当前密码不对");
    }
    if (status.errorCode == QLatin1String("wrong_password")) {
        return QCoreApplication::translate("ashdesk", "账号密码不对");
    }
    if (status.errorCode == QLatin1String("email_exists")) {
        return QCoreApplication::translate("ashdesk", "这个邮箱已经注册过了，请直接登录");
    }
    if (status.errorCode == QLatin1String("otp_invalid") || status.errorCode == QLatin1String("invalid_code")) {
        if (status.remainingAttempts > 0) {
            return QCoreApplication::translate("ashdesk", "验证码不对或已过期，还能试 %1 次")
                .arg(status.remainingAttempts);
        }
        return QCoreApplication::translate("ashdesk", "验证码已失效，请重新获取");
    }
    if (status.errorCode == QLatin1String("otp_expired")) {
        return QCoreApplication::translate("ashdesk", "验证码已失效，请重新获取");
    }
    if (status.errorCode == QLatin1String("invalid_kdf_params") ||
        status.errorCode == QLatin1String("unsafe_kdf_params")) {
        return QCoreApplication::translate("ashdesk", "账号服务器安全参数异常，已停止登录");
    }
    if (status.errorCode == QLatin1String("mail_unavailable")) {
        return QCoreApplication::translate("ashdesk", "账号服务器暂时没法发送验证码邮件，请联系服务器管理员");
    }
    if (status.errorCode == QLatin1String("session_revoked")) {
        return QCoreApplication::translate("ashdesk", "密码已更改，请重新登录");
    }
    if (status.errorCode == QLatin1String("device_revoked")) {
        return QCoreApplication::translate("ashdesk", "这台设备的登录已被移除，请重新登录");
    }
    if (status.errorCode == QLatin1String("proof_invalid")) {
        return QCoreApplication::translate("ashdesk", "旧同步密钥校验未通过，请确认原口令或恢复码后重试");
    }
    if (status.errorCode == QLatin1String("epoch_mismatch")) {
        return QCoreApplication::translate("ashdesk", "云端同步密钥版本已更新，请重新获取后再试");
    }
    if (status.kind == AccountErrorKind::RateLimited || status.httpStatus == 429) {
        const int wait = std::max(1, status.retryAfterSec);
        if (wait > 120) {
            const int mins = (wait + 59) / 60;
            return QCoreApplication::translate("ashdesk", "尝试太频繁，请 %1 分钟后再试").arg(mins);
        }
        return QCoreApplication::translate("ashdesk", "尝试太频繁，请 %1 秒后再试").arg(wait);
    }
    if (status.kind == AccountErrorKind::InvalidConfig) {
        return status.message.isEmpty()
                   ? QCoreApplication::translate("ashdesk", "连不上账号服务器，检查网络后再试")
                   : status.message;
    }
    if (status.kind == AccountErrorKind::Network || status.kind == AccountErrorKind::Timeout ||
        status.kind == AccountErrorKind::Tls || status.kind == AccountErrorKind::ServerUnavailable) {
        return QCoreApplication::translate("ashdesk", "连不上账号服务器，检查网络后再试");
    }
    return status.message.isEmpty() ? QCoreApplication::translate("ashdesk", "连不上账号服务器，检查网络后再试")
                                    : status.message;
}

QJsonObject AccountClient::kdfToJson(const PreloginKdfParams &kdf) {
    QJsonObject obj;
    obj.insert(QStringLiteral("alg"), QStringLiteral("argon2id"));
    obj.insert(QStringLiteral("salt"), QString::fromLatin1(kdf.salt.toBase64()));
    obj.insert(QStringLiteral("m"), static_cast<qint64>(kdf.memoryKib));
    obj.insert(QStringLiteral("t"), static_cast<qint64>(kdf.iterations));
    obj.insert(QStringLiteral("p"), static_cast<qint64>(kdf.parallelism));
    return obj;
}

QJsonObject AccountClient::deviceToJson(const AccountDevicePayload &device) {
    QJsonObject obj;
    obj.insert(QStringLiteral("device_id"), device.deviceId);
    obj.insert(QStringLiteral("device_name"), device.deviceName);
    if (!device.deviceCode.trimmed().isEmpty()) {
        obj.insert(QStringLiteral("device_code"), device.deviceCode.trimmed());
    }
    obj.insert(QStringLiteral("platform"), device.platform.isEmpty() ? currentPlatformTag() : device.platform);
    return obj;
}

AccountAuthResult AccountClient::parseAuthResponse(const AccountApiStatus &status, const QJsonObject &obj) {
    AccountAuthResult res;
    res.status = status;
    if (!status.ok) return res;
    res.accountId = obj.value(QStringLiteral("account_id")).toString();
    res.email = obj.value(QStringLiteral("email")).toString();
    res.cfgKeyEpoch = clampUint32(obj.value(QStringLiteral("cfg_key_epoch")).toInteger());
    res.cfgKeyEnvelope = QByteArray::fromBase64(obj.value(QStringLiteral("cfg_key_envelope")).toString().toLatin1());
    res.accessToken = obj.value(QStringLiteral("access_token")).toString();
    res.refreshToken = obj.value(QStringLiteral("refresh_token")).toString();
    res.sessionId = obj.value(QStringLiteral("session_id")).toString();
    if (res.accountId.isEmpty() || res.accessToken.isEmpty() || res.refreshToken.isEmpty() || res.cfgKeyEpoch == 0) {
        res.status.ok = false;
        res.status.kind = AccountErrorKind::BadResponse;
        res.status.message = QCoreApplication::translate("ashdesk", "账号服务器返回的数据无效");
    }
    return res;
}

AccountApiStatus AccountClient::buildStatusFromReply(int httpStatus, QNetworkReply::NetworkError netErr,
                                                     const QString &errStr, bool tlsFailed, const QByteArray &rawBody,
                                                     QJsonObject &parsedObj) const {
    AccountApiStatus st;
    st.httpStatus = httpStatus;

    if (!rawBody.isEmpty()) {
        QJsonParseError parseErr{};
        const QJsonDocument doc = QJsonDocument::fromJson(rawBody, &parseErr);
        if (parseErr.error == QJsonParseError::NoError && doc.isObject()) {
            parsedObj = doc.object();
        }
    }

    if (tlsFailed) {
        st.ok = false;
        st.kind = AccountErrorKind::Tls;
        st.message = errStr;
        return st;
    }
    if (netErr == QNetworkReply::OperationCanceledError || netErr == QNetworkReply::TimeoutError) {
        st.ok = false;
        st.kind = AccountErrorKind::Timeout;
        st.message = errStr;
        return st;
    }
    if (netErr == QNetworkReply::ProxyAuthenticationRequiredError) {
        st.ok = false;
        st.kind = AccountErrorKind::InvalidConfig;
        st.message = QCoreApplication::translate("ashdesk", "代理需要密码，请在设置里重新输入代理密码");
        return st;
    }
    if (httpStatus == 0) {
        st.ok = false;
        st.kind = AccountErrorKind::Network;
        st.message = errStr;
        return st;
    }

    if (httpStatus >= 200 && httpStatus < 300) {
        st.ok = true;
        st.kind = AccountErrorKind::None;
        return st;
    }

    st.ok = false;
    st.errorCode = parsedObj.value(QStringLiteral("error")).toString();
    st.message = parsedObj.value(QStringLiteral("message")).toString();
    st.retryAfterSec = parsedObj.value(QStringLiteral("retry_after_sec")).toInt(0);
    if (parsedObj.contains(QStringLiteral("remaining_attempts"))) {
        st.remainingAttempts = parsedObj.value(QStringLiteral("remaining_attempts")).toInt(-1);
    }

    if (httpStatus == 429) {
        st.kind = AccountErrorKind::RateLimited;
    } else if (httpStatus == 401) {
        st.kind = AccountErrorKind::Unauthorized;
    } else if (httpStatus == 409) {
        st.kind = AccountErrorKind::Conflict;
    } else if (httpStatus >= 500) {
        st.kind = AccountErrorKind::ServerUnavailable;
    } else {
        st.kind = AccountErrorKind::ApiError;
    }
    return st;
}

void AccountClient::sendJsonRequest(const QByteArray &method, const QString &path, const QJsonObject &body,
                                    bool authenticated, bool retriedAfterRefresh, int timeoutMs, JsonCallback done) {
    if (!proxyError_.isEmpty()) {
        AccountApiStatus st;
        st.ok = false;
        st.kind = AccountErrorKind::InvalidConfig;
        st.message = proxyError_;
        if (done) done(st, {});
        return;
    }
    QString urlErr = configError_;
    const QString cleanBase = baseUrl_.trimmed().isEmpty() ? QString() : normalizeValidAccountUrl(baseUrl_, &urlErr);
    if (cleanBase.isEmpty()) {
        if (urlErr.isEmpty()) {
            urlErr = QCoreApplication::translate("ashdesk", "连不上账号服务器，检查网络后再试");
        }
        AccountApiStatus st;
        st.ok = false;
        st.kind = AccountErrorKind::InvalidConfig;
        st.message = urlErr;
        if (done) done(st, {});
        return;
    }

    const QString relPath = path.startsWith(u'/') ? path : (u'/' + path);
    const QUrl targetUrl(cleanBase + relPath, QUrl::StrictMode);
    if (!targetUrl.isValid()) {
        AccountApiStatus st;
        st.ok = false;
        st.kind = AccountErrorKind::InvalidConfig;
        st.message = QCoreApplication::translate("ashdesk", "地址写法不对");
        if (done) done(st, {});
        return;
    }

    if (authenticated && accessToken_.isEmpty() && !refreshToken_.isEmpty() && !retriedAfterRefresh) {
        QPointer<AccountClient> self(this);
        enqueueRefreshAndReplay(
            [self, method, path, body, timeoutMs, done]() {
                if (self) self->sendJsonRequest(method, path, body, true, true, timeoutMs, done);
            },
            done);
        return;
    }

    QNetworkRequest req(targetUrl);
    req.setTransferTimeout(timeoutMs > 0 ? timeoutMs : kDefaultHttpTimeoutMs);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/json; charset=utf-8"));
    req.setRawHeader(QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json"));
    if (authenticated && !accessToken_.isEmpty()) {
        req.setRawHeader(QByteArrayLiteral("Authorization"), QByteArrayLiteral("Bearer ") + accessToken_.toUtf8());
    }

    const QByteArray payload =
        (method == "GET" && body.isEmpty()) ? QByteArray() : QJsonDocument(body).toJson(QJsonDocument::Compact);
    QNetworkReply *reply = nam_.sendCustomRequest(req, method, payload);
    const auto tlsFailed = std::make_shared<bool>(false);

#if QT_CONFIG(ssl)
    const bool allowInsecure = allowInsecureTls_;
    connect(reply, &QNetworkReply::sslErrors, reply, [allowInsecure, reply, tlsFailed](const QList<QSslError> &) {
        if (allowInsecure) {
            reply->ignoreSslErrors();
        } else {
            *tlsFailed = true;
        }
    });
#endif

    QPointer<AccountClient> self(this);
    connect(reply, &QNetworkReply::finished, this,
            [this, self, reply, tlsFailed, method, path, body, authenticated, retriedAfterRefresh, timeoutMs, done]() {
                reply->deleteLater();
                if (!self) return;

                const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const QByteArray rawBody = reply->readAll();
                QJsonObject obj;
                const AccountApiStatus st =
                    buildStatusFromReply(httpStatus, reply->error(), reply->errorString(), *tlsFailed, rawBody, obj);

                if (!st.ok && httpStatus == 401) {
                    if (authenticated && (st.errorCode == QLatin1String("session_revoked") ||
                                          st.errorCode == QLatin1String("device_revoked"))) {
                        clearTokens();
                        emit sessionInvalidated(st.errorCode);
                        if (done) done(st, obj);
                        return;
                    }
                    if (authenticated && !retriedAfterRefresh && !refreshToken_.isEmpty() &&
                        st.errorCode == QLatin1String("token_expired")) {
                        enqueueRefreshAndReplay(
                            [self, method, path, body, timeoutMs, done]() {
                                if (self) self->sendJsonRequest(method, path, body, true, true, timeoutMs, done);
                            },
                            done);
                        return;
                    }
                }

                if (done) done(st, obj);
            });
}

void AccountClient::enqueueRefreshAndReplay(std::function<void()> retryAction, JsonCallback failCallback) {
    refreshWaiters_.append([retry = std::move(retryAction), fail = std::move(failCallback)](
                               bool refreshed, const AccountApiStatus &refreshStatus) {
        if (refreshed) {
            if (retry) retry();
        } else if (fail) {
            fail(refreshStatus, {});
        }
    });
    if (refreshInFlight_) return;
    refreshInFlight_ = true;

    QJsonObject reqBody;
    reqBody.insert(QStringLiteral("refresh_token"), refreshToken_);
    QPointer<AccountClient> self(this);
    sendJsonRequest(QByteArrayLiteral("POST"), QStringLiteral("/api/v1/account/token/refresh"), reqBody, false, true,
                    kDefaultHttpTimeoutMs, [this, self](const AccountApiStatus &st, const QJsonObject &obj) {
                        if (!self) return;
                        refreshInFlight_ = false;
                        AccountApiStatus outcome = st;
                        bool ok = st.ok;
                        if (ok) {
                            const QString newAccess = obj.value(QStringLiteral("access_token")).toString();
                            const QString newRefresh = obj.value(QStringLiteral("refresh_token")).toString();
                            if (newAccess.isEmpty()) {
                                ok = false;
                                outcome.ok = false;
                                outcome.kind = AccountErrorKind::BadResponse;
                            } else {
                                accessToken_ = newAccess;
                                if (!newRefresh.isEmpty()) refreshToken_ = newRefresh;
                                emit tokensUpdated(accessToken_, refreshToken_);
                            }
                        } else if (st.httpStatus == 401) {
                            clearTokens();
                            emit sessionInvalidated(st.errorCode.isEmpty() ? QStringLiteral("token_expired")
                                                                           : st.errorCode);
                        }
                        const auto waiters = std::exchange(refreshWaiters_, {});
                        for (const auto &waiter : waiters) {
                            waiter(ok, outcome);
                        }
                    });
}

void AccountClient::fetchMeta(std::function<void(const AccountMetaResult &)> done) {
    sendJsonRequest(QByteArrayLiteral("GET"), QStringLiteral("/api/v1/account/meta"), {}, false, false,
                    kDefaultHttpTimeoutMs, [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        AccountMetaResult res;
                        res.status = st;
                        if (st.ok) {
                            res.service = obj.value(QStringLiteral("service")).toString();
                            res.apiVersion = obj.value(QStringLiteral("api_version")).toInt();
                            res.termsUrl = obj.value(QStringLiteral("terms_url")).toString();
                            res.privacyUrl = obj.value(QStringLiteral("privacy_url")).toString();
                        }
                        if (done) done(res);
                    });
}

void AccountClient::sendCode(const QString &email, const QString &purpose,
                             std::function<void(const AccountSendCodeResult &)> done) {
    QJsonObject body;
    body.insert(QStringLiteral("email"), email.trimmed().toLower());
    body.insert(QStringLiteral("purpose"), purpose);
    sendJsonRequest(QByteArrayLiteral("POST"), QStringLiteral("/api/v1/account/send-code"), body, false, false,
                    kDefaultHttpTimeoutMs, [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        AccountSendCodeResult res;
                        res.status = st;
                        if (st.ok) {
                            res.cooldownSec = obj.value(QStringLiteral("cooldown_sec")).toInt(60);
                            res.ttlSec = obj.value(QStringLiteral("ttl_sec")).toInt(600);
                        }
                        if (done) done(res);
                    });
}

void AccountClient::prelogin(const QString &email, std::function<void(const AccountPreloginResult &)> done) {
    QJsonObject body;
    body.insert(QStringLiteral("email"), email.trimmed().toLower());
    sendJsonRequest(
        QByteArrayLiteral("POST"), QStringLiteral("/api/v1/account/prelogin"), body, false, false,
        kDefaultHttpTimeoutMs, [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
            AccountPreloginResult res;
            res.status = st;
            if (!st.ok) {
                if (done) done(res);
                return;
            }
            const QString alg = obj.value(QStringLiteral("kdf_alg")).toString().trimmed().toLower();
            res.kdf.alg = (alg == QLatin1String("argon2id")) ? KdfAlgorithm::Argon2id : static_cast<KdfAlgorithm>(0);
            res.kdf.salt = QByteArray::fromBase64(obj.value(QStringLiteral("kdf_salt")).toString().toLatin1());
            res.kdf.memoryKib = clampUint32(obj.value(QStringLiteral("m")).toInteger());
            res.kdf.iterations = clampUint32(obj.value(QStringLiteral("t")).toInteger());
            res.kdf.parallelism = clampUint32(obj.value(QStringLiteral("p")).toInteger());
            if (!validatePreloginKdf(res.kdf)) {
                res.status.ok = false;
                res.status.kind = AccountErrorKind::BadResponse;
                res.status.errorCode = QStringLiteral("unsafe_kdf_params");
                res.status.message = QCoreApplication::translate("ashdesk", "账号服务器安全参数异常，已停止登录");
            }
            if (done) done(res);
        });
}

void AccountClient::registerAccount(const QString &email, const QString &code, const PreloginKdfParams &kdf,
                                    const QByteArray &authVerifier, const QByteArray &cfgKeyEnvelope,
                                    uint32_t cfgKeyEpoch, const AccountDevicePayload &device, bool keepSignedIn,
                                    std::function<void(const AccountAuthResult &)> done) {
    QJsonObject body;
    body.insert(QStringLiteral("email"), email.trimmed().toLower());
    body.insert(QStringLiteral("code"), code.trimmed());
    body.insert(QStringLiteral("kdf"), kdfToJson(kdf));
    body.insert(QStringLiteral("auth_verifier"), QString::fromLatin1(authVerifier.toBase64()));
    body.insert(QStringLiteral("cfg_key_envelope"), QString::fromLatin1(cfgKeyEnvelope.toBase64()));
    body.insert(QStringLiteral("cfg_key_epoch"), static_cast<qint64>(cfgKeyEpoch));
    body.insert(QStringLiteral("device"), deviceToJson(device));
    body.insert(QStringLiteral("keep_signed_in"), keepSignedIn);

    QPointer<AccountClient> self(this);
    sendJsonRequest(QByteArrayLiteral("POST"), QStringLiteral("/api/v1/account/register"), body, false, false,
                    kDefaultHttpTimeoutMs,
                    [this, self, done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        const AccountAuthResult res = parseAuthResponse(st, obj);
                        if (self && res.status.ok) {
                            setTokens(res.accessToken, res.refreshToken);
                        }
                        if (done) done(res);
                    });
}

void AccountClient::login(const QString &email, const QByteArray &authVerifier, const AccountDevicePayload &device,
                          bool keepSignedIn, std::function<void(const AccountAuthResult &)> done) {
    QJsonObject body;
    body.insert(QStringLiteral("email"), email.trimmed().toLower());
    body.insert(QStringLiteral("auth_verifier"), QString::fromLatin1(authVerifier.toBase64()));
    body.insert(QStringLiteral("device"), deviceToJson(device));
    body.insert(QStringLiteral("keep_signed_in"), keepSignedIn);

    QPointer<AccountClient> self(this);
    sendJsonRequest(QByteArrayLiteral("POST"), QStringLiteral("/api/v1/account/login"), body, false, false,
                    kDefaultHttpTimeoutMs,
                    [this, self, done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        const AccountAuthResult res = parseAuthResponse(st, obj);
                        if (self && res.status.ok) {
                            setTokens(res.accessToken, res.refreshToken);
                        }
                        if (done) done(res);
                    });
}

void AccountClient::refreshTokens(std::function<void(const AccountApiStatus &)> done) {
    if (refreshToken_.isEmpty()) {
        AccountApiStatus st;
        st.ok = false;
        st.kind = AccountErrorKind::Unauthorized;
        st.errorCode = QStringLiteral("token_expired");
        if (done) done(st);
        return;
    }
    enqueueRefreshAndReplay(
        [done]() {
            AccountApiStatus ok;
            ok.ok = true;
            if (done) done(ok);
        },
        [done](const AccountApiStatus &err, const QJsonObject &) {
            if (done) done(err);
        });
}

void AccountClient::logout(std::function<void(const AccountApiStatus &)> done) {
    QJsonObject body;
    if (!refreshToken_.isEmpty()) {
        body.insert(QStringLiteral("refresh_token"), refreshToken_);
    }
    sendJsonRequest(QByteArrayLiteral("POST"), QStringLiteral("/api/v1/account/logout"), body, !accessToken_.isEmpty(),
                    true, kLogoutHttpTimeoutMs,
                    [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &) {
                        if (done) done(st);
                    });
}

void AccountClient::verifyResetCode(const QString &email, const QString &code,
                                    std::function<void(const AccountResetVerifyResult &)> done) {
    QJsonObject body;
    body.insert(QStringLiteral("email"), email.trimmed().toLower());
    body.insert(QStringLiteral("code"), code.trimmed());
    sendJsonRequest(QByteArrayLiteral("POST"), QStringLiteral("/api/v1/account/reset-password/verify"), body, false,
                    false, kDefaultHttpTimeoutMs,
                    [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        AccountResetVerifyResult res;
                        res.status = st;
                        if (st.ok) {
                            res.resetTicket = obj.value(QStringLiteral("reset_ticket")).toString();
                            if (res.resetTicket.isEmpty()) {
                                res.status.ok = false;
                                res.status.kind = AccountErrorKind::BadResponse;
                            }
                        }
                        if (done) done(res);
                    });
}

void AccountClient::commitResetPassword(const QString &email, const QString &resetTicket, const PreloginKdfParams &kdf,
                                        const QByteArray &authVerifier, const QByteArray &cfgKeyEnvelope,
                                        const AccountDevicePayload &device, bool keepSignedIn,
                                        std::function<void(const AccountAuthResult &)> done) {
    QJsonObject body;
    body.insert(QStringLiteral("email"), email.trimmed().toLower());
    body.insert(QStringLiteral("reset_ticket"), resetTicket);
    body.insert(QStringLiteral("kdf"), kdfToJson(kdf));
    body.insert(QStringLiteral("auth_verifier"), QString::fromLatin1(authVerifier.toBase64()));
    body.insert(QStringLiteral("cfg_key_envelope"), QString::fromLatin1(cfgKeyEnvelope.toBase64()));
    body.insert(QStringLiteral("replaces_cfg_key"), true);
    body.insert(QStringLiteral("device"), deviceToJson(device));
    body.insert(QStringLiteral("keep_signed_in"), keepSignedIn);

    QPointer<AccountClient> self(this);
    sendJsonRequest(QByteArrayLiteral("POST"), QStringLiteral("/api/v1/account/reset-password/commit"), body, false,
                    false, kDefaultHttpTimeoutMs,
                    [this, self, done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        const AccountAuthResult res = parseAuthResponse(st, obj);
                        if (self && res.status.ok) {
                            setTokens(res.accessToken, res.refreshToken);
                        }
                        if (done) done(res);
                    });
}

void AccountClient::changePassword(const QByteArray &authVerifierOld, const PreloginKdfParams &kdfNew,
                                   const QByteArray &authVerifierNew, const QByteArray &cfgKeyEnvelopeNew,
                                   std::function<void(const AccountChangePasswordResult &)> done) {
    QJsonObject body;
    body.insert(QStringLiteral("auth_verifier_old"), QString::fromLatin1(authVerifierOld.toBase64()));
    body.insert(QStringLiteral("kdf_new"), kdfToJson(kdfNew));
    body.insert(QStringLiteral("auth_verifier_new"), QString::fromLatin1(authVerifierNew.toBase64()));
    body.insert(QStringLiteral("cfg_key_envelope_new"), QString::fromLatin1(cfgKeyEnvelopeNew.toBase64()));
    sendJsonRequest(QByteArrayLiteral("POST"), QStringLiteral("/api/v1/account/change-password"), body, true, false,
                    kDefaultHttpTimeoutMs, [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        AccountChangePasswordResult res;
                        res.status = st;
                        if (st.ok) {
                            res.cfgKeyEpoch = clampUint32(obj.value(QStringLiteral("cfg_key_epoch")).toInteger());
                        }
                        if (done) done(res);
                    });
}

void AccountClient::listDevices(std::function<void(const AccountDevicesResult &)> done) {
    sendJsonRequest(QByteArrayLiteral("GET"), QStringLiteral("/api/v1/account/devices"), {}, true, false,
                    kDefaultHttpTimeoutMs, [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        AccountDevicesResult res;
                        res.status = st;
                        if (st.ok) {
                            const QJsonArray arr = obj.value(QStringLiteral("devices")).toArray();
                            res.devices.reserve(arr.size());
                            for (const QJsonValue &val : arr) {
                                const QJsonObject item = val.toObject();
                                AccountDeviceInfo info;
                                info.deviceId = item.value(QStringLiteral("device_id")).toString();
                                info.deviceName = item.value(QStringLiteral("device_name")).toString();
                                info.deviceCode = item.value(QStringLiteral("device_code")).toString();
                                info.platform = item.value(QStringLiteral("platform")).toString();
                                info.lastSeenMs = item.value(QStringLiteral("last_seen_ms")).toInteger();
                                info.isCurrent = item.value(QStringLiteral("is_current")).toBool();
                                if (!info.deviceId.isEmpty()) res.devices.append(std::move(info));
                            }
                        }
                        if (done) done(res);
                    });
}

void AccountClient::removeDevice(const QString &deviceId, std::function<void(const AccountApiStatus &)> done) {
    const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(deviceId));
    sendJsonRequest(QByteArrayLiteral("DELETE"), QStringLiteral("/api/v1/account/devices/") + encoded, {}, true, false,
                    kDefaultHttpTimeoutMs,
                    [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &) {
                        if (done) done(st);
                    });
}

namespace {

uint64_t clampUint64(qint64 value) {
    return static_cast<uint64_t>(std::max<qint64>(0, value));
}

std::optional<SyncDeviceItem> parseSyncDeviceItem(const QJsonObject &obj) {
    const QString hex = obj.value(QStringLiteral("record_id")).toString().trimmed().toLower();
    const QByteArray raw = QByteArray::fromHex(hex.toLatin1());
    if (raw.size() != 16 || hex.size() != 32) return std::nullopt;
    SyncDeviceItem item;
    item.recordIdRaw = raw;
    item.recordIdHex = hex;
    item.keyEpoch = clampUint32(obj.value(QStringLiteral("key_epoch")).toInteger());
    item.version = clampUint64(obj.value(QStringLiteral("version")).toInteger());
    item.syncSeq = clampUint64(obj.value(QStringLiteral("sync_seq")).toInteger());
    item.deleted = obj.value(QStringLiteral("deleted")).toBool();
    item.updatedAtMs = obj.value(QStringLiteral("updated_at_ms")).toInteger();
    item.updatedByDevice = obj.value(QStringLiteral("updated_by_device")).toString();
    item.ciphertext = QByteArray::fromBase64(obj.value(QStringLiteral("ciphertext_b64")).toString().toLatin1());
    return item;
}

std::optional<SyncSecretItem> parseSyncSecretItem(const QJsonObject &obj) {
    const QString hex = obj.value(QStringLiteral("secret_id")).toString().trimmed().toLower();
    const QByteArray raw = QByteArray::fromHex(hex.toLatin1());
    if (raw.size() != 16 || hex.size() != 32) return std::nullopt;
    SyncSecretItem item;
    item.secretIdRaw = raw;
    item.secretIdHex = hex;
    item.keyEpoch = clampUint32(obj.value(QStringLiteral("key_epoch")).toInteger());
    item.version = clampUint64(obj.value(QStringLiteral("version")).toInteger());
    item.syncSeq = clampUint64(obj.value(QStringLiteral("sync_seq")).toInteger());
    item.deleted = obj.value(QStringLiteral("deleted")).toBool();
    item.updatedAtMs = obj.value(QStringLiteral("updated_at_ms")).toInteger();
    item.updatedByDevice = obj.value(QStringLiteral("updated_by_device")).toString();
    item.ciphertext = QByteArray::fromBase64(obj.value(QStringLiteral("ciphertext_b64")).toString().toLatin1());
    return item;
}

PreloginKdfParams parseSecretsKdfObject(const QJsonObject &kdfObj) {
    PreloginKdfParams kdf;
    const QString alg = kdfObj.value(QStringLiteral("alg")).toString().trimmed().toLower();
    kdf.alg = (alg == QLatin1String("argon2id")) ? KdfAlgorithm::Argon2id : static_cast<KdfAlgorithm>(0);
    kdf.salt = QByteArray::fromBase64(kdfObj.value(QStringLiteral("salt")).toString().toLatin1());
    const qint64 memVal = kdfObj.contains(QStringLiteral("m_kib")) ? kdfObj.value(QStringLiteral("m_kib")).toInteger()
                                                                   : kdfObj.value(QStringLiteral("m")).toInteger();
    kdf.memoryKib = clampUint32(memVal);
    kdf.iterations = clampUint32(kdfObj.value(QStringLiteral("t")).toInteger());
    kdf.parallelism = clampUint32(kdfObj.value(QStringLiteral("p")).toInteger());
    return kdf;
}

} // namespace

void AccountClient::pullSyncDevices(uint64_t sinceSeq, int limit,
                                    std::function<void(const SyncDevicesPullResult &)> done) {
    const int safeLimit = std::clamp(limit, 1, 256);
    const QString path = QStringLiteral("/api/v1/sync/devices?since_seq=%1&limit=%2")
                             .arg(static_cast<qulonglong>(sinceSeq))
                             .arg(safeLimit);
    sendJsonRequest(QByteArrayLiteral("GET"), path, {}, true, false, kDefaultHttpTimeoutMs,
                    [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        SyncDevicesPullResult res;
                        res.status = st;
                        res.minRetainedSeq = clampUint64(obj.value(QStringLiteral("min_retained_seq")).toInteger());
                        res.cfgKeyEpoch = clampUint32(obj.value(QStringLiteral("cfg_key_epoch")).toInteger());
                        res.currentCfgKeyEnvelope =
                            QByteArray::fromBase64(obj.value(QStringLiteral("cfg_key_envelope")).toString().toLatin1());
                        res.serverSeq = clampUint64(obj.value(QStringLiteral("server_seq")).toInteger());
                        res.hasMore = obj.value(QStringLiteral("has_more")).toBool();
                        if (st.ok) {
                            const QJsonArray arr = obj.value(QStringLiteral("items")).toArray();
                            res.items.reserve(arr.size());
                            for (const QJsonValue &val : arr) {
                                if (auto parsed = parseSyncDeviceItem(val.toObject())) {
                                    res.items.append(std::move(*parsed));
                                }
                            }
                        }
                        if (done) done(res);
                    });
}

void AccountClient::putSyncDevice(const SyncDevicePutRequest &req,
                                  std::function<void(const SyncDevicePutResult &)> done) {
    QJsonObject body;
    body.insert(QStringLiteral("base_version"), static_cast<qint64>(req.baseVersion));
    body.insert(QStringLiteral("client_mutation_id"), req.clientMutationId);
    body.insert(QStringLiteral("key_epoch"), static_cast<qint64>(req.keyEpoch));
    body.insert(QStringLiteral("deleted"), req.deleted);
    body.insert(QStringLiteral("ciphertext_b64"), QString::fromLatin1(req.ciphertext.toBase64()));

    const QString encodedHex = QString::fromLatin1(QUrl::toPercentEncoding(req.recordIdHex));
    sendJsonRequest(QByteArrayLiteral("PUT"), QStringLiteral("/api/v1/sync/devices/") + encodedHex, body, true, false,
                    kDefaultHttpTimeoutMs,
                    [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        SyncDevicePutResult res;
                        res.status = st;
                        res.version = clampUint64(obj.value(QStringLiteral("version")).toInteger());
                        res.syncSeq = clampUint64(obj.value(QStringLiteral("sync_seq")).toInteger());
                        res.currentCfgEpoch = clampUint32(obj.value(QStringLiteral("current_cfg_epoch")).toInteger());
                        res.currentCfgKeyEnvelope =
                            QByteArray::fromBase64(obj.value(QStringLiteral("cfg_key_envelope")).toString().toLatin1());
                        if (obj.contains(QStringLiteral("server_record")) &&
                            obj.value(QStringLiteral("server_record")).isObject()) {
                            res.serverRecord =
                                parseSyncDeviceItem(obj.value(QStringLiteral("server_record")).toObject());
                        }
                        if (done) done(res);
                    });
}

void AccountClient::getSecretsEnvelope(std::function<void(const SecretsEnvelopeResponse &)> done) {
    sendJsonRequest(QByteArrayLiteral("GET"), QStringLiteral("/api/v1/sync/secrets/envelope"), {}, true, false,
                    kDefaultHttpTimeoutMs,
                    [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        SecretsEnvelopeResponse res;
                        res.status = st;
                        if (st.httpStatus == 404) {
                            res.status.ok = true;
                            res.status.kind = AccountErrorKind::None;
                            res.configured = false;
                            res.secKeyEpoch = clampUint32(obj.value(QStringLiteral("current_sec_key_epoch")).toInteger());
                            if (done) done(res);
                            return;
                        }
                        if (!st.ok) {
                            if (done) done(res);
                            return;
                        }
                        const QByteArray passEnv = QByteArray::fromBase64(
                            obj.value(QStringLiteral("passphrase_envelope")).toString().toLatin1());
                        const QByteArray recEnv = QByteArray::fromBase64(
                            obj.value(QStringLiteral("recovery_envelope")).toString().toLatin1());
                        const uint32_t epoch = clampUint32(obj.value(QStringLiteral("sec_key_epoch")).toInteger());
                        const bool hasConfiguredFlag = obj.contains(QStringLiteral("configured"));
                        const bool configuredFlag =
                            hasConfiguredFlag ? obj.value(QStringLiteral("configured")).toBool() : (epoch > 0 && !passEnv.isEmpty());
                        if (!configuredFlag || epoch == 0 || passEnv.isEmpty()) {
                            res.configured = false;
                            if (done) done(res);
                            return;
                        }
                        res.configured = true;
                        res.secKeyEpoch = epoch;
                        res.passphraseEnvelope = passEnv;
                        res.recoveryEnvelope = recEnv;
                        res.kdf = parseSecretsKdfObject(obj.value(QStringLiteral("kdf")).toObject());
                        if (!validatePreloginKdf(res.kdf)) {
                            res.configured = false;
                            res.status.ok = false;
                            res.status.kind = AccountErrorKind::BadResponse;
                            res.status.errorCode = QStringLiteral("unsafe_kdf_params");
                            res.status.message = QCoreApplication::translate("ashdesk", "账号服务器安全参数异常，已停止同步");
                        }
                        if (done) done(res);
                    });
}

void AccountClient::putSecretsEnvelope(const SecretsEnvelopePutRequest &req,
                                       std::function<void(const SecretsEnvelopePutResult &)> done) {
    QJsonObject kdfObj = kdfToJson(req.kdf);
    kdfObj.insert(QStringLiteral("m_kib"), static_cast<qint64>(req.kdf.memoryKib));
    kdfObj.insert(QStringLiteral("ver"), 1);

    QJsonObject body;
    body.insert(QStringLiteral("sec_key_epoch"), static_cast<qint64>(req.secKeyEpoch));
    body.insert(QStringLiteral("kdf"), kdfObj);
    body.insert(QStringLiteral("passphrase_envelope"), QString::fromLatin1(req.passphraseEnvelope.toBase64()));
    body.insert(QStringLiteral("recovery_envelope"), QString::fromLatin1(req.recoveryEnvelope.toBase64()));
    body.insert(QStringLiteral("new_sec_proof_verifier"), QString::fromLatin1(req.newSecProofVerifier.toBase64()));
    if (req.expectedOldEpoch > 0) {
        body.insert(QStringLiteral("expected_epoch"), static_cast<qint64>(req.expectedOldEpoch));
    }
    if (!req.oldSecProofKey.isEmpty() && !req.secProofHmac.isEmpty()) {
        body.insert(QStringLiteral("old_sec_proof_key"), QString::fromLatin1(req.oldSecProofKey.toBase64()));
        body.insert(QStringLiteral("sec_proof_hmac"), QString::fromLatin1(req.secProofHmac.toBase64()));
        QJsonArray itemsArr;
        for (const SyncSecretItem &item : req.rotatedItems) {
            QJsonObject it;
            it.insert(QStringLiteral("secret_id"), item.secretIdHex);
            it.insert(QStringLiteral("key_epoch"), static_cast<qint64>(item.keyEpoch));
            it.insert(QStringLiteral("base_version"), static_cast<qint64>(item.version));
            it.insert(QStringLiteral("deleted"), item.deleted);
            it.insert(QStringLiteral("ciphertext_b64"), QString::fromLatin1(item.ciphertext.toBase64()));
            itemsArr.append(it);
        }
        body.insert(QStringLiteral("items"), itemsArr);
    }

    sendJsonRequest(QByteArrayLiteral("PUT"), QStringLiteral("/api/v1/sync/secrets/envelope"), body, true, false,
                    kDefaultHttpTimeoutMs,
                    [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        SecretsEnvelopePutResult res;
                        res.status = st;
                        res.secKeyEpoch = clampUint32(obj.value(QStringLiteral("sec_key_epoch")).toInteger());
                        res.currentSecKeyEpoch =
                            clampUint32(obj.value(QStringLiteral("current_sec_key_epoch")).toInteger());
                        res.epochMismatch = (st.httpStatus == 409 || st.errorCode == QLatin1String("epoch_mismatch"));
                        if (done) done(res);
                    });
}

void AccountClient::pullSyncSecrets(uint64_t sinceSeq, int limit,
                                    std::function<void(const SecretsPullResult &)> done) {
    const int safeLimit = std::clamp(limit, 1, 256);
    const QString path = QStringLiteral("/api/v1/sync/secrets?since_seq=%1&limit=%2")
                             .arg(static_cast<qulonglong>(sinceSeq))
                             .arg(safeLimit);
    sendJsonRequest(QByteArrayLiteral("GET"), path, {}, true, false, kDefaultHttpTimeoutMs,
                    [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        SecretsPullResult res;
                        res.status = st;
                        res.secKeyEpoch = clampUint32(obj.value(QStringLiteral("sec_key_epoch")).toInteger());
                        res.serverSeq = clampUint64(obj.value(QStringLiteral("server_seq")).toInteger());
                        res.minRetainedSeq = clampUint64(obj.value(QStringLiteral("min_retained_seq")).toInteger());
                        res.hasMore = obj.value(QStringLiteral("has_more")).toBool();
                        if (st.ok) {
                            const QJsonArray arr = obj.value(QStringLiteral("items")).toArray();
                            res.items.reserve(arr.size());
                            for (const QJsonValue &val : arr) {
                                if (auto parsed = parseSyncSecretItem(val.toObject())) {
                                    res.items.append(std::move(*parsed));
                                }
                            }
                        }
                        if (done) done(res);
                    });
}

void AccountClient::putSyncSecret(const SyncSecretPutRequest &req,
                                  std::function<void(const SyncSecretPutResult &)> done) {
    QJsonObject body;
    body.insert(QStringLiteral("base_version"), static_cast<qint64>(req.baseVersion));
    body.insert(QStringLiteral("client_mutation_id"), req.clientMutationId);
    body.insert(QStringLiteral("key_epoch"), static_cast<qint64>(req.keyEpoch));
    body.insert(QStringLiteral("deleted"), req.deleted);
    body.insert(QStringLiteral("ciphertext_b64"), QString::fromLatin1(req.ciphertext.toBase64()));

    const QString encodedHex = QString::fromLatin1(QUrl::toPercentEncoding(req.secretIdHex));
    sendJsonRequest(QByteArrayLiteral("PUT"), QStringLiteral("/api/v1/sync/secrets/") + encodedHex, body, true, false,
                    kDefaultHttpTimeoutMs,
                    [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        SyncSecretPutResult res;
                        res.status = st;
                        res.version = clampUint64(obj.value(QStringLiteral("version")).toInteger());
                        res.syncSeq = clampUint64(obj.value(QStringLiteral("sync_seq")).toInteger());
                        res.currentSecEpoch = clampUint32(obj.value(QStringLiteral("current_sec_epoch")).toInteger());
                        if (obj.contains(QStringLiteral("server_record")) &&
                            obj.value(QStringLiteral("server_record")).isObject()) {
                            res.serverRecord =
                                parseSyncSecretItem(obj.value(QStringLiteral("server_record")).toObject());
                        }
                        if (done) done(res);
                    });
}

void AccountClient::clearCloudSecrets(const QByteArray &authVerifier, std::function<void(const AccountApiStatus &)> done) {
    QJsonObject body;
    body.insert(QStringLiteral("auth_verifier"), QString::fromLatin1(authVerifier.toBase64()));
    sendJsonRequest(QByteArrayLiteral("DELETE"), QStringLiteral("/api/v1/sync/secrets"), body, true, false,
                    kDefaultHttpTimeoutMs,
                    [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &) {
                        if (done) done(st);
                    });
}

namespace {

QString settingsCategorySlug(SettingsCategory cat) {
    return cat == SettingsCategory::Advanced ? QStringLiteral("advanced") : QStringLiteral("basic");
}

SyncSettingResult parseSyncSettingRecord(const AccountApiStatus &st, const QJsonObject &obj) {
    SyncSettingResult res;
    res.status = st;
    res.cfgKeyEpoch = clampUint32(obj.value(QStringLiteral("cfg_key_epoch")).toInteger());
    res.version = clampUint64(obj.value(QStringLiteral("version")).toInteger());
    const qint64 sv = obj.value(QStringLiteral("schema_version")).toInteger(1);
    res.schemaVersion = static_cast<uint16_t>(std::clamp<qint64>(sv, 1, 65535));
    res.updatedAtMs = obj.value(QStringLiteral("updated_at_ms")).toInteger();
    res.updatedByDevice = obj.value(QStringLiteral("updated_by_device")).toString();
    res.updatedByDeviceName = obj.value(QStringLiteral("updated_by_device_name")).toString();
    res.currentCfgKeyEnvelope =
        QByteArray::fromBase64(obj.value(QStringLiteral("cfg_key_envelope")).toString().toLatin1());
    res.ciphertext = QByteArray::fromBase64(obj.value(QStringLiteral("ciphertext_b64")).toString().toLatin1());
    return res;
}

} // namespace

void AccountClient::getSyncSettings(SettingsCategory category, std::function<void(const SyncSettingResult &)> done) {
    const QString path = QStringLiteral("/api/v1/sync/settings/") + settingsCategorySlug(category);
    sendJsonRequest(QByteArrayLiteral("GET"), path, {}, true, false, kDefaultHttpTimeoutMs,
                    [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        if (st.httpStatus == 404) {
                            SyncSettingResult res = parseSyncSettingRecord(st, obj);
                            res.status.ok = true;
                            res.status.kind = AccountErrorKind::None;
                            res.notFound = true;
                            if (done) done(res);
                            return;
                        }
                        SyncSettingResult res = parseSyncSettingRecord(st, obj);
                        if (done) done(res);
                    });
}

void AccountClient::putSyncSettings(SettingsCategory category, const SyncSettingPutRequest &req,
                                    std::function<void(const SyncSettingPutResult &)> done) {
    QJsonObject body;
    body.insert(QStringLiteral("base_version"), static_cast<qint64>(req.baseVersion));
    body.insert(QStringLiteral("client_mutation_id"), req.clientMutationId);
    body.insert(QStringLiteral("cfg_key_epoch"), static_cast<qint64>(req.cfgKeyEpoch));
    body.insert(QStringLiteral("schema_version"), static_cast<int>(req.schemaVersion));
    body.insert(QStringLiteral("ciphertext_b64"), QString::fromLatin1(req.ciphertext.toBase64()));

    const QString path = QStringLiteral("/api/v1/sync/settings/") + settingsCategorySlug(category);
    sendJsonRequest(
        QByteArrayLiteral("PUT"), path, body, true, false, kDefaultHttpTimeoutMs,
        [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
            SyncSettingPutResult res;
            res.status = st;
            res.version = clampUint64(obj.value(QStringLiteral("version")).toInteger());
            res.cfgKeyEpoch = clampUint32(obj.value(QStringLiteral("cfg_key_epoch")).toInteger());
            res.currentCfgKeyEnvelope =
                QByteArray::fromBase64(obj.value(QStringLiteral("cfg_key_envelope")).toString().toLatin1());
            res.epochMismatch = (st.httpStatus == 409 && st.errorCode == QLatin1String("epoch_mismatch"));
            if (obj.contains(QStringLiteral("server_record")) && obj.value(QStringLiteral("server_record")).isObject()) {
                res.serverRecord = parseSyncSettingRecord(st, obj.value(QStringLiteral("server_record")).toObject());
            } else if (st.httpStatus == 409 && obj.contains(QStringLiteral("ciphertext_b64"))) {
                res.serverRecord = parseSyncSettingRecord(st, obj);
            }
            if (done) done(res);
        });
}

void AccountClient::rotateCfgKey(const RotateCfgKeyRequest &req, std::function<void(const RotateCfgKeyResult &)> done) {
    QJsonObject body;
    body.insert(QStringLiteral("base_cfg_epoch"), static_cast<qint64>(req.baseCfgEpoch));
    body.insert(QStringLiteral("base_dev_sync_seq"), static_cast<qint64>(req.baseDevSyncSeq));
    body.insert(QStringLiteral("base_basic_version"), static_cast<qint64>(req.baseBasicVersion));
    body.insert(QStringLiteral("base_advanced_version"), static_cast<qint64>(req.baseAdvancedVersion));
    body.insert(QStringLiteral("cfg_key_envelope"), QString::fromLatin1(req.newCfgKeyEnvelope.toBase64()));
    body.insert(QStringLiteral("basic_ciphertext_b64"), QString::fromLatin1(req.basicCiphertext.toBase64()));
    body.insert(QStringLiteral("advanced_ciphertext_b64"), QString::fromLatin1(req.advancedCiphertext.toBase64()));
    QJsonArray devArr;
    for (const RotateCfgKeySlotItem &slot : req.devices) {
        QJsonObject o;
        o.insert(QStringLiteral("record_id"), slot.recordIdHex);
        o.insert(QStringLiteral("deleted"), slot.deleted);
        o.insert(QStringLiteral("ciphertext_b64"), QString::fromLatin1(slot.ciphertext.toBase64()));
        devArr.append(o);
    }
    body.insert(QStringLiteral("devices"), devArr);

    sendJsonRequest(QByteArrayLiteral("POST"), QStringLiteral("/api/v1/sync/rotate-cfg-key"), body, true, false,
                    kDefaultHttpTimeoutMs,
                    [done = std::move(done)](const AccountApiStatus &st, const QJsonObject &obj) {
                        RotateCfgKeyResult res;
                        res.status = st;
                        res.cfgKeyEpoch = clampUint32(obj.value(QStringLiteral("cfg_key_epoch")).toInteger());
                        res.staleCursor = (st.httpStatus == 409 || st.errorCode == QLatin1String("stale_cursor"));
                        if (done) done(res);
                    });
}

void AccountClient::probeAccountMetaWithProxy(const DesktopOptions &candidateOptions, int timeoutMs,
                                              std::function<void(bool reachable)> done) {
    if (baseUrl_.isEmpty()) {
        if (done) done(false);
        return;
    }
    QString probeProxyError;
    const QNetworkProxy probeProxy = buildOutboundProxy(candidateOptions, &probeProxyError);
    if (!probeProxyError.isEmpty()) {
        if (done) done(false);
        return;
    }
    auto *probeNam = new QNetworkAccessManager(this);
    probeNam->setProxy(probeProxy);
    connectProxyAuthentication(probeNam);
    QNetworkRequest req(QUrl(baseUrl_ + QStringLiteral("/api/v1/account/meta")));
    req.setTransferTimeout(std::max(100, timeoutMs));
    QNetworkReply *reply = probeNam->get(req);
    QPointer<AccountClient> self(this);
    QObject::connect(reply, &QNetworkReply::finished, this,
                     [self, probeNam, reply, done = std::move(done)]() {
                         const int httpCode =
                             reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                         const bool ok = (reply->error() == QNetworkReply::NoError && httpCode >= 200 && httpCode < 300);
                         reply->deleteLater();
                         probeNam->deleteLater();
                         if (self && done) done(ok);
                     });
}

void AccountClient::authedGetJson(const QString &path, JsonCallback done) {
    sendJsonRequest(QByteArrayLiteral("GET"), path, {}, true, false, kDefaultHttpTimeoutMs, std::move(done));
}

void AccountClient::authedPostJson(const QString &path, const QJsonObject &body, JsonCallback done, int timeoutMs) {
    sendJsonRequest(QByteArrayLiteral("POST"), path, body, true, false, timeoutMs, std::move(done));
}

void AccountClient::authedPutJson(const QString &path, const QJsonObject &body, JsonCallback done) {
    sendJsonRequest(QByteArrayLiteral("PUT"), path, body, true, false, kDefaultHttpTimeoutMs, std::move(done));
}

void AccountClient::authedDeleteJson(const QString &path, const QJsonObject &body, JsonCallback done) {
    sendJsonRequest(QByteArrayLiteral("DELETE"), path, body, true, false, kDefaultHttpTimeoutMs, std::move(done));
}

} // namespace ashdesk
