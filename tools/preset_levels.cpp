// Renders every factory preset from fresh state and prints level measurements.
// Usage: hammond_preset_levels <profile.b3p> [first_preset stride]
// The stride lets several processes share the work.
// Loudness is BS.1770 K-weighted mean square over the whole scenario, ungated.
// True peak is a 4x windowed-sinc interpolation of the output samples.
#include "PresetLevelMeter.h"
#include "ReferenceSetups.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    using namespace hammond;
    // hammond_preset_levels --write-reference <dir> writes the reference setups.
    if (argc == 3 && std::strcmp(argv[1], "--write-reference") == 0) {
        for (const auto& setup : reference_setups()) {
            const std::string path = std::string(argv[2]) + "/" + setup.name + ".b3preset";
            if (!write_controls_file(path, setup.controls)) {
                std::cerr << "Failed to write " << path << '\n';
                return EXIT_FAILURE;
            }
        }
        return EXIT_SUCCESS;
    }
    if (argc < 2) {
        std::cerr << "Usage: hammond_preset_levels <profile.b3p> [first_preset stride]\n";
        return EXIT_FAILURE;
    }
    std::ifstream in(argv[1]);
    RuntimeProfile profile{};
    std::string err;
    if (!in || !load_runtime_profile(in, profile, err)) {
        std::cerr << "Failed to load profile: " << err << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "preset,scenario,limiter,peak_db,true_peak_db,rms_db,lufs,crest_db,"
                 "limiter_gr_db,correlation,mono_drop_db\n"
              << std::fixed << std::setprecision(2);
    const std::size_t first = argc > 3 ? std::strtoul(argv[2], nullptr, 10) : 0U;
    const std::size_t stride = argc > 3 ? std::max(1UL, std::strtoul(argv[3], nullptr, 10)) : 1U;
    for (std::size_t p = first; p < kFactoryPresetCount; p += stride) {
        const auto& preset = factory_presets()[p];
        for (const auto& scenario : levels::kScenarios) {
            const auto open = levels::render(profile, preset.controls, scenario, false);
            const auto limited = levels::render(profile, preset.controls, scenario, true);
            if (!open.finite || !limited.finite) { std::cerr << "render failed: " << preset.name << " " << scenario.name << "\n"; return EXIT_FAILURE; }
            for (const auto* m : {&open, &limited}) {
                std::cout << '"' << preset.name << "\"," << scenario.name << ','
                          << (m == &limited) << ',' << m->peak_db << ',' << m->true_peak_db << ','
                          << m->rms_db << ',' << m->lufs << ',' << m->true_peak_db - m->rms_db << ','
                          << (m == &limited ? open.peak_db - limited.peak_db : 0.0) << ','
                          << m->correlation << ',' << m->mono_drop_db << '\n';
            }
        }
    }
    return EXIT_SUCCESS;
}
