// Checks the AO-28 circuit model against the committed ngspice reference and
// measures aliasing of the oversampled preamp.

#include "../src/dsp/Preamp.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

using hammond::dsp::Ao28Circuit;
using hammond::dsp::Ao28Preamp;
using hammond::dsp::kTwoPi;

int failures = 0;

// Largest harmonic error as a fraction of the reference fundamental.
void compare_with_spice(const std::filesystem::path& path, double rate, double limit) {
    std::ifstream file(path);
    if (!file) {
        std::printf("FAIL: cannot open %s\n", path.string().c_str());
        ++failures;
        return;
    }
    int cases = 0;
    double worst = 0.0;
    for (std::string line; std::getline(file, line);) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream in(line);
        double freq = 0.0, volts = 0.0, expression = 0.0;
        in >> freq >> volts >> expression;
        std::vector<std::complex<double>> reference(5);
        for (auto& z : reference) {
            double re = 0.0, im = 0.0;
            in >> re >> im;
            z = {re, im};
        }
        auto circuit = std::make_unique<Ao28Circuit>();
        circuit->prepare(rate, expression);
        const auto first = static_cast<long>(std::ceil(0.4 * rate));
        const auto count = static_cast<long>(std::llround(10.0 * rate / freq));
        std::vector<std::complex<double>> got(5);
        for (long n = 0; n < first + count; ++n) {
            const double t = static_cast<double>(n) / rate;
            const double y = circuit->step(volts * std::sin(kTwoPi * freq * t));
            if (n < first) continue;
            for (std::size_t h = 0; h < 5; ++h) {
                got[h] += y * std::polar(1.0, -kTwoPi * freq * static_cast<double>(h + 1) * t);
            }
        }
        // ngspice reports the plate voltage itself; the model removes its DC,
        // which does not show in the harmonics.
        double error = 0.0;
        for (std::size_t h = 0; h < 5; ++h) {
            if (freq * static_cast<double>(h + 1) > 16000.0) break;
            got[h] *= 2.0 / static_cast<double>(count);
            error = std::max(error, std::abs(got[h] - reference[h]) / std::abs(reference[0]));
        }
        std::printf("  %6g Hz %5g V pedal %g: out %8.3f V, H2 %6.1f dB, error %.3f%%\n", freq,
                    volts, expression, std::abs(reference[0]),
                    20.0 * std::log10(std::abs(reference[1]) / std::abs(reference[0])),
                    100.0 * error);
        worst = std::max(worst, error);
        ++cases;
    }
    std::printf("%g Hz model vs ngspice: %d cases, worst %.3f%%\n", rate, cases, 100.0 * worst);
    if (cases < 10 || !(worst < limit)) {
        std::printf("FAIL: circuit model does not match the simulation\n");
        ++failures;
    }
}

// A periodic tone's harmonics land on known bins; anything else is aliasing
// (or noise). Returns the largest such bin relative to the fundamental, in dB.
double alias_db(hammond::OversamplingFactor os, double drive) {
    constexpr double kRate = 48000.0;
    constexpr int kN = 4800;     // 10 Hz bins
    constexpr int kBin = 499;    // 4990 Hz; folded harmonics miss its multiples
    constexpr double kLevel = 0.3; // a full chord at the preamp; one note is far less
    auto preamp = std::make_unique<Ao28Preamp>();
    preamp->prepare(kRate);
    std::vector<double> y(kN);
    for (int n = 0; n < 48000 + kN; ++n) {
        const double x = kLevel * std::sin(kTwoPi * kBin * (n % kN) / kN);
        const double out = preamp->process_preamp(x, 1.0, 1.0, drive, os);
        if (n >= 48000) y[static_cast<std::size_t>(n - 48000)] = out;
    }
    double fundamental = 0.0, alias = 0.0;
    for (int k = 1; k < kN * 20000 / 48000; ++k) {
        std::complex<double> sum{};
        for (int n = 0; n < kN; ++n) {
            sum += y[static_cast<std::size_t>(n)] * std::polar(1.0, -kTwoPi * k * n / kN);
        }
        const double magnitude = std::abs(sum);
        if (k == kBin) fundamental = magnitude;
        else if (k % kBin != 0) alias = std::max(alias, magnitude);
    }
    return 20.0 * std::log10(alias / fundamental);
}

// Loud playing pulls the rails down; they come back when it stops.
void supply_sags_and_recovers() {
    constexpr double kRate = 96000.0;
    auto circuit = std::make_unique<Ao28Circuit>();
    circuit->prepare(kRate);
    const auto run = [&](double seconds, double volts) {
        for (int n = 0; n < static_cast<int>(seconds * kRate); ++n) {
            (void)circuit->step(volts * std::sin(kTwoPi * 220.0 * n / kRate));
        }
        return circuit->output_supply_shift();
    };
    const double idle = run(0.5, 0.0);
    const double quiet = run(1.0, 0.005);
    const double loud = run(1.0, 0.6);
    const double early = run(0.02, 0.0);
    const double rested = run(1.5, 0.0);
    std::printf("290 V rail shift: idle %.4f, quiet %.4f, loud %.3f, 20 ms after %.3f, "
                "rested %.4f V\n", idle, quiet, loud, early, rested);
    if (!(std::fabs(idle) < 1e-3 && std::fabs(quiet) < 0.1 && std::fabs(loud) > 0.5 &&
          std::fabs(loud) < 60.0 && std::fabs(early) > 0.25 * std::fabs(loud) &&
          std::fabs(rested) < 0.05)) {
        std::printf("FAIL: supply sag or recovery\n");
        ++failures;
    }
}

// A grid driven far below cut-off once turned the state into NaN for good.
void survives_hard_overdrive() {
    constexpr double kRate = 96000.0;
    for (const double volts : {0.2, 0.6, 1.5}) {
        auto circuit = std::make_unique<Ao28Circuit>();
        circuit->prepare(kRate);
        double y = 0.0;
        for (int n = 0; n < 48000 && std::isfinite(y); ++n) {
            y = circuit->step(volts * std::sin(kTwoPi * 220.0 * n / kRate));
        }
        if (!std::isfinite(y)) {
            std::printf("FAIL: not finite at %g V\n", volts);
            ++failures;
        }
    }
}

} // namespace

int main() {
    supply_sags_and_recovers();
    survives_hard_overdrive();
    const auto reference = std::filesystem::path(__FILE__).parent_path().parent_path() /
                           "data" / "ao28" / "spice-reference.txt";
    compare_with_spice(reference, 192000.0, 0.01);
    compare_with_spice(reference, 96000.0, 0.03);

    for (const double drive : {0.35, 0.6, 0.8, 1.0}) {
        const double x1 = alias_db(hammond::OversamplingFactor::X1, drive);
        const double x2 = alias_db(hammond::OversamplingFactor::X2, drive);
        const double x4 = alias_db(hammond::OversamplingFactor::X4, drive);
        std::printf("drive %g aliasing below 20 kHz: X1 %.1f dB, X2 %.1f dB, X4 %.1f dB\n",
                    drive, x1, x2, x4);
        if (!(x2 < -70.0) || !(x4 < -80.0)) {
            std::printf("FAIL: audible aliasing\n");
            ++failures;
        }
    }
    std::printf("test_ao28_circuit: failures=%d\n", failures);
    return failures == 0 ? 0 : 1;
}
