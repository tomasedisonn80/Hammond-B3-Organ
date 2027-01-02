#pragma once

// Tone-generator and keying voicing: key click level, pedal filters, mains hum, motor noise,
// preamp hiss, the pickup-bus rolloff and this organ's component tolerances.

#include "Smoothing.h"
#include "../dsp/OrganVariation.h"
#include "hammond/ProductionParams.h"
#include "hammond/Types.h"

#include <array>
#include <cstdint>

namespace hammond::stages {

struct ConsoleStage {
    dsp::Biquad pedal_peak{};
    dsp::Biquad pedal_lp{};
    dsp::Biquad tonewheel_lp{};
    Smoothed keyclick_level{}, hum_gain{}, click_age{}, cutoff{};
    double fs_{48000.0};
    double hum_phase{0.0};
    double hum_gate_env{0.0};
    double hum_attack{0.0}, hum_release{0.0};
    unsigned tick{0};

    // Ageing and noise floor.
    Smoothed motor_gain{}, hiss_gain{}, pedal_drift{}, hum_second{};
    std::array<double, kToneSourceCount> wheel_gains{};
    std::uint64_t rng{1};
    double motor_phase{0.0}, motor_lp{0.0}, motor_dc{0.0}, hiss_dc{0.0};
    double motor_lp_a{0.0}, motor_hp_a{0.0}, hiss_hp_a{0.0};
    double floor_env{0.0};
    std::uint32_t floor_hold{0};
    double applied_ageing{-1.0};
    std::uint32_t applied_serial{0};

    struct Voices {
        double upper{0.0};
        double lower{0.0};
        double pedal{0.0};
    };

    void prepare(double fs) noexcept {
        fs_ = fs;
        pedal_peak.set_peaking(fs, 115.0, 1.1, 2.2);
        pedal_peak.reset();
        pedal_lp.set_lowpass(fs, 880.0, 0.72);
        pedal_lp.reset();
        tonewheel_lp.reset();
        for (Smoothed* s : {&keyclick_level, &hum_gain, &click_age, &cutoff, &motor_gain,
                            &hiss_gain, &pedal_drift, &hum_second}) {
            s->prepare(fs);
        }
        hum_attack = 1.0 - std::exp(-1.0 / (fs * 0.005));
        hum_release = 1.0 - std::exp(-1.0 / (fs * 1.50));
        hum_phase = hum_gate_env = 0.0;
        tick = 0;
        motor_lp_a = 1.0 - std::exp(-dsp::kTwoPi * 1100.0 / fs);
        motor_hp_a = 1.0 - std::exp(-dsp::kTwoPi * 180.0 / fs);
        hiss_hp_a = 1.0 - std::exp(-dsp::kTwoPi * 300.0 / fs);
        motor_phase = motor_lp = motor_dc = hiss_dc = floor_env = 0.0;
        floor_hold = 0;
        rng = std::uint64_t{0x2545F4914F6CDD1D};
    }

    void set(const ExtendedSettings& s) noexcept {
        const bool aged = s.tonewheel_model == TonewheelModel::AgedGritty;
        const bool clean = s.tonewheel_model == TonewheelModel::RecappedClean;
        keyclick_level.target = s.keyclick_level;
        hum_gain.target = (aged ? 0.0028 : clean ? 0.00045 : 0.00125) * s.leakage_level;
        click_age.target = aged ? 1.24 : clean ? 0.88 : 1.04;
        cutoff.target = clean ? 8400.0 : aged ? 5100.0 : 6300.0;

        // How far this organ's parts have drifted. The tonewheel model scales
        // it: a recapped organ sits closer to factory values.
        const double age = s.ageing * (aged ? 1.6 : clean ? 0.5 : 1.0);
        const std::uint32_t serial = s.organ_serial;
        const auto tol = [serial](std::uint32_t component) {
            return dsp::component_tolerance(serial, component);
        };
        if (age != applied_ageing || serial != applied_serial) {
            applied_ageing = age;
            applied_serial = serial;
            for (std::size_t w = 0; w < kToneSourceCount; ++w) {
                // Up to +-1.6 dB per wheel filter, and a gentle treble loss.
                const double treble = static_cast<double>(w) / (kToneSourceCount - 1);
                const double db = age * (1.6 * tol(static_cast<std::uint32_t>(w)) -
                                         1.0 * treble * treble);
                wheel_gains[w] = std::pow(10.0, db / 20.0);
            }
        }
        cutoff.target *= 1.0 + age * (0.12 * tol(101) - 0.06);
        pedal_drift.target = age * 0.18 * tol(102);
        hum_second.target = 1.0 + age * 0.6 * tol(103);

        // noise_floor 0.25 is the nominal organ; 1.0 is 4x (+12 dB).
        const double floor = 4.0 * s.noise_floor;
        const double wear = 1.0 + age * (0.8 + 0.5 * tol(104));
        hum_gain.target *= floor * (1.0 + 0.35 * age * tol(105));
        motor_gain.target = s.generator_run ? 0.00078 * floor * wear : 0.0;
        hiss_gain.target = 0.00022 * floor * wear;
    }

    void snap() noexcept {
        for (Smoothed* s : {&keyclick_level, &hum_gain, &click_age, &cutoff, &motor_gain,
                            &hiss_gain, &pedal_drift, &hum_second}) {
            s->snap();
        }
        tonewheel_lp.set_matched_lowpass(fs_, cutoff.value, 0.707);
    }

    // Per-manual key click and pedalboard voicing. The click inputs are the
    // contact chatter from the tone generator; the default level passes it as is.
    [[nodiscard]] Voices voices(Voices v, double click_u, double click_l,
                                double click_p, double& percussion) noexcept {
        const double gain = keyclick_level.next() / 0.45 * click_age.next();
        v.upper += click_u * gain;
        v.lower += click_l * gain;
        percussion += click_p * gain;
        if (v.pedal != 0.0 || pedal_lp.z1 != 0.0) {
            v.pedal = pedal_lp.process(pedal_peak.process(v.pedal)) *
                      (1.0 + pedal_drift.next());
        }
        return v;
    }

    // Mains hum, gated by organ presence so an idle track is digital silence.
    [[nodiscard]] double hum(const Voices& v) noexcept {
        const double present =
            (std::fabs(v.upper) + std::fabs(v.lower) + std::fabs(v.pedal) > 1.0e-7) ? 1.0 : 0.0;
        const double c = present > hum_gate_env ? hum_attack : hum_release;
        hum_gate_env = dsp::flush_denormal(hum_gate_env + c * (present - hum_gate_env));
        if (hum_gate_env < 1.0e-6) hum_gate_env = 0.0;
        hum_phase += 60.0 / fs_;
        if (hum_phase >= 1.0) hum_phase -= 1.0;
        const double gain = hum_gain.next();
        if (hum_gate_env <= 0.0) return 0.0;
        const double p = dsp::kTwoPi * hum_phase;
        return gain * hum_gate_env *
               // Supply ripple (120 Hz) leads the mains pickup at 60 Hz.
               (0.6 * std::sin(p) + hum_second.next() * std::sin(2.0 * p) +
                0.14 * std::sin(3.0 * p));
    }

    // Motor noise and preamp hiss. They wake with playing and stay on through
    // pauses, and a track that was never played stays silent. Added after the
    // AO-28: the swell pedal does not remove them, and noise fed into the valve
    // solver costs several percent of a core for no audible difference.
    [[nodiscard]] double hiss(const Voices& v) noexcept {
        const bool present =
            std::fabs(v.upper) + std::fabs(v.lower) + std::fabs(v.pedal) > 1.0e-7;
        const double whirr = motor_noise(present);
        const double gain = hiss_gain.next();
        if (floor_env <= 0.0 || gain == 0.0) return whirr;
        const double white = noise();
        hiss_dc += hiss_hp_a * (white - hiss_dc);
        return whirr + gain * floor_env * (white - hiss_dc);
    }

    [[nodiscard]] double noise() noexcept {
        rng ^= rng << 13U;
        rng ^= rng >> 7U;
        rng ^= rng << 17U;
        return static_cast<double>(rng >> 11U) * 0x1.0p-52 - 1.0;
    }

    // Bearing and drive-shaft noise of the 1200 rpm motor, picked up by the
    // wheels: a soft band of noise that pulses once per revolution.
    [[nodiscard]] double motor_noise(bool present) noexcept {
        if (present) floor_hold = static_cast<std::uint32_t>(fs_ * 8.0);
        const bool awake = present || floor_hold > 0;
        if (floor_hold > 0) --floor_hold;
        const double c = awake ? hum_attack : hum_release;
        floor_env += c * ((awake ? 1.0 : 0.0) - floor_env);
        if (floor_env < 1.0e-6 && !awake) floor_env = 0.0;
        const double gain = motor_gain.next();
        if (floor_env <= 0.0 || gain == 0.0) return 0.0;
        motor_phase += 20.0 / fs_;
        if (motor_phase >= 1.0) motor_phase -= 1.0;
        motor_lp = dsp::flush_denormal(motor_lp + motor_lp_a * (noise() - motor_lp));
        motor_dc = dsp::flush_denormal(motor_dc + motor_hp_a * (motor_lp - motor_dc));
        return gain * floor_env * (motor_lp - motor_dc) *
               (1.0 + 0.5 * std::sin(dsp::kTwoPi * motor_phase));
    }

    [[nodiscard]] double rolloff(double x) noexcept {
        if (cutoff.moving()) {
            const double fc = cutoff.next();
            if (++tick % kControlInterval == 0 || !cutoff.moving()) {
                tonewheel_lp.set_matched_lowpass(fs_, fc, 0.707);
            }
        }
        return tonewheel_lp.process(x);
    }
};

} // namespace hammond::stages
