// The Leslie, setup and preset pages of the editor.
#include "hammond/ParameterBridge.h"
#include "hammond/ui/ConsoleEditor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace {
using namespace hammond;
using namespace hammond::ui;

std::size_t failures = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    ++failures;
    std::cerr << "FAIL: " << what << '\n';
}

constexpr std::uint32_t id(ExtendedParamId p) noexcept { return static_cast<std::uint32_t>(p); }

// An editor with a host behind it, addressed in logical pixels.
struct Bench {
    explicit Bench(EditorTab tab, float scale_ = 1.0F) : scale(scale_) {
        (void)factory_preset_by_index(0, preset);
        surface.resize(static_cast<int>(1280.0F * scale), static_cast<int>(800.0F * scale));
        editor.set_state(preset.controls, {});
        editor.set_tab(tab);
        EditorCallbacks cb{};
        cb.on_param_begin = [this](std::uint32_t, double) { ++open; };
        cb.on_param_end = [this](std::uint32_t) { --open; };
        cb.on_param_change = [this](std::uint32_t p, double v) {
            check(open == 1, "a change is inside one gesture");
            changed = p;
            value = v;
        };
        cb.on_preset_load = [this](std::size_t i) { factory = static_cast<int>(i); };
        cb.on_user_load = [this](const std::string& name) { user = name; };
        cb.on_user_save = [this] { ++saves; };
        editor.set_callbacks(std::move(cb));
        editor.render(surface);
    }
    void down(float x, float y) { editor.mouse_down(x * scale, y * scale, surface.width(), surface.height()); }
    void move(float x, float y) { editor.mouse_move(x * scale, y * scale, surface.width(), surface.height()); }
    void up(float x, float y) { editor.mouse_up(x * scale, y * scale, surface.width(), surface.height()); }
    void click(float x, float y) {
        changed = 0;
        down(x, y);
        up(x, y);
        check(open == 0, "every gesture is closed");
    }
    void drag(float x0, float y0, float x1, float y1) {
        changed = 0;
        down(x0, y0);
        for (int i = 1; i <= 8; ++i) {
            const float t = static_cast<float>(i) / 8.0F;
            move(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t);
        }
        up(x1, y1);
        check(open == 0, "every gesture is closed");
    }
    void roll(float x, float y, float notches) {
        changed = 0;
        move(x, y);
        editor.mouse_wheel(notches);
        check(open == 0, "every gesture is closed");
    }
    bool moves(double seconds = 1.0 / 60.0) { return editor.animate(surface, seconds).w > 0.0F; }
    bool comes_to_rest(int ticks) {
        for (int i = 0; i < ticks; ++i) (void)moves();
        return !moves();
    }
    // The rotors are read in the background while the page already shows them standing.
    bool rotors_arrive() {
        for (int i = 0; i < 3000; ++i) {
            if (moves()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }
    bool matches_a_full_repaint() {
        SoftwareSurface full;
        full.resize(surface.width(), surface.height());
        editor.render(full);
        const auto bytes = static_cast<std::size_t>(full.width()) * static_cast<std::size_t>(full.height()) * 4U;
        return std::equal(full.rgba_data(), full.rgba_data() + bytes, surface.rgba_data());
    }

    float scale;
    ConsoleEditor editor{};
    FactoryPreset preset{};
    SoftwareSurface surface{};
    std::uint32_t changed{0};
    double value{-1.0};
    int open{0};
    int factory{-1};
    std::string user{};
    int saves{0};
};

struct Spot {
    float x, y;
    ExtendedParamId id;
    const char* name;
};

constexpr Spot kRotaryDials[] = {
    {1058, 166, ExtendedParamId::OutputGainDb, "output"},     {818, 311, ExtendedParamId::EqLowDb, "eq low"},
    {982, 311, ExtendedParamId::EqMidDb, "eq mid"},           {1146, 311, ExtendedParamId::EqHighDb, "eq high"},
    {750, 430, ExtendedParamId::SpringReverbMix, "spring mix"}, {850, 430, ExtendedParamId::SpringReverbDecay, "spring decay"},
    {1067, 430, ExtendedParamId::RoomReverbMix, "room mix"},  {1168, 430, ExtendedParamId::RoomReverbSize, "room size"},
    {981, 543, ExtendedParamId::LeslieMicDistance, "mic distance"}, {1147, 543, ExtendedParamId::LeslieMicSpread, "mic spread"},
    {908, 706, ExtendedParamId::LeslieAmpDrive, "leslie drive"}, {1000, 706, ExtendedParamId::LeslieHornDrumBalance, "balance"},
    {1091, 706, ExtendedParamId::LeslieRiseTime, "rise"},     {1183, 706, ExtendedParamId::LeslieFallTime, "fall"},
};
constexpr Spot kRotarySwitches[] = {
    {1155, 165, ExtendedParamId::LimiterEnabled, "limiter"},  {686, 319, ExtendedParamId::EqEnabled, "equalizer"},
    {664, 436, ExtendedParamId::SpringReverbEnabled, "spring"}, {984, 436, ExtendedParamId::RoomReverbEnabled, "room"},
    {829, 668, ExtendedParamId::LeslieEnabled, "cabinet"},    {829, 747, ExtendedParamId::LeslieModel, "cabinet model"},
};
constexpr Spot kSetupDials[] = {
    {482, 494, ExtendedParamId::LeakageLevel, "leakage"},     {606, 494, ExtendedParamId::Ageing, "age"},
    {730, 494, ExtendedParamId::NoiseFloor, "noise"},         {1016, 494, ExtendedParamId::Ao28Drive, "preamp drive"},
    {92, 690, ExtendedParamId::KeyclickLevel, "key click"},   {216, 690, ExtendedParamId::TapLoading, "tap loading"},
    {340, 690, ExtendedParamId::PedalSustain, "pedal sustain"},
};
constexpr Spot kSetupSwitches[] = {
    {78, 490, ExtendedParamId::GeneratorRun, "generator"},    {888, 490, ExtendedParamId::Ao28Enabled, "preamp"},
    {1146, 490, ExtendedParamId::Ao28SwellContour, "swell tone"}, {462, 686, ExtendedParamId::MidiSplitEnabled, "split"},
    {1196, 686, ExtendedParamId::DryBypassMode, "bypass"},
};

void check_dials(EditorTab tab, std::span<const Spot> dials, std::span<const Spot> switches) {
    for (const float scale : {1.0F, 2.0F, 0.8F}) {
        Bench b(tab, scale);
        for (const Spot& s : dials) {
            b.drag(s.x, s.y, s.x, s.y - 400.0F);
            check(b.changed == id(s.id) && b.value == 1.0, std::string(s.name) + " turns fully up");
            b.drag(s.x, s.y, s.x, s.y + 400.0F);
            check(b.changed == id(s.id) && b.value == 0.0, std::string(s.name) + " turns fully down");
            b.roll(s.x, s.y, 1.0F);
            check(b.changed == id(s.id) && b.value > 0.0 && b.value < 0.1, std::string(s.name) + " follows the wheel");
            b.click(s.x, s.y);
            b.click(s.x, s.y);
            ExtendedParameterDescriptor desc{};
            double rest = -1.0;
            (void)extended_parameter_descriptor(id(s.id), desc);
            (void)extended_plain_to_normalized(id(s.id), desc.default_plain, rest);
            check(b.changed == id(s.id) && b.value == rest, std::string(s.name) + " double click restores it");
        }
        for (const Spot& s : switches) {
            b.click(s.x, s.y);
            const double first = b.value;
            check(b.changed == id(s.id), std::string(s.name) + " switch");
            b.click(s.x, s.y);
            check(b.changed == id(s.id) && b.value == 1.0 - first, std::string(s.name) + " switches back");
        }
    }
}

void check_leslie() {
    check_dials(EditorTab::RotaryFx, kRotaryDials, kRotarySwitches);
    Bench b(EditorTab::RotaryFx);
    (void)b.rotors_arrive();
    for (const auto& [x, speed] : {std::pair{675.0F, 0.0}, std::pair{780.0F, 1.0}, std::pair{728.0F, 0.5}}) {
        b.click(x, 690.0F);
        check(b.changed == id(ExtendedParamId::LeslieSpeed) && b.value == speed, "half-moon switch throws to its lettering");
    }
    // The microphones slide on their stands: apart, and towards the player.
    const double spread = b.preset.controls.extended.leslie_mic_spread;
    const double distance = b.preset.controls.extended.leslie_mic_distance;
    const float x = 302.0F - (46.0F + 164.0F * static_cast<float>(spread));
    const float y = -41.0F + 2176.0F * 0.425F / (2.95F - 0.80F * static_cast<float>(distance)) + 60.0F; // On the stand.
    b.drag(x, y, x + 41.0F, y);
    check(b.changed == id(ExtendedParamId::LeslieMicSpread) && std::fabs(b.value - (spread - 0.25)) < 0.01, "left microphone moves in");
    check(b.comes_to_rest(60), "the microphones stay where they are put");
    b.drag(x + 41.0F, y, x + 41.0F, y + 300.0F);
    check(b.changed == id(ExtendedParamId::LeslieMicDistance) && b.value == 1.0, "a microphone comes forward");

    // Rotors: still without sound, turning with it, coasting when the host stops.
    Bench r(EditorTab::RotaryFx);
    check(r.matches_a_full_repaint(), "the page is whole before its rotors are read");
    check(r.rotors_arrive(), "the rotors are read");
    check(!r.moves(), "a silent page repaints nothing");
    LiveTelemetry live{};
    live.rotor.leslie_active = true;
    live.rotor.horn_hz = 6.7;
    live.rotor.drum_hz = 5.7;
    live.rotor.peak_left = live.rotor.peak_right = 0.3F;
    for (int i = 0; i < 40; ++i) {
        ++live.blocks;
        live.rotor.horn_angle_turns = std::fmod(0.2 + i * 6.7 / 60.0, 1.0);
        live.rotor.drum_angle_turns = 1.0 - std::fmod(0.4 + i * 5.7 / 60.0, 1.0);
        r.editor.set_live(live);
        check(r.moves(), "rotors turn while the organ sounds");
    }
    check(r.matches_a_full_repaint(), "partial repaints of the Leslie match a full one");
    check(r.comes_to_rest(900), "rotors coast to a stop without the host");
    check(r.matches_a_full_repaint(), "stopped rotors match a full repaint");
}

void check_setup() {
    check_dials(EditorTab::SetupMidi, kSetupDials, kSetupSwitches);
    Bench b(EditorTab::SetupMidi);
    for (const auto& [x, y, p, v] : {std::tuple{168.0F, 465.0F, ExtendedParamId::TonewheelModel, 0.0},
                                     std::tuple{257.0F, 465.0F, ExtendedParamId::TonewheelModel, 1.0},
                                     std::tuple{212.0F, 440.0F, ExtendedParamId::TonewheelModel, 0.5},
                                     std::tuple{1100.0F, 662.0F, ExtendedParamId::Oversampling, 1.0},
                                     std::tuple{1024.0F, 662.0F, ExtendedParamId::Oversampling, 0.0},
                                     std::tuple{1062.0F, 690.0F, ExtendedParamId::Oversampling, 0.5}}) {
        b.click(x, y);
        check(b.changed == id(p) && b.value == v, "selector goes to its lettering, and round when pressed");
    }
    // Number wheels: hundreds, tens, units.
    for (const auto& [x, serial] : {std::pair{324.0F, 100}, std::pair{350.0F, 110}, std::pair{377.0F, 111}}) {
        b.click(x, 480.0F);
        check(b.changed == id(ExtendedParamId::OrganSerial) && std::lround(b.value * 127.0) == serial, "number wheel counts up");
    }
    b.click(377.0F, 502.0F);
    check(std::lround(b.value * 127.0) == 110, "number wheel counts down");
    b.drag(377.0F, 490.0F, 377.0F, 434.0F);
    check(std::lround(b.value * 127.0) == 114, "number wheel rolls under a finger");
    for (const auto& [x, note] : {std::pair{545.6F, 36}, std::pair{934.4F, 96}, std::pair{701.0F, 60}}) {
        b.click(x, 690.0F);
        check(b.changed == id(ExtendedParamId::MidiSplitNote) && std::lround(36.0 + b.value * 60.0) == note, "split lands on the key");
    }
    check(b.moves(), "the generator turns");
    for (int i = 0; i < 30; ++i) (void)b.moves();
    check(b.matches_a_full_repaint(), "partial repaints of the setup page match a full one");
    b.click(78.0F, 490.0F);
    check(b.comes_to_rest(400), "the generator runs down");
    check(b.matches_a_full_repaint(), "a stopped generator matches a full repaint");
}

// Top and bottom of every row of figures in the ledger's drawbar column from x0 to x1, as drawn.
std::vector<std::pair<int, int>> typed_rows(const SoftwareSurface& surface, int x0, int x1) {
    std::vector<std::pair<int, int>> rows;
    int top = -1;
    for (int y = 150; y < 760; ++y) {
        const std::uint8_t* px = surface.rgba_data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(surface.width()) + static_cast<std::size_t>(x0)) * 4U;
        int low = 255;
        int high = 0;
        for (int x = x0; x < x1; ++x, px += 4) {
            low = std::min<int>(low, px[1]);
            high = std::max<int>(high, px[1]);
        }
        const bool ink = high - low > 45;
        if (ink && top < 0) top = y;
        if (!ink && top >= 0) {
            if (y - top > 4) rows.emplace_back(top, y);
            top = -1;
        }
    }
    return rows;
}

// Every line is where it looks to be.
void check_typed_lines() {
    Bench b(EditorTab::Presets);
    b.editor.set_user_presets({"Mine"}, "Mine"); // Sends the line guide to the pad.
    (void)b.comes_to_rest(120);
    int index = 0;
    for (const auto& [x0, x1, count] : {std::tuple{284, 375, 22}, std::tuple{781, 872, 20}}) {
        const auto rows = typed_rows(b.surface, x0, x1);
        check(static_cast<int>(rows.size()) == count, "the ledger page shows " + std::to_string(rows.size()) + " lines");
        for (const auto& [top, bottom] : rows) {
            for (const int y : {top - 2, (top + bottom) / 2, bottom + 2}) {
                b.factory = -1;
                b.click(static_cast<float>(x0 + 20), static_cast<float>(y));
                check(b.factory == index, "line " + std::to_string(index + 1) + " answers at " + std::to_string(y));
            }
            ++index;
        }
    }
}

void check_presets() {
    Bench b(EditorTab::Presets);
    // First and last line of both pages.
    for (const auto& [x, y, index] : {std::tuple{160.0F, 734.0F, 21}, std::tuple{160.0F, 169.0F, 0},
                                      std::tuple{680.0F, 169.0F, 22}, std::tuple{680.0F, 723.0F, 41}}) {
        b.factory = -1;
        b.click(x, y);
        check(b.factory == index, "a line of the ledger loads its registration");
        check(b.moves() && b.comes_to_rest(120), "the line guide follows and settles");
        check(b.matches_a_full_repaint(), "partial repaints of the ledger match a full one");
    }
    b.click(1148.0F, 668.0F);
    check(b.saves == 1, "SAVE saves");
    b.drag(1148.0F, 668.0F, 900.0F, 400.0F);
    check(b.saves == 1, "sliding off SAVE changes nothing");
    std::vector<std::string> names;
    for (int i = 0; i < 25; ++i) names.push_back("Take " + std::to_string(i + 1));
    b.editor.set_user_presets(names, "Take 25");
    check(b.moves(), "a saved registration appears on the pad");
    b.click(1140.0F, 148.0F + 18.0F * 23.0F);
    check(b.user == "Take 25", "the newest line is in view");
    b.roll(1140.0F, 300.0F, 1.0F);
    b.roll(1140.0F, 300.0F, 1.0F);
    b.roll(1140.0F, 300.0F, 1.0F);
    b.click(1140.0F, 148.0F);
    check(b.user == "Take 1", "the pad scrolls back");
    b.user.clear();
    b.editor.set_user_presets({"Only one"});
    (void)b.moves();
    b.click(1140.0F, 148.0F + 23.0F);
    check(b.user.empty(), "an empty line loads nothing");
}

// The names typed in the ledger are the presets the plugin has.
void check_ledger() {
    std::ifstream file(std::string(HAMMOND_SOURCE_DIR) + "/tools/ui3d/presets.tsv");
    std::string line;
    std::getline(file, line);
    for (const FactoryPreset& preset : factory_presets()) {
        std::getline(file, line);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string bars[2];
        for (std::size_t manual = 0; manual < 2; ++manual) {
            const auto& console = preset.controls.console;
            const auto& bank = console.drawbars[manual][static_cast<std::size_t>(console.selected_banks[manual])];
            for (std::size_t i = 0; i < bank.size(); ++i) {
                if (i == 2 || i == 6) bars[manual] += ' ';
                bars[manual] += static_cast<char>('0' + bank[i]);
            }
        }
        const std::string wanted = std::string(preset.category) + '\t' + std::string(preset.name) + '\t' + bars[0] + '\t' + bars[1];
        check(line == wanted, "ledger says \"" + line + "\", the plugin has \"" + wanted + "\"");
    }
    check(!std::getline(file, line), "the ledger has no line to spare");
}
} // namespace

int main() {
    check_ledger();
    check_leslie();
    check_setup();
    check_typed_lines();
    check_presets();
    std::cout << "test_outboard_ui: failures=" << failures << '\n';
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
