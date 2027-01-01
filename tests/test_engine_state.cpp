// Switching between the production chain and dry bypass: keys released while
// bypassed stay released, old tails do not return and the switch does not click.

#include "TestSupport.h"
#include "hammond/ConsoleModel.h"
#include "hammond/ProductionEngine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <vector>

namespace {

using namespace hammond;
constexpr std::uint32_t kBlock = 256;

struct Rig {
    ProductionEngine engine{};
    ExtendedSettings settings{};
    std::vector<float> out{};

    explicit Rig(bool dry = false) {
        CHECK(engine.prepare(load_test_profile(), {48000.0, kBlock, 1, 0}) == Status::Ok);
        ControlSnapshot c{};
        c.drawbars[0][1] = {8, 8, 8, 0, 0, 0, 0, 0, 0};
        c.pedal_drawbars = {8, 8};
        CHECK(engine.restore_controls(c));
        settings.noise_floor = 0.0;
        settings.leakage_level = 0.0;
        settings.dry_bypass_mode = dry;
        apply();
    }
    void apply() { CHECK(engine.set_extended_settings(settings)); }
    void mode(bool dry) {
        settings.dry_bypass_mode = dry;
        apply();
    }
    void send(std::initializer_list<Event> events) {
        std::array<float, kBlock> l{};
        std::array<float, kBlock> r{};
        CHECK(engine.process_stereo(kBlock, l, r, {events.begin(), events.size()}).status ==
              Status::Ok);
        out.insert(out.end(), l.begin(), l.end());
    }
    void run(double seconds) {
        for (int b = 0; b < static_cast<int>(seconds * 48000.0 / kBlock); ++b) send({});
    }
    double peak(double seconds) {
        const std::size_t from = out.size();
        run(seconds);
        double p = 0.0;
        for (std::size_t i = from; i < out.size(); ++i) p = std::max(p, std::fabs(double{out[i]}));
        return p;
    }
};

const Event kOn{0, EventType::NoteOn, Manual::Upper, 60, 100.0};
const Event kOff{0, EventType::NoteOff, Manual::Upper, 60, 0.0};
const Event kPedalOn{0, EventType::PedalOn, Manual::Lower, 1, 100.0};
const Event kPedalOff{0, EventType::PedalOff, Manual::Lower, 1, 0.0};

void test_release_while_bypassed(const Event& on, const Event& off, bool wet_effects) {
    Rig rig;
    rig.settings.spring_reverb_enabled = rig.settings.room_reverb_enabled = wet_effects;
    rig.apply();
    rig.send({on});
    CHECK(rig.peak(1.0) > 0.01);
    rig.mode(true);
    rig.send({off});
    rig.run(1.0);
    rig.mode(false);
    const double left_over = rig.peak(0.5);
    std::cout << "left over after release in bypass " << left_over << '\n';
    CHECK(left_over < 1.0e-3);
}

void test_pressed_while_bypassed() {
    Rig rig(true);
    rig.send({kOn});
    rig.run(0.2);
    rig.mode(false);
    CHECK(rig.peak(0.5) > 0.01);
    rig.send({kOff});
    rig.run(3.0);
    CHECK(rig.peak(0.2) < 1.0e-3);
}

// After the fade, bypass is the same signal as an organ that never left it.
void test_dry_matches_reference() {
    Rig switched;
    Rig reference(true);
    const Event percussion{0, EventType::Percussion, Manual::Upper, 0, 1.0};
    switched.send({percussion, kOn});
    reference.send({percussion, kOn});
    switched.run(0.3);
    reference.run(0.3);
    switched.mode(true);
    switched.run(0.05);
    reference.run(0.05);
    const std::size_t from = switched.out.size();
    switched.send({kOff});
    reference.send({kOff});
    switched.send({kOn});
    reference.send({kOn});
    for (std::size_t i = from; i < switched.out.size(); ++i) {
        CHECK(switched.out[i] == reference.out[i]);
    }
}

// Largest sample-to-sample step in [from, to).
double step(const std::vector<float>& x, std::size_t from, std::size_t to) {
    double worst = 0.0;
    for (std::size_t i = from; i < to; ++i) {
        worst = std::max(worst, std::fabs(double{x[i]} - double{x[i - 1]}));
    }
    return worst;
}

void test_no_click(const char* name, const ExtendedSettings& extra, const Event* before) {
    Rig rig;
    rig.settings = extra;
    rig.apply();
    rig.send({kOn});
    rig.run(0.5);
    if (before != nullptr) {
        rig.send({*before});
    }
    rig.settings.generator_run = extra.generator_run && name[0] != 'm';
    rig.apply();
    for (const bool dry : {true, false, true, false}) {
        rig.run(0.05);
        const std::size_t at = rig.out.size();
        rig.mode(dry);
        rig.run(0.1);
        const double jump = step(rig.out, at, at + 480);
        const double normal = std::max(step(rig.out, at - 2048, at),
                                       step(rig.out, at + 960, rig.out.size()));
        std::cout << name << (dry ? " to dry " : " to full ") << jump << " vs " << normal << '\n';
        CHECK(jump <= 1.5 * normal + 0.002);
    }
}

// One Engine renders both ways, as in the plugin.
void test_shared_engine() {
    const ProcessSpec spec{48000.0, kBlock, 1, 0};
    Engine switched;
    Engine steady;
    for (Engine* e : {&switched, &steady}) {
        CHECK(e->prepare(load_test_profile(), spec, make_vintage_console_model()) == Status::Ok);
        ControlSnapshot c{};
        c.drawbars[0][1] = {8, 8, 8, 0, 0, 0, 0, 0, 0};
        c.pedal_drawbars = {8, 8};
        CHECK(e->restore_controls(c));
    }
    std::array<double, kBlock> u{}, p{}, u_ref{}, p_ref{};
    std::array<float, kBlock> mono{};
    const auto split = [](Engine& e, std::array<double, kBlock>& upper,
                          std::array<double, kBlock>& pedal, std::span<const Event> events) {
        CHECK(e.process_split(kBlock, upper, {}, pedal, {}, {}, {}, events).status == Status::Ok);
    };
    const std::array<Event, 2> on{{kPedalOn, kOn}};
    split(switched, u, p, on);
    split(steady, u_ref, p_ref, on);
    const std::array<Event, 1> off{{kPedalOff}};
    CHECK(switched.process(kBlock, mono, off).status == Status::Ok);
    split(steady, u_ref, p_ref, off);
    for (int b = 0; b < 40; ++b) split(steady, u_ref, p_ref, {});
    for (int b = 0; b < 40; ++b) CHECK(switched.process(kBlock, mono, {}).status == Status::Ok);
    // The dry path runs at the profile's pitches, so only continuity can be
    // compared: a stale oscillator would jump when it relocks to its phase.
    std::vector<double> after;
    std::vector<double> ref;
    double pedal = 0.0;
    for (int block = 0; block < 8; ++block) {
        split(switched, u, p, {});
        split(steady, u_ref, p_ref, {});
        after.insert(after.end(), u.begin(), u.end());
        ref.insert(ref.end(), u_ref.begin(), u_ref.end());
        for (const double v : p) pedal = std::max(pedal, std::fabs(v));
    }
    double jump = 0.0;
    double normal = 0.0;
    for (std::size_t i = 1; i < after.size(); ++i) {
        jump = std::max(jump, std::fabs(after[i] - after[i - 1]));
        normal = std::max(normal, std::fabs(ref[i] - ref[i - 1]));
    }
    std::cout << "shared engine: pedal " << pedal << " step " << jump << " vs " << normal << '\n';
    CHECK(pedal == 0.0);
    CHECK(jump < 1.3 * normal);
}

} // namespace

int main() {
    test_release_while_bypassed(kOn, kOff, false);
    test_release_while_bypassed(kPedalOn, kPedalOff, false);
    test_release_while_bypassed(kOn, kOff, true);
    test_pressed_while_bypassed();
    test_dry_matches_reference();
    ExtendedSettings s{};
    s.noise_floor = 0.0;
    test_no_click("held", s, nullptr);
    test_no_click("released", s, &kOff);
    test_no_click("motor off", s, nullptr);
    const Event percussion{0, EventType::Percussion, Manual::Upper, 0, 1.0};
    test_no_click("percussion", s, &percussion);
    test_shared_engine();
    return 0;
}
