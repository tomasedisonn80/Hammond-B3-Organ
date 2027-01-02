#pragma once

#include "hammond/ControlState.h"
#include "hammond/FactoryPresets.h"
#include "hammond/LiveTelemetry.h"
#include "hammond/ParameterBridge.h"
#include "hammond/ProductionParams.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "public.sdk/source/vst/vsteditcontroller.h"

#include <array>
#include <cstddef>
#include <vector>

namespace hammond::vst3 {

class EditorView;

// Production VST3 EditController exposing all 47 frozen console parameter IDs
// plus 39 additive DSP/Leslie/FX/MIDI parameters (86 total), B3CONTROLS1-5
// state compatibility, IMidiMapping, 42 factory presets, and native IPlugView.
class Controller final : public Steinberg::Vst::EditControllerEx1,
                         public Steinberg::Vst::IMidiMapping {
public:
    [[nodiscard]] static Steinberg::FUnknown* createInstance(void* context);

    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) override;
    Steinberg::tresult PLUGIN_API terminate() override;
    Steinberg::tresult PLUGIN_API setComponentState(Steinberg::IBStream* state) override;
    Steinberg::IPlugView* PLUGIN_API createView(Steinberg::FIDString name) override;

    Steinberg::int32 PLUGIN_API getParameterCount() override;
    Steinberg::tresult PLUGIN_API getParameterInfo(
        Steinberg::int32 index, Steinberg::Vst::ParameterInfo& info) override;
    Steinberg::Vst::ParamValue PLUGIN_API getParamNormalized(
        Steinberg::Vst::ParamID id) override;

    Steinberg::tresult PLUGIN_API setParamNormalized(
        Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue value) override;
    Steinberg::tresult PLUGIN_API getParamStringByValue(
        Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue value,
        Steinberg::Vst::String128 text) override;
    Steinberg::tresult PLUGIN_API getParamValueByString(
        Steinberg::Vst::ParamID id, Steinberg::Vst::TChar* text,
        Steinberg::Vst::ParamValue& value) override;
    Steinberg::Vst::ParamValue PLUGIN_API normalizedParamToPlain(
        Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue value) override;
    Steinberg::Vst::ParamValue PLUGIN_API plainParamToNormalized(
        Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue value) override;

    // IMidiMapping (CC1/CC64 -> Leslie Speed, CC11 -> Expression, CC12-20 -> Upper Drawbars)
    Steinberg::tresult PLUGIN_API getMidiControllerAssignment(
        Steinberg::int32 busIndex, Steinberg::int16 channel,
        Steinberg::Vst::CtrlNumber midiControllerNumber,
        Steinberg::Vst::ParamID& id) override;

    OBJ_METHODS(Controller, EditControllerEx1)
    DEFINE_INTERFACES
        DEF_INTERFACE(Steinberg::Vst::IMidiMapping)
    END_DEFINE_INTERFACES(EditControllerEx1)
    DELEGATE_REFCOUNT(EditControllerEx1)

    // Helpers for native EditorView synchronization & preset loading.
    [[nodiscard]] ProductionControls current_production_controls() const noexcept;
    void apply_factory_preset(std::size_t index);
    void apply_controls(const ProductionControls& controls);
    void send_editor_note(Manual manual, std::uint8_t midi_note, bool pressed);
    void send_editor_pedal(std::uint8_t midi_note, bool pressed); // MIDI 36..60
    [[nodiscard]] std::size_t current_program() const noexcept;
    // Asks the processor for the rotors, meters and held keys; the answer lands
    // in live_telemetry(), usually before this returns.
    void request_live_telemetry();
    [[nodiscard]] const LiveTelemetry& live_telemetry() const noexcept { return live_; }
    Steinberg::tresult PLUGIN_API notify(Steinberg::Vst::IMessage* message) override;
    // Open editors, refreshed when the host changes a parameter (UI thread).
    void add_view(EditorView* view);
    void remove_view(EditorView* view) noexcept;

private:
    void refresh_views();
    void cache_controls(const ProductionControls& controls) noexcept;
    void send_note_message(unsigned division, std::uint8_t midi_note, bool pressed);

    std::vector<EditorView*> views_{};
    LiveTelemetry live_{};
    bool initialized_{false};
    std::array<double, kTotalProductionParameterCount> values_{};
    ControlSnapshot cached_console_{};
    ExtendedSettings cached_extended_{};
    double program_{0.0};
    double bypass_{0.0};
};

} // namespace hammond::vst3
