#pragma once

// Spring reverb, ahead of the Leslie.

#include "Smoothing.h"
#include "../dsp/SpringReverb.h"
#include "hammond/ProductionParams.h"

namespace hammond::stages {

struct SpringStage {
    dsp::SpringTank tank{};
    Smoothed mix{}, decay{};
    bool ringing{false};

    void prepare(double fs) noexcept {
        tank.prepare(fs);
        ringing = false;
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
        if (m > 0.0) {
            ringing = true;
            return tank.process(x, m, d);
        }
        // Switched off: empty the springs so no old tail comes back later.
        if (ringing) {
            tank.reset();
            ringing = false;
        }
        return x;
    }
};

} // namespace hammond::stages
