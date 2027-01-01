// Every wheel of the physical generator turns at shaft speed times teeth.

#include "TestSupport.h"
#include "hammond/TonewheelBank.h"

#include <array>
#include <cmath>

int main() {
    using namespace hammond;
    // Gear pairs C..B, written out here independently of the source.
    const double drive[12] = {85, 71, 67, 105, 103, 84, 74, 98, 96, 88, 67, 108};
    const double driven[12] = {104, 82, 73, 108, 100, 77, 64, 80, 74, 64, 46, 70};

    for (const double rate : {44100.0, 96000.0}) {
        TonewheelBank bank;
        CHECK(bank.prepare(load_test_profile(), 48000.0, 1) == Status::Ok);
        CHECK(bank.reconfigure_sample_rate(rate) == Status::Ok);
        for (std::size_t i = 0; i < kToneSourceCount; ++i) {
            const std::size_t gear = i < 84 ? i % 12 : i - 79;
            const double teeth = i < 84 ? std::ldexp(2.0, static_cast<int>(i / 12)) : 192.0;
            const double hz = 20.0 * drive[gear] / driven[gear] * teeth;
            CHECK(std::fabs(TonewheelBank::gear_frequency_hz(i) - hz) < 1.0e-9);

            double before = 0.0;
            double after = 0.0;
            std::array<double, kToneSourceCount> frame{};
            const auto id = static_cast<ToneId>(i + 1);
            CHECK(bank.phase_turns(id, before));
            bank.process_frame_physical(frame, TonewheelVoicing::Vintage1958, 0.3);
            CHECK(bank.phase_turns(id, after));
            double step = after - before;
            if (step < 0.0) step += 1.0;
            // The drive flutters very slightly about synchronous speed.
            CHECK(std::fabs(step * rate - hz * bank.motor_speed()) < 1.0e-6);
            CHECK(std::fabs(bank.motor_speed() - 1.0) < 1.0e-3);
        }
    }
    // Wheel 46 is concert A exactly.
    CHECK(TonewheelBank::gear_frequency_hz(45) == 440.0);
    return EXIT_SUCCESS;
}
