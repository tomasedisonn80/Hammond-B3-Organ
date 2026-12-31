#pragma once

// Inline exp, log and pow for the valve laws, which call them many times per
// sample. Relative error is below 1e-10 over the ranges the circuits use.

#include <bit>
#include <cstdint>

namespace hammond::dsp {

// |x| must stay below 700.
[[nodiscard]] inline double fast_exp(double x) noexcept {
    // Adding 1.5 * 2^52 leaves the nearest integer to x/ln2 in the low bits.
    constexpr double kShifter = 6755399441055744.0;
    const double shifted = x * 1.4426950408889634 + kShifter;
    const double k = shifted - kShifter;
    const double r = (x - k * 0.693145751953125) - k * 1.4286068203094173e-6;
    const double p =
        1.0 + r * (1.0 + r * (1.0 / 2 + r * (1.0 / 6 + r * (1.0 / 24 + r * (1.0 / 120 +
        r * (1.0 / 720 + r * (1.0 / 5040 + r * (1.0 / 40320 + r * (1.0 / 362880)))))))));
    const std::uint64_t scale = (std::bit_cast<std::uint64_t>(shifted) + 1023U) << 52U;
    return p * std::bit_cast<double>(scale);
}

// x must be a positive normal number.
[[nodiscard]] inline double fast_log(double x) noexcept {
    const auto bits = std::bit_cast<std::uint64_t>(x);
    // Split into 2^k * m with m in [sqrt(1/2), sqrt(2)).
    constexpr std::uint64_t kSqrtHalf = 0x3FE6A09E667F3BCDULL;
    const std::uint64_t offset = bits - kSqrtHalf;
    const auto k = static_cast<double>(static_cast<std::int64_t>(offset) >> 52);
    const double m = std::bit_cast<double>(bits - (offset & 0xFFF0000000000000ULL));
    const double s = (m - 1.0) / (m + 1.0);
    const double s2 = s * s;
    const double series =
        2.0 + s2 * (2.0 / 3 + s2 * (2.0 / 5 + s2 * (2.0 / 7 + s2 * (2.0 / 9 +
        s2 * (2.0 / 11 + s2 * (2.0 / 13))))));
    return k * 0.69314718055994531 + s * series;
}

[[nodiscard]] inline double fast_pow(double base, double exponent) noexcept {
    return fast_exp(exponent * fast_log(base));
}

// log(1 + e) for e >= 0, keeping the precision of small e.
[[nodiscard]] inline double fast_log1p(double e) noexcept {
    if (e < 1.0e-3) return e * (1.0 - e * (0.5 - e * (1.0 / 3 - e * 0.25)));
    return fast_log(1.0 + e);
}

} // namespace hammond::dsp
