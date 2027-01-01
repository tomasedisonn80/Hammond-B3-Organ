// The spring tank behaves like a two-spring pan: rising chirps at the spring's
// travel time, and a reverberation time that follows the decay control. The
// room's tail follows its size control.

#include "TestSupport.h"
#include "../src/dsp/RoomReverb.h"
#include "../src/dsp/SpringReverb.h"

#include <cmath>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <vector>

namespace {

using namespace hammond::dsp;

std::vector<double> spring_impulse(double fs, double decay, double seconds) {
    auto tank = std::make_unique<SpringTank>();
    tank->prepare(fs);
    std::vector<double> out(static_cast<std::size_t>(seconds * fs));
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double x = i == 0 ? 0.5 : 0.0;
        out[i] = tank->process(x, 1.0, decay) - x * 0.68;
    }
    return out;
}

// Energy-weighted arrival time of one frequency between two times.
double arrival(const std::vector<double>& h, double fs, double hz,
               double from, double to) {
    Biquad a{}, b{};
    a.set_bandpass(fs, hz, 6.0);
    b.set_bandpass(fs, hz, 6.0);
    double energy = 0.0, moment = 0.0;
    for (std::size_t i = 0; i < h.size(); ++i) {
        const double y = b.process(a.process(h[i]));
        const double t = static_cast<double>(i) / fs;
        if (t < from || t >= to) continue;
        energy += y * y;
        moment += y * y * t;
    }
    CHECK(energy > 0.0);
    // Take off the measuring filter's own delay, which is long at low pitch.
    a.reset();
    b.reset();
    double own = 0.0, own_moment = 0.0;
    for (std::size_t i = 0; i < static_cast<std::size_t>(0.1 * fs); ++i) {
        const double y = b.process(a.process(i == 0 ? 1.0 : 0.0));
        own += y * y;
        own_moment += y * y * static_cast<double>(i) / fs;
    }
    return moment / energy - own_moment / own;
}

// T60 from the slope of the backward-integrated energy, -5 to -35 dB.
double t60(const std::vector<double>& h, double fs) {
    std::vector<double> left(h.size());
    double sum = 0.0;
    for (std::size_t i = h.size(); i-- > 0;) left[i] = (sum += h[i] * h[i]);
    double t5 = -1.0, t35 = -1.0;
    for (std::size_t i = 0; i < h.size(); ++i) {
        const double db = 10.0 * std::log10(left[i] / sum + 1.0e-30);
        if (t5 < 0.0 && db <= -5.0) t5 = static_cast<double>(i) / fs;
        if (t35 < 0.0 && db <= -35.0) t35 = static_cast<double>(i) / fs;
    }
    return 2.0 * (t35 - t5);
}

void test_chirp() {
    for (const double fs : {44100.0, 48000.0, 96000.0, 192000.0}) {
        const auto h = spring_impulse(fs, 0.45, 0.3);
        double first = 0.0;
        for (std::size_t i = 0; i < static_cast<std::size_t>(0.030 * fs); ++i) {
            first = std::max(first, std::fabs(h[i]));
        }
        CHECK(first < 1.0e-6); // nothing arrives before the wave has travelled
        const double low = arrival(h, fs, 500.0, 0.025, 0.095);
        const double mid = arrival(h, fs, 2000.0, 0.025, 0.095);
        const double high = arrival(h, fs, 3600.0, 0.025, 0.095);
        std::cout << "chirp " << fs << ": " << low * 1000 << ' ' << mid * 1000
                  << ' ' << high * 1000 << " ms\n";
        CHECK(low < mid && mid < high);
        CHECK(high - low > 0.008);
    }
}

void test_decay() {
    for (const double fs : {44100.0, 96000.0}) {
        for (const double decay : {0.0, 0.45, 1.0}) {
            const double want = SpringTank::decay_seconds(decay);
            const double got = t60(spring_impulse(fs, decay, want * 1.6), fs);
            std::cout << "spring T60 " << got << " s, design " << want << '\n';
            CHECK(got > 0.7 * want && got < 1.35 * want);
        }
    }
}

// The top dies away before the body does.
void test_high_damping() {
    const double fs = 48000.0;
    const auto h = spring_impulse(fs, 0.45, 4.0);
    const auto band = [&](double hz) {
        Biquad a{}, b{};
        a.set_bandpass(fs, hz, 2.0);
        b.set_bandpass(fs, hz, 2.0);
        std::vector<double> y(h.size());
        for (std::size_t i = 0; i < h.size(); ++i) y[i] = b.process(a.process(h[i]));
        return t60(y, fs);
    };
    const double body = band(600.0);
    const double top = band(3500.0);
    std::cout << "spring T60 at 600 Hz " << body << " s, 3500 Hz " << top << " s\n";
    CHECK(top < 0.75 * body);
}

void test_room() {
    double previous = 0.0;
    for (const double size : {0.0, 0.5, 1.0}) {
        auto room = std::make_unique<StudioRoomFdn>();
        room->prepare(48000.0);
        std::vector<double> h(3 * 48000);
        for (std::size_t i = 0; i < h.size(); ++i) {
            const double x = i == 0 ? 0.5 : 0.0;
            double l = 0.0, r = 0.0;
            room->process(x, x, 1.0, size, l, r);
            CHECK(std::isfinite(l) && std::isfinite(r));
            h[i] = l - x * 0.75;
        }
        const double got = t60(h, 48000.0);
        std::cout << "room T60 " << got << " s, design "
                  << StudioRoomFdn::decay_seconds(size) << '\n';
        CHECK(got > previous);
        CHECK(got < 1.35 * StudioRoomFdn::decay_seconds(size));
        previous = got;
    }
}

// Treble dies sooner than the midrange in the room as well.
void test_room_damping() {
    const double fs = 48000.0;
    auto room = std::make_unique<StudioRoomFdn>();
    room->prepare(fs);
    std::vector<double> h(3 * 48000);
    for (std::size_t i = 0; i < h.size(); ++i) {
        const double x = i == 0 ? 0.5 : 0.0;
        double l = 0.0, r = 0.0;
        room->process(x, x, 1.0, 0.5, l, r);
        h[i] = l - x * 0.75;
    }
    const auto band = [&](double hz) {
        Biquad a{}, b{};
        a.set_bandpass(fs, hz, 2.0);
        b.set_bandpass(fs, hz, 2.0);
        std::vector<double> y(h.size());
        for (std::size_t i = 0; i < h.size(); ++i) y[i] = b.process(a.process(h[i]));
        return t60(y, fs);
    };
    const double body = band(600.0);
    const double top = band(5000.0);
    std::cout << "room T60 at 600 Hz " << body << " s, 5000 Hz " << top << " s\n";
    CHECK(top > 0.25 * body && top < 0.75 * body);
}

} // namespace

int main() {
    test_chirp();
    test_decay();
    test_high_damping();
    test_room();
    test_room_damping();
    return 0;
}
