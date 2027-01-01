#pragma once

#include "hammond/ControlState.h"
#include "hammond/ParameterBridge.h"
#include "hammond/ScannerRotor.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <span>
#include <string>
#include <string_view>

namespace hammond {

inline constexpr std::size_t kExtendedParameterCount = 40;
inline constexpr std::size_t kTotalProductionParameterCount =
    kParameterCount + kExtendedParameterCount;
inline constexpr std::uint32_t kExtendedParameterIdBase = 5001;
inline constexpr std::size_t kMaxProductionControlStateBytes = 16 * 1024;

enum class TonewheelModel : std::uint8_t {
    Vintage1958 = 0,
    RecappedClean = 1,
    AgedGritty = 2,
};

enum class LeslieModel : std::uint8_t {
    Model122 = 0,
    Model147 = 1,
};

enum class LeslieSpeed : std::uint8_t {
    Slow = 0,
    Stop = 1,
    Fast = 2,
};

enum class OversamplingFactor : std::uint8_t {
    X1 = 0,
    X2 = 1,
    X4 = 2,
};

enum class MidiControllerMap : std::uint8_t {
    GeneralMidi = 0,
    HammondXkSk = 1,
    NordElectro = 2,
    CrumarMojo = 3,
};

// Additive extended DSP, Rotary, FX, and Playability settings.
// All fields are value-typed and real-time safe (no dynamic allocation).
// When dry_bypass_mode is true, ProductionEngine bypasses all M3-extra/M4/M5/M6/M7/FX
// stages to produce exact nominal dry output compatible with legacy fixtures.
struct ExtendedSettings {
    // Tonewheel & Console Character (M2/M3)
    TonewheelModel tonewheel_model{TonewheelModel::Vintage1958};
    double keyclick_level{0.45};   // 0..1 (0 = ideal instant contacts)
    double leakage_level{0.30};    // 0..1 (tonewheel crosstalk & hum)
    double tap_loading{0.35};      // 0..1 (transformer busbar rob)
    double pedal_sustain{0.25};    // 0..1 (pedal decay/sustain)

    // Instrument ageing and noise floor
    double ageing{0.25};           // 0..1 component drift from factory values
    double noise_floor{0.25};      // 0..1 hum, motor noise and hiss (0 = none)
    std::uint8_t organ_serial{0};  // 0..127, picks one organ's tolerances

    // Motor switch: off lets the tonewheels run down, on spins them up.
    bool generator_run{true};

    // Vibrato / Chorus Scanner (M4)
    ScannerMode scanner_mode{ScannerMode::C3};
    bool vibrato_upper{false};
    bool vibrato_lower{false};

    // AO-28 Tube Preamp & Swell Contour (M5)
    bool ao28_enabled{true};
    double ao28_drive{0.25};       // 0..1
    bool ao28_swell_contour{true};

    // Hammond Spring Reverb (Pre-Leslie)
    bool spring_reverb_enabled{true};
    double spring_reverb_mix{0.20};   // 0..1
    double spring_reverb_decay{0.45}; // 0..1

    // Leslie 122 / 147 Rotary Speaker (M6/M7)
    bool leslie_enabled{true};
    LeslieModel leslie_model{LeslieModel::Model122};
    LeslieSpeed leslie_speed{LeslieSpeed::Slow};
    double leslie_amp_drive{0.30};         // 0..1 (6550 push-pull drive)
    double leslie_horn_drum_balance{0.50}; // 0..1 (0 = drum, 0.5 = balanced, 1 = horn)
    double leslie_rise_time{0.50};         // 0..1 (0.5x..2.0x authentic inertia)
    double leslie_fall_time{0.50};         // 0..1 (0.5x..2.0x authentic inertia)
    double leslie_mic_distance{0.35};      // 0..1 (close 0.3m .. room 1.5m)
    double leslie_mic_spread{0.75};        // 0..1 (mono .. wide stereo)

    // Post-Leslie Studio Polish
    bool room_reverb_enabled{false};
    double room_reverb_mix{0.18};  // 0..1
    double room_reverb_size{0.50}; // 0..1
    bool eq_enabled{false};
    double eq_low_db{0.0};         // -12..+12 dB
    double eq_mid_db{0.0};         // -12..+12 dB
    double eq_high_db{0.0};        // -12..+12 dB
    double output_gain_db{0.0};    // -24..+12 dB
    bool limiter_enabled{true};

    // Quality & Playability
    OversamplingFactor oversampling{OversamplingFactor::X2};
    bool dry_bypass_mode{false};
    // Host bypass, saved with plugin state only when on. Not a parameter here.
    bool host_bypass{false};
    bool midi_split_enabled{false};
    std::uint8_t midi_split_note{60}; // 36..96 (C4 default)
    MidiControllerMap midi_controller_map{MidiControllerMap::GeneralMidi};

    [[nodiscard]] bool operator==(const ExtendedSettings&) const noexcept = default;
};

struct ProductionControls {
    ControlSnapshot console{};
    ExtendedSettings extended{};

    [[nodiscard]] bool operator==(const ProductionControls&) const noexcept = default;
};

struct ExtendedParameterDescriptor {
    std::uint32_t id{0};
    std::string_view path{};
    std::string_view title{};
    std::string_view unit{};
    double minimum{0.0};
    double maximum{1.0};
    double default_plain{0.0};
    std::uint32_t step_count{0}; // 0 = continuous

    [[nodiscard]] bool operator==(const ExtendedParameterDescriptor&) const noexcept = default;
};

// Enumerated IDs for the 40 additive parameters (5001..5040).
enum class ExtendedParamId : std::uint32_t {
    TonewheelModel = 5001,
    KeyclickLevel = 5002,
    LeakageLevel = 5003,
    TapLoading = 5004,
    PedalSustain = 5005,
    ScannerMode = 5006,
    VibratoUpper = 5007,
    VibratoLower = 5008,
    Ao28Enabled = 5009,
    Ao28Drive = 5010,
    Ao28SwellContour = 5011,
    SpringReverbEnabled = 5012,
    SpringReverbMix = 5013,
    SpringReverbDecay = 5014,
    LeslieEnabled = 5015,
    LeslieModel = 5016,
    LeslieSpeed = 5017,
    LeslieAmpDrive = 5018,
    LeslieHornDrumBalance = 5019,
    LeslieRiseTime = 5020,
    LeslieFallTime = 5021,
    LeslieMicDistance = 5022,
    LeslieMicSpread = 5023,
    RoomReverbEnabled = 5024,
    RoomReverbMix = 5025,
    RoomReverbSize = 5026,
    EqEnabled = 5027,
    EqLowDb = 5028,
    EqMidDb = 5029,
    EqHighDb = 5030,
    OutputGainDb = 5031,
    LimiterEnabled = 5032,
    Oversampling = 5033,
    DryBypassMode = 5034,
    MidiSplitEnabled = 5035,
    MidiSplitNote = 5036,
    Ageing = 5037,
    NoiseFloor = 5038,
    OrganSerial = 5039,
    GeneratorRun = 5040,
};

[[nodiscard]] bool is_valid_extended_settings(const ExtendedSettings& settings) noexcept;
[[nodiscard]] bool is_valid_production_controls(const ProductionControls& controls) noexcept;

[[nodiscard]] std::span<const ExtendedParameterDescriptor, kExtendedParameterCount>
extended_parameter_descriptors() noexcept;

[[nodiscard]] bool extended_parameter_descriptor(
    std::uint32_t id, ExtendedParameterDescriptor& destination) noexcept;

[[nodiscard]] bool is_extended_parameter_id(std::uint32_t id) noexcept;

[[nodiscard]] bool extended_plain_to_normalized(
    std::uint32_t id, double plain, double& destination) noexcept;

[[nodiscard]] bool extended_normalized_to_plain(
    std::uint32_t id, double normalized, double& destination) noexcept;

[[nodiscard]] bool apply_extended_parameter(
    ExtendedSettings& settings, std::uint32_t id, double normalized) noexcept;

[[nodiscard]] bool read_extended_parameter(
    const ExtendedSettings& settings, std::uint32_t id, double& normalized) noexcept;

[[nodiscard]] std::string format_extended_parameter(std::uint32_t id, double normalized);

// B3CONTROLS5 serialization (additive over B3CONTROLS1-4).
// parse_production_controls accepts B3CONTROLS1, B3CONTROLS2, B3CONTROLS3,
// B3CONTROLS4 (migrating extended settings to defaults), and B3CONTROLS5.
[[nodiscard]] bool serialize_production_controls(
    const ProductionControls& controls, std::string& destination, std::string& error);

[[nodiscard]] bool parse_production_controls(
    std::istream& input, ProductionControls& destination, std::string& error);

} // namespace hammond
