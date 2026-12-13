// Freedom DJ - GPL-3.0-or-later
#include "engine/engine.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace fdj {

Engine::Engine() {
    for (int i = 0; i < kDecks; ++i) {
        strips_[i].init(kSampleRate);
        fx_[i].init(kSampleRate);
        bufs_[i].assign(size_t(kMaxBlock) * 2, 0.f);
    }
    sampler_.init(kSampleRate);
    cueBuf_.assign(size_t(kMaxBlock) * 2, 0.f);
    sandboxBuf_.assign(size_t(kMaxBlock) * 2, 0.f);
    splitPhonesBuf_.assign(size_t(kMaxBlock) * 2, 0.f);
    limiter_.init(kSampleRate);
}

bool Engine::start(unsigned bufferFrames, int wasapiDeviceIdx, bool monoSplit) {
    asio_.stop();
    monoSplit_.store(monoSplit);
    return device_.start(kSampleRate, bufferFrames,
        [this](float* out, unsigned frames, unsigned channels) {
            if (channels != 2) { std::memset(out, 0, sizeof(float) * frames * channels); return; }
            if (monoSplit_.load() && frames <= kMaxBlock) {
                renderBuses(out, splitPhonesBuf_.data(), frames);
                for (unsigned i = 0; i < frames; ++i) {
                    float m = 0.5f * (out[2*i] + out[2*i+1]);
                    float p = 0.5f * (splitPhonesBuf_[2*i] + splitPhonesBuf_[2*i+1]);
                    out[2*i] = m;
                    out[2*i+1] = p;
                }
            } else {
                render(out, frames);
            }
        }, wasapiDeviceIdx);
}

bool Engine::startAsio(const std::string& driver, unsigned bufferFrames, bool monoSplit) {
    device_.stop();
    monoSplit_.store(monoSplit);
    return asio_.start(driver, kSampleRate, bufferFrames,
        [this](float* master, float* phones, unsigned frames) {
            if (monoSplit_.load() && !phones && frames <= kMaxBlock) {
                renderBuses(master, splitPhonesBuf_.data(), frames);
                for (unsigned i = 0; i < frames; ++i) {
                    float m = 0.5f * (master[2*i] + master[2*i+1]);
                    float p = 0.5f * (splitPhonesBuf_[2*i] + splitPhonesBuf_[2*i+1]);
                    master[2*i] = m;
                    master[2*i+1] = p;
                }
            } else {
                renderBuses(master, phones, frames);
            }
        });
}

void Engine::setSandbox(bool on) {
    if (on == sandbox_.load()) return;
    if (on) {
        // Pick the loudest currently playing deck to continue on the live Master output.
        int live = (crossfader_.load() <= 0.5f) ? 0 : 1;
        if (!decks_[live].isPlaying() && decks_[1 - live].isPlaying()) live = 1 - live;
        const Track* src = decks_[live].track();
        if (src) {
            auto copy = std::make_unique<Track>(*src);
            double pos = decks_[live].positionSeconds();
            double rate = decks_[live].rate();
            bool kl = decks_[live].keyLock();
            sandboxDeck_.load(std::move(copy));
            sandboxDeck_.setRate(rate);
            sandboxDeck_.setKeyLock(kl);
            sandboxDeck_.seekSeconds(pos);
            if (decks_[live].isPlaying()) sandboxDeck_.play();
        }
        sandbox_.store(true);
    } else {
        sandbox_.store(false);
        sandboxDeck_.pause();
    }
}

bool Engine::playAnnouncement(const std::string& wavPath, bool pflOnly, float volume) {
    auto t = loadTrack(wavPath, kSampleRate);
    if (!t) return false;
    annPlaying_.store(false);
    annPos_.store(0);
    annPflOnly_.store(pflOnly);
    annGain_.store(volume);
    const Track* raw = t.get();
    annOwned_.push_back(std::move(t));
    annTrack_.store(raw);
    annPlaying_.store(true);
    return true;
}

bool Engine::sync(int d) {
    Deck& me = decks_[d];
    Deck& other = decks_[1 - d];
    if (me.bpm() <= 0 || other.bpm() <= 0 || !me.track()) return false;
    me.setRate(other.bpm() * other.rate() / me.bpm());
    double delta = other.beatPhase() - me.beatPhase();
    delta -= std::floor(delta + 0.5);
    me.nudgeBeats(delta);
    return true;
}

void Engine::crossfaderGains(float& a, float& b) const {
    const float x = std::clamp(crossfader_.load(), 0.0f, 1.0f);
    switch (CrossfaderCurve(curve_.load())) {
        case CrossfaderCurve::Linear: a = 1.0f - x; b = x; break;
        case CrossfaderCurve::Cut:    a = std::clamp((1.0f - x) * 10.0f, 0.0f, 1.0f); b = std::clamp(x * 10.0f, 0.0f, 1.0f); break;
        default: a = std::cos(x * 1.5707963f); b = std::sin(x * 1.5707963f); break;
    }
}

void Engine::renderBuses(float* master, float* phones, unsigned frames) {
    unsigned done = 0;
    while (done < frames) {
        unsigned n = std::min(kMaxBlock, frames - done);
        renderChunk(master + size_t(done) * 2, phones ? phones + size_t(done) * 2 : nullptr, n);
        done += n;
    }
}

void Engine::renderChunk(float* master, float* phones, unsigned frames) {
    const bool inSandbox = sandbox_.load();
    float* mixDest = inSandbox ? sandboxBuf_.data() : master;
    std::memset(mixDest, 0, sizeof(float) * frames * 2);
    if (inSandbox) {
        std::memset(master, 0, sizeof(float) * frames * 2);
        sandboxDeck_.render(master, frames, 1.0f);
    }

    float xa, xb; crossfaderGains(xa, xb);
    const float xf[kDecks] = {xa, xb};

    bool anyCue = false;
    if (phones) std::fill(cueBuf_.begin(), cueBuf_.begin() + frames * 2, 0.f);

    for (int d = 0; d < kDecks; ++d) {
        float* b = bufs_[d].data();
        std::memset(b, 0, sizeof(float) * frames * 2);
        decks_[d].render(b, frames, 1.0f);
        strips_[d].process(b, frames);
        fx_[d].setBpm(decks_[d].bpm() * decks_[d].rate());
        fx_[d].process(b, frames);

        if (phones && strips_[d].cue()) {           // PFL: post-EQ, pre-fader
            anyCue = true;
            for (unsigned i = 0; i < frames * 2; ++i) cueBuf_[i] += b[i];
        }
        const float target = strips_[d].fader() * xf[d];
        const float g0 = lastGain_[d], step = (target - g0) / float(frames);
        float g = g0;
        for (unsigned i = 0; i < frames; ++i) {
            g += step;
            mixDest[2 * i]     += b[2 * i] * g;
            mixDest[2 * i + 1] += b[2 * i + 1] * g;
        }
        lastGain_[d] = target;
    }

    sampler_.render(mixDest, frames);

    // Announcement / ShoutOut bus
    if (annPlaying_.load()) {
        const Track* at = annTrack_.load();
        if (at) {
            size_t ap = annPos_.load();
            const size_t tot = at->frames();
            const float ag = annGain_.load();
            float* dst = (annPflOnly_.load() && phones) ? cueBuf_.data() : master;
            if (annPflOnly_.load()) anyCue = true;
            for (unsigned i = 0; i < frames; ++i) {
                if (ap >= tot) { annPlaying_.store(false); break; }
                dst[2 * i]     += at->samples[2 * ap] * ag;
                dst[2 * i + 1] += at->samples[2 * ap + 1] * ag;
                ++ap;
            }
            annPos_.store(ap);
        }
    }

    const float m = master_.load();
    for (unsigned i = 0; i < frames * 2; ++i) master[i] *= m;
    limiterGr_.store(limiter_.process(master, frames));
    recorder_.push(master, frames);
    float peak = 0.f;
    for (unsigned i = 0; i < frames * 2; ++i) peak = std::max(peak, std::fabs(master[i]));
    masterPeak_.store(peak);

    if (phones) {
        const float pg = phonesGain_.load();
        if (inSandbox) {
            // In Sandbox Mode, headphones hear the experimental sandbox mix!
            for (unsigned i = 0; i < frames * 2; ++i)
                phones[i] = std::clamp(sandboxBuf_[i] * pg, -1.f, 1.f);
        } else {
            const float mix = anyCue ? std::clamp(phonesMix_.load(), 0.f, 1.f) : 1.0f;
            for (unsigned i = 0; i < frames * 2; ++i)
                phones[i] = std::clamp((cueBuf_[i] * (1.f - mix) + master[i] * mix) * pg, -1.f, 1.f);
        }
    }
}

} // namespace fdj
