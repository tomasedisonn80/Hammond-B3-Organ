#pragma once

// The scanner's capacitive pickup: the rotor plate shares charge with every
// stator plate it faces, so its voltage is the capacitance-weighted mean of the
// line taps, held down by the rotor's own stray capacitance.
//
// Plate sizes and capacitances are from D. J. Brown, "Hammond Vibrato Scanner
// Capacitance Measurements" (2011): sixteen stators, each 20.6 of their 22.5
// degrees wide, 24.5 pF when engaged, 1.33 pF to each neighbour, 7 pF rotor
// stray. The corner rounding stands for edge fringing and is an estimate.
// Against an ideal linear crossfade this lets the neighbouring taps bleed in
// and ripples the level by about 0.1 dB as each plate goes by (110 Hz).

#include "OrganVariation.h"
#include "hammond/ScannerRotor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace hammond::dsp {

class ScannerPickup {
public:
    static constexpr double kPlatePicofarads = 24.5;
    static constexpr double kNeighbourPicofarads = 1.33;
    static constexpr double kStrayPicofarads = 7.0;
    static constexpr double kPlateWidth = 20.6 / 22.5; // of the stator pitch
    static constexpr double kFringe = 0.06;            // of the stator pitch

    // Builds the stator wiring from the rotor's terminal maps and sets the
    // mean gain to one, so depth and level settings keep their meaning.
    [[nodiscard]] Status prepare() noexcept {
        for (std::size_t mode = 0; mode < wiring_.size(); ++mode) {
            for (std::size_t plate = 0; plate < kScannerPositionCount; ++plate) {
                ScannerRotorSelection selection{};
                const Status status = ScannerRotor::select(
                    static_cast<double>(plate) / static_cast<double>(kScannerPositionCount),
                    static_cast<ScannerMode>(mode), selection);
                if (status != Status::Ok) return status;
                wiring_[mode][plate] = selection.tap_indices[0];
            }
        }
        constexpr int steps = 256;
        double sum = 0.0;
        for (int step = 0; step < steps; ++step) {
            double total = 0.0;
            for (const double c : capacitances((step + 0.5) / steps)) total += c;
            sum += total / (total + kStrayPicofarads);
        }
        makeup_ = steps / sum;
        return Status::Ok;
    }

    // Scales each stator's capacitance by up to +-spread, fixed for one organ.
    void set_tolerance(std::uint32_t serial, double spread) noexcept {
        if (serial == serial_ && spread == spread_) return;
        serial_ = serial;
        spread_ = spread;
        for (std::size_t plate = 0; plate < plate_gain_.size(); ++plate) {
            plate_gain_[plate] = 1.0 + spread *
                component_tolerance(serial, 200U + static_cast<std::uint32_t>(plate));
        }
    }

    // Plates position-1 .. position+2, the rotor `fraction` of the way from
    // plate `position` to the next.
    [[nodiscard]] static std::array<double, 4> capacitances(double fraction) noexcept {
        return {capacitance(1.0 + fraction), capacitance(fraction),
                capacitance(1.0 - fraction), capacitance(2.0 - fraction)};
    }

    [[nodiscard]] double read(const std::array<double, kScannerTapCount>& taps,
                              ScannerMode mode,
                              const ScannerRotorSelection& at) const noexcept {
        const auto& wiring = wiring_[static_cast<std::size_t>(mode) % wiring_.size()];
        const auto c = capacitances(at.weights[1]);
        double charge = 0.0;
        double total = kStrayPicofarads;
        for (std::size_t k = 0; k < c.size(); ++k) {
            const std::size_t plate =
                (at.position_index + kScannerPositionCount - 1 + k) % kScannerPositionCount;
            const double coupled = c[k] * plate_gain_[plate];
            charge += coupled * taps[wiring[plate]];
            total += coupled;
        }
        return makeup_ * charge / total;
    }

private:
    // Capacitance to a plate `distance` pitches from the rotor's centre.
    [[nodiscard]] static double capacitance(double distance) noexcept {
        // Overlap of two equal plates, both corners of its triangle rounded.
        const double d = distance < kFringe
            ? (distance * distance + kFringe * kFringe) / (2.0 * kFringe)
            : distance;
        const double u = kPlateWidth - d;
        const double overlap = u >= kFringe ? u
            : u <= -kFringe ? 0.0
            : (u + kFringe) * (u + kFringe) / (4.0 * kFringe);
        const double engaged = overlap / (kPlateWidth - 0.5 * kFringe);
        const double t = std::max(0.0, 1.0 - std::abs(distance - 1.0));
        return kPlatePicofarads * engaged + kNeighbourPicofarads * t * t * (3.0 - 2.0 * t);
    }

    std::array<std::array<std::size_t, kScannerPositionCount>, 6> wiring_{};
    double makeup_{1.0};
    std::array<double, kScannerPositionCount> plate_gain_{
        1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    std::uint32_t serial_{0};
    double spread_{0.0};
};

} // namespace hammond::dsp
