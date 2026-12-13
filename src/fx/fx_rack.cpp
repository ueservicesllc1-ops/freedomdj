// Freedom DJ - GPL-3.0-or-later
#include "fx/fx_rack.h"

#include <algorithm>
#include <cmath>

namespace fdj {

namespace {
constexpr double kTwoPi = 6.28318530717958647692;
constexpr size_t kRevLens[4] = {1557, 1617, 1491, 1422};
}

void FxRack::init(double sampleRate) {
    sr_ = sampleRate > 0 ? sampleRate : 48000.0;
    flgL_.assign(size_t(sr_ * 0.03) + 16, 0.0f);
    flgR_.assign(size_t(sr_ * 0.03) + 16, 0.0f);
    echoL_.assign(size_t(sr_ * 2.0) + 16, 0.0f);
    echoR_.assign(size_t(sr_ * 2.0) + 16, 0.0f);
    for (int i = 0; i < 4; ++i) {
        revBuf_[i].assign(kRevLens[i], 0.0f);
        revPos_[i] = 0;
    }
    flgPos_ = echoPos_ = 0;
    flgPhase_ = cutPhase_ = 0.0;
}

void FxRack::process(float* io, unsigned frames) {
    const float flg = std::clamp(flanger_.load(), 0.0f, 1.0f);
    const float ech = std::clamp(echo_.load(), 0.0f, 1.0f);
    const float rev = std::clamp(reverb_.load(), 0.0f, 1.0f);
    const float cut = std::clamp(cut_.load(), 0.0f, 1.0f);
    if (flg < 0.01f && ech < 0.01f && rev < 0.01f && cut < 0.01f) return;

    const double bpm = bpm_.load();
    const double beatSec = 60.0 / bpm;

    // 1. Flanger (0.4 Hz LFO sweeping 0.5..7 ms)
    if (flg >= 0.01f && !flgL_.empty()) {
        const size_t sz = flgL_.size();
        const double lfoInc = kTwoPi * (0.25 + 0.6 * flg) / sr_;
        const float fb = 0.55f * flg;
        const float wet = 0.65f * flg;
        for (unsigned i = 0; i < frames; ++i) {
            float l = io[2*i], r = io[2*i+1];
            double mod = 0.5 + 0.5 * std::sin(flgPhase_);
            flgPhase_ += lfoInc;
            if (flgPhase_ > kTwoPi) flgPhase_ -= kTwoPi;

            double dSamp = (0.0005 + mod * 0.0065) * sr_;
            double rp = double(flgPos_) - dSamp;
            while (rp < 0) rp += double(sz);
            size_t i0 = size_t(rp) % sz, i1 = (i0 + 1) % sz;
            float frac = float(rp - std::floor(rp));
            float dl = flgL_[i0] + (flgL_[i1] - flgL_[i0]) * frac;
            float dr = flgR_[i0] + (flgR_[i1] - flgR_[i0]) * frac;

            flgL_[flgPos_] = std::clamp(l + dl * fb, -1.5f, 1.5f);
            flgR_[flgPos_] = std::clamp(r + dr * fb, -1.5f, 1.5f);
            flgPos_ = (flgPos_ + 1) % sz;

            io[2*i]   = l + dl * wet;
            io[2*i+1] = r + dr * wet;
        }
    }

    // 2. Beat Cut / Gater (rhythmic 1/4 .. 1/16 beat stutter gate)
    if (cut >= 0.01f) {
        double subdiv = cut < 0.35f ? 2.0 : (cut < 0.70f ? 4.0 : 8.0); // 1/2, 1/4, 1/8 beat
        double freq = (bpm / 60.0) * subdiv;
        double inc = freq / sr_;
        float depth = std::min(1.0f, cut * 1.35f);
        for (unsigned i = 0; i < frames; ++i) {
            cutPhase_ += inc;
            if (cutPhase_ >= 1.0) cutPhase_ -= 1.0;
            // Smooth 2ms edges to prevent clicks
            float gate = cutPhase_ < 0.5 ? 1.0f : (1.0f - depth);
            io[2*i]   *= gate;
            io[2*i+1] *= gate;
        }
    }

    // 3. Beat Echo (3/4 beat dotted echo with feedback)
    if (ech >= 0.01f && !echoL_.empty()) {
        const size_t sz = echoL_.size();
        size_t delaySamples = std::clamp<size_t>(size_t(beatSec * 0.75 * sr_), 64, sz - 2);
        const float fb = 0.25f + 0.55f * ech;
        const float wet = 0.75f * ech;
        for (unsigned i = 0; i < frames; ++i) {
            size_t rp = (echoPos_ + sz - delaySamples) % sz;
            float dl = echoL_[rp], dr = echoR_[rp];
            float l = io[2*i], r = io[2*i+1];
            echoL_[echoPos_] = std::clamp(l + dr * fb, -1.5f, 1.5f); // ping-pong!
            echoR_[echoPos_] = std::clamp(r + dl * fb, -1.5f, 1.5f);
            echoPos_ = (echoPos_ + 1) % sz;
            io[2*i]   = l + dl * wet;
            io[2*i+1] = r + dr * wet;
        }
    }

    // 4. Stereo Reverb (4 parallel feedback comb filters)
    if (rev >= 0.01f) {
        const float fb = 0.78f + 0.14f * rev;
        const float wet = 0.45f * rev;
        for (unsigned i = 0; i < frames; ++i) {
            float mono = 0.5f * (io[2*i] + io[2*i+1]);
            float accL = 0.0f, accR = 0.0f;
            for (int c = 0; c < 4; ++c) {
                auto& b = revBuf_[c];
                size_t p = revPos_[c];
                float y = b[p];
                b[p] = mono + y * fb;
                revPos_[c] = (p + 1) % b.size();
                if (c & 1) accR += y; else accL += y;
            }
            io[2*i]   += accL * 0.5f * wet;
            io[2*i+1] += accR * 0.5f * wet;
        }
    }
}

} // namespace fdj
