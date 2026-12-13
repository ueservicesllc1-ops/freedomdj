// Freedom DJ - GPL-3.0-or-later
// Real-time stereo DJ FX rack per deck: Flanger, Beat Echo, Reverb, Beat Cut (Gater).
// Zero allocations, zero locks in process().
#pragma once
#include <atomic>
#include <vector>

namespace fdj {

class FxRack {
public:
    void init(double sampleRate);

    // --- UI thread (0.0 = dry/off .. 1.0 = full wet/intensity) ---
    void setFlanger(float v) { flanger_.store(v); }
    void setEcho(float v)    { echo_.store(v); }
    void setReverb(float v)  { reverb_.store(v); }
    void setCut(float v)     { cut_.store(v); }
    void setBpm(double bpm)  { bpm_.store(bpm > 30.0 ? bpm : 120.0); }

    // --- Audio thread: stereo interleaved in place ---
    void process(float* io, unsigned frames);

private:
    double sr_ = 48000.0;
    std::atomic<float> flanger_{0.0f}, echo_{0.0f}, reverb_{0.0f}, cut_{0.0f};
    std::atomic<double> bpm_{120.0};

    // Flanger delay line (~20 ms max)
    std::vector<float> flgL_, flgR_;
    size_t flgPos_ = 0;
    double flgPhase_ = 0.0;

    // Beat Echo delay line (up to 2 s)
    std::vector<float> echoL_, echoR_;
    size_t echoPos_ = 0;

    // Simple 4-comb stereo reverb
    std::vector<float> revBuf_[4];
    size_t revPos_[4]{0, 0, 0, 0};

    // Beat Cut (gater) phase
    double cutPhase_ = 0.0;
};

} // namespace fdj
