#pragma once

// Leslie amplifier, crossover, rotors and cabinet: mono in, stereo out.

#include "Smoothing.h"
#include "../dsp/LeslieAmp.h"
#include "../dsp/LeslieCabinet.h"
#include "hammond/LeslieCrossover.h"
#include "hammond/ProductionParams.h"

namespace hammond::stages {

struct LeslieStage {
    dsp::Leslie6550Amp amp{};
    dsp::Leslie6550Amp outgoing{};
    LeslieCrossover crossover{};
    dsp::LeslieCabinetAcoustics cabinet{};
    Smoothed enabled{}, model_147{}, drive{}, balance{}, distance{}, spread{};
    Fade oversampling_fade{};
    OversamplingFactor os{OversamplingFactor::X2};
    OversamplingFactor previous_os{OversamplingFactor::X2};
    OversamplingFactor requested_os{OversamplingFactor::X2};
    LeslieSpeed speed{LeslieSpeed::Slow};
    double rise{0.5};
    double fall{0.5};
    unsigned tick{0};

    [[nodiscard]] Status prepare(double fs) noexcept {
        const Status status = crossover.prepare(fs);
        if (status != Status::Ok) return status;
        reset_voicing(fs);
        return Status::Ok;
    }

    [[nodiscard]] Status reconfigure(double fs) noexcept {
        const Status status = crossover.reconfigure_sample_rate(fs);
        if (status != Status::Ok) return status;
        reset_voicing(fs);
        return Status::Ok;
    }

    void reset_voicing(double fs) noexcept {
        amp.prepare(fs);
        cabinet.prepare(fs, false);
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
        if (mix <= 0.0) return;

        double amped = amp.process(x, d, blend, os);
        if (oversampling_fade.active()) {
            const double old = outgoing.process(x, d, blend, previous_os);
            amped = old + oversampling_fade.gain() * (amped - old);
        }
        LeslieCrossoverFrame frame{};
        double treble = amped * 0.5;
        double bass = amped * 0.5;
        if (crossover.process_frame(std::clamp(amped, -32.0, 32.0), frame) == Status::Ok) {
            treble = frame.treble_volts;
            bass = frame.bass_volts;
        }
        double wet_l = 0.0;
        double wet_r = 0.0;
        cabinet.process(treble, bass, speed, rise, fall, dist, wide, bal, wet_l, wet_r);
        left = x + mix * (wet_l - x);
        right = x + mix * (wet_r - x);
    }
};

} // namespace hammond::stages
