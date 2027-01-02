// Every factory preset and reference setup must stay below digital full scale on
// heavy playing, and preset changes under held notes must stay bounded.
#include "../tools/PresetLevelMeter.h"
#include "hammond/Playability.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::cerr << "FAIL: " << what << '\n';
        ++failures;
    }
}
} // namespace

int main() {
    using namespace hammond;
    using namespace hammond::levels;
    std::ifstream in(HAMMOND_TEST_PROFILE);
    RuntimeProfile profile{};
    std::string err;
    if (!in || !load_runtime_profile(in, profile, err)) {
        std::cerr << "profile: " << err << '\n';
        return EXIT_FAILURE;
    }

    // Limiter off: the preset's own gain staging has to leave the headroom.
    constexpr std::array<Scenario, 4> scenarios{{{"dense", Kind::Dense},
                                                 {"dense_fast", Kind::DenseFast},
                                                 {"stabs", Kind::Stabs},
                                                 {"gliss", Kind::Gliss}}};
    for (const auto& preset : factory_presets()) {
        for (const auto& scenario : scenarios) {
            const auto m = render(profile, preset.controls, scenario, false);
            check(m.finite && m.true_peak_db < 0.0 && m.peak_db > -40.0,
                  std::string(preset.name) + " " + scenario.name + " true peak " +
                      std::to_string(m.true_peak_db));
        }
    }

    int files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(HAMMOND_REFERENCE_DIR)) {
        ProductionControls c{};
        const std::string name = entry.path().stem().string();
        if (!read_controls_file(entry.path().string(), c)) {
            check(entry.path().extension() == ".md", "unreadable reference " + name);
            continue;
        }
        ++files;
        const auto& e = c.extended;
        check(!e.spring_reverb_enabled && !e.room_reverb_enabled && !e.eq_enabled &&
                  !e.limiter_enabled,
              name + " has no added processing");
        for (const auto& scenario : scenarios) {
            const auto m = render(profile, c, scenario, false);
            check(m.finite && m.true_peak_db < -1.0 && m.peak_db > -40.0,
                  name + " " + scenario.name + " true peak " + std::to_string(m.true_peak_db));
        }
    }
    check(files == 7, "seven reference setups");

    // Walk through all presets while a chord is held.
    ProductionEngine engine;
    check(engine.prepare(profile, {kRate, kBlock, 9, 0}) == Status::Ok, "prepare");
    std::array<float, kBlock> l{}, r{};
    double peak = 0.0;
    int block = 0;
    for (const auto& preset : factory_presets()) {
        check(engine.restore_production_controls(preset.controls), "restore");
        for (int b = 0; b < 20; ++b, ++block) {
            const auto ev = events_for(Kind::Dense, block);
            check(engine.process_stereo(kBlock, l, r, ev).status == Status::Ok, "switch render");
            for (std::size_t i = 0; i < kBlock; ++i) {
                const double v = std::max(std::fabs(l[i]), std::fabs(r[i]));
                check(std::isfinite(v), "finite");
                peak = std::max(peak, v);
            }
        }
    }
    check(peak < 1.0, "preset switching stays below full scale");

    std::cout << "test_preset_headroom: failures=" << failures << '\n';
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
