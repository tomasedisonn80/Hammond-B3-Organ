#pragma once
// Shared by tools/preset_levels.cpp and tests/test_preset_headroom.cpp.
#include "hammond/FactoryPresets.h"
#include "hammond/ProductionEngine.h"
#include "hammond/Profile.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <span>
#include <vector>

namespace hammond::levels {

inline constexpr double kRate = 48000.0;
inline constexpr std::uint32_t kBlock = 256;

enum class Kind { Note, Chord, Dense, DenseHeel, DenseFast, Stabs, Gliss };
struct Scenario { const char* name; Kind kind; };
inline constexpr std::array<Scenario, 7> kScenarios{{
    {"note", Kind::Note},           {"chord", Kind::Chord},
    {"dense", Kind::Dense},         {"dense_heel", Kind::DenseHeel},
    {"dense_fast", Kind::DenseFast}, {"stabs", Kind::Stabs},
    {"gliss", Kind::Gliss},
}};

struct Measurement {
    double peak_db{}, true_peak_db{}, rms_db{}, lufs{}, correlation{}, mono_drop_db{};
    bool finite{true};
};

inline double db(double amplitude) { return 20.0 * std::log10(std::max(amplitude, 1e-9)); }

// Block-indexed events. One block is 5.3 ms.
inline std::vector<Event> events_for(Kind kind, int block) {
    std::vector<Event> ev;
    auto on = [&](Manual m, int note) { ev.push_back({0, EventType::NoteOn, m, static_cast<std::uint8_t>(note), 127.0}); };
    auto off = [&](Manual m, int note) { ev.push_back({0, EventType::NoteOff, m, static_cast<std::uint8_t>(note), 0.0}); };
    auto pedal = [&](int note) { ev.push_back({0, EventType::PedalOn, Manual::Lower, static_cast<std::uint8_t>(note), 127.0}); };
    constexpr std::array<int, 4> chord{60, 64, 67, 72};
    // Ten fingers, both hands on the lower manual and two feet.
    constexpr std::array<int, 6> upper{60, 64, 67, 70, 74, 79};
    constexpr std::array<int, 4> lower{43, 48, 52, 55};
    switch (kind) {
    case Kind::Note:
        if (block == 0) on(Manual::Upper, 60);
        break;
    case Kind::Chord:
        if (block == 0) for (int n : chord) on(Manual::Upper, n);
        break;
    case Kind::Dense:
    case Kind::DenseHeel:
    case Kind::DenseFast:
        if (block == 0) {
            for (int n : upper) on(Manual::Upper, n);
            for (int n : lower) on(Manual::Lower, n);
            pedal(1);
            pedal(8);
        }
        break;
    case Kind::Stabs:
        // 80 ms stabs every 250 ms, so percussion and click retrigger.
        if (block % 47 == 0) for (int n : upper) on(Manual::Upper, n);
        if (block % 47 == 15) for (int n : upper) off(Manual::Upper, n);
        break;
    case Kind::Gliss:
        if (block % 4 == 0 && block / 4 < 61) on(Manual::Upper, 36 + block / 4);
        if (block % 4 == 0 && block / 4 >= 3 && block / 4 < 64) off(Manual::Upper, 33 + block / 4);
        break;
    }
    return ev;
}

struct Biquad {
    double b0, b1, b2, a1, a2, z1{}, z2{};
    double run(double x) {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

// Largest absolute value of the 4x interpolated signal (32-tap windowed sinc).
inline double true_peak(const std::vector<double>& x) {
    constexpr int kHalf = 16;
    constexpr double kPi = 3.14159265358979323846;
    double peak = 0.0;
    for (double v : x) peak = std::max(peak, std::fabs(v));
    for (int phase = 1; phase < 4; ++phase) {
        std::array<double, 2 * kHalf> h{};
        double sum = 0.0;
        for (int k = 0; k < 2 * kHalf; ++k) {
            const double t = (k - kHalf + 1) - phase / 4.0;
            h[static_cast<std::size_t>(k)] = std::sin(kPi * t) / (kPi * t) * (0.5 + 0.5 * std::cos(kPi * t / kHalf));
            sum += h[static_cast<std::size_t>(k)];
        }
        for (std::size_t i = 0; i + 2 * kHalf <= x.size(); ++i) {
            double y = 0.0;
            for (int k = 0; k < 2 * kHalf; ++k) y += h[static_cast<std::size_t>(k)] * x[i + static_cast<std::size_t>(k)];
            peak = std::max(peak, std::fabs(y / sum));
        }
    }
    return peak;
}

// Fresh engine, 1.5 s warm-up (motors reach speed), then 2.5 s of playing.
inline Measurement render(const RuntimeProfile& profile, ProductionControls controls,
                          const Scenario& scenario, bool limiter) {
    controls.extended.limiter_enabled = limiter;
    controls.console.expression = scenario.kind == Kind::DenseHeel ? 0.0 : 1.0;
    if (scenario.kind == Kind::DenseFast) controls.extended.leslie_speed = LeslieSpeed::Fast;
    Measurement m{};
    // On the heap: callers may render from threads with small stacks.
    const auto owner = std::make_unique<ProductionEngine>();
    ProductionEngine& engine = *owner;
    if (engine.prepare(profile, {kRate, kBlock, 9, 0}) != Status::Ok ||
        !engine.restore_production_controls(controls)) {
        m.finite = false;
        return m;
    }
    std::array<float, kBlock> l{}, r{};
    for (int b = 0; b < 281; ++b) (void)engine.process_stereo(kBlock, l, r, {});
    std::vector<double> left, right;
    for (int b = 0; b < 469; ++b) {
        const auto ev = events_for(scenario.kind, b);
        if (engine.process_stereo(kBlock, l, r, ev).status != Status::Ok) m.finite = false;
        left.insert(left.end(), l.begin(), l.end());
        right.insert(right.end(), r.begin(), r.end());
    }
    // BS.1770 K-weighting at 48 kHz.
    const Biquad shelf{1.53512485958697, -2.69169618940638, 1.19839281085285,
                       -1.69065929318241, 0.73248077421585};
    const Biquad highpass{1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621};
    std::array<Biquad, 2> s{shelf, shelf}, h{highpass, highpass};
    double peak = 0.0, sq = 0.0, k = 0.0, ll = 0.0, rr = 0.0, lr = 0.0, mono = 0.0;
    for (std::size_t i = 0; i < left.size(); ++i) {
        const double a = left[i], c = right[i];
        if (!std::isfinite(a) || !std::isfinite(c)) m.finite = false;
        peak = std::max({peak, std::fabs(a), std::fabs(c)});
        ll += a * a;
        rr += c * c;
        lr += a * c;
        mono += 0.25 * (a + c) * (a + c);
        const double ka = h[0].run(s[0].run(a)), kc = h[1].run(s[1].run(c));
        k += ka * ka + kc * kc;
    }
    const double n = static_cast<double>(left.size());
    sq = 0.5 * (ll + rr);
    m.peak_db = db(peak);
    m.true_peak_db = db(std::max(true_peak(left), true_peak(right)));
    m.rms_db = db(std::sqrt(sq / n));
    m.lufs = -0.691 + 10.0 * std::log10(std::max(k / n, 1e-18));
    m.correlation = lr / std::sqrt(std::max(ll * rr, 1e-18));
    m.mono_drop_db = db(std::sqrt(mono / n)) - m.rms_db;
    return m;
}

} // namespace hammond::levels
