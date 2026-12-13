// Freedom DJ - GPL-3.0-or-later
#pragma once
#include <vector>

#include "engine/track.h"

namespace fdj {

struct WaveformBin { float min, max; };

struct Analysis {
    double bpm = 0.0;            // 0 = not detected
    double firstBeatSec = 0.0;   // time of a beat (phase anchor, first beat in track)
    double confidence = 0.0;     // 0..1 rough
    std::vector<WaveformBin> waveform; // overview, fixed number of bins across the whole track

    // Time (seconds) of the n-th beat on the grid.
    double beatTime(long n) const { return bpm > 0 ? firstBeatSec + n * 60.0 / bpm : 0.0; }
};

// Offline analysis; run on a worker thread, never the audio thread.
Analysis analyzeTrack(const Track& track, int waveformBins = 1024);

} // namespace fdj
