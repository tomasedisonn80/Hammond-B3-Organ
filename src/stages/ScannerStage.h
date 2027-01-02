#pragma once

// Scanner vibrato and chorus. Upper and lower route independently; pedals
// always bypass. The wet path is the documentary LC line read by the scanner's
// capacitive pickup with no added voicing: chorus gets its dry component from
// the line's floating return, so the two differ only by the circuit.

#include "Smoothing.h"
#include "../dsp/ScannerPickup.h"
#include "hammond/ProductionParams.h"
#include "hammond/ScannerLineFoh.h"
#include "hammond/ScannerRotor.h"

namespace hammond::stages {

struct ScannerStage {
    ScannerLineFoh line{};
    ScannerLineFoh outgoing_line{};
    ScannerRotor rotor{};
    dsp::ScannerPickup pickup{};
    Smoothed upper_route{}, lower_route{};
    Fade mode_fade{};
    ScannerMode mode{ScannerMode::C3};
    ScannerMode previous_mode{ScannerMode::C3};
    ScannerMode requested_mode{ScannerMode::C3};
    bool line_live{false};

    // One flat recovery gain for all six settings: the inverse of the first
    // divider, so a low note on the vibrato line comes out at its dry level.
    static constexpr double kRecoveryGain = (27.0 + 68.0) / 68.0;

    // Resistance of each line coil. About 80 ohms is one owner's reading of a
    // 1960 B-3 line box, not a qualified measurement. Set before prepare().
    static constexpr double kWindingOhms = 80.0;
    double winding_ohms{kWindingOhms};

    [[nodiscard]] Status prepare(double fs) noexcept {
        const Status line_status = line.prepare(fs, winding_ohms);
        if (line_status != Status::Ok) return line_status;
        const Status rotor_status = rotor.prepare(fs);
        if (rotor_status != Status::Ok) return rotor_status;
        const Status pickup_status = pickup.prepare();
        if (pickup_status != Status::Ok) return pickup_status;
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
        upper_route.prepare(fs);
        lower_route.prepare(fs);
        mode_fade.prepare(fs);
    }

    // Drains the delay lines; the motor-driven rotor keeps its place.
    void clear_history() noexcept {
        (void)line.restore_state({});
        (void)outgoing_line.restore_state({});
        mode_fade.finish();
        line_live = false;
    }

    void set(const ExtendedSettings& s) noexcept {
        upper_route.target = s.vibrato_upper ? 1.0 : 0.0;
        lower_route.target = s.vibrato_lower ? 1.0 : 0.0;
        requested_mode = s.scanner_mode;
        // Rotor-to-stator gaps are never equal: each plate couples a little
        // differently, which repeats once per scanner revolution.
        const double worn = s.tonewheel_model == TonewheelModel::AgedGritty ? 1.6
            : s.tonewheel_model == TonewheelModel::RecappedClean ? 0.5 : 1.0;
        pickup.set_tolerance(s.organ_serial, 0.08 * s.ageing * worn);
    }

    void snap() noexcept {
        upper_route.snap();
        lower_route.snap();
        mode = previous_mode = requested_mode;
        mode_fade.finish();
    }

    // shaft_speed is the generator's main shaft, which also turns the scanner.
    [[nodiscard]] double process(double upper, double lower, double pedal,
                                 double shaft_speed = 1.0) noexcept {
        const double ru = upper_route.next();
        const double rl = lower_route.next();
        if (requested_mode != mode && !mode_fade.active()) {
            previous_mode = mode;
            mode = requested_mode;
            // The old setting keeps running on its own line while it fades out.
            outgoing_line = line;
            mode_fade.start();
        }
        if (ru == 0.0 && rl == 0.0) {
            // The rotor is motor driven and keeps turning; the unfed line
            // drains, so it restarts from rest.
            ScannerRotorFrame idle{};
            // Nothing is heard, so a new setting takes effect without a fade.
            mode = previous_mode = requested_mode;
            mode_fade.finish();
            (void)rotor.process_frame({}, mode, idle, shaft_speed);
            if (line_live) {
                (void)line.restore_state({});
                line_live = false;
            }
            return upper + lower + pedal;
        }
        line_live = true;

        ScannerReturnMode ret = ScannerReturnMode::Chorus;
        (void)scanner_mode_return(mode, ret);
        const double in = std::clamp(ru * upper + rl * lower, -8.0, 8.0);
        ScannerLineFrame line_frame{};
        if (line.process_frame(in, ret, line_frame) != Status::Ok) return upper + lower + pedal;
        ScannerRotorFrame old_frame{};
        bool have_old = false;
        std::array<double, kScannerTapCount> old_taps{};
        if (mode_fade.active()) {
            ScannerReturnMode old_ret = ScannerReturnMode::Chorus;
            (void)scanner_mode_return(previous_mode, old_ret);
            ScannerLineFrame old_line{};
            have_old = outgoing_line.process_frame(in, old_ret, old_line) == Status::Ok &&
                rotor.observe(old_line.taps_volts, previous_mode, old_frame) == Status::Ok;
            old_taps = old_line.taps_volts;
        }
        ScannerRotorFrame frame{};
        if (rotor.process_frame(line_frame.taps_volts, mode, frame, shaft_speed) != Status::Ok) {
            return upper + lower + pedal;
        }
        double tapped = pickup.read(line_frame.taps_volts, mode, frame.selection);
        if (have_old) {
            const double old = pickup.read(old_taps, previous_mode, old_frame.selection);
            tapped = old + mode_fade.gain() * (tapped - old);
        }
        return kRecoveryGain * tapped + (1.0 - ru) * upper + (1.0 - rl) * lower + pedal;
    }
};

} // namespace hammond::stages
