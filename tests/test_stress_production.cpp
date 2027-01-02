// Performance and stress harness for ProductionEngine.
//
//   test_stress_production                     short pass/fail stress run (CTest)
//   test_stress_production --bench             CSV on stdout: timing matrix, stage costs, memory
//   test_stress_production --soak <seconds>    longer randomized pass/fail run
//
// Timing is reported, never asserted: shared virtual machines are too noisy.
#include "TestSupport.h"
#include "hammond/FactoryPresets.h"
#include "hammond/ProductionEngine.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <new>
#include <string>
#include <vector>


// Counts this executable's C++ allocations while armed. C malloc is not seen.
namespace probe {
thread_local bool armed = false;
thread_local std::size_t calls = 0;
std::atomic<std::size_t> bytes{0};
} // namespace probe

#if defined(__GNUC__) || defined(__clang__)
#define NOINLINE __attribute__((noinline))
#else
#define NOINLINE __declspec(noinline)
#endif

NOINLINE void* operator new(std::size_t size) {
    if (probe::armed) ++probe::calls;
    probe::bytes += size;
    if (void* p = std::malloc(size != 0 ? size : 1)) return p;
    throw std::bad_alloc{};
}
NOINLINE void* operator new[](std::size_t size) { return ::operator new(size); }
NOINLINE void operator delete(void* p) noexcept {
    if (probe::armed && p != nullptr) ++probe::calls;
    std::free(p);
}
NOINLINE void operator delete[](void* p) noexcept { ::operator delete(p); }
NOINLINE void operator delete(void* p, std::size_t) noexcept { ::operator delete(p); }
NOINLINE void operator delete[](void* p, std::size_t) noexcept { ::operator delete(p); }

namespace {

using namespace hammond;
using Clock = std::chrono::steady_clock;

constexpr std::uint32_t kMaxBlock = 2048;

struct Rng {
    std::uint32_t state{0x1234567u};
    std::uint32_t next(std::uint32_t n) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state % n;
    }
};

RuntimeProfile load_profile() {
    std::ifstream in(HAMMOND_TEST_PROFILE);
    RuntimeProfile profile{};
    std::string error;
    CHECK(in && load_runtime_profile(in, profile, error));
    return profile;
}

// Everything switched on: the most expensive sound the controls can ask for.
ProductionControls heavy_controls(OversamplingFactor factor) {
    FactoryPreset preset{};
    CHECK(factory_preset_by_index(0, preset));
    ProductionControls c = preset.controls;
    auto& e = c.extended;
    e.oversampling = factor;
    e.scanner_mode = ScannerMode::C3;
    e.vibrato_upper = e.vibrato_lower = true;
    e.ao28_enabled = true;
    e.ao28_drive = 0.8;
    e.spring_reverb_enabled = e.room_reverb_enabled = e.eq_enabled = true;
    e.leslie_enabled = true;
    e.leslie_speed = LeslieSpeed::Fast;
    e.leslie_amp_drive = 0.8;
    e.leakage_level = e.noise_floor = e.ageing = 0.7;
    e.limiter_enabled = true;
    e.dry_bypass_mode = false;
    return c;
}

std::size_t add(std::array<Event, 256>& events, std::size_t count, EventType type,
                Manual manual, std::uint32_t index, double value) {
    events[count] = {0, type, manual, static_cast<std::uint8_t>(index), value};
    return count + 1;
}

// All 122 manual keys, all 25 pedals, all drawbars out, percussion on.
std::size_t full_polyphony(std::array<Event, 256>& events) {
    std::size_t n = 0;
    for (std::uint32_t d = 0; d < 9; ++d) {
        n = add(events, n, EventType::Drawbar, Manual::Upper, d, 8.0);
        n = add(events, n, EventType::Drawbar, Manual::Lower, d, 8.0);
    }
    n = add(events, n, EventType::PedalDrawbar, Manual::Lower, 0, 8.0);
    n = add(events, n, EventType::PedalDrawbar, Manual::Lower, 1, 8.0);
    n = add(events, n, EventType::Percussion, Manual::Upper, 0, 1.0);
    for (std::uint32_t note = 36; note <= 96; ++note) {
        n = add(events, n, EventType::NoteOn, Manual::Upper, note, 100.0);
        n = add(events, n, EventType::NoteOn, Manual::Lower, note, 100.0);
    }
    for (std::uint32_t pedal = 1; pedal <= 25; ++pedal)
        n = add(events, n, EventType::PedalOn, Manual::Lower, pedal, 100.0);
    return n;
}

// A few random musical events for one block, at increasing offsets.
std::size_t churn_events(Rng& rng, std::array<Event, 256>& events, std::uint32_t frames) {
    const std::size_t count = rng.next(6);
    std::uint32_t offset = 0;
    std::size_t n = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto manual = rng.next(2) ? Manual::Upper : Manual::Lower;
        switch (rng.next(7)) {
        case 0: n = add(events, n, EventType::NoteOn, manual, 36 + rng.next(61), 1.0 + rng.next(127)); break;
        case 1: n = add(events, n, EventType::NoteOff, manual, 36 + rng.next(61), 0.0); break;
        case 2: n = add(events, n, EventType::Drawbar, manual, rng.next(9), rng.next(9)); break;
        case 3: n = add(events, n, EventType::Expression, Manual::Upper, 0, rng.next(101) / 100.0); break;
        case 4: n = add(events, n, EventType::Percussion, Manual::Upper, rng.next(4), rng.next(2)); break;
        case 5: n = add(events, n, EventType::PedalOn, Manual::Lower, 1 + rng.next(25), 100.0); break;
        default: n = add(events, n, EventType::PedalOff, Manual::Lower, 1 + rng.next(25), 0.0); break;
        }
        offset += rng.next(frames / 6 + 1);
        events[n - 1].offset = std::min(offset, frames - 1);
    }
    return n;
}

struct Audio {
    std::array<float, kMaxBlock> left{};
    std::array<float, kMaxBlock> right{};
    std::array<Event, 256> events{};
    double peak{0.0};
    std::size_t bad{0};

    void render(ProductionEngine& engine, std::uint32_t frames, std::size_t event_count) {
        const auto result = engine.process_stereo(
            frames, std::span<float>(left.data(), frames), std::span<float>(right.data(), frames),
            std::span<const Event>(events.data(), event_count));
        CHECK(result.status == Status::Ok);
        for (std::uint32_t i = 0; i < frames; ++i) {
            for (const float s : {left[i], right[i]}) {
                if (!std::isfinite(s)) ++bad;
                else peak = std::max(peak, static_cast<double>(std::fabs(s)));
            }
        }
    }
};

// Randomized playing with live settings changes; fails on any fault.
void stress(const RuntimeProfile& profile, double rate, double seconds, std::uint32_t seed) {
    auto engine = std::make_unique<ProductionEngine>();
    auto audio = std::make_unique<Audio>();
    CHECK(engine->prepare(profile, {rate, kMaxBlock, 42, 0}) == Status::Ok);
    CHECK(engine->restore_production_controls(heavy_controls(OversamplingFactor::X2)));

    constexpr std::array<std::uint32_t, 13> sizes{0, 1, 7, 16, 32, 63, 64, 128, 256, 441, 512, 1024, 2048};
    const auto presets = factory_presets();
    Rng rng{seed};
    const auto total = static_cast<std::uint64_t>(seconds * rate);
    std::uint64_t done = 0;
    std::uint64_t blocks = 0;
    double wet_peak = 0.0, dry_peak = 0.0;
    probe::calls = 0;
    probe::armed = true;
    while (done < total) {
        const std::uint32_t frames = sizes[rng.next(static_cast<std::uint32_t>(sizes.size()))];
        std::size_t n = frames > 0 ? churn_events(rng, audio->events, frames) : 0;
        if (blocks == 0) n = full_polyphony(audio->events);
        if (rng.next(24) == 0) {
            auto e = engine->extended_settings();
            switch (rng.next(9)) {
            case 0: e.leslie_speed = static_cast<LeslieSpeed>(rng.next(3)); break;
            case 1: e.scanner_mode = static_cast<ScannerMode>(rng.next(6)); break;
            case 2: e.oversampling = static_cast<OversamplingFactor>(rng.next(3)); break;
            case 3: e.generator_run = !e.generator_run; break;
            case 4: e.dry_bypass_mode = !e.dry_bypass_mode; break;
            case 5: e.spring_reverb_enabled = !e.spring_reverb_enabled; break;
            case 6: e.room_reverb_enabled = !e.room_reverb_enabled; break;
            case 7: e.leslie_enabled = !e.leslie_enabled; break;
            default: e.vibrato_upper = !e.vibrato_upper; break;
            }
            CHECK(engine->set_extended_settings(e));
        }
        if (rng.next(200) == 0) {
            auto c = presets[rng.next(static_cast<std::uint32_t>(presets.size()))].controls;
            c.extended.limiter_enabled = true;
            CHECK(engine->restore_production_controls(c));
        }
        const bool dry = engine->extended_settings().dry_bypass_mode;
        audio->peak = 0.0;
        audio->render(*engine, frames, n);
        if (dry) dry_peak = std::max(dry_peak, audio->peak);
        else wet_peak = std::max(wet_peak, audio->peak);
        done += frames;
        ++blocks;
    }
    probe::armed = false;
    std::printf("stress rate=%.0f seconds=%.2f blocks=%llu production_peak=%.3f dry_peak=%.3f nonfinite=%zu allocations=%zu\n",
                rate, seconds, static_cast<unsigned long long>(blocks), wet_peak, dry_peak, audio->bad,
                probe::calls);
    CHECK(audio->bad == 0);
    CHECK(probe::calls == 0);
    CHECK(wet_peak > 0.01);
    CHECK(wet_peak <= 1.0); // The limiter is always on here.
    CHECK(dry_peak <= 8.0); // Dry bypass has no limiter.
}

// After every key is lifted and the room effects are off, the organ goes quiet.
void release_to_silence(const RuntimeProfile& profile) {
    auto engine = std::make_unique<ProductionEngine>();
    auto audio = std::make_unique<Audio>();
    CHECK(engine->prepare(profile, {48000.0, kMaxBlock, 42, 0}) == Status::Ok);
    auto c = heavy_controls(OversamplingFactor::X2);
    c.extended.spring_reverb_enabled = c.extended.room_reverb_enabled = false;
    c.extended.leakage_level = c.extended.noise_floor = 0.0;
    CHECK(engine->restore_production_controls(c));
    audio->render(*engine, 512, full_polyphony(audio->events));
    for (int i = 0; i < 40; ++i) audio->render(*engine, 512, 0);
    const double playing = audio->peak;
    std::size_t n = add(audio->events, 0, EventType::AllNotesOff, Manual::Upper, 0, 0.0);
    n = add(audio->events, n, EventType::AllNotesOff, Manual::Lower, 0, 0.0);
    n = add(audio->events, n, EventType::PedalAllNotesOff, Manual::Lower, 0, 0.0);
    audio->render(*engine, 512, n);
    for (int i = 0; i < 280; ++i) audio->render(*engine, 512, 0); // 3 s
    audio->peak = 0.0;
    for (int i = 0; i < 40; ++i) audio->render(*engine, 512, 0);
    std::printf("release playing_peak=%.3f tail_peak=%.6f\n", playing, audio->peak);
    CHECK(audio->peak < 0.01 * playing);
}

double resident_kib(const char* key) {
    std::ifstream status("/proc/self/status"); // Linux only; 0 elsewhere.
    std::string word;
    double value = 0.0;
    while (status >> word)
        if (word == key) { status >> value; break; }
    return value;
}

struct Timing {
    double mean_us, median_us, p95_us, p99_us, max_us, load_percent;
    std::size_t overruns, blocks;
};

// Times `seconds` of held full or played audio, after a warm-up.
Timing measure(const RuntimeProfile& profile, double rate, std::uint32_t frames,
               const ProductionControls& controls, double seconds, bool automate) {
    auto engine = std::make_unique<ProductionEngine>();
    auto audio = std::make_unique<Audio>();
    CHECK(engine->prepare(profile, {rate, kMaxBlock, 42, 0}) == Status::Ok);
    CHECK(engine->restore_production_controls(controls));
    const std::size_t held = full_polyphony(audio->events);
    audio->render(*engine, frames, held);
    for (std::uint64_t f = 0; f < static_cast<std::uint64_t>(0.25 * rate); f += frames)
        audio->render(*engine, frames, 0);

    const auto blocks = static_cast<std::size_t>(seconds * rate / frames) + 1;
    std::vector<double> us(blocks);
    Rng rng{99};
    const double deadline = 1.0e6 * frames / rate;
    probe::calls = 0;
    for (std::size_t b = 0; b < blocks; ++b) {
        const std::size_t n = automate ? churn_events(rng, audio->events, frames) : 0;
        probe::armed = true;
        const auto start = Clock::now();
        const auto result = engine->process_stereo(
            frames, std::span<float>(audio->left.data(), frames),
            std::span<float>(audio->right.data(), frames),
            std::span<const Event>(audio->events.data(), n));
        const auto stop = Clock::now();
        probe::armed = false;
        CHECK(result.status == Status::Ok);
        us[b] = std::chrono::duration<double, std::micro>(stop - start).count();
    }
    CHECK(probe::calls == 0);
    Timing t{};
    t.blocks = blocks;
    for (const double v : us) {
        t.mean_us += v / static_cast<double>(blocks);
        if (v > deadline) ++t.overruns;
    }
    std::sort(us.begin(), us.end());
    const auto at = [&](double q) { return us[static_cast<std::size_t>(q * static_cast<double>(blocks - 1))]; };
    t.median_us = at(0.5);
    t.p95_us = at(0.95);
    t.p99_us = at(0.99);
    t.max_us = us.back();
    t.load_percent = 100.0 * t.mean_us / deadline;
    return t;
}

void bench(const RuntimeProfile& profile) {
    std::FILE* const out = stdout;

    const double rss_before = resident_kib("VmRSS:");
    const std::size_t heap_before = probe::bytes;
    auto engine = std::make_unique<ProductionEngine>();
    CHECK(engine->prepare(profile, {48000.0, kMaxBlock, 42, 0}) == Status::Ok);
    std::fprintf(out, "memory,heap_bytes_new_and_prepare,%zu\n", probe::bytes - heap_before);
    std::fprintf(out, "memory,rss_growth_kib,%.0f\n", resident_kib("VmRSS:") - rss_before);

    // Control-thread cost of loading a preset and changing settings.
    const auto presets = factory_presets();
    double worst = 0.0, total = 0.0;
    for (const auto& preset : presets) {
        const auto start = Clock::now();
        CHECK(engine->restore_production_controls(preset.controls));
        const double us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        worst = std::max(worst, us);
        total += us;
    }
    std::fprintf(out, "preset_load_us,mean,%.2f,max,%.2f\n", total / static_cast<double>(presets.size()), worst);

    const auto row = [&](const char* label, double rate, std::uint32_t frames,
                         const ProductionControls& c, double seconds, bool automate) {
        const Timing t = measure(profile, rate, frames, c, seconds, automate);
        std::fprintf(out, "%s,%.0f,%u,%zu,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%zu\n", label, rate, frames,
                     t.blocks, t.load_percent, t.mean_us, t.median_us, t.p95_us, t.p99_us, t.max_us,
                     t.overruns);
        std::fflush(out);
    };
    std::fprintf(out, "case,rate,frames,blocks,load_percent,mean_us,median_us,p95_us,p99_us,max_us,overruns\n");

    const auto heavy = heavy_controls(OversamplingFactor::X2);
    for (const double rate : {44100.0, 48000.0, 88200.0, 96000.0, 192000.0})
        for (const std::uint32_t frames : {1u, 16u, 32u, 64u, 128u, 256u, 441u, 512u, 1024u, 2048u})
            row("matrix", rate, frames, heavy, 1.0, true);
    for (const double rate : {48000.0, 96000.0}) {
        row("oversampling_x1", rate, 128, heavy_controls(OversamplingFactor::X1), 3.0, false);
        row("oversampling_x2", rate, 128, heavy, 3.0, false);
        row("oversampling_x4", rate, 128, heavy_controls(OversamplingFactor::X4), 3.0, false);
    }

    // Stage cost: each row switches one thing off from the same heavy sound.
    const auto without = [&](const char* label, auto&& change) {
        auto c = heavy;
        change(c.extended);
        row(label, 48000.0, 128, c, 3.0, false);
    };
    without("stage_all_on", [](ExtendedSettings&) {});
    without("stage_no_leslie", [](ExtendedSettings& e) { e.leslie_enabled = false; });
    without("stage_no_preamp", [](ExtendedSettings& e) { e.ao28_enabled = false; });
    without("stage_no_scanner", [](ExtendedSettings& e) { e.vibrato_upper = e.vibrato_lower = false; });
    without("stage_no_spring", [](ExtendedSettings& e) { e.spring_reverb_enabled = false; });
    without("stage_no_room_eq", [](ExtendedSettings& e) { e.room_reverb_enabled = e.eq_enabled = false; });
    without("stage_ideal_contacts", [](ExtendedSettings& e) { e.keyclick_level = 0.0; });
    without("stage_dry_bypass", [](ExtendedSettings& e) { e.dry_bypass_mode = true; });

    for (std::size_t i = 0; i < presets.size(); ++i) {
        char label[32];
        std::snprintf(label, sizeof label, "preset_%02zu", i);
        row(label, 48000.0, 128, presets[i].controls, 0.5, false);
    }
    std::fprintf(out, "memory,peak_rss_kib,%.0f\n", resident_kib("VmHWM:"));
}

} // namespace

int main(int argc, char** argv) {
    const RuntimeProfile profile = load_profile();
    if (argc > 1 && std::strcmp(argv[1], "--bench") == 0) {
        bench(profile);
        return 0;
    }
    const bool soak = argc > 2 && std::strcmp(argv[1], "--soak") == 0;
    const double total = soak ? std::atof(argv[2]) : 4.0;
    CHECK(total > 0.0);
    release_to_silence(profile);
    constexpr std::array<double, 5> rates{44100.0, 48000.0, 88200.0, 96000.0, 192000.0};
    // A soak runs in 10 s slices, each a fresh engine and a new seed.
    const double slice = soak ? 10.0 : total / static_cast<double>(rates.size());
    std::uint32_t seed = 1;
    for (double done = 0.0; done < total - 1.0e-9; done += slice, ++seed)
        stress(profile, rates[(seed - 1) % rates.size()], slice, seed * 2654435761u | 1u);
    return 0;
}
