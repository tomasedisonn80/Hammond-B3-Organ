// The 800 Hz crossover as heard: amplifier circuit, then each driver's own
// filtering. The two bands must add, and the horn must not depend on host rate.

#include "TestSupport.h"
#include "../src/dsp/LeslieCircuit.h"
#include "../src/dsp/LeslieHorn.h"

#include <cmath>
#include <complex>
#include <iostream>
#include <memory>

namespace {

using namespace hammond::dsp;
using Phasor = std::complex<double>;

// The circuit's usual internal rate.
constexpr double kRate = 96000.0;

// Steady-state horn and woofer output for a small sine at the console connector.
struct Bands {
    Phasor treble, bass;
};

Bands measure(bool model_147, double hz) {
    auto circuit = std::make_unique<LeslieCircuit>();
    circuit->prepare(model_147, kRate);
    LeslieHornDriver horn;
    horn.prepare(kRate, model_147 ? 6900.0 : 6100.0);
    LeslieWoofer woofer;
    woofer.prepare(kRate);
    Bands out;
    constexpr int kSettle = 48000;
    constexpr int kLength = 48000; // whole cycles at every frequency used
    for (int n = 0; n < kSettle + kLength; ++n) {
        const double phase = kTwoPi * hz * n / kRate;
        const auto volts = circuit->step(0.05 * std::sin(phase));
        const double treble = horn.process(volts.treble);
        const double bass = woofer.process(volts.bass);
        if (n >= kSettle) {
            const Phasor turn = std::polar(1.0, -phase);
            out.treble += treble * turn;
            out.bass += bass * turn;
        }
    }
    return out;
}

// Through the crossover region the drivers stay within a quarter cycle of each
// other, so neither cancels the other. This fails if a polarity is flipped or
// a flight delay is added to one band only.
void test_crossover_sum() {
    for (const bool model_147 : {false, true}) {
        for (const double hz : {400.0, 500.0, 630.0, 800.0, 1000.0, 1250.0}) {
            const auto b = measure(model_147, hz);
            const double loss = 20.0 * std::log10(std::abs(b.treble + b.bass)
                                                  / (std::abs(b.treble) + std::abs(b.bass)));
            std::cout << (model_147 ? 147 : 122) << ' ' << hz << " Hz sum " << loss << " dB\n";
            CHECK(loss > -1.0);
        }
    }
}

double horn_level(double rate, double hz) {
    LeslieHornDriver driver;
    driver.prepare(rate, 6100.0);
    Phasor sum;
    const int length = static_cast<int>(rate);
    for (int n = 0; n < 2 * length; ++n) {
        const double phase = kTwoPi * hz * n / rate;
        const double y = driver.process(0.01 * std::sin(phase));
        if (n >= length) sum += y * std::polar(1.0, -phase);
    }
    return 20.0 * std::log10(std::abs(sum) * 2.0 / length / 0.01);
}

void test_horn_rate_invariance() {
    for (const double hz : {500.0, 1450.0, 2500.0, 6000.0, 9000.0}) {
        const double reference = horn_level(48000.0, hz);
        for (const double rate : {44100.0, 96000.0, 192000.0}) {
            CHECK(std::fabs(horn_level(rate, hz) - reference) < 0.25);
        }
    }
}

} // namespace

int main() {
    test_crossover_sum();
    test_horn_rate_invariance();
    return 0;
}
