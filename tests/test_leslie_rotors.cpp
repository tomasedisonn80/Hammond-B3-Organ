// Leslie rotor behaviour: speed ramps, counter-rotation and stereo movement.

#include "TestSupport.h"
#include "../src/dsp/LeslieHorn.h"
#include "hammond/ProductionEngine.h"
#include "../src/dsp/LeslieCabinet.h"

#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>

namespace {

using namespace hammond;
constexpr std::uint32_t kBlock = 256;
constexpr double kRate = 48000.0;

struct Rig {
    ProductionEngine engine;
    ExtendedSettings settings{};
    std::array<float, kBlock> left{};
    std::array<float, kBlock> right{};

    explicit Rig(LeslieSpeed speed) {
        CHECK(engine.prepare(load_test_profile(), {kRate, kBlock, 1, 0}) == Status::Ok);
        settings.leslie_speed = speed;
        CHECK(engine.set_extended_settings(settings));
        block();
    }
    void block() { CHECK(engine.process_stereo(kBlock, left, right, {}).status == Status::Ok); }

    // Seconds until both rotors have covered 90% of the way to the new speed.
    std::array<double, 2> ramp(LeslieSpeed speed, double horn_to, double drum_to) {
        const auto from = engine.telemetry();
        settings.leslie_speed = speed;
        CHECK(engine.set_extended_settings(settings));
        std::array<double, 2> done{-1.0, -1.0};
        for (std::uint32_t b = 1; b * kBlock < 20.0 * kRate; ++b) {
            block();
            const auto now = engine.telemetry();
            const double t = b * kBlock / kRate;
            const auto reached = [](double a, double x, double z) {
                return std::fabs(x - z) <= 0.1 * std::fabs(a - z);
            };
            if (done[0] < 0 && reached(from.horn_hz, now.horn_hz, horn_to)) done[0] = t;
            if (done[1] < 0 && reached(from.drum_hz, now.drum_hz, drum_to)) done[1] = t;
        }
        return done;
    }
};

// Level of a sine through the horn beam at one angle.
double beam_level(double hz, double cos_off_axis) {
    dsp::LeslieHornBeam beam;
    const double low = 1.0 - std::exp(-dsp::kTwoPi * 1800.0 / kRate);
    const double high = 1.0 - std::exp(-dsp::kTwoPi * 4000.0 / kRate);
    double energy = 0.0;
    for (int n = 0; n < 9600; ++n) {
        const double y = beam.process(std::sin(dsp::kTwoPi * hz * n / kRate), cos_off_axis,
                                      low, high);
        if (n >= 4800) energy += y * y;
    }
    return std::sqrt(energy);
}

// The higher the note, the more it fades as the mouth turns away; a reflected
// or distorted signal stays bounded and dies away when the input stops.
void test_horn() {
    const double low = beam_level(500.0, -1.0) / beam_level(500.0, 1.0);
    const double mid = beam_level(2500.0, -1.0) / beam_level(2500.0, 1.0);
    const double high = beam_level(8000.0, -1.0) / beam_level(8000.0, 1.0);
    std::cout << "rear/front " << low << ' ' << mid << ' ' << high << '\n';
    CHECK(low > mid && mid > high);

    for (const double rate : {22050.0, 48000.0, 384000.0}) {
        dsp::LeslieHornDriver driver;
        driver.prepare(rate, 6100.0);
        double peak = 0.0;
        for (int n = 0; n < static_cast<int>(rate * 0.1); ++n) {
            peak = std::max(peak, std::fabs(driver.process(
                40.0 * std::sin(dsp::kTwoPi * 3000.0 * n / rate))));
        }
        CHECK(std::isfinite(peak) && peak < 5.0);
        double last = 1.0;
        for (int n = 0; n < static_cast<int>(rate); ++n) last = driver.process(0.0);
        CHECK(std::fabs(last) < 1.0e-9);
    }
}

// Parked rotors and a horn impulse give the mics' static impulse response.
struct Response {
    double direct{}, late{}, difference{};
};

Response mic_response(double distance, double spread) {
    auto cab = std::make_unique<dsp::LeslieCabinetAcoustics>();
    cab->prepare(kRate, false);
    cab->snap_speed(LeslieSpeed::Stop);
    Response out;
    for (int n = 0; n < 1200; ++n) {
        double l = 0.0;
        double r = 0.0;
        cab->process(n == 0 ? 0.1 : 0.0, 0.0, LeslieSpeed::Stop, 0.5, 0.5,
                     distance, spread, 0.5, l, r);
        // 7 ms on, only the room is still arriving.
        (n < 336 ? out.direct : out.late) += l * l;
        out.difference += std::fabs(l - r);
    }
    return out;
}

void test_mics_and_room() {
    const auto close = mic_response(0.0, 0.75);
    const auto far = mic_response(1.0, 0.75);
    std::cout << "room/direct close " << close.late / close.direct << " far "
              << far.late / far.direct << '\n';
    CHECK(close.late > 0.0);
    CHECK(far.late / far.direct > 2.0 * close.late / close.direct);
    CHECK(mic_response(0.35, 0.0).difference == 0.0);
    CHECK(mic_response(0.35, 1.0).difference > 0.0);
    CHECK(dsp::LeslieCabinetAcoustics::proximity_gain(0.28) > 0.5);
    CHECK(dsp::LeslieCabinetAcoustics::proximity_gain(1.5) < 0.0);
}

} // namespace

int main() {
    test_horn();
    test_mics_and_room();
    Rig rig(LeslieSpeed::Slow);
    CHECK(std::fabs(rig.engine.telemetry().horn_hz - 0.80) < 1e-9);

    const auto start = rig.engine.telemetry();
    rig.block();
    const auto next = rig.engine.telemetry();
    CHECK(next.horn_angle_turns > start.horn_angle_turns);
    CHECK(next.drum_angle_turns < start.drum_angle_turns);

    const auto up = rig.ramp(LeslieSpeed::Fast, 6.67, 5.70);
    const auto down = rig.ramp(LeslieSpeed::Slow, 0.80, 0.67);
    // At rest in each speed the drive settles exactly on the rated rotor speed.
    CHECK(std::fabs(rig.engine.telemetry().horn_hz - 0.80) < 1e-3);
    CHECK(std::fabs(rig.engine.telemetry().drum_hz - 0.67) < 1e-3);
    std::cout << "up " << up[0] << ' ' << up[1] << " down " << down[0] << ' ' << down[1] << '\n';
    CHECK(up[0] > 0.6 && up[0] < 1.4);
    CHECK(up[1] > 3.0 && up[1] < 5.5);
    CHECK(down[0] > up[0] && down[0] < 2.5);
    CHECK(down[1] > 3.0 && down[1] < 6.0);

    const auto stop = rig.ramp(LeslieSpeed::Stop, 0.0, 0.0);
    CHECK(stop[0] > 0.0 && stop[1] > 0.0);
    CHECK(rig.engine.telemetry().horn_hz == 0.0);
    CHECK(rig.engine.telemetry().drum_hz == 0.0);

    // With the motors off, a rotor coasts far longer than the motor-braked fall.
    rig.ramp(LeslieSpeed::Fast, 6.67, 5.70);
    const auto coast = rig.ramp(LeslieSpeed::Stop, 0.0, 0.0);
    std::cout << "coast " << coast[0] << ' ' << coast[1] << '\n';
    CHECK(coast[0] > 2.0 * down[0]);
    CHECK(coast[1] < 0.0 || coast[1] > 2.0 * down[1]); // -1: still turning after 20 s
    return 0;
}
