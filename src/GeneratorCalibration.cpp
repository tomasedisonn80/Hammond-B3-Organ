#include "hammond/GeneratorCalibration.h"

#include "hammond/TonewheelBank.h"
#include "hammond/detail/Decimal.h"

#include <cmath>
#include <memory>
#include <vector>

namespace hammond {
namespace {

[[nodiscard]] bool within(double value, double low, double high) noexcept {
    return std::isfinite(value) && value >= low && value <= high;
}

[[nodiscard]] std::vector<std::string_view> split(std::string_view line) {
    std::vector<std::string_view> tokens;
    std::size_t at = 0;
    while ((at = line.find_first_not_of(" \t\r", at)) != std::string_view::npos) {
        const std::size_t end = line.find_first_of(" \t\r", at);
        tokens.push_back(line.substr(at, end - at));
        if (end == std::string_view::npos) break;
        at = end;
    }
    return tokens;
}

[[nodiscard]] bool number(std::string_view token, double& value) {
    return detail::parse_decimal(token, value) == detail::DecimalResult::Ok;
}

[[nodiscard]] bool integer(std::string_view token, int low, int high, int& value) {
    double parsed = 0.0;
    if (!number(token, parsed) || !within(parsed, low, high) || parsed != std::floor(parsed)) {
        return false;
    }
    value = static_cast<int>(parsed);
    return true;
}

constexpr std::array<std::string_view, 6> kProvenance{
    "measured", "circuit", "manufacturer", "software", "estimate", "creative"};

} // namespace

bool valid_generator_calibration(const GeneratorCalibration& calibration) noexcept {
    for (std::size_t i = 0; i < kToneSourceCount; ++i) {
        const WheelCalibration& wheel = calibration.wheels[i];
        if (wheel.has_level && !within(wheel.level_db, -24.0, 12.0)) return false;
        if (wheel.has_harmonics) {
            for (std::size_t h = 0; h < kCalibrationHarmonics; ++h) {
                if (!within(wheel.amplitude[h], 0.0, 1.0) ||
                    !within(wheel.phase_turns[h], -1.0, 1.0)) return false;
            }
        }
        const double geared = TonewheelBank::gear_frequency_hz(i);
        if (wheel.measured_hz != 0.0 &&
            !within(wheel.measured_hz, 0.99 * geared, 1.01 * geared)) return false;
        if (wheel.has_runout &&
            (!within(wheel.am_depth, 0.0, 0.25) || !within(wheel.pm_depth, 0.0, 0.25))) {
            return false;
        }
    }
    if (calibration.leakage_count > calibration.leakage.size()) return false;
    SourceLeakage leakage;
    return leakage.prepare({calibration.leakage.data(), calibration.leakage_count}) ==
           Status::Ok;
}

Status parse_generator_calibration(std::string_view text, GeneratorCalibration& destination,
                                   std::size_t* error_line) {
    std::size_t line_number = 0;
    const auto fail = [&](std::size_t line) {
        if (error_line != nullptr) *error_line = line;
        return Status::InvalidProfile;
    };
    if (text.size() > kMaxGeneratorCalibrationBytes) return fail(0);

    auto candidate = std::make_unique<GeneratorCalibration>();
    bool versioned = false, provenance = false;
    while (!text.empty()) {
        ++line_number;
        const std::size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        line = line.substr(0, line.find('#'));
        const auto t = split(line);
        if (t.empty()) continue;

        if (!versioned) {
            int version = 0;
            if (t.size() != 2 || t[0] != "b3-generator-calibration" ||
                !integer(t[1], kGeneratorCalibrationVersion, kGeneratorCalibrationVersion,
                         version)) return fail(line_number);
            versioned = true;
        } else if (t[0] == "provenance" && t.size() == 2 && !provenance) {
            for (std::size_t k = 0; k < kProvenance.size(); ++k) {
                if (t[1] == kProvenance[k]) {
                    candidate->provenance = static_cast<CalibrationProvenance>(k);
                    provenance = true;
                }
            }
            if (!provenance) return fail(line_number);
        } else if (t[0] == "source" && t.size() >= 2 && candidate->source.empty()) {
            const char* first = t[1].data();
            const char* last = t.back().data() + t.back().size();
            candidate->source.assign(first, last);
        } else if (t[0] == "leak" && t.size() == 4) {
            int source = 0, target = 0;
            double gain = 0.0;
            if (!integer(t[1], 1, 91, source) || !integer(t[2], 1, 91, target) ||
                !number(t[3], gain) || candidate->leakage_count == candidate->leakage.size()) {
                return fail(line_number);
            }
            candidate->leakage[candidate->leakage_count++] = {
                static_cast<ToneId>(source), static_cast<ToneId>(target), gain};
        } else if (t[0] == "wheel" && t.size() >= 4) {
            int id = 0;
            if (!integer(t[1], 1, 91, id)) return fail(line_number);
            WheelCalibration& wheel = candidate->wheels[static_cast<std::size_t>(id - 1)];
            if (t[2] == "level_db" && t.size() == 4 && !wheel.has_level &&
                number(t[3], wheel.level_db)) {
                wheel.has_level = true;
            } else if (t[2] == "hz" && t.size() == 4 && wheel.measured_hz == 0.0 &&
                       number(t[3], wheel.measured_hz) && wheel.measured_hz > 0.0) {
            } else if (t[2] == "runout" && t.size() == 5 && !wheel.has_runout &&
                       number(t[3], wheel.am_depth) && number(t[4], wheel.pm_depth)) {
                wheel.has_runout = true;
            } else if (t[2] == "harmonic" && t.size() == 6) {
                int n = 0;
                double degrees = 0.0;
                if (!integer(t[3], 2, 1 + static_cast<int>(kCalibrationHarmonics), n) ||
                    !number(t[5], degrees) ||
                    !number(t[4], wheel.amplitude[static_cast<std::size_t>(n - 2)])) {
                    return fail(line_number);
                }
                wheel.phase_turns[static_cast<std::size_t>(n - 2)] = degrees / 360.0;
                wheel.has_harmonics = true;
            } else {
                return fail(line_number);
            }
        } else {
            return fail(line_number);
        }
    }
    if (!versioned || !provenance || candidate->source.empty() ||
        !valid_generator_calibration(*candidate)) return fail(0);
    destination = std::move(*candidate);
    return Status::Ok;
}

} // namespace hammond
