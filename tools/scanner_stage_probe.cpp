// Runs the production scanner stage on a unit sine routed from the upper manual.
// Usage: probe SAMPLE_RATE MODE(0..5 = V1,V2,V3,C1,C2,C3) FREQUENCY_HZ FRAMES
#include "stages/ScannerStage.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <numbers>

int main(int argc, char** argv) {
    if (argc != 5) return EXIT_FAILURE;
    const double fs = std::atof(argv[1]);
    const int mode = std::atoi(argv[2]);
    const double hz = std::atof(argv[3]);
    const long frames = std::atol(argv[4]);
    auto stage = std::make_unique<hammond::stages::ScannerStage>();
    hammond::ExtendedSettings settings{};
    settings.vibrato_upper = true;
    settings.scanner_mode = static_cast<hammond::ScannerMode>(mode);
    // The reference circuit has ideal coils and identical scanner plates.
    settings.ageing = 0.0;
    stage->winding_ohms = 0.0;
    if (mode < 0 || mode > 5 || stage->prepare(fs) != hammond::Status::Ok) return EXIT_FAILURE;
    stage->set(settings);
    stage->snap();
    for (long n = 0; n < frames; ++n) {
        const double in = std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(n) / fs);
        std::printf("%.17g\n", stage->process(in, 0.0, 0.0));
    }
    return EXIT_SUCCESS;
}
