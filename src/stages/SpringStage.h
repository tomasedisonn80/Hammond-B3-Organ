#pragma once

// Spring reverb, ahead of the Leslie.

#include "Smoothing.h"
#include "../dsp/SpringReverb.h"
#include "hammond/ProductionParams.h"

namespace hammond::stages {

struct SpringStage {
    dsp::AccutronicsSpringTank tank{};
    Smoothed mix{}, decay{};

    void prepare(double fs) noexcept {
        tank.prepare(fs);
        mix.prepare(fs);
        decay.prepare(fs);
    }
    void set(const ExtendedSettings& s) noexcept {
        mix.target = (s.spring_reverb_enabled && s.spring_reverb_mix > 0.001)
                         ? s.spring_reverb_mix : 0.0;
        decay.target = s.spring_reverb_decay;
    }
    void snap() noexcept { mix.snap(); decay.snap(); }

    [[nodiscard]] double process(double x) noexcept {
        const double m = mix.next();
        const double d = decay.next();
        return m > 0.0 ? tank.process(x, m, d) : x;
    }
};

} // namespace hammond::stages
