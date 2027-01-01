#pragma once

// Manual resistance wires, busbars and matching transformer.
//
// Each key contact joins a generator terminal to a drawbar busbar through a
// resistance wire. The busbar sits on a tap of the matching transformer whose
// turns ratio is the drawbar gain. With source impedance Zs per wheel, tap
// ratio n_b and transformer load Z referred to the full tap:
//
//   wheel terminal  V_t = E_t / (1 + Zs * sum(g on wheel t))
//   core            e   = sum(n_b * g * V_t) / (1/Z + sum(n_b^2 * g))
//
// where g = 1/R of the wire. A drawbar pushed right in grounds its busbar, so
// its contacts still load the wheel. Results are normalised to one isolated
// contact, which keeps the drawbar steps exact.
//
// The wire values (10..100 ohms, 100 on the bottom 16' octave, lower values on
// the first three drawbars of the top octave) follow published descriptions.
// Their exact layout, Zs, Z and the level exponent are estimates, not measured.

#include <cmath>
#include <cstddef>

namespace hammond::busbar {

inline constexpr double kMaxSourceOhms = 5.0; // Zs at tap loading 100 %
inline constexpr double kMaxLoadOhms = 1.2;   // Z at tap loading 100 %
// Winding resistance of one tap at loading 100 % (full-turns tap). Drawbars set
// to the same position share a tap, so they compress one another.
inline constexpr double kMaxTapOhms = 0.3;


// tone is the one-based wheel the contact is wired to.
[[nodiscard]] constexpr double wire_ohms(std::size_t drawbar, std::size_t key,
                                         std::size_t tone) noexcept {
    if (drawbar == 0 && key < 12) return 100.0;
    if (drawbar < 3 && key >= 49) return 10.0;
    if (tone <= 24) return 50.0;
    if (tone <= 36) return 34.0;
    if (tone <= 60) return 24.0;
    if (tone <= 72) return 15.0;
    return 10.0;
}

// Level of an isolated contact relative to a 24 ohm wire. The generator
// calibration offsets most of the wire's drop; this is the remainder.
[[nodiscard]] inline double taper_level(double ohms) noexcept {
    return std::sqrt(std::sqrt(24.0 / ohms));
}

} // namespace hammond::busbar
