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
        constexpr double two_pi = 2.0 * std::numbers::pi_v<double>;
        candidate[index] = SourceState{source.frequency_hz, source.peak_amplitude,
                                      init_phase,
                                      increment, 0.0, wheel_var, geared,
                                      std::cos(two_pi * geared), std::sin(two_pi * geared),
                                      std::sin(two_pi * init_phase), std::cos(two_pi * init_phase)};
    }

    sources_ = candidate;
    sample_rate_ = sample_rate;
    quad_sync_counter_ = 0;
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
        sources_[index].cos_inc = std::cos(two_pi * geared);
        sources_[index].sin_inc = std::sin(two_pi * geared);
        sources_[index].sin_val = std::sin(two_pi * sources_[index].phase_turns);
        sources_[index].cos_val = std::cos(two_pi * sources_[index].phase_turns);
    }
    sample_rate_ = sample_rate;
    quad_sync_counter_ = 0;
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

    constexpr double two_pi = 2.0 * std::numbers::pi_v<double>;
    const double nyquist_guard = 0.45 * sample_rate_;

    // Periodically lock quadrature oscillator directly to exact phase_turns (zero long-term drift).
    const bool do_resync = (quad_sync_counter_ == 0U);
    quad_sync_counter_ = (quad_sync_counter_ + 1U) & 1023U;

    const double harm_scale = (voicing == TonewheelVoicing::AgedGritty) ? 1.55
                            : (voicing == TonewheelVoicing::RecappedClean) ? 0.48
                            : 1.00;
    const double var_scale = (voicing == TonewheelVoicing::AgedGritty) ? 0.115
                           : (voicing == TonewheelVoicing::RecappedClean) ? 0.030
                           : 0.065;
    const double top_rolloff = (voicing == TonewheelVoicing::AgedGritty) ? 0.34
                             : (voicing == TonewheelVoicing::RecappedClean) ? 0.05
                             : 0.16;
    const double leak_mult = (voicing == TonewheelVoicing::AgedGritty) ? 1.55
                           : (voicing == TonewheelVoicing::RecappedClean) ? 0.42
                           : 1.00;

    std::array<double, kToneSourceCount> raw{};
    double hash_sum = 0.0;

    for (std::size_t index = 0; index < sources_.size(); ++index) {
        SourceState& source = sources_[index];
        if (do_resync) {
            const double theta = two_pi * source.phase_turns;
            source.sin_val = std::sin(theta);
            source.cos_val = std::cos(theta);
        }
        const double s1 = source.sin_val;
        const double c1 = source.cos_val;
        const double f = gear_frequency_hz(index);

        double wave = s1;
        if (index < 12) {
            // Wheels 1..12 (32.7..61.7 Hz) are the "complex" wheels: a squared
            // tooth profile, so odd harmonics dominate and evens nearly cancel.
            const double s1_sq = s1 * s1;
            const double s2 = 2.0 * s1 * c1;
            const double s3 = s1 * (3.0 - 4.0 * s1_sq);
            const double s5 = s1 * (5.0 - 20.0 * s1_sq + 16.0 * s1_sq * s1_sq);
            const double s7 = s1 * (7.0 + s1_sq * (-56.0 + s1_sq * (112.0 - 64.0 * s1_sq)));
            const double h2 = (2.0 * f < nyquist_guard) ? 0.03 : 0.0;
            const double h3 = (3.0 * f < nyquist_guard) ? 0.33 : 0.0;
            const double h5 = (5.0 * f < nyquist_guard) ? 0.17 : 0.0;
            const double h7 = (7.0 * f < nyquist_guard) ? 0.09 : 0.0;
            wave = (s1 + h2 * s2 + h3 * s3 + h5 * s5 + h7 * s7) * 0.78;
        } else if (index < 48) {
            // Wheels 13..48 (65.4..493.9 Hz): LC pickup filters leave warm 2nd & 3rd
            // harmonic character from magnetic pickup core saturation and slight eccentricity.
            const double pos = static_cast<double>(index - 12U) / 36.0;
            const double taper = 1.0 - 0.55 * pos;
            const double s1_sq = s1 * s1;
            const double s2 = 2.0 * s1 * c1;
            const double s3 = s1 * (3.0 - 4.0 * s1_sq);
            const double h2 = (2.0 * f < nyquist_guard) ? (0.017 * harm_scale * taper) : 0.0;
            const double h3 = (3.0 * f < nyquist_guard) ? (0.022 * harm_scale * taper) : 0.0;
            wave = s1 + h2 * s2 + h3 * s3;
        } else if (index < 76) {
            // Wheels 49..76 (523..2489 Hz): cleaner bandpass-filtered pickup coils.
            const double pos = static_cast<double>(index - 48U) / 28.0;
            const double taper = 1.0 - 0.75 * pos;
            const double s1_sq = s1 * s1;
            const double h2 = (2.0 * f < nyquist_guard) ? (0.008 * harm_scale * taper * (2.0 * s1 * c1)) : 0.0;
            const double h3 = (3.0 * f < nyquist_guard) ? (0.009 * harm_scale * taper * (s1 * (3.0 - 4.0 * s1_sq))) : 0.0;
            wave = s1 + h2 + h3;
        }

        // Authentic Hammond wax-capacitor calibration taper + per-wheel magnet-gap variance:
        // gentle low-mid warmth around 150..500 Hz, subtle rolloff on extreme top wheels 72..90.
        double cal = 1.0 + var_scale * source.wheel_variance;
        if (index >= 18U && index <= 42U) {
            // Classic B-3 midrange chest warmth (signed float subtraction avoids unsigned underflow).
            const double mid_pos = (static_cast<double>(index) - 30.0) / 12.0;
            cal *= 1.0 + 0.055 * (1.0 - mid_pos * mid_pos);
        } else if (index > 70U) {
            const double hi_pos = static_cast<double>(index - 70U) / 20.0;
            cal *= 1.0 - top_rolloff * hi_pos * hi_pos;
        }

        const double emitted = source.peak_amplitude * cal * wave;
        source.sample = emitted;
        raw[index] = emitted;
        if (index >= 36U && index < 88U && (index % 3U == 0U)) {
            hash_sum += emitted;
        }

        // Advance phase_turns and coupled quadrature oscillator in lockstep.
        source.phase_turns = wrapped_turns(source.phase_turns + source.geared_increment_turns);
        const double next_s = s1 * source.cos_inc + c1 * source.sin_inc;
        const double next_c = c1 * source.cos_inc - s1 * source.sin_inc;
        source.sin_val = next_s;
        source.cos_val = next_c;
    }

    // Generator crosstalk: the other wheel on the same shaft (strongest), the
    // octave neighbours through the filter wiring, and the adjacent wheels.
    // Missing neighbours at either end contribute nothing.
    const double leak = std::clamp(leakage_level, 0.0, 1.0) * leak_mult;
    if (leak > 1e-6) {
        const double c_shaft = 0.026 * leak;
        const double c_oct12 = 0.012 * leak;
        const double c_octm12 = 0.009 * leak;
        const double c_adj = 0.0055 * leak;
        const auto at = [&raw](std::size_t i) { return i < kToneSourceCount ? raw[i] : 0.0; };
        for (std::size_t i = 0; i < kToneSourceCount; ++i) {
            double mix = raw[i];
            const std::size_t partner = shaft_partner(i);
            mix += c_shaft * at(partner);
            mix += c_oct12 * at(i + 12U);
            if (i >= 12U) mix += c_octm12 * at(i - 12U);
            mix += c_adj * (at(i + 1U) + (i > 0U ? at(i - 1U) : 0.0));
            output[i] = mix;
        }
    } else {
        output = raw;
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
