#pragma once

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

    // Lowpass whose magnitude follows the analog prototype up to Nyquist, so it
    // sounds the same at every host sample rate. set_lowpass() pinches toward
    // zero at Nyquist, which darkens the top octave at 44.1/48 kHz.
    // Design: M. Vicanek, "Matched Second Order Digital Filters" (2016).
    void set_matched_lowpass(double fs, double fc, double q) noexcept {
        const double w0 = kTwoPi * std::clamp(fc, 20.0, fs * 0.45) / fs;
        const double zeta = 1.0 / (2.0 * q);
        const double decay = std::exp(-zeta * w0);
        a1 = zeta <= 1.0 ? -2.0 * decay * std::cos(std::sqrt(1.0 - zeta * zeta) * w0)
                         : -2.0 * decay * std::cosh(std::sqrt(zeta * zeta - 1.0) * w0);
        a2 = decay * decay;
        const double s = std::sin(0.5 * w0);
        const double phi1 = s * s;
        const double phi0 = 1.0 - phi1;
        const double sum = 1.0 + a1 + a2; // the DC denominator
        const double alt = 1.0 - a1 + a2; // the Nyquist denominator
        const double r1 = (sum * sum * phi0 + alt * alt * phi1 -
                           4.0 * a2 * 4.0 * phi0 * phi1) * q * q;
        const double nyquist = std::sqrt(std::max(0.0, (r1 - sum * sum * phi0) / phi1));
        b0 = 0.5 * (sum + nyquist);
        b1 = sum - b0;
        b2 = 0.0;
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

} // namespace hammond::dsp
