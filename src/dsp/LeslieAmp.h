#pragma once

#include "LeslieCircuit.h"
#include "Oversampler.h"

namespace hammond::dsp {

// Leslie 122 / 147 power amplifier and crossover: the circuit model,
// oversampled. At zero drive a small signal has a fixed gain. While the model is being switched both circuits run and crossfade.
struct LeslieAmp {
    struct Bands {
        double treble{0.0}, bass{0.0};
    };

    std::array<LeslieCircuit, 2> circuit{}; // 122, 147
    std::array<bool, 2> running{};
    std::array<PolyphaseOversampler, 2> treble_os{};
    std::array<PolyphaseOversampler, 2> bass_os{};
    std::array<double, 2> gain{1.0, 1.0}; // secondary volts per input volt, 1 kHz
    double fs_{48000.0};

    void prepare(double fs) noexcept {
        fs_ = fs;
        for (std::size_t m = 0; m < 2U; ++m) {
            circuit[m].prepare(m == 1U, fs < 88200.0 ? fs * 2.0 : fs);
        }
        gain = nominal_gains();
        reset();
    }

    // The gain at 1 kHz is a property of each circuit, so measure it once.
    [[nodiscard]] static const std::array<double, 2>& nominal_gains() noexcept {
        static const std::array<double, 2> gains = [] {
            constexpr double kRate = 96000.0;
            std::array<double, 2> g{};
            for (std::size_t m = 0; m < 2U; ++m) {
                LeslieCircuit c;
                c.prepare(m == 1U, kRate);
                g[m] = small_signal_gain(c, kRate);
            }
            return g;
        }();
        return gains;
    }

    void reset() noexcept {
        for (std::size_t m = 0; m < 2U; ++m) {
            circuit[m].reset();
            treble_os[m].reset();
            bass_os[m].reset();
            running[m] = false;
        }
    }

    [[nodiscard]] static double small_signal_gain(LeslieCircuit& c, double rate) noexcept {
        constexpr double kVolts = 1.0e-2;
        const int settle = static_cast<int>(rate * 0.2);
        const int measure = static_cast<int>(rate * 0.02); // 20 cycles
        double re = 0.0, im = 0.0;
        for (int n = 0; n < settle + measure; ++n) {
            const double phase = kTwoPi * 1000.0 * n / rate;
            const double y = c.step(kVolts * std::sin(phase)).secondary;
            if (n >= settle) {
                re += y * std::sin(phase);
                im += y * std::cos(phase);
            }
        }
        return std::copysign(2.0 * std::hypot(re, im) / (measure * kVolts), re);
    }

    // drive 0..1 sets the volts at the console connector for a full-scale input.
    // The output stays scaled to the level the cabinet expects.
    [[nodiscard]] Bands process(double x, double drive, double blend_147,
                                OversamplingFactor os) noexcept {
        const double knob = std::clamp(drive, 0.0, 1.0);
        const double volts_per_unit = console_volts_per_unit(knob);
        const double loudness = std::pow(10.0, 1.3 * knob);
        os = circuit_oversampling(fs_, os);
        const double multiple = os == OversamplingFactor::X4 ? 4.0
                              : os == OversamplingFactor::X2 ? 2.0 : 1.0;
        const double in = std::clamp(x, -32.0, 32.0) * volts_per_unit;
        Bands out{};
        for (std::size_t m = 0; m < 2U; ++m) {
            const double weight = m == 1U ? blend_147 : 1.0 - blend_147;
            if (weight <= 0.0) {
                running[m] = false;
                continue;
            }
            if (!running[m]) {
                circuit[m].reset();
                treble_os[m].reset();
                bass_os[m].reset();
                running[m] = true;
            }
            circuit[m].set_rate(fs_ * multiple);
            // The circuit runs once; its two outputs are decimated separately.
            std::array<double, 4> bass{};
            std::size_t n = 0;
            const double treble = treble_os[m].process(in, os, [&](double s) noexcept {
                const auto y = circuit[m].step(s);
                bass[n++] = y.bass;
                return y.treble;
            });
            n = 0;
            const double low = bass_os[m].process(0.0, os, [&](double) noexcept {
                return bass[n++];
            });
            // Turning the drive up is only partly made up, so it also gets louder.
            const double level =
                kStageGain[m] * weight * std::pow(loudness, 0.4) / (gain[m] * volts_per_unit);
            out.treble += clean(treble * level);
            out.bass += clean(low * level);
        }
        return out;
    }

    // Published B-3 service check: first four drawbars, one key, swell fully
    // open, reads at least 2 V RMS across G-G (HammondWiki "Preamp Output
    // Level"). The preamp here delivers 0.107 units RMS there. At the default
    // drive 0.3 one unit is 10 V, about 1.1 V for that check: 12 dB more than
    // before, still short of the published figure. The top stays at 20 V,
    // the most the oversampled circuit takes without audible aliasing.
    [[nodiscard]] static double console_volts_per_unit(double drive) noexcept {
        constexpr double kMin = 7.43, kMax = 20.0;
        return kMin * std::pow(kMax / kMin, drive);
    }

private:
    // Small-signal gain of the stage; the cabinet is voiced for this level.
    static constexpr std::array<double, 2> kStageGain{1.35, 1.6};
    // Solver rounding leaves a tiny residue at rest; report it as silence.
    static double clean(double y) noexcept { return std::fabs(y) < 1.0e-7 ? 0.0 : y; }
};

} // namespace hammond::dsp
