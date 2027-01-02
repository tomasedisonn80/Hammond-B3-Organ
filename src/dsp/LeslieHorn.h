#pragma once

// The Leslie treble path: compression driver, horn and the rotating mouth's
// beam. Values are reconstructed from how such horns behave, not measured.

#include "Common.h"
#include "LeslieSpeaker.h"

namespace hammond::dsp {

// What happens between the amplifier and the horn mouth. It turns with the
// horn, so none of it depends on the rotor angle.
//
// There is deliberately no one-way throat-to-mouth delay (L/c, 1.17 ms). Only
// its difference from the woofer-to-drum-opening path would be audible, and
// that path is unmeasured. The bands now add coherently through the crossover;
// delaying the horn alone by 0.4 m would put a 4 dB hole near 500 Hz, and by
// 0.1 m a 6 dB hole at 800 Hz (tests/test_leslie_acoustics.cpp).
struct LeslieHornDriver {
    // Throat-to-mouth length (provisional estimate); a wave reflected at the
    // mouth returns after 2L/c.
    static constexpr double kHornLengthM = 0.40;
    static constexpr double kMouthReflection = 0.22;
    // Wave steepening in the throat: pressure crests travel faster, so the
    // arrival time shifts with the signal. Seconds per unit of level.
    static constexpr double kSteepeningS = 4.0e-6;
    // Keeps the horn at the loudness the presets were balanced for.
    static constexpr double kLevel = 0.91;

    Biquad horn_resonance{};
    Biquad throat{};
    Biquad break_up_dip{};
    Biquad cutoff{};
    Biquad rolloff{};
    FractionalDelay<2048> bore{};
    OnePole mouth{};
    // Below the horn's cutoff nothing loads the diaphragm, so whatever lows get
    // through the crossover swing it far and smear the highs.
    DriverExcursion excursion{};
    VoiceCoilHeat heat{};
    double previous{0.0};
    double fs_{48000.0};
    double round_trip_{112.0};
    double mouth_alpha_{0.2};

    void prepare(double fs, double rolloff_hz) noexcept {
        fs_ = fs;
        horn_resonance.set_peaking(fs, 1450.0, 2.6, 2.0);
        throat.set_peaking(fs, 2150.0, 1.15, 2.5);
        break_up_dip.set_peaking(fs, 3600.0, 3.5, -3.0);
        cutoff.set_highpass(fs, 450.0, 0.85);
        set_rolloff(rolloff_hz);
        excursion.prepare(fs, 600.0, 0.8, 0.22, 0.10);
        heat.prepare(fs, 0.8, 0.06);
        round_trip_ = 2.0 * kHornLengthM / 343.0 * fs;
        // The mouth reflects long waves and lets short ones out.
        mouth_alpha_ = 1.0 - std::exp(-kTwoPi * 1900.0 / fs);
        reset();
    }

    void set_rolloff(double hz) noexcept { rolloff.set_matched_lowpass(fs_, hz, 0.68); }

    void reset() noexcept {
        horn_resonance.reset();
        throat.reset();
        break_up_dip.reset();
        cutoff.reset();
        rolloff.reset();
        bore.reset();
        mouth.reset();
        excursion.reset();
        heat.reset();
        previous = 0.0;
    }

    [[nodiscard]] double process(double volts) noexcept {
        // The diaphragm has more room one way than the other: even harmonics.
        constexpr double kBias = 0.12;
        // The diaphragm's own mass rolls the top off before the air can distort it,
        // which also keeps the harmonics below from folding back.
        const double cone = rolloff.process(volts);
        const double force = excursion.process(cone) * heat.process(cone);
        const double driven =
            (smooth_tanh(cone * force * 0.72 + kBias) - smooth_tanh(kBias)) * 1.38;
        const double steep = driven + kSteepeningS * fs_ * driven * (driven - previous);
        previous = driven;
        const double shaped = break_up_dip.process(
            throat.process(horn_resonance.process(steep)));
        // The open end inverts the reflection back toward the throat.
        const double returned = mouth.process(bore.read(round_trip_ - 1.0), mouth_alpha_);
        const double travelling = shaped - kMouthReflection * returned;
        bore.push(flush_denormal(travelling));
        return kLevel * cutoff.process(travelling);
    }
};

// How the turning mouth sounds from one direction. The higher the frequency,
// the narrower the beam, so the three bands swell and fade differently.
struct LeslieHornBeam {
    OnePole low_split{};
    OnePole high_split{};

    void reset() noexcept {
        low_split.reset();
        high_split.reset();
    }

    // cos_off_axis is 1 when the mouth points straight at the microphone.
    [[nodiscard]] double process(double x, double cos_off_axis, double low_alpha,
                                 double high_alpha) noexcept {
        const double low = low_split.process(x, low_alpha);
        const double upper = x - low;
        const double mid = high_split.process(upper, high_alpha);
        const double high = upper - mid;
        const double front = 0.5 + 0.5 * cos_off_axis;
        const double rear = 1.0 - front;
        const double front2 = front * front;
        return low * (0.70 + 0.30 * cos_off_axis)
             + mid * (0.22 + 0.78 * front2 + 0.08 * rear * rear)
             + high * (0.07 + 0.93 * front2 * front2 + 0.06 * rear * rear);
    }
};

} // namespace hammond::dsp
