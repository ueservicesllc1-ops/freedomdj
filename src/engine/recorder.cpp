// Freedom DJ - GPL-3.0-or-later
#include "engine/recorder.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace fdj {

SessionRecorder::SessionRecorder() : ring_(kRingFloats, 0.0f) {}
SessionRecorder::~SessionRecorder() { stop(); }

bool SessionRecorder::start(const std::string& wavPath, unsigned sampleRate) {
    stop();
    std::error_code ec;
    auto parent = std::filesystem::path(wavPath).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);

    path_ = wavPath;
    sr_ = sampleRate;
    writeIdx_.store(0);
    readIdx_.store(0);
    framesWritten_.store(0);
    active_.store(true);
    worker_ = std::thread(&SessionRecorder::writerLoop, this);
    return true;
}

void SessionRecorder::stop() {
    if (!active_.exchange(false)) return;
    if (worker_.joinable()) worker_.join();
}

double SessionRecorder::recordedSeconds() const {
    return sr_ ? double(framesWritten_.load()) / sr_ : 0.0;
}

void SessionRecorder::push(const float* stereo, unsigned frames) {
    if (!active_.load(std::memory_order_relaxed)) return;
    size_t w = writeIdx_.load(std::memory_order_relaxed);
    size_t r = readIdx_.load(std::memory_order_acquire);
    const size_t mask = kRingFloats - 1;
    const size_t n = size_t(frames) * 2;
    size_t freeSpace = kRingFloats - 1 - ((w - r) & mask);
    if (n > freeSpace) return; // drop rather than block audio thread
    for (size_t i = 0; i < n; ++i) ring_[(w + i) & mask] = stereo[i];
    writeIdx_.store((w + n) & mask, std::memory_order_release);
}

void SessionRecorder::writerLoop() {
    FILE* f = std::fopen(path_.c_str(), "wb");
    if (!f) { active_.store(false); return; }

    // Write 44-byte WAV header placeholder
    uint8_t hdr[44]{};
    std::fwrite(hdr, 1, 44, f);

    std::vector<int16_t> pcm;
    pcm.reserve(8192);
    const size_t mask = kRingFloats - 1;
    uint64_t totalFrames = 0;

    auto drain = [&]() {
        size_t r = readIdx_.load(std::memory_order_relaxed);
        size_t w = writeIdx_.load(std::memory_order_acquire);
        size_t avail = (w - r) & mask;
        if (avail < 2) return false;
        avail &= ~size_t(1);
        pcm.resize(avail);
        for (size_t i = 0; i < avail; ++i) {
            float v = std::clamp(ring_[(r + i) & mask], -1.0f, 1.0f);
            pcm[i] = int16_t(std::lrint(v * 32767.0f));
        }
        readIdx_.store((r + avail) & mask, std::memory_order_release);
        std::fwrite(pcm.data(), sizeof(int16_t), avail, f);
        totalFrames += avail / 2;
        framesWritten_.store(totalFrames, std::memory_order_relaxed);
        return true;
    };

    while (active_.load(std::memory_order_relaxed)) {
        if (!drain()) std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    drain();

    // Patch final WAV header
    uint32_t dataBytes = uint32_t(totalFrames * 4);
    uint32_t riffSize = 36 + dataBytes;
    uint16_t fmt = 1, ch = 2, align = 4, bits = 16;
    uint32_t fmtSize = 16, sr = sr_, byteRate = sr_ * 4;
    std::fseek(f, 0, SEEK_SET);
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riffSize, 4, 1, f);
    std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&fmtSize, 4, 1, f);
    std::fwrite(&fmt, 2, 1, f); std::fwrite(&ch, 2, 1, f);
    std::fwrite(&sr, 4, 1, f); std::fwrite(&byteRate, 4, 1, f);
    std::fwrite(&align, 2, 1, f); std::fwrite(&bits, 2, 1, f);
    std::fwrite("data", 1, 4, f); std::fwrite(&dataBytes, 4, 1, f);
    std::fclose(f);
}

} // namespace fdj
