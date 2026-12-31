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
        candidate[index] = SourceState{source.frequency_hz, source.peak_amplitude,
                                      init_phase,
                                      increment, 0.0, wheel_var, geared};
    }

    sources_ = candidate;
    for (std::size_t index = 0; index < sources_.size(); ++index) {
        constexpr double two_pi = 2.0 * std::numbers::pi_v<double>;
        const double step = two_pi * sources_[index].geared_increment_turns;
        const double theta = two_pi * sources_[index].phase_turns;
        sin_inc_[index] = std::sin(step);
        cos_inc_[index] = std::cos(step);
        sin_val_[index] = std::sin(theta);
        cos_val_[index] = std::cos(theta);
    }
    voicing_built_ = false;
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
        cos_inc_[index] = std::cos(two_pi * geared);
        sin_inc_[index] = std::sin(two_pi * geared);
        sin_val_[index] = std::sin(two_pi * sources_[index].phase_turns);
        cos_val_[index] = std::cos(two_pi * sources_[index].phase_turns);
    }
    voicing_built_ = false;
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

void TonewheelBank::build_voicing(TonewheelVoicing voicing) noexcept {
    const double nyquist_guard = 0.45 * sample_rate_;
    const double harm_scale = (voicing == TonewheelVoicing::AgedGritty) ? 1.55
                            : (voicing == TonewheelVoicing::RecappedClean) ? 0.48
                            : 1.00;
    const double var_scale = (voicing == TonewheelVoicing::AgedGritty) ? 0.115
                           : (voicing == TonewheelVoicing::RecappedClean) ? 0.030
                           : 0.065;
    const double top_rolloff = (voicing == TonewheelVoicing::AgedGritty) ? 0.34
                             : (voicing == TonewheelVoicing::RecappedClean) ? 0.05
                             : 0.16;

    for (std::size_t index = 0; index < sources_.size(); ++index) {
        const SourceState& source = sources_[index];
        const double f = gear_frequency_hz(index);
        const auto below = [&](double harmonic, double amount) {
            return (harmonic * f < nyquist_guard) ? amount : 0.0;
        };
        double h2 = 0.0, h3 = 0.0, h5 = 0.0, h7 = 0.0;
        if (index < 12U) {
            // Wheels 1..12 (32.7..61.7 Hz) are the "complex" wheels: a squared
            // tooth profile, so odd harmonics dominate and evens nearly cancel.
            h2 = below(2.0, 0.03);
            h3 = below(3.0, 0.33);
            h5 = below(5.0, 0.17);
            h7 = below(7.0, 0.09);
        } else if (index < 48U) {
            // Wheels 13..48 (65.4..493.9 Hz): LC pickup filters leave warm 2nd & 3rd
            // harmonic character from magnetic pickup core saturation and slight eccentricity.
            const double taper = 1.0 - 0.55 * (static_cast<double>(index - 12U) / 36.0);
            h2 = below(2.0, 0.017 * harm_scale * taper);
            h3 = below(3.0, 0.022 * harm_scale * taper);
        } else if (index < 76U) {
            // Wheels 49..76 (523..2489 Hz): cleaner bandpass-filtered pickup coils.
            const double taper = 1.0 - 0.75 * (static_cast<double>(index - 48U) / 28.0);
            h2 = below(2.0, 0.008 * harm_scale * taper);
            h3 = below(3.0, 0.009 * harm_scale * taper);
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

        h2_[index] = h2;
        h3_[index] = h3;
        h5_[index] = h5;
        h7_[index] = h7;
        level_[index] = source.peak_amplitude * cal * (index < 12U ? 0.78 : 1.0);
    }
    voiced_ = voicing;
    voicing_built_ = true;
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

    double hash_sum = 0.0;
    for (std::size_t i = 36U; i < 88U; i += 3U) hash_sum += raw[i];

    // Advance phase_turns and coupled quadrature oscillator in lockstep.
    for (SourceState& source : sources_) {
        source.phase_turns = wrapped_turns(source.phase_turns + source.geared_increment_turns);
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
        for (std::size_t i = 0; i < kToneSourceCount; ++i) {
            // A blank partner is kToneSourceCount, which lands in the padding.
            output[i] = raw[i] + c_shaft * raw[partners[i]] + c_oct12 * raw[i + 12U] +
                        c_octm12 * padded[kPad + i - 12U] +
                        c_adj * (raw[i + 1U] + padded[kPad + i - 1U]);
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
