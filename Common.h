#pragma once
// Small filter and utility building blocks shared by the effect model.
#include <algorithm>
#include <cmath>

namespace tc
{
constexpr double kPi = 3.14159265358979323846;

inline double clampd (double x, double lo, double hi) { return std::max (lo, std::min (hi, x)); }
inline double dbToGain (double db) { return std::pow (10.0, db / 20.0); }

// Audio ("log") potentiometer: about 15 % of full resistance at mid rotation.
inline double audioTaper (double x) { return (std::pow (30.0, clampd (x, 0.0, 1.0)) - 1.0) / 29.0; }

// Coefficient for y += c * (x - y)
inline double onePoleCoef (double cutoffHz, double fs) { return 1.0 - std::exp (-2.0 * kPi * cutoffHz / fs); }

struct OnePoleLP
{
    double c = 1.0, z = 0.0;
    void set (double hz, double fs) { c = onePoleCoef (std::min (hz, 0.45 * fs), fs); }
    void reset() { z = 0.0; }
    double process (double x) { z += c * (x - z); return z; }
};

struct OnePoleHP
{
    OnePoleLP lp;
    void set (double hz, double fs) { lp.set (hz, fs); }
    void reset() { lp.reset(); }
    double process (double x) { return x - lp.process (x); }
};

// RBJ biquad, transposed direct form II.
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    void reset() { z1 = z2 = 0.0; }

    double process (double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    void set (double B0, double B1, double B2, double A0, double A1, double A2)
    {
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
    }

    void lowPass (double fs, double f, double q)
    {
        const double w = 2 * kPi * std::min (f, 0.45 * fs) / fs, c = std::cos (w), al = std::sin (w) / (2 * q);
        set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }

    void highPass (double fs, double f, double q)
    {
        const double w = 2 * kPi * std::min (f, 0.45 * fs) / fs, c = std::cos (w), al = std::sin (w) / (2 * q);
        set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }

    void peak (double fs, double f, double q, double db)
    {
        const double w = 2 * kPi * std::min (f, 0.45 * fs) / fs, c = std::cos (w), al = std::sin (w) / (2 * q);
        const double A = std::pow (10.0, db / 40.0);
        set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }

    void lowShelf (double fs, double f, double db)  { shelf (fs, f, db, false); }
    void highShelf (double fs, double f, double db) { shelf (fs, f, db, true); }

private:
    void shelf (double fs, double f, double db, bool high)
    {
        const double w = 2 * kPi * std::min (f, 0.45 * fs) / fs, c = std::cos (w);
        const double A = std::pow (10.0, db / 40.0);
        const double k = 2 * std::sqrt (A) * std::sin (w) / 2 * std::sqrt (2.0);
        const double s = high ? -1.0 : 1.0;
        set (A * ((A + 1) - s * (A - 1) * c + k),
             s * 2 * A * ((A - 1) - s * (A + 1) * c),
             A * ((A + 1) - s * (A - 1) * c - k),
             (A + 1) + s * (A - 1) * c + k,
             -s * 2 * ((A - 1) + s * (A + 1) * c),
             (A + 1) + s * (A - 1) * c - k);
    }
};
} // namespace tc
