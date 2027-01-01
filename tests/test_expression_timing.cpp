// Expression (swell pedal) events must act at their own sample, not at the
// start of the block that contains them.
#include "hammond/HostTimeline.h"
#include "hammond/ParameterBridge.h"
#include "hammond/ProductionEngine.h"
#include "hammond/Profile.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <memory>
#include <vector>

using namespace hammond;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}

constexpr std::uint32_t kTotal = 16384;

const RuntimeProfile& profile() {
    static const RuntimeProfile p = [] {
        RuntimeProfile loaded{};
        std::ifstream in(HAMMOND_TEST_PROFILE);
        std::string error;
        check(load_runtime_profile(in, loaded, error), "load profile");
        return loaded;
    }();
    return p;
}

Event key(std::uint32_t offset, std::uint8_t note) {
    Event e{};
    e.offset = offset; e.type = EventType::NoteOn; e.manual = Manual::Upper;
    e.index = note; e.value = 1.0;
    return e;
}
Event pedal(std::uint32_t offset, double value) {
    Event e{};
    e.offset = offset; e.type = EventType::Expression; e.value = value;
    return e;
}

struct Stereo { std::vector<float> l, r; };

// Renders an absolute-time event list through blocks of the given sizes (cycled).
Stereo render(const std::vector<Event>& events, const std::vector<std::uint32_t>& sizes,
              bool percussion = false) {
    auto engine = std::make_unique<ProductionEngine>();
    check(engine->prepare(profile(), ProcessSpec{48000.0, 4096}) == Status::Ok, "prepare");
    auto controls = engine->controls_snapshot();
    for (auto& bank : controls.drawbars[0]) bank = {8, 8, 8, 0, 0, 0, 0, 0, 0};
    controls.percussion.enabled = percussion;
    check(engine->restore_controls(controls), "registration");
    Stereo out{std::vector<float>(kTotal), std::vector<float>(kTotal)};
    std::vector<Event> block;
    std::size_t next = 0, turn = 0;
    for (std::uint32_t pos = 0; pos < kTotal;) {
        const auto n = std::min(sizes[turn++ % sizes.size()], kTotal - pos);
        block.clear();
        while (next < events.size() && events[next].offset < pos + n) {
            block.push_back(events[next++]);
            block.back().offset -= pos;
        }
        // A zero-length block in the middle must not disturb anything.
        if (turn == 2) check(engine->process_stereo(0, {}, {}, {}).status == Status::Ok, "empty");
        check(engine->process_stereo(n, {out.l.data() + pos, n}, {out.r.data() + pos, n},
                                     block).status == Status::Ok, "render");
        pos += n;
    }
    return out;
}

double peak_difference(const Stereo& a, const Stereo& b, std::size_t from, std::size_t to) {
    double peak = 0.0;
    for (std::size_t i = from; i < to; ++i) {
        peak = std::max({peak, std::fabs(double(a.l[i]) - b.l[i]),
                         std::fabs(double(a.r[i]) - b.r[i])});
    }
    return peak;
}

std::vector<Event> chord(std::vector<Event> pedals) {
    std::vector<Event> events{key(0, 60), key(0, 64), key(0, 67)};
    events.insert(events.end(), pedals.begin(), pedals.end());
    std::stable_sort(events.begin(), events.end(),
                     [](const Event& a, const Event& b) { return a.offset < b.offset; });
    return events;
}

void causality_and_gestures(bool percussion) {
    const auto still = render(chord({}), {2048}, percussion);
    // Change at the last sample of a block and in the middle of one.
    for (const std::uint32_t at : {2047U, 4096U, 5000U}) {
        const auto moved = render(chord({pedal(at, 0.05)}), {2048}, percussion);
        check(peak_difference(still, moved, 0, at) == 0.0, "no change before the event");
        check(peak_difference(still, moved, at, kTotal) > 1.0e-3, "change after the event");
    }
    // Down and up again inside one block.
    const auto gesture = render(chord({pedal(4200, 0.05), pedal(5200, 1.0)}), {2048}, percussion);
    check(peak_difference(still, gesture, 0, 4200) == 0.0, "gesture is causal");
    const auto heard = peak_difference(still, gesture, 4200, 6144);
    std::cout << "gesture peak difference " << heard << '\n';
    check(heard > 1.0e-2, "gesture within one block is audible");
}

void partitions() {
    std::vector<Event> pedals{pedal(0, 0.6), pedal(700, 0.1), pedal(701, 0.9),
                              pedal(3000, 0.0), pedal(3100, 1.0), pedal(9000, 0.3)};
    for (std::uint32_t at = 10000; at < 12000; at += 37) {
        pedals.push_back(pedal(at, (at / 37) % 2 != 0 ? 0.2 : 0.95));
    }
    pedals.push_back(pedal(kTotal - 1, 0.5));
    const auto events = chord(pedals);
    const auto reference = render(events, {2048});
    const auto single = render(events, {1});
    for (const auto& other : {single, render(events, {64}), render(events, {512}),
                              render(events, {1, 17, 333, 64, 999})}) {
        const auto d = peak_difference(reference, other, 0, kTotal);
        std::cout << "partition peak difference " << d << '\n';
        check(d == 0.0, "block size does not change the result");
    }
}

// The plugin's path: HostTimeline::process_split feeding process_split_chain,
// with a continuous host ramp, percussion and a Leslie speed-up under way.
Stereo render_host_ramp(std::uint32_t block) {
    auto timeline = std::make_unique<HostTimeline>();
    auto post = std::make_unique<ProductionEngine>();
    check(timeline->prepare(profile(), ProcessSpec{48000.0, 4096},
                            make_vintage_console_model()) == Status::Ok, "prepare timeline");
    check(post->prepare_post_chain(48000.0, 4096) == Status::Ok, "prepare chain");
    auto controls = timeline->engine().controls_snapshot();
    for (auto& bank : controls.drawbars[0]) bank = {8, 8, 8, 0, 0, 0, 0, 0, 0};
    controls.percussion.enabled = true;
    Stereo out{std::vector<float>(kTotal), std::vector<float>(kTotal)};
    std::vector<double> u(4096), lo(4096), pd(4096), cu(4096), cl(4096), load(4096), perc(4096),
        expr(4096);
    constexpr std::uint32_t kRampEnd = 12288;
    const auto ramp = [](std::uint32_t t) { return 1.0 - 0.9 * double(t + 1) / kRampEnd; };
    ExtendedSettings settings{};
    for (std::uint32_t pos = 0; pos < kTotal; pos += block) {
        const auto n = block;
        if (pos == 4096) {
            settings.leslie_speed = LeslieSpeed::Fast;
            check(post->set_extended_settings(settings), "speed up");
        }
        std::vector<HostParameterPoint> points;
        if (pos < kRampEnd) {
            const auto last = std::min(pos + n, kRampEnd) - 1;
            points.push_back({static_cast<std::int32_t>(last - pos), ramp(last)});
        }
        const HostParameterQueue queue{8192U, points};
        std::vector<HostMusicalEvent> notes;
        if (pos == 0) {
            for (const std::uint8_t pitch : {std::uint8_t{60}, std::uint8_t{64}, std::uint8_t{67}}) {
                notes.emplace_back(HostNoteEvent{0, HostNoteKind::On, 0, 0, pitch, 100, -1});
            }
        }
        PhysicalSplitOptions options{};
        options.percussion_output = {perc.data(), n};
        options.expression_output = {expr.data(), n};
        const auto ok = timeline->process_split(
            n, u, lo, pd, cu, cl, load,
            points.empty() ? std::span<const HostParameterQueue>{} : std::span{&queue, 1},
            notes, pos == 0 ? std::span{&controls, 1} : std::span<ControlSnapshot>{}, options);
        check(ok.ok(), "timeline render");
        check(post->process_split_chain(n, u, lo, pd, cu, cl, load, timeline->engine().expression(),
                  {out.l.data() + pos, n}, {out.r.data() + pos, n}, options.percussion_output,
                  {}, {}, options.expression_output) == Status::Ok, "chain render");
    }
    return out;
}

void host_ramp() {
    const auto reference = render_host_ramp(4096);
    for (const std::uint32_t block : {64U, 256U, 2048U}) {
        const auto d = peak_difference(reference, render_host_ramp(block), 0, kTotal);
        std::cout << "host ramp partition difference " << d << '\n';
        // Interpolating a ramp from different block ends rounds differently.
        check(d < 1.0e-6, "host ramp is independent of block size");
    }
}

} // namespace

int main() {
    host_ramp();
    causality_and_gestures(false);
    causality_and_gestures(true);
    partitions();
    return failures == 0 ? 0 : 1;
}
