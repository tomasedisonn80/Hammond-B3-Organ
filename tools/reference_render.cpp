// Scripted offline renderer of the production engine, used by the reference
// render suite (tools/render_suite.py). It uses only long-standing public API so
// the same source can be built against an older commit to render a baseline.
//
// Usage: hammond_reference_render <profile.b3p> <script> <out.wav>
//
// Script lines (# starts a comment). Times are seconds from the start.
//   rate 48000 | block 256 | seed 42 | length 4.0 | preset 0
//   param <parameter.path> <plain value>          (initial setting)
//   at <t> param <parameter.path> <plain value>
//   at <t> preset <index>
//   at <t> note_on|note_off upper|lower <midi>
//   at <t> pedal_on|pedal_off <1..25>
//   at <t> drawbars upper|lower <9 digits>
//   at <t> pedal_drawbars <2 digits>
//   at <t> percussion on|harmonic|volume|decay <0|1>
//   at <t> expression <0..1>
// Output is unnormalized stereo IEEE float WAV.

#include "hammond/FactoryPresets.h"
#include "hammond/ProductionEngine.h"
#include "hammond/Profile.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace hammond;

constexpr double kMaxSeconds = 600.0;

struct Action {
    std::size_t frame{0};
    std::vector<std::string> words;
};

double number(const std::string& text) {
    std::size_t used = 0;
    const double value = std::stod(text, &used);
    if (used != text.size() || !std::isfinite(value)) throw std::runtime_error("bad number: " + text);
    return value;
}

const std::string& word(const std::vector<std::string>& words, std::size_t index) {
    if (index >= words.size()) throw std::runtime_error("missing argument after " + words.front());
    return words[index];
}

Manual manual_of(const std::string& text) {
    if (text == "upper") return Manual::Upper;
    if (text == "lower") return Manual::Lower;
    throw std::runtime_error("unknown manual: " + text);
}

void set_parameter(ExtendedSettings& settings, const std::string& path, double plain) {
    for (const auto& descriptor : extended_parameter_descriptors()) {
        if (descriptor.path != path) continue;
        double normalized = 0.0;
        if (!extended_plain_to_normalized(descriptor.id, plain, normalized) ||
            !apply_extended_parameter(settings, descriptor.id, normalized)) {
            throw std::runtime_error("value out of range for " + path);
        }
        return;
    }
    throw std::runtime_error("unknown parameter: " + path);
}

void load_preset(ProductionEngine& engine, const std::string& index) {
    FactoryPreset preset{};
    if (!factory_preset_by_index(static_cast<std::size_t>(number(index)), preset) ||
        !engine.restore_production_controls(preset.controls)) {
        throw std::runtime_error("unknown preset: " + index);
    }
}

// Returns true when the action is an engine event rather than a settings change.
bool to_events(const std::vector<std::string>& w, std::uint32_t offset, std::vector<Event>& events) {
    const std::string& name = w.front();
    const auto push = [&](EventType type, Manual manual, double index, double value) {
        events.push_back({offset, type, manual, static_cast<std::uint8_t>(index), value});
    };
    if (name == "note_on" || name == "note_off") {
        const bool on = name == "note_on";
        push(on ? EventType::NoteOn : EventType::NoteOff, manual_of(word(w, 1)),
             number(word(w, 2)), on ? 100.0 : 0.0);
    } else if (name == "pedal_on" || name == "pedal_off") {
        const bool on = name == "pedal_on";
        push(on ? EventType::PedalOn : EventType::PedalOff, Manual::Lower, number(word(w, 1)),
             on ? 100.0 : 0.0);
    } else if (name == "drawbars") {
        const Manual manual = manual_of(word(w, 1));
        const std::string& digits = word(w, 2);
        if (digits.size() != kDrawbarCount) throw std::runtime_error("drawbars need 9 digits");
        push(EventType::SelectBank, manual, 0, 1.0);
        for (std::size_t i = 0; i < kDrawbarCount; ++i) {
            push(EventType::BankDrawbar, manual, static_cast<double>(kDrawbarCount + i),
                 digits[i] - '0');
        }
    } else if (name == "pedal_drawbars") {
        const std::string& digits = word(w, 1);
        if (digits.size() != 2) throw std::runtime_error("pedal_drawbars need 2 digits");
        push(EventType::PedalDrawbar, Manual::Lower, 0, digits[0] - '0');
        push(EventType::PedalDrawbar, Manual::Lower, 1, digits[1] - '0');
    } else if (name == "percussion") {
        const std::string& which = word(w, 1);
        const int index = which == "on" ? 0 : which == "harmonic" ? 1 : which == "volume" ? 2
                          : which == "decay" ? 3 : -1;
        if (index < 0) throw std::runtime_error("unknown percussion control: " + which);
        push(EventType::Percussion, Manual::Upper, index, number(word(w, 2)));
    } else if (name == "expression") {
        push(EventType::Expression, Manual::Upper, 0, number(word(w, 1)));
    } else {
        return false;
    }
    return true;
}

void write_float_wav(const char* path, std::uint32_t rate, const std::vector<float>& left,
                     const std::vector<float>& right) {
    std::ofstream out(path, std::ios::binary);
    const auto put = [&](std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) out.put(static_cast<char>((value >> (8 * i)) & 0xFFU));
    };
    const auto data = static_cast<std::uint32_t>(left.size() * 8U);
    out.write("RIFF", 4);
    put(36U + data, 4);
    out.write("WAVEfmt ", 8);
    put(16U, 4);
    put(3U, 2); // IEEE float
    put(2U, 2);
    put(rate, 4);
    put(rate * 8U, 4);
    put(8U, 2);
    put(32U, 2);
    out.write("data", 4);
    put(data, 4);
    for (std::size_t i = 0; i < left.size(); ++i) {
        for (const float sample : {left[i], right[i]}) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &sample, sizeof bits);
            put(bits, 4);
        }
    }
    if (!out) throw std::runtime_error("cannot write output");
}

int run(char** argv) {
    std::ifstream profile_input(argv[1]);
    RuntimeProfile profile{};
    std::string error;
    if (!profile_input || !load_runtime_profile(profile_input, profile, error)) {
        throw std::runtime_error("cannot load profile: " + error);
    }
    std::ifstream script(argv[2]);
    if (!script) throw std::runtime_error("cannot open script");

    double rate = 48000.0, block = 256.0, seed = 42.0, length = 0.0;
    std::string preset = "0";
    std::vector<std::vector<std::string>> initial;
    std::vector<std::pair<double, std::vector<std::string>>> timed;
    for (std::string line; std::getline(script, line);) {
        std::istringstream stream(line.substr(0, line.find('#')));
        std::vector<std::string> w;
        for (std::string token; stream >> token;) w.push_back(token);
        if (w.empty()) continue;
        if (w[0] == "rate") rate = number(word(w, 1));
        else if (w[0] == "block") block = number(word(w, 1));
        else if (w[0] == "seed") seed = number(word(w, 1));
        else if (w[0] == "length") length = number(word(w, 1));
        else if (w[0] == "preset") preset = word(w, 1);
        else if (w[0] == "param") initial.push_back(w);
        else if (w[0] == "at" && w.size() > 2) timed.push_back({number(w[1]), {w.begin() + 2, w.end()}});
        else throw std::runtime_error("unknown script line: " + line);
    }
    if (!(length > 0.0 && length <= kMaxSeconds) || !(block >= 1.0 && block <= 8192.0)) {
        throw std::runtime_error("length or block out of range");
    }

    const auto total = static_cast<std::size_t>(std::llround(length * rate));
    const auto max_block = static_cast<std::uint32_t>(block);
    ProductionEngine engine{};
    if (engine.prepare(profile, {rate, max_block, static_cast<std::uint64_t>(seed), 0}) != Status::Ok) {
        throw std::runtime_error("engine preparation failed");
    }
    load_preset(engine, preset);
    {
        auto settings = engine.extended_settings();
        for (const auto& w : initial) set_parameter(settings, word(w, 1), number(word(w, 2)));
        if (!engine.set_extended_settings(settings)) throw std::runtime_error("invalid settings");
    }

    std::vector<Action> actions;
    for (auto& [seconds, w] : timed) {
        if (seconds < 0.0 || seconds >= length) throw std::runtime_error("event time outside render");
        actions.push_back({static_cast<std::size_t>(std::llround(seconds * rate)), std::move(w)});
    }
    std::stable_sort(actions.begin(), actions.end(),
                     [](const Action& a, const Action& b) { return a.frame < b.frame; });

    std::vector<float> left(total), right(total);
    std::size_t next = 0;
    for (std::size_t position = 0; position < total;) {
        std::size_t end = std::min(total, position + max_block);
        std::vector<Event> events;
        while (next < actions.size() && actions[next].frame < end) {
            const auto& action = actions[next];
            const auto offset = static_cast<std::uint32_t>(action.frame - position);
            const auto& w = action.words;
            if (w[0] == "param" || w[0] == "preset") {
                // Settings apply between blocks, so end this block at the change.
                if (offset != 0) {
                    end = action.frame;
                    break;
                }
                if (w[0] == "preset") {
                    load_preset(engine, word(w, 1));
                } else {
                    auto settings = engine.extended_settings();
                    set_parameter(settings, word(w, 1), number(word(w, 2)));
                    if (!engine.set_extended_settings(settings)) {
                        throw std::runtime_error("invalid settings");
                    }
                }
            } else if (!to_events(w, offset, events)) {
                throw std::runtime_error("unknown event: " + w[0]);
            }
            ++next;
        }
        const auto frames = static_cast<std::uint32_t>(end - position);
        const auto result = engine.process_stereo(
            frames, std::span<float>(left).subspan(position, frames),
            std::span<float>(right).subspan(position, frames), events);
        if (result.status != Status::Ok) {
            throw std::runtime_error(std::string("render failed: ") + status_name(result.status));
        }
        position = end;
    }
    write_float_wav(argv[3], static_cast<std::uint32_t>(rate), left, right);
    return EXIT_SUCCESS;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "Usage: hammond_reference_render <profile.b3p> <script> <out.wav>\n";
        return EXIT_FAILURE;
    }
    try {
        return run(argv);
    } catch (const std::exception& error) {
        std::cerr << "hammond_reference_render: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
