// Freedom DJ - GPL-3.0-or-later
#pragma once
#include <atomic>
#include <memory>
#include <vector>

#include "engine/track.h"

namespace fdj {

// Deck: controls are atomics written by the UI thread, read by the audio thread.
class Deck {
public:
    // --- UI thread ---
    void load(std::unique_ptr<Track> t);          // allocates; not RT-safe
    void play()  { playing_.store(true); }
    void pause() { playing_.store(false); }
    void togglePlay() { playing_.store(!playing_.load()); }
    void setCue()  { cueFrame_.store(position_.load()); }
    // CDJ-style cue: if playing, jump to cue and pause; if paused, jump to cue.
    void cue() { playing_.store(false); position_.store(cueFrame_.load()); }
    void seekSeconds(double s);
    void setRate(double r) { rate_.store(r); }    // 1.0 = original speed (pitch follows; Master Tempo in Phase 3)
    void setGain(float g)  { gain_.store(g); }

    double positionSeconds() const;
    double durationSeconds() const;
    bool   isPlaying() const { return playing_.load(); }
    double rate() const { return rate_.load(); }
    float  peakLevel() const { return peak_.load(); }
    const Track* track() const { return current_.load(); }

    // --- Audio thread: adds this deck's output * mixGain into out (interleaved stereo). ---
    void render(float* out, unsigned frames, float mixGain);

private:
    std::vector<std::unique_ptr<Track>> owned_;  // UI thread only; tracks freed at shutdown (Phase 1)
    std::atomic<const Track*> current_{nullptr};
    std::atomic<bool>   playing_{false};
    std::atomic<double> position_{0.0};          // in frames
    std::atomic<double> cueFrame_{0.0};
    std::atomic<double> rate_{1.0};
    std::atomic<float>  gain_{1.0f};
    std::atomic<float>  peak_{0.0f};
};

} // namespace fdj
