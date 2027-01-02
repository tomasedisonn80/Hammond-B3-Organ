#include "hammond/TonewheelBank.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hammond {
namespace {

// SplitMix64, Sebastiano Vigna (2015), public-domain reference:
// https://prng.di.unimi.it/splitmix.c (verified 2026-11-13).
// Unsigned 64-bit arithmetic intentionally wraps modulo 2^64. No global state.
[[nodiscard]] std::uint64_t next_phase_bits(std::uint64_t& state) noexcept {
    state += std::uint64_t{0x9e3779b97f4a7c15};
    std::uint64_t mixed = state;
    mixed = (mixed ^ (mixed >> 30U)) * std::uint64_t{0xbf58476d1ce4e5b9};
    mixed = (mixed ^ (mixed >> 27U)) * std::uint64_t{0x94d049bb133111eb};
    return mixed ^ (mixed >> 31U);
}

[[nodiscard]] double wrapped_turns(double turns) noexcept {
    // Both initialization and advancement supply a finite value in [0,2).
    return turns >= 1.0 ? turns - 1.0 : turns;
}

// Driver/driven gear teeth for the twelve shaft speeds, C through B.
constexpr std::array<std::array<double, 2>, 12> kGears{{
    {85, 104}, {71, 82}, {67, 73}, {105, 108}, {103, 100}, {84, 77},
    {74, 64}, {98, 80}, {96, 74}, {88, 64}, {67, 46}, {108, 70}}};
constexpr double kMotorRevsPerSecond = 20.0; // 1200 rpm on 60 Hz mains

// Wheels 49..91 each feed an LC filter (transformer winding and capacitor).
constexpr std::size_t kFirstFiltered = 48;
constexpr double kFilterQ = 2.0;

// Filter magnitude at x = frequency / tuned frequency, one at resonance.
[[nodiscard]] double filter_gain(double x) noexcept {
    const double d = kFilterQ * (x - 1.0 / x);
    return 1.0 / std::sqrt(1.0 + d * d);
}

// Phase of the same filter, radians.
[[nodiscard]] double filter_phase(double x) noexcept {
    return -std::atan(kFilterQ * (x - 1.0 / x));
}

// Runout moves slowly (12..37 Hz), so it is computed every few samples and
// ramped in between.
constexpr std::uint32_t kRunoutInterval = 16;

// Shaft turns per second under wheel index i.
[[nodiscard]] double shaft_rps(std::size_t i) noexcept {
    const std::size_t pitch = i >= 84U ? i - 79U : i % 12U;
    return kMotorRevsPerSecond * kGears[pitch][0] / kGears[pitch][1];
}

// Start: the start motor drives the shaft towards a little above synchronous
// speed, then the synchronous motor takes over and the flywheel rings briefly.
// Stop: bearing friction and drag. Times and depths are estimates, not
// measurements of a B-3.
constexpr double kStartTarget = 1.08;
constexpr double kStartSeconds = 1.8;      // time constant
constexpr double kHandover = 1.04;         // reached after about six seconds
constexpr double kHuntHz = 2.3;
constexpr double kHuntSeconds = 0.6;       // decay of the handover swing
constexpr double kViscousDrag = 0.25;      // 1/s
constexpr double kDryFriction = 0.08;      // speed/s; stops after about 6 s

// Speed ripple of the running drive: mains frequency wander (two slow rates),
// the motor hunting on its spring coupling, and once per motor revolution.
constexpr std::array<double, 4> kFlutterHz{0.071, 0.193, kHuntHz, kMotorRevsPerSecond};
constexpr std::array<double, 4> kFlutterDepth{1.8e-4, 1.2e-4, 1.5e-4, 0.8e-4};

// A fixed pseudo-random value in [0, 1) per wheel and property.
[[nodiscard]] double wheel_constant(std::size_t index, std::uint64_t property) noexcept {
    std::uint64_t state = property ^
        (static_cast<std::uint64_t>(index + 1) * std::uint64_t{0xE7037ED1A0B428DB});
    return static_cast<double>(next_phase_bits(state) >> 11U) * 0x1.0p-53;
}

// The other wheel on the same geared shaft, or kToneSourceCount if the slot
// is blank (wheels 37..41). Wheels n and n+48 share a shaft for n <= 36;
// the 192-tooth wheels 85..91 share with wheels 42..48.
[[nodiscard]] constexpr std::size_t shaft_partner(std::size_t i) noexcept {
    if (i < 36U) return i + 48U;
    if (i < 41U) return kToneSourceCount;
    if (i < 48U) return i + 43U;
    return i < 84U ? i - 48U : i - 43U;
}

} // namespace

double TonewheelBank::gear_frequency_hz(std::size_t index) noexcept {
    if (index >= kToneSourceCount) return 0.0;
    // Wheels 1..84: seven octaves of 2..128 teeth. Wheels 85..91 have 192
    // teeth and run on the F..B shafts.
    const bool top = index >= 84U;
    const std::size_t pitch = top ? index - 79U : index % 12U;
    const double teeth = top ? 192.0 : static_cast<double>(2U << (index / 12U));
    return kMotorRevsPerSecond * kGears[pitch][0] / kGears[pitch][1] * teeth;
}

Status TonewheelBank::prepare(const RuntimeProfile& profile, double sample_rate,
                              std::uint64_t seed) noexcept {
    const Status status = validate_runtime_profile(profile, sample_rate);
    if (status != Status::Ok) {
        return status;
    }

    std::array<SourceState, kToneSourceCount> candidate{};
    std::uint64_t seed_state = seed;
    for (std::size_t index = 0; index < candidate.size(); ++index) {
        const ToneSource& source = profile.sources[index];
        const double increment = source.frequency_hz / sample_rate;
        // 2^-53 is the largest binary64 spacing for stored phase in [0,1).
        // Require a full spacing so every phase can advance; a merely positive
        // increment may round away. This support floor is not an accuracy claim
        // near the floor. Also reject division that rounds onto Nyquist.
        if (!std::isfinite(increment) || increment < 0x1p-53 || increment >= 0.5) {
            return Status::InvalidProfile;
        }
        const double geared = gear_frequency_hz(index) / sample_rate;

        // Draw once per ascending tone ID, including seed zero. The top 53 bits
        // become an exactly representable offset in [0,1), in units of 2^-53.
        const double offset = static_cast<double>(next_phase_bits(seed_state) >> 11U)
                              * 0x1.0p-53;
        // Independent deterministic per-wheel calibration variance (does not consume seed_state).
        std::uint64_t var_seed = std::uint64_t{0xA0761D6478BD642FULL} ^
                                 (static_cast<std::uint64_t>(index + 1) * std::uint64_t{0xE7037ED1A0B428DBULL});
        const double wheel_var = (static_cast<double>(next_phase_bits(var_seed) >> 11U) * 0x1.0p-53) * 2.0 - 1.0;
        const double init_phase = wrapped_turns(source.base_phase_turns + offset);
        candidate[index] = SourceState{source.frequency_hz, source.peak_amplitude,
                                      init_phase,
                                      increment, 0.0, wheel_var, geared};
    }

    sources_ = candidate;
    calibration_ = {};
    for (std::size_t index = 0; index < sources_.size(); ++index) {
        constexpr double two_pi = 2.0 * std::numbers::pi_v<double>;
        const double step = two_pi * sources_[index].geared_increment_turns;
        step_rad_[index] = step;
        base_sin_[index] = std::sin(step);
        base_cos_[index] = std::cos(step);
        const double theta = two_pi * sources_[index].phase_turns;
        sin_inc_[index] = std::sin(step);
        cos_inc_[index] = std::cos(step);
        sin_val_[index] = std::sin(theta);
        cos_val_[index] = std::cos(theta);
        const double mounting = two_pi * wheel_constant(index, 0x52554E4F5554ULL);
        rot_sin_[index] = std::sin(mounting);
        rot_cos_[index] = std::cos(mounting);
    }
    am_.fill(1.0);
    pm_.fill(0.0);
    voicing_built_ = false;
    sample_rate_ = sample_rate;
    quad_sync_counter_ = 0;
    motor_ = Motor::Locked;
    motor_run_ = true;
    motor_moved_ = false;
    retune_ = true;
    speed_ = drive_speed_ = 1.0;
    lock_age_s_ = lock_swing_ = 0.0;
    flutter_turns_.fill(0.0);
    prepared_ = true;
    return Status::Ok;
}

Status TonewheelBank::reconfigure_sample_rate(double sample_rate) noexcept {
    if (!prepared_) {
        return Status::NotPrepared;
    }
    if (!is_supported_sample_rate(sample_rate)) {
        return Status::InvalidSpec;
    }
    if (sample_rate == sample_rate_) {
        return Status::Ok;
    }

    std::array<double, kToneSourceCount> increments{};
    for (std::size_t index = 0; index < sources_.size(); ++index) {
        const double increment = sources_[index].frequency_hz / sample_rate;
        if (!std::isfinite(increment) || increment < 0x1p-53 || increment >= 0.5) {
            return Status::InvalidProfile;
        }
        increments[index] = increment;
    }

    // All fallible validation precedes installation. This deliberately leaves
    // accumulated phase and the most recently emitted source sample untouched.
    constexpr double two_pi = 2.0 * std::numbers::pi_v<double>;
    for (std::size_t index = 0; index < sources_.size(); ++index) {
        sources_[index].increment_turns = increments[index];
        const double geared = gear_frequency_hz(index) / sample_rate;
        sources_[index].geared_increment_turns = geared;
        step_rad_[index] = two_pi * geared;
        cos_inc_[index] = base_cos_[index] = std::cos(two_pi * geared);
        sin_inc_[index] = base_sin_[index] = std::sin(two_pi * geared);
        sin_val_[index] = std::sin(two_pi * sources_[index].phase_turns);
        cos_val_[index] = std::cos(two_pi * sources_[index].phase_turns);
    }
    voicing_built_ = false;
    sample_rate_ = sample_rate;
    quad_sync_counter_ = 0;
    retune_ = true;
    return Status::Ok;
}

void TonewheelBank::process_frame(std::array<double, kToneSourceCount>& output) noexcept {
    if (!prepared_) {
        output.fill(0.0);
        return;
    }

    constexpr double two_pi = 2.0 * std::numbers::pi_v<double>;
    for (std::size_t index = 0; index < sources_.size(); ++index) {
        SourceState& source = sources_[index];
        source.sample = source.peak_amplitude * std::sin(two_pi * source.phase_turns);
        output[index] = source.sample;
        source.phase_turns = wrapped_turns(source.phase_turns + source.increment_turns);
    }
    // The physical oscillator did not see this frame: relock it on its next one.
    quad_sync_counter_ = 0;
}

void TonewheelBank::advance_frame(bool physical) noexcept {
    if (!prepared_) return;
    if (physical) {
        if (runout_counter_ == 0U) {
            update_motor(voicing_built_ ? voiced_ : TonewheelVoicing::Vintage1958);
            motor_moved_ = true;
        }
        runout_counter_ = (runout_counter_ + 1U) % kRunoutInterval;
    }
    for (SourceState& source : sources_) {
        source.phase_turns = wrapped_turns(source.phase_turns +
            (physical ? speed_ * source.geared_increment_turns : source.increment_turns));
    }
    quad_sync_counter_ = 0;
}

Status TonewheelBank::set_calibration(const GeneratorCalibration* calibration) noexcept {
    if (!prepared_) return Status::NotPrepared;
    if (calibration == nullptr) {
        calibration_ = {};
    } else {
        if (!valid_generator_calibration(*calibration)) return Status::InvalidProfile;
        calibration_ = calibration->wheels;
    }
    voicing_built_ = false;
    return Status::Ok;
}

void TonewheelBank::build_voicing(TonewheelVoicing voicing) noexcept {
    const double nyquist_guard = 0.45 * sample_rate_;
    const double harm_scale = (voicing == TonewheelVoicing::AgedGritty) ? 1.55
                            : (voicing == TonewheelVoicing::RecappedClean) ? 0.48
                            : 1.00;
    // Spread of wheel output levels about the organ's own calibration curve,
    // as a multiple of the typical organ. From 148 measured generators (Kon's
    // tone generator data, hammond-leslie.info): about 0.35 dB rms on wheels
    // 1..48 and 0.85 dB rms on the filtered wheels above them.
    const double spread = (voicing == TonewheelVoicing::AgedGritty) ? 1.5
                        : (voicing == TonewheelVoicing::RecappedClean) ? 0.6
                        : 1.0;
    const double top_rolloff = (voicing == TonewheelVoicing::AgedGritty) ? 0.34
                             : (voicing == TonewheelVoicing::RecappedClean) ? 0.05
                             : 0.16;

    const double runout = (voicing == TonewheelVoicing::AgedGritty) ? 0.030
                        : (voicing == TonewheelVoicing::RecappedClean) ? 0.007
                        : 0.016;

    // Filter capacitors: wax-paper parts gain capacitance with age, which
    // pulls the tuning down, and no two have drifted alike.
    const double cap_drift = (voicing == TonewheelVoicing::AgedGritty) ? -0.12
                           : (voicing == TonewheelVoicing::RecappedClean) ? 0.0
                           : -0.05;
    const double cap_spread = (voicing == TonewheelVoicing::AgedGritty) ? 0.12
                            : (voicing == TonewheelVoicing::RecappedClean) ? 0.025
                            : 0.08;
    std::array<double, kToneSourceCount> tuned{}; // filter tuning, Hz
    q2_.fill(0.0);
    q3_.fill(0.0);
    has_calibrated_harmonics_ = false;

    for (std::size_t index = 0; index < sources_.size(); ++index) {
        const SourceState& source = sources_[index];
        const double f = gear_frequency_hz(index);
        const auto below = [&](double harmonic, double amount) {
            return (harmonic * f < nyquist_guard) ? amount : 0.0;
        };
        // Half-width of a uniform distribution with the measured rms.
        const double half_width_db = std::sqrt(3.0) * (index < 48U ? 0.35 : 0.85);
        const double gap_gain =
            std::pow(10.0, spread * half_width_db * source.wheel_variance / 20.0);
        // No two wheels are cut or gapped alike.
        const double cut2 = 0.4 + 1.2 * wheel_constant(index, 0x4832ULL);
        const double cut3 = 0.4 + 1.2 * wheel_constant(index, 0x4833ULL);
        double h2 = 0.0, h3 = 0.0, h5 = 0.0, h7 = 0.0;
        if (index < 12U) {
            // Wheels 1..12 (32.7..61.7 Hz) are the "complex" wheels: a squared
            // tooth profile, so odd harmonics dominate and evens nearly cancel.
            h2 = below(2.0, 0.03 * cut2);
            h3 = below(3.0, 0.33);
            h5 = below(5.0, 0.17);
            h7 = below(7.0, 0.09);
        } else if (index < 76U) {
            // A magnetic pickup's flux goes as one over the air gap and its
            // voltage is the flux derivative. That gives a second harmonic of
            // -2r and a third of 3r^2, r being half the gap modulation. The
            // tooth profile adds its own third. The LC filters on the upper
            // wheels (49 and up) strip most of both.
            const double taper = index < 48U
                ? 1.0 - 0.55 * (static_cast<double>(index - 12U) / 36.0)
                : 0.45 * (1.0 - 0.75 * (static_cast<double>(index - 48U) / 28.0));
            // A closer magnet is both louder and more distorted.
            const double r = 0.0095 * harm_scale * taper * cut2 * gap_gain;
            h2 = below(2.0, -2.0 * r);
            h3 = below(3.0, 3.0 * r * r + 0.020 * harm_scale * taper * cut3);
        }

        double filter = 1.0;
        if (index >= kFirstFiltered) {
            const double detune = cap_drift +
                cap_spread * (2.0 * wheel_constant(index, 0x434150ULL) - 1.0);
            tuned[index] = f * (1.0 + detune);
            const double x = f / tuned[index];
            filter = filter_gain(x);
            // How much more or less of each harmonic passes than through a
            // filter tuned exactly to its wheel.
            h2 *= filter_gain(2.0 * x) / (filter * filter_gain(2.0));
            h3 *= filter_gain(3.0 * x) / (filter * filter_gain(3.0));
            // The filter also delays each harmonic against the fundamental.
            const double lag2 = filter_phase(2.0 * x) - 2.0 * filter_phase(x);
            const double lag3 = filter_phase(3.0 * x) - 3.0 * filter_phase(x);
            q2_[index] = h2 * std::sin(lag2);
            q3_[index] = h3 * std::sin(lag3);
            h2 *= std::cos(lag2);
            h3 *= std::cos(lag3);
        }

        // Runout: amplitude and a little phase move once per shaft turn.
        am_depth_[index] = runout * (0.3 + 1.4 * wheel_constant(index, 0x414DULL));
        pm_depth_[index] = 0.6 * runout * (0.3 + 1.4 * wheel_constant(index, 0x504DULL));
        const double turn = 2.0 * std::numbers::pi_v<double> * shaft_rps(index) *
                            kRunoutInterval / sample_rate_;
        rot_step_sin_[index] = std::sin(turn);
        rot_step_cos_[index] = std::cos(turn);
        // Stray coupling is partly capacitive, so high wheels bleed more.
        send_[index] = 0.35 + 1.15 * f / (f + 900.0);

        // A wheel that is also slightly out of round or wobbles on its shaft
        // adds a twice-per-turn term, so no two wheels waver in the same shape.
        const double oval = 0.45 * wheel_constant(index, 0x4F56ULL);
        const double oval_angle =
            2.0 * std::numbers::pi_v<double> * wheel_constant(index, 0x4F41ULL);
        oval_sin_[index] = oval * std::sin(oval_angle);
        oval_cos_[index] = oval * std::cos(oval_angle);

        // Authentic Hammond wax-capacitor calibration taper + per-wheel magnet-gap variance:
        // gentle low-mid warmth around 150..500 Hz, subtle rolloff on extreme top wheels 72..90.
        double cal = gap_gain;
        if (index >= 18U && index <= 42U) {
            // Classic B-3 midrange chest warmth (signed float subtraction avoids unsigned underflow).
            const double mid_pos = (static_cast<double>(index) - 30.0) / 12.0;
            cal *= 1.0 + 0.055 * (1.0 - mid_pos * mid_pos);
        } else if (index > 70U) {
            const double hi_pos = static_cast<double>(index - 70U) / 20.0;
            cal *= 1.0 - top_rolloff * hi_pos * hi_pos;
        }

        const WheelCalibration& measured = calibration_[index];
        if (measured.has_level) cal *= std::pow(10.0, measured.level_db / 20.0);
        if (measured.has_runout) {
            am_depth_[index] = measured.am_depth;
            pm_depth_[index] = measured.pm_depth;
            oval_sin_[index] = oval_cos_[index] = 0.0;
        }
        cal_terms_[index] = {};
        if (measured.has_harmonics) {
            h2 = h3 = h5 = h7 = 0.0;
            q2_[index] = q3_[index] = 0.0;
            for (std::size_t n = 0; n < kCalibrationHarmonics; ++n) {
                const double amount = below(static_cast<double>(n + 2), measured.amplitude[n]);
                const double angle = 2.0 * std::numbers::pi_v<double> * measured.phase_turns[n];
                cal_terms_[index][2 * n] = amount * std::cos(angle);
                cal_terms_[index][2 * n + 1] = amount * std::sin(angle);
            }
            has_calibrated_harmonics_ = true;
        }

        h2_[index] = h2;
        h3_[index] = h3;
        h5_[index] = h5;
        h7_[index] = h7;
        level_[index] = source.peak_amplitude * cal * filter * (index < 12U ? 0.78 : 1.0);
    }

    // Neighbouring filter transformers share stray flux. What one induces in
    // the next passes through the receiving filter; spacing varies by hand
    // assembly.
    filter_below_.fill(0.0);
    filter_above_.fill(0.0);
    const auto coupling = [&](std::size_t to, std::size_t from, std::uint64_t property) {
        const double x = gear_frequency_hz(from) / tuned[to];
        return (0.5 + wheel_constant(to, property)) * filter_gain(x);
    };
    for (std::size_t i = kFirstFiltered; i < kToneSourceCount; ++i) {
        if (i > kFirstFiltered) filter_below_[i] = coupling(i, i - 1U, 0x4D4CULL);
        if (i + 1U < kToneSourceCount) filter_above_[i] = coupling(i, i + 1U, 0x4D55ULL);
    }
    voiced_ = voicing;
    voicing_built_ = true;
    runout_counter_ = 0;
}

void TonewheelBank::update_runout() noexcept {
    constexpr double per_sample = 1.0 / kRunoutInterval;
    for (std::size_t i = 0; i < kToneSourceCount; ++i) {
        const double s = rot_sin_[i];
        const double c = rot_cos_[i];
        double next_s = s * rot_step_cos_[i] + c * rot_step_sin_[i];
        double next_c = c * rot_step_cos_[i] - s * rot_step_sin_[i];
        // One Newton step keeps the rotor on the unit circle indefinitely.
        const double norm = 1.5 - 0.5 * (next_s * next_s + next_c * next_c);
        next_s *= norm;
        next_c *= norm;
        rot_sin_[i] = next_s;
        rot_cos_[i] = next_c;
        const double twice = oval_cos_[i] * (2.0 * next_s * next_c) +
                             oval_sin_[i] * (next_c * next_c - next_s * next_s);
        am_step_[i] = (1.0 + am_depth_[i] * (next_s + twice) - am_[i]) * per_sample;
        pm_step_[i] = (pm_depth_[i] * level_[i] * next_c - pm_[i]) * per_sample;
    }
}

void TonewheelBank::set_motor_running(bool running) noexcept {
    if (running == motor_run_) return;
    motor_run_ = running;
    retune_ = true;
    lock_swing_ = 0.0;
    if (!motor_moved_) {
        motor_ = running ? Motor::Locked : Motor::Stopped;
        speed_ = drive_speed_ = running ? 1.0 : 0.0;
    } else if (!running) {
        motor_ = Motor::Coasting;
    } else {
        motor_ = Motor::Starting;
    }
}

void TonewheelBank::update_motor(TonewheelVoicing voicing) noexcept {
    constexpr double two_pi = 2.0 * std::numbers::pi_v<double>;
    const double dt = kRunoutInterval / sample_rate_;
    double ripple = 0.0;
    switch (motor_) {
    case Motor::Locked: {
        const double wear = (voicing == TonewheelVoicing::AgedGritty) ? 2.0
                          : (voicing == TonewheelVoicing::RecappedClean) ? 0.5
                          : 1.0;
        for (std::size_t k = 0; k < flutter_turns_.size(); ++k) {
            ripple += kFlutterDepth[k] * std::sin(two_pi * flutter_turns_[k]);
            flutter_turns_[k] = wrapped_turns(flutter_turns_[k] + kFlutterHz[k] * dt);
        }
        ripple *= wear;
        drive_speed_ = 1.0 + lock_swing_ * std::cos(two_pi * kHuntHz * lock_age_s_);
        if (lock_swing_ != 0.0) {
            lock_age_s_ += dt;
            lock_swing_ *= 1.0 - dt / kHuntSeconds;
            if (std::fabs(lock_swing_) < 1.0e-5) lock_swing_ = 0.0;
        }
        break;
    }
    case Motor::Coasting:
        drive_speed_ -= dt * (kViscousDrag * drive_speed_ + kDryFriction);
        if (drive_speed_ <= 0.0) {
            drive_speed_ = 0.0;
            motor_ = Motor::Stopped;
        }
        break;
    case Motor::Stopped:
        break;
    case Motor::Starting:
        drive_speed_ += dt / kStartSeconds * (kStartTarget - drive_speed_);
        if (drive_speed_ >= kHandover) {
            motor_ = Motor::Locked;
            lock_age_s_ = 0.0;
            lock_swing_ = drive_speed_ - 1.0;
        }
        break;
    }

    const double speed = drive_speed_ * (1.0 + ripple);
    if (speed == speed_ && !retune_) return;
    retune_ = false;
    speed_ = speed;
    const double offset = speed - 1.0;
    if (std::fabs(offset) < 0.01) {
        // Running: rotate the synchronous step by the small speed error.
        for (std::size_t i = 0; i < kToneSourceCount; ++i) {
            const double d = offset * step_rad_[i];
            const double cd = 1.0 - 0.5 * d * d;
            const double sd = d * (1.0 - d * d / 6.0);
            cos_inc_[i] = base_cos_[i] * cd - base_sin_[i] * sd;
            sin_inc_[i] = base_sin_[i] * cd + base_cos_[i] * sd;
        }
    } else {
        // Starting or stopping, a few seconds at a time.
        for (std::size_t i = 0; i < kToneSourceCount; ++i) {
            cos_inc_[i] = std::cos(speed * step_rad_[i]);
            sin_inc_[i] = std::sin(speed * step_rad_[i]);
        }
    }
}

void TonewheelBank::process_frame_physical(std::array<double, kToneSourceCount>& output,
                                           TonewheelVoicing voicing,
                                           double leakage_level,
                                           double* ambient_hash) noexcept {
    if (!prepared_) {
        output.fill(0.0);
        if (ambient_hash != nullptr) *ambient_hash = 0.0;
        return;
    }
    if (!voicing_built_ || voicing != voiced_) build_voicing(voicing);

    constexpr double two_pi = 2.0 * std::numbers::pi_v<double>;

    // Periodically lock quadrature oscillator directly to exact phase_turns (zero long-term drift).
    const bool do_resync = (quad_sync_counter_ == 0U);
    quad_sync_counter_ = (quad_sync_counter_ + 1U) & 1023U;
    if (do_resync) {
        for (std::size_t index = 0; index < sources_.size(); ++index) {
            const double theta = two_pi * sources_[index].phase_turns;
            sin_val_[index] = std::sin(theta);
            cos_val_[index] = std::cos(theta);
        }
    }

    // Wheel n sits at kPad + n, with silence either side for the crosstalk.
    constexpr std::size_t kPad = 48;
    std::array<double, kToneSourceCount + 2 * kPad> padded{};
    double* const raw = padded.data() + kPad;
    for (std::size_t i = 0; i < 12U; ++i) {
        const double s = sin_val_[i];
        const double sq = s * s;
        const double s2 = 2.0 * s * cos_val_[i];
        const double s3 = s * (3.0 - 4.0 * sq);
        const double s5 = s * (5.0 - 20.0 * sq + 16.0 * sq * sq);
        const double s7 = s * (7.0 + sq * (-56.0 + sq * (112.0 - 64.0 * sq)));
        raw[i] = level_[i] *
                 (s + h2_[i] * s2 + h3_[i] * s3 + h5_[i] * s5 + h7_[i] * s7);
    }
    for (std::size_t i = 12U; i < 76U; ++i) {
        const double s = sin_val_[i];
        const double s2 = 2.0 * s * cos_val_[i];
        const double s3 = s * (3.0 - 4.0 * (s * s));
        raw[i] = level_[i] * (s + h2_[i] * s2 + h3_[i] * s3);
    }
    for (std::size_t i = 76U; i < kToneSourceCount; ++i) raw[i] = level_[i] * sin_val_[i];
    for (std::size_t i = kFirstFiltered; i < 76U; ++i) {
        const double s = sin_val_[i];
        const double sq = s * s;
        raw[i] += level_[i] * (q2_[i] * (1.0 - 2.0 * sq) +
                               q3_[i] * cos_val_[i] * (1.0 - 4.0 * sq));
    }
    if (has_calibrated_harmonics_) {
        for (std::size_t i = 0; i < kToneSourceCount; ++i) {
            if (!calibration_[i].has_harmonics) continue;
            const double s1 = sin_val_[i];
            const double c1 = cos_val_[i];
            double s = s1, c = c1, sum = 0.0;
            for (std::size_t n = 0; n < kCalibrationHarmonics; ++n) {
                const double next_s = s * c1 + c * s1;
                c = c * c1 - s * s1;
                s = next_s;
                sum += cal_terms_[i][2 * n] * s + cal_terms_[i][2 * n + 1] * c;
            }
            raw[i] += level_[i] * sum;
        }
    }

    if (runout_counter_ == 0U) {
        update_runout();
        update_motor(voicing);
        motor_moved_ = true;
    }
    runout_counter_ = (runout_counter_ + 1U) % kRunoutInterval;
    for (std::size_t i = 0; i < kToneSourceCount; ++i) {
        am_[i] += am_step_[i];
        pm_[i] += pm_step_[i];
        // cos is the quadrature of the fundamental: a small phase modulation.
        raw[i] = raw[i] * am_[i] + pm_[i] * cos_val_[i];
    }
    // A pickup's voltage is the rate of change of flux, so it follows speed.
    if (motor_ != Motor::Locked || lock_swing_ != 0.0) {
        for (std::size_t i = 0; i < kToneSourceCount; ++i) raw[i] *= speed_;
    }

    const Wheels cos_driven = cos_val_;

    double hash_sum = 0.0;
    for (std::size_t i = 36U; i < 88U; i += 3U) hash_sum += raw[i];

    // Advance phase_turns and coupled quadrature oscillator in lockstep.
    for (SourceState& source : sources_) {
        source.phase_turns = wrapped_turns(source.phase_turns + speed_ * source.geared_increment_turns);
    }
    for (std::size_t i = 0; i < kToneSourceCount; ++i) {
        const double s = sin_val_[i];
        const double c = cos_val_[i];
        sin_val_[i] = s * cos_inc_[i] + c * sin_inc_[i];
        cos_val_[i] = c * cos_inc_[i] - s * sin_inc_[i];
        sources_[i].sample = raw[i];
    }

    // Generator crosstalk: the other wheel on the same shaft (strongest), the
    // octave neighbours through the filter wiring, and the adjacent wheels.
    // Missing neighbours at either end contribute nothing.
    const double leak_mult = (voicing == TonewheelVoicing::AgedGritty) ? 1.55
                           : (voicing == TonewheelVoicing::RecappedClean) ? 0.42
                           : 1.00;
    const double leak = std::clamp(leakage_level, 0.0, 1.0) * leak_mult;
    if (leak > 1e-6) {
        const double c_shaft = 0.026 * leak;
        const double c_oct12 = 0.012 * leak;
        const double c_octm12 = 0.009 * leak;
        const double c_adj = 0.0055 * leak;
        static constexpr auto partners = [] {
            std::array<std::size_t, kToneSourceCount> p{};
            for (std::size_t i = 0; i < kToneSourceCount; ++i) p[i] = shaft_partner(i);
            return p;
        }();
        std::array<double, kToneSourceCount + 2 * kPad> weighted{};
        double* const tx = weighted.data() + kPad;
        for (std::size_t i = 0; i < kToneSourceCount; ++i) tx[i] = raw[i] * send_[i];
        for (std::size_t i = 0; i < kToneSourceCount; ++i) {
            // A blank partner is kToneSourceCount, which lands in the padding.
            output[i] = raw[i] + c_shaft * tx[partners[i]] + c_oct12 * tx[i + 12U] +
                        c_octm12 * weighted[kPad + i - 12U] +
                        c_adj * (tx[i + 1U] + weighted[kPad + i - 1U]);
        }
        // Induced voltage follows the flux derivative, so it arrives in
        // quadrature with the wheel that caused it.
        const double c_coil = 0.0045 * leak * speed_;
        std::array<double, kToneSourceCount + 1> induced{};
        for (std::size_t i = kFirstFiltered; i < kToneSourceCount; ++i) {
            induced[i] = level_[i] * cos_driven[i];
        }
        for (std::size_t i = kFirstFiltered; i < kToneSourceCount; ++i) {
            output[i] += c_coil * (filter_below_[i] * induced[i - 1U] +
                                   filter_above_[i] * induced[i + 1U]);
        }
    } else {
        std::copy_n(raw, kToneSourceCount, output.begin());
    }

    if (ambient_hash != nullptr) {
        // Ultra-subtle continuous generator-compartment crosstalk hash floor.
        *ambient_hash = hash_sum * (0.00028 * leak);
    }
}

bool TonewheelBank::phase_turns(ToneId id, double& destination) const noexcept {
    std::size_t index = 0;
    if (!prepared_ || !tone_id_to_index(id, index)) {
        return false;
    }
    destination = sources_[index].phase_turns;
    return true;
}

} // namespace hammond
