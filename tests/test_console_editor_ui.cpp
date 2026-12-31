#include "hammond/ui/ConsoleEditor.h"
#include "hammond/ui/SoftwareSurface.h"
#include "hammond/ParameterBridge.h"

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
} // namespace

int main() {
    ConsoleEditor editor;
    SoftwareSurface surface;
    surface.resize(1280, 820);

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

    // Exercise preset navigation click (> button in header center-right).
    editor.set_tab(EditorTab::Play);
    editor.render(surface);
    editor.mouse_down(1280.0F * 0.5F + 170.0F, 36.0F, 1280, 820);
    editor.mouse_up(1280.0F * 0.5F + 170.0F, 36.0F, 1280, 820);
    check(preset_loads == 1, "clicking next preset button triggers on_preset_load");

    // Pedalboard and pedal drawbars on the play screen.
    int pedal_down = 0;
    int pedal_up = 0;
    std::uint32_t changed = 0;
    double value = -1.0;
    EditorCallbacks pedals{};
    pedals.on_pedal = [&](std::uint8_t note, bool pressed) {
        check(note >= 36 && note <= 60, "pedal note range");
        (pressed ? pedal_down : pedal_up) += 1;
    };
    pedals.on_param_change = [&](std::uint32_t id, double norm) {
        changed = id;
        value = norm;
    };
    editor.set_callbacks(std::move(pedals));
    editor.mouse_down(160.0F, 790.0F, 1280, 820); // Lowest pedal.
    editor.mouse_up(160.0F, 790.0F, 1280, 820);
    check(pedal_down == 1 && pedal_up == 1, "pedal key presses and releases");
    std::uint32_t pedal_bar = 0;
    for (const auto& d : parameter_descriptors()) {
        if (d.event_type == EventType::PedalDrawbar && d.index == 0) pedal_bar = d.id;
    }
    for (float y = 640.0F; y < 810.0F && changed != pedal_bar; y += 4.0F) {
        editor.mouse_down(40.0F, y, 1280, 820);
        editor.mouse_up(40.0F, y, 1280, 820);
    }
    check(changed == pedal_bar && value >= 0.0, "pedal drawbar responds to the mouse");

    std::vector<std::uint8_t> bgra;
    surface.copy_bgra(bgra);
    check(bgra.size() == static_cast<std::size_t>(1280) * 820U * 4U, "BGRA buffer size matches");

    std::cout << "test_console_editor_ui: param_changes=" << param_changes
              << " preset_loads=" << preset_loads << " failures=" << failures << '\n';
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
