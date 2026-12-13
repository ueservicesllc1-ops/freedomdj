// Freedom DJ - GPL-3.0-or-later
// RBJ cookbook biquad, stereo, double precision (transposed direct form II).
#pragma once
#include <cmath>

namespace fdj {

struct BiquadCoeffs {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;

    static BiquadCoeffs lowShelf(double sr, double f, double dB, double S = 1.0)  { return shelf(sr, f, dB, S, false); }
    static BiquadCoeffs highShelf(double sr, double f, double dB, double S = 1.0) { return shelf(sr, f, dB, S, true); }

    static BiquadCoeffs peaking(double sr, double f, double dB, double Q) {
        double A = std::pow(10.0, dB / 40.0), w = 2 * kPi * f / sr, c = std::cos(w), al = std::sin(w) / (2 * Q);
        return norm(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    static BiquadCoeffs lowpass(double sr, double f, double Q) {
        double w = 2 * kPi * f / sr, c = std::cos(w), al = std::sin(w) / (2 * Q);
        return norm((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    static BiquadCoeffs highpass(double sr, double f, double Q) {
        double w = 2 * kPi * f / sr, c = std::cos(w), al = std::sin(w) / (2 * Q);
        return norm((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }

private:
    static constexpr double kPi = 3.14159265358979323846;
    static BiquadCoeffs shelf(double sr, double f, double dB, double S, bool high) {
        double A = std::pow(10.0, dB / 40.0), w = 2 * kPi * f / sr, c = std::cos(w), s = std::sin(w);
        double al = s / 2 * std::sqrt((A + 1 / A) * (1 / S - 1) + 2), tsA = 2 * std::sqrt(A) * al;
        if (!high)
            return norm(A * ((A + 1) - (A - 1) * c + tsA), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - tsA),
                        (A + 1) + (A - 1) * c + tsA, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - tsA);
        return norm(A * ((A + 1) + (A - 1) * c + tsA), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - tsA),
                    (A + 1) - (A - 1) * c + tsA, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - tsA);
    }
    static BiquadCoeffs norm(double b0, double b1, double b2, double a0, double a1, double a2) {
        return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
    }
};

// Stereo filter state; coefficients are passed in (shared across channels).
struct BiquadState {
    double z1[2] = {0, 0}, z2[2] = {0, 0};
    inline float process(int ch, float x, const BiquadCoeffs& c) {
        double y = c.b0 * x + z1[ch];
        z1[ch] = c.b1 * x - c.a1 * y + z2[ch];
        z2[ch] = c.b2 * x - c.a2 * y;
        return float(y);
    }
    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
};

} // namespace fdj
