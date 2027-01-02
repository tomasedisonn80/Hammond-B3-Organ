// Frequency response of the halfband stages: passband ripple, interpolation
// images, decimation aliases, and clean engagement when the factor changes.
#include "../src/dsp/Oversampler.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

using hammond::OversamplingFactor;
using namespace hammond::dsp;

namespace {

constexpr std::size_t kLength = 8192;
int failures = 0;

void check(bool ok, const char* what, double value) {
    std::printf("%s %s: %.2f\n", ok ? "ok  " : "FAIL", what, value);
    if (!ok) ++failures;
}

// Gain of an impulse response at f cycles per sample, in dB.
double gain_db(const std::vector<double>& h, double f) {
    std::complex<double> sum{};
    for (std::size_t n = 0; n < h.size(); ++n) {
        sum += h[n] * std::polar(1.0, -kTwoPi * f * static_cast<double>(n));
    }
    return 20.0 * std::log10(std::abs(sum) + 1e-30);
}

// pass and stop are fractions of the stage's higher rate.
template <class Stage>
void stage_response(const char* name, double pass, double stop, double rejection) {
    Stage stage;
    std::vector<double> up(2 * kLength), down(2 * kLength);
    for (std::size_t n = 0; n < kLength; ++n) {
        stage.upsample(n == 0 ? 1.0 : 0.0, up[2 * n], up[2 * n + 1]);
    }
    // Decimator response at the high rate: an impulse on each input phase.
    for (std::size_t phase = 0; phase < 2; ++phase) {
        stage.reset();
        for (std::size_t n = 0; n < kLength; ++n) {
            const double x = n == 0 ? 1.0 : 0.0;
            const double y =
                stage.downsample(phase == 0 ? x : 0.0, phase == 1 ? x : 0.0);
            // Output n is taken at input time 2n + 1.
            const std::size_t at = 2 * n + 1 - phase;
            down[at] = y;
        }
    }
    double ripple = 0.0, image = -400.0, alias = -400.0;
    for (int i = 0; i <= 400; ++i) {
        const double p = pass * i / 400.0;
        const double s = stop + (0.5 - stop) * i / 400.0;
        ripple = std::max(ripple, std::fabs(gain_db(up, p) - 20.0 * std::log10(2.0)));
        ripple = std::max(ripple, std::fabs(gain_db(down, p)));
        image = std::max(image, gain_db(up, s) - 20.0 * std::log10(2.0));
        alias = std::max(alias, gain_db(down, s));
    }
    std::printf("%s\n", name);
    check(ripple < 0.001, "  passband ripple dB", ripple);
    check(image < -rejection, "  worst interpolation image dB", image);
    check(alias < -rejection, "  worst decimation alias dB", alias);
}

// Leaving a factor and coming back must not replay what the idle stage held.
void stale_history(OversamplingFactor idle, OversamplingFactor other) {
    PolyphaseOversampler os;
    const auto pass = [](double v) noexcept { return v; };
    for (int n = 0; n < 200; ++n) (void)os.process(n % 2 ? 1.0 : -1.0, idle, pass);
    for (int n = 0; n < 2000; ++n) (void)os.process(0.0, other, pass);
    double peak = 0.0;
    for (int n = 0; n < 64; ++n) peak = std::max(peak, std::fabs(os.process(0.0, idle, pass)));
    check(peak < 1.0e-9, "stale audio after re-engaging", peak);
}

} // namespace

int main() {
    // 2x stage: flat to 20 kHz at 44.1 kHz hosts.
    stage_response<PolyphaseStage12>("1x <-> 2x", 20.0 / 88.2, 0.5 - 20.0 / 88.2, 100.0);
    // 4x stage: everything below the host Nyquist, and its images and aliases.
    stage_response<PolyphaseStage4>("2x <-> 4x", 0.125, 0.375, 110.0);
    stale_history(OversamplingFactor::X4, OversamplingFactor::X2);
    stale_history(OversamplingFactor::X2, OversamplingFactor::X1);
    return failures == 0 ? 0 : 1;
}
