#pragma once

#include "../dsp/Common.h"

namespace hammond::stages {

// One-pole parameter smoother. It lands exactly on its target, so a settled
// stage computes the same values as an unsmoothed one.
struct Smoothed {
    double value{0.0};
    double target{0.0};
    double alpha{1.0};

    void prepare(double fs, double seconds = 0.010) noexcept {
        alpha = 1.0 - std::exp(-1.0 / (fs * seconds));
    }
    void snap() noexcept { value = target; }
    [[nodiscard]] bool moving() const noexcept { return value != target; }
    double next() noexcept {
        if (value != target) {
            value += alpha * (target - value);
            if (std::fabs(target - value) < 1.0e-5) value = target;
        }
        return value;
    }
};

// Declicks a discrete switch: run the old and new variants side by side and
// take `old + gain() * (new - old)` while active().
struct Fade {
    double position{1.0};
    double step{0.01};

    void prepare(double fs) noexcept { step = 1.0 / (fs * 0.015); position = 1.0; }
    void start() noexcept { position = 0.0; }
    void finish() noexcept { position = 1.0; }
    [[nodiscard]] bool active() const noexcept { return position < 1.0; }
    double gain() noexcept {
        position = std::min(1.0, position + step);
        return position;
    }
};

// Filter coefficients follow a moving parameter once per this many samples.
inline constexpr unsigned kControlInterval = 16;

} // namespace hammond::stages
