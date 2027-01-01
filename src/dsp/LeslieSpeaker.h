#pragma once

// What makes the Leslie's two loudspeakers behave differently loud than soft:
// how far the moving part travels and how warm its voice coil is. Values are
// reconstructed from typical drivers, not measured.

#include "Common.h"

#include <algorithm>

namespace hammond::dsp {

// A warm voice coil has more resistance and takes less current. It heats and
// cools over seconds, so a held chord sags slightly after its attack.
struct VoiceCoilHeat {
    double heat{0.0};
    double alpha_{0.0};
    double depth_{0.0};

    void prepare(double fs, double seconds, double depth) noexcept {
        alpha_ = 1.0 - std::exp(-1.0 / (seconds * fs));
        depth_ = depth;
        reset();
    }

    void reset() noexcept { heat = 0.0; }

    // Gain left for this sample's drive.
    [[nodiscard]] double process(double volts) noexcept {
        heat = flush_denormal(heat + alpha_ * (volts * volts - heat));
        return 1.0 / (1.0 + depth_ * heat);
    }
};

// How far a cone or diaphragm travels, and the force lost as its coil leaves
// the magnet gap. The travel is set by the lows, so they modulate everything
// else the same part is playing.
struct DriverExcursion {
    Biquad travel{};
    double position{0.0}; // about 1 at the hardest playing
    double rest_{0.0};    // the coil sits slightly off centre: even harmonics
    double softness_{0.0};

    void prepare(double fs, double resonance_hz, double q, double softness,
                 double rest) noexcept {
        travel.set_lowpass(fs, resonance_hz, q);
        softness_ = softness;
        rest_ = rest;
        reset();
    }

    void reset() noexcept {
        travel.reset();
        position = 0.0;
    }

    // Returns the force factor, 1 at rest.
    [[nodiscard]] double process(double volts) noexcept {
        position = std::clamp(travel.process(volts), -1.5, 1.5);
        const double off = position + rest_;
        return 1.0 / (1.0 + softness_ * (off * off - rest_ * rest_));
    }
};

// The 15 inch bass speaker in its cabinet.
struct LeslieWoofer {
    // Cone travel in metres at position 1.
    static constexpr double kTravelM = 0.004;

    Biquad hp{};
    Biquad port{};
    Biquad body{};
    Biquad cone_lp{};
    DriverExcursion excursion{};
    VoiceCoilHeat heat{};
    // A cone radiates no steady pressure, whatever the uneven force does.
    OnePole offset{};
    double offset_alpha_{0.0016};

    void prepare(double fs) noexcept {
        hp.set_highpass(fs, 32.0, 0.707);
        port.set_peaking(fs, 85.0, 1.25, 2.3);
        body.set_peaking(fs, 215.0, 1.35, 1.9);
        cone_lp.set_lowpass(fs, 960.0, 0.707);
        excursion.prepare(fs, 55.0, 0.9, 0.35, 0.15);
        heat.prepare(fs, 1.5, 0.10);
        offset_alpha_ = 1.0 - std::exp(-kTwoPi * 12.0 / fs);
        reset();
    }

    void reset() noexcept {
        hp.reset();
        port.reset();
        body.reset();
        cone_lp.reset();
        excursion.reset();
        heat.reset();
        offset.reset();
    }

    // Metres toward the front; it shortens the path to the microphones.
    [[nodiscard]] double travel_m() const noexcept { return kTravelM * excursion.position; }

    [[nodiscard]] double process(double volts) noexcept {
        const double clean = hp.process(volts);
        const double force = excursion.process(clean) * heat.process(clean);
        const double sound = cone_lp.process(body.process(port.process(clean))) * force;
        const double out = smooth_tanh(sound * 0.68) * 1.46;
        return out - offset.process(out, offset_alpha_);
    }
};

} // namespace hammond::dsp
