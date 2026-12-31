#pragma once

// Swell pedal network and AO-28 preamplifier.

#include "Smoothing.h"
#include "../dsp/Preamp.h"
#include "hammond/ProductionParams.h"

namespace hammond::stages {

struct PreampStage {
    dsp::Ao28Preamp amp{};
    dsp::Ao28Preamp outgoing{};
    Smoothed expression{}, contour{}, enabled{}, drive{};
    Fade oversampling_fade{};
    OversamplingFactor os{OversamplingFactor::X2};
    OversamplingFactor previous_os{OversamplingFactor::X2};
    OversamplingFactor requested_os{OversamplingFactor::X2};

    void prepare(double fs) noexcept {
        amp.prepare(fs);
        for (Smoothed* s : {&expression, &contour, &enabled, &drive}) s->prepare(fs);
        oversampling_fade.prepare(fs);
    }

    void set(const ExtendedSettings& s) noexcept {
        contour.target = s.ao28_swell_contour ? 1.0 : 0.0;
        enabled.target = s.ao28_enabled ? 1.0 : 0.0;
        drive.target = s.ao28_drive;
        requested_os = s.oversampling;
    }

    void snap() noexcept {
        for (Smoothed* s : {&expression, &contour, &enabled, &drive}) s->snap();
        os = previous_os = requested_os;
        oversampling_fade.finish();
    }

    [[nodiscard]] double process(double x) noexcept {
        const double swelled = amp.process_swell(x, expression.next(), contour.next());
        const double mix = enabled.next();
        const double d = drive.next();
        if (requested_os != os && !oversampling_fade.active()) {
            outgoing = amp;
            previous_os = os;
            os = requested_os;
            oversampling_fade.start();
        }
        if (mix <= 0.0) return swelled;
        double y = amp.process_preamp(swelled, d, os);
        if (oversampling_fade.active()) {
            const double old = outgoing.process_preamp(swelled, d, previous_os);
            y = old + oversampling_fade.gain() * (y - old);
        }
        return swelled + mix * (y - swelled);
    }
};

} // namespace hammond::stages
