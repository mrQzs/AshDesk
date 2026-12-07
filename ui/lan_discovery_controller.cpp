#include "lan_discovery_controller.h"

#include "core_process.h"
#include "device_book.h"

#include <QNetworkInterface>
#include <QPair>
#include <QSet>
#include <chrono>
#include <memory>

namespace ashdesk {
namespace {

bool parseBoolFlag(const QString &raw) {
    return raw == QLatin1String("1") || raw.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
}

QString endpointPairId(const QString &ip, int port) {
    return Endpoint{ip, port}.address().toLower();
}

} // namespace

QString LanDevice::endpointAddress() const {
    if (ip.trimmed().isEmpty()) return {};
    return Endpoint{ip.trimmed(), port > 0 && port <= 65535 ? port : 44100}.address();
}

QString LanDevice::endpointKey() const {
    const QString addr = endpointAddress();
    if (addr.isEmpty()) return {};
    const NormalizedDeviceKey norm = normalizeDeviceKey(addr, port > 0 && port <= 65535 ? port : 44100);
    return norm.valid ? norm.key : addr.toLower();
}

QString LanDevice::preferredBookKey() const {
    return !code.isEmpty() ? code : endpointKey();
}

QString LanDevice::displaySubtitle(int defaultPort) const {
    const QString host = ip.trimmed();
    if (host.isEmpty()) return {};
    const int normalizedPort = port > 0 && port <= 65535 ? port : 44100;
    const int defPort = defaultPort > 0 && defaultPort <= 65535 ? defaultPort : 44100;
    if (normalizedPort == defPort && !host.contains(u':')) {
        return host;
    }
    if (normalizedPort == defPort && host.contains(u':')) {
        return host;
    }
    return endpointAddress();
}

QString LanDevice::displayName() const {
    const QString trimmed = name.trimmed();
    if (!trimmed.isEmpty()) return trimmed;
    if (!code.isEmpty()) return groupDigits(code);
    return ip.trimmed();
}

LanDiscoveryController::LanDiscoveryController(QObject *parent) : QObject(parent) {
    refreshTimer_.setInterval(kRefreshIntervalMs);
    connect(&refreshTimer_, &QTimer::timeout, this, [this] {
        if (active_ && !scanning_) {
            startScan();
        }
    });
}

LanDiscoveryController::~LanDiscoveryController() {
    stopImmediately();
}

void LanDiscoveryController::configure(const QString &clientProgram, int scanPort) {
    clientProgram_ = clientProgram;
    scanPort_ = scanPort > 0 && scanPort <= 65535 ? scanPort : 44100;
}

void LanDiscoveryController::setLocalIdentity(const QString &hostNumber, int hostPort,
                                              const QList<QHostAddress> &localAddressesOverride) {
    QString cleanNum;
    if (parseNumber(hostNumber, cleanNum) > 0) {
        localHostNumber_ = cleanNum;
    } else {
        localHostNumber_.clear();
    }
    localHostPort_ = hostPort > 0 && hostPort <= 65535 ? hostPort : 44100;
    localAddressesOverride_ = localAddressesOverride;

    // Re-filter existing memory entries immediately in case host number arrived asynchronously.
    bool removed = false;
    for (qsizetype i = devices_.size() - 1; i >= 0; --i) {
        if (isSelfDevice(devices_[i])) {
            devices_.removeAt(i);
            removed = true;
        }
    }
    if (removed) {
        emit devicesChanged();
    }
}

void LanDiscoveryController::setActive(bool active) {
    if (active_ == active) return;
    active_ = active;
    if (active_) {
        refreshTimer_.start();
        if (!scanning_) {
            startScan();
        }
    } else {
        stopImmediately();
    }
}

void LanDiscoveryController::stopImmediately() {
    refreshTimer_.stop();
    abortActiveScan();
}

std::optional<LanDevice> LanDiscoveryController::parseMessage(const CoreMessage &msg, int fallbackPort) {
    if (msg.topic != QLatin1String("lan")) return std::nullopt;
    const QString ip = msg.value(QStringLiteral("ip")).trimmed();
    if (ip.isEmpty()) return std::nullopt;

    const QHostAddress parsedIp(ip);
    const QString canonicalIp = !parsedIp.isNull() ? parsedIp.toString() : ip;

    bool portOk = false;
    const int rawPort = msg.value(QStringLiteral("port")).toInt(&portOk);
    const int defPort = fallbackPort > 0 && fallbackPort <= 65535 ? fallbackPort : 44100;
    const int port = (portOk && rawPort > 0 && rawPort <= 65535) ? rawPort : defPort;

    QString cleanCode;
    if (parseNumber(msg.value(QStringLiteral("code")), cleanCode) <= 0) {
        cleanCode.clear();
    }

    LanDevice dev;
    dev.ip = canonicalIp;
    dev.port = port;
    dev.code = cleanCode;
    dev.name = msg.value(QStringLiteral("name")).trimmed();
    dev.busy = parseBoolFlag(msg.value(QStringLiteral("busy")));
    dev.closed = parseBoolFlag(msg.value(QStringLiteral("closed")));
    return dev;
}

void LanDiscoveryController::startScan() {
    if (!active_ || scanning_ || clientProgram_.isEmpty()) return;

    auto *tool = new CoreProcess(this);
    activeTool_ = tool;
    scanning_ = true;
    emit scanningChanged();

    const auto roundDevices = std::make_shared<QList<LanDevice>>();
    const auto seenEndpoints = std::make_shared<QSet<QString>>();

    auto *timeout = new QTimer(tool);
    timeout->setSingleShot(true);
    timeout->setInterval(kScanTimeoutMs);
    connect(timeout, &QTimer::timeout, tool, [tool] {
        tool->stopWithin(std::chrono::milliseconds(100));
    });

    connect(tool, &CoreProcess::message, this, [this, roundDevices, seenEndpoints](const CoreMessage &msg) {
        const std::optional<LanDevice> parsed = parseMessage(msg, scanPort_);
        if (!parsed || isSelfDevice(*parsed)) return;
        const QString id = endpointPairId(parsed->ip, parsed->port);
        if (seenEndpoints->contains(id)) return;
        seenEndpoints->insert(id);
        roundDevices->append(*parsed);
    });

    connect(tool, &CoreProcess::finished, this, [this, tool, timeout, roundDevices](int) {
        timeout->stop();
        const bool wasCurrent = (activeTool_ == tool);
        if (wasCurrent) {
            activeTool_.clear();
        }
        tool->deleteLater();
        if (!wasCurrent || !active_) {
            if (scanning_) {
                scanning_ = false;
                emit scanningChanged();
            }
            return;
        }
        finishScan(*roundDevices);
    });

    const QStringList args{
        QStringLiteral("--lan-list"),
        QStringLiteral("--port"),
        QString::number(scanPort_),
        QStringLiteral("--ui-control"),
    };
    if (!tool->start(clientProgram_, args)) {
        timeout->stop();
        activeTool_.clear();
        tool->deleteLater();
        finishScan({});
        return;
    }
    timeout->start();
}

void LanDiscoveryController::abortActiveScan() {
    const bool wasScanning = scanning_;
    if (activeTool_) {
        CoreProcess *tool = activeTool_;
        activeTool_.clear();
        tool->disconnect(this);
        tool->stopWithin(std::chrono::milliseconds(100));
        tool->deleteLater();
    }
    scanning_ = false;
    if (wasScanning) {
        emit scanningChanged();
    }
}

void LanDiscoveryController::finishScan(const QList<LanDevice> &roundDevices) {
    scanning_ = false;
    completedScan_ = true;

    QSet<QString> roundIds;
    roundIds.reserve(roundDevices.size());
    for (const LanDevice &incoming : roundDevices) {
        if (isSelfDevice(incoming)) continue;
        const QString id = endpointPairId(incoming.ip, incoming.port);
        roundIds.insert(id);

        bool matched = false;
        for (LanDevice &existing : devices_) {
            if (endpointPairId(existing.ip, existing.port) == id) {
                existing.ip = incoming.ip;
                existing.port = incoming.port;
                existing.code = incoming.code;
                existing.name = incoming.name;
                existing.busy = incoming.busy;
                existing.closed = incoming.closed;
                existing.missedRounds = 0;
                matched = true;
                break;
            }
        }
        if (!matched) {
            LanDevice added = incoming;
            added.missedRounds = 0;
            devices_.append(added);
        }
    }

    for (qsizetype i = devices_.size() - 1; i >= 0; --i) {
        const QString id = endpointPairId(devices_[i].ip, devices_[i].port);
        if (!roundIds.contains(id)) {
            ++devices_[i].missedRounds;
            if (devices_[i].missedRounds >= kMissedRoundLimit) {
                devices_.removeAt(i);
            }
        }
    }

    emit scanningChanged();
    emit devicesChanged();
}

bool LanDiscoveryController::isSelfDevice(const LanDevice &dev) const {
    if (!localHostNumber_.isEmpty() && !dev.code.isEmpty() && dev.code == localHostNumber_) {
        return true;
    }
    return dev.port == localHostPort_ && isLocalAddress(dev.ip);
}

bool LanDiscoveryController::isLocalAddress(const QString &ip) const {
    const QHostAddress target(ip.trimmed());
    if (target.isNull()) return false;
    const QList<QHostAddress> &candidates =
        !localAddressesOverride_.isEmpty() ? localAddressesOverride_ : QNetworkInterface::allAddresses();
    for (const QHostAddress &addr : candidates) {
        if (target.isEqual(addr, QHostAddress::ConvertV4MappedToIPv4)) {
            return true;
        }
    }
    return false;
}

} // namespace ashdesk
