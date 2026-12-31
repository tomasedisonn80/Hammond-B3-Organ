#pragma once

// Scanner vibrato and chorus. Upper and lower route independently; pedals
// always bypass.

#include "Smoothing.h"
#include "hammond/ProductionParams.h"
#include "hammond/ScannerLineFoh.h"
#include "hammond/ScannerRotor.h"

namespace hammond::stages {

struct ScannerStage {
    ScannerLineFoh line{};
    ScannerLineFoh outgoing_line{};
    ScannerRotor rotor{};
    dsp::Biquad voice{};
    Smoothed upper_route{}, lower_route{}, direct_gain{}, wet_gain{};
    Fade mode_fade{};
    ScannerMode mode{ScannerMode::C3};
    ScannerMode previous_mode{ScannerMode::C3};
    ScannerMode requested_mode{ScannerMode::C3};

    [[nodiscard]] Status prepare(double fs) noexcept {
        const Status line_status = line.prepare(fs);
        if (line_status != Status::Ok) return line_status;
        const Status rotor_status = rotor.prepare(fs);
        if (rotor_status != Status::Ok) return rotor_status;
        reset_voicing(fs);
        return Status::Ok;
    }

    // A stopped rate change keeps the line and rotor histories.
    [[nodiscard]] Status reconfigure(double fs) noexcept {
        const Status line_status = line.reconfigure_sample_rate(fs);
        if (line_status != Status::Ok) return line_status;
        const Status rotor_status = rotor.reconfigure_sample_rate(fs);
        if (rotor_status != Status::Ok) return rotor_status;
        reset_voicing(fs);
        return Status::Ok;
    }

    void reset_voicing(double fs) noexcept {
        voice.set_peaking(fs, 1280.0, 0.85, 1.6);
        voice.reset();
        for (Smoothed* s : {&upper_route, &lower_route, &direct_gain, &wet_gain}) s->prepare(fs);
        mode_fade.prepare(fs);
    }

    void set(const ExtendedSettings& s) noexcept {
        upper_route.target = s.vibrato_upper ? 1.0 : 0.0;
        lower_route.target = s.vibrato_lower ? 1.0 : 0.0;
        requested_mode = s.scanner_mode;
        ScannerReturnMode ret = ScannerReturnMode::Chorus;
        (void)scanner_mode_return(requested_mode, ret);
        const bool chorus = ret == ScannerReturnMode::Chorus;
        // Chorus mixes dry with the scanned return; vibrato is the return alone.
        direct_gain.target = chorus ? 0.44 : 0.0;
        wet_gain.target = chorus ? 0.92 : 1.75;
    }

    void snap() noexcept {
        for (Smoothed* s : {&upper_route, &lower_route, &direct_gain, &wet_gain}) s->snap();
        mode = previous_mode = requested_mode;
        mode_fade.finish();
    }

    [[nodiscard]] double process(double upper, double lower, double pedal) noexcept {
        const double ru = upper_route.next();
        const double rl = lower_route.next();
        const double direct = direct_gain.next();
        const double wet_level = wet_gain.next();
        if (requested_mode != mode && !mode_fade.active()) {
            previous_mode = mode;
            mode = requested_mode;
            // The old setting keeps running on its own line while it fades out.
            outgoing_line = line;
            mode_fade.start();
        }
        if (ru == 0.0 && rl == 0.0) return upper + lower + pedal;

        ScannerReturnMode ret = ScannerReturnMode::Chorus;
        (void)scanner_mode_return(mode, ret);
        const double in = std::clamp(ru * upper + rl * lower, -8.0, 8.0);
        ScannerLineFrame line_frame{};
        if (line.process_frame(in, ret, line_frame) != Status::Ok) return upper + lower + pedal;
        ScannerRotorFrame old_frame{};
        bool have_old = false;
        if (mode_fade.active()) {
            ScannerReturnMode old_ret = ScannerReturnMode::Chorus;
            (void)scanner_mode_return(previous_mode, old_ret);
            ScannerLineFrame old_line{};
            have_old = outgoing_line.process_frame(in, old_ret, old_line) == Status::Ok &&
                rotor.observe(old_line.taps_volts, previous_mode, old_frame) == Status::Ok;
        }
        ScannerRotorFrame frame{};
        if (rotor.process_frame(line_frame.taps_volts, mode, frame) != Status::Ok) {
            return upper + lower + pedal;
        }
        double tapped = frame.output_volts;
        if (have_old) {
            tapped = old_frame.output_volts +
                     mode_fade.gain() * (tapped - old_frame.output_volts);
        }
        const double wet = voice.process(tapped);
        return direct * in + wet_level * wet + (1.0 - ru) * upper + (1.0 - rl) * lower + pedal;
    }
};

} // namespace hammond::stages
