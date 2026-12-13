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

    // ---- High-Resolution DAW Waveform (Peak + RMS + 3-Band Low/Mid/High energy) ----
    const size_t frames = t.frames();
    if (frames == 0) return a;
    a.waveform.resize(bins);
    // Fast 1-pole crossover filters at ~250 Hz and ~3500 Hz for 3-band DAW frequency coloring
    constexpr double kTwoPi = 6.28318530717958647692;
    const float lpAlpha = float(1.0 - std::exp(-kTwoPi * 250.0 / double(t.sampleRate)));
    const float hpAlpha = float(1.0 - std::exp(-kTwoPi * 3500.0 / double(t.sampleRate)));
    float lpState = 0.f, hpState = 0.f;

    for (int b = 0; b < bins; ++b) {
        size_t f0 = frames * size_t(b) / size_t(bins);
        size_t f1 = std::max(f0 + 1, frames * size_t(b + 1) / size_t(bins));
        float mn = 0.f, mx = 0.f;
        double sumSq = 0.0, eLow = 0.0, eMid = 0.0, eHigh = 0.0;
        size_t cnt = 0;
        for (size_t f = f0; f < f1 && f < frames; ++f) {
            float m = 0.5f * (t.samples[f * 2] + t.samples[f * 2 + 1]);
            if (m < mn) mn = m;
            if (m > mx) mx = m;
            sumSq += double(m) * m;

            lpState += lpAlpha * (m - lpState);
            hpState += hpAlpha * (m - hpState);
            float lo = lpState;
            float hi = m - hpState;
            float md = m - lo - hi;
            eLow  += double(lo) * lo;
            eMid  += double(md) * md;
            eHigh += double(hi) * hi;
            ++cnt;
        }
        float invN = cnt ? float(1.0 / double(cnt)) : 1.0f;
        float rms = std::sqrt(float(sumSq) * invN);
        float l = std::sqrt(float(eLow) * invN);
        float md = std::sqrt(float(eMid) * invN);
        float h = std::sqrt(float(eHigh) * invN);
        float tot = l + md + h + 1e-6f;
        a.waveform[b] = {mn, mx, rms, l / tot, md / tot, h / tot};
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

    // ---- Musical Key Detection (12-bin chromagram + Krumhansl-Schmuckler profiles) ----
    {
        constexpr double kTwoPi = 6.28318530717958647692;
        double chroma[12]{};
        // Sample up to 12 evenly spaced 0.25s windows across the track (downsampled 4x for speed)
        const size_t stepDown = 4;
        const double dsSr = double(t.sampleRate) / stepDown;
        const size_t winSamples = size_t(dsSr * 0.25);
        const int nSlices = 12;
        std::vector<float> buf(winSamples);

        for (int s = 0; s < nSlices; ++s) {
            size_t startF = frames * size_t(s + 1) / size_t(nSlices + 2);
            if (startF + winSamples * stepDown >= frames) break;
            for (size_t i = 0; i < winSamples; ++i) {
                size_t idx = (startF + i * stepDown) * 2;
                buf[i] = 0.5f * (t.samples[idx] + t.samples[idx + 1]);
            }
            for (int pc = 0; pc < 12; ++pc) {
                double e = 0.0;
                for (int oct = 2; oct <= 4; ++oct) {
                    int midi = (oct + 1) * 12 + pc;
                    double freq = 440.0 * std::pow(2.0, (midi - 69) / 12.0);
                    double w = kTwoPi * freq / dsSr;
                    double coeff = 2.0 * std::cos(w), s1 = 0.0, s2 = 0.0;
                    for (size_t i = 0; i < winSamples; ++i) {
                        double x = buf[i] + coeff * s1 - s2;
                        s2 = s1; s1 = x;
                    }
                    double mag2 = s1 * s1 + s2 * s2 - coeff * s1 * s2;
                    e += std::sqrt(std::max(0.0, mag2));
                }
                chroma[pc] += e;
            }
        }

        static constexpr double kMaj[12] = {6.35,2.23,3.48,2.33,4.38,4.09,2.52,5.19,2.39,3.66,2.29,2.88};
        static constexpr double kMin[12] = {6.33,2.68,3.52,5.38,2.60,3.53,2.54,4.75,3.98,2.69,3.34,3.17};
        static const char* kMajNames[12] = {"C","Db","D","Eb","E","F","F#","G","Ab","A","Bb","B"};
        static const char* kMinNames[12] = {"Cm","C#m","Dm","Ebm","Em","Fm","F#m","Gm","Abm","Am","Bbm","Bm"};
        static const char* kMajCam[12]   = {"8B","3B","10B","5B","12B","7B","2B","9B","4B","11B","6B","1B"};
        static const char* kMinCam[12]   = {"5A","12A","7A","2A","9A","4A","11A","6A","1A","8A","3A","10A"};

        double meanC = 0.0; for (double v : chroma) meanC += v; meanC /= 12.0;
        double bestCorr = -1e9; int bestKey = 0; bool bestMinor = false;
        auto score = [&](const double prof[12], int shift) {
            double meanP = 0.0; for (int i = 0; i < 12; ++i) meanP += prof[i]; meanP /= 12.0;
            double num = 0, d1 = 0, d2 = 0;
            for (int i = 0; i < 12; ++i) {
                double a0 = chroma[(i + shift) % 12] - meanC;
                double b0 = prof[i] - meanP;
                num += a0 * b0; d1 += a0 * a0; d2 += b0 * b0;
            }
            return (d1 > 0 && d2 > 0) ? num / std::sqrt(d1 * d2) : -1.0;
        };
        for (int k = 0; k < 12; ++k) {
            double sm = score(kMaj, k);
            if (sm > bestCorr) { bestCorr = sm; bestKey = k; bestMinor = false; }
            double sn = score(kMin, k);
            if (sn > bestCorr) { bestCorr = sn; bestKey = k; bestMinor = true; }
        }
        if (meanC > 1e-4) {
            a.key     = bestMinor ? kMinNames[bestKey] : kMajNames[bestKey];
            a.camelot = bestMinor ? kMinCam[bestKey]   : kMajCam[bestKey];
        }
    }
    return a;
}

} // namespace fdj
