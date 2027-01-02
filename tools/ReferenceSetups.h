#pragma once
// Reference setups for judging the modeled instrument itself: no spring, room or
// EQ, limiter off, and enough headroom that nothing needs limiting. They are not
// factory presets, so preset numbers and automation are unchanged.
#include "hammond/FactoryPresets.h"
#include "hammond/Playability.h"

#include <array>

namespace hammond {

struct ReferenceSetup {
    const char* name;
    ProductionControls controls;
    double output_gain_db;
};

inline std::array<ReferenceSetup, 7> reference_setups() {
    // Start from the untouched defaults of the first preset, then strip it.
    ProductionControls base = factory_presets()[0].controls;
    base.console.expression = 1.0;
    base.console.percussion.enabled = false;
    auto& e = base.extended;
    e.scanner_mode = ScannerMode::C3;
    e.vibrato_upper = false;
    e.vibrato_lower = false;
    e.spring_reverb_enabled = false;
    e.room_reverb_enabled = false;
    e.eq_enabled = false;
    e.limiter_enabled = false;
    e.leslie_enabled = true;
    e.leslie_model = LeslieModel::Model122;
    e.leslie_speed = LeslieSpeed::Slow;
    e.leslie_amp_drive = 0.15;
    e.ao28_drive = 0.15;
    e.leslie_horn_drum_balance = 0.50;
    e.leslie_mic_distance = 0.35;
    e.leslie_mic_spread = 0.75;

    std::array<ReferenceSetup, 7> out{{{"Reference Dry AO-28", base, -2.0},
                                       {"Reference Leslie 122 Clean", base, -2.0},
                                       {"Reference Leslie 122 Driven", base, -5.0},
                                       {"Reference Leslie 147", base, -2.0},
                                       {"Reference Scanner C3", base, -2.0},
                                       {"Reference Percussion", base, -2.0},
                                       {"Reference Generator", base, -2.0}}};
    out[0].controls.extended.leslie_enabled = false;
    out[2].controls.extended.leslie_amp_drive = 0.65;
    out[3].controls.extended.leslie_model = LeslieModel::Model147;
    out[4].controls.extended.leslie_enabled = false;
    out[4].controls.extended.vibrato_upper = true;
    out[5].controls.extended.leslie_enabled = false;
    out[5].controls.console.percussion.enabled = true;
    out[6].controls.extended.leslie_enabled = false;
    out[6].controls.extended.ao28_enabled = false;
    out[6].controls.extended.keyclick_level = 0.0;
    for (auto& setup : out) setup.controls.extended.output_gain_db = setup.output_gain_db;
    return out;
}

} // namespace hammond
