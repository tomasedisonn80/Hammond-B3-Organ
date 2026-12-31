// Checks the Leslie 122/147 circuit model against the committed ngspice
// reference, including hard overdrive, and measures aliasing of the stage.

#include "../src/dsp/LeslieAmp.h"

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

using hammond::dsp::kTwoPi;
using hammond::dsp::LeslieAmp;
using hammond::dsp::LeslieCircuit;

int failures = 0;

// Largest harmonic error, on either load, as a fraction of the reference's
// larger fundamental.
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
        int model = 0;
        double freq = 0.0, volts = 0.0;
        in >> model >> freq >> volts;
        std::vector<std::complex<double>> reference(14), got(14);
        for (auto& z : reference) {
            double re = 0.0, im = 0.0;
            in >> re >> im;
            z = {re, im};
        }
        auto circuit = std::make_unique<LeslieCircuit>();
        circuit->prepare(model == 147, rate);
        const auto first = static_cast<long>(std::ceil(0.5 * rate));
        const auto count = static_cast<long>(std::llround(10.0 * rate / freq));
        for (long n = 0; n < first + count; ++n) {
            const double t = static_cast<double>(n) / rate;
            const auto y = circuit->step(volts * std::sin(kTwoPi * freq * t));
            if (n < first) continue;
            for (std::size_t h = 0; h < 7; ++h) {
                const auto w = std::polar(1.0, -kTwoPi * freq * static_cast<double>(h + 1) * t);
                got[h] += y.treble * w;
                got[7 + h] += y.bass * w;
            }
        }
        const double scale = std::max(std::abs(reference[0]), std::abs(reference[7]));
        double error = 0.0;
        for (std::size_t h = 0; h < 14; ++h) {
            if (freq * static_cast<double>(h % 7 + 1) > 16000.0) continue;
            got[h] *= 2.0 / static_cast<double>(count);
            error = std::max(error, std::abs(got[h] - reference[h]) / scale);
        }
        std::printf("  %d %6g Hz %5g V: treble %7.3f V, bass %7.3f V, error %.3f%%\n", model,
                    freq, volts, std::abs(got[0]), std::abs(got[7]), 100.0 * error);
        worst = std::max(worst, error);
        ++cases;
    }
    std::printf("%g Hz model vs ngspice: %d cases, worst %.3f%%\n", rate, cases, 100.0 * worst);
    if (cases < 18 || !(worst < limit)) {
        std::printf("FAIL: circuit model does not match the simulation\n");
        ++failures;
    }
}

// A periodic tone's harmonics land on known bins; anything else is aliasing
// (or noise). Returns the largest such bin relative to the fundamental, in dB.
double alias_db(hammond::OversamplingFactor os, double drive) {
    constexpr double kRate = 48000.0;
    constexpr int kN = 4800; // 10 Hz bins
    constexpr int kBin = 499;
    auto amp = std::make_unique<LeslieAmp>();
    amp->prepare(kRate);
    std::vector<double> y(kN);
    for (int n = 0; n < 48000 + kN; ++n) {
        const double x = 0.5 * std::sin(kTwoPi * kBin * (n % kN) / kN);
        const auto out = amp->process(x, drive, 0.0, os);
        if (n >= 48000) y[static_cast<std::size_t>(n - 48000)] = out.treble + out.bass;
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

// Square-wave abuse at the hardest setting must stay finite and bounded.
void abuse() {
    auto amp = std::make_unique<LeslieAmp>();
    amp->prepare(48000.0);
    double peak = 0.0;
    for (int n = 0; n < 48000; ++n) {
        const double x = (n / 37) % 2 ? 4.0 : -4.0;
        const auto out = amp->process(x, 1.0, 0.5, hammond::OversamplingFactor::X1);
        if (!std::isfinite(out.treble) || !std::isfinite(out.bass)) {
            peak = INFINITY;
            break;
        }
        peak = std::max({peak, std::abs(out.treble), std::abs(out.bass)});
    }
    std::printf("abuse peak %g\n", peak);
    if (!(peak < 20.0)) {
        std::printf("FAIL: unstable under overdrive\n");
        ++failures;
    }
}

} // namespace

int main() {
    const auto reference = std::filesystem::path(__FILE__).parent_path().parent_path() /
                           "data" / "leslie" / "spice-reference.txt";
    compare_with_spice(reference, 192000.0, 0.01);
    compare_with_spice(reference, 96000.0, 0.03);

    for (const double drive : {0.3, 0.6, 1.0}) {
        const double x1 = alias_db(hammond::OversamplingFactor::X1, drive);
        const double x2 = alias_db(hammond::OversamplingFactor::X2, drive);
        const double x4 = alias_db(hammond::OversamplingFactor::X4, drive);
        std::printf("drive %g aliasing below 20 kHz: X1 %.1f dB, X2 %.1f dB, X4 %.1f dB\n",
                    drive, x1, x2, x4);
        if (!(x2 < -55.0) || !(x4 < -70.0)) {
            std::printf("FAIL: audible aliasing\n");
            ++failures;
        }
    }
    abuse();
    std::printf("test_leslie_circuit: failures=%d\n", failures);
    return failures == 0 ? 0 : 1;
}
