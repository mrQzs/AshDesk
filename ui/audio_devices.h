#pragma once

#include <QList>
#include <QString>
#include <optional>

namespace ashdesk {

struct AudioOutputDevice {
    QString id;
    QString name;
    bool isDefault = false;

    bool operator==(const AudioOutputDevice &other) const {
        return id == other.id && name == other.name && isDefault == other.isDefault;
    }
    bool operator!=(const AudioOutputDevice &other) const { return !(*this == other); }
};

QList<AudioOutputDevice> enumerateAudioOutputs();
void setAudioOutputsForTesting(std::optional<QList<AudioOutputDevice>> devices);

} // namespace ashdesk
