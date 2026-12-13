// Freedom DJ - GPL-3.0-or-later
// 8-pad real-time DJ Sampler (built-in starter bank + loadable custom WAV/MP3/FLAC pads).
#pragma once
#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "engine/track.h"

namespace fdj {

class Sampler {
public:
    static constexpr int kPads = 8;

    void init(unsigned sampleRate);

    // --- UI thread ---
    void trigger(int pad);
    void stop(int pad);
    void stopAll();
    bool loadPad(int pad, const std::string& path);
    void setGain(float g) { gain_.store(g); }
    float gain() const { return gain_.load(); }
    const std::string& padName(int pad) const { return names_[pad]; }
    bool isPlaying(int pad) const { return pad >= 0 && pad < kPads && playing_[pad].load(); }

    // --- Audio thread: mixes active pads into interleaved stereo master buffer ---
    void render(float* out, unsigned frames);

private:
    unsigned sr_ = 48000;
    std::array<std::string, kPads> names_;
    std::array<std::atomic<const Track*>, kPads> tracks_{};
    std::array<std::atomic<bool>, kPads> playing_{};
    std::array<std::atomic<size_t>, kPads> pos_{};
    std::vector<std::unique_ptr<Track>> owned_;
    std::atomic<float> gain_{0.75f};
};

} // namespace fdj
