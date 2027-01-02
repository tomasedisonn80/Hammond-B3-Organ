// Automation through the built plugin in production mode (no dry bypass).
#include "NativeHarness.h"

#include "hammond/ProductionParams.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace hammond;
using namespace hammond::native_test;

constexpr std::uint32_t kFrames = 48000;

struct Point {
    std::uint32_t sample;
    std::uint32_t id;
    double value;
};

constexpr std::uint32_t id_of(ExtendedParamId id) { return static_cast<std::uint32_t>(id); }

// Holds one chord from sample 0 and plays `automation` at absolute samples.
std::vector<float> render(const std::string& bundle, const std::vector<Point>& automation,
                          std::uint32_t block = 512, std::string* saved = nullptr,
                          const std::string* restored = nullptr,
                          std::uint32_t frames = kFrames) {
    NativePlugin plugin(bundle);
    plugin.configure(48000.0, 512);
    plugin.activate();
    plugin.begin_processing();
    if (restored != nullptr) require_ok(plugin.load_state(*restored), "restore state");
    StereoBlock audio(512);
    std::vector<float> output;
    for (std::uint32_t start = 0; start < frames; start += block) {
        const auto length = std::min(block, frames - start);
        audio.set_frames(static_cast<Steinberg::int32>(length));
        EventList events;
        if (start == 0) {
            for (const int pitch : {48, 55, 64}) {
                events.events.push_back(note_on(0, static_cast<Steinberg::int16>(pitch)));
            }
        }
        ParameterChanges changes;
        ParameterQueue* queue = nullptr;
        if (start == 0) {
            // 888 on both upper drawbar banks.
            for (const Steinberg::Vst::ParamID drawbar :
                 {0x1000U, 0x1001U, 0x1002U, 0x1010U, 0x1011U, 0x1012U}) {
                changes.add_queue(drawbar).points.push_back({0, 1.0});
            }
        }
        for (const auto& point : automation) {
            if (point.sample < start || point.sample >= start + length) continue;
            if (queue == nullptr || queue->id != point.id) queue = &changes.add_queue(point.id);
            queue->points.push_back(
                {static_cast<Steinberg::int32>(point.sample - start), point.value});
        }
        audio.data.inputEvents = &events;
        audio.data.inputParameterChanges = &changes;
        require_ok(plugin.processor->process(audio.data), "production process");
        output.insert(output.end(), audio.left.begin(), audio.left.begin() + length);
    }
    if (saved != nullptr) require_ok(plugin.save_state(*saved), "save state");
    return output;
}

double rms(const std::vector<float>& audio, std::size_t begin, std::size_t end) {
    double sum = 0.0;
    for (std::size_t i = begin; i < end; ++i) sum += static_cast<double>(audio[i]) * audio[i];
    return std::sqrt(sum / static_cast<double>(end - begin));
}

// First sample that differs, or the length when none does.
std::size_t first_difference(const std::vector<float>& a, const std::vector<float>& b,
                             float tolerance = 0.0F) {
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::fabs(a[i] - b[i]) > tolerance) return i;
    }
    return a.size();
}

} // namespace

int main(int argc, char** argv) {
    try {
        require(argc >= 2, "usage: test_native_production <bundle>");
        const std::string bundle = argv[1];
        const auto held = render(bundle, {});
        require(rms(held, 0, 4800) > 1.0e-3, "production chord is audible");

        // Each setting changes the sound from its own sample, never earlier.
        struct Case {
            const char* name;
            std::uint32_t id;
            double value;
        };
        const Case cases[] = {
            {"generator motor", id_of(ExtendedParamId::GeneratorRun), 0.0},
            {"output gain", id_of(ExtendedParamId::OutputGainDb), 0.3},
            {"leslie speed", id_of(ExtendedParamId::LeslieSpeed), 1.0},
            {"leslie drive", id_of(ExtendedParamId::LeslieAmpDrive), 1.0},
            {"bypass", 6001, 1.0},
            {"slow/fast switch", 6000, 1.0},
        };
        constexpr std::uint32_t kAt = 12345;
        for (const auto& item : cases) {
            // Continuous settings ramp from the block start, so hold them first.
            const auto descriptor_is_ramp =
                item.id == id_of(ExtendedParamId::OutputGainDb) ||
                item.id == id_of(ExtendedParamId::LeslieAmpDrive);
            std::vector<Point> automation;
            if (descriptor_is_ramp) {
                double current = 0.0;
                const ExtendedSettings defaults{};
                require(read_extended_parameter(defaults, item.id, current), "default value");
                automation.push_back({kAt - 1, item.id, current});
            }
            automation.push_back({kAt, item.id, item.value});
            const auto changed = render(bundle, automation);
            const auto at = first_difference(held, changed);
            std::cout << item.name << ": first changed sample " << at << '\n';
            require(at >= kAt - (descriptor_is_ramp ? 1U : 0U), "no change before its time");
            require(at < kFrames, "change is audible");
            require(first_difference(changed, render(bundle, automation, 149), 1.0e-5F) ==
                        changed.size(),
                    "same timeline under another block size");
        }

        // Motor: coasts to near silence, comes back, and survives save/restore.
        const auto motor = id_of(ExtendedParamId::GeneratorRun);
        // The drive coasts for about six seconds and takes as long to start.
        constexpr std::uint32_t kSecond = 48000;
        std::string saved;
        const auto running = render(bundle, {}, 512, nullptr, nullptr, 16 * kSecond);
        const auto stopped = render(bundle, {{4800, motor, 0.0}}, 512, &saved, nullptr,
                                    8 * kSecond);
        require(rms(stopped, 7 * kSecond, 8 * kSecond) <
                    0.1 * rms(running, 7 * kSecond, 8 * kSecond),
                "motor off runs the generator down");
        require(saved.find("generator_run 0") != std::string::npos, "state matches the motor");
        const auto reloaded = render(bundle, {}, 512, nullptr, &saved);
        require(rms(reloaded, 24000, kFrames) < 0.1 * rms(held, 24000, kFrames),
                "restored state keeps the motor off");
        const auto restarted = render(bundle, {{4800, motor, 0.0}, {7 * kSecond, motor, 1.0}},
                                      512, nullptr, nullptr, 16 * kSecond);
        require(rms(restarted, 15 * kSecond, 16 * kSecond) >
                    0.5 * rms(running, 15 * kSecond, 16 * kSecond),
                "motor restarts");

        // A gesture inside one block is not reduced to its last value.
        const auto gain = id_of(ExtendedParamId::OutputGainDb);
        const double unity = 2.0 / 3.0;
        const auto dip = render(bundle, {{1024, gain, unity}, {1200, gain, 0.0}, {1400, gain, unity}});
        std::cout << "dip ratio " << rms(dip, 1150, 1600) / rms(held, 1150, 1600) << '\n';
        require(rms(dip, 1150, 1600) < 0.9 * rms(held, 1150, 1600),
                "dip and return within one block is audible");
        std::cout << "production automation passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
