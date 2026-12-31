#pragma once

// Tone-generator and keying voicing: key click, pedal filters, busbar loading,
// mains hum and the pickup-bus rolloff.

#include "Smoothing.h"
#include "../dsp/Keyclick.h"
#include "hammond/ProductionParams.h"

namespace hammond::stages {

struct ConsoleStage {
    dsp::KeyclickShaper click_upper{};
    dsp::KeyclickShaper click_lower{};
    dsp::Biquad pedal_peak{};
    dsp::Biquad pedal_lp{};
    dsp::Biquad tonewheel_lp{};
    Smoothed keyclick_level{}, tap_loading{}, hum_gain{}, click_age{}, cutoff{};
    double fs_{48000.0};
    double hum_phase{0.0};
    double hum_gate_env{0.0};
    double smooth_load{0.0};
    double load_alpha{0.0}, hum_attack{0.0}, hum_release{0.0};
    unsigned tick{0};

    struct Voices {
        double upper{0.0};
        double lower{0.0};
        double pedal{0.0};
    };

    void prepare(double fs) noexcept {
        fs_ = fs;
        click_upper.prepare(fs);
        click_lower.prepare(fs);
        pedal_peak.set_peaking(fs, 115.0, 1.1, 2.2);
        pedal_peak.reset();
        pedal_lp.set_lowpass(fs, 880.0, 0.72);
        pedal_lp.reset();
        tonewheel_lp.reset();
        for (Smoothed* s : {&keyclick_level, &tap_loading, &hum_gain, &click_age, &cutoff}) {
            s->prepare(fs);
        }
        load_alpha = 1.0 - std::exp(-1.0 / (fs * 0.0075));
        hum_attack = 1.0 - std::exp(-1.0 / (fs * 0.005));
        hum_release = 1.0 - std::exp(-1.0 / (fs * 1.50));
        hum_phase = hum_gate_env = smooth_load = 0.0;
        tick = 0;
    }

    void set(const ExtendedSettings& s) noexcept {
        const bool aged = s.tonewheel_model == TonewheelModel::AgedGritty;
        const bool clean = s.tonewheel_model == TonewheelModel::RecappedClean;
        keyclick_level.target = s.keyclick_level;
        tap_loading.target = s.tap_loading;
        hum_gain.target = (aged ? 0.0028 : clean ? 0.00045 : 0.00125) * s.leakage_level;
        click_age.target = aged ? 1.24 : clean ? 0.88 : 1.04;
        cutoff.target = clean ? 8400.0 : aged ? 5100.0 : 6300.0;
    }

    void snap() noexcept {
        for (Smoothed* s : {&keyclick_level, &tap_loading, &hum_gain, &click_age, &cutoff}) {
            s->snap();
        }
        tonewheel_lp.set_lowpass(fs_, cutoff.value, 0.707);
    }

    // Per-manual key click, pedalboard voicing and drawbar loading.
    [[nodiscard]] Voices voices(Voices v, double click_u, double click_l,
                                double load) noexcept {
        const double level = keyclick_level.next();
        const double age = click_age.next();
        if (level > 0.001) {
            v.upper += click_upper.process(click_u, level, age, fs_);
            v.lower += click_lower.process(click_l, level, age, fs_);
        }
        if (v.pedal != 0.0 || pedal_lp.z1 != 0.0) {
            v.pedal = pedal_lp.process(pedal_peak.process(v.pedal));
        }
        smooth_load = dsp::flush_denormal(smooth_load + load_alpha * (load - smooth_load));
        const double comp = 1.0 / (1.0 + 0.082 * tap_loading.next() * smooth_load);
        v.upper *= comp;
        v.lower *= comp;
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
                tonewheel_lp.set_lowpass(fs_, fc, 0.707);
            }
        }
        return tonewheel_lp.process(x);
    }
};

} // namespace hammond::stages
