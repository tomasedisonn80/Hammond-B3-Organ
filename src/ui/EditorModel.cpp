#include "hammond/ui/EditorModel.h"

#include "hammond/ParameterBridge.h"
#include "hammond/Playability.h"

#include <algorithm>

namespace hammond::ui {

std::uint32_t console_param_id(EventType type, Manual manual, std::uint8_t index) noexcept {
    for (const auto& d : parameter_descriptors()) {
        // The pedal bars belong to no manual.
        if (d.event_type == type && d.index == index && (d.manual == manual || type == EventType::PedalDrawbar)) {
            return d.id;
        }
    }
    return 0;
}

EditorModel::EditorModel() {
    FactoryPreset first{};
    if (factory_preset_by_index(0, first)) controls = first.controls;
}

double EditorModel::norm(std::uint32_t id) const noexcept {
    double value = 0.0;
    if (is_extended_parameter_id(id)) {
        return read_extended_parameter(controls.extended, id, value) ? value : 0.0;
    }
    ParameterDescriptor desc{};
    if (!parameter_descriptor(id, desc)) return 0.0;
    const auto& console = controls.console;
    const auto m = static_cast<std::size_t>(desc.manual);
    double plain = 0.0;
    switch (desc.event_type) {
    case EventType::BankDrawbar:
        plain = console.drawbars[m][desc.index / kDrawbarCount][desc.index % kDrawbarCount];
        break;
    case EventType::SelectBank:
        plain = static_cast<double>(console.selected_banks[m]);
        break;
    case EventType::SelectPreset: {
        PresetSelection selection{};
        if (control_preset_selection(console, desc.manual, selection)) plain = static_cast<double>(selection);
        break;
    }
    case EventType::Expression:
        plain = console.expression;
        break;
    case EventType::Percussion:
        if (desc.index == 0) plain = console.percussion.enabled ? 1.0 : 0.0;
        else if (desc.index == 1) plain = static_cast<double>(console.percussion.harmonic);
        else if (desc.index == 2) plain = static_cast<double>(console.percussion.volume);
        else if (desc.index == 3) plain = static_cast<double>(console.percussion.decay);
        break;
    case EventType::PedalDrawbar:
        plain = console.pedal_drawbars[desc.index];
        break;
    default:
        break;
    }
    (void)plain_to_normalized(id, plain, value);
    return value;
}

void EditorModel::begin(std::uint32_t id) {
    if (gesture_open_) end(gesture_id_);
    gesture_open_ = true;
    gesture_id_ = id;
    if (callbacks.on_param_begin) callbacks.on_param_begin(id, norm(id));
}

void EditorModel::change(std::uint32_t id, double normalized) {
    const double value = std::clamp(normalized, 0.0, 1.0);
    (void)apply_production_parameter(controls, id, value);
    if (callbacks.on_param_change) callbacks.on_param_change(id, value);
}

void EditorModel::end(std::uint32_t id) {
    gesture_open_ = false;
    if (callbacks.on_param_end) callbacks.on_param_end(id);
}

void EditorModel::set(std::uint32_t id, double normalized) {
    begin(id);
    change(id, normalized);
    end(id);
}

void EditorModel::note(Manual manual, std::uint8_t midi_note, bool pressed) {
    if (callbacks.on_note) callbacks.on_note(manual, midi_note, pressed);
}

void EditorModel::pedal(std::uint8_t midi_note, bool pressed) {
    if (callbacks.on_pedal) callbacks.on_pedal(midi_note, pressed);
}

void EditorModel::load_factory(std::size_t index) {
    FactoryPreset preset{};
    if (!factory_preset_by_index(index, preset)) return;
    active_preset = index;
    active_user.clear();
    controls = preset.controls;
    if (callbacks.on_preset_load) callbacks.on_preset_load(index);
}

void EditorModel::step_factory(int by) {
    const int count = static_cast<int>(kFactoryPresetCount);
    const int next = ((static_cast<int>(active_preset) + by) % count + count) % count;
    load_factory(static_cast<std::size_t>(next));
}

void EditorModel::load_user(std::size_t index) {
    if (index >= user_presets.size()) return;
    active_user = user_presets[index];
    if (callbacks.on_user_load) callbacks.on_user_load(active_user);
}

void EditorModel::save_user() {
    if (callbacks.on_user_save) callbacks.on_user_save();
}

std::string EditorModel::preset_name() const {
    if (!active_user.empty()) return active_user;
    FactoryPreset preset{};
    return factory_preset_by_index(active_preset, preset) ? std::string(preset.name) : std::string("Custom");
}

} // namespace hammond::ui
