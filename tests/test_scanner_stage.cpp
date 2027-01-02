// The scanner stage: it turns with the generator's shaft, and a setting changed
// while both tablets are off is in place when one is switched on.

#include "TestSupport.h"
#include "../src/stages/ScannerStage.h"

#include <cmath>
#include <memory>

int main() {
    using namespace hammond;
    constexpr double rate = 48000.0;
    const auto make = [&](bool on, ScannerMode mode) {
        auto stage = std::make_unique<stages::ScannerStage>();
        CHECK(stage->prepare(rate) == Status::Ok);
        ExtendedSettings s{};
        s.vibrato_upper = on;
        s.vibrato_lower = false;
        s.scanner_mode = mode;
        stage->set(s);
        stage->snap();
        return stage;
    };
    const auto tone = [&](int n) { return std::sin(0.13 * n); };

    // Half speed turns half as far; a stopped shaft does not turn at all.
    for (const bool on : {false, true}) {
        auto stage = make(on, ScannerMode::C3);
        for (int n = 0; n < 1000; ++n) (void)stage->process(tone(n), 0.0, 0.0, 0.5);
        const double half = stage->rotor.state().phase_turns;
        CHECK(std::fabs(half - 500.0 * kScannerNominalSpeedHz / rate) < 1.0e-9);
        for (int n = 0; n < 1000; ++n) (void)stage->process(tone(n), 0.0, 0.0, 0.0);
        CHECK(stage->rotor.state().phase_turns == half);
    }

    // V1 to C3 while off, then on: identical to an organ that was always on C3.
    auto changed = make(false, ScannerMode::V1);
    auto fresh = make(false, ScannerMode::C3);
    ExtendedSettings s{};
    s.vibrato_upper = false;
    s.vibrato_lower = false;
    s.scanner_mode = ScannerMode::C3;
    changed->set(s);
    for (int n = 0; n < 100; ++n) {
        (void)changed->process(tone(n), 0.0, 0.0);
        (void)fresh->process(tone(n), 0.0, 0.0);
    }
    CHECK(changed->mode == ScannerMode::C3 && !changed->mode_fade.active());
    s.vibrato_upper = true;
    changed->set(s);
    fresh->set(s);
    for (int n = 0; n < 4800; ++n) {
        CHECK(changed->process(tone(n), 0.0, 0.0) == fresh->process(tone(n), 0.0, 0.0));
    }
    return 0;
}
