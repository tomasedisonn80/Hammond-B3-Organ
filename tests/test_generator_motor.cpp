// The generator motor: slight flutter when running, run-down and spin-up.

#include "TestSupport.h"
#include "hammond/TonewheelBank.h"

#include <array>
#include <cmath>

int main() {
    using namespace hammond;
    constexpr double rate = 48000.0;
    TonewheelBank bank;
    CHECK(bank.prepare(load_test_profile(), rate, 1) == Status::Ok);
    std::array<double, kToneSourceCount> frame{};
    const auto run = [&](double seconds) {
        double peak = 0.0;
        for (int n = static_cast<int>(seconds * rate); n > 0; --n) {
            bank.process_frame_physical(frame, TonewheelVoicing::Vintage1958, 0.3);
            peak = std::fmax(peak, std::fabs(frame[45]));
        }
        return peak;
    };

    // Running: speed wanders, but by well under a cent and a half.
    const double level = run(0.5);
    double low = 1.0;
    double high = 1.0;
    for (int i = 0; i < 1000; ++i) {
        (void)run(0.01);
        low = std::fmin(low, bank.motor_speed());
        high = std::fmax(high, bank.motor_speed());
    }
    CHECK(high - low > 2.0e-4);
    CHECK(low > 0.999 && high < 1.001);

    // Off: pitch and level fall, then silence.
    bank.set_motor_running(false);
    (void)run(2.0);
    CHECK(bank.motor_speed() > 0.3 && bank.motor_speed() < 0.7);
    (void)run(5.0);
    CHECK(bank.motor_speed() == 0.0);
    CHECK(run(0.1) == 0.0);

    // On: spins up past synchronous speed and settles.
    bank.set_motor_running(true);
    (void)run(1.0);
    CHECK(bank.motor_speed() > 0.2 && bank.motor_speed() < 0.8);
    double top = 0.0;
    for (int i = 0; i < 1000; ++i) {
        (void)run(0.01);
        top = std::fmax(top, bank.motor_speed());
    }
    CHECK(top > 1.02 && top < 1.06);
    CHECK(std::fabs(bank.motor_speed() - 1.0) < 1.0e-3);
    CHECK(std::fabs(run(0.5) - level) < 0.1 * level);

    // Off before the first frame: stopped at once, also after a rate change.
    TonewheelBank stopped;
    CHECK(stopped.prepare(load_test_profile(), rate, 1) == Status::Ok);
    stopped.set_motor_running(false);
    for (int pass = 0; pass < 2; ++pass) {
        stopped.process_frame_physical(frame, TonewheelVoicing::Vintage1958, 0.3);
        CHECK(stopped.motor_speed() == 0.0);
        for (const double sample : frame) CHECK(sample == 0.0);
        CHECK(stopped.reconfigure_sample_rate(96000.0) == Status::Ok);
    }
    return EXIT_SUCCESS;
}
