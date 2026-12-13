// Freedom DJ - GPL-3.0-or-later
#pragma once
#include <array>
#include <atomic>

#include "engine/audio_device.h"
#include "engine/deck.h"

namespace fdj {

class Engine {
public:
    static constexpr unsigned kSampleRate = 48000;
    static constexpr int kDecks = 2;

    bool start(unsigned bufferFrames = 256);
    void stop() { device_.stop(); }

    Deck& deck(int i) { return decks_[i]; }
    void setCrossfader(float x) { crossfader_.store(x); }   // 0 = deck A, 1 = deck B
    void setMasterGain(float g) { master_.store(g); }
    float masterPeak() const { return masterPeak_.load(); }

    // Audio-thread entry point (public so it can be tested offline).
    void render(float* out, unsigned frames);

private:
    AudioDevice device_;
    std::array<Deck, kDecks> decks_;
    std::atomic<float> crossfader_{0.5f};
    std::atomic<float> master_{0.8f};
    std::atomic<float> masterPeak_{0.0f};
};

} // namespace fdj
