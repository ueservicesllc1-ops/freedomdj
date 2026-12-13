// Freedom DJ - GPL-3.0-or-later
#pragma once
#include <string>
#include <vector>

#include "engine/track.h"

namespace fdj {

struct WaveformBin {
    float min = 0.f, max = 0.f;
    float rms = 0.f;             // body energy for DAW two-tone core
    float low = 0.f, mid = 0.f, high = 0.f; // 3-band frequency energy (normalized 0..1)
};

struct Analysis {
    double bpm = 0.0;            // 0 = not detected
    double firstBeatSec = 0.0;   // time of a beat (phase anchor, first beat in track)
    double confidence = 0.0;     // 0..1 rough
    std::string key;             // Musical key (e.g. "Am", "C", "F#m")
    std::string camelot;         // Camelot wheel code (e.g. "8A", "8B", "11A")
    std::vector<WaveformBin> waveform; // overview, fixed number of bins across the whole track

    // Time (seconds) of the n-th beat on the grid.
    double beatTime(long n) const { return bpm > 0 ? firstBeatSec + n * 60.0 / bpm : 0.0; }
};

// Offline analysis; run on a worker thread, never the audio thread.
Analysis analyzeTrack(const Track& track, int waveformBins = 1024);

} // namespace fdj
