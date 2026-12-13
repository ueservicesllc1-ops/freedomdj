// Freedom DJ - GPL-3.0-or-later
// Audio device wrapper. Phase 0: WASAPI via miniaudio. ASIO backend comes in Phase 1.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace fdj {

struct DeviceInfo {
    std::string name;
    bool isDefault = false;
};

// Callback runs on the real-time audio thread: NO allocation, NO locks, NO I/O.
using RenderCallback = std::function<void(float* interleavedOut, unsigned frames, unsigned channels)>;

class AudioDevice {
public:
    AudioDevice();
    ~AudioDevice();
    AudioDevice(const AudioDevice&) = delete;
    AudioDevice& operator=(const AudioDevice&) = delete;

    std::vector<DeviceInfo> listOutputs();
    // deviceIndex < 0 opens the system default output.
    bool start(unsigned sampleRate, unsigned bufferFrames, RenderCallback cb, int deviceIndex = -1);
    void stop();
    unsigned sampleRate() const;
    std::string activeDeviceName() const;

    struct Impl; // public so the C callback can access it; defined in the .cpp
private:
    std::unique_ptr<Impl> impl_;
};

} // namespace fdj
