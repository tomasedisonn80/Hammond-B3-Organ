#pragma once

// Live-playing support shared by the studio app, the VST3 plugin and the editor:
// MIDI controller mapping, raw MIDI to engine events, and user preset files.

#include "hammond/NoteOwnership.h"
#include "hammond/ProductionParams.h"
#include "hammond/Types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hammond {

// Divisions follow MIDI channels 1, 2 and 3.
inline constexpr std::uint8_t kUpperDivision = 0;
inline constexpr std::uint8_t kLowerDivision = 1;
inline constexpr std::uint8_t kPedalDivision = 2;
[[nodiscard]] constexpr std::uint8_t midi_division(std::uint8_t channel0) noexcept {
    return channel0 == 1 ? kLowerDivision : channel0 == 2 ? kPedalDivision : kUpperDivision;
}

// Manual that a new press on a manual division plays: channel 2 is the lower
// manual, and the keyboard split moves low upper-division keys down to it.
[[nodiscard]] constexpr HostNoteRoute midi_note_route(const ExtendedSettings& settings,
                                                      std::uint8_t division,
                                                      std::uint8_t note) noexcept {
    return division == kLowerDivision ||
                   (settings.midi_split_enabled && note < settings.midi_split_note)
               ? HostNoteRoute::Lower
               : HostNoteRoute::Upper;
}

// Performance controls that are not part of the saved sound.
// Leslie switch: below half is Slow, otherwise Fast. It never passes through Stop.
inline constexpr std::uint32_t kLeslieSwitchParamId = 6000;
inline constexpr std::uint32_t kBypassParamId = 6001;  // Host bypass (plugin only).
inline constexpr std::uint32_t kProgramParamId = 6002; // Factory preset (plugin only).

inline constexpr std::size_t kPerformanceParameterCount = 3;

// Built-in controller map. Returns 0 for an unmapped controller.
[[nodiscard]] std::uint32_t default_controller_parameter(std::uint8_t division,
                                                         std::uint8_t controller) noexcept;

// Default map plus learned assignments, which take priority.
class ControllerMap {
public:
    [[nodiscard]] std::uint32_t lookup(std::uint8_t division, std::uint8_t controller) const noexcept;
    void learn(std::uint8_t division, std::uint8_t controller, std::uint32_t parameter_id) noexcept;
    // One "division controller parameter_id" line per learned assignment.
    [[nodiscard]] std::string serialize() const;
    void parse(std::string_view text) noexcept; // Invalid lines are ignored.

private:
    std::array<std::array<std::uint32_t, 128>, 3> learned_{};
};

// Applies a normalized value of any of the console or extended parameters.
[[nodiscard]] bool apply_production_parameter(ProductionControls& controls,
                                              std::uint32_t parameter_id,
                                              double normalized) noexcept;

// Turns live key messages into engine events. Remembers which manual each held
// key went to, so a split change never leaves a note hanging. No allocation.
class LiveKeys {
public:
    // False when the message is not a playable note or a notes-off controller.
    [[nodiscard]] bool translate(std::span<const std::uint8_t> message,
                                 const ExtendedSettings& settings, Event& destination) noexcept;
    // A notes-off on the upper channel can also hold split keys on the lower
    // manual. Call until false after every translate() that returned true.
    [[nodiscard]] bool next_release(Event& destination) noexcept;
    void reset() noexcept {
        held_ = {};
        pending_ = {};
    }

private:
    [[nodiscard]] bool key_held(std::uint8_t note, Manual manual) const noexcept;

    std::array<std::array<std::uint8_t, 128>, 3> held_{}; // 0 = none, else 1 + manual
    std::array<std::uint8_t, 128> pending_{};             // Same encoding, to release.
};

// User presets and settings files. UTF-8 names; files hold B3CONTROLS text.
[[nodiscard]] std::string user_data_directory(); // HAMMOND_B3_DATA_DIR overrides.
[[nodiscard]] std::vector<std::string> list_user_presets(const std::string& directory);
// Saves as the first unused "User N" and returns that name in `name`.
[[nodiscard]] bool save_new_user_preset(const std::string& directory,
                                        const ProductionControls& controls, std::string& name);
[[nodiscard]] bool load_user_preset(const std::string& directory, const std::string& name,
                                    ProductionControls& destination);
[[nodiscard]] bool write_controls_file(const std::string& path, const ProductionControls& controls);
[[nodiscard]] bool read_controls_file(const std::string& path, ProductionControls& destination);
[[nodiscard]] bool write_text_file(const std::string& path, std::string_view text);
[[nodiscard]] std::string read_text_file(const std::string& path);

} // namespace hammond
