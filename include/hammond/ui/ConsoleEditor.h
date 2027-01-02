#pragma once

#include "hammond/FactoryPresets.h"
#include "hammond/LiveTelemetry.h"
#include "hammond/ProductionEngine.h"
#include "hammond/ProductionParams.h"
#include "hammond/ui/SoftwareSurface.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace hammond::ui {

enum class EditorTab : std::uint8_t {
    Play = 0,
    RotaryFx = 1,
    SetupMidi = 2,
    Presets = 3,
};

struct EditorCallbacks {
    std::function<void(std::uint32_t param_id, double normalized)> on_param_begin;
    std::function<void(std::uint32_t param_id, double normalized)> on_param_change;
    std::function<void(std::uint32_t param_id)> on_param_end;
    std::function<void(std::size_t preset_index)> on_preset_load;
    std::function<void(Manual manual, std::uint8_t midi_note, bool pressed)> on_note;
    std::function<void(std::uint8_t midi_note, bool pressed)> on_pedal; // MIDI 36..60
    std::function<void()> on_user_save;
    std::function<void(const std::string& name)> on_user_load;
};

// Shared, SDL-free interactive Hammond B-3 & Leslie 122/147 Console UI.
// Renders Play, Rotary & FX, Setup & MIDI, and 42-Preset Browser onto SoftwareSurface.
class ConsoleEditor {
public:
    ConsoleEditor();

    void set_callbacks(EditorCallbacks callbacks) { callbacks_ = std::move(callbacks); }
    void set_state(const ProductionControls& controls, const RotorTelemetry& telemetry) noexcept;
    void set_live(const LiveTelemetry& live) noexcept { telemetry_ = live.rotor; }
    Rect animate(SoftwareSurface& surface, double seconds) { (void)surface; (void)seconds; return {}; }
    void set_active_preset(std::size_t index) noexcept;
    void set_tab(EditorTab tab) noexcept { tab_ = tab; }
    // Names shown in the "User" preset category; `active` titles the header.
    void set_user_presets(std::vector<std::string> names, std::string active = {}) {
        user_presets_ = std::move(names);
        active_user_ = std::move(active);
    }
    [[nodiscard]] EditorTab tab() const noexcept { return tab_; }

    void render(SoftwareSurface& surface) noexcept;

    // Mouse / pointer interaction in logical pixel coordinates.
    void mouse_down(float x, float y, int width, int height);
    void mouse_move(float x, float y, int width, int height);
    void mouse_up(float x, float y, int width, int height);
    void mouse_wheel(float delta_y);

private:
    struct ControlHit {
        Rect bounds{};
        std::uint32_t param_id{0};
        bool is_toggle{false};
        bool is_stepped{false};
        bool is_vertical{false};
        std::uint32_t steps{0};
        double fixed_value{-1.0}; // >=0 means clicking sets exact normalized value
        int action_kind{0};       // 0=param, 1=tab, 2=preset_prev, 3=preset_next, 4=preset_row, 5=category, 6=key, 9=pedal key
        int action_arg{0};
        int action_arg2{0};
    };

    void rebuild_layout_and_render(SoftwareSurface* surface, int width, int height);
    void render_header(SoftwareSurface* s, float w, float h);
    void render_play_view(SoftwareSurface* s, Rect area);
    void render_rotary_view(SoftwareSurface* s, Rect area);
    void render_setup_view(SoftwareSurface* s, Rect area);
    void render_presets_view(SoftwareSurface* s, Rect area);

    void draw_knob(SoftwareSurface* s, Rect bounds, std::string_view label,
                   std::uint32_t param_id, double norm, std::string_view val_text);
    void draw_toggle(SoftwareSurface* s, Rect bounds, std::string_view label,
                     std::uint32_t param_id, bool active);
    void draw_selector(SoftwareSurface* s, Rect bounds, std::string_view label,
                       std::uint32_t param_id, std::uint32_t steps, double norm,
                       std::string_view val_text);

    [[nodiscard]] double read_param_norm(std::uint32_t id) const noexcept;
    void emit_param_begin(std::uint32_t id, double norm);
    void emit_param_change(std::uint32_t id, double norm);
    void emit_param_end(std::uint32_t id);

    ProductionControls controls_{};
    RotorTelemetry telemetry_{};
    EditorCallbacks callbacks_{};
    EditorTab tab_{EditorTab::Play};
    std::size_t active_preset_{0};
    std::vector<std::string> user_presets_{};
    std::string active_user_{};
    int selected_category_{0}; // 0 = All
    int preset_scroll_{0};
    std::vector<ControlHit> hits_{};

    // Active drag state.
    bool dragging_{false};
    ControlHit drag_hit_{};
    float drag_start_y_{0.0F};
    double drag_start_norm_{0.0};
    bool key_held_{false};
    Manual held_manual_{Manual::Upper};
    std::uint8_t held_note_{60};
    bool pedal_held_{false};
    std::uint8_t held_pedal_{36};
};

} // namespace hammond::ui
