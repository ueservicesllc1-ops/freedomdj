// Freedom DJ - GPL-3.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include "engine/track.h"

namespace RubberBand { class RubberBandStretcher; }

namespace fdj {

// Deck: controls are atomics written by the UI thread, consumed by the audio thread.
class Deck {
public:
    static constexpr int kHotCues = 8;

    Deck();
    ~Deck();
    Deck(const Deck&) = delete;
    Deck& operator=(const Deck&) = delete;

    // --- UI thread ---
    void load(std::unique_ptr<Track> t);          // allocates; not RT-safe
    void play()  { braking_.store(false); playing_.store(true); }
    void pause() { braking_.store(false); playing_.store(false); }
    void togglePlay() { if (playing_.load()) pause(); else play(); }
    void brake() { if (playing_.load()) braking_.store(true); } // vinyl spin-down stop
    bool isBraking() const { return braking_.load(); }
    void setSlipMode(bool on) { slip_.store(on); }
    bool slipMode() const { return slip_.load(); }
    void setCue()  { cueFrame_.store(position_.load()); }
    void cue() { playing_.store(false); seekTo_.store(cueFrame_.load()); }
    void seekSeconds(double s);
    void setRate(double r) { rate_.store(r < 0.05 ? 0.05 : r); } // 1.0 = original tempo
    void setGain(float g)  { gain_.store(g); }
    void setKeyLock(bool on) { keyLock_.store(on); }  // Master Tempo: tempo changes without pitch change
    void setKeyShift(double semitones) { keyShift_.store(semitones); } // only with key lock

    // Beat grid (from analysis).
    void setGrid(double bpm, double firstBeatSec) { bpm_.store(bpm); firstBeat_.store(firstBeatSec); }
    double bpm() const { return bpm_.load(); }
    double firstBeatSec() const { return firstBeat_.load(); }
    // Fractional beat position in [0,1) at the audible position; <0 if no grid.
    double beatPhase() const;
    // Move playback by a (signed) number of beats (phase alignment).
    void nudgeBeats(double beats);

    // Loops (seconds). Loop wraps seamlessly in the input domain.
    void setLoopIn(double sec)  { loopIn_.store(sec * sampleRate()); }
    void setLoopOut(double sec) { loopOut_.store(sec * sampleRate()); }
    void setLoopActive(bool on) { loopActive_.store(on); }
    void loopBeats(double beats);                 // start a loop of N beats at the current beat
    bool   loopActive() const { return loopActive_.load(); }
    double loopInSeconds() const { return loopIn_.load() / sampleRate(); }
    double loopOutSeconds() const { return loopOut_.load() / sampleRate(); }
    double cueSeconds() const { return cueFrame_.load() / sampleRate(); }
    double keyShift() const { return keyShift_.load(); }

    // Track Cleaner: up to 16 non-destructive mute/censor intervals (in source frames).
    static constexpr int kMaxMutes = 16;
    void clearMuteRegions() { muteCount_.store(0); }
    void setMuteRegion(int i, double startSec, double endSec);
    // Hot cues.
    void setHotCue(int i)      { if (i >= 0 && i < kHotCues) hot_[i].store(position_.load()); }
    void clearHotCue(int i)    { if (i >= 0 && i < kHotCues) hot_[i].store(-1.0); }
    bool hasHotCue(int i) const { return i >= 0 && i < kHotCues && hot_[i].load() >= 0; }
    double hotCueSeconds(int i) const { return hasHotCue(i) ? hot_[i].load() / sampleRate() : -1.0; }
    void triggerHotCue(int i)  { if (hasHotCue(i)) { seekTo_.store(hot_[i].load()); playing_.store(true); } }

    double positionSeconds() const;               // audible position
    double durationSeconds() const;
    bool   isPlaying() const { return playing_.load(); }
    double rate() const { return rate_.load(); }
    bool   keyLock() const { return keyLock_.load(); }
    float  peakLevel() const { return peak_.load(); }
    const Track* track() const { return current_.load(); }

    // --- Audio thread: adds this deck's output * mixGain into out (interleaved stereo). ---
    void render(float* out, unsigned frames, float mixGain);

private:
    unsigned sampleRate() const { auto* t = current_.load(); return t ? t->sampleRate : 48000; }
    double audiblePos() const { return position_.load() - latency_.load(); }
    void renderLinear(float* out, unsigned frames, float g, const Track* t);
    void renderStretch(float* out, unsigned frames, float g, const Track* t);
    void advance(double& pos, double total);       // loop wrap handling

    bool isMutedAt(double frame) const;

    std::vector<std::unique_ptr<Track>> owned_;   // UI thread only; freed at shutdown
    std::atomic<const Track*> current_{nullptr};
    std::atomic<bool>   playing_{false};
    std::atomic<double> position_{0.0};           // read position in source frames (audio thread writes)
    std::atomic<double> latency_{0.0};            // stretcher latency in source frames
    std::atomic<double> seekTo_{-1.0};            // UI -> audio seek request (source frames)
    std::atomic<double> cueFrame_{0.0};
    std::atomic<double> rate_{1.0};
    std::atomic<float>  gain_{1.0f};
    std::atomic<float>  peak_{0.0f};
    std::atomic<bool>   keyLock_{false};
    std::atomic<bool>   braking_{false};
    std::atomic<bool>   slip_{false};
    float               brakeFactor_ = 1.0f;
    double              slipPos_ = 0.0;
    bool                wasLooping_ = false;
    std::atomic<double> keyShift_{0.0};
    std::atomic<double> bpm_{0.0}, firstBeat_{0.0};
    std::atomic<double> loopIn_{0.0}, loopOut_{0.0};
    std::atomic<bool>   loopActive_{false};
    std::array<std::atomic<double>, kHotCues> hot_;
    std::array<std::atomic<double>, kMaxMutes> muteStart_{}, muteEnd_{};
    std::atomic<int> muteCount_{0};

    // Audio-thread-only state.
    std::unique_ptr<RubberBand::RubberBandStretcher> rb_;
    std::vector<float> inL_, inR_, outL_, outR_;
    bool wasPlaying_ = false;
    bool wasKeyLock_ = false;
    bool inputEnded_ = false;
    bool needPrime_ = false;
    size_t discard_ = 0;
    double lastRatio_ = 1.0, lastPitch_ = 1.0;
};

} // namespace fdj
