#pragma once

#include "Common.h"

namespace hammond::dsp {

// ============================================================================
// Stereo-linked peak limiter, zero latency.
// ============================================================================
// The detector holds each peak for longer than half a period of the lowest
// pedal note, so the gain stays flat across a sustained tone instead of
// following its waveform, which would distort it. Only an onset that outruns the
// attack reaches the soft ceiling.
struct SmoothStereoLimiter {
    double gain{1.0};
    double envelope{0.0};
    double att_{0.1};
    double rel_{0.0003};
    std::uint32_t hold_{0};
    std::uint32_t hold_samples_{1200};

    void prepare(double fs) noexcept {
        const double dt = 1.0 / fs;
        att_ = 1.0 - std::exp(-dt / 0.00018);
        rel_ = 1.0 - std::exp(-dt / 0.120);
        hold_samples_ = static_cast<std::uint32_t>(fs * 0.025);
        reset();
    }

    void reset() noexcept {
        gain = 1.0;
        envelope = 0.0;
        hold_ = 0;
    }

    void process(double& l, double& r) noexcept {
        // The gain ceiling sits at the soft ceiling's knee (-0.54 dBFS), so a
        // held tone under limiting is not waveshaped.
        constexpr double kCeiling = 0.94;
        const double peak = std::max(std::fabs(l), std::fabs(r));
        if (peak >= envelope) {
            envelope = peak;
            hold_ = hold_samples_;
        } else if (hold_ > 0U) {
            --hold_;
        } else {
            envelope = flush_denormal(envelope + rel_ * (peak - envelope));
        }
        const double target = envelope > kCeiling ? (kCeiling / envelope) : 1.0;
        // The envelope already shapes the release; only the attack is smoothed.
        gain = target < gain ? gain + att_ * (target - gain) : target;

        l *= gain;
        r *= gain;
        auto soft_ceil = [](double v) noexcept -> double {
            const double av = std::fabs(v);
            if (av <= kCeiling) return v;
            const double over = (av - kCeiling) / 0.045;
            const double shaped = kCeiling + 0.045 * smooth_tanh(over);
            return v >= 0.0 ? shaped : -shaped;
        };
        l = soft_ceil(l);
        r = soft_ceil(r);
    }
};

} // namespace hammond::dsp
