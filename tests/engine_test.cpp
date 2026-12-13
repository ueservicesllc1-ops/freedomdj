// Freedom DJ - GPL-3.0-or-later
// Offline engine tests (no audio device needed).
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <iostream>
#include <memory>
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

static std::unique_ptr<fdj::Track> synth(double seconds, std::initializer_list<std::pair<double,double>> tones) {
    auto t = std::make_unique<fdj::Track>();
    size_t n = size_t(seconds * 48000);
    t->samples.resize(n * 2);
    for (size_t i = 0; i < n; ++i) {
        double v = 0;
        for (auto& [f, a] : tones) v += a * std::sin(2 * M_PI_ * f * double(i) / 48000.0);
        t->samples[2*i] = t->samples[2*i+1] = float(v);
    }
    return t;
}

static double dbRatio(double a, double b) { return 20 * std::log10(a / b); }

static void mixerTests() {
    auto mk = [](fdj::Engine& e, int d = 0) {
        e.setCrossfader(d == 0 ? 0.0f : 1.0f); e.setMasterGain(1.0f);
        e.deck(d).load(synth(4.0, {{100, 0.15}, {1000, 0.15}, {8000, 0.15}}));
        e.deck(d).play();
    };
    double b100, b1k, b8k;
    { fdj::Engine e; mk(e); run(e, 0.3); auto o = run(e, 1.0);
      b100 = tone(o, 100, 48000); b1k = tone(o, 1000, 48000); b8k = tone(o, 8000, 48000);
      CHECK(std::fabs(dbRatio(b1k, 0.075)) < 0.5, "flat mixer passes signal at unity (1 kHz within 0.5 dB)"); }
    { fdj::Engine e; mk(e); e.strip(0).setEqKill(fdj::ChannelStrip::Low, true); run(e, 0.3); auto o = run(e, 1.0);
      CHECK(dbRatio(tone(o, 100, 48000), b100) < -30, "low kill attenuates 100 Hz by >30 dB");
      CHECK(std::fabs(dbRatio(tone(o, 1000, 48000), b1k)) < 1.5 && std::fabs(dbRatio(tone(o, 8000, 48000), b8k)) < 1.5, "low kill leaves mid/high intact"); }
    { fdj::Engine e; mk(e); e.strip(0).setEqDb(fdj::ChannelStrip::High, -12.0f); run(e, 0.3); auto o = run(e, 1.0);
      double r = dbRatio(tone(o, 8000, 48000), b8k); std::cout << "  high EQ -12 dB -> " << r << " dB\n";
      CHECK(r < -9 && r > -15, "high EQ -12 dB gives about -12 dB at 8 kHz"); }
    { fdj::Engine e; mk(e); e.strip(0).setFilter(-0.8f); run(e, 0.3); auto o = run(e, 1.0);
      CHECK(dbRatio(tone(o, 8000, 48000), b8k) < -20, "low-pass filter removes 8 kHz");
      CHECK(std::fabs(dbRatio(tone(o, 100, 48000), b100)) < 2, "low-pass filter keeps 100 Hz"); }
    { fdj::Engine e; mk(e); e.strip(0).setFilter(0.8f); run(e, 0.3); auto o = run(e, 1.0);
      CHECK(dbRatio(tone(o, 100, 48000), b100) < -20, "high-pass filter removes 100 Hz"); }
    { fdj::Engine e; mk(e); e.strip(0).setTrimDb(12.0f); run(e, 0.3); auto o = run(e, 1.0);
      float pk = 0; for (float v : o) pk = std::max(pk, std::fabs(v));
      std::cout << "  limited peak = " << pk << "\n";
      CHECK(pk <= 0.9700f, "limiter holds master peak under -0.3 dBFS"); }
    { fdj::Engine e; mk(e, 1); e.setCrossfader(0.0f); run(e, 0.3); auto o = run(e, 0.5);
      CHECK(tone(o, 1000, 48000) < 1e-4, "crossfader full A silences deck B"); }
    { fdj::Engine e; mk(e, 0); e.setCrossfader(0.5f); run(e, 0.3); auto o = run(e, 1.0);
      double r = dbRatio(tone(o, 1000, 48000), b1k); std::cout << "  xfader center = " << r << " dB\n";
      CHECK(std::fabs(r + 3.0) < 0.3, "constant-power crossfader center is -3 dB"); }
    { fdj::Engine e; mk(e); e.strip(0).setFader(0.0f); e.strip(0).setCue(true); e.setHeadphoneMix(0.0f); e.setHeadphoneGain(1.0f);
      std::vector<float> m(512), p(512);
      for (int i = 0; i < 100; ++i) e.renderBuses(m.data(), p.data(), 256);
      float pm = 0, pp = 0; for (float v : m) pm = std::max(pm, std::fabs(v)); for (float v : p) pp = std::max(pp, std::fabs(v));
      CHECK(pm < 1e-4 && pp > 0.1f, "cue (PFL) reaches headphones while master is silent"); }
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
    mixerTests();
    std::cout << (failures ? "TESTS FAILED\n" : "ALL TESTS PASSED\n");
    return failures;
}
