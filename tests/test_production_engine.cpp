#include "hammond/ProductionEngine.h"
#include "hammond/ProductionParams.h"
#include "hammond/FactoryPresets.h"
#include "hammond/ControlStateIO.h"
#include "hammond/Profile.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace hammond;

std::size_t failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

RuntimeProfile load_profile() {
    std::ifstream in(HAMMOND_TEST_PROFILE);
    if (!in) {
        std::cerr << "Unable to open test profile: " << HAMMOND_TEST_PROFILE << '\n';
        std::exit(EXIT_FAILURE);
    }
    RuntimeProfile profile{};
    std::string error;
    if (!load_runtime_profile(in, profile, error)) {
        std::cerr << "Unable to parse test profile: " << error << '\n';
        std::exit(EXIT_FAILURE);
    }
    return profile;
}

double rms(std::span<const float> data) {
    double acc = 0.0;
    for (float s : data) acc += static_cast<double>(s) * static_cast<double>(s);
    return data.empty() ? 0.0 : std::sqrt(acc / static_cast<double>(data.size()));
}

double max_abs(std::span<const float> data) {
    double peak = 0.0;
    for (float s : data) peak = std::max(peak, std::fabs(static_cast<double>(s)));
    return peak;
}

void test_extended_params_and_b3controls5() {
    const auto descs = extended_parameter_descriptors();
    check(descs.size() == kExtendedParameterCount, "36 extended parameter descriptors");
    ExtendedSettings s{};
    check(is_valid_extended_settings(s), "default ExtendedSettings valid");

    for (const auto& d : descs) {
        double norm = 0.0;
        check(read_extended_parameter(s, d.id, norm), "read default extended param");
        check(norm >= 0.0 && norm <= 1.0, "default normalized in [0,1]");
        double plain = 0.0;
        check(extended_normalized_to_plain(d.id, norm, plain), "norm->plain roundtrip");
        check(std::fabs(plain - d.default_plain) < 1e-6, "default plain matches descriptor");
        const auto text = format_extended_parameter(d.id, norm);
        check(!text.empty(), "formatted parameter string non-empty");
    }

    // Mutate settings and verify B3CONTROLS5 roundtrip.
    ProductionControls pc{};
    pc.console.drawbars[0][1] = {8, 8, 8, 0, 0, 0, 0, 0, 0};
    pc.console.percussion.enabled = true;
    pc.console.expression = 0.78;
    pc.extended.tonewheel_model = TonewheelModel::AgedGritty;
    pc.extended.keyclick_level = 0.72;
    pc.extended.scanner_mode = ScannerMode::C3;
    pc.extended.vibrato_upper = true;
    pc.extended.ao28_drive = 0.65;
    pc.extended.leslie_model = LeslieModel::Model147;
    pc.extended.leslie_speed = LeslieSpeed::Fast;
    pc.extended.leslie_amp_drive = 0.55;
    pc.extended.room_reverb_enabled = true;
    pc.extended.eq_enabled = true;
    pc.extended.eq_low_db = 3.5;
    pc.extended.eq_high_db = -2.0;
    pc.extended.oversampling = OversamplingFactor::X4;
    pc.extended.midi_split_enabled = true;
    pc.extended.midi_split_note = 55;

    std::string serialized;
    std::string error;
    check(serialize_production_controls(pc, serialized, error), "serialize B3CONTROLS5");
    check(serialized.rfind("B3CONTROLS5\n", 0) == 0, "starts with B3CONTROLS5 header");

    std::istringstream in5(serialized);
    ProductionControls parsed{};
    check(parse_production_controls(in5, parsed, error), "parse B3CONTROLS5");
    check(parsed == pc, "B3CONTROLS5 exact roundtrip equality");

    // Verify backward-compatible loading of B3CONTROLS4 into ProductionControls.
    std::string v4_text;
    check(serialize_controls(pc.console, v4_text, error), "serialize legacy B3CONTROLS4");
    std::istringstream in4(v4_text);
    ProductionControls parsed_v4{};
    check(parse_production_controls(in4, parsed_v4, error), "parse B3CONTROLS4 via production parser");
    check(parsed_v4.console == pc.console, "B3CONTROLS4 console controls preserved");
    check(parsed_v4.extended == ExtendedSettings{}, "B3CONTROLS4 migrates extended to defaults");
}

void test_dry_bypass_bit_exact(const RuntimeProfile& profile) {
    Engine ref_engine{};
    ProductionEngine prod{};
    const ProcessSpec spec{48000.0, 256, 42, 0};
    check(ref_engine.prepare(profile, spec) == Status::Ok, "prepare reference Engine");
    check(prod.prepare(profile, spec) == Status::Ok, "prepare ProductionEngine");

    ExtendedSettings dry_ext{};
    dry_ext.dry_bypass_mode = true;
    check(prod.set_extended_settings(dry_ext), "enable dry_bypass_mode");

    ControlSnapshot snap{};
    snap.drawbars[0][1] = {8, 8, 8, 0, 0, 0, 0, 0, 0};
    snap.percussion.enabled = true;
    check(ref_engine.restore_controls(snap), "restore ref controls");
    check(prod.restore_controls(snap), "restore prod controls");

    std::array<Event, 3> events{{
        {0, EventType::NoteOn, Manual::Upper, 60, 100.0},
        {0, EventType::NoteOn, Manual::Upper, 64, 100.0},
        {0, EventType::NoteOn, Manual::Upper, 67, 100.0},
    }};
    std::vector<float> ref_mono(256, 0.0F);
    std::vector<float> prod_l(256, 0.0F);
    std::vector<float> prod_r(256, 0.0F);
    check(ref_engine.process(256, ref_mono, events).status == Status::Ok, "ref process");
    check(prod.process_stereo(256, prod_l, prod_r, events).status == Status::Ok, "prod dry process");

    bool exact = true;
    for (std::size_t i = 0; i < 256; ++i) {
        if (ref_mono[i] != prod_l[i] || ref_mono[i] != prod_r[i]) {
            exact = false;
            break;
        }
    }
    check(exact, "dry_bypass_mode is bit-exact with legacy Engine::process()");
}

void test_full_chain_audio_and_rates(const RuntimeProfile& profile) {
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        ProductionEngine prod{};
        const ProcessSpec spec{sr, 256, 7, 0};
        check(prod.prepare(profile, spec) == Status::Ok, "prepare at sample rate");

        ControlSnapshot snap{};
        snap.drawbars[0][1] = {8, 8, 8, 4, 0, 0, 0, 0, 4};
        snap.drawbars[1][1] = {8, 4, 8, 0, 0, 0, 0, 0, 0};
        snap.pedal_drawbars = {6, 4};
        snap.percussion.enabled = true;
        snap.expression = 0.85;
        check(prod.restore_controls(snap), "restore full console snapshot");

        ExtendedSettings ext{};
        ext.vibrato_upper = true;
        ext.scanner_mode = ScannerMode::C3;
        ext.ao28_enabled = true;
        ext.ao28_drive = 0.45;
        ext.spring_reverb_enabled = true;
        ext.leslie_enabled = true;
        ext.leslie_model = LeslieModel::Model122;
        ext.leslie_speed = LeslieSpeed::Fast;
        ext.room_reverb_enabled = true;
        ext.eq_enabled = true;
        ext.eq_low_db = 2.0;
        ext.limiter_enabled = true;
        ext.oversampling = OversamplingFactor::X2;
        check(prod.set_extended_settings(ext), "apply full vintage chain settings");

        std::array<Event, 4> note_ons{{
            {0, EventType::NoteOn, Manual::Upper, 60, 110.0},
            {0, EventType::NoteOn, Manual::Upper, 64, 110.0},
            {0, EventType::NoteOn, Manual::Lower, 48, 100.0},
            {0, EventType::PedalOn, Manual::Lower, 1, 100.0},
        }};

        std::vector<float> left(256, 0.0F);
        std::vector<float> right(256, 0.0F);
        bool finite_ok = true;
        double stereo_diff = 0.0;
        double total_rms = 0.0;

        for (int blk = 0; blk < 20; ++blk) {
            const auto ev = blk == 0 ? std::span<const Event>(note_ons) : std::span<const Event>{};
            const auto res = prod.process_stereo(256, left, right, ev);
            check(res.status == Status::Ok, "full chain process_stereo ok");
            for (std::size_t i = 0; i < 256; ++i) {
                if (!std::isfinite(left[i]) || !std::isfinite(right[i])) finite_ok = false;
                stereo_diff += std::fabs(static_cast<double>(left[i]) - static_cast<double>(right[i]));
            }
            total_rms += rms(left);
            check(max_abs(left) <= 1.0 && max_abs(right) <= 1.0, "limiter keeps output <= 1.0");
        }
        check(finite_ok, "all stereo samples finite");
        check(total_rms > 0.01, "full chain produces audible signal");
        check(stereo_diff > 0.001, "Leslie stereo microphones produce genuine L/R stereo width");

        const auto tel = prod.telemetry();
        check(tel.leslie_active && tel.horn_hz > 0.80, "Leslie horn accelerates toward Fast");
    }
}

void test_cpu_performance(const RuntimeProfile& profile) {
    ProductionEngine prod{};
    const ProcessSpec spec{48000.0, 128, 1, 0};
    check(prod.prepare(profile, spec) == Status::Ok, "prepare perf engine");

    ControlSnapshot snap{};
    snap.drawbars[0][1] = {8, 8, 8, 8, 0, 0, 0, 0, 8};
    snap.percussion.enabled = true;
    check(prod.restore_controls(snap), "restore perf controls");

    ExtendedSettings ext{};
    ext.vibrato_upper = true;
    ext.ao28_enabled = true;
    ext.spring_reverb_enabled = true;
    ext.leslie_enabled = true;
    ext.room_reverb_enabled = true;
    ext.eq_enabled = true;
    ext.limiter_enabled = true;
    ext.oversampling = OversamplingFactor::X2;
    check(prod.set_extended_settings(ext), "apply perf settings");

    std::array<Event, 4> chord{{
        {0, EventType::NoteOn, Manual::Upper, 60, 127.0},
        {0, EventType::NoteOn, Manual::Upper, 64, 127.0},
        {0, EventType::NoteOn, Manual::Upper, 67, 127.0},
        {0, EventType::NoteOn, Manual::Upper, 71, 127.0},
    }};
    std::array<float, 128> left{};
    std::array<float, 128> right{};
    check(prod.process_stereo(128, left, right, chord).status == Status::Ok, "prime chord");

    // Render 1.0 second of audio (375 blocks of 128 samples at 48 kHz).
    const auto t0 = std::chrono::steady_clock::now();
    for (int blk = 0; blk < 375; ++blk) {
        (void)prod.process_stereo(128, left, right, {});
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double elapsed_ms =
        std::chrono::duration<double, std::milli>(t1 - t0).count();
    const double cpu_percent = (elapsed_ms / 1000.0) * 100.0;
    std::cout << "ProductionEngine full-chain 48kHz/128 (2x OS, Scanner+AO28+Spring+Leslie122+Room+EQ+Limiter): "
              << elapsed_ms << " ms for 1.0s audio (" << cpu_percent << "% single-core CPU)\n";
    check(max_abs(left) <= 1.0 && max_abs(right) <= 1.0, "perf run output bounded");
}

void test_factory_presets(const RuntimeProfile& profile) {
    const auto presets = factory_presets();
    check(presets.size() == kFactoryPresetCount && presets.size() >= 40, "at least 40 factory presets");
    ProductionEngine prod{};
    check(prod.prepare(profile, {48000.0, 256, 9, 0}) == Status::Ok, "prepare preset audition engine");
    std::array<Event, 2> chord{{
        {0, EventType::NoteOn, Manual::Upper, 60, 110.0},
        {0, EventType::NoteOn, Manual::Upper, 67, 110.0},
    }};
    std::array<float, 256> l{};
    std::array<float, 256> r{};
    check(prod.process_stereo(256, l, r, chord).status == Status::Ok, "trigger chord for presets");

    for (std::size_t i = 0; i < presets.size(); ++i) {
        const auto& p = presets[i];
        check(!p.name.empty() && !p.category.empty() && !p.description.empty(), "preset metadata non-empty");
        check(is_valid_production_controls(p.controls), "preset controls valid");
        std::string text;
        std::string err;
        check(serialize_production_controls(p.controls, text, err), "preset B3CONTROLS5 serialize");
        std::istringstream in(text);
        ProductionControls rt{};
        check(parse_production_controls(in, rt, err), "preset B3CONTROLS5 parse");
        check(rt == p.controls, "preset B3CONTROLS5 roundtrip exact");
        check(prod.restore_production_controls(p.controls), "preset restore into engine");
        check(prod.process_stereo(256, l, r, {}).status == Status::Ok, "preset render ok");
        check(max_abs(l) <= 1.0 && max_abs(r) <= 1.0, "preset output bounded");
    }
}

} // namespace

int main() {
    const auto profile = load_profile();
    test_extended_params_and_b3controls5();
    test_dry_bypass_bit_exact(profile);
    test_full_chain_audio_and_rates(profile);
    test_factory_presets(profile);
    test_cpu_performance(profile);
    std::cout << "test_production_engine: failures=" << failures << '\n';
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
