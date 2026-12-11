#include "hammond/FactoryPresets.h"
#include "hammond/ProductionEngine.h"
#include "hammond/Profile.h"
#include "hammond/ui/ConsoleEditor.h"
#include "hammond/ui/SoftwareSurface.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace hammond;
using namespace hammond::ui;

// 24-bit PCM stereo WAV writer for high-resolution studio audition demos.
bool write_stereo_wav_24(const std::string& path, double sample_rate,
                         const std::vector<float>& left, const std::vector<float>& right) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    const auto frames = static_cast<std::uint32_t>(left.size());
    const std::uint32_t data_bytes = frames * 6U; // 2 channels * 3 bytes (24-bit)
    const std::uint32_t riff_size = 36U + data_bytes;
    auto u16 = [&](std::uint16_t v) {
        const char b[2]{static_cast<char>(v & 0xFFU), static_cast<char>((v >> 8U) & 0xFFU)};
        out.write(b, 2);
    };
    auto u32 = [&](std::uint32_t v) {
        const char b[4]{static_cast<char>(v & 0xFFU), static_cast<char>((v >> 8U) & 0xFFU),
                        static_cast<char>((v >> 16U) & 0xFFU), static_cast<char>((v >> 24U) & 0xFFU)};
        out.write(b, 4);
    };
    out.write("RIFF", 4);
    u32(riff_size);
    out.write("WAVEfmt ", 8);
    u32(16U);
    u16(1U); // PCM
    u16(2U); // Stereo
    u32(static_cast<std::uint32_t>(sample_rate));
    u32(static_cast<std::uint32_t>(sample_rate) * 6U);
    u16(6U);  // Block align
    u16(24U); // 24-bit
    out.write("data", 4);
    u32(data_bytes);
    auto write24 = [&](float sample) {
        const double clamped = std::clamp(static_cast<double>(sample), -1.0, 1.0);
        const auto v = static_cast<std::int32_t>(std::llround(clamped * 8388607.0));
        const char b[3]{
            static_cast<char>(v & 0xFF),
            static_cast<char>((v >> 8) & 0xFF),
            static_cast<char>((v >> 16) & 0xFF),
        };
        out.write(b, 3);
    };
    for (std::size_t i = 0; i < left.size(); ++i) {
        write24(left[i]);
        write24(right[i]);
    }
    return static_cast<bool>(out);
}

struct TimedNote {
    std::size_t start_frame;
    std::size_t end_frame;
    Manual manual;
    std::uint8_t note;
    double velocity;
    bool is_pedal{false};
};

struct SpeedCue {
    std::size_t frame;
    LeslieSpeed speed;
};

struct SwellCue {
    std::size_t frame;
    double expr;
};

struct RenderStats {
    double rms_l_db{-120.0};
    double rms_r_db{-120.0};
    double peak_db{-120.0};
    double stereo_width{0.0};
    double final_horn_hz{0.0};
    double final_drum_hz{0.0};
};

RenderStats render_demo(const RuntimeProfile& profile,
                        const ProductionControls& patch,
                        std::size_t total_frames,
                        const std::vector<TimedNote>& notes,
                        const std::vector<SpeedCue>& speeds,
                        const std::vector<SwellCue>& swells,
                        const std::string& wav_path) {
    ProductionEngine engine{};
    (void)engine.prepare(profile, {48000.0, 256, 42, 0});
    (void)engine.restore_production_controls(patch);

    std::vector<float> left(total_frames, 0.0F);
    std::vector<float> right(total_frames, 0.0F);

    constexpr std::size_t kBlock = 256;
    for (std::size_t pos = 0; pos < total_frames; pos += kBlock) {
        const auto n = static_cast<std::uint32_t>(std::min(kBlock, total_frames - pos));

        for (const auto& sc : speeds) {
            if (sc.frame >= pos && sc.frame < pos + n) {
                auto ext = engine.extended_settings();
                ext.leslie_speed = sc.speed;
                (void)engine.set_extended_settings(ext);
            }
        }

        std::vector<Event> block_events;
        for (const auto& sw : swells) {
            if (sw.frame >= pos && sw.frame < pos + n) {
                block_events.push_back({static_cast<std::uint32_t>(sw.frame - pos),
                                        EventType::Expression, Manual::Upper, 0, sw.expr});
            }
        }
        for (const auto& tn : notes) {
            if (tn.start_frame >= pos && tn.start_frame < pos + n) {
                block_events.push_back({static_cast<std::uint32_t>(tn.start_frame - pos),
                                        tn.is_pedal ? EventType::PedalOn : EventType::NoteOn,
                                        tn.is_pedal ? Manual::Lower : tn.manual,
                                        tn.note, tn.velocity});
            }
            if (tn.end_frame >= pos && tn.end_frame < pos + n) {
                block_events.push_back({static_cast<std::uint32_t>(tn.end_frame - pos),
                                        tn.is_pedal ? EventType::PedalOff : EventType::NoteOff,
                                        tn.is_pedal ? Manual::Lower : tn.manual,
                                        tn.note, 0.0});
            }
        }
        std::stable_sort(block_events.begin(), block_events.end(),
                         [](const Event& a, const Event& b) { return a.offset < b.offset; });

        (void)engine.process_stereo(
            n,
            std::span<float>(left.data() + pos, n),
            std::span<float>(right.data() + pos, n),
            block_events);
    }

    (void)write_stereo_wav_24(wav_path, 48000.0, left, right);

    double sq_l = 0.0, sq_r = 0.0, peak = 0.0, diff_sq = 0.0, sum_sq = 0.0;
    for (std::size_t i = 0; i < total_frames; ++i) {
        const double l = left[i];
        const double r = right[i];
        sq_l += l * l;
        sq_r += r * r;
        peak = std::max({peak, std::fabs(l), std::fabs(r)});
        const double d = l - r;
        const double s = l + r;
        diff_sq += d * d;
        sum_sq += s * s;
    }
    const double rms_l = std::sqrt(sq_l / static_cast<double>(total_frames));
    const double rms_r = std::sqrt(sq_r / static_cast<double>(total_frames));
    auto to_db = [](double v) { return v > 1e-6 ? 20.0 * std::log10(v) : -120.0; };
    const auto tel = engine.telemetry();
    return {
        to_db(rms_l),
        to_db(rms_r),
        to_db(peak),
        sum_sq > 1e-12 ? std::sqrt(diff_sq / sum_sq) : 0.0,
        tel.horn_hz,
        tel.drum_hz,
    };
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "Usage: hammond_production_verify <profile.b3p> <output_dir>\n";
        return EXIT_FAILURE;
    }
    const std::string profile_path = argv[1];
    const std::string out_dir = argv[2];

    std::ifstream in(profile_path);
    RuntimeProfile profile{};
    std::string err;
    if (!in || !load_runtime_profile(in, profile, err)) {
        std::cerr << "Failed to load profile: " << err << '\n';
        return EXIT_FAILURE;
    }

    constexpr std::size_t kSr = 48000;
    auto beat = [](double sec) { return static_cast<std::size_t>(sec * static_cast<double>(kSr)); };

    // 1. Jazz Trio 888 (Jimmy Smith comping, percussion line, walking pedals, Leslie 122 Slow -> Fast -> Slow).
    {
        FactoryPreset p{};
        (void)factory_preset_by_index(0, p); // Jimmy's 888000000
        std::vector<TimedNote> notes{
            // Walking bass pedals (C -> E -> F -> F# -> G -> C)
            {beat(0.05), beat(0.85), Manual::Lower, 1, 100.0, true},
            {beat(0.95), beat(1.75), Manual::Lower, 5, 100.0, true},
            {beat(1.85), beat(2.65), Manual::Lower, 6, 100.0, true},
            {beat(2.75), beat(3.55), Manual::Lower, 7, 100.0, true},
            {beat(3.65), beat(5.20), Manual::Lower, 8, 100.0, true},
            // Lower manual jazz comping chords (C9 -> F13 -> G7#9)
            {beat(0.05), beat(1.70), Manual::Lower, 52, 85.0},
            {beat(0.05), beat(1.70), Manual::Lower, 58, 85.0},
            {beat(0.05), beat(1.70), Manual::Lower, 62, 85.0},
            {beat(1.85), beat(3.50), Manual::Lower, 53, 90.0},
            {beat(1.85), beat(3.50), Manual::Lower, 57, 90.0},
            {beat(1.85), beat(3.50), Manual::Lower, 63, 90.0},
            {beat(3.65), beat(5.40), Manual::Lower, 55, 95.0},
            {beat(3.65), beat(5.40), Manual::Lower, 59, 95.0},
            {beat(3.65), beat(5.40), Manual::Lower, 65, 95.0},
            // Upper manual staccato 3rd-percussion jazz melody & chords
            {beat(0.10), beat(0.32), Manual::Upper, 72, 122.0},
            {beat(0.45), beat(0.68), Manual::Upper, 75, 118.0},
            {beat(0.80), beat(1.02), Manual::Upper, 76, 125.0},
            {beat(1.15), beat(1.65), Manual::Upper, 79, 120.0},
            {beat(1.90), beat(2.15), Manual::Upper, 77, 116.0},
            {beat(2.30), beat(2.55), Manual::Upper, 75, 114.0},
            {beat(2.70), beat(3.45), Manual::Upper, 72, 124.0},
            {beat(3.70), beat(5.35), Manual::Upper, 74, 122.0},
            {beat(3.72), beat(5.35), Manual::Upper, 77, 118.0},
            {beat(3.74), beat(5.35), Manual::Upper, 82, 120.0},
        };
        std::vector<SpeedCue> speeds{{beat(2.40), LeslieSpeed::Fast}, {beat(4.50), LeslieSpeed::Slow}};
        const auto st = render_demo(profile, p.controls, beat(6.0), notes, speeds, {},
                                    out_dir + "/01_jazz_trio_888_leslie122.wav");
        std::cout << std::fixed << std::setprecision(2)
                  << "Demo 01 (Jazz 888 / 122): RMS L/R=" << st.rms_l_db << "/" << st.rms_r_db
                  << " dBFS | Peak=" << st.peak_db << " dBFS | Width=" << st.stereo_width << '\n';
    }

    // 2. Gospel Sunday Swell (Full 888888888 swell crescendo + sanctuary room + Leslie 122 Fast).
    {
        FactoryPreset p{};
        (void)factory_preset_by_index(8, p); // Sunday Morning Full
        std::vector<TimedNote> notes{
            {beat(0.05), beat(2.50), Manual::Lower, 1, 100.0, true},
            {beat(2.55), beat(5.20), Manual::Lower, 6, 100.0, true},
            {beat(0.05), beat(2.48), Manual::Upper, 60, 80.0},
            {beat(0.05), beat(2.48), Manual::Upper, 64, 80.0},
            {beat(0.05), beat(2.48), Manual::Upper, 67, 80.0},
            {beat(0.05), beat(2.48), Manual::Upper, 72, 80.0},
            {beat(2.55), beat(5.15), Manual::Upper, 60, 120.0},
            {beat(2.55), beat(5.15), Manual::Upper, 65, 120.0},
            {beat(2.55), beat(5.15), Manual::Upper, 69, 120.0},
            {beat(2.55), beat(5.15), Manual::Upper, 74, 120.0},
        };
        std::vector<SwellCue> swells;
        for (int i = 0; i <= 40; ++i) {
            const double t = 0.05 + 3.2 * (static_cast<double>(i) / 40.0);
            const double e = 0.22 + 0.78 * (static_cast<double>(i) / 40.0);
            swells.push_back({beat(t), e});
        }
        std::vector<SpeedCue> speeds{{beat(0.0), LeslieSpeed::Slow}, {beat(2.0), LeslieSpeed::Fast}};
        const auto st = render_demo(profile, p.controls, beat(6.0), notes, speeds, swells,
                                    out_dir + "/02_gospel_sunday_swell_122.wav");
        std::cout << "Demo 02 (Gospel Swell / 122): RMS L/R=" << st.rms_l_db << "/" << st.rms_r_db
                  << " dBFS | Peak=" << st.peak_db << " dBFS | Width=" << st.stereo_width << '\n';
    }

    // 3. Rock Deep Purple Roar (AgedGritty + scorching AO-28 + close-mic Leslie 147 Fast + 4x OS).
    {
        FactoryPreset p{};
        (void)factory_preset_by_index(15, p); // Deep Purple Roar
        std::vector<TimedNote> notes{
            // Aggressive fourths/fifths rock riff
            {beat(0.05), beat(0.55), Manual::Upper, 55, 127.0},
            {beat(0.05), beat(0.55), Manual::Upper, 62, 127.0},
            {beat(0.60), beat(1.10), Manual::Upper, 58, 127.0},
            {beat(0.60), beat(1.10), Manual::Upper, 65, 127.0},
            {beat(1.15), beat(1.85), Manual::Upper, 60, 127.0},
            {beat(1.15), beat(1.85), Manual::Upper, 67, 127.0},
            {beat(1.95), beat(2.45), Manual::Upper, 55, 127.0},
            {beat(1.95), beat(2.45), Manual::Upper, 62, 127.0},
            {beat(2.50), beat(3.00), Manual::Upper, 58, 127.0},
            {beat(2.50), beat(3.00), Manual::Upper, 65, 127.0},
            {beat(3.05), beat(3.45), Manual::Upper, 61, 127.0},
            {beat(3.05), beat(3.45), Manual::Upper, 68, 127.0},
            {beat(3.50), beat(5.20), Manual::Upper, 60, 127.0},
            {beat(3.50), beat(5.20), Manual::Upper, 67, 127.0},
            {beat(3.50), beat(5.20), Manual::Upper, 72, 127.0},
            {beat(3.50), beat(5.20), Manual::Lower, 8, 127.0, true},
        };
        const auto st = render_demo(profile, p.controls, beat(5.8), notes, {}, {},
                                    out_dir + "/03_rock_deep_purple_147_x4.wav");
        std::cout << "Demo 03 (Rock 147 / 4x OS): RMS L/R=" << st.rms_l_db << "/" << st.rms_r_db
                  << " dBFS | Peak=" << st.peak_db << " dBFS | Width=" << st.stereo_width << '\n';
    }

    // 4. Ballad C3 + Accutronics Spring Warmth (Whiter Shade Classic).
    {
        FactoryPreset p{};
        (void)factory_preset_by_index(34, p); // Whiter Shade Classic
        std::vector<TimedNote> notes{
            {beat(0.05), beat(1.55), Manual::Lower, 1, 90.0, true},
            {beat(1.60), beat(3.15), Manual::Lower, 12, 90.0, true},
            {beat(3.20), beat(5.20), Manual::Lower, 10, 90.0, true},
            {beat(0.05), beat(1.50), Manual::Upper, 64, 70.0},
            {beat(0.05), beat(1.50), Manual::Upper, 67, 70.0},
            {beat(0.05), beat(1.50), Manual::Upper, 72, 70.0},
            {beat(1.60), beat(3.10), Manual::Upper, 62, 72.0},
            {beat(1.60), beat(3.10), Manual::Upper, 67, 72.0},
            {beat(1.60), beat(3.10), Manual::Upper, 71, 72.0},
            {beat(3.20), beat(5.15), Manual::Upper, 60, 75.0},
            {beat(3.20), beat(5.15), Manual::Upper, 64, 75.0},
            {beat(3.20), beat(5.15), Manual::Upper, 69, 75.0},
        };
        const auto st = render_demo(profile, p.controls, beat(6.0), notes, {}, {},
                                    out_dir + "/04_ballad_c3_spring_warmth.wav");
        std::cout << "Demo 04 (Ballad C3 / Spring): RMS L/R=" << st.rms_l_db << "/" << st.rms_r_db
                  << " dBFS | Peak=" << st.peak_db << " dBFS | Width=" << st.stereo_width << '\n';
    }

    // 5. Direct A/B Comparison: Nominal Dry Reference vs Vintage 1958 B-3 + Leslie 122.
    {
        FactoryPreset p{};
        (void)factory_preset_by_index(0, p); // Jimmy's 888000000
        auto dry_patch = p.controls;
        dry_patch.extended.dry_bypass_mode = true;

        std::vector<TimedNote> phrase{
            {beat(0.05), beat(2.20), Manual::Upper, 60, 115.0},
            {beat(0.05), beat(2.20), Manual::Upper, 64, 115.0},
            {beat(0.05), beat(2.20), Manual::Upper, 67, 115.0},
            {beat(0.05), beat(2.20), Manual::Upper, 70, 115.0},
        };
        (void)render_demo(profile, dry_patch, beat(2.5), phrase, {}, {},
                          out_dir + "/05a_nominal_dry_reference.wav");
        const auto st = render_demo(profile, p.controls, beat(2.5), phrase,
                                    {{beat(1.0), LeslieSpeed::Fast}}, {},
                                    out_dir + "/05b_ultra_realism_vintage1958_122.wav");
        std::cout << "Demo 05b (Ultra-Realism A/B): RMS L/R=" << st.rms_l_db << "/" << st.rms_r_db
                  << " dBFS | Peak=" << st.peak_db << " dBFS | Width=" << st.stereo_width
                  << " | Final HornHz=" << st.final_horn_hz << " DrumHz=" << st.final_drum_hz << '\n';
    }

    // Render all 4 ConsoleEditor views to BMP screenshots for visual sanity.
    FactoryPreset jazz{};
    (void)factory_preset_by_index(0, jazz);
    ConsoleEditor editor{};
    editor.set_active_preset(0);
    editor.set_state(jazz.controls, RotorTelemetry{0.15, 0.42, 6.67, 5.70, 0.72F, 0.68F, true});
    SoftwareSurface surf{};
    surf.resize(1280, 820);

    const std::array<std::pair<EditorTab, const char*>, 4> views{{
        {EditorTab::Play, "ui_play.bmp"},
        {EditorTab::RotaryFx, "ui_rotary_fx.bmp"},
        {EditorTab::SetupMidi, "ui_setup_midi.bmp"},
        {EditorTab::Presets, "ui_presets.bmp"},
    }};
    for (const auto& [tab, fname] : views) {
        editor.set_tab(tab);
        editor.render(surf);
        if (!surf.save_bmp(out_dir + "/" + fname, err)) {
            std::cerr << "Failed to save " << fname << ": " << err << '\n';
            return EXIT_FAILURE;
        }
    }
    return EXIT_SUCCESS;
}
