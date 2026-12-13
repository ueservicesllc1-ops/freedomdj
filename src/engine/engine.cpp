// Freedom DJ - GPL-3.0-or-later
#include "engine/engine.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace fdj {

bool Engine::start(unsigned bufferFrames) {
    return device_.start(kSampleRate, bufferFrames,
        [this](float* out, unsigned frames, unsigned channels) {
            if (channels == 2) render(out, frames);
            else std::memset(out, 0, sizeof(float) * frames * channels);
        });
}

bool Engine::sync(int d) {
    Deck& me = decks_[d];
    Deck& other = decks_[1 - d];
    if (me.bpm() <= 0 || other.bpm() <= 0 || !me.track()) return false;
    // Tempo: same effective BPM.
    me.setRate(other.bpm() * other.rate() / me.bpm());
    // Phase: shift by the signed beat difference, wrapped to [-0.5, 0.5).
    double po = other.beatPhase(), pm = me.beatPhase();
    double delta = po - pm;
    delta -= std::floor(delta + 0.5);
    me.nudgeBeats(delta);
    return true;
}

void Engine::render(float* out, unsigned frames) {
    std::memset(out, 0, sizeof(float) * frames * 2);

    // Constant-power crossfader.
    const float x = std::clamp(crossfader_.load(), 0.0f, 1.0f);
    const float angle = x * 1.5707963f;
    const float gA = std::cos(angle), gB = std::sin(angle);
    decks_[0].render(out, frames, gA);
    decks_[1].render(out, frames, gB);

    const float m = master_.load();
    float peak = 0.0f;
    for (unsigned i = 0; i < frames * 2; ++i) {
        float v = std::clamp(out[i] * m, -1.0f, 1.0f); // hard safety clip; true limiter in Phase 5
        out[i] = v;
        peak = std::max(peak, std::fabs(v));
    }
    masterPeak_.store(peak);
}

} // namespace fdj
