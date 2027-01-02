#pragma once

// Leslie amplifier, crossover, rotors and cabinet: mono in, stereo out.

#include "Smoothing.h"
#include "../dsp/LeslieAmp.h"
#include "../dsp/LeslieCabinet.h"
#include "hammond/ProductionParams.h"

namespace hammond::stages {

struct LeslieStage {
    dsp::LeslieAmp amp{};
    dsp::LeslieAmp outgoing{};
    dsp::LeslieCabinetAcoustics cabinet{};
    Smoothed enabled{}, model_147{}, drive{}, balance{}, distance{}, spread{};
    Fade oversampling_fade{};
    // The 147's brighter horn voicing. It is not part of the amplifier circuit,
    // which tools/leslie_spice.py checks on its own.
    dsp::Biquad presence_147{};
    dsp::Biquad air_147{};
    OversamplingFactor os{OversamplingFactor::X2};
    OversamplingFactor previous_os{OversamplingFactor::X2};
    OversamplingFactor requested_os{OversamplingFactor::X2};
    LeslieSpeed speed{LeslieSpeed::Slow};
    double rise{0.5};
    double fall{0.5};
    unsigned tick{0};
    bool running{false};

    [[nodiscard]] Status prepare(double fs) noexcept {
        reset_voicing(fs);
        return Status::Ok;
    }

    [[nodiscard]] Status reconfigure(double fs) noexcept { return prepare(fs); }

    void reset_voicing(double fs) noexcept {
        amp.prepare(fs);
        cabinet.prepare(fs, false);
        presence_147.set_peaking(fs, 2500.0, 0.95, 2.8);
        air_147.set_peaking(fs, 4700.0, 1.1, 1.6);
        presence_147.reset();
        air_147.reset();
        for (Smoothed* s : {&enabled, &model_147, &drive, &balance, &distance, &spread}) {
            s->prepare(fs);
        }
        // The cabinet delays start from silence, so the Leslie fades in gently.
        enabled.prepare(fs, 0.050);
        // Mic moves bend pitch through the delay lines, so they glide slower.
        distance.prepare(fs, 0.050);
        spread.prepare(fs, 0.050);
        oversampling_fade.prepare(fs);
        tick = 0;
        running = false;
    }

    void set(const ExtendedSettings& s) noexcept {
        enabled.target = s.leslie_enabled ? 1.0 : 0.0;
        model_147.target = s.leslie_model == LeslieModel::Model147 ? 1.0 : 0.0;
        drive.target = s.leslie_amp_drive;
        balance.target = s.leslie_horn_drum_balance;
        distance.target = s.leslie_mic_distance;
        spread.target = s.leslie_mic_spread;
        requested_os = s.oversampling;
        speed = s.leslie_speed;
        rise = s.leslie_rise_time;
        fall = s.leslie_fall_time;
    }

    void snap() noexcept {
        for (Smoothed* s : {&enabled, &model_147, &drive, &balance, &distance, &spread}) s->snap();
        os = previous_os = requested_os;
        oversampling_fade.finish();
        cabinet.update_model(model_147.value);
        cabinet.snap_speed(speed);
    }

    void process(double x, double& left, double& right) noexcept {
        left = right = x;
        const double mix = enabled.next();
        const bool model_moving = model_147.moving();
        const double blend = model_147.next();
        if (model_moving && (++tick % kControlInterval == 0 || !model_147.moving())) {
            cabinet.update_model(blend);
        }
        const double d = drive.next();
        const double bal = balance.next();
        const double dist = distance.next();
        const double wide = spread.next();
        if (requested_os != os && !oversampling_fade.active()) {
            outgoing = amp;
            previous_os = os;
            os = requested_os;
            oversampling_fade.start();
        }
        if (mix <= 0.0) {
            // Switched off: empty the cabinet so no old sound comes back later.
            if (running) {
                const double horn = cabinet.horn_angle;
                const double drum = cabinet.drum_angle;
                amp.reset();
                cabinet.reset();
                cabinet.horn_angle = horn;
                cabinet.drum_angle = drum;
                cabinet.snap_speed(speed);
                presence_147.reset();
                air_147.reset();
                running = false;
            }
            return;
        }
        running = true;

        auto bands = amp.process(x, d, blend, os);
        if (oversampling_fade.active()) {
            const auto old = outgoing.process(x, d, blend, previous_os);
            const double g = oversampling_fade.gain();
            bands.treble = old.treble + g * (bands.treble - old.treble);
            bands.bass = old.bass + g * (bands.bass - old.bass);
        }
        const double voiced = air_147.process(presence_147.process(bands.treble));
        bands.treble += blend * (voiced - bands.treble);
        double wet_l = 0.0;
        double wet_r = 0.0;
        cabinet.process(bands.treble, bands.bass, speed, rise, fall, dist, wide, bal, wet_l, wet_r);
        left = x + mix * (wet_l - x);
        right = x + mix * (wet_r - x);
    }
};

} // namespace hammond::stages
