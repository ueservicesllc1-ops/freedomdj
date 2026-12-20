// Freedom DJ - GPL-3.0-or-later
#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#include "engine/audio_device.h"

namespace fdj {

struct AudioDevice::Impl {
    ma_context context{};
    ma_device device{};
    bool contextOk = false;
    bool deviceOk = false;
    std::string deviceName;
    RenderCallback cb;
};

static void dataCallback(ma_device* dev, void* out, const void*, ma_uint32 frames) {
    auto* impl = static_cast<AudioDevice::Impl*>(dev->pUserData);
    if (impl->cb) impl->cb(static_cast<float*>(out), frames, dev->playback.channels);
}

AudioDevice::AudioDevice() : impl_(std::make_unique<Impl>()) {}

// Lazy: miniaudio initialises COM as MTA, which would break STA-based ASIO drivers if done at startup.
static bool ensureContext(AudioDevice::Impl& i) {
    if (!i.contextOk) {
        ma_backend backends[] = { ma_backend_wasapi };
        i.contextOk = ma_context_init(backends, 1, nullptr, &i.context) == MA_SUCCESS;
    }
    return i.contextOk;
}

AudioDevice::~AudioDevice() {
    stop();
    if (impl_->contextOk) ma_context_uninit(&impl_->context);
}

std::vector<DeviceInfo> AudioDevice::listOutputs() {
    std::vector<DeviceInfo> result;
    if (!ensureContext(*impl_)) return result;
    ma_device_info* infos = nullptr;
    ma_uint32 count = 0;
    if (ma_context_get_devices(&impl_->context, &infos, &count, nullptr, nullptr) != MA_SUCCESS)
        return result;
    for (ma_uint32 i = 0; i < count; ++i)
        result.push_back({infos[i].name, infos[i].isDefault != 0});
    return result;
}

bool AudioDevice::start(unsigned sampleRate, unsigned bufferFrames, RenderCallback cb, int deviceIndex) {
    stop();
    if (!ensureContext(*impl_)) return false;
    impl_->cb = std::move(cb);
    ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
    cfg.playback.format = ma_format_f32;
    cfg.playback.channels = 2;
    cfg.sampleRate = sampleRate;
    cfg.periodSizeInFrames = bufferFrames;
    cfg.periods = 2;
    cfg.performanceProfile = ma_performance_profile_low_latency;
    cfg.dataCallback = dataCallback;
    cfg.pUserData = impl_.get();
    cfg.wasapi.noAutoConvertSRC = false;

    impl_->deviceName = "Default";
    ma_device_info* infos = nullptr;
    ma_uint32 count = 0;
    if (ma_context_get_devices(&impl_->context, &infos, &count, nullptr, nullptr) == MA_SUCCESS && count > 0) {
        if (deviceIndex >= 0 && ma_uint32(deviceIndex) < count) {
            cfg.playback.pDeviceID = &infos[deviceIndex].id;
            impl_->deviceName = infos[deviceIndex].name;
        } else {
            for (ma_uint32 i = 0; i < count; ++i) {
                if (infos[i].isDefault) { impl_->deviceName = infos[i].name; break; }
            }
        }
    }

    if (ma_device_init(&impl_->context, &cfg, &impl_->device) != MA_SUCCESS) return false;
    impl_->deviceOk = true;
    return ma_device_start(&impl_->device) == MA_SUCCESS;
}

std::string AudioDevice::activeDeviceName() const {
    return impl_->deviceOk ? impl_->deviceName : "";
}

void AudioDevice::stop() {
    if (impl_->deviceOk) {
        ma_device_uninit(&impl_->device);
        impl_->deviceOk = false;
    }
}

unsigned AudioDevice::sampleRate() const {
    return impl_->deviceOk ? impl_->device.sampleRate : 0;
}

} // namespace fdj
