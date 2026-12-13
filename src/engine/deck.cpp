// Freedom DJ - GPL-3.0-or-later
#include "engine/deck.h"

#include <algorithm>
#include <cmath>

namespace fdj {

void Deck::load(std::unique_ptr<Track> t) {
    playing_.store(false);
    position_.store(0.0);
    cueFrame_.store(0.0);
    const Track* raw = t.get();
    owned_.push_back(std::move(t));
    current_.store(raw);
}

void Deck::seekSeconds(double s) {
    const Track* t = current_.load();
    if (!t) return;
    double f = std::clamp(s * t->sampleRate, 0.0, double(t->frames() ? t->frames() - 1 : 0));
    position_.store(f);
}

double Deck::positionSeconds() const {
    const Track* t = current_.load();
    return t ? position_.load() / t->sampleRate : 0.0;
}

double Deck::durationSeconds() const {
    const Track* t = current_.load();
    return t ? t->seconds() : 0.0;
}

void Deck::render(float* out, unsigned frames, float mixGain) {
    const Track* t = current_.load();
    if (!t || !playing_.load()) { peak_.store(0.0f); return; }

    const float* s = t->samples.data();
    const double total = double(t->frames());
    const double rate = rate_.load();
    const float g = gain_.load() * mixGain;
    double pos = position_.load();
    float peak = 0.0f;

    for (unsigned i = 0; i < frames; ++i) {
        if (pos >= total - 1) { playing_.store(false); pos = total - 1; break; }
        if (pos < 0) pos = 0;
        size_t i0 = size_t(pos);
        float frac = float(pos - double(i0));
        const float* a = s + i0 * 2;
        const float* b = a + 2;
        float l = (a[0] + (b[0] - a[0]) * frac) * g;
        float r = (a[1] + (b[1] - a[1]) * frac) * g;
        out[i * 2]     += l;
        out[i * 2 + 1] += r;
        peak = std::max({peak, std::fabs(l), std::fabs(r)});
        pos += rate;
    }
    position_.store(pos);
    peak_.store(peak);
}

} // namespace fdj
