#pragma once

#include <cmath>

namespace hammond::busbar {

// Core flux that starts to bend the iron, as the level of a sine at 30 Hz. In
// the units of the manual bus (one isolated full drawbar is about its wheel).
inline constexpr double kFluxKneeLevel = 2.0;
inline constexpr double kCoreSaturation = 0.3;
// The most one wire can load the transformer (10 ohms, full turns). Loading is
// counted above this, so any isolated contact sounds the same at every setting.
inline constexpr double kIsolatedContactSiemens = 0.1;

// Manual matching transformer: magnetising inductance (bass corner and the
// iron's saturation, which follows flux and so only bites on low notes) and
// leakage inductance (treble corner). load is Z times the reflected siemens of
// the closed contacts beyond one: a heavier registration lowers the source impedance,
// which drops both corners.
struct MatchingTransformer {
    struct Corners { double bass{0.0}, treble{1.0}, knee{1.0}; };

    [[nodiscard]] static Corners corners(double load, double fs) noexcept {
        constexpr double two_pi = 6.283185307179586;
        const double bass_hz = 5.0 + 11.0 / (1.0 + load);
        const double treble_hz = 19000.0 / (1.0 + 0.25 * load);
        return {two_pi * bass_hz / fs, 1.0 - std::exp(-two_pi * treble_hz / fs),
                kFluxKneeLevel * bass_hz / 30.0};
    }

    [[nodiscard]] double process(double x, const Corners& c) noexcept {
        const double u = magnetising / c.knee;
        const double y = x - magnetising * (1.0 + kCoreSaturation * std::fmin(u * u, 4.0));
        magnetising += c.bass * y;
        leakage += c.treble * (y - leakage);
        if (std::fabs(magnetising) < 1.0e-12) magnetising = 0.0;
        if (std::fabs(leakage) < 1.0e-12) leakage = 0.0;
        return leakage;
    }

    double magnetising{0.0}, leakage{0.0};
};

} // namespace hammond::busbar
