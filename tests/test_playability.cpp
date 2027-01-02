#include "hammond/Playability.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>

namespace {
using namespace hammond;
int failures = 0;
void check(bool condition, const char* message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}
bool play(LiveKeys& keys, const ExtendedSettings& settings, std::uint8_t status,
          std::uint8_t data1, std::uint8_t data2, Event& event) {
    const std::array<std::uint8_t, 3> message{status, data1, data2};
    return keys.translate(message, settings, event);
}

void check_live_ownership() {
    LiveKeys keys;
    ExtendedSettings split{};
    split.midi_split_enabled = true;
    ExtendedSettings whole{};
    Event e{};

    check(play(keys, split, 0x90, 48, 100, e) && play(keys, split, 0xB0, 123, 0, e) &&
          e.type == EventType::AllNotesOff && e.manual == Manual::Upper, "notes off clears upper");
    check(keys.next_release(e) && e.type == EventType::NoteOff && e.manual == Manual::Lower &&
          e.index == 48, "notes off releases the split key on the lower manual");
    check(!keys.next_release(e), "one release per split key");

    keys.reset();
    check(play(keys, split, 0x91, 48, 100, e) && play(keys, split, 0x90, 48, 100, e), "shared key");
    check(!play(keys, split, 0x80, 48, 0, e), "key stays down while the other channel holds it");
    check(play(keys, split, 0x81, 48, 0, e) && e.type == EventType::NoteOff &&
          e.manual == Manual::Lower, "last holder releases the key");

    keys.reset();
    check(play(keys, whole, 0x90, 48, 100, e) && play(keys, split, 0x90, 48, 100, e) &&
          e.manual == Manual::Upper, "a re-press keeps the held key's manual");

    // Random playing with split changes and notes-off must leave no key down.
    keys.reset();
    std::array<std::array<bool, 128>, 2> down{};
    const auto apply = [&](const Event& event) {
        auto& manual = down[static_cast<std::size_t>(event.manual)];
        if (event.type == EventType::AllNotesOff) manual = {};
        else manual[event.index] = event.type == EventType::NoteOn;
    };
    const auto send = [&](const ExtendedSettings& settings, std::uint8_t status,
                          std::uint8_t data1, std::uint8_t data2) {
        if (play(keys, settings, status, data1, data2, e)) apply(e);
        while (keys.next_release(e)) apply(e);
    };
    std::uint32_t random = 0x2463534U;
    const auto next = [&](std::uint32_t bound) {
        random ^= random << 13U;
        random ^= random >> 17U;
        random ^= random << 5U;
        return random % bound;
    };
    for (int round = 0; round < 500; ++round) {
        for (int step = 0; step < 200; ++step) {
            const auto& settings = next(2) != 0 ? split : whole;
            const auto channel = static_cast<std::uint8_t>(next(2));
            const auto note = static_cast<std::uint8_t>(56 + next(8));
            const auto kind = next(20);
            if (kind == 0) send(settings, static_cast<std::uint8_t>(0xB0 | channel), 123, 0);
            else send(settings, static_cast<std::uint8_t>((kind < 11 ? 0x90 : 0x80) | channel),
                      note, 100);
        }
        for (std::uint8_t channel = 0; channel < 2; ++channel) {
            for (std::uint8_t note = 56; note < 64; ++note) {
                send(whole, static_cast<std::uint8_t>(0x80 | channel), note, 0);
            }
        }
        for (const auto& manual : down) {
            for (const bool held : manual) check(!held, "no key left down after every release");
        }
        if (failures != 0) return;
    }
}
} // namespace

int main() {
    check_live_ownership();
    LiveKeys keys;
    ExtendedSettings settings{};
    Event e{};
    check(play(keys, settings, 0x90, 60, 100, e) && e.manual == Manual::Upper, "channel 1 is upper");
    check(play(keys, settings, 0x91, 60, 100, e) && e.manual == Manual::Lower, "channel 2 is lower");
    check(play(keys, settings, 0x92, 36, 100, e) && e.type == EventType::PedalOn && e.index == 1,
          "channel 3 is pedals");
    check(!play(keys, settings, 0x90, 20, 100, e), "out of range note ignored");
    settings.midi_split_enabled = true;
    settings.midi_split_note = 60;
    check(play(keys, settings, 0x90, 48, 100, e) && e.manual == Manual::Lower, "split routes low keys");
    settings.midi_split_enabled = false;
    check(play(keys, settings, 0x80, 48, 0, e) && e.type == EventType::NoteOff &&
          e.manual == Manual::Lower, "release follows the key that was pressed");

    ProductionControls controls{};
    const auto upper = default_controller_parameter(kUpperDivision, 12);
    const auto lower = default_controller_parameter(kLowerDivision, 12);
    check(upper != 0 && lower != 0 && upper != lower, "drawbar CCs follow the channel");
    check(apply_production_parameter(controls, lower, 1.0) &&
          controls.console.drawbars[1][1][0] == 8, "lower drawbar applies");
    for (std::uint8_t cc = 0; cc < 128; ++cc) {
        const auto id = default_controller_parameter(kUpperDivision, cc);
        if (id != 0) check(apply_production_parameter(controls, id, 1.0), "mapped CC applies");
    }

    for (const std::uint8_t cc : {std::uint8_t{1}, std::uint8_t{64}}) {
        const auto id = default_controller_parameter(kUpperDivision, cc);
        for (int value = 0; value < 128; ++value) {
            check(apply_production_parameter(controls, id, value / 127.0) &&
                  controls.extended.leslie_speed ==
                      (value >= 64 ? LeslieSpeed::Fast : LeslieSpeed::Slow),
                  "wheel and CC64 switch slow/fast without braking");
        }
    }

    ControllerMap map;
    map.learn(kUpperDivision, 70, upper);
    ControllerMap restored;
    restored.parse(map.serialize());
    check(restored.lookup(kUpperDivision, 70) == upper, "learned map round-trips");

    const auto directory =
        (std::filesystem::current_path() / "playability-test-data").string();
    std::filesystem::remove_all(directory);
    std::string name;
    check(save_new_user_preset(directory, controls, name) && name == "User 1", "save preset");
    check(save_new_user_preset(directory, controls, name) && name == "User 2", "save second preset");
    ProductionControls loaded{};
    check(list_user_presets(directory).size() == 2 && load_user_preset(directory, name, loaded) &&
          loaded == controls, "preset round-trips");
    std::filesystem::remove_all(directory);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
