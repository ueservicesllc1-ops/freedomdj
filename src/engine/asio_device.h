// Freedom DJ - GPL-3.0-or-later
// ASIO output backend (Steinberg ASIO SDK, GPLv3). One instance at a time (ASIO callbacks are global).
// Channels 1-2 = master, channels 3-4 = headphones/cue (when the interface exposes >= 4 outputs).
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace fdj {

// Runs on the driver's real-time thread. `phones` is null when the device has < 4 outputs.
using AsioRenderCallback = std::function<void(float* master, float* phones, unsigned frames)>;

struct AsioInfo {
    std::string driver;
    unsigned sampleRate = 0;
    unsigned bufferFrames = 0;
    unsigned outputChannels = 0;
    double outputLatencyMs = 0;
    double inputLatencyMs = 0;
    std::string error;
};

class AsioDevice {
public:
    AsioDevice() = default;
    ~AsioDevice() { stop(); }
    AsioDevice(const AsioDevice&) = delete;
    AsioDevice& operator=(const AsioDevice&) = delete;

    static std::vector<std::string> listDrivers();

    // bufferFrames = 0 -> driver's preferred size. Returns true on success; info.error otherwise.
    bool start(const std::string& driver, unsigned sampleRate, unsigned bufferFrames, AsioRenderCallback cb);
    void stop();
    bool running() const { return running_; }
    const AsioInfo& info() const { return info_; }
    void openControlPanel();

private:
    bool running_ = false;
    AsioInfo info_;
};

} // namespace fdj
