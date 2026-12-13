// Freedom DJ - GPL-3.0-or-later
#pragma once
#include <memory>
#include <string>
#include <vector>

namespace fdj {

// A fully decoded track held in RAM as interleaved stereo float at the engine sample rate.
struct Track {
    std::string path;
    std::vector<float> samples; // L,R,L,R...
    unsigned sampleRate = 48000;
    size_t frames() const { return samples.size() / 2; }
    double seconds() const { return sampleRate ? double(frames()) / sampleRate : 0.0; }
};

// Decodes WAV/MP3/FLAC (and whatever miniaudio supports). Returns nullptr on failure.
// NEVER call from the audio thread.
std::unique_ptr<Track> loadTrack(const std::string& path, unsigned targetSampleRate);

} // namespace fdj
