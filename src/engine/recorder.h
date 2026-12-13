// Freedom DJ - GPL-3.0-or-later
// Real-time-safe live WAV session recorder (lock-free SPSC ring buffer -> background disk thread).
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace fdj {

class SessionRecorder {
public:
    SessionRecorder();
    ~SessionRecorder();

    // --- UI thread ---
    bool start(const std::string& wavPath, unsigned sampleRate = 48000);
    void stop();
    bool isRecording() const { return active_.load(); }
    double recordedSeconds() const;
    const std::string& path() const { return path_; }

    // --- Audio thread (wait-free, zero allocations) ---
    void push(const float* interleavedStereo, unsigned frames);

private:
    void writerLoop();

    static constexpr size_t kRingFloats = 1u << 20; // ~1M floats (~10 seconds stereo buffer)
    std::vector<float> ring_;
    std::atomic<size_t> writeIdx_{0}, readIdx_{0};
    std::atomic<bool> active_{false};
    std::atomic<uint64_t> framesWritten_{0};
    unsigned sr_ = 48000;
    std::string path_;
    std::thread worker_;
};

} // namespace fdj
