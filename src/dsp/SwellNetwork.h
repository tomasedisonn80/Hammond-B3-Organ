#pragma once

#include "Common.h"

namespace hammond::dsp {

// The AO-28 expression control, as drawn on the B-3 preamplifier schematic
// (theatreorgans.com b3pre-a). One rotor, on the V4B grid, faces two stators. LOUD takes the signal directly after C16. SOFT takes it through C18 ||
// R30 and C20 || R32, with R31 + C19 and R33 + C21 shunting to ground and R34
// as the leak. That network scoops the middle of the band by about 17 dB more
// than the bass and top, so the organ keeps its body with the pedal back.
namespace swell {

// The schematic marks the control "60 pF/sec". Three sections in parallel is an
// assumption: it keeps V4B's gain into C22 close to what the output stage is
// voiced for.
inline constexpr double kStatorFarads = 180e-12;
inline constexpr double kStrayFarads = 0.5e-12; // left coupled at an end stop
inline constexpr double kC18 = 220e-12;
inline constexpr double kC20 = 220e-12;
inline constexpr double kC19 = 2.2e-9;
inline constexpr double kC21 = 1e-9;
inline constexpr double kR30 = 1.8e6;
inline constexpr double kR32 = 1.8e6;
inline constexpr double kR31 = 68e3;
inline constexpr double kR33 = 68e3;
inline constexpr double kR34 = 15e6;

// Share of the rotor meshed with LOUD at pedal position u (0 back, 1 down). The
// plate shape is not on the schematic; this one makes the mid band rise about
// evenly in dB: -33, -21, -11, -5, 0 dB at quarter steps.
[[nodiscard]] inline double loud_share(double u) noexcept {
    u = std::clamp(u, 0.0, 1.0);
    return u * u;
}
[[nodiscard]] inline double loud_farads(double u) noexcept {
    return kStrayFarads + kStatorFarads * loud_share(u);
}
[[nodiscard]] inline double soft_farads(double u) noexcept {
    return kStrayFarads + kStatorFarads * (1.0 - loud_share(u));
}

// The same network driven by an ideal source into a virtual ground, for when
// the valves are switched off. Gain is one at full pedal.
class Network {
public:
    void prepare(double sample_rate) noexcept {
        k_ = 2.0 * sample_rate;
        reset();
    }
    void reset() noexcept {
        c18_ = c20_ = c19_ = c21_ = soft_ = {};
    }

    [[nodiscard]] double step(double in, double u) noexcept {
        const double cs = soft_farads(u);
        const double g18 = k_ * kC18, g20 = k_ * kC20, gs = k_ * cs;
        const double d19 = 1.0 + k_ * kC19 * kR31, d21 = 1.0 + k_ * kC21 * kR33;
        const double g19 = k_ * kC19 / d19, g21 = k_ * kC21 / d21;
        const double h18 = k_ * c18_.charge + c18_.current;
        const double h20 = k_ * c20_.charge + c20_.current;
        const double h19 = (k_ * c19_.charge + c19_.current) / d19;
        const double h21 = (k_ * c21_.charge + c21_.current) / d21;
        const double hs = k_ * soft_.charge + soft_.current;

        const double a11 = 1.0 / kR30 + g18 + 1.0 / kR32 + g20 + g19;
        const double a12 = -(1.0 / kR32 + g20);
        const double a22 = 1.0 / kR32 + g20 + g21 + 1.0 / kR34 + gs;
        const double b1 = (1.0 / kR30 + g18) * in - h18 + h20 + h19;
        const double b2 = -h20 + h21 + hs;
        const double det = a11 * a22 - a12 * a12;
        const double n1 = (b1 * a22 - a12 * b2) / det;
        const double n2 = (a11 * b2 - a12 * b1) / det;

        keep(c18_, kC18, in - n1, h18);
        keep(c20_, kC20, n1 - n2, h20);
        const double i19 = g19 * n1 - h19, i21 = g21 * n2 - h21;
        c19_ = {kC19 * (n1 - kR31 * i19), i19};
        c21_ = {kC21 * (n2 - kR33 * i21), i21};
        keep(soft_, cs, n2, hs);
        return (loud_farads(u) * in + cs * n2) / (kStrayFarads + kStatorFarads);
    }

private:
    struct Cap {
        double charge{0.0}, current{0.0};
    };
    void keep(Cap& c, double farads, double volts, double history) const noexcept {
        c.charge = farads * volts;
        c.current = k_ * c.charge - history;
    }
    double k_{96000.0};
    Cap c18_{}, c20_{}, c19_{}, c21_{}, soft_{};
};

} // namespace swell
} // namespace hammond::dsp
