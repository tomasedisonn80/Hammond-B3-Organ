// Player controls through the real bundle: Leslie switch, program change, host
// presets, bypass, pedals and reset on deactivation.
#include "NativeHarness.h"
#include "../PluginIds.h"
#include "hammond/FactoryPresets.h"
#include "hammond/LiveTelemetry.h"
#include "hammond/Playability.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstunits.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>

namespace {

using namespace hammond;
using namespace hammond::native_test;
using Steinberg::int32;

constexpr int32 kFrames = 512;

// Runs one block and returns its peak level.
float run(NativePlugin& plugin, EventList* events = nullptr, ParameterChanges* changes = nullptr) {
    StereoBlock block(kFrames);
    block.set_frames(kFrames);
    block.data.inputEvents = events;
    block.data.inputParameterChanges = changes;
    require_ok(plugin.processor->process(block.data), "process");
    float peak = 0.0F;
    for (int32 i = 0; i < kFrames; ++i) {
        peak = std::max(peak, std::abs(block.left[static_cast<std::size_t>(i)]));
        peak = std::max(peak, std::abs(block.right[static_cast<std::size_t>(i)]));
    }
    return peak;
}

float run_blocks(NativePlugin& plugin, int count) {
    float peak = 0.0F;
    for (int i = 0; i < count; ++i) peak = run(plugin);
    return peak;
}

void set(NativePlugin& plugin, sv::ParamID id, double value) {
    ParameterChanges changes;
    int32 index = 0;
    (void)changes.add_queue(id).addPoint(0, value, index);
    (void)run(plugin, nullptr, &changes);
}

std::string state(NativePlugin& plugin) {
    std::string bytes;
    require_ok(plugin.save_state(bytes), "save state");
    return bytes;
}

bool contains(const std::string& text, const std::string& line) {
    return text.find(line + "\n") != std::string::npos;
}

void controller_surface(NativePlugin& plugin) {
    Steinberg::FUnknownPtr<sv::IUnitInfo> units(plugin.controller);
    require(units != nullptr, "unit info is exposed");
    require(units->getProgramListCount() == 1, "one program list");
    sv::ProgramListInfo list{};
    require_ok(units->getProgramListInfo(0, list), "program list info");
    require(list.programCount == static_cast<int32>(kFactoryPresetCount), "all presets listed");
    sv::String128 name{};
    require_ok(units->getProgramName(list.id, 3, name), "program name");
    require(ascii(name) == factory_presets()[3].name, "program names match");

    bool bypass = false;
    bool program = false;
    for (int32 i = 0; i < plugin.controller->getParameterCount(); ++i) {
        sv::ParameterInfo info{};
        require_ok(plugin.controller->getParameterInfo(i, info), "parameter info");
        bypass |= info.id == kBypassParamId && (info.flags & sv::ParameterInfo::kIsBypass) != 0;
        program |= info.id == kProgramParamId &&
                   (info.flags & sv::ParameterInfo::kIsProgramChange) != 0;
    }
    require(bypass && program, "host bypass and program change parameters");

    Steinberg::FUnknownPtr<sv::IMidiMapping> midi(plugin.controller);
    require(midi != nullptr, "midi mapping");
    for (const sv::CtrlNumber cc : {sv::kCtrlModWheel, sv::kCtrlSustainOnOff}) {
        sv::ParamID id = 0;
        require(midi->getMidiControllerAssignment(0, 0, cc, id) == Steinberg::kResultTrue &&
                    id == kLeslieSwitchParamId,
                "mod wheel and CC64 drive the slow/fast switch");
    }
}

void leslie_switch(NativePlugin& plugin) {
    for (const double value : {0.0, 0.25, 0.49}) {
        set(plugin, kLeslieSwitchParamId, value);
        require(contains(state(plugin), "leslie_speed 0"), "low wheel is slow, never stop");
    }
    for (const double value : {0.5, 0.75, 1.0}) {
        set(plugin, kLeslieSwitchParamId, value);
        require(contains(state(plugin), "leslie_speed 2"), "high wheel is fast");
    }
}

void program_change(NativePlugin& plugin) {
    constexpr std::size_t kIndex = 28;
    set(plugin, kProgramParamId,
        static_cast<double>(kIndex) / static_cast<double>(kFactoryPresetCount - 1));
    std::istringstream saved(state(plugin));
    ProductionControls loaded{};
    std::string error;
    require(parse_production_controls(saved, loaded, error), "parse saved state");
    const auto& preset = factory_presets()[kIndex].controls;
    require(loaded.console == preset.console, "program change loads the registration");
    for (const auto& descriptor : extended_parameter_descriptors()) {
        double actual = 0.0;
        double expected = 0.0;
        require(read_extended_parameter(loaded.extended, descriptor.id, actual) &&
                    read_extended_parameter(preset.extended, descriptor.id, expected) &&
                    std::abs(actual - expected) < 1.0e-9,
                "program change loads every effect setting");
    }
}

void bypass_and_reset(NativePlugin& plugin) {
    EventList notes;
    notes.events = {note_on(0, 60), note_on(0, 36, 0, 2)}; // A manual key and a pedal.
    (void)run(plugin, &notes);
    require(run_blocks(plugin, 40) > 0.01F, "held notes sound");

    set(plugin, kBypassParamId, 1.0);
    require(run_blocks(plugin, 4) == 0.0F, "bypass is silent");
    const auto bypassed = state(plugin);
    require(contains(bypassed, "host_bypass 1"), "bypass is saved");
    set(plugin, kBypassParamId, 0.0);
    require(!contains(state(plugin), "host_bypass 1"), "bypass off is not written");
    MemoryStream saved(bypassed);
    require_ok(plugin.controller->setComponentState(&saved), "controller reads state");
    require(plugin.controller->getParamNormalized(kBypassParamId) == 1.0, "controller sees bypass");
    require_ok(plugin.controller->setParamNormalized(kBypassParamId, 0.0), "bypass off");
    require(run_blocks(plugin, 4) > 0.01F, "notes return after bypass");

    const auto before = state(plugin);
    plugin.stop_processing();
    plugin.deactivate();
    plugin.activate();
    plugin.begin_processing();
    require(state(plugin) == before, "reset keeps the sound settings");
    // Only generator leakage and amplifier noise may remain.
    const float after = run_blocks(plugin, 60);
    require(after < 0.01F, "reset drops held notes and tails");
    (void)run(plugin, &notes);
    require(run_blocks(plugin, 40) > 0.01F, "the organ plays again after reset");
}

// Stands in for the editor's side of the connection and keeps the last answer.
class EditorEnd final : public sv::IConnectionPoint {
public:
    LiveTelemetry live{};
    int answers{0};

    Steinberg::tresult PLUGIN_API connect(sv::IConnectionPoint*) override { return Steinberg::kResultOk; }
    Steinberg::tresult PLUGIN_API disconnect(sv::IConnectionPoint*) override { return Steinberg::kResultOk; }
    Steinberg::tresult PLUGIN_API notify(sv::IMessage* message) override {
        const void* bytes = nullptr;
        Steinberg::uint32 size = 0;
        if (std::strcmp(message->getMessageID(), vst3::kLiveTelemetryMessageId) != 0 ||
            message->getAttributes()->getBinary(vst3::kLiveTelemetryAttribute, bytes, size) !=
                Steinberg::kResultOk ||
            size != sizeof live) {
            return Steinberg::kResultFalse;
        }
        std::memcpy(&live, bytes, sizeof live);
        ++answers;
        return Steinberg::kResultOk;
    }
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID, void** object) override {
        *object = nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; }
    Steinberg::uint32 PLUGIN_API release() override { return 1; }
};

// The moving parts an open editor draws: rotors, meters and held keys.
void live_telemetry(NativePlugin& plugin, EditorEnd& editor) {
    Steinberg::FUnknownPtr<sv::IConnectionPoint> component(plugin.component);
    require(component != nullptr, "the component takes messages");
    require_ok(component->connect(&editor), "connect");
    auto request = Steinberg::owned(new sv::HostMessage);
    request->setMessageID(vst3::kLiveTelemetryMessageId);
    const auto ask = [&] {
        const int before = editor.answers;
        require_ok(component->notify(request), "telemetry request");
        require(editor.answers == before + 1, "one answer per request");
        return editor.live;
    };

    set(plugin, kProgramParamId, 0.0); // The harness starts with the effects bypassed.
    set(plugin, kLeslieSwitchParamId, 0.0);
    (void)ask();
    EventList notes;
    notes.events = {note_on(0, 36), note_on(0, 96), note_on(1, 60), note_on(2, 37)};
    (void)run(plugin, &notes);
    const float loudest = run_blocks(plugin, 4);
    const auto slow = ask();
    require(slow.keys.upper == (1ULL | (1ULL << 60)), "upper keys held");
    require(slow.keys.lower == (1ULL << 24), "lower key held");
    require(slow.keys.pedals == 2U, "pedal held");
    require(slow.rotor.leslie_active && slow.rotor.peak_left > 0.0F, "meters move");
    require(std::max(slow.rotor.peak_left, slow.rotor.peak_right) >= loudest, "peak covers the block");
    const auto quiet = ask();
    require(quiet.blocks == slow.blocks && quiet.rotor.peak_left == 0.0F,
            "a stopped host shows as a stopped count and no level");

    set(plugin, kLeslieSwitchParamId, 1.0);
    (void)run_blocks(plugin, 400);
    const auto fast = ask();
    require(fast.blocks != slow.blocks, "the block count advances");
    require(fast.rotor.horn_hz > slow.rotor.horn_hz + 3.0, "the horn speeds up");

    notes.events = {note_off(0, 36), note_off(0, 96), note_off(1, 60), note_off(2, 37)};
    (void)run(plugin, &notes);
    require(ask().keys == HeldKeys{}, "released keys clear");
    set(plugin, kLeslieSwitchParamId, 0.0);
    require_ok(component->disconnect(&editor), "disconnect");
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) return EXIT_FAILURE;
    EditorEnd editor; // Outlives the plugin that may still point at it.
    try {
        NativePlugin plugin(argv[1]);
        plugin.start(48000.0, kFrames);
        controller_surface(plugin);
        live_telemetry(plugin, editor);
        leslie_switch(plugin);
        program_change(plugin);
        set(plugin, kProgramParamId, 0.0);
        bypass_and_reset(plugin);
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "test_native_performance passed\n";
    return EXIT_SUCCESS;
}
