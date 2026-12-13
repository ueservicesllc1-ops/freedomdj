// Freedom DJ - GPL-3.0-or-later
#include "dsp/channel_strip.h"

#include <algorithm>
#include <cmath>

namespace fdj {

namespace {
constexpr double kLowHz = 250.0, kMidHz = 1000.0, kHighHz = 4000.0;
constexpr float kKillDb = -60.0f;
}

void ChannelStrip::updateCoeffs() {
    killLow_ = kill_[Low].load(); killHigh_ = kill_[High].load();
    if (!killLow_)  { killS_[0].reset(); killS_[1].reset(); }
    if (!killHigh_) { killS_[2].reset(); killS_[3].reset(); }
    if (killLow_ && !killCoeffsReady_) {
        killC_[0] = BiquadCoeffs::highpass(sr_, kLowHz, 0.7071);
        killC_[1] = BiquadCoeffs::lowpass(sr_, kHighHz, 0.7071);
        killCoeffsReady_ = true;
    }
    if (killHigh_ && !killCoeffsReady_) {
        killC_[0] = BiquadCoeffs::highpass(sr_, kLowHz, 0.7071);
        killC_[1] = BiquadCoeffs::lowpass(sr_, kHighHz, 0.7071);
        killCoeffsReady_ = true;
    }
    for (int b = 0; b < 3; ++b) {
        // Low/High kills use steep LR4 filters (applied in process); shelves stay flat then.
        bool steepKill = (b == Low && killLow_) || (b == High && killHigh_);
        float db = steepKill ? 0.0f : kill_[b].load() ? kKillDb : std::clamp(eqDb_[b].load(), -26.0f, 12.0f);
        if (db != lastEq_[b]) {
            lastEq_[b] = db;
            eqC_[b] = b == Low  ? BiquadCoeffs::lowShelf(sr_, kLowHz, db)
                    : b == Mid  ? BiquadCoeffs::peaking(sr_, kMidHz, db, 0.7)
                                : BiquadCoeffs::highShelf(sr_, kHighHz, db);
        }
    }
    float f = std::clamp(filter_.load(), -1.0f, 1.0f), q = filterQ_.load();
    if (f != lastFilter_ || q != lastQ_) {
        lastFilter_ = f; lastQ_ = q;
        filterOn_ = std::fabs(f) > 0.01f;
        if (filterOn_) {
            if (f < 0) { // low-pass sweeping 20 kHz -> 80 Hz (exponential)
                double hz = 20000.0 * std::pow(80.0 / 20000.0, -double(f));
                fC_ = BiquadCoeffs::lowpass(sr_, hz, q);
            } else {     // high-pass sweeping 20 Hz -> 8 kHz
                double hz = 20.0 * std::pow(8000.0 / 20.0, double(f));
                fC_ = BiquadCoeffs::highpass(sr_, hz, q);
            }
        }
    }
}

void ChannelStrip::process(float* io, unsigned frames) {
    updateCoeffs();
    const float targetTrim = std::pow(10.0f, trimDb_.load() / 20.0f);
    const float step = (targetTrim - trimGain_) / float(std::max(1u, frames));
    const bool eqActive = [&] { for (int b = 0; b < 3; ++b) if (lastEq_[b] != 0.0f) return true; return false; }();
    if (!stemCoeffsReady_) {
        stemLpC_ = BiquadCoeffs::lowpass(sr_, 220.0, 0.7071);
        stemHpC_ = BiquadCoeffs::highpass(sr_, 4200.0, 0.7071);
        stemCoeffsReady_ = true;
    }
    const bool stems = stemsMode_.load();
    const float gVoc = std::clamp(stemVocal_.load(), 0.0f, 1.0f);
    const float gIns = std::clamp(stemInstru_.load(), 0.0f, 1.0f);
    const float gBeat = std::clamp(stemBeat_.load(), 0.0f, 1.0f);
    const bool stemsActive = stems && (gVoc < 0.99f || gIns < 0.99f || gBeat < 0.99f);

    float pk = 0.f;
    for (unsigned i = 0; i < frames; ++i) {
        trimGain_ += step;
        float lr[2] = { io[2 * i] * trimGain_, io[2 * i + 1] * trimGain_ };
        for (int ch = 0; ch < 2; ++ch) {
            float x = lr[ch];
            if (eqActive) for (int b = 0; b < 3; ++b) x = eqS_[b].process(ch, x, eqC_[b]);
            if (killLow_)  { x = killS_[0].process(ch, x, killC_[0]); x = killS_[1].process(ch, x, killC_[0]); }
            if (killHigh_) { x = killS_[2].process(ch, x, killC_[1]); x = killS_[3].process(ch, x, killC_[1]); }
            if (filterOn_) x = fS_.process(ch, x, fC_);
            lr[ch] = x;
        }
        if (stemsActive) {
            // Mid/Side + 3-band spectral stem isolation:
            // Vocal = center mid-band (220Hz-4.2kHz), Beat = low (<220Hz) + high (>4.2kHz), Instru = stereo sides
            float mid = 0.5f * (lr[0] + lr[1]);
            float side = 0.5f * (lr[0] - lr[1]);
            float mLow  = stemLpS_.process(0, mid, stemLpC_);
            float mHigh = stemHpS_.process(0, mid, stemHpC_);
            float mVoc  = mid - mLow - mHigh;
            float mOut  = mVoc * gVoc + (mLow + mHigh) * gBeat;
            float sOut  = side * gIns;
            lr[0] = mOut + sOut;
            lr[1] = mOut - sOut;
        }
        io[2 * i]     = lr[0];
        io[2 * i + 1] = lr[1];
        pk = std::max({pk, std::fabs(lr[0]), std::fabs(lr[1])});
    }
    trimGain_ = targetTrim;
    peak_.store(pk);
}

} // namespace fdj
