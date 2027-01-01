// Resistance wires, busbar loading and foldback on the physical split path.
#include "../src/dsp/Busbar.h"
#include "hammond/Engine.h"
#include "hammond/Profile.h"

#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

using namespace hammond;

namespace {
int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

// RMS of the upper manual with only the 8' drawbar out.
double rms(const RuntimeProfile& profile, std::initializer_list<int> notes, double loading) {
    auto engine = std::make_unique<Engine>();
    CHECK(engine->prepare(profile, {48000.0, 4800, 1, 0}) == Status::Ok);
    std::vector<Event> events;
    for (std::uint8_t d = 0; d < kDrawbarCount; ++d) {
        events.push_back({0, EventType::Drawbar, Manual::Upper, d, d == 2 ? 8.0 : 0.0});
    }
    for (int note : notes) {
        events.push_back({0, EventType::NoteOn, Manual::Upper, static_cast<std::uint8_t>(note), 100.0});
    }
    std::vector<double> out(4800);
    PhysicalSplitOptions options;
    options.tap_loading = loading;
    options.leakage_level = 0.0;
    CHECK(engine->process_split(4800, out, {}, {}, {}, {}, {}, events, options).status == Status::Ok);
    double sum = 0.0;
    for (double v : out) sum += v * v;
    return std::sqrt(sum / static_cast<double>(out.size()));
}
// Amplitude of the fundamental and third harmonic after settling.
void transformer_tone(double hz, double level, double load, double& first, double& third) {
    constexpr double fs = 96000.0, two_pi = 6.283185307179586;
    busbar::MatchingTransformer t;
    const auto c = busbar::MatchingTransformer::corners(load, fs);
    double re1 = 0, im1 = 0, re3 = 0, im3 = 0;
    for (int i = 0; i < 192000; ++i) {
        const double p = two_pi * hz * i / fs;
        const double y = t.process(level * std::sin(p), c);
        if (i < 96000) continue;
        re1 += y * std::sin(p); im1 += y * std::cos(p);
        re3 += y * std::sin(3 * p); im3 += y * std::cos(3 * p);
    }
    first = std::hypot(re1, im1) / 48000.0;
    third = std::hypot(re3, im3) / 48000.0;
}

void check_transformer() {
    double f = 0, h = 0, f2 = 0, h2 = 0;
    transformer_tone(1000.0, 1.0, 0.0, f, h);
    CHECK(std::fabs(f - 1.0) < 0.02 && h < 1e-4);
    // The iron distorts loud bass, hardly at all quiet bass or the midrange.
    transformer_tone(32.0, 2.0, 0.0, f, h);
    transformer_tone(32.0, 0.2, 0.0, f2, h2);
    CHECK(h / f > 0.005 && h / f < 0.08);
    CHECK(h2 / f2 < 0.1 * h / f);
    // A heavy registration keeps more bass and loses a little treble.
    transformer_tone(32.0, 0.2, 5.0, f, h);
    CHECK(f > f2);
    transformer_tone(12000.0, 0.2, 5.0, f, h);
    transformer_tone(12000.0, 0.2, 0.0, f2, h2);
    CHECK(f < f2);
}
} // namespace

int main(int, char**) {
    static_assert(busbar::wire_ohms(0, 0, 13) == 100.0);
    static_assert(busbar::wire_ohms(2, 60, 73) == 10.0);

    check_transformer();

    std::string error;
    auto profile = std::make_unique<RuntimeProfile>();
    CHECK(load_runtime_profile_file(HAMMOND_TEST_PROFILE, *profile, error));

    // Two keys on one busbar add to less than the sum of their powers.
    const double a = rms(*profile, {60}, 1.0), b = rms(*profile, {67}, 1.0);
    const double both = rms(*profile, {60, 67}, 1.0);
    CHECK(a > 0.0 && b > 0.0);
    CHECK(both < 0.9 * std::hypot(a, b));
    CHECK(std::fabs(rms(*profile, {60, 67}, 0.0) /
                    std::hypot(rms(*profile, {60}, 0.0), rms(*profile, {67}, 0.0)) - 1.0) < 0.05);
    // An isolated contact keeps its level whatever the loading.
    CHECK(std::fabs(rms(*profile, {60}, 0.0) / a - 1.0) < 1e-9);

    // Percussion control tube: unity at full charge, silent when empty, never
    // a boost, and odd-symmetric compression near unity.
    CHECK(percussion_tube_law(0.0) == 0.0);
    CHECK(std::fabs(percussion_tube_law(1.0) - 1.0) < 1e-12);
    for (double q = 0.001; q < 1.0; q += 0.001) CHECK(percussion_tube_law(q) < 1.0);
    CHECK(percussion_tube_saturation(1.0) > 0.96 && percussion_tube_saturation(1.0) < 1.0);
    CHECK(percussion_tube_saturation(-2.0) == -percussion_tube_saturation(2.0));
    CHECK(percussion_tube_saturation(4.0) < 2.0 * percussion_tube_saturation(2.0));
    return failures == 0 ? 0 : 1;
}
