// Freedom DJ - GPL-3.0-or-later
// BPM / beat-grid / waveform analysis. Original implementation:
//  1. mono energy envelope -> half-wave rectified log-energy difference (onset strength)
//  2. autocorrelation for a tempo candidate (60-200 BPM, folded into 75-180)
//  3. joint fine search of (bpm, phase) by scoring an impulse comb against the onset curve
#include "analysis/analyzer.h"

#include <algorithm>
#include <cmath>

namespace fdj {

namespace {

constexpr int kHop = 256;
constexpr int kWin = 512;

std::vector<float> onsetCurve(const Track& t) {
    const size_t frames = t.frames();
    const size_t n = frames > kWin ? (frames - kWin) / kHop : 0;
    std::vector<float> env(n);
    const float* s = t.samples.data();
    for (size_t i = 0; i < n; ++i) {
        double e = 0;
        const float* p = s + i * kHop * 2;
        for (int k = 0; k < kWin; ++k) { float m = 0.5f * (p[2*k] + p[2*k+1]); e += m * m; }
        env[i] = float(std::log10(1.0 + 1000.0 * e / kWin));
    }
    std::vector<float> o(n, 0.f);
    for (size_t i = 1; i < n; ++i) o[i] = std::max(0.f, env[i] - env[i-1]);
    return o;
}

inline float interp(const std::vector<float>& o, double x) {
    if (x < 0 || x >= double(o.size() - 1)) return 0.f;
    size_t i = size_t(x);
    float f = float(x - double(i));
    return o[i] + (o[i+1] - o[i]) * f;
}

// Comb score: mean onset strength at beat positions for given period/phase (hop units).
double combScore(const std::vector<float>& o, double period, double phase) {
    double sum = 0; int cnt = 0;
    for (double x = phase; x < double(o.size() - 1); x += period) { sum += interp(o, x); ++cnt; }
    return cnt ? sum / cnt : 0.0;
}

} // namespace

Analysis analyzeTrack(const Track& t, int bins) {
    Analysis a;

    // ---- Waveform overview ----
    const size_t frames = t.frames();
    if (frames == 0) return a;
    a.waveform.resize(bins);
    for (int b = 0; b < bins; ++b) {
        size_t f0 = frames * b / bins, f1 = std::max(f0 + 1, frames * (b + 1) / bins);
        float mn = 1.f, mx = -1.f;
        for (size_t f = f0; f < f1 && f < frames; ++f) {
            float m = 0.5f * (t.samples[f*2] + t.samples[f*2+1]);
            mn = std::min(mn, m); mx = std::max(mx, m);
        }
        a.waveform[b] = {mn, mx};
    }

    // ---- Tempo ----
    std::vector<float> o = onsetCurve(t);
    if (o.size() < 400) return a;                       // < ~2 s
    const double hopSec = double(kHop) / t.sampleRate;

    // Remove local mean so autocorrelation reflects periodicity not loudness.
    {
        std::vector<float> tmp(o.size());
        const int w = 64;
        for (size_t i = 0; i < o.size(); ++i) {
            size_t lo = i > size_t(w) ? i - w : 0, hi = std::min(o.size(), i + w + 1);
            double m = 0; for (size_t k = lo; k < hi; ++k) m += o[k];
            tmp[i] = std::max(0.f, o[i] - float(m / double(hi - lo)));
        }
        o.swap(tmp);
    }

    const int minLag = int(60.0 / 200.0 / hopSec), maxLag = int(60.0 / 60.0 / hopSec);
    std::vector<double> ac(maxLag + 2, 0.0);
    for (int lag = minLag; lag <= maxLag + 1; ++lag) {
        double s = 0; for (size_t i = lag; i < o.size(); ++i) s += double(o[i]) * o[i - lag];
        ac[lag] = s / double(o.size() - lag);
    }
    // Pick the best lag, with mild preference for the 75-180 BPM zone.
    double bestScore = -1; int bestLag = 0;
    for (int lag = minLag; lag <= maxLag; ++lag) {
        double bpm = 60.0 / (lag * hopSec);
        double w = (bpm >= 75 && bpm <= 180) ? 1.0 : 0.75;
        double sc = ac[lag] * w;
        if (sc > bestScore && ac[lag] >= ac[lag-1] && ac[lag] >= ac[lag+1]) { bestScore = sc; bestLag = lag; }
    }
    if (!bestLag) return a;
    double bpm0 = 60.0 / (bestLag * hopSec);
    while (bpm0 < 75)  bpm0 *= 2;
    while (bpm0 > 180) bpm0 /= 2;

    // ---- Joint fine search (bpm, phase) ----
    double bestBpm = bpm0, bestPhase = 0, best = -1;
    for (double bpm = bpm0 - 1.5; bpm <= bpm0 + 1.5; bpm += 0.01) {
        double period = 60.0 / bpm / hopSec;
        for (double ph = 0; ph < period; ph += 0.25) {
            double sc = combScore(o, period, ph);
            if (sc > best) { best = sc; bestBpm = bpm; bestPhase = ph; }
        }
    }
    double mean = 0; for (float v : o) mean += v; mean /= double(o.size());
    a.bpm = std::round(bestBpm * 100.0) / 100.0;
    a.confidence = mean > 0 ? std::min(1.0, (best / mean - 1.0) / 8.0) : 0.0;

    // Onset curve rises over the window; centre of the energy rise ~ phase + half hop..window.
    double firstSec = (bestPhase + 1.0) * hopSec;
    double period = 60.0 / a.bpm;
    while (firstSec - period >= 0) firstSec -= period;   // earliest beat in the track
    a.firstBeatSec = firstSec;
    return a;
}

} // namespace fdj
