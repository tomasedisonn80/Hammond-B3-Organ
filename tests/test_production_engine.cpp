#include "hammond/ControlStateIO.h"
#include "hammond/FactoryPresets.h"
#include "hammond/HostTimeline.h"
#include "hammond/ProductionEngine.h"
#include "hammond/ProductionParams.h"
#include "hammond/Profile.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <numbers>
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

double mean(std::span<const float> data) {
    double acc = 0.0;
    for (float s : data) acc += static_cast<double>(s);
    return data.empty() ? 0.0 : (acc / static_cast<double>(data.size()));
}

double max_abs(std::span<const float> data) {
    double peak = 0.0;
    for (float s : data) peak = std::max(peak, std::fabs(static_cast<double>(s)));
    return peak;
}

// Single-frequency Hann-windowed DFT magnitude (normalized to sine amplitude).
double goertzel_mag(std::span<const float> data, double fs, double freq_hz) {
    const std::size_t n = data.size();
    if (n == 0) return 0.0;
    const double w = 2.0 * std::numbers::pi * freq_hz / fs;
    double re = 0.0;
    double im = 0.0;
    double win_sum = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double win = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(n));
        const double x = static_cast<double>(data[i]) * win;
        re += x * std::cos(w * static_cast<double>(i));
        im -= x * std::sin(w * static_cast<double>(i));
        win_sum += win;
    }
    return (2.0 / win_sum) * std::hypot(re, im);
}

void test_extended_params_and_b3controls5() {
    const auto descs = extended_parameter_descriptors();
    check(descs.size() == kExtendedParameterCount, "40 extended parameter descriptors");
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

void test_idle_silence(const RuntimeProfile& profile) {
    ProductionEngine prod{};
    check(prod.prepare(profile, {48000.0, 256, 1, 0}) == Status::Ok, "prepare idle engine");
    std::array<float, 256> l{};
    std::array<float, 256> r{};
    check(prod.process_stereo(256, l, r, {}).status == Status::Ok, "idle process ok");
    check(max_abs(l) == 0.0 && max_abs(r) == 0.0, "idle organ outputs exact digital silence");
}

void test_physical_tonewheels_and_crosstalk(const RuntimeProfile& profile) {
    // 1. Complex pedal wheel harmonics (pedal 1 -> C1 ~32.7 Hz has strong 2nd/3rd/5th harmonics).
    auto render_pedal = [&](bool dry_bypass) {
        ProductionEngine prod{};
        check(prod.prepare(profile, {48000.0, 256, 11, 0}) == Status::Ok, "prepare pedal engine");
        ControlSnapshot snap{};
        snap.pedal_drawbars = {8, 0};
        snap.expression = 1.0;
        check(prod.restore_controls(snap), "restore pedal snap");
        ExtendedSettings ext{};
        ext.dry_bypass_mode = dry_bypass;
        ext.ao28_enabled = false;
        ext.ao28_swell_contour = false;
        ext.spring_reverb_enabled = false;
        ext.leslie_enabled = false;
        ext.limiter_enabled = false;
        ext.leakage_level = 0.0;
        check(prod.set_extended_settings(ext), "set pedal clean ext");

        std::vector<float> buf(48000, 0.0F);
        std::vector<float> r(48000, 0.0F);
        std::array<Event, 1> on{{{0, EventType::PedalOn, Manual::Lower, 1, 100.0}}};
        for (std::size_t pos = 0; pos < buf.size(); pos += 256) {
            const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(256, buf.size() - pos));
            (void)prod.process_stereo(n, std::span<float>(buf.data() + pos, n),
                                      std::span<float>(r.data() + pos, n),
                                      pos == 0 ? std::span<const Event>(on) : std::span<const Event>{});
        }
        return buf;
    };

    const auto phys_pedal = render_pedal(false);
    const std::span<const float> steady{phys_pedal.data() + 12000, 32768};
    const double f1 = profile.sources[0].frequency_hz;
    const double m1 = goertzel_mag(steady, 48000.0, f1);
    const double m3 = goertzel_mag(steady, 48000.0, f1 * 3.0);
    check(m1 > 0.004, "complex pedal wheel emits strong fundamental");
    check(m3 > m1 * 0.12, "complex pedal wheel emits strong authentic 3rd harmonic");

    // 2. 91-wheel bin crosstalk matrix: holding C3 (8' drawbar -> tonewheel index 24)
    // with leakage_level=0.9 injects audible 4-octave shared-bin partner (index 72) energy!
    auto render_single_tone = [&](double leakage) {
        ProductionEngine prod{};
        check(prod.prepare(profile, {48000.0, 256, 3, 0}) == Status::Ok, "prepare crosstalk engine");
        ControlSnapshot snap{};
        snap.drawbars[0][1] = {0, 0, 8, 0, 0, 0, 0, 0, 0}; // 8' only
        snap.expression = 1.0;
        check(prod.restore_controls(snap), "restore crosstalk snap");
        ExtendedSettings ext{};
        ext.tonewheel_model = TonewheelModel::AgedGritty;
        ext.leakage_level = leakage;
        ext.keyclick_level = 0.0;
        ext.ao28_enabled = false;
        ext.ao28_swell_contour = false;
        ext.spring_reverb_enabled = false;
        ext.leslie_enabled = false;
        ext.limiter_enabled = false;
        check(prod.set_extended_settings(ext), "set crosstalk ext");

        std::vector<float> buf(24576, 0.0F);
        std::vector<float> r(24576, 0.0F);
        std::array<Event, 1> on{{{0, EventType::NoteOn, Manual::Upper, 48, 100.0}}};
        for (std::size_t pos = 0; pos < buf.size(); pos += 256) {
            const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(256, buf.size() - pos));
            (void)prod.process_stereo(n, std::span<float>(buf.data() + pos, n),
                                      std::span<float>(r.data() + pos, n),
                                      pos == 0 ? std::span<const Event>(on) : std::span<const Event>{});
        }
        return buf;
    };

    const auto clean_tone = render_single_tone(0.0);
    const auto leaky_tone = render_single_tone(0.95);
    const std::size_t tone_idx = static_cast<std::size_t>(profile.manual_map[48 - kMinManualMidiNote][2]) - 1U;
    const std::size_t partner_idx = (tone_idx + 48U) % kToneSourceCount;
    const double partner_hz = profile.sources[partner_idx].frequency_hz;
    const double clean_bleed = goertzel_mag(std::span<const float>(clean_tone.data() + 4096, 16384), 48000.0, partner_hz);
    const double leaky_bleed = goertzel_mag(std::span<const float>(leaky_tone.data() + 4096, 16384), 48000.0, partner_hz);
    check(leaky_bleed > clean_bleed * 10.0 + 1e-4, "91-wheel mechanical bin crosstalk injects 4-octave partner");
}

// With every drawbar in, percussion (click included) must not reach the scanner.
void test_percussion_skips_scanner(const RuntimeProfile& profile) {
    const auto render = [&](bool vibrato) {
        ProductionEngine prod;
        check(prod.prepare(profile, {48000.0, 4096, 5, 0}) == Status::Ok, "prepare perc");
        auto snap = prod.controls_snapshot();
        for (auto& bank : snap.drawbars[0]) bank.fill(0);
        snap.percussion.enabled = true;
        check(prod.restore_controls(snap), "restore perc");
        ExtendedSettings ext = prod.extended_settings();
        ext.vibrato_upper = vibrato;
        ext.leakage_level = 0.0;
        check(prod.set_extended_settings(ext), "set perc ext");
        std::vector<float> l(4096), r(4096);
        const std::array on{Event{0, EventType::NoteOn, Manual::Upper, 60, 100}};
        check(prod.process_stereo(4096, l, r, on).status == Status::Ok, "render perc");
        return l;
    };
    const auto dry = render(false);
    check(std::any_of(dry.begin(), dry.end(), [](float x) { return x != 0.0F; }),
          "percussion sounds with drawbars closed");
    check(dry == render(true), "percussion and its click bypass the scanner");
}

void test_keyclick_velocity_and_release(const RuntimeProfile& profile) {
    // Verify hard vs soft press velocity alters attack keyclick transient timing/energy,
    // while steady-state loudness after contact closure remains identical!
    auto render_strike = [&](double velocity) {
        ProductionEngine prod{};
        check(prod.prepare(profile, {48000.0, 256, 5, 0}) == Status::Ok, "prepare keyclick engine");
        ControlSnapshot snap{};
        snap.drawbars[0][1] = {8, 8, 8, 0, 0, 0, 0, 0, 0};
        snap.expression = 1.0;
        check(prod.restore_controls(snap), "restore keyclick snap");
        ExtendedSettings ext{};
        ext.keyclick_level = 0.85;
        ext.leakage_level = 0.0;
        ext.ao28_enabled = false;
        ext.ao28_swell_contour = false;
        ext.spring_reverb_enabled = false;
        ext.leslie_enabled = false;
        ext.limiter_enabled = false;
        check(prod.set_extended_settings(ext), "set keyclick ext");

        std::vector<float> buf(9600, 0.0F);
        std::vector<float> r(9600, 0.0F);
        std::array<Event, 1> on{{{0, EventType::NoteOn, Manual::Upper, 60, velocity}}};
        std::array<Event, 1> off{{{0, EventType::NoteOff, Manual::Upper, 60, 0.0}}};
        for (std::size_t pos = 0; pos < buf.size(); pos += 256) {
            const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(256, buf.size() - pos));
            std::span<const Event> ev{};
            if (pos == 0) ev = on;
            else if (pos == 6144) ev = off;
            (void)prod.process_stereo(n, std::span<float>(buf.data() + pos, n),
                                      std::span<float>(r.data() + pos, n), ev);
        }
        return buf;
    };

    const auto hard = render_strike(127.0);
    const auto soft = render_strike(20.0);

    // First 3 ms (144 samples): hard strike closes contacts faster -> higher early RMS.
    const double early_hard = rms(std::span<const float>(hard.data(), 144));
    const double early_soft = rms(std::span<const float>(soft.data(), 144));
    check(early_hard > early_soft * 1.15, "velocity maps to faster 9-contact key travel");

    // Steady state (50..120 ms, samples 2400..5760): steady loudness MUST be velocity-independent!
    const double steady_hard = rms(std::span<const float>(hard.data() + 2400, 3360));
    const double steady_soft = rms(std::span<const float>(soft.data() + 2400, 3360));
    check(std::fabs(steady_hard - steady_soft) < 1e-4,
          "steady-state organ loudness is 100% velocity-independent");

    // Release click (after NoteOff at 6144, high-freq diff energy during 6144..6700).
    double rel_diff_energy = 0.0;
    for (std::size_t i = 6145; i < 6700; ++i) {
        const double d = static_cast<double>(hard[i]) - static_cast<double>(hard[i - 1]);
        rel_diff_energy += d * d;
    }
    check(rel_diff_energy > 1e-5, "staggered 9-contact key release emits genuine release click");
}

void test_pedal_sustain_no_dc_bug(const RuntimeProfile& profile) {
    ProductionEngine prod{};
    check(prod.prepare(profile, {48000.0, 256, 13, 0}) == Status::Ok, "prepare pedal sustain engine");
    ControlSnapshot snap{};
    snap.pedal_drawbars = {8, 6};
    snap.expression = 1.0;
    check(prod.restore_controls(snap), "restore pedal sustain controls");
    ExtendedSettings ext{};
    ext.pedal_sustain = 0.85;
    ext.leakage_level = 0.0;
    ext.ao28_enabled = false;
    ext.ao28_swell_contour = false;
    ext.spring_reverb_enabled = false;
    ext.leslie_enabled = false;
    ext.limiter_enabled = false;
    check(prod.set_extended_settings(ext), "set pedal sustain ext");

    std::vector<float> l(48000, 0.0F);
    std::vector<float> r(48000, 0.0F);
    std::array<Event, 1> on{{{0, EventType::PedalOn, Manual::Lower, 1, 100.0}}};
    std::array<Event, 1> off{{{0, EventType::PedalOff, Manual::Lower, 1, 0.0}}};
    for (std::size_t pos = 0; pos < l.size(); pos += 256) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(256, l.size() - pos));
        std::span<const Event> ev{};
        if (pos == 0) ev = on;
        else if (pos == 8192) ev = off;
        (void)prod.process_stereo(n, std::span<float>(l.data() + pos, n),
                                  std::span<float>(r.data() + pos, n), ev);
    }

    // Sustain tail (samples 12000..28000, ~80..410 ms after release): must have real AC sustain and ~0 DC!
    const std::span<const float> tail{l.data() + 12000, 16000};
    const double tail_rms = rms(tail);
    const double tail_dc = std::fabs(mean(tail));
    check(tail_rms > 0.01, "pedal sustain rings out with pitched tonewheel audio after release");
    check(tail_dc < tail_rms * 0.05, "pedal sustain has zero DC-latch artifact");
}

void test_polyphase_oversampling_alias_rejection(const RuntimeProfile& profile) {
    // Drive a pure 13.7 kHz sine into hot AO-28 + 6550 saturation at 48 kHz:
    // - At X1 (48 kHz): 3rd harmonic (41.1 kHz) aliases straight to 6.9 kHz!
    // - At X2 (96 kHz): 3rd (41.1 kHz) is clean, while 7th harmonic (95.9 kHz) folds to 100 Hz (0.1 kHz) and 5th (68.5 kHz) is filtered by HIIR!
    // - At X4 (192 kHz): 3rd, 5th, and 7th harmonics are ALL below Nyquist (96 kHz) -> alias floor!
    auto measure_alias = [&](OversamplingFactor os, double check_hz) {
        ProductionEngine prod{};
        check(prod.prepare_post_chain(48000.0, 256) == Status::Ok, "prepare alias post chain");
        ExtendedSettings ext{};
        ext.tonewheel_model = TonewheelModel::RecappedClean;
        ext.leakage_level = 0.0;
        // A factory-fresh, noiseless organ: hiss and part drift would sit in
        // the alias bins and in the drive level.
        ext.ageing = 0.0;
        ext.noise_floor = 0.0;
        ext.ao28_enabled = true;
        ext.ao28_drive = 0.95;
        ext.ao28_swell_contour = false;
        ext.spring_reverb_enabled = false;
        ext.leslie_enabled = true;
        ext.leslie_model = LeslieModel::Model147;
        ext.leslie_speed = LeslieSpeed::Stop;
        ext.leslie_amp_drive = 0.95;
        ext.limiter_enabled = false;
        ext.oversampling = os;
        check(prod.set_extended_settings(ext), "set alias ext");

        constexpr std::size_t kN = 16384;
        std::vector<float> in(kN, 0.0F);
        std::vector<float> out_l(kN, 0.0F);
        std::vector<float> out_r(kN, 0.0F);
        for (std::size_t i = 0; i < kN; ++i) {
            in[i] = static_cast<float>(0.85 * std::sin(2.0 * std::numbers::pi * 13700.0 * static_cast<double>(i) / 48000.0));
        }
        for (std::size_t pos = 0; pos < kN; pos += 256) {
            (void)prod.process_post_chain(256, std::span<const float>(in.data() + pos, 256), 1.0,
                                          std::span<float>(out_l.data() + pos, 256),
                                          std::span<float>(out_r.data() + pos, 256));
        }
        const std::span<const float> win{out_l.data() + 4096, 8192};
        return goertzel_mag(win, 48000.0, check_hz);
    };
    (void)profile;
    // Measure 3rd harmonic foldback (6.9 kHz) across X1 vs X2 vs X4:
    const double a3_x1 = measure_alias(OversamplingFactor::X1, 6900.0);
    const double a3_x2 = measure_alias(OversamplingFactor::X2, 6900.0);
    const double a3_x4 = measure_alias(OversamplingFactor::X4, 6900.0);
    // Measure 7th harmonic foldback (100 Hz at X2 vs X4):
    const double a7_x2 = measure_alias(OversamplingFactor::X2, 100.0);
    const double a7_x4 = measure_alias(OversamplingFactor::X4, 100.0);
    std::cout << "Oversampling alias rejection (13.7kHz hot drive): "
              << "3rd@6.9kHz X1=" << a3_x1 << " X2=" << a3_x2 << " X4=" << a3_x4
              << " | 7th@100Hz X2=" << a7_x2 << " X4=" << a7_x4 << '\n';
    check(a3_x2 < a3_x1 * 0.01, "X2 HIIR polyphase oversampling achieves >40 dB 3rd-harmonic alias rejection vs X1");
    // At 6.9 kHz X2 and X4 both sit near the floor, and X4 carries more of the
    // true 3rd harmonic into the decimator, so each is held against X1.
    check(a3_x4 < a3_x1 * 0.01 && a7_x4 < a7_x2 * 0.3 + 1e-5,
          "X4 HIIR polyphase oversampling suppresses high-order 7th-harmonic aliasing beyond X2");
}

void test_scanner_foh_and_leslie_122_vs_147(const RuntimeProfile& profile) {
    // Compare Leslie 122 vs Leslie 147 presence spectrum (147 is hotter & brighter in 2-5 kHz).
    auto render_leslie = [&](LeslieModel model, bool use_scanner) {
        ProductionEngine prod{};
        check(prod.prepare(profile, {48000.0, 256, 17, 0}) == Status::Ok, "prepare leslie engine");
        ControlSnapshot snap{};
        snap.drawbars[0][1] = {8, 8, 8, 8, 6, 4, 2, 2, 4};
        snap.expression = 0.90;
        check(prod.restore_controls(snap), "restore leslie controls");
        ExtendedSettings ext{};
        ext.vibrato_upper = use_scanner;
        ext.scanner_mode = ScannerMode::C3;
        ext.ao28_enabled = true;
        ext.ao28_drive = 0.45;
        ext.spring_reverb_enabled = false;
        ext.leslie_enabled = true;
        ext.leslie_model = model;
        ext.leslie_speed = LeslieSpeed::Stop;
        ext.leslie_amp_drive = 0.55;
        ext.limiter_enabled = false;
        check(prod.set_extended_settings(ext), "set leslie ext");

        std::vector<float> l(16384, 0.0F);
        std::vector<float> r(16384, 0.0F);
        std::array<Event, 3> chord{{
            {0, EventType::NoteOn, Manual::Upper, 60, 110.0},
            {0, EventType::NoteOn, Manual::Upper, 64, 110.0},
            {0, EventType::NoteOn, Manual::Upper, 67, 110.0},
        }};
        for (std::size_t pos = 0; pos < l.size(); pos += 256) {
            (void)prod.process_stereo(256, std::span<float>(l.data() + pos, 256),
                                      std::span<float>(r.data() + pos, 256),
                                      pos == 0 ? std::span<const Event>(chord) : std::span<const Event>{});
        }
        return l;
    };

    const auto m122 = render_leslie(LeslieModel::Model122, false);
    const auto m147 = render_leslie(LeslieModel::Model147, false);
    const auto m122_c3 = render_leslie(LeslieModel::Model122, true);

    // Measure high-presence energy (~2.5-4.5 kHz proxy via first-difference RMS normalized by total RMS).
    auto brightness = [](std::span<const float> x) {
        double diff_sq = 0.0, sum_sq = 0.0;
        for (std::size_t i = 1; i < x.size(); ++i) {
            const double d = static_cast<double>(x[i]) - static_cast<double>(x[i - 1]);
            diff_sq += d * d;
            sum_sq += static_cast<double>(x[i]) * static_cast<double>(x[i]);
        }
        return sum_sq > 0.0 ? std::sqrt(diff_sq / sum_sq) : 0.0;
    };
    const double b122 = brightness(std::span<const float>(m122.data() + 4096, 12288));
    const double b147 = brightness(std::span<const float>(m147.data() + 4096, 12288));
    check(b147 > b122 * 1.08, "Leslie 147 has brighter presence & bite than Leslie 122");

    // Verify ScannerLineFoh C3 produces clear modulation difference vs dry scanner-off.
    double scan_diff = 0.0;
    for (std::size_t i = 4096; i < 16384; ++i) {
        scan_diff += std::fabs(static_cast<double>(m122[i]) - static_cast<double>(m122_c3[i]));
    }
    check(scan_diff / 12288.0 > 0.01, "Physical 36-state LC ScannerLineFoh C3 modulates audio audibly");
}

void test_host_timeline_split_bus_vst3_path(const RuntimeProfile& profile) {
    // Prove HostTimeline::process_split + ProductionEngine::process_split_chain (the VST3 live path)
    // preserves independent Upper-only Vibrato/Chorus routing, keyclick, and full stereo Leslie!
    HostTimeline timeline{};
    ProductionEngine post{};
    check(timeline.prepare(profile, {48000.0, 256, 21, 0}, make_vintage_console_model()) == Status::Ok,
          "prepare HostTimeline");
    check(post.prepare_post_chain(48000.0, 256) == Status::Ok, "prepare post chain");

    ControlSnapshot snap{};
    snap.drawbars[0][1] = {8, 8, 8, 0, 0, 0, 0, 0, 0};
    snap.drawbars[1][1] = {8, 4, 8, 0, 0, 0, 0, 0, 0};
    snap.pedal_drawbars = {6, 4};
    snap.expression = 0.90;

    ExtendedSettings ext{};
    ext.vibrato_upper = true;
    ext.vibrato_lower = false;
    ext.scanner_mode = ScannerMode::C3;
    ext.leslie_enabled = true;
    ext.leslie_speed = LeslieSpeed::Fast;
    check(post.set_extended_settings(ext), "set split-chain ext");

    std::array<double, 256> u{}, lo{}, p{}, cu{}, cl{}, load{};
    std::array<float, 256> out_l{}, out_r{};
    std::array<HostMusicalEvent, 3> notes{{
        HostNoteEvent{0, HostNoteKind::On, 0, 0, 60, 115, 1},
        HostNoteEvent{0, HostNoteKind::On, 1, 0, 48, 100, 2},
        PedalNoteEvent{0, PedalNoteKind::On, 0, 0, PedalId{1}, 100, 3},
    }};
    std::array<ControlSnapshot, 1> restores{{snap}};

    double upper_energy = 0.0, lower_energy = 0.0, pedal_energy = 0.0, click_energy = 0.0;
    double stereo_diff = 0.0;
    for (int blk = 0; blk < 16; ++blk) {
        const auto res = timeline.process_split(
            256, u, lo, p, cu, cl, load, {},
            blk == 0 ? std::span<const HostMusicalEvent>(notes) : std::span<const HostMusicalEvent>{},
            blk == 0 ? std::span<const ControlSnapshot>(restores) : std::span<const ControlSnapshot>{},
            PhysicalSplitOptions{TonewheelVoicing::Vintage1958, ext.leakage_level, ext.pedal_sustain, true});
        check(res.ok(), "HostTimeline::process_split ok");
        check(post.process_split_chain(256, u, lo, p, cu, cl, load,
                                       timeline.engine().expression(), out_l, out_r) == Status::Ok,
              "ProductionEngine::process_split_chain ok");
        for (std::size_t i = 0; i < 256; ++i) {
            upper_energy += u[i] * u[i];
            lower_energy += lo[i] * lo[i];
            pedal_energy += p[i] * p[i];
            click_energy += cu[i] * cu[i] + cl[i] * cl[i];
            stereo_diff += std::fabs(static_cast<double>(out_l[i]) - static_cast<double>(out_r[i]));
        }
    }
    check(upper_energy > 0.01 && lower_energy > 0.01 && pedal_energy > 0.001,
          "VST3 split-bus path separates Upper, Lower, and Pedal stems cleanly");
    check(click_energy > 1e-4, "VST3 split-bus path emits real 9-contact keyclick impulses");
    check(stereo_diff > 0.05, "VST3 split-bus path renders full stereo Leslie cabinet acoustics");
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
        check(tel.horn_hz > tel.drum_hz, "Leslie horn accelerates faster than heavy wooden bass drum");
    }
}

void test_cpu_performance(const RuntimeProfile& profile) {
    ProductionEngine prod{};
    const ProcessSpec spec{48000.0, 256, 1, 0};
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
    std::array<float, 256> left{};
    std::array<float, 256> right{};
    check(prod.process_stereo(256, left, right, chord).status == Status::Ok, "prime chord");

    // Render 2.0 seconds of audio (375 blocks of 256 samples at 48 kHz).
    const auto t0 = std::chrono::steady_clock::now();
    for (int blk = 0; blk < 375; ++blk) {
        (void)prod.process_stereo(256, left, right, {});
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double elapsed_ms =
        std::chrono::duration<double, std::milli>(t1 - t0).count();
    const double cpu_percent = (elapsed_ms / 2000.0) * 100.0;
    std::cout << "ProductionEngine ultra-realism 48kHz/256 (2x HIIR OS, 36-state LC Scanner, "
                 "AO-28, Accutronics Spring, Leslie 122 3D, 8-ch Room FDN): "
              << elapsed_ms << " ms for 2.0s audio (" << cpu_percent << "% single-core CPU)\n";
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

    // Level matching leaves headroom: the hottest presets stay clear of the
    // limiter on a held chord even with it switched off.
    for (const std::size_t index : {8U, 14U, 17U}) {
        ProductionControls pc = presets[index].controls;
        pc.extended.limiter_enabled = false;
        ProductionEngine engine{};
        check(engine.prepare(profile, {48000.0, 256, 9, 0}) == Status::Ok, "prepare headroom engine");
        check(engine.restore_production_controls(pc), "restore headroom preset");
        double peak = 0.0;
        for (int block = 0; block < 190; ++block) {
            const auto events = block == 0 ? std::span<const Event>(chord) : std::span<const Event>{};
            check(engine.process_stereo(256, l, r, events).status == Status::Ok, "headroom render");
            peak = std::max({peak, static_cast<double>(max_abs(l)), static_cast<double>(max_abs(r))});
        }
        check(peak > 0.05 && peak < 0.9, "preset headroom");
    }
}

} // namespace

int main() {
    const auto profile = load_profile();
    test_extended_params_and_b3controls5();
    test_dry_bypass_bit_exact(profile);
    test_idle_silence(profile);
    test_physical_tonewheels_and_crosstalk(profile);
    test_percussion_skips_scanner(profile);
    test_keyclick_velocity_and_release(profile);
    test_pedal_sustain_no_dc_bug(profile);
    test_polyphase_oversampling_alias_rejection(profile);
    test_scanner_foh_and_leslie_122_vs_147(profile);
    test_host_timeline_split_bus_vst3_path(profile);
    test_full_chain_audio_and_rates(profile);
    test_factory_presets(profile);
    test_cpu_performance(profile);
    std::cout << "test_production_engine: failures=" << failures << '\n';
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
