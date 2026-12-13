// Freedom DJ - GPL-3.0-or-later
// Phase 0 smoke test: lists outputs and plays a 440 Hz tone for 3 seconds.
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>

#include "engine/audio_device.h"

int main() {
    fdj::AudioDevice dev;
    std::cout << "Output devices:\n";
    for (auto& d : dev.listOutputs())
        std::cout << "  " << (d.isDefault ? "* " : "  ") << d.name << "\n";

    double phase = 0.0;
    const double twoPi = 6.283185307179586;
    double inc = twoPi * 440.0 / 48000.0;

    bool ok = dev.start(48000, 256, [&](float* out, unsigned frames, unsigned ch) {
        for (unsigned i = 0; i < frames; ++i) {
            float s = 0.2f * static_cast<float>(std::sin(phase));
            phase += inc;
            if (phase > twoPi) phase -= twoPi;
            for (unsigned c = 0; c < ch; ++c) out[i * ch + c] = s;
        }
    });
    if (!ok) { std::cerr << "Failed to start audio device\n"; return 1; }
    std::cout << "Playing 440 Hz @ " << dev.sampleRate() << " Hz for 3 s...\n";
    std::this_thread::sleep_for(std::chrono::seconds(3));
    return 0;
}
