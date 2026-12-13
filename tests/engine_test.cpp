// Freedom DJ - GPL-3.0-or-later
// Offline engine tests (no audio device needed).
#include <cmath>
#include <iostream>
#include <vector>

#include "analysis/analyzer.h"
#include "engine/engine.h"

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { ++failures; std::cout << "FAIL: " << msg << "\n"; } else std::cout << "ok:   " << msg << "\n"; } while (0)

static constexpr double M_PI_ = 3.14159265358979323846;
// Goertzel magnitude of `freq` in mono-mixed interleaved stereo.
static double tone(const std::vector<float>& x, double freq, double sr) {
    double w = 2 * M_PI_ * freq / sr, c = 2 * std::cos(w), s1 = 0, s2 = 0;
    size_t n = x.size() / 2;
    for (size_t i = 0; i < n; ++i) { double s = 0.5 * (x[2*i] + x[2*i+1]) + c * s1 - s2; s2 = s1; s1 = s; }
    return std::sqrt(s1*s1 + s2*s2 - c*s1*s2) / double(n);
}

static std::vector<float> run(fdj::Engine& e, double seconds) {
    std::vector<float> all;
    std::vector<float> blk(256 * 2);
    for (int i = 0; i < int(seconds * 48000 / 256); ++i) {
        e.render(blk.data(), 256);
        all.insert(all.end(), blk.begin(), blk.end());
    }
    return all;
}

static void loadAnalyze(fdj::Engine& e, int d, const char* path) {
    auto t = fdj::loadTrack(path, 48000);
    auto an = fdj::analyzeTrack(*t);
    e.deck(d).load(std::move(t));
    e.deck(d).setGrid(an.bpm, an.firstBeatSec);
}

int main() {
    const char* f120 = "d:/freedomdj/tests/data/test120.wav";
    const char* f128 = "d:/freedomdj/tests/data/test128.wav";

    { // Master Tempo: speed up 25% without changing pitch of the 330 Hz component.
        fdj::Engine e; e.setCrossfader(0.0f); e.setMasterGain(1.0f);
        loadAnalyze(e, 0, f120);
        e.deck(0).setKeyLock(true); e.deck(0).setRate(1.25); e.deck(0).play();
        run(e, 0.5); // warm-up
        auto out = run(e, 2.0);
        double a330 = tone(out, 330.0, 48000), a412 = tone(out, 412.5, 48000);
        std::cout << "  330Hz=" << a330 << " 412.5Hz=" << a412 << " pos=" << e.deck(0).positionSeconds() << "\n";
        CHECK(a330 > a412 * 5, "keylock keeps pitch at 330 Hz when tempo +25%");
        CHECK(e.deck(0).positionSeconds() > 2.9 && e.deck(0).positionSeconds() < 3.4, "keylock position advances ~1.25x");
    }
    { // Without keylock the pitch follows speed.
        fdj::Engine e; e.setCrossfader(0.0f); e.setMasterGain(1.0f);
        loadAnalyze(e, 0, f120);
        e.deck(0).setRate(1.25); e.deck(0).play();
        auto out = run(e, 2.0);
        CHECK(tone(out, 412.5, 48000) > tone(out, 330.0, 48000) * 5, "no keylock: pitch rises to 412.5 Hz");
    }
    { // Loop: 2 beats at 120 BPM = 1 s; after 3 s position must stay inside the loop.
        fdj::Engine e; e.setCrossfader(0.0f);
        loadAnalyze(e, 0, f120);
        e.deck(0).seekSeconds(2.0); run(e, 0.05);
        e.deck(0).loopBeats(2); e.deck(0).play();
        run(e, 3.0);
        double p = e.deck(0).positionSeconds();
        CHECK(p >= 1.9 && p <= 3.1, "loop keeps playback within 2 beats");
    }
    { // Hot cue.
        fdj::Engine e; e.setCrossfader(0.0f);
        loadAnalyze(e, 0, f120);
        e.deck(0).seekSeconds(3.0); run(e, 0.05);
        e.deck(0).setHotCue(2);
        e.deck(0).seekSeconds(6.0); run(e, 0.05);
        e.deck(0).triggerHotCue(2); run(e, 0.05);
        CHECK(std::fabs(e.deck(0).positionSeconds() - 3.0) < 0.1, "hot cue returns to stored position");
    }
    { // Sync: B (128) matched to A (120) -> rate 0.9375 and aligned phase.
        fdj::Engine e;
        loadAnalyze(e, 0, f120); loadAnalyze(e, 1, f128);
        e.deck(0).seekSeconds(1.3); e.deck(1).seekSeconds(5.0); run(e, 0.05);
        CHECK(e.sync(1), "sync accepted");
        run(e, 0.05);
        CHECK(std::fabs(e.deck(1).rate() - 120.0 / 128.0) < 0.002, "sync sets tempo ratio 120/128");
        double d = e.deck(0).beatPhase() - e.deck(1).beatPhase();
        d -= std::floor(d + 0.5);
        std::cout << "  phase error (beats) = " << d << "\n";
        CHECK(std::fabs(d) < 0.03, "sync aligns beat phase (<3% of a beat)");
    }
    std::cout << (failures ? "TESTS FAILED\n" : "ALL TESTS PASSED\n");
    return failures;
}
