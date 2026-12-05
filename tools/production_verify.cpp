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
#include <iostream>
#include <string>
#include <vector>

namespace {
using namespace hammond;
using namespace hammond::ui;

bool write_stereo_wav(const std::string& path, double sample_rate,
                      const std::vector<float>& left, const std::vector<float>& right) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    const auto frames = static_cast<std::uint32_t>(left.size());
    const std::uint32_t data_bytes = frames * 4U;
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
    u32(static_cast<std::uint32_t>(sample_rate) * 4U);
    u16(4U);
    u16(16U);
    out.write("data", 4);
    u32(data_bytes);
    for (std::size_t i = 0; i < left.size(); ++i) {
        const auto sl = static_cast<std::int16_t>(std::clamp(left[i], -1.0F, 1.0F) * 32767.0F);
        const auto sr = static_cast<std::int16_t>(std::clamp(right[i], -1.0F, 1.0F) * 32767.0F);
        u16(static_cast<std::uint16_t>(sl));
        u16(static_cast<std::uint16_t>(sr));
    }
    return static_cast<bool>(out);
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

    ProductionEngine engine{};
    if (engine.prepare(profile, {48000.0, 256, 7, 0}) != Status::Ok) {
        std::cerr << "Failed to prepare ProductionEngine\n";
        return EXIT_FAILURE;
    }

    // Load "Jimmy's 888000000" jazz preset and render 2.5s stereo WAV with Leslie Slow -> Fast sweep!
    FactoryPreset jazz{};
    (void)factory_preset_by_index(0, jazz);
    (void)engine.restore_production_controls(jazz.controls);

    constexpr std::size_t kTotalFrames = 48000 * 2 + 24000;
    std::vector<float> left(kTotalFrames, 0.0F);
    std::vector<float> right(kTotalFrames, 0.0F);
    std::array<Event, 4> chord{{
        {0, EventType::NoteOn, Manual::Upper, 60, 115.0},
        {0, EventType::NoteOn, Manual::Upper, 64, 115.0},
        {0, EventType::NoteOn, Manual::Upper, 67, 115.0},
        {0, EventType::NoteOn, Manual::Upper, 70, 115.0},
    }};

    for (std::size_t pos = 0; pos < kTotalFrames; pos += 256) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(256, kTotalFrames - pos));
        if (pos == 48000) {
            auto ext = engine.extended_settings();
            ext.leslie_speed = LeslieSpeed::Fast;
            (void)engine.set_extended_settings(ext);
        }
        const auto ev = (pos == 0) ? std::span<const Event>(chord) : std::span<const Event>{};
        (void)engine.process_stereo(n,
            std::span<float>(left.data() + pos, n),
            std::span<float>(right.data() + pos, n), ev);
    }

    double rms_l = 0.0, rms_r = 0.0, peak = 0.0, diff = 0.0;
    for (std::size_t i = 0; i < kTotalFrames; ++i) {
        rms_l += static_cast<double>(left[i]) * left[i];
        rms_r += static_cast<double>(right[i]) * right[i];
        peak = std::max({peak, std::fabs(static_cast<double>(left[i])), std::fabs(static_cast<double>(right[i]))});
        diff += std::fabs(static_cast<double>(left[i]) - right[i]);
    }
    rms_l = std::sqrt(rms_l / static_cast<double>(kTotalFrames));
    rms_r = std::sqrt(rms_r / static_cast<double>(kTotalFrames));

    const std::string wav_path = out_dir + "/hammond_b3_leslie122_audition.wav";
    if (!write_stereo_wav(wav_path, 48000.0, left, right)) {
        std::cerr << "Failed to write WAV: " << wav_path << '\n';
        return EXIT_FAILURE;
    }

    // Render all 4 ConsoleEditor views to BMP screenshots for visual verification!
    ConsoleEditor editor{};
    editor.set_active_preset(0);
    editor.set_state(engine.production_controls(), engine.telemetry());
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

    std::cout << "Audition WAV: " << wav_path
              << " | RMS L/R=" << rms_l << "/" << rms_r
              << " | Peak=" << peak
              << " | StereoDiff=" << (diff / static_cast<double>(kTotalFrames))
              << " | Final HornHz=" << engine.telemetry().horn_hz
              << " DrumHz=" << engine.telemetry().drum_hz << '\n';
    return EXIT_SUCCESS;
}
