// Freedom DJ - GPL-3.0-or-later
#include "engine/sampler.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace fdj {

namespace {
constexpr double kTwoPi = 6.28318530717958647692;

// Deterministic fast noise for percussion synth
inline float noise(size_t i) {
    uint32_t x = uint32_t(i * 747796405u + 2891336453u);
    x = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u;
    x = (x >> 22u) ^ x;
    return (float(x) / 2147483648.0f) - 1.0f;
}

std::unique_ptr<Track> synthPad(int pad, unsigned sr) {
    auto t = std::make_unique<Track>();
    t->sampleRate = sr;
    double dur = (pad == 0 || pad == 6 || pad == 7) ? 1.1 : (pad == 5 ? 0.55 : 0.28);
    size_t n = size_t(dur * sr);
    t->samples.resize(n * 2);

    for (size_t i = 0; i < n; ++i) {
        double sec = double(i) / sr;
        double u = sec / dur;
        double v = 0.0;
        switch (pad) {
        case 0: { // DJ Airhorn (detuned saw stack)
            double env = std::min(1.0, sec / 0.015) * (u > 0.78 ? (1.0 - (u - 0.78) / 0.22) : 1.0);
            double freqs[3] = {440.0, 443.2, 554.37};
            for (double f : freqs) {
                double ph = std::fmod(sec * f, 1.0);
                v += (2.0 * ph - 1.0) * 0.28;
            }
            v *= env * 0.85;
            break;
        }
        case 1: { // Punchy 808 Kick
            double env = std::exp(-sec * 12.0);
            double f = 48.0 + 130.0 * std::exp(-sec * 35.0);
            v = std::sin(kTwoPi * f * sec) * env * 0.95;
            break;
        }
        case 2: { // Snare
            double envN = std::exp(-sec * 18.0), envT = std::exp(-sec * 25.0);
            v = (noise(i) * 0.65 * envN + std::sin(kTwoPi * 185.0 * sec) * 0.5 * envT);
            break;
        }
        case 3: { // Clap (triple burst noise)
            double e = std::exp(-sec * 16.0);
            double burst = (sec < 0.032) ? (std::fmod(sec, 0.011) < 0.006 ? 1.0 : 0.15) : 1.0;
            v = noise(i) * e * burst * 0.75;
            break;
        }
        case 4: { // Crisp Hi-Hat
            v = noise(i) * std::exp(-sec * 42.0) * 0.55;
            break;
        }
        case 5: { // Laser Zap
            double f = 1800.0 * std::exp(-sec * 7.5) + 90.0;
            v = std::sin(kTwoPi * f * sec) * std::exp(-sec * 4.0) * 0.75;
            break;
        }
        case 6: { // Sub Bass Drop
            double f = 95.0 * std::exp(-sec * 1.4) + 28.0;
            v = std::sin(kTwoPi * f * sec) * std::exp(-sec * 2.2) * 0.95;
            break;
        }
        default: { // Tension Riser
            double f = 220.0 + 1400.0 * u * u;
            double env = std::min(1.0, u * 1.3) * (u > 0.92 ? (1.0 - (u - 0.92) / 0.08) : 1.0);
            v = (std::sin(kTwoPi * f * sec) * 0.45 + noise(i) * 0.25 * u) * env;
            break;
        }
        }
        float s = float(std::clamp(v, -1.0, 1.0));
        t->samples[2*i] = t->samples[2*i+1] = s;
    }
    return t;
}
} // namespace

void Sampler::init(unsigned sampleRate) {
    sr_ = sampleRate;
    const char* defaultNames[kPads] = {
        "Airhorn", "808 Kick", "Snare", "Clap",
        "Hi-Hat", "Laser", "Sub Drop", "Riser"
    };
    for (int i = 0; i < kPads; ++i) {
        names_[i] = defaultNames[i];
        playing_[i].store(false);
        pos_[i].store(0);
        auto t = synthPad(i, sr_);
        const Track* raw = t.get();
        owned_.push_back(std::move(t));
        tracks_[i].store(raw);
    }
}

void Sampler::trigger(int pad) {
    if (pad < 0 || pad >= kPads || !tracks_[pad].load()) return;
    pos_[pad].store(0);
    playing_[pad].store(true);
}

void Sampler::stop(int pad) {
    if (pad >= 0 && pad < kPads) playing_[pad].store(false);
}

void Sampler::stopAll() {
    for (int i = 0; i < kPads; ++i) playing_[i].store(false);
}

bool Sampler::loadPad(int pad, const std::string& path) {
    if (pad < 0 || pad >= kPads) return false;
    auto t = loadTrack(path, sr_);
    if (!t) return false;
    playing_[pad].store(false);
    pos_[pad].store(0);
    const Track* raw = t.get();
    owned_.push_back(std::move(t));
    tracks_[pad].store(raw);
    names_[pad] = std::filesystem::path(path).stem().string();
    return true;
}

void Sampler::render(float* out, unsigned frames) {
    const float g = gain_.load();
    for (int p = 0; p < kPads; ++p) {
        if (!playing_[p].load()) continue;
        const Track* t = tracks_[p].load();
        if (!t) { playing_[p].store(false); continue; }
        size_t pos = pos_[p].load();
        const size_t total = t->frames();
        const float* s = t->samples.data();
        for (unsigned i = 0; i < frames; ++i) {
            if (pos >= total) { playing_[p].store(false); break; }
            out[2*i]   += s[2*pos]   * g;
            out[2*i+1] += s[2*pos+1] * g;
            ++pos;
        }
        pos_[p].store(pos);
    }
}

} // namespace fdj
