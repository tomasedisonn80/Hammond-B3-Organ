#pragma once

#include "Common.h"

namespace hammond::dsp {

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
