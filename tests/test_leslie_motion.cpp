// Emission-time rotor geometry against a brute-force solution, and continuity
// of the rotor trajectory under repeated speed changes.

#include "TestSupport.h"
#include "../src/dsp/LeslieDrive.h"
#include "../src/dsp/LeslieMotion.h"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace {

using namespace hammond;
constexpr double kPi = 3.14159265358979323846;

struct Truth {
    double delay;
    double angle;
};

// Bisection on tau - |mic - source(t - tau)| / c, which is monotonic in tau.
Truth solve(double angle, double omega, double radius, const dsp::SourceImage& im,
            double mx, double my, double dz) {
    double lo = 0.0;
    double hi = 0.1;
    for (int i = 0; i < 80; ++i) {
        const double tau = 0.5 * (lo + hi);
        const double a = angle - omega * tau;
        const double d = std::hypot(mx - im.ox - im.mx * radius * std::sin(a),
                                    my - im.oy - im.my * radius * std::cos(a), dz);
        (tau < d / dsp::kSoundSpeed ? lo : hi) = tau;
    }
    return {lo, angle - omega * lo};
}

void test_against_reference() {
    // Direct, side wall, back wall, corner and the far room walls.
    const dsp::SourceImage images[]{{}, {0.74, 0.0, -1.0, 1.0}, {0.0, -0.56, 1.0, -1.0},
                                    {-0.74, -0.56, -1.0, -1.0}, {4.4, 0.0, -1.0, 1.0},
                                    {-4.4, 0.0, -1.0, 1.0}};
    double delay_error = 0.0;
    double angle_error = 0.0;
    double gain_error = 0.0;
    double stale_angle = 0.0;
    for (const double hz : {0.0, 0.80, 6.67, -5.70}) {
        const double omega = 2.0 * kPi * hz;
        for (const auto& im : images) {
            for (const double dist : {0.28, 0.707, 1.5}) {
                for (const double half : {0.0, 0.375 * kPi, 0.5 * kPi}) {
                    for (const double side : {-1.0, 1.0}) {
                        const double mx = side * dist * std::sin(half);
                        const double my = dist * std::cos(half);
                        for (int deg = 0; deg < 360; ++deg) {
                            const double a = deg * kPi / 180.0;
                            const auto e = dsp::emission({std::sin(a), std::cos(a), omega},
                                                         0.19, im, mx, my);
                            const auto t = solve(a, omega, 0.19, im, mx, my, 0.0);
                            delay_error = std::max(delay_error, std::fabs(e.delay_s - t.delay));
                            angle_error = std::max(angle_error,
                                std::fabs(std::remainder(std::atan2(e.sin_a, e.cos_a) - t.angle,
                                                         2.0 * kPi)));
                            stale_angle = std::max(stale_angle, std::fabs(omega) * t.delay);
                            // 1/(1 - M_r) is the rate the emission time runs at;
                            // measure it from two nearby reception times.
                            constexpr double h = 1.0e-6;
                            const auto later = solve(a + omega * h, omega, 0.19, im, mx, my, 0.0);
                            const auto sooner = solve(a - omega * h, omega, 0.19, im, mx, my, 0.0);
                            const double rate = 1.0 - (later.delay - sooner.delay) / (2.0 * h);
                            gain_error = std::max(gain_error,
                                                  std::fabs(e.gain - rate * rate));
                        }
                    }
                }
            }
        }
    }
    std::cout << "delay error " << delay_error * 1e6 << " us, angle error "
              << angle_error * 180.0 / kPi << " deg (reception-time angle is off by up to "
              << stale_angle * 180.0 / kPi << " deg), gain error " << gain_error << '\n';
    CHECK(delay_error < 2.0e-6); // under a tenth of a sample at 48 kHz
    CHECK(angle_error < 0.05 * kPi / 180.0);
    CHECK(gain_error < 0.005);
}

// A mirrored microphone with a counter-turning, mirrored rotor hears the same.
void test_mirror() {
    for (int deg = 0; deg < 360; ++deg) {
        const double a = deg * kPi / 180.0;
        const auto l = dsp::emission({std::sin(a), std::cos(a), 40.0}, 0.19, {}, 0.5, 0.5);
        const auto r = dsp::emission({-std::sin(a), std::cos(a), -40.0}, 0.19, {}, -0.5, 0.5);
        CHECK(l.delay_s == r.delay_s && l.gain == r.gain);
    }
}

// Hammering the speed switch must never jump the speed or the heard delay.
void test_switching() {
    for (const auto* spec : {&dsp::kHornDrive, &dsp::kDrumDrive}) {
        dsp::LeslieRotorDrive drive(*spec);
        drive.snap(LeslieSpeed::Slow);
        constexpr double dt = 16.0 / 48000.0;
        const LeslieSpeed speeds[]{LeslieSpeed::Fast, LeslieSpeed::Slow, LeslieSpeed::Stop};
        double angle = 0.0;
        double last_hz = drive.hz();
        double last_delay = -1.0;
        double speed_step = 0.0;
        double delay_step = 0.0;
        std::uint32_t random = 1;
        int which = 0;
        for (int n = 0; n < 200000; ++n) {
            random = random * 1664525U + 1013904223U;
            if (random % 700U == 0) which = static_cast<int>((random >> 16) % 3U);
            drive.advance(speeds[which], 0.5, 0.5, dt); // the fastest ramps
            const double hz = drive.hz();
            CHECK(std::isfinite(hz) && hz >= 0.0 && hz < 7.5);
            angle += 2.0 * kPi * hz * dt;
            const auto e = dsp::emission({std::sin(angle), std::cos(angle), 2.0 * kPi * hz},
                                         0.19, {}, 0.65, 0.27);
            if (last_delay >= 0.0) delay_step = std::max(delay_step,
                                                         std::fabs(e.delay_s - last_delay));
            speed_step = std::max(speed_step, std::fabs(hz - last_hz));
            last_hz = hz;
            last_delay = e.delay_s;
        }
        std::cout << "largest step: speed " << speed_step << " rev/s, delay "
                  << delay_step * 1e6 << " us\n";
        CHECK(speed_step < 0.02);
        // The mouth moves at 8 m/s at most, so 16 samples shift it under 9 us.
        CHECK(delay_step < 9.0e-6);
    }
}

} // namespace

int main() {
    test_against_reference();
    test_mirror();
    test_switching();
    return 0;
}
