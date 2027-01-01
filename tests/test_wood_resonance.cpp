// Cabinet panels and console thumps: bounded, decaying, and driven by playing.
#include "TestSupport.h"
#include "../src/dsp/WoodResonance.h"
#include "hammond/Engine.h"

#include <cmath>
#include <vector>

using namespace hammond;

namespace {

void test_thumps_decay() {
    for (const double rate : {22050.0, 48000.0, 384000.0}) {
        dsp::ConsoleThumps thumps;
        thumps.prepare(rate);
        double early = 0.0;
        double late = 0.0;
        for (int n = 0; n < static_cast<int>(rate); ++n) {
            double l = 0.0;
            double r = 0.0;
            thumps.process(n == 0 ? 1.0 / thumps.key_alpha : 0.0,
                           n == 0 ? 1.0 / thumps.pedal_alpha : 0.0, 1.0, l, r);
            CHECK(std::isfinite(l) && std::fabs(l) < 10.0);
            if (n < rate * 0.1) early += l * l;
            if (n > rate * 0.8) late += l * l;
        }
        CHECK(early > 0.0 && late < 1.0e-9 * early);
        CHECK(thumps.ringing == 0);
    }
}

// One impulse per key or pedal that lands or lifts, and none for a repeat.
void test_engine_marks_movements() {
    Engine engine;
    CHECK(engine.prepare(load_test_profile(), {48000.0, 512, 1, 0},
                         make_vintage_console_model()) == Status::Ok);
    std::vector<double> keys(512), pedals(512);
    PhysicalSplitOptions options{};
    options.key_thump_output = keys;
    options.pedal_thump_output = pedals;
    const std::vector<Event> events{
        {10, EventType::NoteOn, Manual::Upper, 60, 127.0},
        {20, EventType::NoteOn, Manual::Upper, 60, 127.0},
        {30, EventType::PedalOn, Manual::Lower, 1, 127.0},
        {40, EventType::PedalOn, Manual::Lower, 1, 127.0},
        {50, EventType::NoteOff, Manual::Upper, 60, 0.0},
        {60, EventType::PedalOff, Manual::Lower, 1, 0.0},
    };
    CHECK(engine.process_split(512, {}, {}, {}, {}, {}, {}, events, options).status == Status::Ok);
    for (std::size_t i = 0; i < 512; ++i) {
        CHECK(keys[i] == (i == 10 ? 1.0 : i == 50 ? 0.45 : 0.0));
        CHECK(pedals[i] == (i == 30 ? 1.0 : i == 60 ? 0.45 : 0.0));
    }
}

} // namespace

int main() {
    test_thumps_decay();
    test_engine_marks_movements();
    return 0;
}
