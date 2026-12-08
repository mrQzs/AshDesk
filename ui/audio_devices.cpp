#include "audio_devices.h"

#include <QMutex>
#include <QMutexLocker>

#ifdef Q_OS_WIN
#include <windows.h>

#include <mmdeviceapi.h>
#include <objbase.h>
#include <propsys.h>
#elif defined(Q_OS_MACOS)
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>
#include <vector>
#endif

namespace ashdesk {
namespace {

QMutex gTestOutputsMutex;
std::optional<QList<AudioOutputDevice>> gTestOutputs;

#ifdef Q_OS_WIN
// PKEY_Device_FriendlyName（{a45c254e-df1c-4efd-8020-67d146a850e0}, pid 14），避免在单编译单元引入 initguid.h 产生冗余 GUID 常量
constexpr PROPERTYKEY kDeviceFriendlyNameKey{
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}},
    14};

QString deviceEndpointId(IMMDevice *device) {
    if (!device) return {};
    LPWSTR rawId = nullptr;
    if (FAILED(device->GetId(&rawId)) || !rawId) return {};
    const QString id = QString::fromWCharArray(rawId).trimmed();
    CoTaskMemFree(rawId);
    return id;
}

QString deviceFriendlyName(IMMDevice *device) {
    if (!device) return {};
    IPropertyStore *store = nullptr;
    if (FAILED(device->OpenPropertyStore(STGM_READ, &store)) || !store) return {};
    PROPVARIANT value;
    PropVariantInit(&value);
    QString name;
    if (SUCCEEDED(store->GetValue(kDeviceFriendlyNameKey, &value)) && value.vt == VT_LPWSTR && value.pwszVal) {
        name = QString::fromWCharArray(value.pwszVal).trimmed();
    }
    PropVariantClear(&value);
    store->Release();
    return name;
}
#elif defined(Q_OS_MACOS)
QString readCfStringProperty(AudioObjectID object, AudioObjectPropertySelector selector) {
    const AudioObjectPropertyAddress addr{selector, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    CFStringRef cf = nullptr;
    UInt32 size = sizeof(cf);
    if (AudioObjectGetPropertyData(object, &addr, 0, nullptr, &size, &cf) != noErr || !cf) return {};
    const QString result = QString::fromCFString(cf).trimmed();
    CFRelease(cf);
    return result;
}

bool deviceHasOutputChannels(AudioDeviceID device) {
    const AudioObjectPropertyAddress addr{
        kAudioDevicePropertyStreamConfiguration, kAudioDevicePropertyScopeOutput, kAudioObjectPropertyElementMain};
    UInt32 bytes = 0;
    if (AudioObjectGetPropertyDataSize(device, &addr, 0, nullptr, &bytes) != noErr ||
        bytes < sizeof(AudioBufferList)) {
        return false;
    }
    std::vector<uint8_t> storage(bytes);
    auto *list = reinterpret_cast<AudioBufferList *>(storage.data());
    if (AudioObjectGetPropertyData(device, &addr, 0, nullptr, &bytes, list) != noErr) return false;
    for (UInt32 i = 0; i < list->mNumberBuffers; ++i) {
        if (list->mBuffers[i].mNumberChannels > 0) return true;
    }
    return false;
}
#endif

} // namespace

QList<AudioOutputDevice> enumerateAudioOutputs() {
    {
        QMutexLocker lock(&gTestOutputsMutex);
        if (gTestOutputs.has_value()) return *gTestOutputs;
    }
    QList<AudioOutputDevice> devices;
#ifdef Q_OS_WIN
    const HRESULT initialised = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IMMDeviceEnumerator *enumerator = nullptr;
    IMMDevice *defaultDevice = nullptr;
    IMMDeviceCollection *collection = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                   reinterpret_cast<void **>(&enumerator))) &&
        enumerator) {
        QString defaultId;
        if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &defaultDevice)) && defaultDevice) {
            defaultId = deviceEndpointId(defaultDevice);
            defaultDevice->Release();
            defaultDevice = nullptr;
        }
        if (SUCCEEDED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection)) && collection) {
            UINT count = 0;
            if (SUCCEEDED(collection->GetCount(&count))) {
                devices.reserve(int(count));
                for (UINT i = 0; i < count; ++i) {
                    IMMDevice *item = nullptr;
                    if (FAILED(collection->Item(i, &item)) || !item) continue;
                    const QString id = deviceEndpointId(item);
                    QString name = deviceFriendlyName(item);
                    item->Release();
                    if (id.isEmpty()) continue;
                    if (name.isEmpty()) name = id;
                    devices.append({id, name, !defaultId.isEmpty() && id == defaultId});
                }
            }
            collection->Release();
        }
        enumerator->Release();
    }
    if (SUCCEEDED(initialised)) CoUninitialize();
#elif defined(Q_OS_MACOS)
    const AudioObjectPropertyAddress defaultAddr{
        kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    AudioDeviceID defaultDevice = kAudioObjectUnknown;
    UInt32 defaultSize = sizeof(defaultDevice);
    AudioObjectGetPropertyData(kAudioObjectSystemObject, &defaultAddr, 0, nullptr, &defaultSize, &defaultDevice);

    const AudioObjectPropertyAddress listAddr{
        kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    UInt32 bytes = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &listAddr, 0, nullptr, &bytes) == noErr &&
        bytes >= sizeof(AudioDeviceID)) {
        std::vector<AudioDeviceID> ids(size_t(bytes) / sizeof(AudioDeviceID));
        if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &listAddr, 0, nullptr, &bytes, ids.data()) == noErr) {
            const size_t n = size_t(bytes) / sizeof(AudioDeviceID);
            for (size_t i = 0; i < n; ++i) {
                const AudioDeviceID dev = ids[i];
                if (!deviceHasOutputChannels(dev)) continue;
                const QString id = readCfStringProperty(dev, kAudioDevicePropertyDeviceUID);
                QString name = readCfStringProperty(dev, kAudioObjectPropertyName);
                if (id.isEmpty()) continue;
                if (name.isEmpty()) name = id;
                devices.append({id, name, dev == defaultDevice});
            }
        }
    }
#endif
    return devices;
}

void setAudioOutputsForTesting(std::optional<QList<AudioOutputDevice>> devices) {
    QMutexLocker lock(&gTestOutputsMutex);
    gTestOutputs = std::move(devices);
}

} // namespace ashdesk
