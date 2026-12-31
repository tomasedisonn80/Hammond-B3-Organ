// Leslie rotor behaviour: speed ramps, counter-rotation and stereo movement.

#include "TestSupport.h"
#include "hammond/ProductionEngine.h"

#include <array>
#include <cmath>
#include <iostream>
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

} // namespace

int main() {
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
