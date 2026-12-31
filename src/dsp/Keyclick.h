#pragma once

#include "Common.h"

namespace hammond::dsp {

// ============================================================================
// Per-Manual 9-Contact Busbar Keyclick Shaper & Mechanical Micro-Bounce
// ============================================================================
struct KeyclickShaper {
    static constexpr std::size_t kBounceCap = 512; // >= 1.3 ms at 384 kHz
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

} // namespace hammond::dsp
