// Freedom DJ - GPL-3.0-or-later
#include "engine/deck.h"

#include <rubberband/RubberBandStretcher.h>

#include <algorithm>
#include <cmath>

namespace fdj {

namespace {
constexpr size_t kMaxChunk = 8192;
constexpr unsigned kSr = 48000;
}

Deck::Deck() {
    for (auto& h : hot_) h.store(-1.0);
    using RB = RubberBand::RubberBandStretcher;
    rb_ = std::make_unique<RB>(kSr, 2,
        RB::OptionProcessRealTime | RB::OptionEngineFiner | RB::OptionThreadingNever |
        RB::OptionPitchHighConsistency);
    rb_->setMaxProcessSize(kMaxChunk);
    inL_.resize(kMaxChunk); inR_.resize(kMaxChunk);
    outL_.resize(kMaxChunk); outR_.resize(kMaxChunk);
}

Deck::~Deck() = default;

void Deck::load(std::unique_ptr<Track> t) {
    playing_.store(false);
    position_.store(0.0);
    cueFrame_.store(0.0);
    seekTo_.store(0.0);
    rate_.store(1.0);
    loopActive_.store(false);
    muteCount_.store(0);
    for (auto& h : hot_) h.store(-1.0);
    bpm_.store(0.0); firstBeat_.store(0.0);
    const Track* raw = t.get();
    owned_.push_back(std::move(t));
    current_.store(raw);
}

void Deck::seekSeconds(double s) {
    const Track* t = current_.load();
    if (!t) return;
    seekTo_.store(std::clamp(s * t->sampleRate, 0.0, double(t->frames() ? t->frames() - 1 : 0)));
}

double Deck::positionSeconds() const {
    const Track* t = current_.load();
    if (!t) return 0.0;
    double p = seekTo_.load() >= 0 ? seekTo_.load() : audiblePos();
    return std::max(0.0, p) / t->sampleRate;
}

double Deck::durationSeconds() const {
    const Track* t = current_.load();
    return t ? t->seconds() : 0.0;
}

double Deck::beatPhase() const {
    const Track* t = current_.load();
    double bpm = bpm_.load();
    if (!t || bpm <= 0) return -1.0;
    double beats = (audiblePos() / t->sampleRate - firstBeat_.load()) * bpm / 60.0;
    return beats - std::floor(beats);
}

void Deck::nudgeBeats(double beats) {
    const Track* t = current_.load();
    double bpm = bpm_.load();
    if (!t || bpm <= 0) return;
    double target = position_.load() + beats * 60.0 / bpm * t->sampleRate;
    seekTo_.store(std::clamp(target, 0.0, double(t->frames() - 1)));
}

void Deck::loopBeats(double beats) {
    const Track* t = current_.load();
    double bpm = bpm_.load();
    if (!t || bpm <= 0) return;
    double period = 60.0 / bpm * t->sampleRate;
    double fb = firstBeat_.load() * t->sampleRate;
    double pos = audiblePos();
    double start = fb + std::floor((pos - fb) / period) * period; // snap to current beat
    loopIn_.store(start);
    loopOut_.store(start + beats * period);
    loopActive_.store(true);
}

void Deck::setMuteRegion(int i, double startSec, double endSec) {
    if (i < 0 || i >= kMaxMutes) return;
    double sr = double(sampleRate());
    muteStart_[i].store(startSec * sr);
    muteEnd_[i].store(endSec * sr);
    if (i + 1 > muteCount_.load()) muteCount_.store(i + 1);
}

bool Deck::isMutedAt(double frame) const {
    int n = muteCount_.load(std::memory_order_relaxed);
    for (int i = 0; i < n; ++i) {
        if (frame >= muteStart_[i].load(std::memory_order_relaxed) &&
            frame <= muteEnd_[i].load(std::memory_order_relaxed)) return true;
    }
    return false;
}

void Deck::advance(double& pos, double total) {
    (void)total;
    if (loopActive_.load()) {
        double lo = loopIn_.load(), hi = loopOut_.load();
        if (hi > lo + 16 && pos >= hi) pos = lo + (pos - hi);
    }
}

void Deck::render(float* out, unsigned frames, float mixGain) {
    const Track* t = current_.load();
    if (!t) { peak_.store(0.0f); return; }

    // Pending seek (from UI): apply even while paused so cue/hot cues respond.
    double req = seekTo_.exchange(-1.0);
    bool kl = keyLock_.load();
    if (req >= 0) { position_.store(req); rb_->reset(); inputEnded_ = false; needPrime_ = true; }
    if (kl != wasKeyLock_) { rb_->reset(); inputEnded_ = false; needPrime_ = true; wasKeyLock_ = kl; }

    bool playing = playing_.load();
    if (playing && !wasPlaying_) { rb_->reset(); inputEnded_ = false; needPrime_ = true; brakeFactor_ = 1.0f; slipPos_ = position_.load(); }
    wasPlaying_ = playing;
    if (!playing) { peak_.store(0.0f); return; }

    // Slip mode: keep a background timeline advancing while looping; jump back when loop exits.
    bool lp = loopActive_.load();
    if (slip_.load()) {
        if (lp && !wasLooping_) slipPos_ = position_.load();
        if (lp) slipPos_ += double(frames) * rate_.load();
        if (!lp && wasLooping_) {
            double clamped = std::clamp(slipPos_, 0.0, double(t->frames() ? t->frames() - 1 : 0));
            position_.store(clamped);
            rb_->reset();
        }
    }
    wasLooping_ = lp;

    // Vinyl brake: smooth spin-down to 0 over ~0.6 s, then pause.
    if (braking_.load()) {
        brakeFactor_ -= float(frames) / float(t->sampleRate * 0.6);
        if (brakeFactor_ <= 0.02f) {
            braking_.store(false);
            playing_.store(false);
            brakeFactor_ = 1.0f;
            peak_.store(0.0f);
            return;
        }
        latency_.store(0.0);
        renderLinear(out, frames, gain_.load() * mixGain, t);
        return;
    } else {
        brakeFactor_ = 1.0f;
    }

    const float g = gain_.load() * mixGain;
    if (kl) renderStretch(out, frames, g, t);
    else { latency_.store(0.0); renderLinear(out, frames, g, t); }
}

void Deck::renderLinear(float* out, unsigned frames, float g, const Track* t) {
    const float* s = t->samples.data();
    const double total = double(t->frames());
    const double rate = rate_.load() * double(brakeFactor_);
    double pos = position_.load();
    float peak = 0.0f;

    for (unsigned i = 0; i < frames; ++i) {
        advance(pos, total);
        if (pos >= total - 1) { playing_.store(false); pos = total - 1; break; }
        if (pos < 0) pos = 0;
        size_t i0 = size_t(pos);
        float frac = float(pos - double(i0));
        const float* a = s + i0 * 2;
        const float* b = a + 2;
        float mg = isMutedAt(pos) ? 0.0f : g;
        float l = (a[0] + (b[0] - a[0]) * frac) * mg;
        float r = (a[1] + (b[1] - a[1]) * frac) * mg;
        out[i * 2]     += l;
        out[i * 2 + 1] += r;
        peak = std::max({peak, std::fabs(l), std::fabs(r)});
        pos += rate;
    }
    position_.store(pos);
    peak_.store(peak);
}

void Deck::renderStretch(float* out, unsigned frames, float g, const Track* t) {
    const float* s = t->samples.data();
    const double total = double(t->frames());
    const double rate = rate_.load() * double(brakeFactor_);
    const double ratio = 1.0 / rate;
    const double pitch = std::pow(2.0, keyShift_.load() / 12.0);
    if (ratio != lastRatio_) { rb_->setTimeRatio(ratio); lastRatio_ = ratio; }
    if (pitch != lastPitch_) { rb_->setPitchScale(pitch); lastPitch_ = pitch; }

    if (needPrime_) {
        needPrime_ = false;
        size_t pad = rb_->getPreferredStartPad();
        discard_ = rb_->getStartDelay();
        while (pad > 0) {
            size_t chunk = std::min(pad, kMaxChunk);
            std::fill_n(inL_.data(), chunk, 0.0f);
            std::fill_n(inR_.data(), chunk, 0.0f);
            const float* in[2] = { inL_.data(), inR_.data() };
            rb_->process(in, chunk, false);
            pad -= chunk;
        }
    }

    double pos = position_.load();
    float peak = 0.0f;
    unsigned produced = 0;
    int guard = 0;

    while (produced < frames && guard++ < 64) {
        int avail = rb_->available();
        if (avail > 0) {
            if (discard_ > 0) {
                size_t drop = std::min<size_t>({size_t(avail), discard_, kMaxChunk});
                float* o[2] = { outL_.data(), outR_.data() };
                discard_ -= rb_->retrieve(o, drop);
                continue;
            }
            size_t n = std::min<size_t>({size_t(avail), size_t(frames - produced), kMaxChunk});
            float* o[2] = { outL_.data(), outR_.data() };
            n = rb_->retrieve(o, n);
            for (size_t k = 0; k < n; ++k) {
                float l = outL_[k] * g, r = outR_[k] * g;
                out[(produced + k) * 2]     += l;
                out[(produced + k) * 2 + 1] += r;
                peak = std::max({peak, std::fabs(l), std::fabs(r)});
            }
            produced += unsigned(n);
            continue;
        }
        if (inputEnded_) { playing_.store(false); break; }

        size_t need = std::clamp<size_t>(rb_->getSamplesRequired(), 1, kMaxChunk);
        for (size_t k = 0; k < need; ++k) {
            advance(pos, total);
            if (pos >= total - 1) { inL_[k] = inR_[k] = 0.f; inputEnded_ = true; continue; }
            size_t i0 = size_t(pos);
            bool muted = isMutedAt(pos);
            inL_[k] = muted ? 0.f : s[i0 * 2];
            inR_[k] = muted ? 0.f : s[i0 * 2 + 1];
            pos += 1.0;
        }
        const float* in[2] = { inL_.data(), inR_.data() };
        rb_->process(in, need, false);
    }
    position_.store(pos);
    latency_.store(double(rb_->getLatency()) * rate);
    peak_.store(peak);
}

} // namespace fdj
