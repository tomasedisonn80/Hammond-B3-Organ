#pragma once

// Tone-generator and keying voicing: key click level, pedal filters, mains hum and the pickup-bus rolloff.

#include "Smoothing.h"
#include "hammond/ProductionParams.h"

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
        for (Smoothed* s : {&keyclick_level, &hum_gain, &click_age, &cutoff}) {
            s->prepare(fs);
        }
        hum_attack = 1.0 - std::exp(-1.0 / (fs * 0.005));
        hum_release = 1.0 - std::exp(-1.0 / (fs * 1.50));
        hum_phase = hum_gate_env = 0.0;
        tick = 0;
    }

    void set(const ExtendedSettings& s) noexcept {
        const bool aged = s.tonewheel_model == TonewheelModel::AgedGritty;
        const bool clean = s.tonewheel_model == TonewheelModel::RecappedClean;
        keyclick_level.target = s.keyclick_level;
        hum_gain.target = (aged ? 0.0028 : clean ? 0.00045 : 0.00125) * s.leakage_level;
        click_age.target = aged ? 1.24 : clean ? 0.88 : 1.04;
        cutoff.target = clean ? 8400.0 : aged ? 5100.0 : 6300.0;
    }

    void snap() noexcept {
        for (Smoothed* s : {&keyclick_level, &hum_gain, &click_age, &cutoff}) {
            s->snap();
        }
        tonewheel_lp.set_matched_lowpass(fs_, cutoff.value, 0.707);
    }

    // Per-manual key click and pedalboard voicing. The click inputs are the
    // contact chatter from the tone generator; the default level passes it as is.
    [[nodiscard]] Voices voices(Voices v, double click_u, double click_l) noexcept {
        const double gain = keyclick_level.next() / 0.45 * click_age.next();
        v.upper += click_u * gain;
        v.lower += click_l * gain;
        if (v.pedal != 0.0 || pedal_lp.z1 != 0.0) {
            v.pedal = pedal_lp.process(pedal_peak.process(v.pedal));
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
               (0.6 * std::sin(p) + std::sin(2.0 * p) + 0.14 * std::sin(3.0 * p));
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
