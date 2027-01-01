// Versioned generator calibration, shared-wheel routes and filter boundaries.

#include "TestSupport.h"
#include "hammond/Engine.h"
#include "hammond/GeneratorCalibration.h"
#include "hammond/TonewheelBank.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

using namespace hammond;

namespace {

constexpr double kRate = 48000.0;
using Frame = std::array<double, kToneSourceCount>;

// RMS of every wheel over one second, without crosstalk.
Frame levels(const GeneratorCalibration* calibration) {
    TonewheelBank bank;
    CHECK(bank.prepare(load_test_profile(), kRate, 1) == Status::Ok);
    CHECK(bank.set_calibration(calibration) == Status::Ok);
    Frame frame{}, sum{};
    for (int n = 0; n < static_cast<int>(kRate); ++n) {
        bank.process_frame_physical(frame, TonewheelVoicing::Vintage1958, 0.0);
        for (std::size_t i = 0; i < sum.size(); ++i) sum[i] += frame[i] * frame[i];
    }
    for (double& value : sum) value = std::sqrt(value / kRate);
    return sum;
}

void test_parser() {
    auto parsed = std::make_unique<GeneratorCalibration>();
    const std::string good =
        "b3-generator-calibration 1\n"
        "provenance estimate   # not a measurement\n"
        "source unit test fixture\n"
        "wheel 46 level_db -6\n"
        "wheel 46 hz 440\n"
        "wheel 61 harmonic 2 0.1 90\n"
        "wheel 91 runout 0.02 0.01\n"
        "leak 46 58 0.01\n";
    CHECK(parse_generator_calibration(good, *parsed) == Status::Ok);
    CHECK(parsed->source == "unit test fixture");
    CHECK(parsed->wheels[45].has_level && parsed->wheels[45].level_db == -6.0);
    CHECK(parsed->wheels[60].phase_turns[0] == 0.25);
    CHECK(parsed->leakage_count == 1);

    const std::array<std::string, 7> bad{
        "", "b3-generator-calibration 2\n",
        "b3-generator-calibration 1\nsource x\n",
        good + "wheel 46 level_db -1\n",
        good + "wheel 92 level_db 0\n",
        good + "wheel 1 hz 440\n",
        good + "leak 3 3 0.1\n"};
    for (const auto& text : bad) {
        std::size_t line = 999;
        CHECK(parse_generator_calibration(text, *parsed, &line) == Status::InvalidProfile);
        CHECK(line != 999);
        CHECK(parsed->source == "unit test fixture");
    }
}

void test_application() {
    auto calibration = std::make_unique<GeneratorCalibration>();
    calibration->wheels[45].has_level = true;
    calibration->wheels[45].level_db = -6.0;
    const Frame built_in = levels(nullptr);
    const Frame changed = levels(calibration.get());
    CHECK_NEAR(changed[45] / built_in[45], std::pow(10.0, -6.0 / 20.0), 1e-9);
    for (std::size_t i = 0; i < kToneSourceCount; ++i) {
        if (i != 45) CHECK(changed[i] == built_in[i]);
    }

    // A calibrated harmonic appears at the stated amplitude.
    calibration->wheels[45] = {};
    calibration->wheels[80].has_harmonics = true;
    calibration->wheels[80].amplitude[0] = 0.5;
    calibration->wheels[80].has_runout = true;
    calibration->wheels[80].am_depth = 0.0;
    calibration->wheels[80].pm_depth = 0.0;
    auto quiet = std::make_unique<GeneratorCalibration>(*calibration);
    quiet->wheels[80].amplitude[0] = 0.0;
    CHECK_NEAR(levels(calibration.get())[80] / levels(quiet.get())[80], std::sqrt(1.25), 1e-3);

    calibration->wheels[80].amplitude[0] = 2.0;
    TonewheelBank bank;
    CHECK(bank.set_calibration(nullptr) == Status::NotPrepared);
    CHECK(bank.prepare(load_test_profile(), kRate, 1) == Status::Ok);
    CHECK(bank.set_calibration(calibration.get()) == Status::InvalidProfile);
}

// Wheels on both sides of each filter-network boundary stay level with their
// neighbours: no step where the model changes its treatment.
void test_filter_boundaries() {
    const Frame rms = levels(nullptr);
    for (const std::size_t wheel : {43U, 44U, 48U, 54U, 76U, 84U}) {
        const double step_db = 20.0 * std::log10(rms[wheel] / rms[wheel - 1]);
        CHECK(std::fabs(step_db) < 3.5);
    }
}

// 8' on C4 and 4' on C3 are the same wheel: together they sum in phase.
void test_shared_wheel() {
    const auto render = [](bool eight, bool four) {
        auto engine = std::make_unique<Engine>();
        CHECK(engine->prepare(load_test_profile(), ProcessSpec{kRate, 512, 1}) == Status::Ok);
        std::vector<Event> events;
        for (std::uint8_t bar = 0; bar < 9; ++bar) {
            events.push_back({0, EventType::Drawbar, Manual::Upper, bar,
                              (bar == 2 && eight) ? 8.0 : 0.0});
            events.push_back({0, EventType::Drawbar, Manual::Lower, bar,
                              (bar == 3 && four) ? 8.0 : 0.0});
        }
        if (eight) events.push_back({0, EventType::NoteOn, Manual::Upper, 60, 100.0});
        if (four) events.push_back({0, EventType::NoteOn, Manual::Lower, 48, 100.0});
        std::vector<double> upper(512), lower(512), out;
        PhysicalSplitOptions options;
        options.leakage_level = 0.0;
        options.tap_loading = 0.0;
        for (int block = 0; block < 40; ++block) {
            CHECK(engine->process_split(512, upper, lower, {}, {}, {}, {}, events, options)
                      .status == Status::Ok);
            events.clear();
            for (std::size_t n = 0; n < 512; ++n) out.push_back(upper[n] + lower[n]);
        }
        return std::vector<double>(out.begin() + 10240, out.end());
    };
    const auto a = render(true, false), b = render(false, true), both = render(true, true);
    double aa = 0, bb = 0, ab = 0, sum = 0;
    for (std::size_t n = 0; n < a.size(); ++n) {
        aa += a[n] * a[n];
        bb += b[n] * b[n];
        ab += a[n] * b[n];
        sum += both[n] * both[n];
    }
    CHECK(aa > 0.0 && bb > 0.0);
    CHECK(ab / std::sqrt(aa * bb) > 0.999);
    // Same generator, so the pair is coherent (two detuned voices would give 3 dB).
    const double gain = std::sqrt(sum / std::max(aa, bb));
    CHECK(gain > 1.6 && gain < 2.05);
}

} // namespace

int main() {
    test_parser();
    test_application();
    test_filter_boundaries();
    test_shared_wheel();
    return 0;
}
