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

    // The swell alone, used only while the preamp itself is switched off.
    swell::Network swell_network{};

    double fs_{48000.0};
    double gain_{1.0}; // circuit volts per volt in, 1 kHz small signal

    void prepare(double fs) noexcept {
        fs_ = fs;
        swell_network.prepare(fs);
        out_dc_block.set_highpass(fs, 10.0, 0.707);
        const double rate = fs < 88200.0 ? fs * 2.0 : fs;
        circuit.prepare(rate);
        gain_ = small_signal_gain(circuit, rate);
        circuit.reset();
        reset();
    }

    void reset() noexcept {
        swell_network.reset();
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

    // Swell without the valves. contour: 0 = plain volume pedal, 1 = the
    // AO-28 pedal.
    [[nodiscard]] double process_swell(double x, double expr, double contour) noexcept {
        const double e = std::clamp(expr, 0.0, 1.0);
        const double plain = x * e;
        const double pedal = swell_network.step(x, e); // keeps its history current
        return contour <= 0.0 ? plain : plain + contour * (pedal - plain);
    }

    // The full preamp. With contour the pedal moves the circuit's swell
    // capacitors; without it the pedal is a plain gain ahead of a fully open
    // circuit.
    [[nodiscard]] double process_preamp(double x, double expr, double contour, double drive,
                                        OversamplingFactor os) noexcept {
        const double e = std::clamp(expr, 0.0, 1.0);
        const double c = std::clamp(contour, 0.0, 1.0);
        const double volts_per_unit = 0.01 * std::pow(10.0, 1.2 * std::clamp(drive, 0.0, 1.0));
        os = circuit_oversampling(fs_, os);
        const double multiple = os == OversamplingFactor::X4 ? 4.0
                              : os == OversamplingFactor::X2 ? 2.0 : 1.0;
        circuit.set_rate(fs_ * multiple);
        circuit.set_expression(1.0 - c * (1.0 - e));
        const double in = x * (c * 1.0 + (1.0 - c) * e) * volts_per_unit;
        const double y = oversampler.process(in, os, [&](double s) noexcept {
            return circuit.step(s);
        });
        // With the contour the closed pedal is quiet but audible, as on the
        // console.
        const double out = out_dc_block.process(y) * kStageGain / (gain_ * volts_per_unit);
        // Solver rounding leaves about 1e-10 at rest; report it as silence.
        return std::fabs(out) < kSilence ? 0.0 : out;
    }

private:
    static constexpr double kSilence = 1.0e-7;
    // Small-signal gain of the whole stage. The Leslie amp after it is voiced
    // for the level the earlier preamp model delivered.
    static constexpr double kStageGain = 2.6;

};

} // namespace hammond::dsp
