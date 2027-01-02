#pragma once

#include "hammond/GeneratorCalibration.h"
#include "hammond/Profile.h"

#include <array>
#include <cstdint>

namespace hammond {

enum class TonewheelVoicing : std::uint8_t {
    Vintage1958 = 0,
    RecappedClean = 1,
    AgedGritty = 2,
};

// ideal-shared-sine-v1: 91 normalized, unmeasured sine sources. Frequencies and
// amplitudes come only from the supplied profile; there is no tuning fallback.
// All state is value-owned. Prepare and inspect only while stopped or on the
// processing thread; this class does not provide a concurrent snapshot protocol.
class TonewheelBank {
public:
    // A successful prepare starts a new seeded source field. Failure preserves
    // all previous state. See the agent-13 note for the exact seed convention.
    // Each computed frequency/sample_rate increment must be in [2^-53, 0.5)
    // turns/sample or preparation returns InvalidProfile. The lower bound
    // guarantees phase progress, not frequency accuracy near that bound.
    // See docs/NUMERICAL_BOUNDS.md for this binary64 numerical support contract.
    [[nodiscard]] Status prepare(const RuntimeProfile& profile, double sample_rate,
                                 std::uint64_t seed) noexcept;

    // Stopped or same-processing-thread lifecycle operation; advances no time.
    // Preserve every current source phase/sample/amplitude/frequency and replace
    // only the increments after validating all 91 at the new supported rate.
    // Unprepared -> NotPrepared; unsupported rate -> InvalidSpec; any increment
    // outside [2^-53, 0.5) -> InvalidProfile. Failure preserves all state and
    // future output. The same rate is an exact no-op, not a new preparation.
    [[nodiscard]] Status reconfigure_sample_rate(double sample_rate) noexcept;

    // Emit each current-phase sample, then advance every source exactly once.
    // No key/control API exists: callers must process silent/disconnected frames
    // as well. An unprepared bank fills output with zeros and advances nothing.
    void process_frame(std::array<double, kToneSourceCount>& output) noexcept;

    // Runs at gear_frequency_hz(), not at the profile's equal-tempered pitches.
    // Physical vintage Hammond B-3 tonewheel emission on the same 91 shared
    // free-running phases: complex pedal wheel tooth profiles (wheels 1-12),
    // subtle pickup coil harmonics (13-48), Nyquist-safe bandlimiting, wax-cap
    // calibration taper, and authentic 91-wheel mechanical bin crosstalk matrix.
    // Also returns ambient generator-bin hash sum in *ambient_hash (optional).
    void process_frame_physical(std::array<double, kToneSourceCount>& output,
                                TonewheelVoicing voicing,
                                double leakage_level,
                                double* ambient_hash = nullptr) noexcept;

    // Advances one frame without producing samples, for a generator that is not
    // being heard. Physical follows the motor and gearing, as
    // process_frame_physical does; otherwise as process_frame does.
    void advance_frame(bool physical) noexcept;
    // Replace built-in level, harmonics and runout with calibrated values; null
    // returns to the built-in model. Copies what it needs and does not allocate.
    // Same threading rule as prepare, which also discards the calibration.
    // Leakage edges are not applied here; see Engine::set_source_leakage.
    [[nodiscard]] Status set_calibration(const GeneratorCalibration* calibration) noexcept;

    // The generator's motor switch (on after prepare). Off lets the drive coast
    // down; on spins it up again and pulls it into step with the mains. Set
    // before the first physical frame, it takes effect with no transient. Only
    // process_frame_physical follows the motor.
    void set_motor_running(bool running) noexcept;

    // Main shaft speed relative to synchronous, including flutter.
    [[nodiscard]] double motor_speed() const noexcept { return speed_; }

    // Shaft speed times wheel teeth of the 60 Hz B-3 generator, for wheel
    // index 0..90 (wheel number minus one). Zero for any other index.
    [[nodiscard]] static double gear_frequency_hz(std::size_t index) noexcept;

    // Reports the phase of the next sample, in [0,1) turns. Invalid IDs and an
    // unprepared bank return false without changing destination.
    [[nodiscard]] bool phase_turns(ToneId id, double& destination) const noexcept;

    [[nodiscard]] bool prepared() const noexcept { return prepared_; }
    // Installed samples/second, or zero before the first successful prepare.
    [[nodiscard]] double sample_rate() const noexcept { return sample_rate_; }

private:
    struct SourceState {
        double frequency_hz{0.0};
        double peak_amplitude{0.0};
        double phase_turns{0.0};
        double increment_turns{0.0};
        double sample{0.0};
        double wheel_variance{0.0}; // Deterministic per-wheel vintage calibration offset in [-1, 1]
        double geared_increment_turns{0.0};
    };
    using Wheels = std::array<double, kToneSourceCount>;

    // Pickup harmonics and level of each wheel, fixed for one voicing.
    void build_voicing(TonewheelVoicing voicing) noexcept;

    std::array<SourceState, kToneSourceCount> sources_{};
    // The quadrature oscillators, one array per term so the loops vectorize.
    Wheels sin_val_{};
    Wheels cos_val_{};
    Wheels sin_inc_{};  // rotation by geared_increment_turns
    Wheels cos_inc_{};
    Wheels h2_{}, h3_{}, h5_{}, h7_{};
    Wheels level_{};
    // Quadrature (cosine) parts of harmonics 2 and 3 behind the LC filters.
    Wheels q2_{}, q3_{};
    std::array<WheelCalibration, kToneSourceCount> calibration_{};
    // Sine and cosine coefficients of calibrated harmonics 2..8.
    std::array<std::array<double, 2 * kCalibrationHarmonics>, kToneSourceCount> cal_terms_{};
    bool has_calibrated_harmonics_{false};
    Wheels filter_below_{}, filter_above_{};  // coupling from neighbouring filter coils
    Wheels send_{};  // capacitive coupling weight of each wheel into the others
    // Wheel runout: eccentric mounting modulates each wheel once per shaft turn.
    Wheels rot_sin_{}, rot_cos_{};
    Wheels rot_step_sin_{}, rot_step_cos_{};
    Wheels am_depth_{}, pm_depth_{};
    Wheels oval_sin_{}, oval_cos_{};  // twice-per-turn share of am_depth_
    Wheels am_{}, pm_{};
    Wheels am_step_{}, pm_step_{};
    std::uint32_t runout_counter_{0};

    void update_runout() noexcept;

    // One motor and one drive shaft turn all wheels, so one speed serves all.
    enum class Motor : std::uint8_t { Locked, Coasting, Stopped, Starting };
    void update_motor(TonewheelVoicing voicing) noexcept;
    Wheels step_rad_{}, base_sin_{}, base_cos_{};  // rotation at synchronous speed
    Motor motor_{Motor::Locked};
    bool motor_run_{true};
    bool motor_moved_{false};  // false until the first physical frame
    double speed_{1.0};
    double drive_speed_{1.0};  // speed without flutter
    double lock_age_s_{0.0};   // time since the synchronous motor took over
    double lock_swing_{0.0};   // speed excess it took over with
    bool retune_{true};        // oscillator steps must be rebuilt
    std::array<double, 4> flutter_turns_{};
    TonewheelVoicing voiced_{};
    bool voicing_built_{false};
    double sample_rate_{0.0};
    std::uint32_t quad_sync_counter_{0};
    bool prepared_{false};
};

} // namespace hammond
