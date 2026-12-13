// Freedom DJ - GPL-3.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <vector>

#include "dsp/channel_strip.h"
#include "dsp/limiter.h"
#include "fx/fx_rack.h"
#include "engine/audio_device.h"
#include "engine/asio_device.h"
#include "engine/deck.h"
#include "engine/recorder.h"
#include "engine/sampler.h"

namespace fdj {

enum class CrossfaderCurve { ConstantPower, Linear, Cut };

class Engine {
public:
    static constexpr unsigned kSampleRate = 48000;
    static constexpr int kDecks = 2;
    static constexpr unsigned kMaxBlock = 4096;

    Engine();

    bool start(unsigned bufferFrames = 256, int wasapiDeviceIdx = -1, bool monoSplit = false);
    // ASIO: master on outputs 1-2, headphone cue on outputs 3-4 when available. bufferFrames 0 = driver preferred.
    bool startAsio(const std::string& driver, unsigned bufferFrames = 0, bool monoSplit = false);
    std::vector<DeviceInfo> listWasapiOutputs() { return device_.listOutputs(); }
    std::string activeWasapiName() const { return device_.activeDeviceName(); }
    const AsioInfo& asioInfo() const { return asio_.info(); }
    void stop() { device_.stop(); asio_.stop(); }

    Deck& deck(int i) { return decks_[i]; }
    ChannelStrip& strip(int i) { return strips_[i]; }
    FxRack& fx(int i) { return fx_[i]; }
    Sampler& sampler() { return sampler_; }
    SessionRecorder& recorder() { return recorder_; }

    void setCrossfader(float x) { crossfader_.store(x); }   // 0 = deck A, 1 = deck B
    void setCrossfaderCurve(CrossfaderCurve c) { curve_.store(int(c)); }
    void setMasterGain(float g) { master_.store(g); }
    void setHeadphoneGain(float g) { phonesGain_.store(g); }
    void setHeadphoneMix(float m) { phonesMix_.store(m); }  // 0 = cue only, 1 = master only
    float masterPeak() const { return masterPeak_.load(); }
    float limiterReduction() const { return limiterGr_.load(); }

    // Sandbox Mode: freezes live Master playback into a dedicated hidden sandbox deck while
    // main decks route to Headphones (PFL) so the DJ can test the next mix privately.
    void setSandbox(bool on);
    bool isSandbox() const { return sandbox_.load(); }
    double sandboxPositionSeconds() const { return sandboxDeck_.positionSeconds(); }
    double sandboxDurationSeconds() const { return sandboxDeck_.durationSeconds(); }

    // ShoutOut / File Info Preview Player (plays on Master or PFL).
    bool playAnnouncement(const std::string& wavPath, bool pflOnly, float volume);
    void stopAnnouncement() { annPlaying_.store(false); }
    bool isAnnouncementPlaying() const { return annPlaying_.load(); }
    double announcementPositionSeconds() const { return double(annPos_.load()) / kSampleRate; }
    double announcementDurationSeconds() const { auto* t = annTrack_.load(); return t ? t->seconds() : 0.0; }
    void seekAnnouncementSeconds(double s) {
        auto* t = annTrack_.load();
        if (!t) return;
        size_t f = s <= 0 ? 0 : size_t(s * kSampleRate);
        if (f < t->frames()) annPos_.store(f);
    }

    // Match deck `d` to the other deck: tempo + beat phase. False if a deck lacks a beat grid.
    bool sync(int d);

    // Audio-thread entry points (public so they can be tested offline).
    void render(float* master, unsigned frames) { renderBuses(master, nullptr, frames); }
    // phones may be null. Both interleaved stereo.
    void renderBuses(float* master, float* phones, unsigned frames);

private:
    void renderChunk(float* master, float* phones, unsigned frames);
    void crossfaderGains(float& a, float& b) const;

    AudioDevice device_;
    AsioDevice asio_;
    std::array<Deck, kDecks> decks_;
    Deck sandboxDeck_;
    std::array<ChannelStrip, kDecks> strips_;
    std::array<FxRack, kDecks> fx_;
    Sampler sampler_;
    SessionRecorder recorder_;
    Limiter limiter_;
    std::array<std::vector<float>, kDecks> bufs_;
    std::vector<float> cueBuf_, sandboxBuf_;
    std::array<float, kDecks> lastGain_{{0.f, 0.f}};

    // Announcement / ShoutOut playback state
    std::vector<std::unique_ptr<Track>> annOwned_;
    std::atomic<const Track*> annTrack_{nullptr};
    std::atomic<size_t> annPos_{0};
    std::atomic<bool> annPlaying_{false}, annPflOnly_{false};
    std::atomic<float> annGain_{0.9f};

    std::atomic<bool>  sandbox_{false};

    std::atomic<float> crossfader_{0.5f};
    std::atomic<int>   curve_{int(CrossfaderCurve::ConstantPower)};
    std::atomic<float> master_{0.8f};
    std::atomic<float> phonesGain_{0.8f}, phonesMix_{0.5f};
    std::atomic<float> masterPeak_{0.0f}, limiterGr_{1.0f};
    std::atomic<bool>  monoSplit_{false}; // Stereo-to-Mono splitter: L = Master mono, R = Headphones mono
    std::vector<float> splitPhonesBuf_;
};

} // namespace fdj
