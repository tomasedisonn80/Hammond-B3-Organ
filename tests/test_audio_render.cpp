// Audio render tests for the full production chain: every accepted sample rate
// renders sanely, and no setting change clicks while a chord is held.

#include "TestSupport.h"
#include "hammond/ProductionEngine.h"
#include "../src/dsp/Limiter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iostream>
#include <vector>
#include <initializer_list>

namespace {

using namespace hammond;
constexpr std::uint32_t kBlock = 256;

struct Render {
    std::vector<float> left;
    std::vector<float> right;
};

void render(ProductionEngine& engine, double seconds, Render& out) {
    std::array<float, kBlock> l{};
    std::array<float, kBlock> r{};
    const auto blocks = static_cast<std::size_t>(seconds * engine.sample_rate() / kBlock) + 1U;
    for (std::size_t b = 0; b < blocks; ++b) {
        CHECK(engine.process_stereo(kBlock, l, r, {}).status == Status::Ok);
        out.left.insert(out.left.end(), l.begin(), l.end());
        out.right.insert(out.right.end(), r.begin(), r.end());
    }
}

void hold_chord(ProductionEngine& engine, const ExtendedSettings& settings, double rate) {
    CHECK(engine.prepare(load_test_profile(), {rate, kBlock, 1, 0}) == Status::Ok);
    ControlSnapshot controls{};
    controls.drawbars[0][1] = {8, 8, 8, 0, 0, 0, 0, 0, 0};
    CHECK(engine.restore_controls(controls));
    CHECK(engine.set_extended_settings(settings));
    const std::array<Event, 2> chord{{
        {0, EventType::NoteOn, Manual::Upper, 48, 110.0},
        {0, EventType::NoteOn, Manual::Upper, 55, 110.0},
    }};
    std::array<float, kBlock> l{};
    std::array<float, kBlock> r{};
    CHECK(engine.process_stereo(kBlock, l, r, chord).status == Status::Ok);
}

// Largest second difference: a step or kink stands far above a smooth signal.
double roughness(const Render& audio, std::size_t begin, std::size_t end) {
    double worst = 0.0;
    for (const auto* ch : {&audio.left, &audio.right}) {
        for (std::size_t i = std::max<std::size_t>(begin, 2); i < std::min(end, ch->size()); ++i) {
            const double d = static_cast<double>((*ch)[i]) - 2.0 * (*ch)[i - 1] + (*ch)[i - 2];
            worst = std::max(worst, std::fabs(d));
        }
    }
    return worst;
}

void test_sample_rates() {
    for (const double rate : {22050.0, 44100.0, 47999.5, 48000.0, 88200.0, 96000.0,
                              176400.0, 192000.0, 384000.0}) {
        ExtendedSettings s{};
        s.vibrato_upper = true;
        s.room_reverb_enabled = true;
        s.oversampling = OversamplingFactor::X4;
        ProductionEngine engine;
        hold_chord(engine, s, rate);
        Render audio;
        render(engine, 0.5, audio);
        double peak = 0.0;
        for (const float v : audio.left) {
            CHECK(std::isfinite(v));
            peak = std::max(peak, std::fabs(static_cast<double>(v)));
        }
        std::cout << "rate " << rate << " peak " << peak << '\n';
        CHECK(peak > 0.01 && peak <= 1.0);
    }
    ProductionEngine engine;
    for (const double rate : {0.0, 8000.0, 500000.0, std::nan("")}) {
        CHECK(engine.prepare(load_test_profile(), {rate, kBlock, 1, 0}) == Status::InvalidSpec);
    }
}

struct Change {
    const char* name;
    std::function<void(ExtendedSettings&)> setup;
    std::function<void(ExtendedSettings&)> apply;
};

void test_no_clicks() {
    using S = ExtendedSettings;
    const auto none = [](S&) {};
    const auto vib = [](S& s) { s.vibrato_upper = true; };
    const auto room = [](S& s) { s.room_reverb_enabled = true; };
    const auto eq = [](S& s) { s.eq_enabled = true; s.eq_low_db = 9.0; s.eq_high_db = -9.0; };
    const std::vector<Change> changes{
        {"leslie off", none, [](S& s) { s.leslie_enabled = false; }},
        {"leslie on", [](S& s) { s.leslie_enabled = false; }, [](S& s) { s.leslie_enabled = true; }},
        {"leslie model", none, [](S& s) { s.leslie_model = LeslieModel::Model147; }},
        {"leslie speed", none, [](S& s) { s.leslie_speed = LeslieSpeed::Fast; }},
        {"amp drive", none, [](S& s) { s.leslie_amp_drive = 1.0; }},
        {"mic distance", none, [](S& s) { s.leslie_mic_distance = 1.0; }},
        {"mic spread", none, [](S& s) { s.leslie_mic_spread = 0.0; }},
        {"horn balance", none, [](S& s) { s.leslie_horn_drum_balance = 1.0; }},
        {"ao28 off", none, [](S& s) { s.ao28_enabled = false; }},
        {"ao28 drive", none, [](S& s) { s.ao28_drive = 1.0; }},
        {"oversampling", none, [](S& s) { s.oversampling = OversamplingFactor::X4; }},
        {"no oversampling", none, [](S& s) { s.oversampling = OversamplingFactor::X1; }},
        {"spring off", none, [](S& s) { s.spring_reverb_enabled = false; }},
        {"spring mix", none, [](S& s) { s.spring_reverb_mix = 1.0; }},
        {"vibrato on", none, vib},
        {"vibrato off", vib, [](S& s) { s.vibrato_upper = false; }},
        {"scanner depth", vib, [](S& s) { s.scanner_mode = ScannerMode::C1; }},
        {"scanner chorus to vibrato", vib, [](S& s) { s.scanner_mode = ScannerMode::V3; }},
        {"tonewheel model", none, [](S& s) { s.tonewheel_model = TonewheelModel::AgedGritty; }},
        {"leakage", none, [](S& s) { s.leakage_level = 1.0; }},
        {"ageing", none, [](S& s) { s.ageing = 1.0; }},
        {"organ serial", [](S& s) { s.ageing = 1.0; }, [](S& s) { s.organ_serial = 42; }},
        {"noise floor", none, [](S& s) { s.noise_floor = 1.0; }},
        {"tap loading", none, [](S& s) { s.tap_loading = 1.0; }},
        {"room on", none, room},
        {"room size", room, [](S& s) { s.room_reverb_size = 1.0; }},
        {"eq on", none, eq},
        {"eq off", eq, [](S& s) { s.eq_enabled = false; }},
        {"output gain", none, [](S& s) { s.output_gain_db = -18.0; }},
        {"limiter off", [](S& s) { s.output_gain_db = 12.0; },
         [](S& s) { s.limiter_enabled = false; s.output_gain_db = 0.0; }},
    };

    bool clean = true;
    for (const auto& change : changes) {
        ExtendedSettings settings{};
        change.setup(settings);
        ProductionEngine engine;
        hold_chord(engine, settings, 48000.0);
        Render audio;
        render(engine, 1.0, audio);
        const std::size_t at = audio.left.size();
        change.apply(settings);
        CHECK(engine.set_extended_settings(settings));
        render(engine, 1.0, audio);
        // Reference: the signal before the change and well after it.
        const double steady = std::max(roughness(audio, at - 24000, at),
                                       roughness(audio, at + 24000, audio.left.size()));
        const double ratio = roughness(audio, at, at + 4800) / steady;
        std::cout << change.name << ": " << ratio << '\n';
        if (ratio > 2.0) clean = false;
    }
    CHECK(clean);
}

// Keying circuit: chatter only while contacts move, and busbar loading only
// once several contacts share a wheel or busbar.
void test_contact_chatter_and_loading() {
    const auto run = [](double loading, std::initializer_list<std::uint8_t> notes,
                        double& click_early, double& click_late) {
        Engine engine;
        CHECK(engine.prepare(load_test_profile(), {48000.0, 4800, 1, 0},
                             make_vintage_console_model()) == Status::Ok);
        ControlSnapshot controls{};
        controls.drawbars[0][1] = {0, 0, 8, 0, 0, 0, 0, 0, 0};
        CHECK(engine.restore_controls(controls));
        std::vector<Event> on;
        for (const auto note : notes) on.push_back({0, EventType::NoteOn, Manual::Upper, note, 100.0});
        std::vector<double> upper(4800), click(4800);
        PhysicalSplitOptions options{};
        options.leakage_level = 0.0;
        options.tap_loading = loading;
        CHECK(engine.process_split(4800, upper, {}, {}, click, {}, {}, on, options).status == Status::Ok);
        click_early = click_late = 0.0;
        double energy = 0.0;
        for (std::size_t i = 0; i < upper.size(); ++i) {
            (i < 480 ? click_early : click_late) += std::fabs(click[i]);
            if (i >= 960) energy += upper[i] * upper[i];
        }
        return std::sqrt(energy);
    };
    double early = 0.0;
    double late = 0.0;
    const double one = run(0.0, {60}, early, late);
    CHECK(early > 0.0 && late == 0.0);
    CHECK(std::fabs(run(1.0, {60}, early, late) - one) < 1.0e-12);
    CHECK(run(1.0, {60, 64, 67}, early, late) < 0.97 * run(0.0, {60, 64, 67}, early, late));
}

// Ageing and noise: repeatable per organ, different between organs, silent
// before anything is played, and gone when the noise floor is off.
void test_organ_character() {
    const auto idle = [](double noise) {
        ExtendedSettings s{};
        s.noise_floor = noise;
        ProductionEngine engine;
        CHECK(engine.prepare(load_test_profile(), {48000.0, kBlock, 1, 0}) == Status::Ok);
        CHECK(engine.set_extended_settings(s));
        Render audio;
        render(engine, 0.5, audio);
        for (const float v : audio.left) CHECK(v == 0.0F);
    };
    idle(1.0);

    const auto played = [](std::uint8_t serial, double ageing) {
        ExtendedSettings s{};
        s.organ_serial = serial;
        s.ageing = ageing;
        ProductionEngine engine;
        hold_chord(engine, s, 48000.0);
        Render audio;
        render(engine, 1.0, audio);
        return audio.left;
    };
    CHECK(played(7, 0.5) == played(7, 0.5));
    CHECK(played(7, 0.5) != played(8, 0.5));
}

// A held low pedal pushed well past the ceiling must come out at a flat gain,
// not waveshaped: what is not the fundamental stays below -60 dB.
void test_limiter_holds_gain() {
    constexpr double kRate = 48000.0;
    constexpr double kHz = 55.0;
    hammond::dsp::SmoothStereoLimiter limiter;
    limiter.prepare(kRate);
    std::vector<double> out;
    for (int n = 0; n < 2 * static_cast<int>(kRate); ++n) {
        double l = 3.0 * std::sin(hammond::dsp::kTwoPi * kHz * n / kRate);
        double r = l;
        limiter.process(l, r);
        CHECK(std::fabs(l) <= 0.985);
        if (n >= static_cast<int>(kRate)) out.push_back(l);
    }
    double re = 0.0, im = 0.0, total = 0.0;
    for (std::size_t n = 0; n < out.size(); ++n) {
        const double phase = hammond::dsp::kTwoPi * kHz * static_cast<double>(n) / kRate;
        re += out[n] * std::sin(phase);
        im += out[n] * std::cos(phase);
        total += out[n] * out[n];
    }
    const double fundamental = 2.0 * (re * re + im * im) / static_cast<double>(out.size());
    const double residue = std::max(total - fundamental, 0.0) / fundamental;
    std::cout << "limiter residue " << residue << '\n';
    CHECK(residue < 1.0e-6);
}

// The matched lowpass keeps its top-octave level across host sample rates.
void test_lowpass_matches_across_rates() {
    const auto level_db = [](double rate, double hz) {
        hammond::dsp::Biquad lp;
        lp.set_matched_lowpass(rate, 6300.0, 0.707);
        double peak = 0.0;
        const int frames = static_cast<int>(rate * 0.2);
        for (int n = 0; n < frames; ++n) {
            const double y = lp.process(std::sin(hammond::dsp::kTwoPi * hz * n / rate));
            if (n > frames / 2) peak = std::max(peak, std::fabs(y));
        }
        return 20.0 * std::log10(peak);
    };
    for (const double hz : {1000.0, 6000.0, 10000.0, 12000.0}) {
        CHECK(std::fabs(level_db(44100.0, hz) - level_db(192000.0, hz)) < 0.6);
    }
}

// Velocity of travel: a soft press spreads the nine staggered contacts over a
// far longer time than a hard strike, and either way the chatter then stops.
void test_velocity_spreads_contacts() {
    for (const double rate : {44100.0, 96000.0}) {
        const auto chatter_end = [rate](double velocity) {
            const auto frames = static_cast<std::uint32_t>(rate * 0.05);
            Engine engine;
            CHECK(engine.prepare(load_test_profile(), {rate, frames, 1, 0},
                                 make_vintage_console_model()) == Status::Ok);
            ControlSnapshot controls{};
            controls.drawbars[0][1] = {8, 8, 8, 8, 8, 8, 8, 8, 8};
            CHECK(engine.restore_controls(controls));
            const std::array<Event, 1> on{{{0, EventType::NoteOn, Manual::Upper, 60, velocity}}};
            std::vector<double> click(frames);
            CHECK(engine.process_split(frames, {}, {}, {}, click, {}, {}, on, {}).status == Status::Ok);
            std::size_t last = 0;
            for (std::size_t i = 0; i < click.size(); ++i) {
                if (click[i] != 0.0) last = i;
            }
            return static_cast<double>(last) / rate;
        };
        const double hard = chatter_end(127.0);
        const double soft = chatter_end(10.0);
        CHECK(hard > 0.0 && hard < 0.008);
        CHECK(soft > 2.0 * hard && soft < 0.040);
    }
}

} // namespace

int main() {
    test_organ_character();
    test_limiter_holds_gain();
    test_lowpass_matches_across_rates();
    test_velocity_spreads_contacts();
    test_sample_rates();
    test_contact_chatter_and_loading();
    test_no_clicks();
    return EXIT_SUCCESS;
}
