#include "hammond/ProductionParams.h"
#include "hammond/ControlStateIO.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <istream>
#include <sstream>
#include <string>

namespace hammond {
namespace {

constexpr std::array<ExtendedParameterDescriptor, kExtendedParameterCount> kDescriptors{{
    {5001, "tonewheel.model", "Tonewheel Model", "", 0.0, 2.0, 0.0, 2},
    {5002, "console.keyclick", "Keyclick Level", "%", 0.0, 1.0, 0.45, 0},
    {5003, "tonewheel.leakage", "Tonewheel Leakage", "%", 0.0, 1.0, 0.30, 0},
    {5004, "console.tap_loading", "Tap Loading", "%", 0.0, 1.0, 0.35, 0},
    {5005, "pedal.sustain", "Pedal Sustain", "%", 0.0, 1.0, 0.25, 0},
    {5006, "scanner.mode", "Vibrato/Chorus Mode", "", 0.0, 5.0, 5.0, 5},
    {5007, "scanner.upper", "Vibrato Upper", "", 0.0, 1.0, 0.0, 1},
    {5008, "scanner.lower", "Vibrato Lower", "", 0.0, 1.0, 0.0, 1},
    {5009, "ao28.enabled", "AO-28 Preamp", "", 0.0, 1.0, 1.0, 1},
    {5010, "ao28.drive", "AO-28 Drive", "%", 0.0, 1.0, 0.25, 0},
    {5011, "ao28.swell_contour", "Swell Contour", "", 0.0, 1.0, 1.0, 1},
    {5012, "reverb.spring.enabled", "Spring Reverb", "", 0.0, 1.0, 1.0, 1},
    {5013, "reverb.spring.mix", "Spring Mix", "%", 0.0, 1.0, 0.20, 0},
    {5014, "reverb.spring.decay", "Spring Decay", "%", 0.0, 1.0, 0.45, 0},
    {5015, "leslie.enabled", "Leslie Cabinet", "", 0.0, 1.0, 1.0, 1},
    {5016, "leslie.model", "Leslie Model", "", 0.0, 1.0, 0.0, 1},
    {5017, "leslie.speed", "Leslie Speed", "", 0.0, 2.0, 0.0, 2},
    {5018, "leslie.amp_drive", "Leslie 6550 Drive", "%", 0.0, 1.0, 0.30, 0},
    {5019, "leslie.horn_drum_balance", "Horn/Drum Balance", "%", 0.0, 1.0, 0.50, 0},
    {5020, "leslie.rise_time", "Rotor Rise Time", "%", 0.0, 1.0, 0.50, 0},
    {5021, "leslie.fall_time", "Rotor Fall Time", "%", 0.0, 1.0, 0.50, 0},
    {5022, "leslie.mic_distance", "Mic Distance", "%", 0.0, 1.0, 0.35, 0},
    {5023, "leslie.mic_spread", "Mic Spread", "%", 0.0, 1.0, 0.75, 0},
    {5024, "reverb.room.enabled", "Room Ambience", "", 0.0, 1.0, 0.0, 1},
    {5025, "reverb.room.mix", "Room Mix", "%", 0.0, 1.0, 0.18, 0},
    {5026, "reverb.room.size", "Room Size", "%", 0.0, 1.0, 0.50, 0},
    {5027, "eq.enabled", "Master EQ", "", 0.0, 1.0, 0.0, 1},
    {5028, "eq.low_db", "EQ Low", "dB", -12.0, 12.0, 0.0, 0},
    {5029, "eq.mid_db", "EQ Mid", "dB", -12.0, 12.0, 0.0, 0},
    {5030, "eq.high_db", "EQ High", "dB", -12.0, 12.0, 0.0, 0},
    {5031, "output.gain_db", "Output Gain", "dB", -24.0, 12.0, 0.0, 0},
    {5032, "output.limiter", "Output Limiter", "", 0.0, 1.0, 1.0, 1},
    {5033, "dsp.oversampling", "Oversampling", "", 0.0, 2.0, 1.0, 2},
    {5034, "dsp.dry_bypass", "Dry Bypass Mode", "", 0.0, 1.0, 0.0, 1},
    {5035, "midi.split.enabled", "MIDI Split", "", 0.0, 1.0, 0.0, 1},
    {5036, "midi.split.note", "MIDI Split Note", "", 36.0, 96.0, 60.0, 60},
    {5037, "organ.ageing", "Organ Ageing", "%", 0.0, 1.0, 0.25, 0},
    {5038, "organ.noise", "Noise Floor", "%", 0.0, 1.0, 0.25, 0},
    {5039, "organ.serial", "Organ Serial", "", 0.0, 127.0, 0.0, 127},
    {5040, "organ.generator_run", "Generator Motor", "", 0.0, 1.0, 1.0, 1},
}};

[[nodiscard]] bool unit_finite(double value) noexcept {
    return std::isfinite(value) && value >= 0.0 && value <= 1.0;
}

[[nodiscard]] bool range_finite(double value, double lo, double hi) noexcept {
    return std::isfinite(value) && value >= lo && value <= hi;
}

[[nodiscard]] std::uint32_t discrete_step(double normalized, std::uint32_t step_count) noexcept {
    const double scaled = std::clamp(normalized, 0.0, 1.0) * static_cast<double>(step_count);
    const auto rounded = static_cast<std::uint32_t>(std::floor(scaled + 0.5));
    return std::min(rounded, step_count);
}

[[nodiscard]] bool parse_double_strict(std::string_view token, double& out) noexcept {
    if (token.empty()) return false;
    std::string copy(token);
    char* end = nullptr;
    const double val = std::strtod(copy.c_str(), &end);
    if (end != copy.c_str() + copy.size() || !std::isfinite(val)) return false;
    out = val;
    return true;
}

[[nodiscard]] bool parse_uint_strict(std::string_view token, std::uint32_t& out) noexcept {
    if (token.empty()) return false;
    std::uint32_t val = 0;
    const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), val);
    if (ec != std::errc{} || ptr != token.data() + token.size()) return false;
    out = val;
    return true;
}

} // namespace

bool is_valid_extended_settings(const ExtendedSettings& s) noexcept {
    return static_cast<std::uint8_t>(s.tonewheel_model) <= 2 &&
           unit_finite(s.keyclick_level) &&
           unit_finite(s.leakage_level) &&
           unit_finite(s.ageing) &&
           unit_finite(s.noise_floor) &&
           s.organ_serial <= 127 &&
           unit_finite(s.tap_loading) &&
           unit_finite(s.pedal_sustain) &&
           is_valid_scanner_mode(s.scanner_mode) &&
           unit_finite(s.ao28_drive) &&
           unit_finite(s.spring_reverb_mix) &&
           unit_finite(s.spring_reverb_decay) &&
           static_cast<std::uint8_t>(s.leslie_model) <= 1 &&
           static_cast<std::uint8_t>(s.leslie_speed) <= 2 &&
           unit_finite(s.leslie_amp_drive) &&
           unit_finite(s.leslie_horn_drum_balance) &&
           unit_finite(s.leslie_rise_time) &&
           unit_finite(s.leslie_fall_time) &&
           unit_finite(s.leslie_mic_distance) &&
           unit_finite(s.leslie_mic_spread) &&
           unit_finite(s.room_reverb_mix) &&
           unit_finite(s.room_reverb_size) &&
           range_finite(s.eq_low_db, -12.0, 12.0) &&
           range_finite(s.eq_mid_db, -12.0, 12.0) &&
           range_finite(s.eq_high_db, -12.0, 12.0) &&
           range_finite(s.output_gain_db, -24.0, 12.0) &&
           static_cast<std::uint8_t>(s.oversampling) <= 2 &&
           s.midi_split_note >= kMinManualMidiNote &&
           s.midi_split_note <= kMaxManualMidiNote &&
           static_cast<std::uint8_t>(s.midi_controller_map) <= 3;
}

bool is_valid_production_controls(const ProductionControls& controls) noexcept {
    return is_valid_control_snapshot(controls.console) &&
           is_valid_extended_settings(controls.extended);
}

std::span<const ExtendedParameterDescriptor, kExtendedParameterCount>
extended_parameter_descriptors() noexcept {
    return kDescriptors;
}

bool is_extended_parameter_id(std::uint32_t id) noexcept {
    return id >= kExtendedParameterIdBase &&
           id < kExtendedParameterIdBase + static_cast<std::uint32_t>(kExtendedParameterCount);
}

bool extended_parameter_descriptor(
    std::uint32_t id, ExtendedParameterDescriptor& destination) noexcept {
    if (!is_extended_parameter_id(id)) return false;
    destination = kDescriptors[id - kExtendedParameterIdBase];
    return true;
}

bool extended_plain_to_normalized(
    std::uint32_t id, double plain, double& destination) noexcept {
    ExtendedParameterDescriptor desc{};
    if (!extended_parameter_descriptor(id, desc) || !std::isfinite(plain)) return false;
    if (plain < desc.minimum || plain > desc.maximum) return false;
    const double span = desc.maximum - desc.minimum;
    if (span <= 0.0) return false;
    if (desc.step_count > 0) {
        const double offset = plain - desc.minimum;
        if (std::trunc(offset) != offset) return false;
        destination = offset / static_cast<double>(desc.step_count);
    } else {
        destination = (plain - desc.minimum) / span;
    }
    destination = std::clamp(destination, 0.0, 1.0);
    return true;
}

bool extended_normalized_to_plain(
    std::uint32_t id, double normalized, double& destination) noexcept {
    ExtendedParameterDescriptor desc{};
    if (!extended_parameter_descriptor(id, desc) || !unit_finite(normalized)) return false;
    if (desc.step_count > 0) {
        destination = desc.minimum + static_cast<double>(discrete_step(normalized, desc.step_count));
    } else {
        destination = desc.minimum + normalized * (desc.maximum - desc.minimum);
    }
    return true;
}

bool apply_extended_parameter(
    ExtendedSettings& s, std::uint32_t id, double normalized) noexcept {
    double plain = 0.0;
    if (!extended_normalized_to_plain(id, normalized, plain)) return false;
    switch (static_cast<ExtendedParamId>(id)) {
    case ExtendedParamId::TonewheelModel:
        s.tonewheel_model = static_cast<TonewheelModel>(static_cast<std::uint8_t>(plain));
        return true;
    case ExtendedParamId::KeyclickLevel: s.keyclick_level = plain; return true;
    case ExtendedParamId::LeakageLevel: s.leakage_level = plain; return true;
    case ExtendedParamId::TapLoading: s.tap_loading = plain; return true;
    case ExtendedParamId::PedalSustain: s.pedal_sustain = plain; return true;
    case ExtendedParamId::ScannerMode:
        s.scanner_mode = static_cast<ScannerMode>(static_cast<std::uint8_t>(plain));
        return true;
    case ExtendedParamId::VibratoUpper: s.vibrato_upper = plain >= 0.5; return true;
    case ExtendedParamId::VibratoLower: s.vibrato_lower = plain >= 0.5; return true;
    case ExtendedParamId::Ao28Enabled: s.ao28_enabled = plain >= 0.5; return true;
    case ExtendedParamId::Ao28Drive: s.ao28_drive = plain; return true;
    case ExtendedParamId::Ao28SwellContour: s.ao28_swell_contour = plain >= 0.5; return true;
    case ExtendedParamId::SpringReverbEnabled: s.spring_reverb_enabled = plain >= 0.5; return true;
    case ExtendedParamId::SpringReverbMix: s.spring_reverb_mix = plain; return true;
    case ExtendedParamId::SpringReverbDecay: s.spring_reverb_decay = plain; return true;
    case ExtendedParamId::LeslieEnabled: s.leslie_enabled = plain >= 0.5; return true;
    case ExtendedParamId::LeslieModel:
        s.leslie_model = static_cast<LeslieModel>(static_cast<std::uint8_t>(plain));
        return true;
    case ExtendedParamId::LeslieSpeed:
        s.leslie_speed = static_cast<LeslieSpeed>(static_cast<std::uint8_t>(plain));
        return true;
    case ExtendedParamId::LeslieAmpDrive: s.leslie_amp_drive = plain; return true;
    case ExtendedParamId::LeslieHornDrumBalance: s.leslie_horn_drum_balance = plain; return true;
    case ExtendedParamId::LeslieRiseTime: s.leslie_rise_time = plain; return true;
    case ExtendedParamId::LeslieFallTime: s.leslie_fall_time = plain; return true;
    case ExtendedParamId::LeslieMicDistance: s.leslie_mic_distance = plain; return true;
    case ExtendedParamId::LeslieMicSpread: s.leslie_mic_spread = plain; return true;
    case ExtendedParamId::RoomReverbEnabled: s.room_reverb_enabled = plain >= 0.5; return true;
    case ExtendedParamId::RoomReverbMix: s.room_reverb_mix = plain; return true;
    case ExtendedParamId::RoomReverbSize: s.room_reverb_size = plain; return true;
    case ExtendedParamId::EqEnabled: s.eq_enabled = plain >= 0.5; return true;
    case ExtendedParamId::EqLowDb: s.eq_low_db = plain; return true;
    case ExtendedParamId::EqMidDb: s.eq_mid_db = plain; return true;
    case ExtendedParamId::EqHighDb: s.eq_high_db = plain; return true;
    case ExtendedParamId::OutputGainDb: s.output_gain_db = plain; return true;
    case ExtendedParamId::LimiterEnabled: s.limiter_enabled = plain >= 0.5; return true;
    case ExtendedParamId::Oversampling:
        s.oversampling = static_cast<OversamplingFactor>(static_cast<std::uint8_t>(plain));
        return true;
    case ExtendedParamId::DryBypassMode: s.dry_bypass_mode = plain >= 0.5; return true;
    case ExtendedParamId::MidiSplitEnabled: s.midi_split_enabled = plain >= 0.5; return true;
    case ExtendedParamId::MidiSplitNote:
        s.midi_split_note = static_cast<std::uint8_t>(plain);
        return true;
    case ExtendedParamId::Ageing: s.ageing = plain; return true;
    case ExtendedParamId::NoiseFloor: s.noise_floor = plain; return true;
    case ExtendedParamId::OrganSerial:
        s.organ_serial = static_cast<std::uint8_t>(plain);
        return true;
    case ExtendedParamId::GeneratorRun: s.generator_run = plain >= 0.5; return true;
    }
    return false;
}

bool read_extended_parameter(
    const ExtendedSettings& s, std::uint32_t id, double& normalized) noexcept {
    double plain = 0.0;
    switch (static_cast<ExtendedParamId>(id)) {
    case ExtendedParamId::TonewheelModel: plain = static_cast<double>(s.tonewheel_model); break;
    case ExtendedParamId::KeyclickLevel: plain = s.keyclick_level; break;
    case ExtendedParamId::LeakageLevel: plain = s.leakage_level; break;
    case ExtendedParamId::TapLoading: plain = s.tap_loading; break;
    case ExtendedParamId::PedalSustain: plain = s.pedal_sustain; break;
    case ExtendedParamId::ScannerMode: plain = static_cast<double>(s.scanner_mode); break;
    case ExtendedParamId::VibratoUpper: plain = s.vibrato_upper ? 1.0 : 0.0; break;
    case ExtendedParamId::VibratoLower: plain = s.vibrato_lower ? 1.0 : 0.0; break;
    case ExtendedParamId::Ao28Enabled: plain = s.ao28_enabled ? 1.0 : 0.0; break;
    case ExtendedParamId::Ao28Drive: plain = s.ao28_drive; break;
    case ExtendedParamId::Ao28SwellContour: plain = s.ao28_swell_contour ? 1.0 : 0.0; break;
    case ExtendedParamId::SpringReverbEnabled: plain = s.spring_reverb_enabled ? 1.0 : 0.0; break;
    case ExtendedParamId::SpringReverbMix: plain = s.spring_reverb_mix; break;
    case ExtendedParamId::SpringReverbDecay: plain = s.spring_reverb_decay; break;
    case ExtendedParamId::LeslieEnabled: plain = s.leslie_enabled ? 1.0 : 0.0; break;
    case ExtendedParamId::LeslieModel: plain = static_cast<double>(s.leslie_model); break;
    case ExtendedParamId::LeslieSpeed: plain = static_cast<double>(s.leslie_speed); break;
    case ExtendedParamId::LeslieAmpDrive: plain = s.leslie_amp_drive; break;
    case ExtendedParamId::LeslieHornDrumBalance: plain = s.leslie_horn_drum_balance; break;
    case ExtendedParamId::LeslieRiseTime: plain = s.leslie_rise_time; break;
    case ExtendedParamId::LeslieFallTime: plain = s.leslie_fall_time; break;
    case ExtendedParamId::LeslieMicDistance: plain = s.leslie_mic_distance; break;
    case ExtendedParamId::LeslieMicSpread: plain = s.leslie_mic_spread; break;
    case ExtendedParamId::RoomReverbEnabled: plain = s.room_reverb_enabled ? 1.0 : 0.0; break;
    case ExtendedParamId::RoomReverbMix: plain = s.room_reverb_mix; break;
    case ExtendedParamId::RoomReverbSize: plain = s.room_reverb_size; break;
    case ExtendedParamId::EqEnabled: plain = s.eq_enabled ? 1.0 : 0.0; break;
    case ExtendedParamId::EqLowDb: plain = s.eq_low_db; break;
    case ExtendedParamId::EqMidDb: plain = s.eq_mid_db; break;
    case ExtendedParamId::EqHighDb: plain = s.eq_high_db; break;
    case ExtendedParamId::OutputGainDb: plain = s.output_gain_db; break;
    case ExtendedParamId::LimiterEnabled: plain = s.limiter_enabled ? 1.0 : 0.0; break;
    case ExtendedParamId::Oversampling: plain = static_cast<double>(s.oversampling); break;
    case ExtendedParamId::DryBypassMode: plain = s.dry_bypass_mode ? 1.0 : 0.0; break;
    case ExtendedParamId::MidiSplitEnabled: plain = s.midi_split_enabled ? 1.0 : 0.0; break;
    case ExtendedParamId::MidiSplitNote: plain = static_cast<double>(s.midi_split_note); break;
    case ExtendedParamId::Ageing: plain = s.ageing; break;
    case ExtendedParamId::NoiseFloor: plain = s.noise_floor; break;
    case ExtendedParamId::OrganSerial: plain = static_cast<double>(s.organ_serial); break;
    case ExtendedParamId::GeneratorRun: plain = s.generator_run ? 1.0 : 0.0; break;
    default: return false;
    }
    return extended_plain_to_normalized(id, plain, normalized);
}

std::string format_extended_parameter(std::uint32_t id, double normalized) {
    double plain = 0.0;
    if (!extended_normalized_to_plain(id, normalized, plain)) return {};
    char buf[64]{};
    switch (static_cast<ExtendedParamId>(id)) {
    case ExtendedParamId::TonewheelModel: {
        const auto m = static_cast<TonewheelModel>(static_cast<std::uint8_t>(plain));
        return m == TonewheelModel::Vintage1958 ? "Vintage 1958"
             : m == TonewheelModel::RecappedClean ? "Recapped Clean" : "Aged/Gritty";
    }
    case ExtendedParamId::ScannerMode:
        return std::string(scanner_mode_name(static_cast<ScannerMode>(static_cast<std::uint8_t>(plain))));
    case ExtendedParamId::LeslieModel:
        return plain < 0.5 ? "Leslie 122" : "Leslie 147";
    case ExtendedParamId::LeslieSpeed: {
        const auto sp = static_cast<LeslieSpeed>(static_cast<std::uint8_t>(plain));
        return sp == LeslieSpeed::Slow ? "Slow" : sp == LeslieSpeed::Stop ? "Stop" : "Fast";
    }
    case ExtendedParamId::Oversampling: {
        const auto os = static_cast<OversamplingFactor>(static_cast<std::uint8_t>(plain));
        return os == OversamplingFactor::X1 ? "1x" : os == OversamplingFactor::X2 ? "2x" : "4x";
    }
    case ExtendedParamId::MidiSplitNote: {
        static constexpr std::array<const char*, 12> kNotes{
            "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        const int note = static_cast<int>(plain);
        const int octave = (note / 12) - 1;
        std::snprintf(buf, sizeof(buf), "%s%d", kNotes[static_cast<std::size_t>(note % 12)], octave);
        return buf;
    }
    case ExtendedParamId::OrganSerial:
        std::snprintf(buf, sizeof(buf), "#%.0f", plain);
        return buf;
    case ExtendedParamId::VibratoUpper:
    case ExtendedParamId::VibratoLower:
    case ExtendedParamId::Ao28Enabled:
    case ExtendedParamId::Ao28SwellContour:
    case ExtendedParamId::SpringReverbEnabled:
    case ExtendedParamId::LeslieEnabled:
    case ExtendedParamId::RoomReverbEnabled:
    case ExtendedParamId::EqEnabled:
    case ExtendedParamId::LimiterEnabled:
    case ExtendedParamId::DryBypassMode:
    case ExtendedParamId::MidiSplitEnabled:
    case ExtendedParamId::GeneratorRun:
        return plain >= 0.5 ? "On" : "Off";
    case ExtendedParamId::EqLowDb:
    case ExtendedParamId::EqMidDb:
    case ExtendedParamId::EqHighDb:
    case ExtendedParamId::OutputGainDb:
        std::snprintf(buf, sizeof(buf), "%+.1f dB", plain);
        return buf;
    default:
        std::snprintf(buf, sizeof(buf), "%.0f%%", plain * 100.0);
        return buf;
    }
}

bool serialize_production_controls(
    const ProductionControls& controls, std::string& destination, std::string& error) {
    if (&destination == &error) return false;
    if (!is_valid_production_controls(controls)) {
        error = "Invalid production controls";
        return false;
    }
    std::string console_text;
    std::string console_error;
    if (!serialize_controls(controls.console, console_text, console_error)) {
        error = console_error;
        return false;
    }
    // Replace leading "B3CONTROLS4\n" with "B3CONTROLS5\n" and append extended section.
    constexpr std::string_view kV4Header = "B3CONTROLS4\n";
    if (console_text.compare(0, kV4Header.size(), kV4Header) != 0) {
        error = "Unexpected console control header";
        return false;
    }
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "B3CONTROLS5\n";
    out << console_text.substr(kV4Header.size());
    out << "extended_begin\n";
    const auto& s = controls.extended;
    out << std::setprecision(17);
    out << "tonewheel_model " << static_cast<unsigned>(s.tonewheel_model) << '\n';
    out << "keyclick_level " << s.keyclick_level << '\n';
    out << "leakage_level " << s.leakage_level << '\n';
    out << "tap_loading " << s.tap_loading << '\n';
    out << "pedal_sustain " << s.pedal_sustain << '\n';
    out << "scanner_mode " << static_cast<unsigned>(s.scanner_mode) << '\n';
    out << "vibrato_upper " << (s.vibrato_upper ? 1U : 0U) << '\n';
    out << "vibrato_lower " << (s.vibrato_lower ? 1U : 0U) << '\n';
    out << "ao28_enabled " << (s.ao28_enabled ? 1U : 0U) << '\n';
    out << "ao28_drive " << s.ao28_drive << '\n';
    out << "ao28_swell_contour " << (s.ao28_swell_contour ? 1U : 0U) << '\n';
    out << "spring_reverb_enabled " << (s.spring_reverb_enabled ? 1U : 0U) << '\n';
    out << "spring_reverb_mix " << s.spring_reverb_mix << '\n';
    out << "spring_reverb_decay " << s.spring_reverb_decay << '\n';
    out << "leslie_enabled " << (s.leslie_enabled ? 1U : 0U) << '\n';
    out << "leslie_model " << static_cast<unsigned>(s.leslie_model) << '\n';
    out << "leslie_speed " << static_cast<unsigned>(s.leslie_speed) << '\n';
    out << "leslie_amp_drive " << s.leslie_amp_drive << '\n';
    out << "leslie_horn_drum_balance " << s.leslie_horn_drum_balance << '\n';
    out << "leslie_rise_time " << s.leslie_rise_time << '\n';
    out << "leslie_fall_time " << s.leslie_fall_time << '\n';
    out << "leslie_mic_distance " << s.leslie_mic_distance << '\n';
    out << "leslie_mic_spread " << s.leslie_mic_spread << '\n';
    out << "room_reverb_enabled " << (s.room_reverb_enabled ? 1U : 0U) << '\n';
    out << "room_reverb_mix " << s.room_reverb_mix << '\n';
    out << "room_reverb_size " << s.room_reverb_size << '\n';
    out << "eq_enabled " << (s.eq_enabled ? 1U : 0U) << '\n';
    out << "eq_low_db " << s.eq_low_db << '\n';
    out << "eq_mid_db " << s.eq_mid_db << '\n';
    out << "eq_high_db " << s.eq_high_db << '\n';
    out << "output_gain_db " << s.output_gain_db << '\n';
    out << "limiter_enabled " << (s.limiter_enabled ? 1U : 0U) << '\n';
    out << "oversampling " << static_cast<unsigned>(s.oversampling) << '\n';
    out << "dry_bypass_mode " << (s.dry_bypass_mode ? 1U : 0U) << '\n';
    out << "midi_split_enabled " << (s.midi_split_enabled ? 1U : 0U) << '\n';
    out << "midi_split_note " << static_cast<unsigned>(s.midi_split_note) << '\n';
    out << "midi_controller_map " << static_cast<unsigned>(s.midi_controller_map) << '\n';
    out << "ageing " << s.ageing << '\n';
    out << "noise_floor " << s.noise_floor << '\n';
    out << "organ_serial " << static_cast<unsigned>(s.organ_serial) << '\n';
    if (s.host_bypass) out << "host_bypass 1\n";
    if (!s.generator_run) out << "generator_run 0\n";
    out << "extended_end\n";
    destination = out.str();
    error.clear();
    return true;
}

bool parse_production_controls(
    std::istream& input, ProductionControls& destination, std::string& error) {
    std::string raw;
    raw.reserve(1024);
    char chunk[1024];
    while (input.read(chunk, sizeof(chunk)) || input.gcount() > 0) {
        const auto count = static_cast<std::size_t>(input.gcount());
        if (raw.size() + count > kMaxProductionControlStateBytes) {
            error = "Production control state exceeds size limit";
            return false;
        }
        raw.append(chunk, count);
        if (input.eof()) break;
    }
    if (input.bad()) {
        error = "Input stream read error";
        return false;
    }

    constexpr std::string_view kV5Header = "B3CONTROLS5\n";
    if (raw.compare(0, kV5Header.size(), kV5Header) != 0) {
        // Delegate legacy B3CONTROLS1-4 streams cleanly; preserve caller's extended settings.
        std::istringstream legacy_stream(raw);
        ControlSnapshot legacy_console{};
        if (!parse_controls(legacy_stream, legacy_console, error)) {
            return false;
        }
        destination.console = legacy_console;
        error.clear();
        return true;
    }

    constexpr std::string_view kMarker = "extended_begin\n";
    const auto marker_pos = raw.find(kMarker, kV5Header.size());
    if (marker_pos == std::string::npos) {
        error = "Missing extended_begin section in B3CONTROLS5";
        return false;
    }

    std::string v4_payload = "B3CONTROLS4\n";
    v4_payload.append(raw.data() + kV5Header.size(), marker_pos - kV5Header.size());
    std::istringstream console_stream(v4_payload);
    ProductionControls candidate{};
    if (!parse_controls(console_stream, candidate.console, error)) {
        return false;
    }

    std::istringstream ext_stream(raw.substr(marker_pos + kMarker.size()));
    std::string line;
    bool saw_end = false;
    while (std::getline(ext_stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "extended_end") {
            saw_end = true;
            break;
        }
        const auto space = line.find(' ');
        if (space == std::string::npos) {
            error = "Malformed extended setting line";
            return false;
        }
        const std::string_view key(line.data(), space);
        const std::string_view val(line.data() + space + 1, line.size() - space - 1);
        double dval = 0.0;
        std::uint32_t uval = 0;
        auto& s = candidate.extended;
        if (key == "tonewheel_model" && parse_uint_strict(val, uval) && uval <= 2) {
            s.tonewheel_model = static_cast<TonewheelModel>(uval);
        } else if (key == "keyclick_level" && parse_double_strict(val, dval)) {
            s.keyclick_level = dval;
        } else if (key == "leakage_level" && parse_double_strict(val, dval)) {
            s.leakage_level = dval;
        } else if (key == "tap_loading" && parse_double_strict(val, dval)) {
            s.tap_loading = dval;
        } else if (key == "pedal_sustain" && parse_double_strict(val, dval)) {
            s.pedal_sustain = dval;
        } else if (key == "scanner_mode" && parse_uint_strict(val, uval) && uval <= 5) {
            s.scanner_mode = static_cast<ScannerMode>(uval);
        } else if (key == "vibrato_upper" && parse_uint_strict(val, uval) && uval <= 1) {
            s.vibrato_upper = uval != 0;
        } else if (key == "vibrato_lower" && parse_uint_strict(val, uval) && uval <= 1) {
            s.vibrato_lower = uval != 0;
        } else if (key == "ao28_enabled" && parse_uint_strict(val, uval) && uval <= 1) {
            s.ao28_enabled = uval != 0;
        } else if (key == "ao28_drive" && parse_double_strict(val, dval)) {
            s.ao28_drive = dval;
        } else if (key == "ao28_swell_contour" && parse_uint_strict(val, uval) && uval <= 1) {
            s.ao28_swell_contour = uval != 0;
        } else if (key == "spring_reverb_enabled" && parse_uint_strict(val, uval) && uval <= 1) {
            s.spring_reverb_enabled = uval != 0;
        } else if (key == "spring_reverb_mix" && parse_double_strict(val, dval)) {
            s.spring_reverb_mix = dval;
        } else if (key == "spring_reverb_decay" && parse_double_strict(val, dval)) {
            s.spring_reverb_decay = dval;
        } else if (key == "leslie_enabled" && parse_uint_strict(val, uval) && uval <= 1) {
            s.leslie_enabled = uval != 0;
        } else if (key == "leslie_model" && parse_uint_strict(val, uval) && uval <= 1) {
            s.leslie_model = static_cast<LeslieModel>(uval);
        } else if (key == "leslie_speed" && parse_uint_strict(val, uval) && uval <= 2) {
            s.leslie_speed = static_cast<LeslieSpeed>(uval);
        } else if (key == "leslie_amp_drive" && parse_double_strict(val, dval)) {
            s.leslie_amp_drive = dval;
        } else if (key == "leslie_horn_drum_balance" && parse_double_strict(val, dval)) {
            s.leslie_horn_drum_balance = dval;
        } else if (key == "leslie_rise_time" && parse_double_strict(val, dval)) {
            s.leslie_rise_time = dval;
        } else if (key == "leslie_fall_time" && parse_double_strict(val, dval)) {
            s.leslie_fall_time = dval;
        } else if (key == "leslie_mic_distance" && parse_double_strict(val, dval)) {
            s.leslie_mic_distance = dval;
        } else if (key == "leslie_mic_spread" && parse_double_strict(val, dval)) {
            s.leslie_mic_spread = dval;
        } else if (key == "room_reverb_enabled" && parse_uint_strict(val, uval) && uval <= 1) {
            s.room_reverb_enabled = uval != 0;
        } else if (key == "room_reverb_mix" && parse_double_strict(val, dval)) {
            s.room_reverb_mix = dval;
        } else if (key == "room_reverb_size" && parse_double_strict(val, dval)) {
            s.room_reverb_size = dval;
        } else if (key == "eq_enabled" && parse_uint_strict(val, uval) && uval <= 1) {
            s.eq_enabled = uval != 0;
        } else if (key == "eq_low_db" && parse_double_strict(val, dval)) {
            s.eq_low_db = dval;
        } else if (key == "eq_mid_db" && parse_double_strict(val, dval)) {
            s.eq_mid_db = dval;
        } else if (key == "eq_high_db" && parse_double_strict(val, dval)) {
            s.eq_high_db = dval;
        } else if (key == "output_gain_db" && parse_double_strict(val, dval)) {
            s.output_gain_db = dval;
        } else if (key == "limiter_enabled" && parse_uint_strict(val, uval) && uval <= 1) {
            s.limiter_enabled = uval != 0;
        } else if (key == "oversampling" && parse_uint_strict(val, uval) && uval <= 2) {
            s.oversampling = static_cast<OversamplingFactor>(uval);
        } else if (key == "generator_run" && parse_uint_strict(val, uval) && uval <= 1) {
            s.generator_run = uval != 0;
        } else if (key == "dry_bypass_mode" && parse_uint_strict(val, uval) && uval <= 1) {
            s.dry_bypass_mode = uval != 0;
        } else if (key == "host_bypass" && parse_uint_strict(val, uval) && uval <= 1) {
            s.host_bypass = uval != 0;
        } else if (key == "midi_split_enabled" && parse_uint_strict(val, uval) && uval <= 1) {
            s.midi_split_enabled = uval != 0;
        } else if (key == "midi_split_note" && parse_uint_strict(val, uval) &&
                   uval >= kMinManualMidiNote && uval <= kMaxManualMidiNote) {
            s.midi_split_note = static_cast<std::uint8_t>(uval);
        } else if (key == "midi_controller_map" && parse_uint_strict(val, uval) && uval <= 3) {
            s.midi_controller_map = static_cast<MidiControllerMap>(uval);
        } else if (key == "ageing" && parse_double_strict(val, dval)) {
            s.ageing = dval;
        } else if (key == "noise_floor" && parse_double_strict(val, dval)) {
            s.noise_floor = dval;
        } else if (key == "organ_serial" && parse_uint_strict(val, uval) && uval <= 127) {
            s.organ_serial = static_cast<std::uint8_t>(uval);
        } else {
            error = "Unknown or invalid extended setting: " + std::string(key);
            return false;
        }
    }
    if (!saw_end || !is_valid_production_controls(candidate)) {
        error = "Incomplete or invalid B3CONTROLS5 stream";
        return false;
    }
    destination = candidate;
    error.clear();
    return true;
}

} // namespace hammond
