#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif

#include "AudioDevice.h"
#include "Drawing.h"
#include "EmbeddedProfile.h"
#include "InspectionModel.h"
#include "InstrumentView.h"
#include "LibraryModel.h"
#include "MidiDevice.h"
#include "MidiDiscovery.h"
#include "MidiInput.h"
#include "MidiReplay.h"
#include "RegistrationBrowserModel.h"
#include "RegistrationBrowserView.h"
#include "ScriptedInput.h"
#include "StateFiles.h"
#include "UiModel.h"
#include "../../tools/CliArguments.h"

#include <SDL.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace hammond::standalone {
namespace {

constexpr std::array<int, 3> kSampleRates{44100, 48000, 96000};
constexpr std::array<std::uint16_t, 5> kBufferSizes{128, 256, 512, 1024, 2048};
constexpr std::uint64_t kSaveWaitMilliseconds = 2000;
constexpr std::uint64_t kCallbackWatchdogMilliseconds = 2000;
constexpr std::uint64_t kReplayDrainMilliseconds = 2000;
constexpr std::size_t kReplayObservationCapacity = 512;
constexpr std::size_t kPresentationObservationCapacity = 512;
constexpr std::size_t kLibraryObservationCapacity = 512;
constexpr std::size_t kMidiReplayEventBudget = 512;
constexpr std::size_t kMidiReplayObservationCapacity = 4 * kMidiReplayMaxEvents + kReplayObservationCapacity;

struct Options {
    AudioDeviceConfig audio{};
    MidiRouting midi_routing{};
    MidiExpressionCalibration midi_expression{};
    std::string midi_port{};
    std::filesystem::path state{};
    std::filesystem::path library{};
    std::filesystem::path screenshot{};
    std::filesystem::path diagnostics{};
    std::filesystem::path input_script{};
    std::filesystem::path midi_script{};
    int width{1280};
    int height{900};
    UiWorkspace workspace{UiWorkspace::Play};
    UiPresentation presentation{UiPresentation::Dimensional};
    std::uint32_t smoke_ms{0};
    bool help{false};
    bool list_audio{false};
    bool list_midi{false};
};

void print_help() {
    std::cout <<
        "B-3 Workshop -- nominal dry organ\n"
        "Usage: hammond_standalone [options]\n\n"
        "  --help                 Show this help without initializing SDL.\n"
        "  --list-audio           List SDL output devices without a window.\n"
        "  --list-midi            List exact MIDI input names without initializing SDL.\n"
        "  --midi-port NAME       Open this exact MIDI input; omitted means no input.\n"
        "  --midi-upper-channel N Upper wire channel, 1..16 (default 1).\n"
        "  --midi-lower-channel N Lower wire channel, 1..16 (default 2).\n"
        "  --midi-pedal-channel N Pedal wire channel, 1..16 (default 3).\n"
        "                         The three MIDI channels must be distinct.\n"
        "  --expression-min N     CC11 raw lower endpoint, 0..127 (default 0).\n"
        "  --expression-max N     CC11 raw upper endpoint, 0..127 (default 127).\n"
        "                         The lower endpoint must be below the upper.\n"
        "  --expression-invert    Invert calibrated CC11 direction (default normal).\n"
        "  --device NAME          Exact SDL output name; omitted means default.\n"
        "  --sample-rate N        44100, 48000 (default), or 96000 Hz.\n"
        "  --buffer-frames N      128, 256, 512 (default), 1024, or 2048.\n"
        "  --state PATH           Control-state file for startup, Save, and Load.\n"
        "                         Default: SDL preference directory/controls.b3controls.\n"
        "  --library DIR          Named Registration/Performance library directory.\n"
        "                         Default: SDL preference directory/registrations.\n"
        "                         Opens with Ctrl+R (Command+R); startup never scans it.\n"
        "  --width N              Initial logical width: 960..8192, default 1280.\n"
        "  --height N             Initial logical height: 700..8192, default 900.\n"
        "  --workspace NAME       Initial play (default), rotary, or service view.\n"
        "  --flat                 Start with flat presentation; controls are unchanged.\n"
        "  --smoke-ms N           Actual window/device smoke, 250..10000 ms.\n"
        "  --input-script PATH    Bounded B3UIREPLAY1 events; excludes --smoke-ms.\n"
        "  --midi-script PATH     Synthetic B3MIDIREPLAY1 input; excludes --midi-port,\n"
        "                         --list-midi, and --smoke-ms. Starts disconnected.\n"
        "                         Paired UI/MIDI scripts must have equal durations.\n"
        "  --screenshot PATH      Write one BMP before presenting the rendered frame.\n"
        "  --diagnostics PATH     Write JSON after closing and joining the device.\n\n"
        "Playing: A W S E D F T G Y H U J K O L P ;. F1/F2/F3 select\n"
        "Upper/Lower/Pedals; [ and ] change octave.\n"
        "F4/F5/F6 select Play/Rotary/Service; F7 toggles dimensional/flat.\n"
        "Tab/Shift+Tab move focus; arrows, Home, End adjust controls.\n"
        "Space holds the focused playing key.\n"
        "Escape releases UI notes. Ctrl+S saves, Ctrl+O loads, Ctrl+, opens Audio,\n"
        "Ctrl+M opens MIDI, Ctrl+R opens Registrations, and Shift+/ opens Help\n"
        "(Command also works for Ctrl). Registrations retain held notes until Up.\n"
        "Audio/MIDI dialogs: Tab/Shift+Tab, arrows, Home/End, Enter/Space, Escape.\n"
        "MIDI uses one explicit input port; Apply connects and Disconnect releases\n"
        "only MIDI owners. A fault, Panic, or audio restart requires explicit Apply.\n\n"
        "Existing valid state loads at startup; Save is explicit, never automatic.\n"
        "Without a state: proposed audition registration Upper B 888000000,\n"
        "Lower B 008000000, pedals 80. This is not a factory preset.\n"
        "Smoke sends one short UI note and checks real SDL callbacks and output.\n"
        "Dummy drivers are used only when explicitly selected in the environment,\n"
        "for example SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy.\n"
        "No physical-device, latency, or acoustic-fidelity result is implied.\n";
}

[[nodiscard]] bool parse_integer(std::string_view text, int& destination) noexcept {
    if (text.empty() || text.front() < '0' || text.front() > '9') return false;
    int value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) return false;
    destination = value;
    return true;
}

[[nodiscard]] bool parse_options(int argc, char** argv, Options& options, std::string& error) {
    std::vector<std::string_view> seen;
    for (int index = 1; index < argc; ++index) {
        const std::string_view option{argv[index]};
        if (std::find(seen.begin(), seen.end(), option) != seen.end()) {
            error = "Repeated option: " + std::string(option);
            return false;
        }
        seen.push_back(option);
        if (option == "--help") { options.help = true; continue; }
        if (option == "--list-audio") { options.list_audio = true; continue; }
        if (option == "--list-midi") { options.list_midi = true; continue; }
        if (option == "--flat") { options.presentation = UiPresentation::Flat; continue; }
        if (option == "--expression-invert") { options.midi_expression.inverted = true; continue; }
        const bool path_option = option == "--state" || option == "--library" || option == "--screenshot" ||
            option == "--diagnostics" || option == "--input-script" || option == "--midi-script";
        const bool number_option = option == "--sample-rate" || option == "--buffer-frames" ||
            option == "--width" || option == "--height" || option == "--smoke-ms" ||
            option == "--midi-upper-channel" || option == "--midi-lower-channel" ||
            option == "--midi-pedal-channel" || option == "--expression-min" || option == "--expression-max";
        if (!path_option && !number_option && option != "--device" && option != "--midi-port" &&
            option != "--workspace") {
            error = "Unknown option: " + std::string(option);
            return false;
        }
        if (index + 1 >= argc || std::string_view{argv[index + 1]}.empty()) {
            error = "Missing value for " + std::string(option);
            return false;
        }
        const std::string_view value{argv[++index]};
        if (option == "--workspace") {
            if (value == "play") options.workspace = UiWorkspace::Play;
            else if (value == "rotary") options.workspace = UiWorkspace::Rotary;
            else if (value == "service") options.workspace = UiWorkspace::Service;
            else {
                error = "Unsupported value for --workspace; use play, rotary, or service";
                return false;
            }
            continue;
        }
        if (option == "--device") { options.audio.device_name = value; continue; }
        if (option == "--midi-port") {
            if (value.size() > kMidiMaximumPortNameBytes || value.find('\0') != std::string_view::npos) {
                error = "Invalid exact MIDI input name";
                return false;
            }
            options.midi_port = value;
            continue;
        }
        if (path_option) {
            auto path = cli::argument_path(value);
            if (option == "--state") options.state = std::move(path);
            else if (option == "--library") options.library = std::move(path);
            else if (option == "--screenshot") options.screenshot = std::move(path);
            else if (option == "--diagnostics") options.diagnostics = std::move(path);
            else if (option == "--midi-script") options.midi_script = std::move(path);
            else options.input_script = std::move(path);
            continue;
        }
        int number = 0;
        if (!parse_integer(value, number)) {
            error = "Invalid integer for " + std::string(option);
            return false;
        }
        bool valid = false;
        if (option == "--sample-rate") {
            valid = std::find(kSampleRates.begin(), kSampleRates.end(), number) != kSampleRates.end();
            if (valid) options.audio.sample_rate = number;
        } else if (option == "--buffer-frames") {
            valid = std::find(kBufferSizes.begin(), kBufferSizes.end(), number) != kBufferSizes.end();
            if (valid) options.audio.buffer_frames = static_cast<std::uint16_t>(number);
        } else if (option == "--width") {
            valid = number >= 960 && number <= 8192;
            if (valid) options.width = number;
        } else if (option == "--height") {
            valid = number >= 700 && number <= 8192;
            if (valid) options.height = number;
        } else if (option == "--smoke-ms") {
            valid = number >= 250 && number <= 10000;
            if (valid) options.smoke_ms = static_cast<std::uint32_t>(number);
        } else if (option == "--expression-min" || option == "--expression-max") {
            valid = number >= 0 && number <= 127;
            if (valid) {
                const auto endpoint = static_cast<std::uint8_t>(number);
                if (option == "--expression-min") options.midi_expression.minimum = endpoint;
                else options.midi_expression.maximum = endpoint;
            }
        } else {
            valid = number >= 1 && number <= 16;
            if (valid) {
                const auto channel = static_cast<std::uint8_t>(number);
                if (option == "--midi-upper-channel") options.midi_routing.upper_channel = channel;
                else if (option == "--midi-lower-channel") options.midi_routing.lower_channel = channel;
                else options.midi_routing.pedal_channel = channel;
            }
        }
        if (!valid) {
            error = "Unsupported value for " + std::string(option) + "; see --help";
            return false;
        }
    }
    if (!valid_midi_routing(options.midi_routing)) {
        error = "MIDI upper, lower, and pedal channels must be distinct values from 1 through 16";
        return false;
    }
    if (!valid_midi_expression_calibration(options.midi_expression)) {
        error = "Expression endpoints must satisfy 0 <= minimum < maximum <= 127";
        return false;
    }
    if (options.list_audio && options.list_midi) {
        error = "--list-audio and --list-midi are mutually exclusive";
        return false;
    }
    if (!options.input_script.empty() && options.smoke_ms != 0) {
        error = "--input-script and --smoke-ms are mutually exclusive";
        return false;
    }
    if (!options.midi_script.empty() &&
        (!options.midi_port.empty() || options.smoke_ms != 0 || options.list_midi)) {
        error = "--midi-script excludes --midi-port, --list-midi, and --smoke-ms";
        return false;
    }
    return true;
}

[[nodiscard]] const char* status_name(SessionStatus status) noexcept {
    switch (status) {
    case SessionStatus::Ok: return "ok";
    case SessionStatus::NotPrepared: return "not_prepared";
    case SessionStatus::AlreadyRunning: return "already_running";
    case SessionStatus::NotRunning: return "not_running";
    case SessionStatus::InvalidSpec: return "invalid_spec";
    case SessionStatus::InvalidProfile: return "invalid_profile";
    case SessionStatus::InvalidBuffer: return "invalid_buffer";
    case SessionStatus::BlockTooLarge: return "block_too_large";
    case SessionStatus::TimelineOverflow: return "timeline_overflow";
    case SessionStatus::InvalidCommand: return "invalid_command";
    case SessionStatus::QueueFull: return "queue_full";
    case SessionStatus::RecoveryPending: return "recovery_pending";
    case SessionStatus::SequenceExhausted: return "sequence_exhausted";
    case SessionStatus::CoreFailure: return "core_failure";
    }
    return "unknown";
}

[[nodiscard]] const char* midi_state_name(MidiDeviceState state) noexcept {
    switch (state) {
    case MidiDeviceState::Unavailable: return "unavailable";
    case MidiDeviceState::Closed: return "closed";
    case MidiDeviceState::Open: return "open";
    case MidiDeviceState::Disconnected: return "disconnected";
    case MidiDeviceState::Faulted: return "faulted";
    }
    return "unknown";
}

[[nodiscard]] const char* workspace_name(UiWorkspace workspace) noexcept {
    switch (workspace) {
    case UiWorkspace::Play: return "play";
    case UiWorkspace::Rotary: return "rotary";
    case UiWorkspace::Service: return "service";
    }
    return "unknown";
}

[[nodiscard]] const char* presentation_name(UiPresentation presentation) noexcept {
    switch (presentation) {
    case UiPresentation::Dimensional: return "dimensional";
    case UiPresentation::Flat: return "flat";
    }
    return "unknown";
}

[[nodiscard]] const char* overlay_name(ViewOverlay overlay) noexcept {
    switch (overlay) {
    case ViewOverlay::None: return "none";
    case ViewOverlay::Help: return "help";
    case ViewOverlay::Audio: return "audio";
    case ViewOverlay::Midi: return "midi";
    case ViewOverlay::Registration: return "registration";
    }
    return "unknown";
}

[[nodiscard]] const char* inspection_state_name(InspectionSnapshotState state) noexcept {
    switch (state) {
    case InspectionSnapshotState::Unavailable: return "unavailable";
    case InspectionSnapshotState::Unprepared: return "unprepared";
    case InspectionSnapshotState::Retained: return "retained";
    case InspectionSnapshotState::Stopped: return "stopped";
    case InspectionSnapshotState::Current: return "current";
    }
    return "unknown";
}

void increment_counter(std::uint64_t& value) noexcept {
    if (value != std::numeric_limits<std::uint64_t>::max()) ++value;
}

// There is exactly one device and one inbox for the lifetime of the app. A
// backend that cannot establish callback quiescence quarantines its context;
// the matching inbox must also survive until process termination. Ordinary
// close destroys both normally, including during initialization exceptions.
struct MidiLifetime {
    std::unique_ptr<MidiInbox> inbox{std::make_unique<MidiInbox>()};
    MidiDevice device;

    ~MidiLifetime() {
        device.close();
        if (!device.is_quiescent()) (void)inbox.release();
    }
};

[[nodiscard]] UiKey ui_key(SDL_Scancode code) noexcept {
    switch (code) {
    case SDL_SCANCODE_A: return UiKey::A;
    case SDL_SCANCODE_W: return UiKey::W;
    case SDL_SCANCODE_S: return UiKey::S;
    case SDL_SCANCODE_E: return UiKey::E;
    case SDL_SCANCODE_D: return UiKey::D;
    case SDL_SCANCODE_F: return UiKey::F;
    case SDL_SCANCODE_T: return UiKey::T;
    case SDL_SCANCODE_G: return UiKey::G;
    case SDL_SCANCODE_Y: return UiKey::Y;
    case SDL_SCANCODE_H: return UiKey::H;
    case SDL_SCANCODE_U: return UiKey::U;
    case SDL_SCANCODE_J: return UiKey::J;
    case SDL_SCANCODE_K: return UiKey::K;
    case SDL_SCANCODE_O: return UiKey::O;
    case SDL_SCANCODE_L: return UiKey::L;
    case SDL_SCANCODE_P: return UiKey::P;
    case SDL_SCANCODE_SEMICOLON: return UiKey::Semicolon;
    case SDL_SCANCODE_TAB: return UiKey::Tab;
    case SDL_SCANCODE_LEFT: return UiKey::Left;
    case SDL_SCANCODE_RIGHT: return UiKey::Right;
    case SDL_SCANCODE_UP: return UiKey::Up;
    case SDL_SCANCODE_DOWN: return UiKey::Down;
    case SDL_SCANCODE_HOME: return UiKey::Home;
    case SDL_SCANCODE_END: return UiKey::End;
    case SDL_SCANCODE_SPACE: return UiKey::Space;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER: return UiKey::Enter;
    case SDL_SCANCODE_ESCAPE: return UiKey::Escape;
    case SDL_SCANCODE_LEFTBRACKET: return UiKey::LeftBracket;
    case SDL_SCANCODE_RIGHTBRACKET: return UiKey::RightBracket;
    case SDL_SCANCODE_F1: return UiKey::F1;
    case SDL_SCANCODE_F2: return UiKey::F2;
    case SDL_SCANCODE_F3: return UiKey::F3;
    case SDL_SCANCODE_F4: return UiKey::F4;
    case SDL_SCANCODE_F5: return UiKey::F5;
    case SDL_SCANCODE_F6: return UiKey::F6;
    case SDL_SCANCODE_F7: return UiKey::F7;
    default: return UiKey::Unknown;
    }
}

[[nodiscard]] RegistrationBrowserKey browser_key(SDL_Scancode code, bool shortcut) noexcept {
    if (shortcut && code == SDL_SCANCODE_A) return RegistrationBrowserKey::SelectAll;
    if (shortcut && code == SDL_SCANCODE_V) return RegistrationBrowserKey::Paste;
    switch (code) {
    case SDL_SCANCODE_TAB: return RegistrationBrowserKey::Tab;
    case SDL_SCANCODE_LEFT: return RegistrationBrowserKey::Left;
    case SDL_SCANCODE_RIGHT: return RegistrationBrowserKey::Right;
    case SDL_SCANCODE_UP: return RegistrationBrowserKey::Up;
    case SDL_SCANCODE_DOWN: return RegistrationBrowserKey::Down;
    case SDL_SCANCODE_HOME: return RegistrationBrowserKey::Home;
    case SDL_SCANCODE_END: return RegistrationBrowserKey::End;
    case SDL_SCANCODE_PAGEUP: return RegistrationBrowserKey::PageUp;
    case SDL_SCANCODE_PAGEDOWN: return RegistrationBrowserKey::PageDown;
    case SDL_SCANCODE_BACKSPACE: return RegistrationBrowserKey::Backspace;
    case SDL_SCANCODE_DELETE: return RegistrationBrowserKey::Delete;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER: return RegistrationBrowserKey::Enter;
    case SDL_SCANCODE_SPACE: return RegistrationBrowserKey::Space;
    case SDL_SCANCODE_ESCAPE: return RegistrationBrowserKey::Escape;
    case SDL_SCANCODE_F7: return RegistrationBrowserKey::F7;
    default: return RegistrationBrowserKey::Other;
    }
}

[[nodiscard]] std::string_view library_outcome_name(LibraryOutcome value) noexcept {
    constexpr std::array names{"none", "accepted", "busy", "invalid_input", "catalog_unavailable",
        "no_selection", "invalid_entry", "entry_changed", "no_audio", "snapshot_unavailable",
        "no_acknowledged_controls", "rejected", "superseded", "unconfirmed", "cancelled",
        "exhausted", "applied", "saved", "saved_with_warning", "save_failed", "stale_result", "protocol_error"};
    const auto index = static_cast<std::size_t>(value);
    return index < names.size() ? names[index] : "unknown";
}

[[nodiscard]] std::string_view library_basis_name(LibraryControlBasisPhase value) noexcept {
    constexpr std::array names{"none", "unsubmitted", "awaiting_acknowledgment", "proved", "invalid"};
    const auto index = static_cast<std::size_t>(value);
    return index < names.size() ? names[index] : "unknown";
}

[[nodiscard]] std::string_view library_phase_name(LibraryOperationPhase value) noexcept {
    constexpr std::array names{"awaiting_submission", "awaiting_acknowledgment", "ready_to_save", "saving", "finished"};
    const auto index = static_cast<std::size_t>(value);
    return index < names.size() ? names[index] : "unknown";
}

[[nodiscard]] std::string_view library_catalog_name(LibraryCatalogStatus value) noexcept {
    constexpr std::array names{"ready", "empty", "missing_directory", "invalid_root", "capacity_exceeded", "directory_unavailable"};
    const auto index = static_cast<std::size_t>(value);
    return index < names.size() ? names[index] : "unknown";
}

[[nodiscard]] std::string_view browser_focus_name(RegistrationBrowserFocus value) noexcept {
    constexpr std::array names{"list", "name", "save_scope", "save_new", "recall", "refresh", "close"};
    const auto index = static_cast<std::size_t>(value);
    return index < names.size() ? names[index] : "unknown";
}

[[nodiscard]] ControlSnapshot audition_registration() noexcept {
    ControlSnapshot controls;
    controls.drawbars[0][1] = {8, 8, 8, 0, 0, 0, 0, 0, 0};
    controls.drawbars[1][1] = {0, 0, 8, 0, 0, 0, 0, 0, 0};
    controls.pedal_drawbars = {8, 0};
    return controls;
}

struct SdlLifetime {
    ~SdlLifetime() { SDL_Quit(); }
};
struct WindowDeleter {
    void operator()(SDL_Window* window) const noexcept { SDL_DestroyWindow(window); }
};
struct RendererDeleter {
    void operator()(SDL_Renderer* renderer) const noexcept { SDL_DestroyRenderer(renderer); }
};

// UTF-8 remains UTF-8; arbitrary invalid POSIX filename bytes are escaped so
// diagnostics still constitute valid JSON. Windows arguments were validated.
void json_string(std::ostream& output, std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    output.put('"');
    for (std::size_t index = 0; index < value.size(); ++index) {
        const auto byte = static_cast<unsigned char>(value[index]);
        if (byte == '"' || byte == '\\') { output.put('\\'); output.put(value[index]); }
        else if (byte < 0x20U) {
            output << "\\u00" << hex[byte >> 4U] << hex[byte & 0x0FU];
        } else if (byte < 0x80U) output.put(value[index]);
        else {
            const std::size_t length = byte >= 0xF0U && byte <= 0xF4U ? 4U :
                byte >= 0xE0U && byte <= 0xEFU ? 3U : byte >= 0xC2U && byte <= 0xDFU ? 2U : 0U;
            bool valid = length != 0 && length <= value.size() - index;
            std::uint32_t codepoint = length == 4 ? byte & 0x07U : length == 3 ? byte & 0x0FU : byte & 0x1FU;
            for (std::size_t next = 1; valid && next < length; ++next) {
                const auto continuation = static_cast<unsigned char>(value[index + next]);
                valid = (continuation & 0xC0U) == 0x80U;
                codepoint = (codepoint << 6U) | (continuation & 0x3FU);
            }
            valid = valid && codepoint <= 0x10FFFFU && !(codepoint >= 0xD800U && codepoint <= 0xDFFFU) &&
                (length != 3 || codepoint >= 0x800U) && (length != 4 || codepoint >= 0x10000U);
            if (valid) {
                output.write(value.data() + index, static_cast<std::streamsize>(length));
                index += length - 1;
            } else output << "\\u00" << hex[byte >> 4U] << hex[byte & 0x0FU];
        }
    }
    output.put('"');
}

void write_controls_json(std::ostream& output, const ControlSnapshot& controls) {
    output << "{\"manual_drawbars\":[";
    for (std::size_t manual = 0; manual < kManualCount; ++manual) {
        if (manual != 0) output << ',';
        output << '[';
        for (std::size_t bank = 0; bank < kDrawbarBankCount; ++bank) {
            if (bank != 0) output << ',';
            output << '[';
            for (std::size_t drawbar = 0; drawbar < kDrawbarCount; ++drawbar) {
                if (drawbar != 0) output << ',';
                output << static_cast<unsigned int>(controls.drawbars[manual][bank][drawbar]);
            }
            output << ']';
        }
        output << ']';
    }
    output << "],\"selected_banks\":[" << static_cast<unsigned int>(controls.selected_banks[0]) << ','
           << static_cast<unsigned int>(controls.selected_banks[1]) << "],\"fixed_registrations\":["
           << static_cast<unsigned int>(controls.fixed_registrations[0]) << ','
           << static_cast<unsigned int>(controls.fixed_registrations[1]) << "],\"preset_selections\":[";
    for (std::size_t manual = 0; manual < kManualCount; ++manual) {
        if (manual != 0) output << ',';
        PresetSelection selection{};
        if (control_preset_selection(controls, static_cast<Manual>(manual), selection)) {
            output << static_cast<unsigned int>(selection);
        } else output << "null"; // Invalid copied controls must not masquerade as Cancel.
    }
    output << "],\"route_enabled\":["
           << controls.route_enabled[0] << ',' << controls.route_enabled[1] << "],\"expression\":"
           << controls.expression << ",\"pedal_drawbars\":[" << static_cast<unsigned int>(controls.pedal_drawbars[0])
           << ',' << static_cast<unsigned int>(controls.pedal_drawbars[1]) << "],\"percussion\":{\"enabled\":"
           << controls.percussion.enabled << ",\"harmonic\":" << static_cast<unsigned int>(controls.percussion.harmonic)
           << ",\"volume\":" << static_cast<unsigned int>(controls.percussion.volume)
           << ",\"decay\":" << static_cast<unsigned int>(controls.percussion.decay) << "}}";
}

template <typename Value, std::size_t Size>
void cycle_value(Value& current, const std::array<Value, Size>& choices, int direction) noexcept {
    const auto found = std::find(choices.begin(), choices.end(), current);
    std::size_t index = found == choices.end() ? 0 : static_cast<std::size_t>(found - choices.begin());
    index = direction < 0 ? (index + Size - 1) % Size : (index + 1) % Size;
    current = choices[index];
}

class Application {
public:
    Application(Options options, RuntimeProfile profile)
        : options_(std::move(options)), profile_(std::move(profile)), config_(options_.audio),
          intended_controls_(audition_registration()) {}

    ~Application() {
        // The callback must return before Session, graphics, and finally SDL die.
        midi_input_.end_epoch();
        midi_.device.close();
        close_audio();
        if (SDL_IsTextInputActive() == SDL_TRUE) SDL_StopTextInput();
        release_capture();
    }

    [[nodiscard]] bool initialize() {
        // Admit both complete scripts before selecting a state directory or
        // opening any output. Parsing and all file access stay off audio.
        std::optional<ScriptedInputPlan> replay_plan;
        if (!options_.input_script.empty()) {
            replay_plan.emplace();
            std::string error;
            if (!load_scripted_input(options_.input_script, *replay_plan, error)) {
                fail("Cannot load input script: " + error); return false;
            }
        }
        if (midi_replay_requested()) {
            std::string error;
            if (!load_midi_replay(options_.midi_script, midi_replay_.plan, error)) {
                fail("Cannot load MIDI script: " + error); return false;
            }
            if (replay_plan && replay_plan->duration_ms != midi_replay_.plan.duration_ms) {
                fail("Paired --input-script and --midi-script durations must be equal"); return false;
            }
            for (std::size_t index = 0; index < midi_replay_.plan.event_count; ++index) {
                if (midi_replay_.plan.events[index].kind == MidiReplayKind::Bytes) {
                    ++midi_replay_.scheduled_packets;
                }
            }
        }
        if (replay_requested()) replay_observations_.reserve(replay_observation_capacity());
        if (!options_.input_script.empty()) replay_ui_observations_.reserve(kReplayObservationCapacity);
        presentation_observations_.reserve(kPresentationObservationCapacity);
        if (!options_.diagnostics.empty()) library_observations_.reserve(kLibraryObservationCapacity);
        if (!ui_.set_workspace(options_.workspace) || !ui_.set_presentation(options_.presentation)) {
            fail("Cannot initialize instrument presentation"); return false;
        }
        window_.reset(SDL_CreateWindow("B-3 Workshop | Nominal dry organ", SDL_WINDOWPOS_CENTERED,
            SDL_WINDOWPOS_CENTERED, options_.width, options_.height,
            SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI));
        if (!window_) { fail(std::string("Cannot create instrument window: ") + SDL_GetError()); return false; }
        SDL_SetWindowMinimumSize(window_.get(), 960, 700);
        SDL_SetWindowMaximumSize(window_.get(), 8192, 8192);
        renderer_.reset(SDL_CreateRenderer(window_.get(), -1, SDL_RENDERER_ACCELERATED));
        if (!renderer_) renderer_.reset(SDL_CreateRenderer(window_.get(), -1, SDL_RENDERER_SOFTWARE));
        if (!renderer_) { fail(std::string("Cannot create instrument renderer: ") + SDL_GetError()); return false; }
        SDL_RendererInfo renderer_info{};
        if (SDL_GetRendererInfo(renderer_.get(), &renderer_info) != 0) {
            fail(std::string("Cannot inspect renderer: ") + SDL_GetError()); return false;
        }
        renderer_name_ = renderer_info.name != nullptr ? renderer_info.name : "unknown";
        if (const char* driver = SDL_GetCurrentVideoDriver()) video_driver_ = driver;
        drawing_ = std::make_unique<Drawing>(renderer_.get());
        std::string error;
        if (!drawing_->initialize(error)) { fail("Cannot initialize instrument text: " + error); return false; }
        if (!resize()) return false;
        choose_state_path();
        choose_library_path();
        if (!output_paths_distinct()) return false;
        if (replay_plan && !replay_.initialize(*replay_plan, window_.get(), error)) {
            fail("Cannot initialize input script: " + error); return false;
        }
        load_startup_state();
        const bool opened = open_audio(config_);
        (void)opened; // A visible No Audio window remains usable for device selection.
        observe();
        midi_routing_ = options_.midi_routing;
        selected_midi_routing_ = midi_routing_;
        midi_expression_ = options_.midi_expression;
        selected_midi_expression_ = midi_expression_;
        midi_requested_port_ = options_.midi_port;
        midi_native_requested_ = !options_.midi_port.empty();
        if (midi_replay_requested()) {
            midi_status_ = "Synthetic replay is disconnected; waiting for an explicit script connect event.";
        } else if (!MidiDevice::backend_available()) midi_status_ = "MIDI backend unavailable in this build.";
        if (!options_.midi_port.empty()) {
            const bool connected = request_midi(options_.midi_port, midi_routing_, midi_expression_);
            midi_startup_failed_ = !connected;
        }
        return true;
    }

    [[nodiscard]] int run() {
        const std::uint64_t started = SDL_GetTicks64();
        replay_started_ = started;
        const auto dispatch_event = [this](const SDL_Event& event) {
            const auto workspace = ui_.view().workspace;
            const auto presentation = ui_.view().presentation;
            const auto overlay = overlay_;
            handle_event(event);
            return !options_.input_script.empty() &&
                (workspace != ui_.view().workspace ||
                 presentation != ui_.view().presentation || overlay != overlay_);
        };
        while (running_) {
            if (!pump_replay(SDL_GetTicks64() - started)) break;
            // Gather native input once per main-loop turn. Marker handlers append
            // due prefixes only after the current semantic view has been painted.
            // A scripted semantic transition ends this drain so the ordinary
            // paint runs before another queued event can replace that view.
            SDL_PumpEvents();
            SDL_Event event{};
            if (SDL_WaitEventTimeout(&event, 12) != 0) {
                bool semantic_transition = dispatch_event(event);
                for (std::size_t count = 1; count < 256 && running_ && !semantic_transition; ++count) {
                    const int received = SDL_PeepEvents(&event, 1, SDL_GETEVENT,
                        SDL_FIRSTEVENT, SDL_LASTEVENT);
                    if (received < 0) {
                        fail(std::string("Cannot drain instrument events: ") + SDL_GetError());
                        fatal_failure_ = true;
                        running_ = false;
                        break;
                    }
                    if (received == 0) break;
                    semantic_transition = dispatch_event(event);
                }
            }
            observe();
            monitor_audio();
            poll_midi_discovery();
            if (running_) {
                pump_midi_replay(SDL_GetTicks64() - started);
                process_midi();
            }
            complete_save();
            complete_named_save();
            check_capture();
            const auto elapsed = SDL_GetTicks64() - started;
            if (options_.smoke_ms != 0) advance_smoke(elapsed);
            if (replay_requested()) {
                record_replay_observation(elapsed);
                const bool ui_finished = options_.input_script.empty() || replay_.completed(elapsed);
                const bool midi_finished = !midi_replay_requested() ||
                    (elapsed >= midi_replay_.plan.duration_ms &&
                     midi_replay_.cursor == midi_replay_.plan.event_count &&
                     midi_.inbox->pending() == 0 && !pending_midi_open_ && !midi_retirement_waiting_);
                if (running_ && ui_finished && midi_finished && replay_acknowledged()) {
                    replay_completed_ = !options_.input_script.empty();
                    midi_replay_.completed = midi_replay_requested();
                    running_ = false;
                } else if (running_ && elapsed >= replay_duration_ms() + kReplayDrainMilliseconds) {
                    fail(midi_replay_requested() ?
                        "MIDI replay could not finish delivery and acknowledgment within its bounded drain interval" :
                        "Input replay could not finish delivery and acknowledgment within its bounded drain interval");
                    fatal_failure_ = true;
                    running_ = false;
                }
            }
            if (!render_frame(elapsed)) { fatal_failure_ = true; running_ = false; }
            if (options_.smoke_ms != 0 && elapsed >= options_.smoke_ms) {
                smoke_completed_ = true;
                running_ = false;
            }
        }
        // Retain script results before ordinary close cleanup can release held
        // keys or resolve additional commands. A held final script state is legal.
        presentation_before_shutdown_ = last_painted_;
        library_before_shutdown_ = library_state_json();
        replay_before_shutdown_ = snapshot_;
        replay_desired_controls_ = ui_.view().controls;
        replay_snapshot_available_ = snapshot_available_;
        replay_controls_pending_ = ui_.view().controls_pending;
        replay_save_pending_ = pending_save_.has_value();
        replay_last_submitted_sequence_ = last_submitted_sequence_;
        replay_final_acknowledged_ = replay_acknowledged();
        replay_finalized_ = true;
        midi_before_shutdown_ = midi_.device.info();
        midi_active_before_shutdown_ = midi_input_.active();
        if (midi_input_.active()) midi_expression_before_shutdown_ = midi_input_.expression_calibration();
        midi_replay_.connected_before_shutdown = midi_replay_.connected;
        midi_replay_.faulted_before_shutdown = midi_replay_.faulted;
        midi_replay_.pending_packets_before_shutdown = midi_.inbox->pending();
        midi_replay_.pending_connect_before_shutdown = pending_midi_open_.has_value();
        midi_replay_.release_pending_before_shutdown = midi_retirement_waiting_;
        retire_midi("MIDI input closed for application shutdown.");
        // Off always traverses the normal UiModel path, even after a smoke error.
        if (smoke_on_sent_ && !smoke_off_sent_) {
            const bool released = dispatch([&] { return ui_.key({UiKey::A, false}); });
            (void)released;
        }
        const bool released = dispatch([&] { return ui_.release_ui(UiReleaseReason::WindowClosing); });
        (void)released;
        audio_before_close_ = audio_.info();
        if (audio_before_close_.driver.empty()) {
            if (const char* driver = SDL_GetCurrentAudioDriver()) audio_before_close_.driver = driver;
        }
        close_audio();
        // Native enumeration can outlast a short modal/replay. The event loop
        // and audio have finished before joining; preserve any late failure in
        // diagnostics instead of hiding it when a modal was closed.
        midi_discovery_pending_before_shutdown_ = midi_discovery_.pending();
        midi_discovery_requested_ = false;
        MidiDiscoveryResult discovery_result;
        if (midi_discovery_.finish(discovery_result)) accept_midi_discovery(std::move(discovery_result));
        observe();
        final_diagnostics_ = audio_.diagnostics(); // Joined: stable copied counters.
        copy_midi_diagnostics(); // Quarantine, if any, remains explicitly nonquiescent.
        release_capture();
        if (!options_.screenshot.empty() && !screenshot_written_) {
            fail("The requested screenshot was not written");
            fatal_failure_ = true;
        }
        smoke_passed_ = options_.smoke_ms != 0 && smoke_completed_ && smoke_on_sent_ && smoke_off_sent_ &&
            smoke_held_observed_ && smoke_release_observed_ && render_count_ != 0 &&
            (options_.screenshot.empty() || screenshot_while_held_) &&
            audio_before_close_.open && audio_before_close_.running &&
            final_diagnostics_.callback_count != 0 && final_diagnostics_.rendered_frames != 0 &&
            final_diagnostics_.render_failures == 0 && final_diagnostics_.format_failures == 0 &&
            final_diagnostics_.nonfinite_failures == 0 && final_diagnostics_.overrange_failures == 0 &&
            snapshot_available_ && snapshot_.fault_flags == 0 && !any_held(snapshot_) && !fatal_failure_ &&
            !midi_startup_failed_ && !midi_shutdown_failed_;
        if (options_.smoke_ms != 0 && !smoke_passed_) fail("Native smoke failed; inspect the copied diagnostics");
        if (replay_requested()) {
            const bool healthy_replay = replay_final_acknowledged_ && !replay_.failed() &&
                !replay_observations_truncated_ && !replay_observations_.empty() &&
                audio_before_close_.open && audio_before_close_.running &&
                final_diagnostics_.callback_count != 0 && final_diagnostics_.rendered_frames != 0 &&
                final_diagnostics_.render_failures == 0 && final_diagnostics_.format_failures == 0 &&
                final_diagnostics_.nonfinite_failures == 0 && final_diagnostics_.overrange_failures == 0 &&
                snapshot_available_ && snapshot_.fault_flags == 0 && !any_held(snapshot_) &&
                error_count_ == 0 && !fatal_failure_ && !midi_startup_failed_ && !midi_shutdown_failed_;
            replay_passed_ = !options_.input_script.empty() && replay_completed_ && healthy_replay;
            midi_replay_.passed = midi_replay_requested() && midi_replay_.completed && healthy_replay;
            if ((!options_.input_script.empty() && !replay_passed_) ||
                (midi_replay_requested() && !midi_replay_.passed)) {
                fail(midi_replay_requested() ?
                    "Native MIDI replay failed or was interrupted; inspect the copied diagnostics" :
                    "Native input replay failed or was interrupted; inspect the copied diagnostics");
            }
        }
        if (!write_diagnostics()) fatal_failure_ = true;
        if (options_.smoke_ms != 0) {
            std::cout << "Native SDL smoke " << (smoke_passed_ && !fatal_failure_ ? "passed" : "failed")
                      << ": callbacks=" << final_diagnostics_.callback_count
                      << ", frames=" << final_diagnostics_.rendered_frames << ", images=" << render_count_
                      << ", driver=" << audio_before_close_.driver << '\n';
        }
        return fatal_failure_ || midi_startup_failed_ || midi_shutdown_failed_ ||
            (options_.smoke_ms != 0 && !smoke_passed_) ||
            (!options_.input_script.empty() && !replay_passed_) ||
            (midi_replay_requested() && !midi_replay_.passed) ? 1 : 0;
    }

    [[nodiscard]] bool write_diagnostics() const {
        if (options_.diagnostics.empty()) return true;
        std::ofstream output(options_.diagnostics, std::ios::binary | std::ios::trunc);
        if (!output) { std::cerr << "hammond_standalone: Cannot open diagnostics output\n"; return false; }
        output.imbue(std::locale::classic());
        output << std::boolalpha << std::setprecision(17);
        SDL_version linked{};
        SDL_GetVersion(&linked);
        output << "{\n  \"schema_version\":3,\n  \"application\":\"hammond_standalone\",\n  \"profile\":{\"id\":";
        json_string(output, profile_.profile_id.data());
        output << ",\"authoring_sha256\":"; json_string(output, profile_.authoring_sha256.data());
        output << "},\n  \"runtime\":{\"video_driver\":"; json_string(output, video_driver_);
        output << ",\"renderer\":"; json_string(output, renderer_name_);
        output << ",\"sdl_version\":\"" << static_cast<unsigned int>(linked.major) << '.'
               << static_cast<unsigned int>(linked.minor) << '.' << static_cast<unsigned int>(linked.patch)
               << "\",\"window_width\":" << window_width_ << ",\"window_height\":" << window_height_
               << ",\"drawable_width\":" << drawable_width_ << ",\"drawable_height\":" << drawable_height_
               << ",\"rendered_images\":" << render_count_ << ",\"screenshot_written\":" << screenshot_written_
               << ",\"screenshot_while_held\":" << screenshot_while_held_ << "},\n  \"audio\":{\"driver\":";
        json_string(output, audio_before_close_.driver);
        output << ",\"device_name\":"; json_string(output, audio_before_close_.device_name);
        output << ",\"requested_device\":"; json_string(output, config_.device_name);
        output << ",\"requested_sample_rate\":" << config_.sample_rate
               << ",\"requested_buffer_frames\":" << config_.buffer_frames
               << ",\"sample_rate\":" << audio_before_close_.sample_rate
               << ",\"buffer_frames\":" << audio_before_close_.buffer_frames
               << ",\"channels\":" << static_cast<unsigned int>(audio_before_close_.channels)
               << ",\"sample_format\":" << audio_before_close_.sample_format
               << ",\"native_float32_format\":" << AUDIO_F32SYS
               << ",\"buffer_bytes\":" << audio_before_close_.buffer_bytes
               << ",\"open_before_shutdown\":" << audio_before_close_.open
               << ",\"running_before_shutdown\":" << audio_before_close_.running
               << ",\"callback_count\":" << final_diagnostics_.callback_count
               << ",\"rendered_frames\":" << final_diagnostics_.rendered_frames
               << ",\"render_failures\":" << final_diagnostics_.render_failures
               << ",\"format_failures\":" << final_diagnostics_.format_failures
               << ",\"overrange_failures\":" << final_diagnostics_.overrange_failures
               << ",\"overrange_samples\":" << final_diagnostics_.overrange_samples
               << ",\"nonfinite_failures\":" << final_diagnostics_.nonfinite_failures
               << ",\"nonfinite_samples\":" << final_diagnostics_.nonfinite_samples
               << ",\"last_render_status\":";
        json_string(output, status_name(final_diagnostics_.last_render_status));
        output << ",\"last_lifecycle_status\":";
        json_string(output, status_name(final_diagnostics_.last_lifecycle_status));
        output << "},\n  \"midi\":";
        write_midi_json(output);
        output << ",\n  \"presentation\":";
        write_presentation_json(output);
        output << ",\n  \"library\":";
        write_library_json(output);
        output << ",\n  \"session\":{\"snapshot_available\":" << snapshot_available_
               << ",\"prepared\":" << snapshot_.prepared << ",\"running_after_shutdown\":" << snapshot_.running
               << ",\"sample_rate\":" << snapshot_.sample_rate << ",\"frame_clock\":" << snapshot_.frame_clock
               << ",\"publication_revision\":" << snapshot_.publication_revision
               << ",\"resolved_sequence\":" << snapshot_.resolved_sequence
               << ",\"last_applied_sequence\":" << snapshot_.last_applied_sequence
               << ",\"recovery_count\":" << snapshot_.recovery_count
               << ",\"queue_overflows\":" << snapshot_.queue_overflows
               << ",\"rejected_commands\":" << snapshot_.rejected_commands
               << ",\"discarded_commands\":" << snapshot_.discarded_commands
               << ",\"fault_flags\":" << snapshot_.fault_flags
               << ",\"held_after_shutdown\":" << any_held(snapshot_)
               << ",\"maximum_observed_peak\":" << maximum_observed_peak_ << "},\n  \"controls\":";
        write_controls_json(output, snapshot_.controls);
        output << ",\n  \"smoke\":{\"requested\":" << (options_.smoke_ms != 0)
               << ",\"duration_ms\":" << options_.smoke_ms << ",\"completed\":" << smoke_completed_
               << ",\"note_on_sent\":" << smoke_on_sent_ << ",\"note_off_sent\":" << smoke_off_sent_
               << ",\"held_observed\":" << smoke_held_observed_ << ",\"release_observed\":" << smoke_release_observed_
               << ",\"passed\":" << smoke_passed_ << '}';
        if (!options_.input_script.empty()) write_replay_json(output);
        if (midi_replay_requested()) write_midi_replay_json(output);
        output << ",\n  \"state_path\":";
        json_string(output, cli::path_text(options_.state));
        output << ",\n  \"status\":"; json_string(output, status_);
        output << ",\n  \"errors\":{\"count\":" << error_count_ << ",\"last\":";
        json_string(output, last_error_);
        output << "}\n}\n";
        output.flush();
        if (!output) { std::cerr << "hammond_standalone: Cannot write complete diagnostics\n"; return false; }
        output.close();
        return static_cast<bool>(output);
    }

private:
    enum class IntendedOrigin { Startup, Restart, StoppedLoad };
    enum class CaptureOwner { None, Instrument, Browser };
    struct LibraryDiagnosticObservation {
        std::uint64_t elapsed_ms{};
        std::string state;
    };

    struct MidiRequest {
        std::string port;
        MidiRouting routing;
        MidiExpressionCalibration calibration;
        bool synthetic{false};
        bool operator==(const MidiRequest&) const noexcept = default;
    };

    // These are main-thread adapter settings, never saved musical controls.
    // The decoder accessor retains its last epoch after retirement, so only
    // copy it into active while the epoch is actually active.
    struct MidiCalibrationObservation {
        MidiExpressionCalibration configured;
        MidiExpressionCalibration selected;
        std::optional<MidiExpressionCalibration> active;
        std::optional<MidiRequest> pending;
        bool release_pending{false};
        bool operator==(const MidiCalibrationObservation&) const noexcept = default;
    };

    // Main-thread synthetic producer state. MidiDevice remains unopened; its
    // native diagnostics must never inherit this source's connection state.
    struct MidiReplayState {
        MidiReplayPlan plan{};
        std::size_t cursor{0};
        std::size_t maximum_events_per_turn{0};
        std::size_t pending_packets_before_shutdown{0};
        std::uint64_t scheduled_packets{0};
        std::uint64_t offered_packets{0};
        std::uint64_t accepted_packets{0};
        std::uint64_t ignored_while_closed{0};
        std::uint64_t rejected_packets{0};
        std::uint64_t connect_events{0};
        std::uint64_t connections_started{0};
        std::uint64_t disconnect_events{0};
        std::uint64_t intentional_backend_faults{0};
        std::uint64_t intentional_overflow_faults{0};
        std::uint64_t faults_while_closed{0};
        std::uint64_t connect_barriers{0};
        std::uint64_t barrier_wait_turns{0};
        std::uint64_t cancelled_connects{0};
        std::uint64_t budget_exhaustions{0};
        std::uint64_t last_arrival_ns{0};
        bool connected{false};
        bool faulted{false};
        bool connected_before_shutdown{false};
        bool faulted_before_shutdown{false};
        bool pending_connect_before_shutdown{false};
        bool release_pending_before_shutdown{false};
        bool completed{false};
        bool passed{false};
    };

    struct ReplayObservation {
        SessionSnapshot snapshot;
        std::uint64_t elapsed_ms;
        std::uint64_t last_submitted_sequence;
        MidiCalibrationObservation midi_expression;
        ViewOverlay overlay;
        std::size_t modal_focus;
        std::uint64_t error_count;
    };

    // Event-time UI transitions do not depend on an audio snapshot being ready.
    // These are neither musical acknowledgments nor evidence of painted frames.
    struct ReplayUiObservation {
        std::uint64_t elapsed_ms;
        ViewOverlay overlay;
        std::size_t modal_focus;
    };

    struct PointerCaptureCounters {
        std::uint64_t attempts{0};
        std::uint64_t successes{0};
        std::uint64_t losses{0};
        std::uint64_t release_calls{0};
        bool operator==(const PointerCaptureCounters&) const noexcept = default;
    };

    // Values from a successfully flushed frame, never a later shutdown read.
    // Keep presentation observations separate from musical replay snapshots.
    struct PresentationObservation {
        std::uint64_t elapsed_ms{0};
        std::uint64_t rendered_image{0};
        UiWorkspace workspace{UiWorkspace::Play};
        UiPresentation presentation{UiPresentation::Dimensional};
        ViewOverlay overlay{ViewOverlay::None};
        int window_width{0};
        int window_height{0};
        InspectionRuntimeInfo runtime{};
        InspectionSnapshotState snapshot_state{InspectionSnapshotState::Unavailable};
        bool controls_pending{false};
        std::uint64_t frame_clock{0};
        std::uint64_t publication_revision{0};
        std::array<std::size_t, 3> held_targets{}; // Applied Upper, Lower and Pedals.
        bool sdl_captured{false};
        bool ui_captured{false};
        PointerCaptureCounters pointer_capture{};
        MidiCalibrationObservation midi_expression{};
        std::size_t modal_focus{0};
    };

    [[nodiscard]] MidiCalibrationObservation midi_calibration_observation() const {
        return {midi_expression_, selected_midi_expression_,
            midi_input_.active() ? std::optional{midi_input_.expression_calibration()} : std::nullopt,
            pending_midi_open_, midi_retirement_waiting_};
    }

    static void write_midi_calibration(std::ostream& output, const MidiExpressionCalibration& calibration) {
        output << "{\"minimum\":" << static_cast<unsigned int>(calibration.minimum)
               << ",\"maximum\":" << static_cast<unsigned int>(calibration.maximum)
               << ",\"inverted\":" << calibration.inverted << '}';
    }

    static void write_midi_calibration(std::ostream& output,
                                       const std::optional<MidiExpressionCalibration>& calibration) {
        if (calibration) write_midi_calibration(output, *calibration);
        else output << "null";
    }

    // Object members are shared by final diagnostics and retained observations.
    static void write_midi_calibration_members(std::ostream& output,
                                               const MidiCalibrationObservation& observation) {
        output << "\"model\":"; json_string(output, kMidiExpressionCalibrationModelId);
        output << ",\"configured\":"; write_midi_calibration(output, observation.configured);
        output << ",\"selected\":"; write_midi_calibration(output, observation.selected);
        output << ",\"selected_valid\":" << valid_midi_expression_calibration(observation.selected);
        output << ",\"active\":"; write_midi_calibration(output, observation.active);
        output << ",\"reconnect_pending\":" << observation.pending.has_value()
               << ",\"release_pending\":" << observation.release_pending << ",\"pending\":";
        if (observation.pending) {
            const auto& request = *observation.pending;
            output << "{\"port\":"; json_string(output, request.port);
            output << ",\"synthetic\":" << request.synthetic
                   << ",\"channels\":{\"upper\":" << static_cast<unsigned int>(request.routing.upper_channel)
                   << ",\"lower\":" << static_cast<unsigned int>(request.routing.lower_channel)
                   << ",\"pedals\":" << static_cast<unsigned int>(request.routing.pedal_channel)
                   << "},\"calibration\":";
            write_midi_calibration(output, request.calibration);
            output << '}';
        } else output << "null";
    }

    static void write_presentation_observation(std::ostream& output,
                                               const PresentationObservation& observation) {
        output << "{\"elapsed_ms\":" << observation.elapsed_ms
               << ",\"rendered_image\":" << observation.rendered_image << ",\"workspace\":";
        json_string(output, workspace_name(observation.workspace));
        output << ",\"presentation\":";
        json_string(output, presentation_name(observation.presentation));
        output << ",\"overlay\":"; json_string(output, overlay_name(observation.overlay));
        output << ",\"window_width\":" << observation.window_width
               << ",\"window_height\":" << observation.window_height
               << ",\"inspection\":{\"snapshot_available\":" << observation.runtime.snapshot_available
               << ",\"snapshot_read_succeeded\":" << observation.runtime.snapshot_read_succeeded
               << ",\"snapshot_state\":";
        json_string(output, inspection_state_name(observation.snapshot_state));
        output << ",\"controls_pending\":" << observation.controls_pending
               << ",\"frame_clock\":" << observation.frame_clock
               << ",\"publication_revision\":" << observation.publication_revision
               << "},\"held_targets\":{\"upper\":" << observation.held_targets[0]
               << ",\"lower\":" << observation.held_targets[1]
               << ",\"pedals\":" << observation.held_targets[2]
               << "},\"pointer_capture\":{\"sdl_captured\":" << observation.sdl_captured
               << ",\"ui_captured\":" << observation.ui_captured
               << ",\"attempts\":" << observation.pointer_capture.attempts
               << ",\"successes\":" << observation.pointer_capture.successes
               << ",\"losses\":" << observation.pointer_capture.losses
               << ",\"release_calls\":" << observation.pointer_capture.release_calls
               << "},\"modal_focus\":" << observation.modal_focus << ",\"expression_calibration\":{";
        write_midi_calibration_members(output, observation.midi_expression);
        output << "}}";
    }

    static void write_presentation_observation(std::ostream& output,
                                               const std::optional<PresentationObservation>& observation) {
        if (observation) write_presentation_observation(output, *observation);
        else output << "null";
    }

    void write_presentation_json(std::ostream& output) const {
        output << "{\"initial_workspace\":"; json_string(output, workspace_name(options_.workspace));
        output << ",\"initial_presentation\":"; json_string(output, presentation_name(options_.presentation));
        output << ",\"observation_capacity\":" << kPresentationObservationCapacity
               << ",\"observations_truncated\":" << presentation_observations_truncated_
               << ",\"last_painted\":";
        write_presentation_observation(output, last_painted_);
        output << ",\"screenshot\":"; write_presentation_observation(output, screenshot_presentation_);
        output << ",\"before_shutdown\":"; write_presentation_observation(output, presentation_before_shutdown_);
        output << ",\"observations\":[";
        for (std::size_t index = 0; index < presentation_observations_.size(); ++index) {
            if (index != 0) output << ',';
            write_presentation_observation(output, presentation_observations_[index]);
        }
        output << "]}";
    }

    void record_painted_presentation(std::uint64_t elapsed, const InspectionDocument& inspection) {
        const auto& view = ui_.view();
        const PresentationObservation observation{elapsed, render_count_, view.workspace, view.presentation,
            overlay_, window_width_, window_height_, {snapshot_available_, snapshot_read_succeeded_},
            inspection.snapshot_state, inspection.controls_pending, inspection.frame_clock,
            inspection.publication_revision,
            {static_cast<std::size_t>(std::count(view.applied.held_keys[0].begin(), view.applied.held_keys[0].end(), true)),
             static_cast<std::size_t>(std::count(view.applied.held_keys[1].begin(), view.applied.held_keys[1].end(), true)),
             static_cast<std::size_t>(std::count(view.applied.held_pedals.begin(), view.applied.held_pedals.end(), true))},
            captured_, view.pointer_captured, pointer_capture_, midi_calibration_observation(), modal_focus_};
        last_painted_ = observation;
        // Retain the first painted frame and visible-state transitions. The
        // latest frame and capture are always exact even if this history fills.
        if (!presentation_observations_.empty()) {
            const auto& previous = presentation_observations_.back();
            if (previous.workspace == observation.workspace && previous.presentation == observation.presentation &&
                previous.overlay == observation.overlay && previous.window_width == observation.window_width &&
                previous.window_height == observation.window_height &&
                previous.runtime.snapshot_available == observation.runtime.snapshot_available &&
                previous.runtime.snapshot_read_succeeded == observation.runtime.snapshot_read_succeeded &&
                previous.snapshot_state == observation.snapshot_state &&
                previous.controls_pending == observation.controls_pending &&
                previous.held_targets == observation.held_targets &&
                previous.sdl_captured == observation.sdl_captured &&
                previous.ui_captured == observation.ui_captured &&
                previous.pointer_capture == observation.pointer_capture &&
                previous.midi_expression == observation.midi_expression &&
                previous.modal_focus == observation.modal_focus) return;
        }
        if (presentation_observations_.size() == kPresentationObservationCapacity) {
            presentation_observations_truncated_ = true;
            return;
        }
        presentation_observations_.push_back(observation);
    }

    [[nodiscard]] bool midi_replay_requested() const noexcept {
        return !options_.midi_script.empty();
    }

    [[nodiscard]] bool replay_requested() const noexcept {
        return !options_.input_script.empty() || midi_replay_requested();
    }

    [[nodiscard]] std::uint32_t replay_duration_ms() const noexcept {
        return midi_replay_requested() ? midi_replay_.plan.duration_ms : replay_.duration_ms();
    }

    [[nodiscard]] std::size_t replay_observation_capacity() const noexcept {
        return midi_replay_requested() ? kMidiReplayObservationCapacity : kReplayObservationCapacity;
    }

    void write_midi_json(std::ostream& output) const {
        output << "{\"source\":";
        json_string(output, midi_replay_requested() ? "synthetic-replay" :
            (midi_native_requested_ ? "native" : "none"));
        output << ",\"backend_available\":" << MidiDevice::backend_available() << ",\"backend\":";
        json_string(output, MidiDevice::backend_name());
        output << ",\"requested_port\":"; json_string(output, midi_requested_port_);
        output << ",\"port_name\":"; json_string(output, midi_final_info_.port_name);
        output << ",\"opened_port_index\":" << midi_final_info_.opened_port_index
               << ",\"generation\":" << midi_final_info_.generation
               << ",\"state_before_shutdown\":";
        json_string(output, midi_state_name(midi_before_shutdown_.state));
        output << ",\"state_after_shutdown\":"; json_string(output, midi_state_name(midi_final_info_.state));
        output << ",\"active_before_shutdown\":" << midi_active_before_shutdown_
               << ",\"active_after_shutdown\":" << midi_input_.active()
               << ",\"quiescent_after_shutdown\":" << midi_final_quiescent_
               << ",\"diagnostics_stable_after_shutdown\":" << midi_final_quiescent_
               << ",\"shutdown_failed\":" << midi_shutdown_failed_
               << ",\"startup_failed\":" << midi_startup_failed_
               << ",\"channels\":{\"upper\":" << static_cast<unsigned int>(midi_routing_.upper_channel)
               << ",\"lower\":" << static_cast<unsigned int>(midi_routing_.lower_channel)
               << ",\"pedals\":" << static_cast<unsigned int>(midi_routing_.pedal_channel)
               << "},\"expression_calibration\":{";
        write_midi_calibration_members(output, midi_calibration_observation());
        output << ",\"pre_shutdown_active\":";
        write_midi_calibration(output, midi_expression_before_shutdown_);
        output << "},\"drain_budget\":" << kMidiDrainBudget
               << ",\"maximum_drained_per_turn\":" << midi_maximum_drain_
               << ",\"timing_policy\":\"arrival_order_next_callback_boundary\""
               << ",\"arrival_time_unit\":\"steady_clock_nanoseconds\""
               << ",\"arrival_time_source\":";
        json_string(output, midi_replay_requested() ? "synthetic_main_thread_receipt" :
            (midi_native_requested_ ? "native_callback_receipt" : "none"));
        output << ",\"arrival_time_is_sample_time\":false"
               << ",\"retirements\":" << midi_retirements_
               << ",\"fault_retirements\":" << midi_fault_retirements_
               << ",\"session_recoveries_observed\":" << midi_session_recoveries_
               << ",\"open_failures\":" << midi_open_failures_
               << ",\"submit_failures\":" << midi_submit_failures_
               << ",\"release_batches\":" << midi_release_batches_
               << ",\"release_commands_accepted\":" << midi_release_commands_
               << ",\"release_sequence\":" << midi_release_sequence_
               << ",\"release_pending\":" << midi_retirement_waiting_
               << ",\"parameter_messages\":" << midi_parameter_messages_
               << ",\"retired_fault_bits\":" << midi_retired_faults_
               << ",\"last_submit_status\":";
        json_string(output, status_name(midi_last_submit_status_));
        output << ",\"status\":"; json_string(output, midi_status_);
        output << ",\"discovery\":{\"requests\":" << midi_discovery_generation_
               << ",\"started\":" << midi_discovery_started_
               << ",\"completed\":" << midi_discovery_completed_
               << ",\"discarded_results\":" << midi_discovery_discarded_
               << ",\"failures\":" << midi_discovery_failures_
               << ",\"pending_before_shutdown\":" << midi_discovery_pending_before_shutdown_
               << ",\"shutdown_join_performed\":" << midi_discovery_pending_before_shutdown_
               << ",\"pending_after_shutdown\":" << midi_discovery_.pending() << '}';
        output << ",\"device\":{\"callback_messages\":" << midi_final_device_.callback_messages
               << ",\"forwarded_messages\":" << midi_final_device_.forwarded_messages
               << ",\"filtered_messages\":" << midi_final_device_.filtered_messages
               << ",\"admission_failures\":" << midi_final_device_.admission_failures
               << ",\"backend_errors\":" << midi_final_device_.backend_errors
               << ",\"callback_contentions\":" << midi_final_device_.callback_contentions
               << ",\"disconnects\":" << midi_final_device_.disconnects
               << ",\"close_errors\":" << midi_final_device_.close_errors
               << ",\"last_arrival_ns\":" << midi_final_device_.last_arrival_ns
               << "},\"inbox\":{\"capacity\":" << kMidiInboxCapacity
               << ",\"pending_packets\":" << midi_final_pending_
               << ",\"received_packets\":" << midi_final_inbox_.received_packets
               << ",\"accepted_packets\":" << midi_final_inbox_.accepted_packets
               << ",\"invalid_size_packets\":" << midi_final_inbox_.invalid_size_packets
               << ",\"faulted_packets\":" << midi_final_inbox_.faulted_packets
               << ",\"overflow_events\":" << midi_final_inbox_.overflow_events
               << ",\"popped_packets\":" << midi_final_inbox_.popped_packets
               << ",\"discarded_packets\":" << midi_final_inbox_.discarded_packets
               << ",\"resets\":" << midi_final_inbox_.resets
               << ",\"fault_bits\":" << midi_final_inbox_.faults
               << "},\"decoder\":{\"packets\":" << midi_final_input_.packets
               << ",\"actions\":" << midi_final_input_.actions
               << ",\"unsupported\":" << midi_final_input_.unsupported
               << ",\"unmapped_channels\":" << midi_final_input_.unmapped_channels
               << ",\"out_of_range\":" << midi_final_input_.out_of_range
               << ",\"malformed\":" << midi_final_input_.malformed
               << ",\"inactive\":" << midi_final_input_.inactive
               << ",\"timestamp_regressions\":" << midi_final_input_.timestamp_regressions
               << ",\"epochs\":" << midi_final_input_.epochs << "}}";
    }

    [[nodiscard]] bool pump_replay(std::uint64_t elapsed) {
        if (options_.input_script.empty()) return true;
        std::string error;
        if (replay_.pump(elapsed, error)) return true;
        fail("Cannot deliver input script: " + error);
        fatal_failure_ = true;
        running_ = false;
        return false;
    }

    [[nodiscard]] bool replay_acknowledged() const {
        const auto operation = library_.view().operation;
        return snapshot_available_ && snapshot_.running &&
            snapshot_.resolved_sequence >= last_submitted_sequence_ &&
            snapshot_.last_applied_sequence >= last_submitted_sequence_ &&
            !pending_save_ && !ui_.view().controls_pending && !intended_controls_ &&
            (!operation || operation->phase == LibraryOperationPhase::Finished);
    }

    [[nodiscard]] bool record_replay_ui_observation(std::uint64_t elapsed) {
        if (options_.input_script.empty()) return true;
        if (!replay_ui_observations_.empty()) {
            const auto& previous = replay_ui_observations_.back();
            if (previous.overlay == overlay_ && previous.modal_focus == modal_focus_) return true;
        }
        if (replay_ui_observations_.size() == kReplayObservationCapacity) {
            if (!replay_ui_observations_truncated_) fail("Input replay UI observation capacity was exceeded");
            replay_ui_observations_truncated_ = true;
            fatal_failure_ = true;
            running_ = false;
            return false;
        }
        replay_ui_observations_.push_back({elapsed, overlay_, modal_focus_});
        return true;
    }

    void record_replay_observation(std::uint64_t elapsed) {
        // A bounded SDL drain can visit multiple controls before observe()
        // obtains the first restored snapshot. Preserve their event-time UI
        // transitions without weakening the musical acknowledgment guard.
        if (!record_replay_ui_observation(elapsed)) return;
        // Preparation publishes defaults before the queued restore. Record
        // running musical observations only after that restore is acknowledged.
        if (!snapshot_available_ || !snapshot_.running ||
            snapshot_.resolved_sequence < intended_sequence_) return;
        const auto calibration = midi_calibration_observation();
        if (!replay_observations_.empty()) {
            const auto& previous = replay_observations_.back();
            if (previous.snapshot.controls == snapshot_.controls &&
                previous.snapshot.held_keys == snapshot_.held_keys &&
                previous.snapshot.held_pedals == snapshot_.held_pedals &&
                previous.snapshot.resolved_sequence == snapshot_.resolved_sequence &&
                previous.snapshot.last_applied_sequence == snapshot_.last_applied_sequence &&
                previous.last_submitted_sequence == last_submitted_sequence_ &&
                previous.midi_expression == calibration && previous.overlay == overlay_ &&
                previous.modal_focus == modal_focus_ && previous.error_count == error_count_) return;
        }
        if (replay_observations_.size() == replay_observation_capacity()) {
            if (!replay_observations_truncated_) fail("Input replay observation capacity was exceeded");
            replay_observations_truncated_ = true;
            fatal_failure_ = true;
            running_ = false;
            return;
        }
        replay_observations_.push_back({snapshot_, elapsed, last_submitted_sequence_,
            calibration, overlay_, modal_focus_, error_count_});
    }

    static void write_replay_snapshot(std::ostream& output, const SessionSnapshot& snapshot) {
        output << "\"manual_notes\":[";
        for (std::size_t manual = 0; manual < kManualCount; ++manual) {
            if (manual != 0) output << ',';
            output << '[';
            bool first = true;
            for (std::size_t key = 0; key < kManualKeyCount; ++key) {
                if (!snapshot.held_keys[manual][key]) continue;
                if (!first) output << ',';
                first = false;
                output << key + kMinManualMidiNote;
            }
            output << ']';
        }
        output << "],\"pedal_ids\":[";
        bool first = true;
        for (std::size_t pedal = 0; pedal < kPedalCount; ++pedal) {
            if (!snapshot.held_pedals[pedal]) continue;
            if (!first) output << ',';
            first = false;
            output << pedal + 1;
        }
        output << "],\"controls\":";
        write_controls_json(output, snapshot.controls);
        output << ",\"resolved_sequence\":" << snapshot.resolved_sequence
               << ",\"last_applied_sequence\":" << snapshot.last_applied_sequence;
    }

    void write_replay_json(std::ostream& output) const {
        output << ",\n  \"replay\":{\"completed\":" << replay_completed_
               << ",\"delivered\":" << replay_.delivered() << ",\"passed\":" << replay_passed_
               << ",\"duration_ms\":" << replay_.duration_ms()
               << ",\"scheduled_events\":" << replay_.scheduled_count()
               << ",\"pushed_events\":" << replay_.pushed_count();
        write_replay_results(output);
        output << ",\"ui_observation_capacity\":" << kReplayObservationCapacity
               << ",\"ui_observations_truncated\":" << replay_ui_observations_truncated_
               << ",\"ui_observations\":[";
        for (std::size_t index = 0; index < replay_ui_observations_.size(); ++index) {
            if (index != 0) output << ',';
            const auto& observation = replay_ui_observations_[index];
            output << "{\"elapsed_ms\":" << observation.elapsed_ms << ",\"overlay\":";
            json_string(output, overlay_name(observation.overlay));
            output << ",\"modal_focus\":" << observation.modal_focus << '}';
        }
        output << ']';
        output << '}';
    }

    void write_midi_replay_json(std::ostream& output) const {
        output << ",\n  \"midi_replay\":{\"source\":\"synthetic-replay\""
               << ",\"completed\":" << midi_replay_.completed
               << ",\"delivered\":" << (midi_replay_.cursor == midi_replay_.plan.event_count)
               << ",\"passed\":" << midi_replay_.passed
               << ",\"duration_ms\":" << midi_replay_.plan.duration_ms
               << ",\"scheduled_events\":" << midi_replay_.plan.event_count
               << ",\"delivered_events\":" << midi_replay_.cursor
               << ",\"scheduled_packets\":" << midi_replay_.scheduled_packets
               << ",\"offered_packets\":" << midi_replay_.offered_packets
               << ",\"accepted_packets\":" << midi_replay_.accepted_packets
               << ",\"dropped_packets\":" << (midi_replay_.ignored_while_closed +
                    midi_replay_.rejected_packets + midi_final_inbox_.discarded_packets)
               << ",\"ignored_while_closed\":" << midi_replay_.ignored_while_closed
               << ",\"rejected_packets\":" << midi_replay_.rejected_packets
               << ",\"discarded_queued_packets\":" << midi_final_inbox_.discarded_packets
               << ",\"connect_events\":" << midi_replay_.connect_events
               << ",\"connections_started\":" << midi_replay_.connections_started
               << ",\"disconnect_events\":" << midi_replay_.disconnect_events
               << ",\"intentional_backend_faults\":" << midi_replay_.intentional_backend_faults
               << ",\"intentional_overflow_faults\":" << midi_replay_.intentional_overflow_faults
               << ",\"faults_while_closed\":" << midi_replay_.faults_while_closed
               << ",\"failure_count\":" << error_count_
               << ",\"connect_barriers\":" << midi_replay_.connect_barriers
               << ",\"barrier_wait_turns\":" << midi_replay_.barrier_wait_turns
               << ",\"cancelled_connects\":" << midi_replay_.cancelled_connects
               << ",\"event_budget\":" << kMidiReplayEventBudget
               << ",\"maximum_events_per_turn\":" << midi_replay_.maximum_events_per_turn
               << ",\"budget_exhaustions\":" << midi_replay_.budget_exhaustions
               << ",\"arrival_time_source\":\"synthetic_main_thread_steady_clock_receipt\""
               << ",\"arrival_time_is_sample_time\":false"
               << ",\"last_arrival_ns\":" << midi_replay_.last_arrival_ns
               << ",\"connected_before_shutdown\":" << midi_replay_.connected_before_shutdown
               << ",\"faulted_before_shutdown\":" << midi_replay_.faulted_before_shutdown
               << ",\"connected_after_shutdown\":" << midi_replay_.connected
               << ",\"pending_packets_before_shutdown\":" << midi_replay_.pending_packets_before_shutdown
               << ",\"pending_connect_before_shutdown\":" << midi_replay_.pending_connect_before_shutdown
               << ",\"release_pending_before_shutdown\":" << midi_replay_.release_pending_before_shutdown;
        write_replay_results(output);
        output << '}';
    }

    // Both transports use the same Session observations and sequence barrier.
    // The existing UI replay event/delivery fields keep their original meaning.
    void write_replay_results(std::ostream& output) const {
        output << ",\"final_acknowledged\":" << replay_final_acknowledged_
               << ",\"snapshot_available_before_shutdown\":" << replay_snapshot_available_
               << ",\"session_running_before_shutdown\":" << replay_before_shutdown_.running
               << ",\"controls_pending_before_shutdown\":" << replay_controls_pending_
               << ",\"save_pending_before_shutdown\":" << replay_save_pending_
               << ",\"desired_controls_before_shutdown\":";
        write_controls_json(output, replay_desired_controls_);
        output << ",\"last_submitted_sequence\":" << replay_last_submitted_sequence_
               << ",\"accepted_note_on_commands\":" << replay_accepted_note_on_
               << ",\"accepted_note_off_commands\":" << replay_accepted_note_off_
               << ",\"device_starts\":" << device_starts_
               << ",\"observation_capacity\":" << replay_observation_capacity()
               << ",\"observations_truncated\":" << replay_observations_truncated_
               << ",\"before_shutdown\":{";
        write_replay_snapshot(output, replay_before_shutdown_);
        output << "},\"observations\":[";
        for (std::size_t index = 0; index < replay_observations_.size(); ++index) {
            if (index != 0) output << ',';
            const auto& observation = replay_observations_[index];
            output << "{\"elapsed_ms\":" << observation.elapsed_ms
                   << ",\"last_submitted_sequence\":" << observation.last_submitted_sequence << ',';
            write_replay_snapshot(output, observation.snapshot);
            output << ",\"overlay\":"; json_string(output, overlay_name(observation.overlay));
            output << ",\"modal_focus\":" << observation.modal_focus
                   << ",\"error_count\":" << observation.error_count << ",\"expression_calibration\":{";
            write_midi_calibration_members(output, observation.midi_expression);
            output << "}}";
        }
        output << ']';
    }

    void record_accepted(const SessionCommand& command, const SubmitResult& result) noexcept {
        last_submitted_sequence_ = result.sequence;
        if (std::holds_alternative<ControlSnapshot>(command)) last_control_sequence_ = result.sequence;
        if (!replay_requested() || replay_finalized_) return;
        const auto* input = std::get_if<PerformanceInputEvent>(&command);
        if (input == nullptr) return;
        if (const auto* manual = std::get_if<HostNoteEvent>(input)) {
            if (manual->kind == HostNoteKind::On && manual->velocity != 0) ++replay_accepted_note_on_;
            else if (manual->kind == HostNoteKind::Off || manual->kind == HostNoteKind::On) ++replay_accepted_note_off_;
        } else if (const auto* pedal = std::get_if<PedalNoteEvent>(input)) {
            if (pedal->kind == PedalNoteKind::On && pedal->velocity != 0) ++replay_accepted_note_on_;
            else if (pedal->kind == PedalNoteKind::Off || pedal->kind == PedalNoteKind::On) ++replay_accepted_note_off_;
        }
    }

    [[nodiscard]] static bool any_held(const SessionSnapshot& snapshot) noexcept {
        for (const auto& manual : snapshot.held_keys) {
            if (std::any_of(manual.begin(), manual.end(), [](bool held) { return held; })) return true;
        }
        return std::any_of(snapshot.held_pedals.begin(), snapshot.held_pedals.end(), [](bool held) { return held; });
    }

    void message(std::string text) {
        restore_status_pending_ = false;
        status_ = std::move(text);
        status_until_ = SDL_GetTicks64() + 6000;
    }
    void message_restore_pending(std::string text) {
        message(std::move(text));
        restore_status_pending_ = intended_controls_.has_value();
    }
    void fail(std::string text) {
        restore_status_pending_ = false;
        last_error_ = text;
        status_ = std::move(text);
        status_until_ = 0;
        ++error_count_;
        std::cerr << "hammond_standalone: " << last_error_ << '\n';
    }

    // MIDI note/release commands deliberately bypass UiModel::submitted: an
    // unexpected adapter rejection must never become ReleaseUiNotes. Controls
    // take external_parameter() and the ordinary UI acknowledgment path below.
    [[nodiscard]] SubmitResult post_midi_command(const SessionCommand& command) {
        const auto result = commands_enabled_ ? session_.post(command) :
            SubmitResult{SessionStatus::NotRunning, 0};
        report_library_submission(result);
        midi_last_submit_status_ = result.status;
        if (result.ok()) record_accepted(command, result);
        else increment_counter(midi_submit_failures_);
        sync_registration_browser();
        return result;
    }

    void retire_midi(std::string_view reason) {
        const bool had_pending_request = pending_midi_open_.has_value();
        if (pending_midi_open_ && pending_midi_open_->synthetic) {
            increment_counter(midi_replay_.cancelled_connects);
        }
        pending_midi_open_.reset();
        if (midi_shutdown_failed_) return; // Never retry or replace a quarantined epoch.
        const bool had_epoch = midi_input_.active() || midi_.device.is_open() || midi_replay_.connected ||
            midi_.inbox->faults() != 0 || midi_.inbox->pending() != 0;
        if (!had_epoch) {
            if (had_pending_request) midi_status_ = reason;
            return;
        }
        midi_input_.end_epoch();
        // No synthetic producer callback exists. Closing admission here, on
        // its sole main thread, establishes quiescence before the same reset.
        midi_replay_.connected = false;
        midi_status_ = reason;
        midi_retired_faults_ |= midi_.inbox->faults();
        if (!midi_replay_requested()) midi_.device.close();
        midi_retired_faults_ |= midi_.inbox->faults();
        if (midi_.device.is_quiescent()) {
            midi_.inbox->reset_quiescent();
        } else if (!midi_shutdown_failed_) {
            midi_shutdown_failed_ = true;
            midi_status_ = "MIDI shutdown failed; restart the application before using MIDI.";
            fail(midi_status_);
        }
        increment_counter(midi_retirements_);
        midi_retirement_waiting_ = true;
        midi_release_failed_ = false;
        midi_release_sequence_ = 0;
        midi_retirement_recovery_ = snapshot_.recovery_count;
        if (!commands_enabled_) return; // The audio close/stop lifecycle resolves owners.
        increment_counter(midi_release_batches_);
        for (const auto& command : midi_release_commands()) {
            const auto result = post_midi_command(command);
            if (!result.ok()) {
                midi_release_failed_ = true;
                midi_release_sequence_ = 0; // A partial batch is not a retirement acknowledgment.
                fail(std::string("MIDI release rejected: ") + status_name(result.status) +
                    "; awaiting Session recovery or an explicit audio restart.");
                break; // Never retry a full queue or send later releases out of order.
            }
            midi_release_sequence_ = result.sequence;
            increment_counter(midi_release_commands_);
        }
    }

    void observe_midi_retirement(const SessionSnapshot& candidate) noexcept {
        if (!midi_retirement_waiting_) return;
        const bool applied = midi_release_sequence_ != 0 &&
            candidate.resolved_sequence >= midi_release_sequence_ &&
            candidate.last_applied_sequence >= midi_release_sequence_;
        const bool recovered = candidate.recovery_count > midi_retirement_recovery_;
        // AudioDevice::close joins the callback and calls Session::stop, which
        // clears every owner and pending command. A merely paused callback is
        // not used as an acknowledgment, nor is queue admission alone.
        const bool stopped = !audio_.is_open() && !candidate.running && candidate.prepared;
        if (applied || recovered || stopped) {
            midi_retirement_waiting_ = false;
            midi_release_failed_ = false;
        }
    }

    [[nodiscard]] bool start_pending_midi() {
        if (!pending_midi_open_ || midi_retirement_waiting_) return true;
        auto request = std::move(*pending_midi_open_);
        pending_midi_open_.reset(); // A failed open is never automatically retried.
        if (!commands_enabled_ || !audio_.is_running() || midi_shutdown_failed_ ||
            !midi_.device.is_quiescent()) {
            midi_status_ = midi_shutdown_failed_ ? "MIDI shutdown failed; restart the application." :
                "MIDI is disconnected. Start audio, then explicitly Apply MIDI settings.";
            fail(midi_status_);
            return false;
        }
        if (request.synthetic && (midi_.inbox->pending() != 0 || midi_.inbox->faults() != 0)) {
            midi_status_ = "Synthetic replay cannot open an epoch with stale inbox state.";
            increment_counter(midi_open_failures_);
            fail(midi_status_);
            return false;
        }
        if (!midi_input_.begin_epoch(request.routing, request.calibration)) {
            midi_status_ = "MIDI routing and expression calibration could not begin a fresh input epoch.";
            fail(midi_status_);
            return false;
        }
        if (request.synthetic) {
            midi_replay_.connected = true;
            midi_replay_.faulted = false;
            increment_counter(midi_replay_.connections_started);
        } else {
            std::string error;
            if (!midi_.device.open(*midi_.inbox, request.port, error)) {
                increment_counter(midi_open_failures_);
                const auto explanation = "Cannot open MIDI input: " + error;
                retire_midi(explanation);
                fail(explanation);
                return false;
            }
        }
        midi_routing_ = request.routing;
        midi_expression_ = request.calibration;
        midi_requested_port_ = std::move(request.port);
        midi_last_poll_ = SDL_GetTicks64();
        midi_startup_failed_ = false;
        midi_status_ = request.synthetic ?
            "Synthetic replay active. Messages apply at the next audio callback boundary." :
            "MIDI connected. Messages apply at the next audio callback boundary.";
        message(midi_status_);
        return true;
    }

    [[nodiscard]] bool validate_midi_settings(const MidiRouting& routing,
                                               const MidiExpressionCalibration& calibration) {
        if (!valid_midi_routing(routing)) {
            midi_status_ = "Choose three distinct MIDI channels from 1 through 16.";
            fail(midi_status_);
            return false;
        }
        if (!valid_midi_expression_calibration(calibration)) {
            midi_status_ = "Expression minimum must be below maximum; both endpoints must be from 0 through 127.";
            fail(midi_status_);
            return false;
        }
        return true;
    }

    [[nodiscard]] bool request_midi(std::string port, const MidiRouting& routing,
                                    const MidiExpressionCalibration& calibration) {
        // Validation precedes even the replay no-op and all retirement/configuration writes.
        if (!validate_midi_settings(routing, calibration)) return false;
        if (midi_replay_requested()) {
            midi_status_ = "Synthetic replay is script controlled. Apply retains its configured route and calibration; use CLI settings.";
            message(midi_status_);
            return true; // UI Apply cannot enumerate, alter configuration, or open a native port.
        }
        if (!port.empty()) midi_native_requested_ = true;
        if (!port.empty() && (!MidiDevice::backend_available() || midi_shutdown_failed_)) {
            midi_status_ = midi_shutdown_failed_ ? "MIDI shutdown failed; restart the application." :
                "MIDI backend unavailable in this build.";
            fail(midi_status_);
            return false;
        }
        if (!port.empty() && (!commands_enabled_ || !audio_.is_running())) {
            midi_status_ = "Start audio before applying a MIDI input port.";
            fail(midi_status_);
            return false;
        }
        if (midi_input_.active() && midi_.device.is_open() && midi_.inbox->faults() == 0 &&
            port == midi_requested_port_ && routing == midi_input_.routing() &&
            calibration == midi_input_.expression_calibration()) {
            midi_status_ = "The selected MIDI port, channels, and expression calibration are already active.";
            return true;
        }
        retire_midi("MIDI input retired. Waiting for its scoped release acknowledgment.");
        if (midi_shutdown_failed_ || midi_release_failed_) return false;
        midi_requested_port_ = port;
        midi_routing_ = routing;
        midi_expression_ = calibration;
        if (port.empty()) {
            midi_startup_failed_ = false;
            midi_status_ = midi_retirement_waiting_ ?
                "MIDI disconnected; waiting for scoped releases to be acknowledged." : "No MIDI input selected.";
            return true;
        }
        pending_midi_open_ = MidiRequest{std::move(port), routing, calibration};
        if (midi_retirement_waiting_) {
            midi_status_ = "Apply requested. Waiting for the previous MIDI release acknowledgment.";
            return true;
        }
        return start_pending_midi();
    }

    void request_midi_replay_connect() {
        // Every script connect requests a fresh epoch, even if already active.
        // The common retirement cancels any earlier intent and discards only
        // after the producer has stopped; no packet crosses its release barrier.
        retire_midi("Synthetic replay retired its previous epoch; waiting for scoped release acknowledgment.");
        if (midi_shutdown_failed_ || midi_release_failed_) return;
        if (!commands_enabled_ || !audio_.is_running()) {
            midi_status_ = "Synthetic replay connect requires running audio; the request was not retained.";
            increment_counter(midi_open_failures_);
            fail(midi_status_);
            return;
        }
        pending_midi_open_ = MidiRequest{{}, midi_routing_, midi_expression_, true};
        if (midi_retirement_waiting_) {
            increment_counter(midi_replay_.connect_barriers);
            midi_status_ = "Synthetic replay connect is waiting for the previous scoped release acknowledgment.";
            return;
        }
        const bool opened = start_pending_midi();
        (void)opened; // Failure is visible and the consumed request is never retried.
    }

    void feed_midi_replay_bytes(const MidiReplayEvent& event) {
        if (!midi_replay_.connected || !midi_input_.active()) {
            increment_counter(midi_replay_.ignored_while_closed);
            return;
        }
        // This is synthetic receipt metadata sampled on the main thread. Script
        // due times and steady nanoseconds are never Engine frames/deadlines.
        const auto receipt = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        midi_replay_.last_arrival_ns = receipt > 0 ? static_cast<std::uint64_t>(receipt) : 0;
        increment_counter(midi_replay_.offered_packets);
        const auto pushed = midi_.inbox->push(
            std::span<const std::uint8_t>{event.bytes.data(), event.size}, midi_replay_.last_arrival_ns);
        if (pushed == MidiPushResult::Accepted) {
            increment_counter(midi_replay_.accepted_packets);
            return;
        }
        increment_counter(midi_replay_.rejected_packets);
        if (pushed == MidiPushResult::Overflow) {
            increment_counter(midi_replay_.intentional_overflow_faults);
            midi_fault("Synthetic replay overflowed the real inbox; old packets discarded. A later connect event is required.", true);
        } else if (pushed == MidiPushResult::Faulted) {
            midi_fault("Synthetic replay reached a faulted inbox; old packets discarded. A later connect event is required.", true);
        } else {
            // The admitted fixed plan cannot contain an invalid-size packet.
            midi_fault("Synthetic replay produced an invalid packet size after admission.");
        }
    }

    void deliver_midi_replay_event(const MidiReplayEvent& event) {
        switch (event.kind) {
        case MidiReplayKind::Bytes:
            feed_midi_replay_bytes(event);
            break;
        case MidiReplayKind::Connect:
            increment_counter(midi_replay_.connect_events);
            request_midi_replay_connect();
            break;
        case MidiReplayKind::Disconnect:
            increment_counter(midi_replay_.disconnect_events);
            if (midi_replay_.connected) midi_.inbox->signal_fault(MidiInboxFault::Disconnected);
            retire_midi("Synthetic replay disconnected; MIDI owners are being released.");
            midi_status_ = "Synthetic replay is disconnected. Only a later script connect event can open input.";
            break;
        case MidiReplayKind::BackendFault:
            increment_counter(midi_replay_.intentional_backend_faults);
            if (midi_replay_.connected) {
                midi_.inbox->signal_fault(MidiInboxFault::Backend);
                midi_fault("Synthetic replay injected a backend fault; old packets discarded. A later connect event is required.", true);
            } else {
                increment_counter(midi_replay_.faults_while_closed);
                retire_midi("Synthetic replay cancelled pending input after a scripted backend fault.");
                midi_replay_.faulted = true;
                midi_status_ = "Synthetic replay counted a backend fault while disconnected; input remains closed.";
            }
            break;
        }
    }

    void pump_midi_replay(std::uint64_t elapsed) {
        if (!midi_replay_requested()) return;
        if (pending_midi_open_ && !midi_retirement_waiting_) {
            const bool opened = start_pending_midi();
            (void)opened;
        }
        std::size_t delivered = 0;
        while (midi_replay_.cursor < midi_replay_.plan.event_count && delivered < kMidiReplayEventBudget) {
            const auto& event = midi_replay_.plan.events[midi_replay_.cursor];
            if (event.at_ms > elapsed) break;
            if (pending_midi_open_) {
                // Preserve FIFO ties across the pending open. UI Panic, audio
                // restart, or Session recovery may cancel this intent first.
                increment_counter(midi_replay_.barrier_wait_turns);
                break;
            }
            ++midi_replay_.cursor;
            ++delivered;
            deliver_midi_replay_event(event);
            record_replay_observation(elapsed);
        }
        midi_replay_.maximum_events_per_turn = std::max(midi_replay_.maximum_events_per_turn, delivered);
        if (delivered == kMidiReplayEventBudget && midi_replay_.cursor < midi_replay_.plan.event_count &&
            midi_replay_.plan.events[midi_replay_.cursor].at_ms <= elapsed) {
            increment_counter(midi_replay_.budget_exhaustions);
        }
    }

    void midi_fault(std::string explanation, bool synthetic_injection = false) {
        increment_counter(midi_fault_retirements_);
        if (!midi_replay_requested() && midi_.inbox->faults() != 0 && midi_.device.is_open()) {
            std::string error;
            const bool connected = midi_.device.poll_connection(error);
            (void)connected;
        }
        retire_midi(explanation);
        if (midi_replay_requested()) midi_replay_.faulted = true;
        if (!midi_shutdown_failed_) {
            midi_status_ = std::move(explanation);
            if (synthetic_injection && midi_replay_requested()) message(midi_status_);
            else fail(midi_status_);
        }
    }

    void process_midi() {
        if (pending_midi_open_ && !midi_retirement_waiting_) {
            const bool opened = start_pending_midi();
            (void)opened;
        }
        if (!midi_input_.active()) return;
        if (!commands_enabled_ || !audio_.is_running()) {
            retire_midi("MIDI disconnected after audio stopped. Apply MIDI settings to reconnect.");
            return;
        }
        const auto now = SDL_GetTicks64();
        if (midi_replay_requested()) {
            if (!midi_replay_.connected || midi_.inbox->faults() != 0) {
                midi_fault("Synthetic replay inbox fault; old packets discarded. A later connect event is required.", true);
                return;
            }
        } else if (midi_.inbox->faults() != 0 || !midi_.device.is_open() ||
            now - midi_last_poll_ >= kMidiConnectionPollMilliseconds) {
            midi_last_poll_ = now;
            std::string error;
            const bool connected = midi_.device.poll_connection(error);
            if (!connected || midi_.inbox->faults() != 0) {
                midi_fault(error.empty() ?
                    "MIDI input fault; old packets discarded. Apply MIDI settings to reconnect." :
                    "MIDI input disconnected: " + error + ". Apply MIDI settings to reconnect.");
                return;
            }
        }
        std::size_t drained = 0;
        for (; drained < kMidiDrainBudget && midi_input_.active();) {
            if (midi_.inbox->faults() != 0) {
                midi_fault("MIDI inbox fault; old packets discarded. Apply MIDI settings to reconnect.");
                break;
            }
            MidiPacket packet;
            if (!midi_.inbox->pop(packet)) break;
            ++drained;
            const auto decoded = midi_input_.decode(packet);
            if (decoded.status != MidiDecodeStatus::Action) continue;
            bool accepted = false;
            if (const auto* command = std::get_if<SessionCommand>(&decoded.action)) {
                const auto result = post_midi_command(*command);
                accepted = result.ok();
                if (!accepted) {
                    midi_fault(std::string("MIDI command rejected: ") + status_name(result.status) +
                        ". Input retired; reconnect explicitly after recovery.");
                }
            } else {
                const auto& edit = std::get<MidiParameterEdit>(decoded.action);
                increment_counter(midi_parameter_messages_);
                accepted = dispatch([&] {
                    // A newly observed global recovery retires this epoch before
                    // constructing controls; its already decoded packet is stale.
                    return midi_input_.active() ?
                        ui_.external_parameter(edit.parameter_id, edit.normalized) : UiActions{};
                });
                if (!accepted && midi_input_.active()) {
                    midi_fault("MIDI control submission failed. Apply MIDI settings after recovery.");
                }
            }
            if (!accepted) break;
            // Observe recovery between accepted actions too. A UI or Engine
            // failure can retire this epoch while acquisition is still active.
            observe();
        }
        midi_maximum_drain_ = std::max(midi_maximum_drain_, drained);
        if (midi_input_.active() && midi_.inbox->faults() != 0) {
            midi_fault("MIDI inbox fault; old packets discarded. Apply MIDI settings to reconnect.");
        }
    }

    void copy_midi_diagnostics() {
        midi_final_info_ = midi_.device.info();
        midi_final_device_ = midi_.device.diagnostics();
        midi_final_inbox_ = midi_.inbox->diagnostics();
        midi_final_input_ = midi_input_.diagnostics();
        midi_final_quiescent_ = midi_.device.is_quiescent();
        midi_final_pending_ = midi_.inbox->pending();
    }

    static void write_library_availability(std::ostream& output,
        const RegistrationBrowserActionAvailability& availability) {
        output << "{\"available\":" << availability.available << ",\"outcome\":";
        json_string(output, library_outcome_name(availability.outcome));
        output << ",\"reason\":"; json_string(output, availability.reason);
        output << '}';
    }

    [[nodiscard]] std::string library_state_json() const {
        const auto browser = registration_browser_.view();
        const auto& library = browser.library;
        std::ostringstream output;
        output.imbue(std::locale::classic());
        output << std::boolalpha << std::setprecision(17)
               << "{\"open\":" << browser.open << ",\"focus\":";
        json_string(output, browser_focus_name(browser.focus));
        output << ",\"first_visible_row\":" << browser.first_visible_row
               << ",\"name_caret\":" << browser.name_caret << ",\"name_anchor\":" << browser.name_anchor
               << ",\"text_input_active\":" << browser.text_input_active
               << ",\"native_text_input_active\":" << (SDL_IsTextInputActive() == SDL_TRUE)
               << ",\"window_input_active\":" << window_input_active_
               << ",\"scrollbar_dragging\":" << browser.scrollbar_dragging
               << ",\"edit_reason\":"; json_string(output, browser.edit_reason);
        output << ",\"catalog\":{\"generation\":" << library.catalog.generation
               << ",\"stale\":" << library.catalog_stale << ",\"complete\":" << library.catalog.complete()
               << ",\"status\":"; json_string(output, library_catalog_name(library.last_scan_status));
        output << ",\"reason\":"; json_string(output, library.last_scan_reason);
        output << ",\"row_count\":" << library.catalog.entries.size()
               << ",\"candidate_count\":" << library.catalog.candidate_count
               << ",\"directory_items\":" << library.catalog.directory_items
               << ",\"warning_count\":" << library.catalog.warning_count() << ",\"entries\":[";
        for (std::size_t index = 0; index < library.catalog.entries.size(); ++index) {
            if (index != 0) output << ',';
            const auto& entry = library.catalog.entries[index];
            output << "{\"key\":"; json_string(output, entry.key);
            output << ",\"valid\":" << entry.valid() << ",\"status\":" << static_cast<unsigned int>(entry.status)
                   << ",\"scope\":"; json_string(output, registration_scope_label(entry.scope));
            output << '}';
        }
        output << "]},\"selected_key\":";
        if (library.selected_key) json_string(output, *library.selected_key); else output << "null";
        output << ",\"selected_preview\":";
        if (library.selected_preview) {
            const auto& preview = *library.selected_preview;
            output << "{\"key\":"; json_string(output, preview.key);
            output << ",\"name\":"; json_string(output, preview.name);
            output << ",\"scope\":"; json_string(output, registration_scope_label(preview.scope));
            output << ",\"valid\":" << preview.valid() << ",\"status\":" << static_cast<unsigned int>(preview.status)
                   << ",\"reason\":"; json_string(output, preview.reason);
            output << ",\"controls\":";
            if (preview.controls) write_controls_json(output, *preview.controls); else output << "null";
            output << '}';
        } else output << "null";
        output << ",\"name_draft\":"; json_string(output, library.name_draft);
        output << ",\"save_scope\":"; json_string(output, registration_scope_label(library.save_scope));
        output << ",\"current\":";
        if (library.current_reference) {
            const auto& current = *library.current_reference;
            output << "{\"key\":"; json_string(output, current.key);
            output << ",\"name\":"; json_string(output, current.name);
            output << ",\"scope\":"; json_string(output, registration_scope_label(current.scope));
            output << ",\"origin\":";
            json_string(output, current.origin == LibraryReferenceOrigin::Recall ? "recall" : "acknowledged_save");
            output << ",\"modified\":" << current.modified << ",\"missing\":" << current.missing << '}';
        } else output << "null";
        output << ",\"operation\":";
        if (library.operation) {
            const auto& operation = *library.operation;
            output << "{\"id\":" << operation.operation_id << ",\"kind\":";
            json_string(output, operation.kind == LibraryOperationKind::Recall ? "recall" : "save_new");
            output << ",\"phase\":"; json_string(output, library_phase_name(operation.phase));
            output << ",\"target_key\":"; json_string(output, operation.target_key);
            output << ",\"target_name\":"; json_string(output, operation.target_name);
            output << ",\"target_scope\":"; json_string(output, registration_scope_label(operation.target_scope));
            output << ",\"sequence\":" << operation.submitted_sequence << ",\"outcome\":";
            json_string(output, library_outcome_name(operation.outcome));
            output << ",\"reason\":"; json_string(output, operation.reason);
            output << '}';
        } else output << "null";
        output << ",\"control_basis\":{\"phase\":";
        json_string(output, library_basis_name(library.control_basis.phase));
        output << ",\"desired_revision\":" << library.control_basis.desired_revision
               << ",\"submitted_sequence\":" << library.control_basis.submitted_sequence
               << "},\"observation_fresh\":" << library.observation_fresh
               << ",\"controls_pending\":" << library.controls_pending
               << ",\"mutations_exhausted\":" << library.mutations_exhausted
               << ",\"action_outcome\":"; json_string(output, library_outcome_name(library.action_outcome));
        output << ",\"action_reason\":"; json_string(output, library.action_reason);
        output << ",\"model_save_availability\":{\"available\":" << library.save_new_availability.available
               << ",\"outcome\":"; json_string(output, library_outcome_name(library.save_new_availability.outcome));
        output << ",\"reason\":"; json_string(output, library.save_new_availability.reason);
        output << "},\"save_availability\":"; write_library_availability(output, browser.save_new_availability);
        output << ",\"recall_availability\":"; write_library_availability(output, browser.recall_availability);
        output << ",\"restore\":{\"pending\":" << intended_controls_.has_value() << ",\"origin\":";
        json_string(output, intended_origin_ == IntendedOrigin::Startup ? "startup" :
            intended_origin_ == IntendedOrigin::StoppedLoad ? "stopped_load" : "restart");
        output << ",\"desired_revision\":" << intended_revision_ << ",\"submitted_sequence\":" << intended_sequence_
               << ",\"superseded\":" << intended_superseded_ << ",\"reason\":";
        json_string(output, intended_reason_);
        output << ",\"controls\":";
        if (intended_controls_) write_controls_json(output, *intended_controls_); else output << "null";
        output << "},\"desired_controls\":"; write_controls_json(output, ui_.view().controls);
        output << ",\"actual_controls\":"; write_controls_json(output, snapshot_.controls);
        output << ",\"legacy_dirty\":" << ui_.view().controls_dirty
               << ",\"commands_enabled\":" << commands_enabled_
               << ",\"submission_results\":" << library_submission_results_
               << ",\"control_intents\":" << library_control_intents_
               << ",\"control_posts\":" << library_control_posts_
               << ",\"submission_failures\":" << submission_failures_
               << ",\"prepare_notifications\":" << library_prepares_
               << ",\"start_notifications\":" << library_starts_
               << ",\"stop_notifications\":" << library_stops_
               << ",\"save_effects\":" << library_save_effects_
               << ",\"save_authorizations\":" << library_save_authorizations_
               << ",\"save_completions\":" << library_save_completions_ << '}';
        return output.str();
    }

    void record_library_observation() {
        if (options_.diagnostics.empty()) return;
        auto state = library_state_json();
        if (!library_observations_.empty() && library_observations_.back().state == state) return;
        if (library_observations_.size() >= kLibraryObservationCapacity) {
            library_observations_truncated_ = true;
            return;
        }
        const auto now = SDL_GetTicks64();
        library_observations_.push_back({replay_started_ != 0 && now >= replay_started_ ? now - replay_started_ : 0,
                                        std::move(state)});
    }

    void write_library_json(std::ostream& output) const {
        output << "{\"model\":"; json_string(output, kLibraryModelId);
        output << ",\"root\":"; json_string(output, cli::path_text(library_root_));
        output << ",\"root_resolved\":" << library_root_resolved_ << ",\"root_reason\":";
        json_string(output, library_root_reason_);
        output << ",\"observation_capacity\":" << kLibraryObservationCapacity
               << ",\"observations_truncated\":" << library_observations_truncated_
               << ",\"last_storage_microseconds\":" << library_last_storage_microseconds_
               << ",\"maximum_storage_microseconds\":" << library_maximum_storage_microseconds_
               << ",\"final\":" << library_state_json() << ",\"before_shutdown\":";
        if (library_before_shutdown_.empty()) output << "null"; else output << library_before_shutdown_;
        output << ",\"observations\":[";
        for (std::size_t index = 0; index < library_observations_.size(); ++index) {
            if (index != 0) output << ',';
            output << "{\"elapsed_ms\":" << library_observations_[index].elapsed_ms
                   << ",\"state\":" << library_observations_[index].state << '}';
        }
        output << "]}";
    }

    void choose_state_path() {
        if (!options_.state.empty()) return;
        char* preference = SDL_GetPrefPath("B3Workshop", "HammondStandalone");
        if (preference == nullptr) { fail(std::string("Cannot choose state directory: ") + SDL_GetError()); return; }
        const std::unique_ptr<char, decltype(&SDL_free)> owned(preference, &SDL_free);
        options_.state = cli::argument_path(preference) / "controls.b3controls";
    }

    void choose_library_path() {
        auto requested = options_.library;
        if (requested.empty()) {
            char* preference = SDL_GetPrefPath("B3Workshop", "HammondStandalone");
            if (preference == nullptr) {
                library_root_reason_ = std::string("Cannot choose library directory: ") + SDL_GetError();
                library_root_reason_.resize(std::min(library_root_reason_.size(), kRegistrationLibraryMaxDiagnosticBytes));
                return;
            }
            const std::unique_ptr<char, decltype(&SDL_free)> owned(preference, &SDL_free);
            requested = cli::argument_path(preference) / "registrations";
        }
        library_root_resolved_ = resolve_registration_library_root(requested, library_root_, library_root_reason_);
        library_root_reason_.resize(std::min(library_root_reason_.size(), kRegistrationLibraryMaxDiagnosticBytes));
        // No scan and no directory creation: only opening or Refresh discovers entries.
    }

    [[nodiscard]] bool output_paths_distinct() {
        const std::array<std::filesystem::path, 5> paths{
            options_.state, options_.screenshot, options_.diagnostics, options_.input_script, options_.midi_script};
        std::array<bool, paths.size()> present{};
        // A dangling leaf on any selected path can alias an absent state file.
        // StateFiles also requires a nonsymlink leaf; preserve that boundary.
        for (std::size_t index = 0; index < paths.size(); ++index) {
            if (paths[index].empty()) continue;
            std::error_code error;
            const auto status = std::filesystem::symlink_status(paths[index], error);
            if (error && error != std::errc::no_such_file_or_directory) {
                fail("Cannot inspect selected path: " + error.message()); return false;
            }
            if (std::filesystem::is_symlink(status)) {
                fail("State, screenshot, diagnostics, and replay script paths must not be symbolic links"); return false;
            }
            present[index] = std::filesystem::exists(status);
            if (index != 0 && std::filesystem::exists(status) && !std::filesystem::is_regular_file(status)) {
                fail("Screenshot, diagnostics, and replay script paths must be regular files or new paths"); return false;
            }
        }
        const auto resolve = [](const std::filesystem::path& path, std::error_code& error) {
            const auto absolute = std::filesystem::absolute(path, error);
            if (error) return std::filesystem::path{};
            // Resolve the existing prefix even when the final filename is new.
            return std::filesystem::weakly_canonical(absolute, error);
        };
        for (std::size_t first = 0; first < paths.size(); ++first) {
            if (paths[first].empty()) continue;
            for (std::size_t second = first + 1; second < paths.size(); ++second) {
                if (paths[second].empty()) continue;
                std::error_code error;
                const auto a = resolve(paths[first], error);
                if (error) { fail("Cannot resolve output path: " + error.message()); return false; }
                const auto b = resolve(paths[second], error);
                if (error) { fail("Cannot resolve output path: " + error.message()); return false; }
                // Equivalent compares existing file identities. libc++ can
                // report operation_not_supported for two absent output leaves;
                // their resolved path equality above already detects aliases.
                const bool same = a == b || (present[first] && present[second] &&
                                             std::filesystem::equivalent(a, b, error));
                if (same) { fail("State, screenshot, diagnostics, and replay scripts must use different files"); return false; }
                if (error && error != std::errc::no_such_file_or_directory) {
                    fail("Cannot compare selected file identities: " + error.message()); return false;
                }
            }
        }
        return true;
    }

    void load_startup_state() {
        if (options_.state.empty()) return;
        std::error_code error_code;
        const bool exists = std::filesystem::exists(options_.state, error_code);
        if (error_code) { fail("Cannot inspect saved controls: " + error_code.message()); return; }
        if (!exists) return;
        ControlSnapshot candidate;
        std::string error;
        if (!load_control_file(options_.state, candidate, error)) {
            fail("Startup state was not loaded: " + error); return;
        }
        intended_controls_ = candidate;
        intended_origin_ = IntendedOrigin::Startup;
        intended_reason_ = "Startup controls are staged; a fresh post-Start acknowledgment is required";
        const auto observation = fresh_library_observation();
        increment_counter(library_control_intents_);
        const auto token = library_.note_control_intent(candidate, observation);
        if (!token) library_.observe(observation, SDL_GetTicks64());
        intended_revision_ = token ? token->desired_revision : 0;
        intended_sequence_ = 0;
        adopt_library_observation(observation);
        sync_registration_browser();
        initial_from_file_ = true;
    }

    [[nodiscard]] bool initialize_audio() {
        if ((SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) != 0) return true;
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            fail(std::string("No Audio: cannot initialize selected SDL audio driver: ") + SDL_GetError());
            return false;
        }
        return true;
    }

    [[nodiscard]] bool open_audio(const AudioDeviceConfig& candidate) {
        commands_enabled_ = false;
        config_ = candidate; // Retain exact requested choices even when open fails.
        if (!intended_controls_) {
            intended_controls_ = retained_controls_;
            intended_origin_ = IntendedOrigin::Restart;
            intended_revision_ = 0;
            intended_sequence_ = 0;
        }
        const auto restore_controls = *intended_controls_; // Immutable across both real posts.
        intended_superseded_ = false;
        intended_reason_ = "Restored controls require a fresh post-Start acknowledgment";
        if (!initialize_audio()) return false;
        std::string error;
        if (!audio_.open(session_, profile_, config_, error)) { fail("No Audio: " + error); return false; }
        library_.audio_lifecycle_changed(LibraryAudioTransition::Prepare);
        increment_counter(library_prepares_);
        intended_revision_ = 0;
        intended_sequence_ = 0;
        commands_enabled_ = true; // Paused preparation admits the explicit restore.
        const auto prepared = fresh_library_observation();
        library_.observe(prepared, SDL_GetTicks64());
        adopt_library_observation(prepared);
        sync_registration_browser();
        const auto failures_before_restore = submission_failures_;
        const auto restore = [&] {
            return intended_origin_ == IntendedOrigin::Restart ?
                ui_.recall_controls(restore_controls) : ui_.load_controls(restore_controls);
        };
        if (!dispatch(restore, std::nullopt, true) || !audio_.start(error)) {
            close_audio();
            observe();
            intended_reason_ = "Audio did not start; restored controls remain unconfirmed";
            sync_registration_browser();
            fail(error.empty() ? "No Audio: controls could not be queued before start" : "No Audio: " + error);
            return false;
        }
        // A queued pre-Start restore is never proof. Report Start before any
        // new read/token, then consume the model's stopped-to-running backstop.
        library_.audio_lifecycle_changed(LibraryAudioTransition::Start);
        increment_counter(library_starts_);
        ++device_starts_;
        last_callback_count_ = audio_.diagnostics().callback_count;
        last_callback_time_ = SDL_GetTicks64();
        const auto started = fresh_library_observation();
        library_.observe(started, SDL_GetTicks64());
        adopt_library_observation(started);
        sync_registration_browser();
        const bool unchanged_guards = prepared.snapshot && started.snapshot &&
            prepared.snapshot->recovery_count == started.snapshot->recovery_count &&
            prepared.snapshot->rejected_commands == started.snapshot->rejected_commands &&
            prepared.snapshot->discarded_commands == started.snapshot->discarded_commands &&
            prepared.snapshot->queue_overflows == started.snapshot->queue_overflows &&
            prepared.snapshot->fault_flags == started.snapshot->fault_flags &&
            prepared.snapshot->last_core_status == started.snapshot->last_core_status &&
            started.snapshot->last_core_status == Status::Ok &&
            failures_before_restore == submission_failures_;
        if (library_.view().observation_fresh && started.snapshot && started.snapshot->prepared &&
            started.snapshot->running && unchanged_guards) {
            // Exactly one ordinary new intention, preserving the legacy saved
            // reference. No input/MIDI drain or retry can reassert this restore.
            const bool submitted = dispatch([&] { return ui_.recall_controls(restore_controls); }, std::nullopt, true);
            if (!submitted || intended_revision_ == 0 || intended_sequence_ == 0) {
                intended_reason_ = "The post-Start restore was not confirmed; make an explicit control edit or Recall";
            }
        } else {
            intended_reason_ = "A fresh running snapshot with unchanged restore guards was unavailable; make an explicit control edit or Recall";
        }
        flush_deferred_midi_recovery();
        sync_registration_browser();
        if (error_count_ == 0) {
            if (intended_sequence_ == 0) message_restore_pending("Audio is running. " + intended_reason_);
            else if (intended_origin_ == IntendedOrigin::StoppedLoad) message_restore_pending("Audio is running; loaded controls await acknowledgment.");
            else if (intended_origin_ == IntendedOrigin::Restart) message_restore_pending("Audio is running; retained controls await acknowledgment.");
            else if (initial_from_file_) message_restore_pending("Audio is running; saved startup controls await acknowledgment.");
            else message("Proposed audition registration: Upper B 888000000 / Lower B 008000000 / Pedals 80.");
        }
        return true;
    }

    void close_audio() {
        commands_enabled_ = false;
        if (!audio_.is_open()) return; // Destructor/repeated cleanup is not another boundary.
        audio_.close(); // Joins callbacks and performs the real Session Stop once.
        library_.audio_lifecycle_changed(LibraryAudioTransition::Stop);
        increment_counter(library_stops_);
        sync_registration_browser();
    }

    // This reader has no UI/MIDI/receipt/storage side effects. In particular,
    // the final storage authorizer cannot dispatch a recovery or pump SDL.
    [[nodiscard]] LibraryObservation fresh_library_observation() const {
        SessionSnapshot candidate;
        if (session_.read_snapshot(candidate)) return {candidate, commands_enabled_};
        return {std::nullopt, commands_enabled_};
    }

    void adopt_library_observation(const LibraryObservation& observation) {
        snapshot_read_succeeded_ = observation.snapshot.has_value();
        if (!observation.snapshot || !library_.view().observation_fresh) return;
        const auto& candidate = *observation.snapshot;
        const bool recovered = snapshot_available_ && candidate.recovery_count > snapshot_.recovery_count;
        snapshot_ = candidate;
        snapshot_available_ = true;
        retained_controls_ = candidate.controls;
        ui_.observe(candidate);
        if (recovered && (midi_input_.active() || pending_midi_open_ || midi_retirement_waiting_)) {
            deferred_midi_recovery_ = true;
        }
        observe_midi_retirement(candidate);
        if (std::isfinite(candidate.peak)) maximum_observed_peak_ = std::max(maximum_observed_peak_, candidate.peak);
        const auto proof = library_.view().control_basis;
        if (intended_controls_ && intended_revision_ != 0 && intended_sequence_ != 0 &&
            proof.phase == LibraryControlBasisPhase::Proved && proof.desired_revision == intended_revision_ &&
            proof.submitted_sequence == intended_sequence_) {
            intended_controls_.reset();
            intended_reason_ = "The exact post-Start control revision and sequence were proved";
            // A queued restore may be announced only as pending. Replace that
            // message when its exact identity is proved so the status does not
            // keep claiming an acknowledgment is outstanding afterward.
            if (restore_status_pending_) {
                if (intended_origin_ == IntendedOrigin::Startup && initial_from_file_)
                    message("Loaded saved controls. Audio is running.");
                else if (intended_origin_ == IntendedOrigin::StoppedLoad)
                    message("Loaded controls acknowledged. Audio is running.");
                else if (intended_origin_ == IntendedOrigin::Restart)
                    message("Retained controls acknowledged. Audio is running.");
                else
                    message("Startup controls acknowledged. Audio is running.");
            }
        }
        constexpr std::size_t middle_c_index = 60 - kMinManualMidiNote;
        if (smoke_on_sent_ && candidate.held_keys[0][middle_c_index]) smoke_held_observed_ = true;
        if (smoke_off_sent_ && smoke_held_observed_ && !candidate.held_keys[0][middle_c_index]) smoke_release_observed_ = true;
    }

    void flush_deferred_midi_recovery() {
        if (!deferred_midi_recovery_) return;
        deferred_midi_recovery_ = false;
        increment_counter(midi_session_recoveries_);
        retire_midi("MIDI disconnected after global Session recovery. Apply MIDI settings to reconnect.");
    }

    void observe() {
        const auto observation = fresh_library_observation();
        // A failed read still advances the real monotonic receipt deadline.
        library_.observe(observation, SDL_GetTicks64());
        adopt_library_observation(observation);
        flush_deferred_midi_recovery();
        sync_registration_browser();
    }

    void report_library_submission(const SubmitResult& result,
        const std::optional<LibraryControlIntent>& token = std::nullopt) {
        increment_counter(library_submission_results_);
        if (!result.ok()) increment_counter(submission_failures_);
        (void)library_.submitted(result, token);
    }

    template <typename MakeActions>
    [[nodiscard]] bool dispatch(MakeActions make_actions,
        std::optional<LibraryControlIntent> named_control = std::nullopt, bool restoring = false) {
        // Reconcile recovery before constructing any edit, including a possible
        // equal-value no-op. The same observation supplies its pre-post basis;
        // adopting an older pre-post copy after submitted would erase the new
        // pending sequence. Named Recall already admitted its exact observation
        // before constructing the request and carries that one issued token.
        const auto before_actions = named_control ? LibraryObservation{} : fresh_library_observation();
        if (!named_control) {
            library_.observe(before_actions, SDL_GetTicks64());
            adopt_library_observation(before_actions);
            flush_deferred_midi_recovery();
        }
        const UiActions actions = make_actions();
        for (const auto& action : actions.span()) {
            if (const auto* command = std::get_if<SessionCommand>(&action)) {
                if (std::holds_alternative<Panic>(*command)) {
                    retire_midi("MIDI disconnected by global Panic. Apply MIDI settings to reconnect.");
                }
                std::optional<LibraryControlIntent> control_intent;
                if (const auto* controls = std::get_if<ControlSnapshot>(command)) {
                    if (!restoring && audio_.is_running() && intended_controls_) {
                        intended_controls_.reset();
                        intended_superseded_ = true;
                        intended_reason_ = "A newer running control intention superseded the restore";
                        if (restore_status_pending_) message("New controls superseded the pending restore.");
                    }
                    if (named_control) {
                        control_intent = std::exchange(named_control, std::nullopt);
                    } else {
                        increment_counter(library_control_intents_);
                        control_intent = library_.note_control_intent(*controls, before_actions);
                        if (!control_intent) library_.observe(before_actions, SDL_GetTicks64());
                    }
                    increment_counter(library_control_posts_);
                }
                // A stopped Session intentionally admits commands. Reject at the
                // device gate instead of accumulating work without a consumer.
                const SubmitResult result = commands_enabled_ ? session_.post(*command) :
                    SubmitResult{SessionStatus::NotRunning, 0};
                report_library_submission(result, control_intent);
                const auto recovery = ui_.submitted(*command, result);
                if (restoring && audio_.is_running() && std::holds_alternative<ControlSnapshot>(*command)) {
                    intended_revision_ = control_intent ? control_intent->desired_revision : 0;
                    intended_sequence_ = result.ok() ? result.sequence : 0;
                }
                if (result.ok()) {
                    record_accepted(*command, result);
                    flush_deferred_midi_recovery();
                    sync_registration_browser();
                    continue;
                }
                pending_save_.reset();
                if (commands_enabled_) fail(std::string("Input rejected: ") + status_name(result.status));
                else if (!std::holds_alternative<ReleaseUiNotes>(*command)) {
                    message("No Audio. Open AUDIO settings to select and start an output.");
                }
                // Exactly one recovery batch; never continue the original batch,
                // recursively retry, or replay discarded notes after an overflow.
                for (const auto& item : recovery.span()) {
                    const auto* release = std::get_if<SessionCommand>(&item);
                    if (release == nullptr) continue;
                    const auto recovered = commands_enabled_ ? session_.post(*release) :
                        SubmitResult{SessionStatus::NotRunning, 0};
                    report_library_submission(recovered);
                    const auto ignored = ui_.submitted(*release, recovered);
                    (void)ignored;
                    if (!recovered.ok()) break;
                    record_accepted(*release, recovered);
                }
                if (midi_input_.active() || pending_midi_open_) {
                    retire_midi("MIDI disconnected after Session submission failure. Apply MIDI settings after recovery.");
                }
                flush_deferred_midi_recovery();
                sync_registration_browser();
                return false;
            }
            handle_request(std::get<UiAppRequest>(action));
        }
        return true;
    }

    void handle_request(UiAppRequest request) {
        switch (request) {
        case UiAppRequest::SaveControls: request_save(); break;
        case UiAppRequest::LoadControls: load_state(); break;
        case UiAppRequest::AudioSettings: open_overlay(ViewOverlay::Audio); break;
        case UiAppRequest::Help: open_overlay(ViewOverlay::Help); break;
        case UiAppRequest::MidiSettings: open_overlay(ViewOverlay::Midi); break;
        }
    }

    void request_save() {
        observe();
        if (options_.state.empty()) { fail("No state path. Restart with --state PATH."); return; }
        if (!snapshot_available_ || !snapshot_.prepared || intended_controls_) {
            fail("Save requires acknowledged controls. Start audio and wait for the controls to apply."); return;
        }
        pending_save_ = PendingSave{ui_.view().controls, snapshot_.recovery_count, snapshot_.rejected_commands,
            snapshot_.discarded_commands, last_control_sequence_, SDL_GetTicks64() + kSaveWaitMilliseconds};
        complete_save();
        if (pending_save_) message("Waiting for the audio callback to acknowledge controls before saving...");
    }

    void complete_save() {
        if (!pending_save_) return;
        const auto pending = *pending_save_;
        if (snapshot_.recovery_count != pending.recoveries || snapshot_.rejected_commands != pending.rejections ||
            snapshot_.discarded_commands != pending.discards || !(ui_.view().controls == pending.controls)) {
            pending_save_.reset();
            fail("Save cancelled because controls changed or input recovered. Choose Save again."); return;
        }
        if (ui_.view().controls_pending || snapshot_.resolved_sequence < pending.sequence ||
            !(snapshot_.controls == pending.controls)) {
            if (SDL_GetTicks64() >= pending.deadline) {
                pending_save_.reset(); fail("Save timed out waiting for acknowledged controls.");
            }
            return;
        }
        pending_save_.reset();
        std::string error;
        const auto saved = snapshot_.controls; // One coherent, acknowledged copy.
        if (!save_control_file(options_.state, saved, error)) { fail("Cannot save controls: " + error); return; }
        ui_.mark_saved(saved);
        message("Saved controls to " + cli::path_text(options_.state));
    }

    void load_state() {
        pending_save_.reset();
        ControlSnapshot candidate;
        std::string error;
        if (!load_control_file(options_.state, candidate, error)) { fail("Cannot load controls: " + error); return; }
        if (!commands_enabled_) {
            intended_controls_ = candidate;
            intended_origin_ = IntendedOrigin::StoppedLoad;
            intended_superseded_ = false;
            intended_sequence_ = 0;
            intended_reason_ = "Loaded controls are staged; start audio to apply and prove them";
            const auto observation = fresh_library_observation();
            increment_counter(library_control_intents_);
            const auto token = library_.note_control_intent(candidate, observation);
            if (!token) library_.observe(observation, SDL_GetTicks64());
            intended_revision_ = token ? token->desired_revision : 0;
            adopt_library_observation(observation);
            flush_deferred_midi_recovery();
            sync_registration_browser();
            message("State read. Open AUDIO settings to apply these controls.");
            return;
        }
        if (dispatch([&] { return ui_.load_controls(candidate); })) message("Loaded saved controls.");
    }

    void update_browser_text_input() {
        const bool active = registration_browser_.text_input_active() && window_input_active_;
        if (active != (SDL_IsTextInputActive() == SDL_TRUE)) {
            if (active) SDL_StartTextInput(); else SDL_StopTextInput();
        }
        browser_text_input_active_ = SDL_IsTextInputActive() == SDL_TRUE;
        if (registration_browser_.is_open()) ui_.set_text_entry_active(active);
        if (active) {
            const auto& box = registration_browser_.layout().name;
            SDL_Rect rectangle{static_cast<int>(box.x), static_cast<int>(box.y),
                static_cast<int>(box.width), static_cast<int>(box.height)};
            SDL_SetTextInputRect(&rectangle);
        }
    }

    void sync_registration_browser() {
        registration_browser_.observe(library_.view());
        registration_browser_.set_context({commands_enabled_ && audio_.is_running() &&
            snapshot_available_ && snapshot_.prepared && snapshot_.running,
            intended_controls_.has_value(), intended_reason_,
            library_root_resolved_ ? cli::path_text(library_root_) :
                library_root_reason_.empty() ? "Unavailable" : "Unavailable: " + library_root_reason_});
        if (capture_owner_ == CaptureOwner::Browser &&
            !registration_browser_.view().scrollbar_dragging) release_capture();
        if (registration_browser_.is_open())
            modal_focus_ = static_cast<std::size_t>(registration_browser_.view().focus);
        update_browser_text_input();
        record_library_observation();
    }

    void refresh_library() {
        const auto request = library_.request_refresh();
        if (request) {
            LibraryCatalog catalog;
            if (library_root_resolved_) {
                catalog = scan_registration_library(library_root_, request->generation);
            } else {
                catalog.generation = request->generation;
                catalog.status = LibraryCatalogStatus::InvalidRoot;
                catalog.reason = library_root_reason_.empty() ? "The library root is unavailable" : library_root_reason_;
            }
            (void)library_.replace_catalog(catalog);
        }
        sync_registration_browser();
    }

    void open_registration_browser() {
        if (registration_browser_.is_open()) return;
        if (overlay_ != ViewOverlay::None) close_overlay();
        const auto return_focus = ui_.view().focus;
        if (ui_.close_parameter_gesture() && capture_owner_ == CaptureOwner::Instrument) release_capture();
        ui_.set_browser_input_active(true);
        registration_browser_.open(return_focus);
        overlay_ = ViewOverlay::Registration;
        // Original keyboard/Space/pointer/MIDI owners continue. There is no
        // synthetic Up, release, Panic or retirement on browser entry.
        observe();
        refresh_library();
    }

    void close_registration_browser() {
        const auto focus = registration_browser_.close();
        if (capture_owner_ == CaptureOwner::Browser) release_capture();
        ui_.set_browser_input_active(false);
        ui_.set_text_entry_active(false);
        overlay_ = ViewOverlay::None;
        if (!ui_.restore_focus(focus)) (void)ui_.restore_focus({UiControlKind::Help});
        sync_registration_browser();
        // Closing hides an accepted receipt; it never cancels or retries it.
    }

    void recall_library_selection() {
        const auto selected = library_.view().selected_key;
        LibraryEntry entry;
        if (selected && library_root_resolved_) entry = read_registration_entry(library_root_, *selected);
        const auto observation = fresh_library_observation();
        const auto now = SDL_GetTicks64();
        library_.observe(observation, now);
        adopt_library_observation(observation);
        // Reconcile the same fresh recovery/resolution before copying desired
        // expression. UiModel retains a live pending CC11, but a discarded
        // pre-recovery intention must not be resurrected by an explicit Recall.
        const auto latest_desired = ui_.view().controls;
        const auto result = library_.request_recall(entry, latest_desired, observation, now);
        if (result.recall) {
            increment_counter(library_control_intents_);
            const auto token = result.recall->control_intent;
            const bool posted = dispatch([&] { return ui_.recall_controls(token.expected_controls); }, token);
            (void)posted; // The issued token and its actual result are consumed once.
        } else message(result.reason);
        flush_deferred_midi_recovery();
        sync_registration_browser();
    }

    void request_named_save() {
        observe(); // May prove the exact outstanding restore before the app gate.
        if (intended_controls_) {
            message(intended_reason_);
            sync_registration_browser();
            return;
        }
        const auto observation = fresh_library_observation();
        const auto result = library_.request_save_new(observation, SDL_GetTicks64());
        adopt_library_observation(observation);
        message(result.reason);
        sync_registration_browser();
        complete_named_save();
        flush_deferred_midi_recovery();
    }

    void complete_named_save() {
        const auto operation = library_.view().operation;
        if (!operation || operation->kind != LibraryOperationKind::SaveNew ||
            (operation->phase != LibraryOperationPhase::AwaitingAcknowledgment &&
             operation->phase != LibraryOperationPhase::ReadyToSave)) return;
        const auto observation = fresh_library_observation();
        const auto effect = library_.take_save_intent(observation, SDL_GetTicks64());
        adopt_library_observation(observation);
        sync_registration_browser();
        if (!effect) {
            flush_deferred_midi_recovery();
            return;
        }
        increment_counter(library_save_effects_);
        const std::array<std::filesystem::path, 5> protected_paths{
            options_.state, options_.diagnostics, options_.screenshot, options_.input_script, options_.midi_script};
        std::optional<LibraryObservation> final_observation;
        const auto started = std::chrono::steady_clock::now();
        const auto result = save_registration_entry_new(library_root_, effect->name, effect->scope,
            effect->acknowledged_controls, protected_paths, [this, &effect, &final_observation] {
                final_observation = fresh_library_observation();
                auto authorization = library_.authorize_save(effect->operation_id, *final_observation, SDL_GetTicks64());
                if (authorization.permitted) increment_counter(library_save_authorizations_);
                return authorization;
            });
        // Nothing pumps events, drains MIDI, posts, or calls general observe
        // between the true authorization and this synchronous disk completion.
        (void)library_.complete_save(effect->operation_id, result);
        increment_counter(library_save_completions_);
        const auto microseconds = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - started).count();
        library_last_storage_microseconds_ = microseconds > 0 ? static_cast<std::uint64_t>(microseconds) : 0;
        library_maximum_storage_microseconds_ = std::max(library_maximum_storage_microseconds_, library_last_storage_microseconds_);
        if (final_observation) adopt_library_observation(*final_observation);
        const auto completed = library_.view().operation;
        if (completed) message(completed->reason);
        sync_registration_browser();
        flush_deferred_midi_recovery();
        sync_registration_browser();
    }

    void apply_browser_intent(const std::optional<RegistrationBrowserIntent>& intent) {
        if (intent) {
            switch (intent->kind) {
            case RegistrationBrowserIntentKind::SelectKey: (void)library_.select(intent->key); break;
            case RegistrationBrowserIntentKind::SelectRelative: (void)library_.select_relative(intent->relative_rows); break;
            case RegistrationBrowserIntentKind::SetName: (void)library_.set_name(intent->name); break;
            case RegistrationBrowserIntentKind::SetSaveScope: (void)library_.set_save_scope(intent->scope); break;
            case RegistrationBrowserIntentKind::Refresh: refresh_library(); break;
            case RegistrationBrowserIntentKind::Recall: recall_library_selection(); break;
            case RegistrationBrowserIntentKind::SaveNew: request_named_save(); break;
            case RegistrationBrowserIntentKind::Close: close_registration_browser(); break;
            case RegistrationBrowserIntentKind::ToggleFlat:
                if (ui_.close_parameter_gesture() && capture_owner_ == CaptureOwner::Instrument) release_capture();
                (void)registration_browser_.close_scrollbar_drag();
                if (capture_owner_ == CaptureOwner::Browser) release_capture();
                (void)ui_.set_presentation(ui_.view().presentation == UiPresentation::Dimensional ?
                    UiPresentation::Flat : UiPresentation::Dimensional);
                break;
            }
        }
        // Complete library effects and return the copied state before the next
        // raw input, including caret-only/focus-only browser transitions.
        sync_registration_browser();
    }

    void release_capture() noexcept {
        if (captured_) {
            increment_counter(pointer_capture_.release_calls);
            const int ignored = SDL_CaptureMouse(SDL_FALSE);
            (void)ignored;
            captured_ = false;
        }
        capture_owner_ = CaptureOwner::None;
    }

    void lose_input(UiReleaseReason reason) {
        const bool released = dispatch([&] { return ui_.release_ui(reason); });
        const bool pointer_released = dispatch([&] { return ui_.pointer({UiPointerKind::CaptureLost, {}}); });
        (void)released;
        (void)pointer_released;
        (void)registration_browser_.pointer({UiPointerKind::CaptureLost, {}});
        release_capture();
        sync_registration_browser();
    }

    void check_capture() {
        if (captured_ && (SDL_GetWindowFlags(window_.get()) & SDL_WINDOW_MOUSE_CAPTURE) == 0) {
            increment_counter(pointer_capture_.losses);
            captured_ = false;
            capture_owner_ = CaptureOwner::None;
            const bool released = dispatch([&] { return ui_.pointer({UiPointerKind::CaptureLost, {}}); });
            (void)released;
            (void)registration_browser_.pointer({UiPointerKind::CaptureLost, {}});
            sync_registration_browser();
        }
    }

    [[nodiscard]] bool resize() {
        SDL_GetWindowSize(window_.get(), &window_width_, &window_height_);
        const int width = std::clamp(window_width_, 960, 8192);
        const int height = std::clamp(window_height_, 700, 8192);
        if (width != window_width_ || height != window_height_) {
            SDL_SetWindowSize(window_.get(), width, height);
            SDL_GetWindowSize(window_.get(), &window_width_, &window_height_);
        }
        if (ui_.close_parameter_gesture() && capture_owner_ == CaptureOwner::Instrument) release_capture();
        if (registration_browser_.close_scrollbar_drag() && capture_owner_ == CaptureOwner::Browser) release_capture();
        if (!ui_.resize(static_cast<float>(window_width_), static_cast<float>(window_height_)) ||
            !registration_browser_.resize(static_cast<float>(window_width_), static_cast<float>(window_height_)) ||
            SDL_GetRendererOutputSize(renderer_.get(), &drawable_width_, &drawable_height_) != 0 ||
            drawable_width_ <= 0 || drawable_height_ <= 0 ||
            SDL_RenderSetScale(renderer_.get(), static_cast<float>(drawable_width_) / static_cast<float>(window_width_),
                static_cast<float>(drawable_height_) / static_cast<float>(window_height_)) != 0) {
            fail(std::string("Cannot resize instrument layout: ") + SDL_GetError()); return false;
        }
        sync_registration_browser();
        return true;
    }

    void begin_midi_discovery() {
        if (!midi_discovery_requested_ || midi_discovery_.pending() ||
            midi_discovery_attempted_generation_ == midi_discovery_generation_) return;
        // Attempt each explicitly requested generation once, including a failed
        // thread start. Only reopening the modal requests another generation.
        midi_discovery_attempted_generation_ = midi_discovery_generation_;
        midi_discovery_job_action_revision_ = midi_discovery_action_revision_;
        midi_discovery_previous_status_ = midi_status_;
        std::string error;
        if (midi_discovery_.start(midi_discovery_generation_, error)) {
            increment_counter(midi_discovery_started_);
        } else {
            increment_counter(midi_discovery_failures_);
            midi_status_ = "Cannot enumerate MIDI input ports: " + error;
            fail(midi_status_);
        }
    }

    void accept_midi_discovery(MidiDiscoveryResult result) {
        increment_counter(midi_discovery_completed_);
        const bool current = midi_discovery_requested_ && overlay_ == ViewOverlay::Midi &&
            result.generation == midi_discovery_generation_;
        if (!current) increment_counter(midi_discovery_discarded_);
        // A late discovery must not replace the result of Apply, Disconnect,
        // recovery or a later dialog. Its failure is still retained globally.
        const bool may_update_status = result.generation == midi_discovery_generation_ &&
            midi_discovery_job_action_revision_ == midi_discovery_action_revision_ &&
            midi_status_ == midi_discovery_previous_status_;
        if (!result.success) {
            increment_counter(midi_discovery_failures_);
            const auto error = "Cannot enumerate MIDI input ports: " + result.error;
            if (may_update_status) midi_status_ = error;
            fail(error);
            return;
        }
        if (may_update_status && !midi_input_.active()) {
            midi_status_ = result.ports.empty() ? "No MIDI input ports were found." : "No MIDI input selected.";
        }
        if (!current) return;
        // Preserve the user's current exact-name/No-input selection. A saved
        // name is not automatically opened, and a disappeared name is not
        // replaced by the first enumerated device.
        const std::string selected = selected_midi_port_ > 0 && selected_midi_port_ < midi_choices_.size() ?
            midi_choices_[selected_midi_port_] : std::string{};
        midi_choices_.clear();
        midi_choices_.emplace_back("No input");
        for (auto& port : result.ports) midi_choices_.push_back(std::move(port));
        selected_midi_port_ = 0;
        if (!selected.empty()) {
            const auto found = std::find(midi_choices_.begin() + 1, midi_choices_.end(), selected);
            if (found != midi_choices_.end()) selected_midi_port_ = static_cast<std::size_t>(found - midi_choices_.begin());
        }
        midi_discovery_choices_generation_ = result.generation;
    }

    void poll_midi_discovery() {
        MidiDiscoveryResult result;
        if (midi_discovery_.poll(result)) accept_midi_discovery(std::move(result));
        // A close/reopen while an old query was pending schedules just the
        // newest explicit generation, after the old worker has been reaped.
        begin_midi_discovery();
    }

    void open_overlay(ViewOverlay overlay) {
        if (overlay == ViewOverlay::Registration) { open_registration_browser(); return; }
        if (registration_browser_.is_open()) close_registration_browser();
        lose_input(UiReleaseReason::FocusLost);
        overlay_ = overlay;
        ui_.set_text_entry_active(true);
        modal_focus_ = overlay == ViewOverlay::Help ? 5U : 0U;
        if (overlay == ViewOverlay::Midi) {
            selected_midi_routing_ = midi_routing_;
            selected_midi_expression_ = midi_expression_;
            midi_choices_.clear();
            if (midi_replay_requested()) {
                midi_choices_.emplace_back("Synthetic replay (script controlled)");
                selected_midi_port_ = 0;
                midi_status_ = "Synthetic replay: Apply retains the configured route and calibration; Disconnect retires MIDI owners.";
                message("Synthetic replay uses explicit script connect events. Native MIDI ports are not enumerated.");
                return;
            }
            midi_choices_.emplace_back("No input");
            selected_midi_port_ = 0;
            midi_discovery_choices_generation_ = 0;
            midi_discovery_requested_ = false;
            if (!midi_requested_port_.empty()) {
                midi_choices_.push_back(midi_requested_port_);
                selected_midi_port_ = 1;
            }
            if (midi_shutdown_failed_) {
                midi_status_ = "MIDI shutdown failed; restart the application before using MIDI.";
            } else if (MidiDevice::backend_available()) {
                if (midi_discovery_generation_ == std::numeric_limits<std::uint64_t>::max()) {
                    midi_status_ = "MIDI discovery request identity exhausted; restart the application.";
                    fail(midi_status_);
                } else {
                    ++midi_discovery_generation_;
                    midi_discovery_requested_ = true;
                    begin_midi_discovery();
                }
            } else midi_status_ = "MIDI backend unavailable in this build.";
            message("MIDI: choose a port, distinct channels, and expression endpoints; Apply connects; Disconnect releases MIDI notes.");
            return;
        }
        if (overlay != ViewOverlay::Audio) return;
        selected_config_ = config_;
        const auto current = audio_.info();
        if (current.open) {
            selected_config_.sample_rate = current.sample_rate;
            selected_config_.buffer_frames = current.buffer_frames;
        }
        audio_choices_.clear();
        audio_choices_.emplace_back("Default output");
        std::vector<std::string> names;
        std::string error;
        if (initialize_audio() && AudioDevice::enumerate_output_devices(names, error)) {
            for (auto& name : names) audio_choices_.push_back(std::move(name));
        } else if (!error.empty()) fail(error);
        selected_device_ = 0;
        if (!config_.device_name.empty()) {
            const auto found = std::find(audio_choices_.begin() + 1, audio_choices_.end(), config_.device_name);
            if (found != audio_choices_.end()) selected_device_ = static_cast<std::size_t>(found - audio_choices_.begin());
        }
        message("Audio: Tab selects a control; arrows change values; Enter applies a button; Escape closes.");
    }

    void close_overlay() {
        if (overlay_ == ViewOverlay::Registration) { close_registration_browser(); return; }
        if (overlay_ == ViewOverlay::Midi) midi_discovery_requested_ = false;
        overlay_ = ViewOverlay::None;
        ui_.set_text_entry_active(false);
        // Physical-key records are intentionally retained until their actual Up.
    }

    [[nodiscard]] std::size_t modal_control_count() const noexcept {
        return overlay_ == ViewOverlay::Midi ? 11U : 6U;
    }

    [[nodiscard]] std::array<UiRect, 11> modal_rectangles() const noexcept {
        if (overlay_ == ViewOverlay::Midi) {
            const auto boxes = midi_overlay_layout(ui_.layout().width, ui_.layout().height);
            return {boxes.previous_port, boxes.next_port, boxes.upper_channel,
                    boxes.lower_channel, boxes.pedal_channel, boxes.expression_minimum,
                    boxes.expression_maximum, boxes.expression_direction, boxes.apply, boxes.disconnect, boxes.close};
        }
        const auto boxes = audio_overlay_layout(ui_.layout().width, ui_.layout().height);
        return {boxes.previous_device, boxes.next_device, boxes.sample_rate,
                boxes.buffer_frames, boxes.apply, boxes.close, {}, {}, {}, {}, {}};
    }

    [[nodiscard]] std::uint8_t* selected_midi_channel() noexcept {
        if (modal_focus_ == 2) return &selected_midi_routing_.upper_channel;
        if (modal_focus_ == 3) return &selected_midi_routing_.lower_channel;
        if (modal_focus_ == 4) return &selected_midi_routing_.pedal_channel;
        return nullptr;
    }

    [[nodiscard]] std::uint8_t* selected_midi_endpoint() noexcept {
        if (modal_focus_ == 5) return &selected_midi_expression_.minimum;
        if (modal_focus_ == 6) return &selected_midi_expression_.maximum;
        return nullptr;
    }

    void change_modal_value(int direction) {
        if (overlay_ == ViewOverlay::Midi) {
            if (modal_focus_ <= 1 && !midi_choices_.empty()) {
                selected_midi_port_ = direction < 0 ?
                    (selected_midi_port_ + midi_choices_.size() - 1) % midi_choices_.size() :
                    (selected_midi_port_ + 1) % midi_choices_.size();
            } else if (auto* channel = selected_midi_channel()) {
                *channel = static_cast<std::uint8_t>(direction < 0 ? (*channel == 1 ? 16 : *channel - 1) :
                    (*channel == 16 ? 1 : *channel + 1));
            } else if (auto* endpoint = selected_midi_endpoint()) {
                *endpoint = static_cast<std::uint8_t>(std::clamp(static_cast<int>(*endpoint) +
                    (direction < 0 ? -1 : 1), 0, 127));
            } else if (modal_focus_ == 7) selected_midi_expression_.inverted = !selected_midi_expression_.inverted;
            return;
        }
        if (modal_focus_ <= 1 && !audio_choices_.empty()) {
            selected_device_ = direction < 0 ? (selected_device_ + audio_choices_.size() - 1) % audio_choices_.size() :
                (selected_device_ + 1) % audio_choices_.size();
        } else if (modal_focus_ == 2) cycle_value(selected_config_.sample_rate, kSampleRates, direction);
        else if (modal_focus_ == 3) cycle_value(selected_config_.buffer_frames, kBufferSizes, direction);
    }

    void activate_modal() {
        if (overlay_ == ViewOverlay::Midi) {
            if (modal_focus_ == 10) { close_overlay(); return; }
            if (modal_focus_ < 8) { change_modal_value(modal_focus_ == 0 ? -1 : 1); return; }
            if (modal_focus_ == 9) {
                increment_counter(midi_discovery_action_revision_);
                retire_midi("MIDI disconnected by request. MIDI owners are being released.");
                midi_requested_port_.clear();
                selected_midi_port_ = 0;
                if (!midi_shutdown_failed_) {
                    if (midi_replay_requested()) {
                        midi_status_ = "Synthetic replay disconnected. Only a later script connect event can open input.";
                    } else {
                        midi_status_ = midi_retirement_waiting_ ?
                            "MIDI disconnected; waiting for scoped release acknowledgment." : "No MIDI input selected.";
                    }
                }
                return;
            }
            // Invalid selection must be reported even for script-owned input,
            // and before discovery revisions or the active transport change.
            if (!validate_midi_settings(selected_midi_routing_, selected_midi_expression_)) return;
            if (midi_replay_requested()) {
                const bool requested = request_midi({}, selected_midi_routing_, selected_midi_expression_);
                (void)requested;
                return;
            }
            if (selected_midi_port_ >= midi_choices_.size()) return;
            std::string port = selected_midi_port_ == 0 ? std::string{} : midi_choices_[selected_midi_port_];
            if (!port.empty() && (midi_discovery_choices_generation_ == 0 ||
                                  midi_discovery_choices_generation_ != midi_discovery_generation_)) {
                message("Wait for MIDI input discovery before connecting a port. No input and Disconnect remain available.");
                return;
            }
            if (!port.empty() && std::count(midi_choices_.begin() + 1, midi_choices_.end(), port) != 1) {
                midi_status_ = "The selected MIDI name is ambiguous. Reopen MIDI settings after resolving duplicate names.";
                fail(midi_status_);
                return;
            }
            increment_counter(midi_discovery_action_revision_);
            const bool requested = request_midi(std::move(port), selected_midi_routing_, selected_midi_expression_);
            (void)requested;
            return; // Keep the selected configuration and connection result reviewable.
        }
        if (overlay_ == ViewOverlay::Help || modal_focus_ == 5) { close_overlay(); return; }
        if (modal_focus_ < 4) { change_modal_value(modal_focus_ == 0 ? -1 : 1); return; }
        pending_save_.reset();
        lose_input(UiReleaseReason::FocusLost);
        retire_midi("MIDI disconnected for audio restart. Apply MIDI settings to reconnect.");
        close_audio(); // Joins callbacks, then reports Stop, before any Prepare.
        observe(); // Includes every control actually applied before the join.
        selected_config_.device_name = selected_device_ == 0 ? std::string{} : audio_choices_[selected_device_];
        if (open_audio(selected_config_)) {
            message_restore_pending("Audio restarted. " + intended_reason_ + ". Notes released and source phase reset.");
            close_overlay();
        }
    }

    void modal_key(const UiKeyInput& input) {
        if (input.repeat || input.control || input.alt || input.meta) return;
        if (input.key == UiKey::Escape) { close_overlay(); return; }
        if (overlay_ == ViewOverlay::Help) {
            if (input.key == UiKey::Enter || input.key == UiKey::Space) close_overlay();
            return;
        }
        if (input.key == UiKey::Tab) {
            const auto count = modal_control_count();
            modal_focus_ = input.shift ? (modal_focus_ + count - 1) % count : (modal_focus_ + 1) % count;
        } else if (input.key == UiKey::Enter || input.key == UiKey::Space) activate_modal();
        else if (input.key == UiKey::Left || input.key == UiKey::Down) change_modal_value(-1);
        else if (input.key == UiKey::Right || input.key == UiKey::Up) change_modal_value(1);
        else if (input.key == UiKey::Home || input.key == UiKey::End) {
            const bool end = input.key == UiKey::End;
            if (overlay_ == ViewOverlay::Midi) {
                if (modal_focus_ <= 1 && !midi_choices_.empty()) {
                    selected_midi_port_ = end ? midi_choices_.size() - 1 : 0;
                } else if (auto* channel = selected_midi_channel()) *channel = end ? 16 : 1;
                else if (auto* endpoint = selected_midi_endpoint()) *endpoint = end ? 127 : 0;
                else if (modal_focus_ == 7) selected_midi_expression_.inverted = end;
                return;
            }
            if (modal_focus_ <= 1) selected_device_ = end ? audio_choices_.size() - 1 : 0;
            else if (modal_focus_ == 2) selected_config_.sample_rate = end ? kSampleRates.back() : kSampleRates.front();
            else if (modal_focus_ == 3) selected_config_.buffer_frames = end ? kBufferSizes.back() : kBufferSizes.front();
        }
    }

    void handle_key(const SDL_KeyboardEvent& event) {
        const auto modifiers = event.keysym.mod;
        const UiKeyInput input{ui_key(event.keysym.scancode), event.type == SDL_KEYDOWN, event.repeat != 0,
            (modifiers & KMOD_SHIFT) != 0, (modifiers & KMOD_CTRL) != 0,
            (modifiers & KMOD_ALT) != 0, (modifiers & KMOD_GUI) != 0};
        const auto previous_overlay = overlay_;
        const auto physical = static_cast<std::size_t>(event.keysym.scancode);
        const bool fresh = input.down && !input.repeat && physical < shortcut_keys_down_.size() &&
            !shortcut_keys_down_[physical];
        if (fresh && previous_overlay == ViewOverlay::None && !input.control && !input.alt && !input.meta &&
            (input.key == UiKey::F4 || input.key == UiKey::F5 || input.key == UiKey::F6 || input.key == UiKey::F7) &&
            ui_.close_parameter_gesture() && capture_owner_ == CaptureOwner::Instrument) release_capture();
        const bool accepted = dispatch([&] { return ui_.key(input); }); // Up precedes every modal/modifier/focus gate.
        (void)accepted;
        // Both physical namespaces see actual releases even after Close. A
        // pre-held shortcut or semantic/modifier change is never a fresh Down.
        if (physical < shortcut_keys_down_.size()) shortcut_keys_down_[physical] = input.down;
        const RegistrationBrowserKeyInput browser_input{
            browser_key(event.keysym.scancode, input.control || input.meta),
            static_cast<std::uint16_t>(physical < kRegistrationBrowserPhysicalKeyCount ? physical :
                                       kRegistrationBrowserPhysicalKeyCount),
            input.down, input.repeat, input.shift, input.control, input.alt, input.meta};
        std::unique_ptr<char, decltype(&SDL_free)> clipboard(nullptr, &SDL_free);
        std::string_view paste;
        if (fresh && previous_overlay == ViewOverlay::Registration && !input.alt &&
            browser_input.key == RegistrationBrowserKey::Paste && registration_browser_.text_input_active()) {
            clipboard.reset(SDL_GetClipboardText());
            if (clipboard) {
                // A 49-byte prefix is already an invalid whole edit. Do not
                // scan or copy an unbounded clipboard, and never trim to fit.
                std::size_t size = 0;
                while (size <= kRegistrationLibraryMaxNameBytes && clipboard.get()[size] != '\0') ++size;
                paste = std::string_view{clipboard.get(), size};
            }
        }
        apply_browser_intent(registration_browser_.key(browser_input, paste));
        if (!input.down) return;
        if (previous_overlay == ViewOverlay::Registration) {
            if (replay_requested()) record_replay_observation(SDL_GetTicks64() - replay_started_);
            return;
        }
        if (fresh && !input.alt && (input.control || input.meta) && event.keysym.scancode == SDL_SCANCODE_R &&
            (previous_overlay == ViewOverlay::None || previous_overlay == ViewOverlay::Help)) {
            open_registration_browser();
            if (replay_requested()) record_replay_observation(SDL_GetTicks64() - replay_started_);
            return; // Opening event was recorded while closed and is consumed once.
        }
        if (previous_overlay != ViewOverlay::None) {
            // Legacy dialogs accept each non-repeat navigation event. Their
            // modifier policy lives in modal_key; the browser gate is above.
            modal_key(input);
            if (replay_requested()) record_replay_observation(SDL_GetTicks64() - replay_started_);
            return;
        }
        if (!fresh || input.alt) return;
        if (input.control || input.meta) {
            if (event.keysym.scancode == SDL_SCANCODE_S) request_save();
            else if (event.keysym.scancode == SDL_SCANCODE_O) load_state();
            else if (event.keysym.scancode == SDL_SCANCODE_COMMA) open_overlay(ViewOverlay::Audio);
            else if (event.keysym.scancode == SDL_SCANCODE_M) open_overlay(ViewOverlay::Midi);
        } else if (event.keysym.scancode == SDL_SCANCODE_SLASH && input.shift) open_overlay(ViewOverlay::Help);
        if (replay_requested()) record_replay_observation(SDL_GetTicks64() - replay_started_);
    }

    void handle_event(const SDL_Event& event) {
        if (!options_.input_script.empty() && replay_.acknowledge(event)) {
            // Paint a changed semantic view before the next synchronous resize.
            // Resize-only prefixes still share the bounded 256-event drain.
            const auto& view = ui_.view();
            const bool semantic_view_painted = last_painted_ &&
                last_painted_->workspace == view.workspace &&
                last_painted_->presentation == view.presentation &&
                last_painted_->overlay == overlay_;
            if (running_ && semantic_view_painted) {
                const bool pumped = pump_replay(SDL_GetTicks64() - replay_started_);
                (void)pumped;
            }
            return;
        }
        if (event.type == SDL_QUIT) { lose_input(UiReleaseReason::WindowClosing); running_ = false; return; }
        if (event.type == SDL_KEYUP) { handle_key(event.key); return; }
        if (event.type == SDL_KEYDOWN && event.key.windowID == SDL_GetWindowID(window_.get())) {
            handle_key(event.key); return;
        }
        if (event.type == SDL_TEXTINPUT && event.text.windowID == SDL_GetWindowID(window_.get())) {
            if (!browser_text_input_active_) return;
            const auto* end = std::find(event.text.text, event.text.text + sizeof(event.text.text), '\0');
            apply_browser_intent(registration_browser_.text_input(
                std::string_view{event.text.text, static_cast<std::size_t>(end - event.text.text)}));
            return;
        }
        if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) {
            const UiPointerInput input{UiPointerKind::Up,
                {static_cast<float>(event.button.x), static_cast<float>(event.button.y)}};
            const bool released = dispatch([&] { return ui_.pointer(input); }); // Original owner first, even over/after Close.
            (void)released;
            apply_browser_intent(registration_browser_.pointer(input));
            release_capture();
            return;
        }
        if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT &&
            event.button.windowID == SDL_GetWindowID(window_.get())) {
            const UiPoint point{static_cast<float>(event.button.x), static_cast<float>(event.button.y)};
            const UiPointerInput input{UiPointerKind::Down, point};
            const auto previous_overlay = overlay_;
            if (previous_overlay == ViewOverlay::Registration) {
                const bool accepted = dispatch([&] { return ui_.pointer(input); }); // Records suppression; emits no note.
                (void)accepted;
                std::optional<std::size_t> name_byte;
                if (drawing_ && registration_browser_.layout().name.contains(point)) {
                    name_byte = browser_name_byte_at(*drawing_, registration_browser_.layout(),
                        registration_browser_.view(), point.x);
                }
                apply_browser_intent(registration_browser_.pointer(input,
                    (SDL_GetModState() & KMOD_SHIFT) != 0, name_byte));
                if (registration_browser_.view().scrollbar_dragging && !captured_) {
                    increment_counter(pointer_capture_.attempts);
                    captured_ = SDL_CaptureMouse(SDL_TRUE) == 0;
                    if (captured_) {
                        increment_counter(pointer_capture_.successes);
                        capture_owner_ = CaptureOwner::Browser;
                    } else {
                        const bool released = dispatch([&] { return ui_.pointer({UiPointerKind::CaptureLost, point}); });
                        (void)released;
                        apply_browser_intent(registration_browser_.pointer({UiPointerKind::CaptureLost, point}));
                    }
                }
            } else if (previous_overlay != ViewOverlay::None) {
                // The pre-existing Audio/MIDI/Help policy remains unchanged;
                // the browser still records this real primary press while closed.
                apply_browser_intent(registration_browser_.pointer(input));
                const auto rectangles = modal_rectangles();
                const std::size_t first = overlay_ == ViewOverlay::Help ? 5U : 0U;
                for (std::size_t index = first; index < modal_control_count(); ++index) {
                    if (rectangles[index].contains(point)) {
                        modal_focus_ = index;
                        activate_modal();
                        if (replay_requested()) record_replay_observation(SDL_GetTicks64() - replay_started_);
                        break;
                    }
                }
            } else {
                // A browser press remains physically held through Close. An
                // ignored duplicate Down must not request native capture: its
                // refusal would invent a loss and clear that suppression.
                const bool fresh_pointer_down = !ui_.pointer_press_active();
                bool capture_succeeded = false;
                if (fresh_pointer_down) {
                    increment_counter(pointer_capture_.attempts);
                    capture_succeeded = SDL_CaptureMouse(SDL_TRUE) == 0;
                    if (capture_succeeded) increment_counter(pointer_capture_.successes);
                    captured_ = capture_succeeded;
                    capture_owner_ = captured_ ? CaptureOwner::Instrument : CaptureOwner::None;
                }
                const bool accepted = dispatch([&] { return ui_.pointer(input); });
                (void)accepted;
                apply_browser_intent(registration_browser_.pointer(input));
                if (fresh_pointer_down && !capture_succeeded) {
                    const bool released = dispatch([&] { return ui_.pointer({UiPointerKind::CaptureLost, point}); });
                    (void)released;
                    apply_browser_intent(registration_browser_.pointer({UiPointerKind::CaptureLost, point}));
                } else if (fresh_pointer_down && !ui_.view().pointer_captured) release_capture();
            }
            // A header click can open the modal before another event in this
            // drain moves focus. Preserve that opening just like a key-down.
            if (!options_.input_script.empty()) {
                const bool recorded = record_replay_ui_observation(SDL_GetTicks64() - replay_started_);
                (void)recorded;
            }
            return;
        }
        if (event.type == SDL_MOUSEMOTION &&
            event.motion.windowID == SDL_GetWindowID(window_.get())) {
            const UiPointerInput input{UiPointerKind::Move,
                {static_cast<float>(event.motion.x), static_cast<float>(event.motion.y)}};
            if (overlay_ == ViewOverlay::None || overlay_ == ViewOverlay::Registration) {
                const bool accepted = dispatch([&] { return ui_.pointer(input); });
                (void)accepted;
            }
            apply_browser_intent(registration_browser_.pointer(input));
            return;
        }
        if (event.type == SDL_MOUSEWHEEL && event.wheel.windowID == SDL_GetWindowID(window_.get())) {
            int x = 0;
            int y = 0;
#if SDL_VERSION_ATLEAST(2, 26, 0)
            x = event.wheel.mouseX;
            y = event.wheel.mouseY;
#else
            (void)SDL_GetMouseState(&x, &y);
#endif
            float steps = -static_cast<float>(event.wheel.y);
            if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) steps = -steps;
            registration_browser_.wheel({static_cast<float>(x), static_cast<float>(y)}, steps);
            sync_registration_browser();
            return;
        }
        if (event.type == SDL_WINDOWEVENT && event.window.windowID == SDL_GetWindowID(window_.get())) {
            switch (event.window.event) {
            case SDL_WINDOWEVENT_CLOSE: lose_input(UiReleaseReason::WindowClosing); running_ = false; break;
            case SDL_WINDOWEVENT_FOCUS_LOST:
            case SDL_WINDOWEVENT_HIDDEN:
            case SDL_WINDOWEVENT_MINIMIZED:
                window_input_active_ = false;
                lose_input(UiReleaseReason::FocusLost);
                break;
            case SDL_WINDOWEVENT_FOCUS_GAINED:
                window_input_active_ = true;
                sync_registration_browser();
                break;
            case SDL_WINDOWEVENT_SIZE_CHANGED:
            case SDL_WINDOWEVENT_DISPLAY_CHANGED:
                if (!resize()) { fatal_failure_ = true; running_ = false; }
                break;
            default: break;
            }
        } else if (event.type == SDL_AUDIODEVICEREMOVED && audio_.is_removed_by(event.adevice)) {
            lose_input(UiReleaseReason::FocusLost);
            retire_midi("MIDI disconnected after audio-device removal. Apply MIDI settings after restarting audio.");
            close_audio();
            observe();
            fail("No Audio: an output device was removed. Open AUDIO settings to restart.");
        } else if (event.type == SDL_RENDER_DEVICE_RESET) {
            drawing_.reset();
            drawing_ = std::make_unique<Drawing>(renderer_.get());
            std::string error;
            if (!drawing_->initialize(error)) {
                fail("Cannot restore renderer textures: " + error); fatal_failure_ = true; running_ = false;
            }
        }
    }

    void monitor_audio() {
        if (!audio_.is_running()) return;
        const auto diagnostics = audio_.diagnostics();
        const auto now = SDL_GetTicks64();
        if (diagnostics.callback_count != last_callback_count_) {
            last_callback_count_ = diagnostics.callback_count;
            last_callback_time_ = now;
        }
        const bool fault = diagnostics.render_failures > handled_render_failures_ ||
            diagnostics.format_failures > handled_format_failures_ ||
            diagnostics.nonfinite_failures > handled_nonfinite_failures_;
        const bool stalled = now - last_callback_time_ >= kCallbackWatchdogMilliseconds;
        if (!fault && !stalled) return;
        handled_render_failures_ = diagnostics.render_failures;
        handled_format_failures_ = diagnostics.format_failures;
        handled_nonfinite_failures_ = diagnostics.nonfinite_failures;
        lose_input(UiReleaseReason::FocusLost);
        retire_midi("MIDI disconnected after audio failure. Apply MIDI settings after restarting audio.");
        close_audio();
        observe();
        fail(stalled ? "No Audio: no callback progress for two seconds. Open AUDIO settings to restart." :
            "No Audio: callback output failed validation. Open AUDIO settings to restart.");
    }

    void send_smoke_key(bool down) {
        SDL_Event event{};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.type = event.type;
        event.key.windowID = SDL_GetWindowID(window_.get());
        event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
        event.key.keysym.scancode = SDL_SCANCODE_A;
        event.key.keysym.sym = SDLK_a;
        event.key.keysym.mod = KMOD_NONE;
        if (SDL_PushEvent(&event) != 1) {
            fail(std::string("Cannot submit smoke key event: ") + SDL_GetError());
            fatal_failure_ = true;
        } else if (down) smoke_on_sent_ = true;
        else smoke_off_sent_ = true;
    }

    void advance_smoke(std::uint64_t elapsed) {
        if (!smoke_on_sent_ && elapsed >= 30 && elapsed < options_.smoke_ms / 2U &&
            audio_.is_running() && snapshot_.running && !ui_.view().controls_pending) send_smoke_key(true);
        if (smoke_on_sent_ && !smoke_off_sent_ && elapsed >= (options_.smoke_ms * 2U) / 3U) send_smoke_key(false);
    }

    [[nodiscard]] bool render_frame(std::uint64_t elapsed) {
        if (!drawing_) return false;
        if (status_until_ != 0 && SDL_GetTicks64() >= status_until_) {
            status_.clear();
            status_until_ = 0;
            restore_status_pending_ = false;
        }
        const auto device = audio_.info();
        const auto diagnostics = audio_.diagnostics();
        const auto midi_device = midi_.device.info();
        const std::string replay_status = midi_replay_requested() ? "Synthetic replay: " + midi_status_ : std::string{};
        InstrumentViewInfo information{device.running, device.sample_rate, device.buffer_frames,
            device.driver, device.device_name, status_, diagnostics.overrange_samples,
            overlay_ == ViewOverlay::Registration ? ViewOverlay::None : overlay_, audio_choices_,
            selected_device_, selected_config_.sample_rate, selected_config_.buffer_frames};
        information.midi_available = midi_replay_requested() || MidiDevice::backend_available();
        information.midi_open = !midi_replay_requested() && midi_.device.is_open() && midi_input_.active();
        information.midi_backend = midi_replay_requested() ? "Synthetic replay" : MidiDevice::backend_name();
        information.midi_port = midi_replay_requested() ?
            (midi_replay_.connected ? "Synthetic replay (active)" : "Synthetic replay (disconnected)") :
            std::string_view{midi_device.port_name};
        const bool discovering = overlay_ == ViewOverlay::Midi && midi_discovery_requested_ &&
            (midi_discovery_.pending() || midi_discovery_attempted_generation_ != midi_discovery_generation_);
        information.midi_status = midi_replay_requested() ? std::string_view{replay_status} : discovering ?
            "Searching MIDI inputs. Playing resumes when this dialog closes; No input and Disconnect remain available." :
            std::string_view{midi_status_};
        information.midi_choices = midi_choices_;
        information.selected_midi_port = selected_midi_port_;
        information.selected_midi_channels = {selected_midi_routing_.upper_channel,
            selected_midi_routing_.lower_channel, selected_midi_routing_.pedal_channel};
        information.selected_midi_expression = selected_midi_expression_;
        information.midi_expression_active = midi_input_.active();
        if (midi_input_.active()) information.active_midi_expression = midi_input_.expression_calibration();
        information.midi_reconnect_pending = pending_midi_open_.has_value();
        information.midi_messages = midi_input_.diagnostics().packets;
        const auto inspection = make_inspection_document(profile_, ui_.view(),
            {snapshot_available_, snapshot_read_succeeded_});
        information.inspection = &inspection;
        paint_instrument(*drawing_, ui_, information);
        if (overlay_ == ViewOverlay::Registration) {
            paint_registration_browser(*drawing_, registration_browser_.layout(),
                registration_browser_.view(), ui_.view().presentation);
        } else if (overlay_ != ViewOverlay::None) {
            drawing_->outline(modal_rectangles()[modal_focus_], kUiFocusCyan, 2.0F);
        }
        if (SDL_RenderFlush(renderer_.get()) != 0) {
            fail(std::string("Cannot render instrument: ") + SDL_GetError()); return false;
        }
        ++render_count_;
        record_painted_presentation(elapsed, inspection);
        // Keys were painted from this main-thread copy. A queued key-up does
        // not change that frame, even if the callback has since applied it.
        const auto& painted = ui_.view().applied;
        constexpr std::size_t middle_c_index = 60 - kMinManualMidiNote;
        const bool smoke_capture = smoke_held_observed_ && painted.held_keys[0][middle_c_index];
        const bool last_chance = options_.smoke_ms != 0 && elapsed >= options_.smoke_ms;
        const bool replay_capture = replay_requested() &&
            (options_.input_script.empty() || replay_completed_) &&
            (!midi_replay_requested() || midi_replay_.completed);
        if (!options_.screenshot.empty() && !screenshot_attempted_ &&
            (replay_capture || (!replay_requested() &&
                (options_.smoke_ms == 0 || smoke_capture || last_chance)))) {
            screenshot_attempted_ = true;
            std::string error;
            // The backbuffer is defined here; RenderPresent invalidates it.
            screenshot_written_ = drawing_->save_bmp(cli::path_text(options_.screenshot), error);
            if (screenshot_written_) screenshot_presentation_ = last_painted_;
            screenshot_while_held_ = screenshot_written_ && (smoke_capture || (replay_capture && any_held(painted)));
            if (!screenshot_written_) { fail("Cannot save screenshot: " + error); fatal_failure_ = true; }
        }
        SDL_RenderPresent(renderer_.get());
        return true;
    }

    struct PendingSave {
        ControlSnapshot controls;
        std::uint64_t recoveries;
        std::uint64_t rejections;
        std::uint64_t discards;
        std::uint64_t sequence;
        std::uint64_t deadline;
    };

    Options options_;
    RuntimeProfile profile_;
    Session session_;
    AudioDevice audio_; // Destruction precedes Session.
    MidiLifetime midi_; // The sole inbox outlives its backend, including quarantine.
    MidiDiscovery midi_discovery_; // Own query object; joined after audio stops at shutdown.
    MidiInput midi_input_;
    MidiReplayState midi_replay_;
    UiModel ui_;
    LibraryModel library_;
    RegistrationBrowserModel registration_browser_;
    std::unique_ptr<SDL_Window, WindowDeleter> window_;
    std::unique_ptr<SDL_Renderer, RendererDeleter> renderer_;
    std::unique_ptr<Drawing> drawing_; // Font textures precede renderer/window destruction.
    ScriptedInput replay_; // The window outlives its replay helper.
    std::vector<ReplayObservation> replay_observations_;
    std::vector<ReplayUiObservation> replay_ui_observations_;
    std::vector<PresentationObservation> presentation_observations_;
    std::vector<LibraryDiagnosticObservation> library_observations_;
    std::optional<PresentationObservation> last_painted_;
    std::optional<PresentationObservation> screenshot_presentation_;
    std::optional<PresentationObservation> presentation_before_shutdown_;
    PointerCaptureCounters pointer_capture_{};
    CaptureOwner capture_owner_{CaptureOwner::None};
    std::array<bool, kRegistrationBrowserPhysicalKeyCount> shortcut_keys_down_{};
    AudioDeviceConfig config_;
    AudioDeviceConfig selected_config_;
    std::optional<ControlSnapshot> intended_controls_;
    IntendedOrigin intended_origin_{IntendedOrigin::Startup};
    std::string intended_reason_{"Startup controls require a fresh post-Start acknowledgment"};
    std::filesystem::path library_root_;
    std::string library_root_reason_;
    std::string library_before_shutdown_;
    ControlSnapshot retained_controls_{};
    SessionSnapshot snapshot_{};
    SessionSnapshot replay_before_shutdown_{};
    ControlSnapshot replay_desired_controls_{};
    bool replay_snapshot_available_{false};
    bool replay_controls_pending_{false};
    bool replay_save_pending_{false};
    std::optional<PendingSave> pending_save_;
    std::optional<MidiRequest> pending_midi_open_;
    AudioDeviceInfo audio_before_close_{};
    AudioDeviceDiagnostics final_diagnostics_{};
    MidiDeviceInfo midi_before_shutdown_{};
    MidiDeviceInfo midi_final_info_{};
    MidiDeviceDiagnostics midi_final_device_{};
    MidiInboxDiagnostics midi_final_inbox_{};
    MidiInputDiagnostics midi_final_input_{};
    MidiRouting midi_routing_{};
    MidiRouting selected_midi_routing_{};
    MidiExpressionCalibration midi_expression_{};
    MidiExpressionCalibration selected_midi_expression_{};
    std::optional<MidiExpressionCalibration> midi_expression_before_shutdown_;
    std::vector<std::string> audio_choices_;
    std::vector<std::string> midi_choices_;
    std::string midi_requested_port_;
    std::string midi_status_{"No MIDI input selected."};
    std::string midi_discovery_previous_status_;
    std::string status_;
    std::string last_error_;
    std::string renderer_name_;
    std::string video_driver_;
    ViewOverlay overlay_{ViewOverlay::None};
    std::size_t selected_device_{0};
    std::size_t selected_midi_port_{0};
    std::size_t midi_maximum_drain_{0};
    std::size_t midi_final_pending_{0};
    std::size_t modal_focus_{0};
    std::uint64_t last_control_sequence_{0};
    std::uint64_t last_submitted_sequence_{0};
    std::uint64_t replay_last_submitted_sequence_{0};
    std::uint64_t replay_started_{0};
    std::uint64_t replay_accepted_note_on_{0};
    std::uint64_t replay_accepted_note_off_{0};
    std::uint64_t device_starts_{0};
    std::uint64_t intended_sequence_{0};
    std::uint64_t intended_revision_{0};
    std::uint64_t library_submission_results_{0};
    std::uint64_t library_control_intents_{0};
    std::uint64_t library_control_posts_{0};
    std::uint64_t submission_failures_{0};
    std::uint64_t library_prepares_{0};
    std::uint64_t library_starts_{0};
    std::uint64_t library_stops_{0};
    std::uint64_t library_save_effects_{0};
    std::uint64_t library_save_authorizations_{0};
    std::uint64_t library_save_completions_{0};
    std::uint64_t library_last_storage_microseconds_{0};
    std::uint64_t library_maximum_storage_microseconds_{0};
    std::uint64_t last_callback_count_{0};
    std::uint64_t last_callback_time_{0};
    std::uint64_t handled_render_failures_{0};
    std::uint64_t handled_format_failures_{0};
    std::uint64_t handled_nonfinite_failures_{0};
    std::uint64_t status_until_{0};
    std::uint64_t error_count_{0};
    std::uint64_t render_count_{0};
    std::uint64_t midi_last_poll_{0};
    std::uint64_t midi_retirements_{0};
    std::uint64_t midi_fault_retirements_{0};
    std::uint64_t midi_session_recoveries_{0};
    std::uint64_t midi_open_failures_{0};
    std::uint64_t midi_submit_failures_{0};
    std::uint64_t midi_release_batches_{0};
    std::uint64_t midi_release_commands_{0};
    std::uint64_t midi_release_sequence_{0};
    std::uint64_t midi_retirement_recovery_{0};
    std::uint64_t midi_parameter_messages_{0};
    std::uint64_t midi_discovery_generation_{0};
    std::uint64_t midi_discovery_attempted_generation_{0};
    std::uint64_t midi_discovery_choices_generation_{0};
    std::uint64_t midi_discovery_action_revision_{0};
    std::uint64_t midi_discovery_job_action_revision_{0};
    std::uint64_t midi_discovery_started_{0};
    std::uint64_t midi_discovery_completed_{0};
    std::uint64_t midi_discovery_discarded_{0};
    std::uint64_t midi_discovery_failures_{0};
    std::uint32_t midi_retired_faults_{0};
    SessionStatus midi_last_submit_status_{SessionStatus::Ok};
    int window_width_{0};
    int window_height_{0};
    int drawable_width_{0};
    int drawable_height_{0};
    float maximum_observed_peak_{0.0F};
    bool initial_from_file_{false};
    bool commands_enabled_{false};
    bool running_{true};
    bool midi_discovery_requested_{false};
    bool midi_discovery_pending_before_shutdown_{false};
    bool captured_{false};
    bool library_root_resolved_{false};
    bool library_observations_truncated_{false};
    bool browser_text_input_active_{false};
    bool window_input_active_{true};
    bool intended_superseded_{false};
    bool restore_status_pending_{false};
    bool deferred_midi_recovery_{false};
    bool snapshot_available_{false};
    bool snapshot_read_succeeded_{false};
    bool presentation_observations_truncated_{false};
    bool fatal_failure_{false};
    bool screenshot_attempted_{false};
    bool screenshot_written_{false};
    bool screenshot_while_held_{false};
    bool smoke_on_sent_{false};
    bool smoke_off_sent_{false};
    bool smoke_held_observed_{false};
    bool smoke_release_observed_{false};
    bool smoke_completed_{false};
    bool smoke_passed_{false};
    bool replay_completed_{false};
    bool replay_passed_{false};
    bool replay_final_acknowledged_{false};
    bool replay_finalized_{false};
    bool replay_observations_truncated_{false};
    bool replay_ui_observations_truncated_{false};
    bool midi_retirement_waiting_{false};
    bool midi_release_failed_{false};
    bool midi_shutdown_failed_{false};
    bool midi_startup_failed_{false};
    bool midi_active_before_shutdown_{false};
    bool midi_final_quiescent_{true};
    bool midi_native_requested_{false};
};

int run_application(int argc, char** argv) {
    Options options;
    std::string error;
    if (!parse_options(argc, argv, options, error)) {
        std::cerr << "hammond_standalone: " << error << '\n';
        return 2;
    }
    if (options.help) { print_help(); return 0; }
    if (options.list_midi) {
        std::cout << "MIDI backend: " << MidiDevice::backend_name() << '\n';
        std::vector<std::string> names;
        if (!MidiDevice::enumerate_input_ports(names, error)) {
            std::cerr << "hammond_standalone: " << error << '\n';
            return 1;
        }
        std::cout << "Default input: none; select an exact name with --midi-port or MIDI settings\n";
        if (names.empty()) std::cout << "No MIDI input ports found.\n";
        for (std::size_t index = 0; index < names.size(); ++index) {
            std::cout << index + 1 << ": " << names[index] << '\n';
        }
        return 0;
    }
    SDL_SetMainReady();
    const SdlLifetime sdl;
    if (options.list_audio) {
        if (SDL_Init(SDL_INIT_AUDIO) != 0) {
            std::cerr << "hammond_standalone: Cannot initialize audio: " << SDL_GetError() << '\n'; return 1;
        }
        std::vector<std::string> names;
        if (!AudioDevice::enumerate_output_devices(names, error)) { std::cerr << error << '\n'; return 1; }
        const char* driver = SDL_GetCurrentAudioDriver();
        std::cout << "SDL audio driver: " << (driver != nullptr ? driver : "unknown")
                  << "\nDefault output: omit --device\n";
        for (std::size_t index = 0; index < names.size(); ++index) std::cout << index + 1 << ": " << names[index] << '\n';
        return 0;
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_EVENTS) != 0) {
        std::cerr << "hammond_standalone: Cannot initialize video: " << SDL_GetError() << '\n'; return 1;
    }
    // Desktop SDL starts text input with video. This application enables it
    // only while the registration Name field owns focused native text entry.
    SDL_StopTextInput();
    RuntimeProfile profile;
    std::istringstream input{std::string{vst3::kEmbeddedProfileText}};
    if (!load_runtime_profile(input, profile, error)) {
        std::cerr << "hammond_standalone: Cannot load embedded nominal profile: " << error << '\n'; return 1;
    }
    Application application{std::move(options), std::move(profile)};
    if (!application.initialize()) return 1;
    return application.run();
}

int guarded_application(int argc, char** argv) {
    try { return run_application(argc, argv); }
    catch (const std::exception& error) {
        std::cerr << "hammond_standalone: " << error.what() << '\n';
        return 1;
    } catch (...) {
        std::cerr << "hammond_standalone: Unexpected application failure\n";
        return 1;
    }
}

} // namespace
} // namespace hammond::standalone

#ifdef _WIN32
int wmain(int argc, wchar_t* argv[]) {
    return hammond::cli::run_windows(argc, argv, &hammond::standalone::guarded_application,
                                    "hammond_standalone");
}
#else
int main(int argc, char* argv[]) {
    return hammond::standalone::guarded_application(argc, argv);
}
#endif
