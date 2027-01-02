#pragma once

// What one engine unit means in volts at the two electrical boundaries of the
// model. Each entry says how it is known. docs/AO28_GAIN_STRUCTURE.md has the
// measured levels.

#include <algorithm>
#include <cmath>

namespace hammond::dsp::levels {

// Volts at the V4A grid for one engine unit. A voicing choice (the AO-28 drive
// control), not a measurement: the preamp output is divided by the same factor,
// so this sets how hard the valves work and not how loud the stage is.
[[nodiscard]] inline double preamp_input_volts_per_unit(double drive) noexcept {
    return 0.01 * std::pow(10.0, 1.2 * std::clamp(drive, 0.0, 1.0));
}

// Small-signal gain of the preamp stage in engine units, 1 kHz, pedal down.
// Chosen to match the level the cabinet was voiced for.
inline constexpr double kPreampStageGain = 2.6;

// Volts across G-G (the console connector) for one engine unit into the Leslie
// amplifier. Provisional. It replaces the AO-28's T3 ratio and source
// impedance, which are not known: the connector level is not derived from the
// modelled T3 primary voltage. The top stays at 20 V, the most the oversampled
// Leslie circuit takes without audible aliasing.
inline constexpr double kConsoleMinVolts = 7.43;
inline constexpr double kConsoleMaxVolts = 20.0;
[[nodiscard]] inline double console_volts_per_unit(double drive) noexcept {
    return kConsoleMinVolts * std::pow(kConsoleMaxVolts / kConsoleMinVolts,
                                       std::clamp(drive, 0.0, 1.0));
}

// Published service check (HammondWiki "Preamp Output Level"): first four
// drawbars, one key, swell fully open, at least this much RMS across G-G. The
// source gives no key, load or meter, so it is a reference, not a calibration.
inline constexpr double kServiceCheckVoltsRms = 2.0;

} // namespace hammond::dsp::levels
