// Freedom DJ - GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>

namespace fdj {

// Peak limiter: fast attack (~0.2 ms), smooth release, final hard safety clamp at ceiling.
// Stereo-linked. Real-time safe.
class Limiter {
public:
    void init(double sampleRate, double ceilingDb = -0.3, double releaseMs = 120.0) {
        ceiling_ = float(std::pow(10.0, ceilingDb / 20.0));
        relCoef_ = float(1.0 - std::exp(-1.0 / (releaseMs * 0.001 * sampleRate)));
        atkCoef_ = float(1.0 - std::exp(-1.0 / (0.0001 * sampleRate)));
        gain_ = 1.0f;
    }
    // Interleaved stereo in place. Returns max gain reduction applied (linear, 1 = none).
    float process(float* io, unsigned frames) {
        float minG = 1.0f;
        for (unsigned i = 0; i < frames; ++i) {
            float l = io[2 * i], r = io[2 * i + 1];
            float peak = std::max(std::fabs(l), std::fabs(r));
            float target = peak > ceiling_ ? ceiling_ / peak : 1.0f;
            if (target < gain_) gain_ += (target - gain_) * atkCoef_;
            else                gain_ += (target - gain_) * relCoef_;
            float gl = l * gain_, gr = r * gain_;
            io[2 * i]     = std::clamp(gl, -ceiling_, ceiling_);
            io[2 * i + 1] = std::clamp(gr, -ceiling_, ceiling_);
            minG = std::min(minG, gain_);
        }
        return minG;
    }
private:
    float ceiling_ = 0.966f, relCoef_ = 0.0001f, atkCoef_ = 0.1f, gain_ = 1.0f;
};

} // namespace fdj
