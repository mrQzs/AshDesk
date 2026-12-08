#pragma once

#include "desktop_options.h"

#include <QHostAddress>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <optional>

namespace ashdesk {

class CoreProcess;
struct CoreMessage;

struct LanDevice {
    QString ip;
    int port = 44100;
    QString code;        // Canonical 9-digit device code when advertised, else empty
    QString name;        // Peer machine name (fallback display when empty)
    bool busy = false;   // Peer host is currently serving a remote session
    bool closed = false; // Peer host has disabled incoming control
    int missedRounds = 0;

    QString endpointAddress() const;
    QString endpointKey() const;
    QString preferredBookKey() const;
    QString displaySubtitle(int defaultPort = 44100) const;
    QString displayName() const;

    bool operator==(const LanDevice &other) const {
        return ip == other.ip && port == other.port && code == other.code && name == other.name &&
               busy == other.busy && closed == other.closed;
    }
    bool operator!=(const LanDevice &other) const { return !(*this == other); }
};

// Active foreground-only LAN discovery controller implementing D-4 and DS-25:
// - Spawns `adrd_client --lan-list --port <port> --ui-control` only when active (Devices -> LAN foreground).
// - Stops timer and aborts in-flight scans immediately upon deactivation (switching tabs/pages, minimize, connect).
// - Filters self host (by 9-digit device code or local interface IP + host port) and smooths single-packet drops
//   with a 2-missed-round eviction threshold. Keeps results in memory only (never saved to QSettings).
class LanDiscoveryController final : public QObject {
    Q_OBJECT
public:
    static constexpr int kRefreshIntervalMs = 5000;
    static constexpr int kScanTimeoutMs = 4000;
    static constexpr int kMissedRoundLimit = 2;

    explicit LanDiscoveryController(QObject *parent = nullptr);
    ~LanDiscoveryController() override;

    void configure(const QString &clientProgram, int scanPort);
    void setLocalIdentity(const QString &hostNumber, int hostPort, const QList<QHostAddress> &localAddressesOverride = {});

    void setActive(bool active);
    void stopImmediately();

    bool isActive() const { return active_; }
    bool isScanning() const { return scanning_; }
    bool hasCompletedScan() const { return completedScan_; }
    const QList<LanDevice> &devices() const { return devices_; }

    static std::optional<LanDevice> parseMessage(const CoreMessage &msg, int fallbackPort = 44100);

signals:
    void devicesChanged();
    void scanningChanged();

private:
    void startScan();
    void abortActiveScan();
    void finishScan(const QList<LanDevice> &roundDevices);
    bool isSelfDevice(const LanDevice &dev) const;
    bool isLocalAddress(const QString &ip) const;

    QString clientProgram_;
    int scanPort_ = 44100;
    QString localHostNumber_;
    int localHostPort_ = 44100;
    QList<QHostAddress> localAddressesOverride_;
    bool active_ = false;
    bool scanning_ = false;
    bool completedScan_ = false;
    QTimer refreshTimer_;
    QPointer<CoreProcess> activeTool_;
    QList<LanDevice> devices_;
};

} // namespace ashdesk
