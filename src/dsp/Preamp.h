#pragma once

#include "Ao28Circuit.h"
#include "Oversampler.h"

namespace hammond::dsp {

// AO-28 preamplifier and swell: the circuit model, oversampled, scaled so a
// small signal at 1 kHz has the same gain at every drive setting with the pedal
// fully down.
struct Ao28Preamp {
    Ao28Circuit circuit{};
    PolyphaseOversampler oversampler{};
    Biquad out_dc_block{};

    // Plain swell filters, used only while the preamp itself is switched off.
    Biquad swell_low_shelf{};
    Biquad swell_mid_dip{};
    Biquad swell_high_shelf{};

    double fs_{48000.0};
    double gain_{1.0}; // circuit volts per volt in, 1 kHz small signal

    void prepare(double fs) noexcept {
        fs_ = fs;
        swell_low_shelf.set_low_shelf(fs, 190.0, 5.2);
        swell_mid_dip.set_peaking(fs, 680.0, 0.9, -1.6);
        swell_high_shelf.set_high_shelf(fs, 2950.0, 3.2);
        out_dc_block.set_highpass(fs, 10.0, 0.707);
        const double prepared_rate = std::min(fs * 2.0, kMaxCircuitRate);
        circuit.prepare(prepared_rate);
        gain_ = small_signal_gain(circuit, prepared_rate);
        circuit.reset();
        reset();
    }

    void reset() noexcept {
        swell_low_shelf.reset();
        swell_mid_dip.reset();
        swell_high_shelf.reset();
        oversampler.reset();
        circuit.reset();
        out_dc_block.reset();
    }

    [[nodiscard]] static double small_signal_gain(Ao28Circuit& c, double rate) noexcept {
        constexpr double kVolts = 1.0e-4;
        const int settle = static_cast<int>(rate * 0.1);
        const int measure = static_cast<int>(rate * 0.02); // 20 cycles
        double re = 0.0, im = 0.0;
        for (int n = 0; n < settle + measure; ++n) {
            const double phase = kTwoPi * 1000.0 * n / rate;
            const double y = c.step(kVolts * std::sin(phase));
            if (n >= settle) {
                re += y * std::sin(phase);
                im += y * std::cos(phase);
            }
        }
        return 2.0 * std::hypot(re, im) / (measure * kVolts);
    }

    // Swell without the valves. contour: 0 = plain volume pedal, 1 = loudness.
    [[nodiscard]] double process_swell(double x, double expr, double contour) noexcept {
        const double e = std::clamp(expr, 0.0, 1.0);
        const double plain = x * e;
        if (contour <= 0.0) return plain;
        const double contoured = swell_high_shelf.process(
            swell_mid_dip.process(swell_low_shelf.process(x)));
        const double blend = 0.68 * (1.0 - e);
        const double shaped = x * (1.0 - blend) + contoured * blend;
        const double swell_gain = (0.035 + 0.965 * (0.62 * e * e + 0.38 * e)) * fade_floor(e);
        return plain + contour * (shaped * swell_gain - plain);
    }

    // The full preamp. With contour the pedal moves the circuit's swell
    // capacitors; without it the pedal is a plain gain ahead of a fully open
    // circuit.
    [[nodiscard]] double process_preamp(double x, double expr, double contour, double drive,
                                        OversamplingFactor os) noexcept {
        const double e = std::clamp(expr, 0.0, 1.0);
        const double c = std::clamp(contour, 0.0, 1.0);
        const double volts_per_unit = 0.01 * std::pow(10.0, 1.2 * std::clamp(drive, 0.0, 1.0));
        // As in the Leslie amp, the circuit never needs to run much above
        // 192 kHz, so high host rates use less oversampling.
        while (os != OversamplingFactor::X1 &&
               fs_ * (os == OversamplingFactor::X4 ? 4.0 : 2.0) > kMaxCircuitRate) {
            os = os == OversamplingFactor::X4 ? OversamplingFactor::X2 : OversamplingFactor::X1;
        }
        const double multiple = os == OversamplingFactor::X4 ? 4.0
                              : os == OversamplingFactor::X2 ? 2.0 : 1.0;
        circuit.set_rate(fs_ * multiple);
        circuit.set_expression(1.0 - c * (1.0 - e));
        const double in = x * (c * 1.0 + (1.0 - c) * e) * volts_per_unit;
        const double y = oversampler.process(in, os, [&](double s) noexcept {
            return circuit.step(s);
        });
        // A closed pedal is silent: fade over the last 1% of travel.
        const double mute = 1.0 - c * (1.0 - fade_floor(e));
        const double out = out_dc_block.process(y) * mute * kStageGain / (gain_ * volts_per_unit);
        // Solver rounding leaves about 1e-10 at rest; report it as silence.
        return std::fabs(out) < kSilence ? 0.0 : out;
    }

private:
    static constexpr double kMaxCircuitRate = 200000.0;
    static constexpr double kSilence = 1.0e-7;
    // Small-signal gain of the whole stage. The Leslie amp after it is voiced
    // for the level the earlier preamp model delivered.
    static constexpr double kStageGain = 2.6;
    static double fade_floor(double e) noexcept { return std::min(e * 100.0, 1.0); }
};

} // namespace hammond::dsp
