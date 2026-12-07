#pragma once

#include <QString>

namespace ashdesk {

class ISyncCoordinator {
public:
    virtual ~ISyncCoordinator() = default;
    virtual void onSyncNowRequested() = 0;
    virtual void onSyncToggleChanged(const QString &category, bool enabled) = 0;
    virtual void onRemoteDeviceRemoved(const QString &deviceId) = 0;
    virtual void onLogoutCleanup(bool clearSyncedSecrets) = 0;
};

} // namespace ashdesk
