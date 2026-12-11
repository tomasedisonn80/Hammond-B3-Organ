#pragma once

#include "hammond/ProductionParams.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

namespace hammond::dsp {

inline constexpr double kPi = std::numbers::pi;
inline constexpr double kTwoPi = 2.0 * kPi;

[[nodiscard]] inline double flush_denormal(double x) noexcept {
    return (x > -1.0e-24 && x < 1.0e-24) ? 0.0 : x;
}

[[nodiscard]] inline double smooth_tanh(double x) noexcept {
    if (x > 4.5) return 1.0;
    if (x < -4.5) return -1.0;
    const double x2 = x * x;
    return x * (27.0 + x2) / (27.0 + 9.0 * x2);
}

// Deterministic xorshift32 PRNG (allocation-free, real-time safe).
struct FastRng {
    std::uint32_t state{0x6D2B79F5U};
    [[nodiscard]] double next_bipolar() noexcept {
        std::uint32_t x = state;
        x ^= x << 13U;
        x ^= x >> 17U;
        x ^= x << 5U;
        state = x;
        return (static_cast<double>(x) * (2.0 / 4294967295.0)) - 1.0;
    }
};

// Transposed Direct Form II double-precision biquad (denormal-safe).
struct Biquad {
    double b0{1.0}, b1{0.0}, b2{0.0}, a1{0.0}, a2{0.0};
    double z1{0.0}, z2{0.0};

    void reset() noexcept { z1 = 0.0; z2 = 0.0; }

    void set_lowpass(double fs, double fc, double q) noexcept {
        const double clamped = std::clamp(fc, 20.0, fs * 0.45);
        const double w0 = kTwoPi * clamped / fs;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = ((1.0 - cw) * 0.5) / a0;
        b1 = (1.0 - cw) / a0;
        b2 = b0;
        a1 = (-2.0 * cw) / a0;
        a2 = (1.0 - alpha) / a0;
    }

    void set_bandpass(double fs, double fc, double q) noexcept {
        const double clamped = std::clamp(fc, 20.0, fs * 0.45);
        const double w0 = kTwoPi * clamped / fs;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = alpha / a0;
        b1 = 0.0;
        b2 = -alpha / a0;
        a1 = (-2.0 * cw) / a0;
        a2 = (1.0 - alpha) / a0;
    }

    void set_highpass(double fs, double fc, double q) noexcept {
        const double clamped = std::clamp(fc, 10.0, fs * 0.45);
        const double w0 = kTwoPi * clamped / fs;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = ((1.0 + cw) * 0.5) / a0;
        b1 = -(1.0 + cw) / a0;
        b2 = b0;
        a1 = (-2.0 * cw) / a0;
        a2 = (1.0 - alpha) / a0;
    }

    void set_low_shelf(double fs, double fc, double gain_db) noexcept {
        const double A = std::pow(10.0, gain_db / 40.0);
        const double w0 = kTwoPi * std::clamp(fc, 20.0, fs * 0.45) / fs;
        const double cw = std::cos(w0);
        const double sw = std::sin(w0);
        const double alpha = sw * 0.5 * std::sqrt(2.0);
        const double two_sqrt_a_alpha = 2.0 * std::sqrt(A) * alpha;
        const double a0 = (A + 1.0) + (A - 1.0) * cw + two_sqrt_a_alpha;
        b0 = (A * ((A + 1.0) - (A - 1.0) * cw + two_sqrt_a_alpha)) / a0;
        b1 = (2.0 * A * ((A - 1.0) - (A + 1.0) * cw)) / a0;
        b2 = (A * ((A + 1.0) - (A - 1.0) * cw - two_sqrt_a_alpha)) / a0;
        a1 = (-2.0 * ((A - 1.0) + (A + 1.0) * cw)) / a0;
        a2 = ((A + 1.0) + (A - 1.0) * cw - two_sqrt_a_alpha) / a0;
    }

    void set_high_shelf(double fs, double fc, double gain_db) noexcept {
        const double A = std::pow(10.0, gain_db / 40.0);
        const double w0 = kTwoPi * std::clamp(fc, 20.0, fs * 0.45) / fs;
        const double cw = std::cos(w0);
        const double sw = std::sin(w0);
        const double alpha = sw * 0.5 * std::sqrt(2.0);
        const double two_sqrt_a_alpha = 2.0 * std::sqrt(A) * alpha;
        const double a0 = (A + 1.0) - (A - 1.0) * cw + two_sqrt_a_alpha;
        b0 = (A * ((A + 1.0) + (A - 1.0) * cw + two_sqrt_a_alpha)) / a0;
        b1 = (-2.0 * A * ((A - 1.0) + (A + 1.0) * cw)) / a0;
        b2 = (A * ((A + 1.0) + (A - 1.0) * cw - two_sqrt_a_alpha)) / a0;
        a1 = (2.0 * ((A - 1.0) - (A + 1.0) * cw)) / a0;
        a2 = ((A + 1.0) - (A - 1.0) * cw - two_sqrt_a_alpha) / a0;
    }

    void set_peaking(double fs, double fc, double q, double gain_db) noexcept {
        const double A = std::pow(10.0, gain_db / 40.0);
        const double w0 = kTwoPi * std::clamp(fc, 20.0, fs * 0.45) / fs;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha / A;
        b0 = (1.0 + alpha * A) / a0;
        b1 = (-2.0 * cw) / a0;
        b2 = (1.0 - alpha * A) / a0;
        a1 = (-2.0 * cw) / a0;
        a2 = (1.0 - alpha / A) / a0;
    }

    [[nodiscard]] double process(double x) noexcept {
        const double y = b0 * x + z1;
        z1 = flush_denormal(b1 * x - a1 * y + z2);
        z2 = flush_denormal(b2 * x - a2 * y);
        return y;
    }
};

struct OnePole {
    double y{0.0};
    void reset() noexcept { y = 0.0; }
    [[nodiscard]] double process(double x, double alpha) noexcept {
        y = flush_denormal(y + alpha * (x - y));
        return y;
    }
};

// Fixed-capacity fractional delay line with cubic Hermite interpolation.
template <std::size_t CapacityPow2>
struct FractionalDelay {
    static_assert((CapacityPow2 & (CapacityPow2 - 1)) == 0, "Capacity must be power of 2");
    static constexpr std::size_t kMask = CapacityPow2 - 1;

    std::array<double, CapacityPow2> buffer{};
    std::size_t write_pos{0};

    void reset() noexcept {
        buffer.fill(0.0);
        write_pos = 0;
    }

    void push(double x) noexcept {
        buffer[write_pos] = x;
        write_pos = (write_pos + 1U) & kMask;
    }

    [[nodiscard]] double read(double delay_samples) const noexcept {
        const double clamped = std::clamp(delay_samples, 1.0, static_cast<double>(CapacityPow2 - 4U));
        const auto int_delay = static_cast<std::size_t>(clamped);
        const double frac = clamped - static_cast<double>(int_delay);
        const std::size_t idx0 = (write_pos - 1U - int_delay) & kMask;
        const std::size_t idxm1 = (idx0 + 1U) & kMask;
        const std::size_t idx1 = (idx0 - 1U) & kMask;
        const std::size_t idx2 = (idx0 - 2U) & kMask;
        const double ym1 = buffer[idxm1];
        const double y0 = buffer[idx0];
        const double y1 = buffer[idx1];
        const double y2 = buffer[idx2];
        const double c0 = y0;
        const double c1 = 0.5 * (y1 - ym1);
        const double c2 = ym1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
        const double c3 = 0.5 * (y2 - ym1) + 1.5 * (y0 - y1);
        return ((c3 * frac + c2) * frac + c1) * frac + c0;
    }
};

// ============================================================================
// Zero-Latency Steep Polyphase IIR Halfband Oversampler (HIIR Allpass Pairs)
// ============================================================================
// Uses classic elliptic polyphase allpass branches:
//   H(z) = 0.5 * (A0(z^2) + z^-1 * A1(z^2))
// 12th-order stage (6+6 allpass poles) yields >100 dB stopband rejection with
// <0.0005 dB passband ripple and zero added latency.
template <std::size_t HalfOrder>
struct PolyphaseBranch {
    std::array<double, HalfOrder> coeff{};
    std::array<double, HalfOrder> x1{};
    std::array<double, HalfOrder> y1{};

    void reset() noexcept {
        x1.fill(0.0);
        y1.fill(0.0);
    }

    [[nodiscard]] double process(double x) noexcept {
        double v = x;
        for (std::size_t i = 0; i < HalfOrder; ++i) {
            const double y = flush_denormal(coeff[i] * (v - y1[i]) + x1[i]);
            x1[i] = v;
            y1[i] = y;
            v = y;
        }
        return v;
    }
};

struct PolyphaseStage12 {
    // 12-coefficient HIIR elliptic halfband (transition ~0.04 fs, >100 dB rejection).
    static constexpr std::array<double, 6> kEvenCoeffs{
        0.036681502163648017,
        0.27463175937945444,
        0.56109869787919531,
        0.76974183386322703,
        0.89226081800387902,
        0.96209454837808417,
    };
    static constexpr std::array<double, 6> kOddCoeffs{
        0.13654762463195794,
        0.42313861743656711,
        0.67754004997416164,
        0.83988962484963892,
        0.9315419599631839,
        0.98781637073289585,
    };

    PolyphaseBranch<6> up_even{kEvenCoeffs, {}, {}};
    PolyphaseBranch<6> up_odd{kOddCoeffs, {}, {}};
    PolyphaseBranch<6> dn_even{kEvenCoeffs, {}, {}};
    PolyphaseBranch<6> dn_odd{kOddCoeffs, {}, {}};

    void reset() noexcept {
        up_even.reset();
        up_odd.reset();
        dn_even.reset();
        dn_odd.reset();
    }

    void upsample(double x, double& out0, double& out1) noexcept {
        out0 = up_even.process(x);
        out1 = up_odd.process(x);
    }

    [[nodiscard]] double downsample(double in0, double in1) noexcept {
        // Exact H(z) = 0.5 * (A0(z^2) * x[2n+1] + A1(z^2) * x[2n]).
        return 0.5 * (dn_even.process(in1) + dn_odd.process(in0));
    }
};

struct PolyphaseStage6 {
    // Wide-transition 6-coefficient HIIR halfband for outer 4x stage (>105 dB above 0.25*4fs).
    static constexpr std::array<double, 3> kEvenCoeffs{
        0.0457281,
        0.3712046,
        0.8229771,
    };
    static constexpr std::array<double, 3> kOddCoeffs{
        0.1710725,
        0.6061398,
        0.9502759,
    };

    PolyphaseBranch<3> up_even{kEvenCoeffs, {}, {}};
    PolyphaseBranch<3> up_odd{kOddCoeffs, {}, {}};
    PolyphaseBranch<3> dn_even{kEvenCoeffs, {}, {}};
    PolyphaseBranch<3> dn_odd{kOddCoeffs, {}, {}};

    void reset() noexcept {
        up_even.reset();
        up_odd.reset();
        dn_even.reset();
        dn_odd.reset();
    }

    void upsample(double x, double& out0, double& out1) noexcept {
        out0 = up_even.process(x);
        out1 = up_odd.process(x);
    }

    [[nodiscard]] double downsample(double in0, double in1) noexcept {
        return 0.5 * (dn_even.process(in1) + dn_odd.process(in0));
    }
};

struct PolyphaseOversampler {
    PolyphaseStage12 stage2x{};
    PolyphaseStage6 stage4x{};

    void reset() noexcept {
        stage2x.reset();
        stage4x.reset();
    }

    template <typename Fn>
    [[nodiscard]] double process(double x, OversamplingFactor factor, Fn&& nonlinear) noexcept {
        if (factor == OversamplingFactor::X1) {
            return nonlinear(x);
        }
        double u0 = 0.0, u1 = 0.0;
        stage2x.upsample(x, u0, u1);
        if (factor == OversamplingFactor::X2) {
            const double y0 = nonlinear(u0);
            const double y1 = nonlinear(u1);
            return stage2x.downsample(y0, y1);
        }
        // X4: cascade outer 2x stage on each 2x sample.
        double a0 = 0.0, a1 = 0.0, b0 = 0.0, b1 = 0.0;
        stage4x.upsample(u0, a0, a1);
        const double ya0 = nonlinear(a0);
        const double ya1 = nonlinear(a1);
        const double y0 = stage4x.downsample(ya0, ya1);

        stage4x.upsample(u1, b0, b1);
        const double yb0 = nonlinear(b0);
        const double yb1 = nonlinear(b1);
        const double y1 = stage4x.downsample(yb0, yb1);
        return stage2x.downsample(y0, y1);
    }
};

// ============================================================================
// Per-Manual 9-Contact Busbar Keyclick Shaper & Mechanical Micro-Bounce
// ============================================================================
struct KeyclickShaper {
    static constexpr std::size_t kBounceCap = 128; // >= 2.6 ms at 48 kHz
    std::array<double, kBounceCap> bounce_ring{};
    std::size_t bounce_pos{0};
    Biquad bp_wood{};
    Biquad bp_spark{};
    Biquad hp_dc{};
    FastRng rng{};

    void prepare(double fs) noexcept {
        bp_wood.set_bandpass(fs, 2150.0, 1.35);
        bp_spark.set_bandpass(fs, 4650.0, 1.75);
        hp_dc.set_highpass(fs, 420.0, 0.707);
        reset();
    }

    void reset() noexcept {
        bounce_ring.fill(0.0);
        bounce_pos = 0;
        bp_wood.reset();
        bp_spark.reset();
        hp_dc.reset();
    }

    [[nodiscard]] double process(double impulse, double level, double age_mult, double fs) noexcept {
        const double delayed_bounce = bounce_ring[bounce_pos];
        bounce_ring[bounce_pos] = 0.0;
        const double abs_imp = std::fabs(impulse);
        if (abs_imp > 1.0e-5) {
            // Schedule 1-2 realistic palladium-wire mechanical micro-bounces (~0.32 ms and ~0.68 ms).
            const double jitter = 0.85 + 0.30 * rng.next_bipolar();
            const auto d1 = std::clamp(
                static_cast<std::size_t>(std::llround(0.00032 * fs * jitter)),
                std::size_t{4}, kBounceCap - 2U);
            const auto d2 = std::clamp(
                static_cast<std::size_t>(std::llround(0.00068 * fs * jitter)),
                std::size_t{8}, kBounceCap - 2U);
            bounce_ring[(bounce_pos + d1) & (kBounceCap - 1U)] += impulse * 0.42;
            bounce_ring[(bounce_pos + d2) & (kBounceCap - 1U)] -= impulse * 0.19;
        }
        bounce_pos = (bounce_pos + 1U) & (kBounceCap - 1U);

        const double total = std::clamp(impulse + delayed_bounce, -4.5, 4.5);
        const double shaped = bp_wood.process(total) * 0.62
                            + bp_spark.process(total) * 0.38
                            + hp_dc.process(total) * 0.14;
        return shaped * level * 0.24 * age_mult;
    }
};

// ============================================================================
// M5 Multi-Stage Circuit-Modeled AO-28 Tube Preamp & Swell Network
// ============================================================================
struct Ao28Preamp {
    struct RateCoeffs {
        double att_c{0.0};
        double rel_c{0.0};
        double miller_c{0.0};
        double dc1_c{0.0};
        double flux_c{0.0};
    };

    Biquad swell_low_shelf{};
    Biquad swell_mid_dip{};
    Biquad swell_high_shelf{};

    PolyphaseOversampler oversampler{};
    std::array<RateCoeffs, 3> rate_table{}; // X1, X2, X4
    double cathode_bias_env{0.0};
    double miller_lp_state{0.0};
    double stage1_dc_state{0.0};
    double xfmr_flux_state{0.0};
    Biquad out_dc_block{};
    Biquad xfmr_body{};

    double fs_{48000.0};

    void prepare(double fs) noexcept {
        fs_ = fs;
        swell_low_shelf.set_low_shelf(fs, 190.0, 5.2);
        swell_mid_dip.set_peaking(fs, 680.0, 0.9, -1.6);
        swell_high_shelf.set_high_shelf(fs, 2950.0, 3.2);
        out_dc_block.set_highpass(fs, 20.0, 0.707);
        xfmr_body.set_peaking(fs, 155.0, 0.85, 1.4);
        constexpr std::array<double, 3> kMults{1.0, 2.0, 4.0};
        for (std::size_t idx = 0; idx < 3U; ++idx) {
            const double os_fs = fs * kMults[idx];
            rate_table[idx] = {
                1.0 - std::exp(-1.0 / (os_fs * 0.0030)),
                1.0 - std::exp(-1.0 / (os_fs * 0.0650)),
                1.0 - std::exp(-kTwoPi * 11500.0 / os_fs),
                1.0 - std::exp(-kTwoPi * 18.0 / os_fs),
                1.0 - std::exp(-kTwoPi * 210.0 / os_fs),
            };
        }
        reset();
    }

    void reset() noexcept {
        swell_low_shelf.reset();
        swell_mid_dip.reset();
        swell_high_shelf.reset();
        oversampler.reset();
        cathode_bias_env = 0.0;
        miller_lp_state = 0.0;
        stage1_dc_state = 0.0;
        xfmr_flux_state = 0.0;
        out_dc_block.reset();
        xfmr_body.reset();
    }

    [[nodiscard]] double process_swell(double x, double expr, bool contour_enabled) noexcept {
        const double e = std::clamp(expr, 0.0, 1.0);
        if (e <= 0.0) return 0.0;
        if (!contour_enabled) {
            return x * e;
        }
        const double contour_amt = 1.0 - e;
        const double contoured = swell_high_shelf.process(
            swell_mid_dip.process(swell_low_shelf.process(x)));
        const double blend = 0.68 * contour_amt;
        const double shaped = x * (1.0 - blend) + contoured * blend;
        const double swell_gain = 0.035 + 0.965 * (0.62 * e * e + 0.38 * e);
        return shaped * swell_gain;
    }

    [[nodiscard]] double process_preamp(double x, double drive, OversamplingFactor os) noexcept {
        const double d = std::clamp(drive, 0.0, 1.0);
        const auto os_idx = (os == OversamplingFactor::X4) ? std::size_t{2}
                          : (os == OversamplingFactor::X2) ? std::size_t{1} : std::size_t{0};
        const auto& rc = rate_table[os_idx];

        const double g1 = 1.05 + d * 3.10;
        const double g2 = 1.00 + d * 2.40;
        const double makeup = 1.0 / (1.0 + d * 1.55);
        const double b2 = 0.06 * d;
        const double b2_tanh = smooth_tanh(b2);
        const double flux_gain = 1.0 + 0.85 * d;
        const double flux_mix = 0.18 + 0.22 * d;

        const double y = oversampler.process(x, os, [&](double s) noexcept -> double {
            const double v1 = s * g1;
            const double abs_v1 = std::fabs(v1);
            const double env_c = abs_v1 > cathode_bias_env ? rc.att_c : rc.rel_c;
            cathode_bias_env = flush_denormal(cathode_bias_env + env_c * (abs_v1 - cathode_bias_env));

            const double bias_shift = (0.10 + 0.14 * d) + 0.16 * std::min(cathode_bias_env, 1.5);
            const double shifted1 = v1 + bias_shift;
            const double t1 = (shifted1 >= 0.0)
                ? smooth_tanh(shifted1 * 1.12)
                : (smooth_tanh(shifted1 * 0.88) / 0.88) * 0.92;
            const double t1_zero = smooth_tanh(bias_shift * 1.12);
            const double stage1_raw = t1 - t1_zero;

            stage1_dc_state = flush_denormal(stage1_dc_state + rc.dc1_c * (stage1_raw - stage1_dc_state));
            const double ac1 = stage1_raw - stage1_dc_state;
            miller_lp_state = flush_denormal(miller_lp_state + rc.miller_c * (ac1 - miller_lp_state));

            const double v2 = miller_lp_state * g2;
            const double stage2 = smooth_tanh(v2 + b2) - b2_tanh;

            xfmr_flux_state = flush_denormal(xfmr_flux_state + rc.flux_c * (stage2 - xfmr_flux_state));
            const double flux_sat = smooth_tanh(xfmr_flux_state * flux_gain) - xfmr_flux_state;
            return (stage2 + flux_sat * flux_mix) * makeup;
        });

        return xfmr_body.process(out_dc_block.process(y));
    }
};

// ============================================================================
// Physically Dispersive Accutronics/Gibbs 3-Spring Hammond Reverb Tank
// ============================================================================
struct AccutronicsSpringTank {
    static constexpr std::size_t kChirpCount = 12;
    static constexpr std::size_t kChirpCap = 128;
    static constexpr std::size_t kSpringDelayCap = 8192;

    Biquad in_hp{};
    Biquad in_lp{};
    Biquad out_voicing{};
    std::array<std::array<double, kChirpCap>, kChirpCount> chirp_buf{};
    std::array<std::size_t, kChirpCount> chirp_pos{};
    std::array<std::size_t, kChirpCount> chirp_len{};
    std::array<FractionalDelay<kSpringDelayCap>, 3> springs{};
    std::array<double, 3> spring_lp{};
    double damp_c{0.3};
    double rate_scale{1.0};
    double d0{1427.0}, d1{1789.0}, d2{2213.0};
    double lfo_phase{0.0};
    double lfo_inc{0.0};
    double fs_{48000.0};

    void prepare(double fs) noexcept {
        fs_ = fs;
        rate_scale = fs / 48000.0;
        in_hp.set_highpass(fs, 155.0, 0.75);
        in_lp.set_lowpass(fs, 3900.0, 0.72);
        out_voicing.set_peaking(fs, 1850.0, 0.85, 2.2);
        damp_c = 1.0 - std::exp(-kTwoPi * 3150.0 / fs);
        d0 = 1427.0 * rate_scale;
        d1 = 1789.0 * rate_scale;
        d2 = 2213.0 * rate_scale;
        lfo_inc = 0.41 / fs;
        static constexpr std::array<double, kChirpCount> kBaseChirpLen{
            7.0, 9.0, 11.0, 13.0, 14.0, 16.0, 17.0, 19.0, 20.0, 22.0, 23.0, 25.0};
        for (std::size_t a = 0; a < kChirpCount; ++a) {
            chirp_len[a] = std::clamp(
                static_cast<std::size_t>(std::llround(kBaseChirpLen[a] * rate_scale)),
                std::size_t{4}, kChirpCap - 2U);
        }
        reset();
    }

    void reset() noexcept {
        in_hp.reset();
        in_lp.reset();
        out_voicing.reset();
        for (auto& b : chirp_buf) b.fill(0.0);
        chirp_pos.fill(0);
        for (auto& s : springs) s.reset();
        spring_lp.fill(0.0);
        lfo_phase = 0.0;
    }

    [[nodiscard]] double process(double x, double mix, double decay) noexcept {
        const double fb = 0.36 + std::clamp(decay, 0.0, 1.0) * 0.49;

        double s = smooth_tanh(in_lp.process(in_hp.process(x)) * 1.15) * 0.87;

        for (std::size_t a = 0; a < kChirpCount; ++a) {
            const std::size_t len = chirp_len[a];
            const std::size_t pos = chirp_pos[a];
            const double delayed = chirp_buf[a][pos];
            constexpr double g = 0.62;
            const double out_ap = -g * s + delayed;
            chirp_buf[a][pos] = flush_denormal(s + g * out_ap);
            chirp_pos[a] = (pos + 1U < len) ? (pos + 1U) : 0U;
            s = out_ap;
        }

        lfo_phase += lfo_inc;
        if (lfo_phase >= 1.0) lfo_phase -= 1.0;
        const double mod = std::sin(kTwoPi * lfo_phase) * 0.38 * rate_scale;

        const double r0 = springs[0].read(d0 + mod);
        const double r1 = springs[1].read(d1 - mod * 0.8);
        const double r2 = springs[2].read(d2 + mod * 0.5);

        spring_lp[0] = flush_denormal(spring_lp[0] + damp_c * (r0 - spring_lp[0]));
        spring_lp[1] = flush_denormal(spring_lp[1] + damp_c * (r1 - spring_lp[1]));
        spring_lp[2] = flush_denormal(spring_lp[2] + damp_c * (r2 - spring_lp[2]));

        const double avg = (spring_lp[0] + spring_lp[1] + spring_lp[2]) * (2.0 / 3.0);
        const double m0 = avg - spring_lp[0];
        const double m1 = avg - spring_lp[1];
        const double m2 = avg - spring_lp[2];

        springs[0].push(s + m0 * fb);
        springs[1].push(s * 0.85 + m1 * fb);
        springs[2].push(s * 0.75 + m2 * fb);

        const double wet = out_voicing.process((spring_lp[0] + spring_lp[1] * 0.9 - spring_lp[2] * 0.8) * 0.42);
        const double clamped_mix = std::clamp(mix, 0.0, 1.0);
        return x * (1.0 - 0.32 * clamped_mix) + wet * clamped_mix;
    }
};

// ============================================================================
// M6 Leslie 122 / 147 Push-Pull 6550 Tube Power Amplifier + Output Transformer
// ============================================================================
struct Leslie6550Amp {
    struct RateCoeffs {
        double sag_att{0.0};
        double sag_rel{0.0};
        double dc_c{0.0};
        double ot_c{0.0};
    };

    PolyphaseOversampler oversampler{};
    std::array<RateCoeffs, 3> rate_table{};
    double sag_env{0.0};
    double pi_dc_state{0.0};
    double ot_flux_state{0.0};
    Biquad dc_block{};
    Biquad model147_hp{};
    Biquad model147_mid{};
    Biquad model147_air{};
    double fs_{48000.0};

    void prepare(double fs) noexcept {
        fs_ = fs;
        dc_block.set_highpass(fs, 26.0, 0.707);
        model147_hp.set_highpass(fs, 42.0, 0.707);
        model147_mid.set_peaking(fs, 2500.0, 0.95, 2.8);
        model147_air.set_peaking(fs, 4700.0, 1.1, 1.6);
        constexpr std::array<double, 3> kMults{1.0, 2.0, 4.0};
        for (std::size_t idx = 0; idx < 3U; ++idx) {
            const double os_fs = fs * kMults[idx];
            rate_table[idx] = {
                1.0 - std::exp(-1.0 / (os_fs * 0.0045)),
                1.0 - std::exp(-1.0 / (os_fs * 0.0850)),
                1.0 - std::exp(-kTwoPi * 20.0 / os_fs),
                1.0 - std::exp(-kTwoPi * 165.0 / os_fs),
            };
        }
        reset();
    }

    void reset() noexcept {
        oversampler.reset();
        sag_env = 0.0;
        pi_dc_state = 0.0;
        ot_flux_state = 0.0;
        dc_block.reset();
        model147_hp.reset();
        model147_mid.reset();
        model147_air.reset();
    }

    [[nodiscard]] double process(double x, double drive, bool is_147, OversamplingFactor os) noexcept {
        const double d = std::clamp(drive, 0.0, 1.0);
        const auto os_idx = (os == OversamplingFactor::X4) ? std::size_t{2}
                          : (os == OversamplingFactor::X2) ? std::size_t{1} : std::size_t{0};
        const auto& rc = rate_table[os_idx];

        const double pre_gain = (is_147 ? 1.52 : 1.05) * (1.0 + d * 4.4);
        const double makeup = 1.0 / ((is_147 ? 1.18 : 1.0) * (1.0 + d * 1.28));
        const double pi_gain = 1.0 + 0.55 * d;
        const double pi_bias = 0.05 * d;
        const double pi_bias_tanh = smooth_tanh(pi_bias);
        const double ot_gain = 1.0 + 0.75 * d;
        const double ot_mix = 0.16 + 0.18 * d;

        const double y = oversampler.process(x, os, [&](double s) noexcept -> double {
            const double pi_in = s * pi_gain;
            const double pi_raw = smooth_tanh(pi_in + pi_bias) - pi_bias_tanh;
            pi_dc_state = flush_denormal(pi_dc_state + rc.dc_c * (pi_raw - pi_dc_state));
            const double pi_out = pi_raw - pi_dc_state;

            const double v_in = pi_out * pre_gain;
            const double abs_v = std::fabs(v_in);
            const double sc = abs_v > sag_env ? rc.sag_att : rc.sag_rel;
            sag_env = flush_denormal(sag_env + sc * (abs_v - sag_env));
            const double rail = 1.0 / (1.0 + 0.24 * d * std::min(sag_env, 2.5));

            const double scaled = v_in * rail;
            const double push_pull = scaled / std::sqrt(1.0 + scaled * scaled * 0.92);

            ot_flux_state = flush_denormal(ot_flux_state + rc.ot_c * (push_pull - ot_flux_state));
            const double ot_warm = smooth_tanh(ot_flux_state * ot_gain) - ot_flux_state;
            return (push_pull + ot_warm * ot_mix) * makeup;
        });

        double out_s = dc_block.process(y);
        if (is_147) {
            out_s = model147_air.process(model147_mid.process(model147_hp.process(out_s)));
        }
        return out_s;
    }
};

// ============================================================================
// M7 Physical Leslie 122/147 Drivers, 3D Dual-Rotor & Plywood Cabinet Acoustics
// ============================================================================
struct LeslieCabinetAcoustics {
    Biquad v21_throat{};
    Biquad v21_rolloff{};
    Biquad woofer_hp{};
    Biquad woofer_port{};
    Biquad woofer_body{};
    Biquad woofer_cone_lp{};

    double horn_angle{0.08};
    double drum_angle{0.31};
    double horn_hz{0.80};
    double drum_hz{0.67};
    double flutter_phase{0.0};

    OnePole horn_band_split{};

    FractionalDelay<2048> horn_delay_lo{};
    FractionalDelay<2048> horn_delay_hi{};
    FractionalDelay<2048> drum_delay{};

    OnePole horn_baffle_l{};
    OnePole horn_baffle_r{};
    OnePole drum_baffle_l{};
    OnePole drum_baffle_r{};
    OnePole cab_refl_l{};
    OnePole cab_refl_r{};

    double fs_{48000.0};
    double dt_{1.0 / 48000.0};
    double inv_c_fs_{48000.0 / 343.0};
    double split_alpha_{0.27};
    double wood_alpha_{0.29};
    double brake_alpha_{0.00017};
    double r1_off_{74.4}, r2_off_{127.2}, r3_off_{184.8};
    bool cached_is_147{false};

    void prepare(double fs, bool is_147) noexcept {
        fs_ = fs;
        dt_ = 1.0 / fs;
        inv_c_fs_ = fs / 343.0;
        split_alpha_ = 1.0 - std::exp(-kTwoPi * 2400.0 / fs);
        wood_alpha_ = 1.0 - std::exp(-kTwoPi * 2650.0 / fs);
        brake_alpha_ = 1.0 - std::exp(-dt_ / 0.12);
        r1_off_ = 0.00155 * fs;
        r2_off_ = 0.00265 * fs;
        r3_off_ = 0.00385 * fs;
        cached_is_147 = is_147;
        v21_throat.set_peaking(fs, 2150.0, 1.15, 2.5);
        v21_rolloff.set_lowpass(fs, is_147 ? 6900.0 : 6100.0, 0.68);
        woofer_hp.set_highpass(fs, 32.0, 0.707);
        woofer_port.set_peaking(fs, 85.0, 1.25, 2.3);
        woofer_body.set_peaking(fs, 215.0, 1.35, 1.9);
        woofer_cone_lp.set_lowpass(fs, 960.0, 0.707);
        reset();
    }

    void update_model(bool is_147) noexcept {
        if (is_147 != cached_is_147 && fs_ > 0.0) {
            cached_is_147 = is_147;
            v21_rolloff.set_lowpass(fs_, is_147 ? 6900.0 : 6100.0, 0.68);
        }
    }

    void reset() noexcept {
        v21_throat.reset();
        v21_rolloff.reset();
        woofer_hp.reset();
        woofer_port.reset();
        woofer_body.reset();
        woofer_cone_lp.reset();
        horn_angle = 0.08;
        drum_angle = 0.31;
        horn_hz = 0.80;
        drum_hz = 0.67;
        flutter_phase = 0.0;
        horn_band_split.reset();
        horn_delay_lo.reset();
        horn_delay_hi.reset();
        drum_delay.reset();
        horn_baffle_l.reset();
        horn_baffle_r.reset();
        drum_baffle_l.reset();
        drum_baffle_r.reset();
        cab_refl_l.reset();
        cab_refl_r.reset();
    }

    void process(double treble_volts,
                 double bass_volts,
                 LeslieSpeed speed,
                 double rise_time,
                 double fall_time,
                 double mic_distance,
                 double mic_spread,
                 double horn_drum_balance,
                 double& out_l,
                 double& out_r) noexcept {
        double horn_drv = v21_rolloff.process(v21_throat.process(treble_volts));
        horn_drv = smooth_tanh(horn_drv * 0.72) * 1.38;

        double drum_drv = woofer_cone_lp.process(
            woofer_body.process(woofer_port.process(woofer_hp.process(bass_volts))));
        drum_drv = smooth_tanh(drum_drv * 0.68) * 1.46;

        const double horn_target = (speed == LeslieSpeed::Fast) ? 6.67
                                 : (speed == LeslieSpeed::Slow) ? 0.80 : 0.0;
        const double drum_target = (speed == LeslieSpeed::Fast) ? 5.70
                                 : (speed == LeslieSpeed::Slow) ? 0.67 : 0.0;
        const double rise_scale = 0.5 + std::clamp(rise_time, 0.0, 1.0) * 1.5;
        const double fall_scale = 0.5 + std::clamp(fall_time, 0.0, 1.0) * 1.5;

        const double horn_tau = (horn_target >= horn_hz) ? (0.82 * rise_scale) : (1.18 * fall_scale);
        const double drum_tau = (drum_target >= drum_hz) ? (4.90 * rise_scale) : (6.10 * fall_scale);

        // Accurate first-order Taylor for dt/tau << 1 (dt/tau < 5e-4, accuracy < 1e-7, zero std::exp).
        const double h_alpha = dt_ / std::max(0.05, horn_tau);
        const double d_alpha = dt_ / std::max(0.05, drum_tau);
        horn_hz += h_alpha * (horn_target - horn_hz);
        drum_hz += d_alpha * (drum_target - drum_hz);
        if (speed == LeslieSpeed::Stop && horn_hz < 0.02) horn_hz = 0.0;
        if (speed == LeslieSpeed::Stop && drum_hz < 0.02) drum_hz = 0.0;

        flutter_phase += 0.37 * dt_;
        if (flutter_phase >= 1.0) flutter_phase -= 1.0;
        const double flutter = 1.0 + 0.003 * std::sin(kTwoPi * flutter_phase);

        if (speed == LeslieSpeed::Stop && horn_hz == 0.0) {
            double diff = 0.08 - horn_angle;
            if (diff > 0.5) diff -= 1.0;
            if (diff < -0.5) diff += 1.0;
            horn_angle += diff * brake_alpha_;
        } else {
            horn_angle += horn_hz * flutter * dt_;
        }
        if (horn_angle >= 1.0) horn_angle -= 1.0;
        if (horn_angle < 0.0) horn_angle += 1.0;

        drum_angle += drum_hz * (2.0 - flutter) * dt_;
        if (drum_angle >= 1.0) drum_angle -= 1.0;

        const double horn_lo = horn_band_split.process(horn_drv, split_alpha_);
        const double horn_hi = horn_drv - horn_lo;

        horn_delay_lo.push(horn_lo);
        horn_delay_hi.push(horn_hi);
        drum_delay.push(drum_drv);

        const double dist_m = 0.28 + std::clamp(mic_distance, 0.0, 1.0) * 1.22;
        const double spread = std::clamp(mic_spread, 0.0, 1.0);
        const double half_ang_h = 0.5 * spread * kPi;
        const double half_ang_d = 0.5 * (spread * 0.45) * kPi;

        const double ha = horn_angle * kTwoPi;
        const double da = drum_angle * kTwoPi;
        const double cos_ha = std::cos(ha), sin_ha = std::sin(ha);
        const double cos_da = std::cos(da), sin_da = std::sin(da);
        const double cos_mh = std::cos(half_ang_h), sin_mh = std::sin(half_ang_h);
        const double cos_md = std::cos(half_ang_d), sin_md = std::sin(half_ang_d);

        // Angle-addition identities save 4 trig calls per sample!
        const double cos_hl = cos_ha * cos_mh + sin_ha * sin_mh;
        const double cos_hr = cos_ha * cos_mh - sin_ha * sin_mh;
        const double cos_dl = cos_da * cos_md + sin_da * sin_md;
        const double cos_dr = cos_da * cos_md - sin_da * sin_md;

        constexpr double kHornR = 0.19;
        constexpr double kDrumR = 0.165;
        const double d2h = dist_m * dist_m + kHornR * kHornR;
        const double d2d = dist_m * dist_m + kDrumR * kDrumR;
        const double dist_hl = std::sqrt(d2h - 2.0 * dist_m * kHornR * cos_hl);
        const double dist_hr = std::sqrt(d2h - 2.0 * dist_m * kHornR * cos_hr);
        const double dist_dl = std::sqrt(d2d - 2.0 * dist_m * kDrumR * cos_dl);
        const double dist_dr = std::sqrt(d2d - 2.0 * dist_m * kDrumR * cos_dr);

        const double del_hl = dist_hl * inv_c_fs_;
        const double del_hr = dist_hr * inv_c_fs_;
        const double del_dl = dist_dl * inv_c_fs_;
        const double del_dr = dist_dr * inv_c_fs_;

        const double att_hl = dist_m / std::max(0.12, dist_hl);
        const double att_hr = dist_m / std::max(0.12, dist_hr);
        const double att_dl = dist_m / std::max(0.12, dist_dl);
        const double att_dr = dist_m / std::max(0.12, dist_dr);

        // Chebyshev T4(cos x) = 8*c^4 - 8*c^2 + 1 gives exact cos(4x) with ZERO trig calls!
        const double c_hl2 = cos_hl * cos_hl;
        const double c_hr2 = cos_hr * cos_hr;
        const double cos4_l = 8.0 * c_hl2 * c_hl2 - 8.0 * c_hl2 + 1.0;
        const double cos4_r = 8.0 * c_hr2 * c_hr2 - 8.0 * c_hr2 + 1.0;
        const double louver_l = 1.0 - 0.11 * (0.5 - 0.5 * cos4_l);
        const double louver_r = 1.0 - 0.11 * (0.5 - 0.5 * cos4_r);

        const double fwd_hl = 0.5 + 0.5 * cos_hl;
        const double fwd_hr = 0.5 + 0.5 * cos_hr;
        const double rear_hl = 0.5 - 0.5 * cos_hl;
        const double rear_hr = 0.5 - 0.5 * cos_hr;

        const double dir_lo_l = (0.68 + 0.32 * cos_hl) * louver_l;
        const double dir_lo_r = (0.68 + 0.32 * cos_hr) * louver_r;
        const double dir_hi_l = (0.20 + 0.80 * fwd_hl * fwd_hl + 0.11 * rear_hl * rear_hl) * louver_l;
        const double dir_hi_r = (0.20 + 0.80 * fwd_hr * fwd_hr + 0.11 * rear_hr * rear_hr) * louver_r;

        const double direct_hl = (horn_delay_lo.read(del_hl) * dir_lo_l
                                + horn_delay_hi.read(del_hl) * dir_hi_l) * att_hl;
        const double direct_hr = (horn_delay_lo.read(del_hr) * dir_lo_r
                                + horn_delay_hi.read(del_hr) * dir_hi_r) * att_hr;

        const double baffle_c_l = std::clamp(0.24 + 0.72 * fwd_hl, 0.14, 0.96);
        const double baffle_c_r = std::clamp(0.24 + 0.72 * fwd_hr, 0.14, 0.96);
        const double hl_dir = horn_baffle_l.process(direct_hl, baffle_c_l);
        const double hr_dir = horn_baffle_r.process(direct_hr, baffle_c_r);

        // Internal plywood cabinet wall early reflections (opposite/side horn radiation).
        const double r1_del = del_hl + r1_off_;
        const double r2_del = del_hr + r2_off_;
        const double r3_del = 0.5 * (del_hl + del_hr) + r3_off_;
        const double sin_hl = sin_ha * cos_mh - cos_ha * sin_mh;
        const double sin_hr = sin_ha * cos_mh + cos_ha * sin_mh;
        // cos(theta + 2.15) = -0.54735*cos - 0.83690*sin (zero extra trig!).
        const double side_l = 0.5 + 0.5 * (-0.54735 * cos_hl - 0.83690 * sin_hl);
        const double side_r = 0.5 + 0.5 * (-0.54735 * cos_hr + 0.83690 * sin_hr);
        const double refl_raw_l = (horn_delay_lo.read(r1_del) + 0.45 * horn_delay_hi.read(r1_del)) * (0.45 + 0.55 * side_l)
                                + horn_delay_lo.read(r3_del) * 0.40;
        const double refl_raw_r = (horn_delay_lo.read(r2_del) + 0.45 * horn_delay_hi.read(r2_del)) * (0.45 + 0.55 * side_r)
                                + horn_delay_lo.read(r3_del) * 0.40;
        const double cab_l = cab_refl_l.process(refl_raw_l, wood_alpha_);
        const double cab_r = cab_refl_r.process(refl_raw_r, wood_alpha_);
        const double refl_mix = 0.24 + 0.22 * std::clamp(mic_distance, 0.0, 1.0);

        const double hl = hl_dir + cab_l * refl_mix;
        const double hr = hr_dir + cab_r * refl_mix;

        const double dl_raw = drum_delay.read(del_dl) * (0.68 + 0.32 * cos_dl) * att_dl;
        const double dr_raw = drum_delay.read(del_dr) * (0.68 + 0.32 * cos_dr) * att_dr;
        const double dl_alpha = std::clamp(0.32 + 0.50 * (0.5 + 0.5 * cos_dl), 0.18, 0.90);
        const double dr_alpha = std::clamp(0.32 + 0.50 * (0.5 + 0.5 * cos_dr), 0.18, 0.90);
        const double dl = drum_baffle_l.process(dl_raw, dl_alpha);
        const double dr = drum_baffle_r.process(dr_raw, dr_alpha);

        const double h_gain = std::clamp(horn_drum_balance * 2.0, 0.0, 1.6);
        const double d_gain = std::clamp((1.0 - horn_drum_balance) * 2.0, 0.0, 1.6);
        out_l = hl * h_gain + dl * d_gain;
        out_r = hr * h_gain + dr * d_gain;
    }
};

// ============================================================================
// Post-Leslie 8-Channel Modulated Studio Room FDN + Stereo Early Reflections
// ============================================================================
struct StudioRoomFdn {
    static constexpr std::size_t kEarlyCap = 4096;
    static constexpr std::size_t kFdnCap = 16384;

    FractionalDelay<kEarlyCap> early_l{};
    FractionalDelay<kEarlyCap> early_r{};
    std::array<FractionalDelay<kFdnCap>, 8> fdn{};
    std::array<double, 8> lp{};
    std::array<double, 8> hp{};
    double lfo1{0.0};
    double lfo2{0.31};
    double lfo1_inc{0.0};
    double lfo2_inc{0.0};
    double damp_hp_{0.01};
    double cached_size_{-1.0};
    double damp_lp_{0.45};
    double rate_scale_{1.0};
    double fs_{48000.0};

    void prepare(double fs) noexcept {
        fs_ = fs;
        rate_scale_ = fs / 48000.0;
        lfo1_inc = 0.53 / fs;
        lfo2_inc = 0.71 / fs;
        damp_hp_ = 1.0 - std::exp(-kTwoPi * 75.0 / fs);
        cached_size_ = -1.0;
        reset();
    }

    void reset() noexcept {
        early_l.reset();
        early_r.reset();
        for (auto& d : fdn) d.reset();
        lp.fill(0.0);
        hp.fill(0.0);
        lfo1 = 0.0;
        lfo2 = 0.31;
    }

    void process(double in_l, double in_r, double mix, double size,
                 double& out_l, double& out_r) noexcept {
        const double clamped_size = std::clamp(size, 0.0, 1.0);
        if (clamped_size != cached_size_) {
            cached_size_ = clamped_size;
            damp_lp_ = 1.0 - std::exp(-kTwoPi * (5800.0 - 2000.0 * clamped_size) / fs_);
        }
        const double size_scale = (0.58 + clamped_size * 0.92) * rate_scale_;

        early_l.push(in_l);
        early_r.push(in_r);
        const double er_l = early_l.read(341.0 * size_scale) * 0.34
                          + early_r.read(547.0 * size_scale) * 0.28
                          + early_l.read(919.0 * size_scale) * 0.22;
        const double er_r = early_r.read(389.0 * size_scale) * 0.34
                          + early_l.read(613.0 * size_scale) * 0.28
                          + early_r.read(997.0 * size_scale) * 0.22;

        lfo1 += lfo1_inc;
        if (lfo1 >= 1.0) lfo1 -= 1.0;
        lfo2 += lfo2_inc;
        if (lfo2 >= 1.0) lfo2 -= 1.0;
        const double mod_a = std::sin(kTwoPi * lfo1) * 0.65 * rate_scale_;
        const double mod_b = std::cos(kTwoPi * lfo2) * 0.65 * rate_scale_;

        static constexpr std::array<double, 8> kBaseLen{
            1117.0, 1399.0, 1667.0, 2011.0, 2311.0, 2677.0, 3023.0, 3413.0};
        const std::array<double, 8> mods{
            mod_a, -mod_a, mod_b, -mod_b, mod_a * 0.7, -mod_b * 0.7, mod_b * 0.5, -mod_a * 0.5};

        const double fb = 0.46 + clamped_size * 0.42;

        std::array<double, 8> d{};
        for (std::size_t c = 0; c < 8U; ++c) {
            const double raw = fdn[c].read(kBaseLen[c] * size_scale + mods[c]);
            lp[c] = flush_denormal(lp[c] + damp_lp_ * (raw - lp[c]));
            hp[c] = flush_denormal(hp[c] + damp_hp_ * (lp[c] - hp[c]));
            d[c] = lp[c] - hp[c];
        }

        const double a0 = d[0] + d[1], a1 = d[0] - d[1];
        const double a2 = d[2] + d[3], a3 = d[2] - d[3];
        const double a4 = d[4] + d[5], a5 = d[4] - d[5];
        const double a6 = d[6] + d[7], a7 = d[6] - d[7];

        const double b0 = a0 + a2, b1 = a1 + a3, b2 = a0 - a2, b3 = a1 - a3;
        const double b4 = a4 + a6, b5 = a5 + a7, b6 = a4 - a6, b7 = a5 - a7;

        constexpr double kInvSqrt8 = 0.35355339059327376;
        const std::array<double, 8> h{
            (b0 + b4) * kInvSqrt8, (b1 + b5) * kInvSqrt8,
            (b2 + b6) * kInvSqrt8, (b3 + b7) * kInvSqrt8,
            (b0 - b4) * kInvSqrt8, (b1 - b5) * kInvSqrt8,
            (b2 - b6) * kInvSqrt8, (b3 - b7) * kInvSqrt8,
        };

        const double feed_l = (in_l + er_l * 0.45) * 0.35;
        const double feed_r = (in_r + er_r * 0.45) * 0.35;
        fdn[0].push(h[0] * fb + feed_l);
        fdn[1].push(h[1] * fb + feed_r);
        fdn[2].push(h[2] * fb + feed_l * 0.85);
        fdn[3].push(h[3] * fb + feed_r * 0.85);
        fdn[4].push(h[4] * fb - feed_l * 0.70);
        fdn[5].push(h[5] * fb - feed_r * 0.70);
        fdn[6].push(h[6] * fb + feed_l * 0.55);
        fdn[7].push(h[7] * fb + feed_r * 0.55);

        const double tail_l = (d[0] + d[2] - d[4] + d[6]) * 0.35;
        const double tail_r = (d[1] + d[3] - d[5] + d[7]) * 0.35;
        const double wet_l = er_l * 0.42 + tail_l * 0.78;
        const double wet_r = er_r * 0.42 + tail_r * 0.78;

        const double m = std::clamp(mix, 0.0, 1.0);
        out_l = in_l * (1.0 - 0.25 * m) + wet_l * m;
        out_r = in_r * (1.0 - 0.25 * m) + wet_r * m;
    }
};

// ============================================================================
// Transparent Soft-Knee Stereo Mastering Peak Limiter (-0.3 dBFS Ceiling)
// ============================================================================
struct SmoothStereoLimiter {
    double gain{1.0};
    double att_{0.1};
    double rel_{0.0003};

    void prepare(double fs) noexcept {
        const double dt = 1.0 / fs;
        att_ = 1.0 - std::exp(-dt / 0.00018);
        rel_ = 1.0 - std::exp(-dt / 0.075);
        reset();
    }

    void reset() noexcept { gain = 1.0; }

    void process(double& l, double& r) noexcept {
        constexpr double kCeiling = 0.966; // -0.3 dBFS
        const double peak = std::max(std::fabs(l), std::fabs(r));
        const double target = peak > kCeiling ? (kCeiling / peak) : 1.0;
        const double c = target < gain ? att_ : rel_;
        gain += c * (target - gain);

        l *= gain;
        r *= gain;
        auto soft_ceil = [](double v) noexcept -> double {
            const double av = std::fabs(v);
            if (av <= 0.94) return v;
            const double over = (av - 0.94) / 0.045;
            const double shaped = 0.94 + 0.045 * smooth_tanh(over);
            return v >= 0.0 ? shaped : -shaped;
        };
        l = soft_ceil(l);
        r = soft_ceil(r);
    }
};

} // namespace hammond::dsp
