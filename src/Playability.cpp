#include "hammond/Playability.h"

#include "hammond/ControlState.h"
#include "hammond/ParameterBridge.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

namespace hammond {
namespace {

namespace fs = std::filesystem;
constexpr std::string_view kPresetExtension = ".b3preset";

[[nodiscard]] std::uint32_t console_id(EventType type, Manual manual, unsigned index) noexcept {
    for (const auto& d : parameter_descriptors()) {
        if (d.event_type == type && d.index == index &&
            (type != EventType::BankDrawbar || d.manual == manual)) {
            return d.id;
        }
    }
    return 0;
}

[[nodiscard]] constexpr std::uint32_t id_of(ExtendedParamId id) noexcept {
    return static_cast<std::uint32_t>(id);
}

[[nodiscard]] fs::path utf8_path(std::string_view text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}

[[nodiscard]] std::string utf8_text(const fs::path& path) {
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

} // namespace

std::uint32_t default_controller_parameter(std::uint8_t division, std::uint8_t controller) noexcept {
    // CC12..20: drawbars of the division's manual (B bank), or the two pedal drawbars.
    if (controller >= 12 && controller <= 20) {
        const unsigned drawbar = controller - 12U;
        if (division == kPedalDivision) {
            return drawbar < 2 ? console_id(EventType::PedalDrawbar, Manual::Lower, drawbar) : 0;
        }
        return console_id(EventType::BankDrawbar,
                          division == kLowerDivision ? Manual::Lower : Manual::Upper,
                          kDrawbarCount + drawbar);
    }
    switch (controller) {
    case 1:  // Mod wheel
    case 64: // Pedal / half-moon switch
        return kLeslieSwitchParamId;
    case 11: return console_id(EventType::Expression, Manual::Upper, 0);
    case 80: return console_id(EventType::Percussion, Manual::Upper, 0);
    case 81: return console_id(EventType::Percussion, Manual::Upper, 1);
    case 82: return console_id(EventType::Percussion, Manual::Upper, 2);
    case 83: return console_id(EventType::Percussion, Manual::Upper, 3);
    case 85: return id_of(ExtendedParamId::ScannerMode);
    case 86: return id_of(ExtendedParamId::VibratoUpper);
    case 87: return id_of(ExtendedParamId::VibratoLower);
    case 88: return id_of(ExtendedParamId::LeslieEnabled);
    case 91: return id_of(ExtendedParamId::SpringReverbMix);
    case 92: return id_of(ExtendedParamId::Ao28Drive);
    default: return 0;
    }
}

std::uint32_t ControllerMap::lookup(std::uint8_t division, std::uint8_t controller) const noexcept {
    if (division > kPedalDivision || controller > 127) return 0;
    const auto learned = learned_[division][controller];
    return learned != 0 ? learned : default_controller_parameter(division, controller);
}

void ControllerMap::learn(std::uint8_t division, std::uint8_t controller,
                          std::uint32_t parameter_id) noexcept {
    // 120..127 are channel mode messages and can never be assigned.
    if (division <= kPedalDivision && controller < 120) {
        learned_[division][controller] = parameter_id;
    }
}

std::string ControllerMap::serialize() const {
    std::ostringstream out;
    for (std::size_t d = 0; d < learned_.size(); ++d) {
        for (std::size_t cc = 0; cc < learned_[d].size(); ++cc) {
            if (learned_[d][cc] != 0) out << d << ' ' << cc << ' ' << learned_[d][cc] << '\n';
        }
    }
    return out.str();
}

void ControllerMap::parse(std::string_view text) noexcept {
    std::istringstream in{std::string(text)};
    unsigned division = 0;
    unsigned controller = 0;
    std::uint32_t id = 0;
    while (in >> division >> controller >> id) {
        ParameterDescriptor descriptor{};
        if (division <= kPedalDivision && controller < 120 &&
            (is_extended_parameter_id(id) || id == kLeslieSwitchParamId ||
             parameter_descriptor(id, descriptor))) {
            learned_[division][controller] = id;
        }
    }
}

bool apply_production_parameter(ProductionControls& controls, std::uint32_t parameter_id,
                                double normalized) noexcept {
    if (parameter_id == kLeslieSwitchParamId) {
        if (!(normalized >= 0.0 && normalized <= 1.0)) return false;
        controls.extended.leslie_speed = normalized >= 0.5 ? LeslieSpeed::Fast : LeslieSpeed::Slow;
        return true;
    }
    if (is_extended_parameter_id(parameter_id)) {
        return apply_extended_parameter(controls.extended, parameter_id, normalized);
    }
    Event ev{};
    ControlState state{};
    if (!normalized_to_event(parameter_id, normalized, 0, ev) || !state.restore(controls.console)) {
        return false;
    }
    const auto value = static_cast<std::uint8_t>(ev.value);
    bool applied = false;
    switch (ev.type) {
    case EventType::BankDrawbar:
        applied = state.set_bank_drawbar(ev.manual, static_cast<DrawbarBank>(ev.index / kDrawbarCount),
                                         ev.index % kDrawbarCount, value);
        break;
    case EventType::SelectBank:
        applied = state.select_bank(ev.manual, static_cast<DrawbarBank>(value));
        break;
    case EventType::SelectPreset:
        applied = state.select_preset(ev.manual, static_cast<PresetSelection>(value));
        break;
    case EventType::Expression:
        applied = state.set_expression(ev.value);
        break;
    case EventType::Percussion: {
        auto p = state.percussion_settings();
        if (ev.index == 0) p.enabled = ev.value >= 0.5;
        else if (ev.index == 1) p.harmonic = static_cast<PercussionHarmonic>(value);
        else if (ev.index == 2) p.volume = static_cast<PercussionVolume>(value);
        else p.decay = static_cast<PercussionDecay>(value);
        applied = state.set_percussion_settings(p);
        break;
    }
    case EventType::PedalDrawbar:
        applied = state.set_pedal_drawbar(ev.index, value);
        break;
    default:
        break;
    }
    if (applied) controls.console = state.snapshot();
    return applied;
}

bool LiveKeys::translate(std::span<const std::uint8_t> message, const ExtendedSettings& settings,
                         Event& destination) noexcept {
    if (message.size() != 3 || message[1] > 127 || message[2] > 127) return false;
    const unsigned status = message[0] & 0xF0U;
    const auto division = midi_division(static_cast<std::uint8_t>(message[0] & 0x0FU));
    const std::uint8_t note = message[1];
    if (status == 0xB0U) {
        // All sound off / all notes off.
        if (note != 120 && note != 123) return false;
        const auto released = held_[division];
        held_[division] = {};
        if (division != kPedalDivision) {
            // The event below clears the channel's own manual. Keys the split
            // sent to the other one are released one at a time.
            const auto own = division == kLowerDivision ? Manual::Lower : Manual::Upper;
            for (std::size_t key = 0; key < released.size(); ++key) {
                if (released[key] == 0) continue;
                const auto manual = static_cast<Manual>(released[key] - 1U);
                if (manual != own && !key_held(static_cast<std::uint8_t>(key), manual)) {
                    pending_[key] = released[key];
                }
            }
        }
        destination = {0,
                       division == kPedalDivision ? EventType::PedalAllNotesOff : EventType::AllNotesOff,
                       division == kUpperDivision ? Manual::Upper : Manual::Lower, 0, 0.0};
        return true;
    }
    if (status != 0x90U && status != 0x80U) return false;
    const bool on = status == 0x90U && message[2] != 0;
    const double velocity = on ? static_cast<double>(message[2]) : 0.0;
    if (division == kPedalDivision) {
        if (note < 36 || note > 60) return false;
        destination = {0, on ? EventType::PedalOn : EventType::PedalOff, Manual::Lower,
                       static_cast<std::uint8_t>(note - 35), velocity};
        return true;
    }
    if (!is_valid_manual_midi_note(note)) return false;
    auto& held = held_[division][note];
    // A held key keeps its manual until released, whatever the split says now.
    const Manual manual =
        held != 0 ? static_cast<Manual>(held - 1U)
        : midi_note_route(settings, division, note) == HostNoteRoute::Lower ? Manual::Lower
                                                                            : Manual::Upper;
    held = on ? static_cast<std::uint8_t>(1U + static_cast<unsigned>(manual)) : std::uint8_t{0};
    // The engine key stays down while the other channel still holds it.
    if (!on && key_held(note, manual)) return false;
    destination = {0, on ? EventType::NoteOn : EventType::NoteOff, manual, note, velocity};
    return true;
}

bool LiveKeys::key_held(std::uint8_t note, Manual manual) const noexcept {
    const auto value = static_cast<std::uint8_t>(1U + static_cast<unsigned>(manual));
    return held_[kUpperDivision][note] == value || held_[kLowerDivision][note] == value;
}

bool LiveKeys::next_release(Event& destination) noexcept {
    for (std::size_t key = 0; key < pending_.size(); ++key) {
        if (pending_[key] == 0) continue;
        destination = {0, EventType::NoteOff, static_cast<Manual>(pending_[key] - 1U),
                       static_cast<std::uint8_t>(key), 0.0};
        pending_[key] = 0;
        return true;
    }
    return false;
}

std::string user_data_directory() {
    const auto env = [](const char* key) -> fs::path {
#if defined(_WIN32)
        const std::wstring wide(key, key + std::char_traits<char>::length(key));
        wchar_t* value = nullptr;
        std::size_t size = 0;
        if (_wdupenv_s(&value, &size, wide.c_str()) != 0 || value == nullptr) return {};
        const fs::path result(value);
        std::free(value);
        return result;
#else
        const char* value = std::getenv(key);
        return value == nullptr ? fs::path{} : fs::path(value);
#endif
    };
    if (const auto override_dir = env("HAMMOND_B3_DATA_DIR"); !override_dir.empty()) {
        return utf8_text(override_dir);
    }
#if defined(_WIN32)
    fs::path base = env("APPDATA");
#elif defined(__APPLE__)
    fs::path base = env("HOME");
    if (!base.empty()) base /= "Library/Application Support";
#else
    fs::path base = env("XDG_CONFIG_HOME");
    if (base.empty() && !env("HOME").empty()) base = env("HOME") / ".config";
#endif
    return base.empty() ? std::string{} : utf8_text(base / "HammondB3Organ");
}

bool write_text_file(const std::string& path, std::string_view text) {
    if (path.empty()) return false;
    try {
        const fs::path target = utf8_path(path);
        std::error_code error;
        if (target.has_parent_path()) fs::create_directories(target.parent_path(), error);
        // Write beside the target, then rename, so a crash never truncates a preset.
        fs::path temporary = target;
        temporary += ".tmp";
        {
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
            out.close();
            if (!out) return false;
        }
        fs::rename(temporary, target, error);
        return !error;
    } catch (...) {
        return false;
    }
}

std::string read_text_file(const std::string& path) {
    try {
        std::ifstream in(utf8_path(path), std::ios::binary);
        std::string text(kMaxProductionControlStateBytes, '\0');
        in.read(text.data(), static_cast<std::streamsize>(text.size()));
        text.resize(static_cast<std::size_t>(std::max<std::streamsize>(0, in.gcount())));
        return text;
    } catch (...) {
        return {};
    }
}

bool write_controls_file(const std::string& path, const ProductionControls& controls) {
    std::string text;
    std::string error;
    return serialize_production_controls(controls, text, error) && write_text_file(path, text);
}

bool read_controls_file(const std::string& path, ProductionControls& destination) {
    const std::string text = read_text_file(path);
    if (text.empty()) return false;
    std::istringstream in(text);
    std::string error;
    return parse_production_controls(in, destination, error);
}

std::vector<std::string> list_user_presets(const std::string& directory) {
    std::vector<std::string> names;
    if (directory.empty()) return names;
    try {
        std::error_code error;
        for (fs::directory_iterator it(utf8_path(directory) / "presets", error), end;
             !error && it != end; it.increment(error)) {
            if (it->path().extension() == kPresetExtension) {
                names.push_back(utf8_text(it->path().stem()));
            }
        }
    } catch (...) {
    }
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
        return a.size() != b.size() ? a.size() < b.size() : a < b;
    });
    return names;
}

bool load_user_preset(const std::string& directory, const std::string& name,
                      ProductionControls& destination) {
    if (directory.empty() || name.empty() || name.find_first_of("/\\") != std::string::npos) {
        return false;
    }
    return read_controls_file(directory + "/presets/" + name + std::string(kPresetExtension),
                              destination);
}

bool save_new_user_preset(const std::string& directory, const ProductionControls& controls,
                          std::string& name) {
    if (directory.empty()) return false;
    const auto existing = list_user_presets(directory);
    for (std::size_t n = 1; n <= existing.size() + 1; ++n) {
        const std::string candidate = "User " + std::to_string(n);
        if (std::find(existing.begin(), existing.end(), candidate) != existing.end()) continue;
        if (!write_controls_file(directory + "/presets/" + candidate + std::string(kPresetExtension),
                                 controls)) {
            return false;
        }
        name = candidate;
        return true;
    }
    return false;
}

} // namespace hammond
