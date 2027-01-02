#pragma once

#include "hammond/FactoryPresets.h"
#include "hammond/LiveTelemetry.h"
#include "hammond/ProductionEngine.h"
#include "hammond/ProductionParams.h"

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

// What every screen of the editor shows and changes.
class EditorModel {
public:
    EditorModel();

    // Normalized value of any of the instrument's parameters.
    [[nodiscard]] double norm(std::uint32_t id) const noexcept;
    // One host gesture: begin, any number of changes, end.
    void begin(std::uint32_t id);
    void change(std::uint32_t id, double normalized);
    void end(std::uint32_t id);
    // A whole gesture that lands on one value.
    void set(std::uint32_t id, double normalized);

    void note(Manual manual, std::uint8_t midi_note, bool pressed);
    void pedal(std::uint8_t midi_note, bool pressed);

    void load_factory(std::size_t index);
    void step_factory(int by);
    void load_user(std::size_t index);
    void save_user();
    // Name on the header card.
    [[nodiscard]] std::string preset_name() const;

    ProductionControls controls{};
    LiveTelemetry live{};
    EditorCallbacks callbacks{};
    EditorTab tab{EditorTab::Play};
    std::size_t active_preset{0};
    std::vector<std::string> user_presets{};
    std::string active_user{};

private:
    bool gesture_open_{false};
    std::uint32_t gesture_id_{0};
};

// Parameter id of a console control; 0 when there is none.
[[nodiscard]] std::uint32_t console_param_id(EventType type, Manual manual, std::uint8_t index) noexcept;

} // namespace hammond::ui
