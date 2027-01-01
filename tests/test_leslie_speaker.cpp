// The Leslie loudspeakers' level-dependent behaviour.
#include "../src/dsp/LeslieHorn.h"
#include "../src/dsp/LeslieSpeaker.h"

#include <cmath>
#include <cstdio>

namespace {

using namespace hammond::dsp;
constexpr double kFs = 48000.0;
int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

double level(const double* x, int n, double hz) {
    double re = 0.0, im = 0.0;
    for (int i = 0; i < n; ++i) {
        re += x[i] * std::cos(kTwoPi * hz * i / kFs);
        im += x[i] * std::sin(kTwoPi * hz * i / kFs);
    }
    return 2.0 * std::hypot(re, im) / n;
}

// Sideband a strong low tone puts on a quieter high one, relative to the high.
template <class Driver>
double intermodulation(Driver& d, double low, double low_volts, double high) {
    static double out[48000];
    for (int i = -48000; i < 48000; ++i) {
        const double v = low_volts * std::sin(kTwoPi * low * i / kFs)
                       + 0.2 * std::sin(kTwoPi * high * i / kFs);
        const double y = d.process(v);
        if (i >= 0) out[i] = y;
    }
    return (level(out, 48000, high - low) + level(out, 48000, high + low))
         / level(out, 48000, high);
}

} // namespace

int main() {
    LeslieWoofer woofer;
    woofer.prepare(kFs);
    const double soft = intermodulation(woofer, 50.0, 0.05, 400.0);
    woofer.reset();
    const double loud = intermodulation(woofer, 50.0, 0.9, 400.0);
    check(loud > 0.05 && loud > 5.0 * soft, "loud pedals intermodulate the woofer");
    double mean = 0.0;
    for (int i = -48000; i < 48000; ++i) {
        const double y = woofer.process(0.9 * std::sin(kTwoPi * 50.0 * i / kFs));
        if (i >= 0) mean += y / 48000.0;
    }
    check(std::fabs(mean) < 1.0e-3, "woofer radiates no offset");
    check(std::fabs(woofer.travel_m()) <= 1.5 * LeslieWoofer::kTravelM, "cone travel bounded");

    LeslieHornDriver horn;
    horn.prepare(kFs, 6100.0);
    const double quiet = intermodulation(horn, 300.0, 0.05, 2000.0);
    horn.reset();
    const double driven = intermodulation(horn, 300.0, 1.0, 2000.0);
    check(driven > 3.0 * quiet, "lows smear the horn's highs when driven");

    VoiceCoilHeat heat;
    heat.prepare(kFs, 1.5, 0.10);
    const double cold = heat.process(1.0);
    double hot = cold;
    for (int i = 0; i < 5 * 48000; ++i) hot = heat.process(1.0);
    check(cold > 0.999 && hot < 0.93 && hot > 0.85, "coil warms over seconds");
    heat.reset();
    check(heat.process(0.0) == 1.0, "reset cools the coil");

    if (failures == 0) std::printf("Leslie speaker tests passed\n");
    return failures == 0 ? 0 : 1;
}
