#include "hammond/ui/ConsoleEditor.h"
#include "hammond/ui/SoftwareSurface.h"
#include "hammond/ParameterBridge.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {
using namespace hammond;
using namespace hammond::ui;

std::size_t failures = 0;

void check(bool cond, const char* msg) {
    if (!cond) {
        ++failures;
        std::cerr << "FAIL: " << msg << '\n';
    }
}

bool has_non_uniform_pixels(const SoftwareSurface& s) {
    const auto* p = s.rgba_data();
    const std::size_t n = static_cast<std::size_t>(s.width()) * static_cast<std::size_t>(s.height());
    for (std::size_t i = 1; i < n; ++i) {
        if (p[i * 4] != p[0] || p[i * 4 + 1] != p[1] || p[i * 4 + 2] != p[2]) return true;
    }
    return false;
}

std::uint32_t descriptor_id(EventType type, Manual manual, std::uint8_t index) {
    for (const auto& d : parameter_descriptors()) {
        if (d.event_type == type && d.index == index && (d.manual == manual || type == EventType::PedalDrawbar)) return d.id;
    }
    return 0;
}

constexpr std::uint32_t extended(ExtendedParamId id) { return static_cast<std::uint32_t>(id); }

// Every control of the console answers where it is drawn, at any window size.
void check_console() {
    struct Press {
        float x, y;
        std::uint32_t id;
        double value;
        const char* what;
    };
    const Press presses[] = {
        {175.0F, 178.0F, extended(ExtendedParamId::VibratoUpper), 1.0, "vibrato swell tablet"},
        {212.0F, 178.0F, extended(ExtendedParamId::VibratoLower), 1.0, "vibrato great tablet"},
        {1000.0F, 178.0F, descriptor_id(EventType::Percussion, Manual::Upper, 0), 1.0, "percussion tablet"},
        {1038.0F, 178.0F, descriptor_id(EventType::Percussion, Manual::Upper, 2), 1.0, "volume tablet"},
        {1078.0F, 178.0F, descriptor_id(EventType::Percussion, Manual::Upper, 3), 1.0, "decay tablet"},
        {1116.0F, 178.0F, descriptor_id(EventType::Percussion, Manual::Upper, 1), 1.0, "harmonic tablet"},
        {262.0F, 155.0F, extended(ExtendedParamId::ScannerMode), 0.0, nullptr}, // Turns; value checked below.
        {93.0F, 606.0F, extended(ExtendedParamId::LeslieSpeed), 0.0, "lever to chorale"},
        {128.0F, 618.0F, extended(ExtendedParamId::LeslieSpeed), 0.5, "lever to stop"},
        {165.0F, 606.0F, extended(ExtendedParamId::LeslieSpeed), 1.0, "lever to tremolo"},
        {337.0F, 199.0F, descriptor_id(EventType::BankDrawbar, Manual::Upper, 2), 1.0, "upper A 8' drawbar all out"},
        {436.0F, 128.0F, descriptor_id(EventType::BankDrawbar, Manual::Upper, 8), 0.0, "upper A 1' drawbar in"},
        {498.0F, 199.0F, descriptor_id(EventType::BankDrawbar, Manual::Upper, 11), 1.0, "upper B 8' drawbar all out"},
        {708.0F, 199.0F, descriptor_id(EventType::BankDrawbar, Manual::Lower, 2), 1.0, "lower A 8' drawbar all out"},
        {870.0F, 199.0F, descriptor_id(EventType::BankDrawbar, Manual::Lower, 11), 1.0, "lower B 8' drawbar all out"},
        {1119.0F, 92.0F, extended(ExtendedParamId::GeneratorRun), 0.0, "run switch off"},
    };
    for (const float scale : {1.0F, 2.0F, 0.8F}) {
        ConsoleEditor editor;
        ProductionControls controls{};
        FactoryPreset preset{};
        (void)factory_preset_by_index(0, preset);
        controls = preset.controls;
        controls.extended.vibrato_upper = controls.extended.vibrato_lower = false;
        controls.console.percussion = {};
        for (auto& manual : controls.console.drawbars) {
            for (auto& bank : manual) bank.fill(4);
        }
        controls.extended.generator_run = true;
        editor.set_state(controls, {});
        const int width = static_cast<int>(1280.0F * scale);
        const int height = static_cast<int>(800.0F * scale);
        SoftwareSurface surface;
        surface.resize(width, height);
        editor.render(surface);
        std::uint32_t changed = 0;
        double value = -1.0;
        int open = 0;
        int notes = 0;
        EditorCallbacks cb{};
        cb.on_param_begin = [&](std::uint32_t, double) { ++open; };
        cb.on_param_end = [&](std::uint32_t) { --open; };
        cb.on_param_change = [&](std::uint32_t id, double norm) {
            check(open == 1, "a change is inside one gesture");
            changed = id;
            value = norm;
        };
        int last_note = -1;
        Manual last_manual = Manual::Upper;
        cb.on_note = [&](Manual manual, std::uint8_t note, bool pressed) {
            notes += pressed ? 1 : -1;
            last_note = note;
            last_manual = manual;
        };
        editor.set_callbacks(std::move(cb));
        for (const Press& p : presses) {
            changed = 0;
            editor.mouse_down(p.x * scale, p.y * scale, width, height);
            editor.mouse_up(p.x * scale, p.y * scale, width, height);
            editor.render(surface);
            check(open == 0, "every gesture is closed");
            if (p.what == nullptr) check(changed == p.id, "scanner knob turns");
            else check(changed == p.id && value == p.value, p.what);
        }
        // The ends of both keyboards, a slide along the naturals, and no stuck note.
        struct Key { float x, y; Manual manual; int note; };
        for (const Key& k : {Key{303.0F, 335.0F, Manual::Upper, 36}, Key{1146.0F, 335.0F, Manual::Upper, 96},
                             Key{295.0F, 500.0F, Manual::Lower, 36}, Key{1157.0F, 500.0F, Manual::Lower, 96},
                             Key{312.0F, 420.0F, Manual::Lower, 37}}) {
            editor.mouse_down(k.x * scale, k.y * scale, width, height);
            check(notes == 1 && last_note == k.note && last_manual == k.manual, "key plays its own note");
            editor.mouse_up(k.x * scale, k.y * scale, width, height);
            check(notes == 0, "key is released");
        }
        editor.mouse_down(303.0F * scale, 335.0F * scale, width, height);
        for (float x = 303.0F; x < 480.0F; x += 6.0F) editor.mouse_move(x * scale, 335.0F * scale, width, height);
        check(notes == 1 && last_note == 48, "sliding plays up to C3");
        editor.mouse_up(0.0F, 0.0F, width, height);
        check(notes == 0, "the slide ends in silence");
        // Preset keys: the white A flat key of the upper manual is TRUMPET.
        editor.mouse_down(253.0F * scale, 285.0F * scale, width, height);
        editor.mouse_up(253.0F * scale, 285.0F * scale, width, height);
        check(changed == descriptor_id(EventType::SelectPreset, Manual::Upper, 0) &&
                  std::abs(value - 8.0 / 11.0) < 1e-9, "preset key selects its registration");
    }
}

// What animate() leaves on the surface is exactly what a full repaint shows,
// and it costs nothing while nothing moves.
void check_motion() {
    ConsoleEditor editor;
    FactoryPreset preset{};
    (void)factory_preset_by_index(0, preset);
    editor.set_state(preset.controls, {});
    SoftwareSurface surface;
    surface.resize(1100, 700); // Not 16:10: the picture is centred.
    editor.render(surface);
    check(surface.rgba_data()[0] + surface.rgba_data()[1] + surface.rgba_data()[2] == 0 ||
              surface.width() * 10 <= surface.height() * 16, "the surround is black");
    check(editor.animate(surface, 0.016).w == 0.0F, "a still console repaints nothing");
    LiveTelemetry live{};
    live.keys.upper = (1ULL << 24U) | (1ULL << 28U) | (1ULL << 29U) | (1ULL << 60U);
    live.keys.lower = 0x155U;
    live.keys.pedals = 1U | (1U << 24U);
    editor.set_live(live);
    (void)factory_preset_by_index(17, preset);
    preset.controls.extended.leslie_speed = LeslieSpeed::Fast;
    preset.controls.console.expression = 0.2;
    editor.set_state(preset.controls, {});
    editor.set_live(live);
    check(editor.animate(surface, 0.016).w > 0.0F, "a played console moves");
    for (int i = 0; i < 90; ++i) (void)editor.animate(surface, 0.016);
    check(editor.animate(surface, 0.016).w == 0.0F, "motion comes to rest");
    SoftwareSurface full;
    full.resize(1100, 700);
    editor.render(full);
    const std::size_t bytes = 1100U * 700U * 4U;
    check(std::equal(full.rgba_data(), full.rgba_data() + bytes, surface.rgba_data()), "partial repaints match a full one");
}
} // namespace

int main() {
    ConsoleEditor editor;
    SoftwareSurface surface;
    surface.resize(1280, 800);

    int param_changes = 0;
    int preset_loads = 0;
    EditorCallbacks cb{};
    cb.on_param_change = [&](std::uint32_t, double) { ++param_changes; };
    cb.on_preset_load = [&](std::size_t) { ++preset_loads; };
    editor.set_callbacks(std::move(cb));

    RotorTelemetry tel{};
    tel.horn_angle_turns = 0.35;
    tel.drum_angle_turns = 0.72;
    tel.horn_hz = 6.67;
    tel.drum_hz = 5.70;
    tel.peak_left = 0.65F;
    tel.peak_right = 0.58F;
    tel.leslie_active = true;

    FactoryPreset fp{};
    check(factory_preset_by_index(0, fp), "load preset 0");
    editor.set_state(fp.controls, tel);

    // Render all 4 views and verify rich non-empty output + BGRA conversion.
    for (const EditorTab t : {EditorTab::Play, EditorTab::RotaryFx, EditorTab::SetupMidi, EditorTab::Presets}) {
        editor.set_tab(t);
        editor.render(surface);
        check(has_non_uniform_pixels(surface), "tab renders rich non-uniform framebuffer");
    }

    // Exercise preset navigation click (right-hand button beside the preset card).
    editor.set_tab(EditorTab::Play);
    editor.render(surface);
    editor.mouse_down(463.0F, 20.0F, 1280, 800);
    editor.mouse_up(463.0F, 20.0F, 1280, 800);
    check(preset_loads == 1, "clicking next preset button triggers on_preset_load");

    // Pedalboard and pedal drawbars on the play screen.
    int pedal_down = 0;
    int pedal_up = 0;
    std::uint32_t changed = 0;
    double value = -1.0;
    EditorCallbacks pedals{};
    pedals.on_pedal = [&](std::uint8_t note, bool pressed) {
        check(note == 36, "the lowest pedal is C2");
        (pressed ? pedal_down : pedal_up) += 1;
    };
    pedals.on_param_change = [&](std::uint32_t id, double norm) {
        changed = id;
        value = norm;
    };
    editor.set_callbacks(std::move(pedals));
    editor.mouse_down(205.0F, 740.0F, 1280, 800); // Lowest pedal.
    editor.mouse_up(205.0F, 740.0F, 1280, 800);
    check(pedal_down == 1 && pedal_up == 1, "pedal key presses and releases");
    std::uint32_t pedal_bar = 0;
    for (const auto& d : parameter_descriptors()) {
        if (d.event_type == EventType::PedalDrawbar && d.index == 0) pedal_bar = d.id;
    }
    for (float y = 120.0F; y < 210.0F && changed != pedal_bar; y += 4.0F) {
        editor.mouse_down(627.0F, y, 1280, 800);
        editor.mouse_up(627.0F, y, 1280, 800);
    }
    check(changed == pedal_bar && value >= 0.0, "pedal drawbar responds to the mouse");

    std::vector<std::uint8_t> bgra;
    surface.copy_bgra(bgra);
    check(bgra.size() == static_cast<std::size_t>(1280) * 800U * 4U, "BGRA buffer size matches");

    check_console();
    check_motion();

    std::cout << "test_console_editor_ui: param_changes=" << param_changes
              << " preset_loads=" << preset_loads << " failures=" << failures << '\n';
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
