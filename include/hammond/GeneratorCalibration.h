#pragma once

#include "hammond/SourceLeakage.h"
#include "hammond/Types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace hammond {

// Versioned calibration of one tone generator. See docs/GENERATOR_CALIBRATION.md.
inline constexpr int kGeneratorCalibrationVersion = 1;
// Harmonics 2..8 of the wheel fundamental.
inline constexpr std::size_t kCalibrationHarmonics = 7;
inline constexpr std::size_t kMaxGeneratorCalibrationBytes = 128 * 1024;

// Where the numbers come from. Only Measured means a physical instrument.
enum class CalibrationProvenance : std::uint8_t {
    Measured,
    CircuitAnalysis,
    Manufacturer,
    SoftwareMeasurement,
    Estimate,
    Creative,
};

// Anything not present keeps the built-in model.
struct WheelCalibration {
    bool has_level{false};
    double level_db{0.0};  // relative to the built-in level, -24..12

    // Any harmonic replaces all built-in harmonics of this wheel. Amplitude is
    // relative to the fundamental sin(x): amplitude * sin(n x + phase).
    bool has_harmonics{false};
    std::array<double, kCalibrationHarmonics> amplitude{};  // 0..1
    std::array<double, kCalibrationHarmonics> phase_turns{};

    // Record only. The wheels are geared to one shaft, so synthesis keeps the
    // gear frequency; a value more than 1 % from it is rejected as mislabelled.
    double measured_hz{0.0};

    bool has_runout{false};
    double am_depth{0.0};  // once-per-turn amplitude modulation, 0..0.25
    double pm_depth{0.0};  // once-per-turn phase modulation, radians, 0..0.25
};

struct GeneratorCalibration {
    CalibrationProvenance provenance{CalibrationProvenance::Estimate};
    std::string source;  // instrument, date, method or document
    std::array<WheelCalibration, kToneSourceCount> wheels{};
    // Sparse coupling for SourceLeakage::prepare and Engine::set_source_leakage.
    std::array<SourceLeakageEdge, kMaxSourceLeakageEdges> leakage{};
    std::size_t leakage_count{0};
};

// True if every value is finite and inside the ranges above.
[[nodiscard]] bool valid_generator_calibration(const GeneratorCalibration& calibration) noexcept;

// Control-thread use only (allocates). Failure leaves destination unchanged and,
// if error_line is given, sets it to the offending line (0 for the whole file).
[[nodiscard]] Status parse_generator_calibration(std::string_view text,
                                                 GeneratorCalibration& destination,
                                                 std::size_t* error_line = nullptr);

} // namespace hammond
