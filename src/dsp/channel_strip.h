// Freedom DJ - GPL-3.0-or-later
// Mixer channel strip: trim -> 3-band EQ (with kills) -> DJ filter. Fader/crossfader applied by Engine.
#pragma once
#include <array>
#include <atomic>

#include "dsp/biquad.h"

namespace fdj {

class ChannelStrip {
public:
    enum Band { Low = 0, Mid = 1, High = 2 };

    void init(double sampleRate) { sr_ = sampleRate; }

    // --- UI thread ---
    void setTrimDb(float db)           { trimDb_.store(db); }
    void setEqDb(Band b, float db)     { eqDb_[b].store(db); }        // -24..+6 typical
    void setEqKill(Band b, bool kill)  { kill_[b].store(kill); }
    void setFilter(float v)            { filter_.store(v); }          // -1 = LP closed .. 0 = off .. +1 = HP closed
    void setFilterQ(float q)           { filterQ_.store(q); }
    void setFader(float v)             { fader_.store(v); }           // 0..1
    void setCue(bool on)               { cue_.store(on); }

    // Real-time Stems 2.0 DSP isolation (0.0 = mute stem .. 1.0 = full stem)
    void setStemsMode(bool on)         { stemsMode_.store(on); }
    void setStemVocal(float v)         { stemVocal_.store(v); }
    void setStemInstru(float v)        { stemInstru_.store(v); }
    void setStemBeat(float v)          { stemBeat_.store(v); }

    float fader() const { return fader_.load(); }
    bool  cue() const { return cue_.load(); }
    float peak() const { return peak_.load(); }

    // --- Audio thread: interleaved stereo in place ---
    void process(float* io, unsigned frames);

private:
    void updateCoeffs();

    double sr_ = 48000;
    std::atomic<float> trimDb_{0.f}, filter_{0.f}, filterQ_{0.9f}, fader_{1.f}, peak_{0.f};
    std::array<std::atomic<float>, 3> eqDb_{{{0.f}, {0.f}, {0.f}}};
    std::array<std::atomic<bool>, 3> kill_{{{false}, {false}, {false}}};
    std::atomic<bool> cue_{false};
    std::atomic<bool> stemsMode_{false};
    std::atomic<float> stemVocal_{1.0f}, stemInstru_{1.0f}, stemBeat_{1.0f};

    // Audio-thread state.
    BiquadCoeffs stemLpC_{}, stemHpC_{};
    BiquadState stemLpS_{}, stemHpS_{};
    bool stemCoeffsReady_ = false;
    std::array<BiquadCoeffs, 3> eqC_{};
    std::array<BiquadState, 3> eqS_{};
    BiquadCoeffs fC_{};
    BiquadState fS_{};
    std::array<BiquadCoeffs, 2> killC_{};   // [0] high-pass @ low corner, [1] low-pass @ high corner
    std::array<BiquadState, 4> killS_{};    // two cascaded sections per kill (LR4)
    bool killLow_ = false, killHigh_ = false, killCoeffsReady_ = false;
    std::array<float, 3> lastEq_{{1e9f, 1e9f, 1e9f}};
    float lastFilter_ = 1e9f, lastQ_ = 0.f;
    bool filterOn_ = false;
    float trimGain_ = 1.f;
};

} // namespace fdj
