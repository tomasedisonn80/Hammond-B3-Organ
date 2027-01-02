#include "Controller.h"

#include "EditorView.h"
#include "PluginIds.h"
#include "StateStream.h"
#include "hammond/ParameterBridge.h"
#include "hammond/Playability.h"
#include "hammond/detail/Decimal.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <iomanip>
#include <limits>
#include <locale>
#include <new>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>

namespace hammond::vst3 {
namespace {

using Steinberg::Vst::ParameterInfo;
using Steinberg::Vst::ParamID;
using Steinberg::Vst::ParamValue;
using Steinberg::Vst::String128;
using Steinberg::Vst::TChar;

[[nodiscard]] bool copy_ascii(std::string_view source, String128 destination) noexcept {
    if (source.size() >= 128) return false;
    for (std::size_t index = 0; index < source.size(); ++index) {
        const auto byte = static_cast<unsigned char>(source[index]);
        if (byte >= 128) return false;
        destination[index] = static_cast<TChar>(byte);
    }
    destination[source.size()] = 0;
    return true;
}

[[nodiscard]] bool make_parameter_info(const ParameterDescriptor& descriptor,
                                      ParameterInfo& destination) noexcept {
    ParameterInfo candidate{};
    if (!copy_ascii(descriptor.path, candidate.title) ||
        !copy_ascii(descriptor.path, candidate.shortTitle) ||
        !copy_ascii(descriptor.unit, candidate.units) ||
        !plain_to_normalized(descriptor.id, descriptor.default_plain,
                             candidate.defaultNormalizedValue)) {
        return false;
    }
    candidate.id = descriptor.id;
    candidate.stepCount = static_cast<Steinberg::int32>(descriptor.step_count);
    candidate.flags = ParameterInfo::kCanAutomate;
    candidate.unitId = Steinberg::Vst::kRootUnitId;
    destination = candidate;
    return true;
}

[[nodiscard]] bool make_extended_parameter_info(const ExtendedParameterDescriptor& descriptor,
                                                ParameterInfo& destination) noexcept {
    ParameterInfo candidate{};
    if (!copy_ascii(descriptor.title, candidate.title) ||
        !copy_ascii(descriptor.path, candidate.shortTitle) ||
        !copy_ascii(descriptor.unit, candidate.units) ||
        !extended_plain_to_normalized(descriptor.id, descriptor.default_plain,
                                      candidate.defaultNormalizedValue)) {
        return false;
    }
    candidate.id = descriptor.id;
    candidate.stepCount = static_cast<Steinberg::int32>(descriptor.step_count);
    candidate.flags = ParameterInfo::kCanAutomate;
    candidate.unitId = Steinberg::Vst::kRootUnitId;
    destination = candidate;
    return true;
}

[[nodiscard]] bool format_value(ParamID id, ParamValue normalized,
                                String128 destination) {
    if (destination == nullptr) return false;
    if (is_extended_parameter_id(id)) {
        const std::string text = format_extended_parameter(id, normalized);
        if (text.empty()) return false;
        String128 candidate{};
        if (!copy_ascii(text, candidate)) return false;
        for (std::size_t index = 0; index < 128; ++index) destination[index] = candidate[index];
        return true;
    }
    Event event{};
    if (!normalized_to_event(id, normalized, 0, event)) return false;
    std::ostringstream output;
    output.imbue(std::locale::classic());
    {
        const detail::DecimalRounding rounding;
        if (!rounding.ready()) return false;
        output << std::setprecision(std::numeric_limits<double>::max_digits10) << event.value;
    }
    if (!output) return false;
    String128 candidate{};
    if (!copy_ascii(output.str(), candidate)) return false;
    for (std::size_t index = 0; index < 128; ++index) destination[index] = candidate[index];
    return true;
}

[[nodiscard]] bool parse_value(ParamID id, const TChar* text,
                               ParamValue& destination) {
    if (text == nullptr) return false;
    std::array<char, 128> bytes{};
    std::size_t length = 0;
    while (length < bytes.size()) {
        const auto code = static_cast<std::uint32_t>(text[length]);
        if (code == 0) break;
        if (code >= 128) return false;
        bytes[length] = static_cast<char>(code);
        ++length;
    }
    if (length == bytes.size()) return false;
    double plain = 0.0;
    if (detail::parse_decimal({bytes.data(), length}, plain) != detail::DecimalResult::Ok) {
        return false;
    }
    if (is_extended_parameter_id(id)) {
        return extended_plain_to_normalized(id, plain, destination);
    }
    return plain_to_normalized(id, plain, destination);
}

[[nodiscard]] std::size_t parameter_index(ParamID id) noexcept {
    const auto descriptors = parameter_descriptors();
    for (std::size_t index = 0; index < descriptors.size(); ++index) {
        if (descriptors[index].id == id) return index;
    }
    if (is_extended_parameter_id(id)) {
        return kParameterCount + static_cast<std::size_t>(id - kExtendedParameterIdBase);
    }
    return kTotalProductionParameterCount;
}

[[nodiscard]] bool snapshot_plain(const ControlSnapshot& snapshot,
                                  const ParameterDescriptor& descriptor,
                                  double& destination) noexcept {
    const auto manual = static_cast<std::size_t>(descriptor.manual);
    switch (descriptor.event_type) {
    case EventType::BankDrawbar: {
        const auto index = static_cast<std::size_t>(descriptor.index);
        destination = snapshot.drawbars[manual][index / kDrawbarCount][index % kDrawbarCount];
        return true;
    }
    case EventType::SelectBank:
        destination = static_cast<double>(snapshot.selected_banks[manual]);
        return true;
    case EventType::SelectPreset: {
        PresetSelection selection{};
        if (!control_preset_selection(snapshot, descriptor.manual, selection)) return false;
        destination = static_cast<double>(selection);
        return true;
    }
    case EventType::Expression:
        destination = snapshot.expression;
        return true;
    case EventType::Percussion:
        switch (descriptor.index) {
        case 0: destination = snapshot.percussion.enabled ? 1.0 : 0.0; return true;
        case 1: destination = static_cast<double>(snapshot.percussion.harmonic); return true;
        case 2: destination = static_cast<double>(snapshot.percussion.volume); return true;
        case 3: destination = static_cast<double>(snapshot.percussion.decay); return true;
        default: return false;
        }
    case EventType::PedalDrawbar:
        destination = snapshot.pedal_drawbars[descriptor.index];
        return true;
    default:
        return false;
    }
}

void apply_console_event(ControlSnapshot& snap, const Event& ev) noexcept {
    ControlState st{};
    (void)st.restore(snap);
    switch (ev.type) {
    case EventType::BankDrawbar:
        (void)st.set_bank_drawbar(ev.manual, static_cast<DrawbarBank>(ev.index / kDrawbarCount),
                                  ev.index % kDrawbarCount, static_cast<std::uint8_t>(ev.value));
        break;
    case EventType::SelectBank:
        (void)st.select_bank(ev.manual, static_cast<DrawbarBank>(static_cast<std::uint8_t>(ev.value)));
        break;
    case EventType::SelectPreset:
        (void)st.select_preset(ev.manual, static_cast<PresetSelection>(static_cast<std::uint8_t>(ev.value)));
        break;
    case EventType::Expression:
        (void)st.set_expression(ev.value);
        break;
    case EventType::Percussion: {
        auto p = st.percussion_settings();
        if (ev.index == 0) p.enabled = ev.value >= 0.5;
        else if (ev.index == 1) p.harmonic = static_cast<PercussionHarmonic>(static_cast<std::uint8_t>(ev.value));
        else if (ev.index == 2) p.volume = static_cast<PercussionVolume>(static_cast<std::uint8_t>(ev.value));
        else if (ev.index == 3) p.decay = static_cast<PercussionDecay>(static_cast<std::uint8_t>(ev.value));
        (void)st.set_percussion_settings(p);
        break;
    }
    case EventType::PedalDrawbar:
        (void)st.set_pedal_drawbar(ev.index, static_cast<std::uint8_t>(ev.value));
        break;
    default:
        break;
    }
    snap = st.snapshot();
}

constexpr Steinberg::Vst::ProgramListID kFactoryProgramList = 1;

[[nodiscard]] bool is_performance_id(ParamID id) noexcept {
    return id == kLeslieSwitchParamId || id == kBypassParamId || id == kProgramParamId;
}

[[nodiscard]] bool make_performance_info(std::size_t index, ParameterInfo& destination) noexcept {
    ParameterInfo info{};
    info.unitId = Steinberg::Vst::kRootUnitId;
    info.flags = ParameterInfo::kCanAutomate;
    info.stepCount = 1;
    std::string_view title;
    switch (index) {
    case 0: info.id = kLeslieSwitchParamId; title = "Leslie Switch (Slow/Fast)"; break;
    case 1: info.id = kBypassParamId; title = "Bypass"; info.flags |= ParameterInfo::kIsBypass; break;
    case 2:
        info.id = kProgramParamId;
        title = "Factory Preset";
        info.stepCount = static_cast<Steinberg::int32>(kFactoryPresetCount - 1);
        info.flags |= ParameterInfo::kIsProgramChange | ParameterInfo::kIsList;
        break;
    default: return false;
    }
    if (!copy_ascii(title, info.title) || !copy_ascii(title, info.shortTitle)) return false;
    destination = info;
    return true;
}

[[nodiscard]] std::string performance_text(ParamID id, ParamValue value) {
    if (id == kLeslieSwitchParamId) return value >= 0.5 ? "Fast" : "Slow";
    if (id == kBypassParamId) return value >= 0.5 ? "On" : "Off";
    FactoryPreset preset{};
    return factory_preset_by_index(program_index(value), preset) ? std::string(preset.name)
                                                                 : std::string{};
}

} // namespace

Steinberg::FUnknown* Controller::createInstance(void* context) {
    static_cast<void>(context);
    try {
        return static_cast<Steinberg::Vst::IEditController*>(new Controller);
    } catch (...) {
        return nullptr;
    }
}

Steinberg::tresult PLUGIN_API Controller::initialize(Steinberg::FUnknown* context) {
    if (initialized_) return Steinberg::kResultFalse;
    std::array<double, kTotalProductionParameterCount> defaults{};
    std::size_t index = 0;
    for (const auto& descriptor : parameter_descriptors()) {
        ParameterInfo parameter_info{};
        if (!make_parameter_info(descriptor, parameter_info)) return Steinberg::kInternalError;
        defaults[index++] = parameter_info.defaultNormalizedValue;
    }
    for (const auto& ext : extended_parameter_descriptors()) {
        ParameterInfo parameter_info{};
        if (!make_extended_parameter_info(ext, parameter_info)) return Steinberg::kInternalError;
        defaults[index++] = parameter_info.defaultNormalizedValue;
    }
    const auto result = EditControllerEx1::initialize(context);
    if (result != Steinberg::kResultOk) return result;
    Steinberg::Vst::String128 text{};
    (void)copy_ascii("Factory Presets", text);
    auto* programs = new Steinberg::Vst::ProgramList(text, kFactoryProgramList,
                                                     Steinberg::Vst::kRootUnitId);
    for (const auto& preset : factory_presets()) {
        Steinberg::Vst::String128 name{};
        (void)copy_ascii(preset.name, name);
        programs->addProgram(name);
    }
    addProgramList(programs); // Owned by the controller, released in terminate().
    (void)copy_ascii("Organ", text);
    addUnit(new Steinberg::Vst::Unit(text, Steinberg::Vst::kRootUnitId,
                                     Steinberg::Vst::kNoParentUnitId, kFactoryProgramList));
    program_ = 0.0;
    bypass_ = 0.0;
    values_ = defaults;
    cached_console_ = ControlSnapshot{};
    cached_extended_ = ExtendedSettings{};
    initialized_ = true;
    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API Controller::terminate() {
    if (!initialized_) return Steinberg::kResultFalse;
    initialized_ = false;
    return EditControllerEx1::terminate();
}

Steinberg::IPlugView* PLUGIN_API Controller::createView(Steinberg::FIDString name) {
    if (!initialized_ || name == nullptr) return nullptr;
    if (std::strcmp(name, Steinberg::Vst::ViewType::kEditor) == 0) {
        try {
            return new EditorView(this);
        } catch (...) {
            return nullptr;
        }
    }
    return nullptr;
}

Steinberg::tresult PLUGIN_API Controller::setComponentState(Steinberg::IBStream* state) {
    if (!initialized_) return Steinberg::kResultFalse;
    ProductionControls candidate{};
    const auto result = read_production_state(state, candidate);
    if (result != Steinberg::kResultOk) return result;

    std::array<double, kTotalProductionParameterCount> values{};
    std::size_t index = 0;
    for (const auto& descriptor : parameter_descriptors()) {
        double plain = 0.0;
        if (!snapshot_plain(candidate.console, descriptor, plain) ||
            !plain_to_normalized(descriptor.id, plain, values[index])) {
            return Steinberg::kInternalError;
        }
        ++index;
    }
    for (const auto& ext : extended_parameter_descriptors()) {
        if (!read_extended_parameter(candidate.extended, ext.id, values[index])) {
            return Steinberg::kInternalError;
        }
        ++index;
    }
    bypass_ = candidate.extended.host_bypass ? 1.0 : 0.0;
    candidate.extended.host_bypass = false; // Never copied into user presets.
    cache_controls(candidate);
    refresh_views();
    return Steinberg::kResultOk;
}

void Controller::cache_controls(const ProductionControls& controls) noexcept {
    std::size_t index = 0;
    for (const auto& descriptor : parameter_descriptors()) {
        double plain = 0.0;
        double norm = 0.0;
        if (snapshot_plain(controls.console, descriptor, plain) &&
            plain_to_normalized(descriptor.id, plain, norm)) {
            values_[index] = norm;
        }
        ++index;
    }
    for (const auto& ext : extended_parameter_descriptors()) {
        (void)read_extended_parameter(controls.extended, ext.id, values_[index++]);
    }
    cached_console_ = controls.console;
    cached_extended_ = controls.extended;
}

std::size_t Controller::current_program() const noexcept { return program_index(program_); }

Steinberg::int32 PLUGIN_API Controller::getParameterCount() {
    return initialized_ ? static_cast<Steinberg::int32>(kTotalProductionParameterCount +
                                                        kPerformanceParameterCount) : 0;
}

Steinberg::tresult PLUGIN_API Controller::getParameterInfo(
    Steinberg::int32 index, ParameterInfo& info) {
    if (!initialized_ || index < 0 ||
        static_cast<std::size_t>(index) >=
            kTotalProductionParameterCount + kPerformanceParameterCount) {
        return Steinberg::kInvalidArgument;
    }
    const auto idx = static_cast<std::size_t>(index);
    if (idx >= kTotalProductionParameterCount) {
        return make_performance_info(idx - kTotalProductionParameterCount, info)
            ? Steinberg::kResultOk : Steinberg::kInternalError;
    }
    if (idx < kParameterCount) {
        return make_parameter_info(parameter_descriptors()[idx], info)
            ? Steinberg::kResultOk : Steinberg::kInternalError;
    }
    return make_extended_parameter_info(extended_parameter_descriptors()[idx - kParameterCount], info)
        ? Steinberg::kResultOk : Steinberg::kInternalError;
}

ParamValue PLUGIN_API Controller::getParamNormalized(ParamID id) {
    if (initialized_ && is_performance_id(id)) {
        if (id == kBypassParamId) return bypass_;
        if (id == kProgramParamId) return program_;
        return cached_extended_.leslie_speed == LeslieSpeed::Fast ? 1.0 : 0.0;
    }
    const auto index = parameter_index(id);
    return initialized_ && index < values_.size() ? values_[index] : 0.0;
}

Steinberg::tresult PLUGIN_API Controller::setParamNormalized(ParamID id, ParamValue value) {
    if (!initialized_) return Steinberg::kInvalidArgument;
    if (is_performance_id(id)) {
        if (!(value >= 0.0 && value <= 1.0)) return Steinberg::kInvalidArgument;
        if (id == kBypassParamId) {
            bypass_ = value;
        } else if (id == kProgramParamId) {
            program_ = value;
            FactoryPreset preset{};
            if (factory_preset_by_index(program_index(value), preset)) {
                cache_controls(preset.controls);
                // The processor applies the same preset; tell the host to re-read.
                if (componentHandler) {
                    (void)componentHandler->restartComponent(Steinberg::Vst::kParamValuesChanged);
                }
            }
        } else {
            const auto speed = value >= 0.5 ? LeslieSpeed::Fast : LeslieSpeed::Slow;
            cached_extended_.leslie_speed = speed;
            (void)read_extended_parameter(
                cached_extended_, static_cast<ParamID>(ExtendedParamId::LeslieSpeed),
                values_[parameter_index(static_cast<ParamID>(ExtendedParamId::LeslieSpeed))]);
        }
        refresh_views();
        return Steinberg::kResultOk;
    }
    if (is_extended_parameter_id(id)) {
        ExtendedSettings candidate = cached_extended_;
        if (!apply_extended_parameter(candidate, id, value)) return Steinberg::kInvalidArgument;
        const auto index = parameter_index(id);
        if (index >= values_.size()) return Steinberg::kResultFalse;
        values_[index] = value;
        cached_extended_ = candidate;
        refresh_views();
        return Steinberg::kResultOk;
    }
    Event event{};
    if (!normalized_to_event(id, value, 0, event)) {
        return Steinberg::kInvalidArgument;
    }
    const auto index = parameter_index(id);
    if (index == values_.size()) return Steinberg::kResultFalse;
    values_[index] = value;
    apply_console_event(cached_console_, event);
    refresh_views();
    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API Controller::getParamStringByValue(
    ParamID id, ParamValue value, String128 text) {
    if (!initialized_ || text == nullptr) return Steinberg::kInvalidArgument;
    try {
        if (is_performance_id(id)) {
            return copy_ascii(performance_text(id, value), text)
                ? Steinberg::kResultOk : Steinberg::kResultFalse;
        }
        return format_value(id, value, text) ? Steinberg::kResultOk : Steinberg::kResultFalse;
    } catch (const std::bad_alloc&) {
        return Steinberg::kOutOfMemory;
    } catch (...) {
        return Steinberg::kInternalError;
    }
}

Steinberg::tresult PLUGIN_API Controller::getParamValueByString(
    ParamID id, TChar* text, ParamValue& value) {
    if (!initialized_ || text == nullptr) return Steinberg::kInvalidArgument;
    try {
        if (is_performance_id(id)) return Steinberg::kResultFalse;
        return parse_value(id, text, value) ? Steinberg::kResultOk : Steinberg::kResultFalse;
    } catch (const std::bad_alloc&) {
        return Steinberg::kOutOfMemory;
    } catch (...) {
        return Steinberg::kInternalError;
    }
}

ParamValue PLUGIN_API Controller::normalizedParamToPlain(ParamID id, ParamValue value) {
    if (!initialized_) return 0.0;
    if (id == kProgramParamId) return static_cast<ParamValue>(program_index(value));
    if (is_performance_id(id)) return value >= 0.5 ? 1.0 : 0.0;
    if (is_extended_parameter_id(id)) {
        double plain = 0.0;
        return extended_normalized_to_plain(id, value, plain) ? plain : 0.0;
    }
    Event event{};
    return normalized_to_event(id, value, 0, event) ? event.value : 0.0;
}

ParamValue PLUGIN_API Controller::plainParamToNormalized(ParamID id, ParamValue value) {
    if (!initialized_) return 0.0;
    double normalized = 0.0;
    if (id == kProgramParamId) {
        return std::clamp(value / static_cast<double>(kFactoryPresetCount - 1), 0.0, 1.0);
    }
    if (is_performance_id(id)) return value >= 0.5 ? 1.0 : 0.0;
    if (is_extended_parameter_id(id)) {
        return extended_plain_to_normalized(id, value, normalized) ? normalized : 0.0;
    }
    return plain_to_normalized(id, value, normalized) ? normalized : 0.0;
}

Steinberg::tresult PLUGIN_API Controller::getMidiControllerAssignment(
    Steinberg::int32 busIndex, Steinberg::int16 channel,
    Steinberg::Vst::CtrlNumber midiControllerNumber, ParamID& id) {
    if (!initialized_ || busIndex < 0 || busIndex > 2 || channel < 0 || channel > 15 ||
        midiControllerNumber < 0 || midiControllerNumber > 127) {
        return Steinberg::kResultFalse;
    }
    const auto division = busIndex == 0 ? midi_division(static_cast<std::uint8_t>(channel))
                                        : static_cast<std::uint8_t>(busIndex);
    const auto mapped = default_controller_parameter(
        division, static_cast<std::uint8_t>(midiControllerNumber));
    if (mapped == 0) return Steinberg::kResultFalse;
    id = mapped;
    return Steinberg::kResultTrue;
}

ProductionControls Controller::current_production_controls() const noexcept {
    return {cached_console_, cached_extended_};
}

void Controller::apply_factory_preset(std::size_t index) {
    FactoryPreset fp{};
    if (!factory_preset_by_index(index, fp)) return;
    program_ = static_cast<double>(index) / static_cast<double>(kFactoryPresetCount - 1);
    apply_controls(fp.controls);
}

void Controller::apply_controls(const ProductionControls& controls) {
    if (!initialized_) return;
    for (const auto& d : parameter_descriptors()) {
        double plain = 0.0;
        double norm = 0.0;
        if (snapshot_plain(controls.console, d, plain) &&
            plain_to_normalized(d.id, plain, norm)) {
            beginEdit(d.id);
            (void)setParamNormalized(d.id, norm);
            performEdit(d.id, norm);
            endEdit(d.id);
        }
    }
    for (const auto& ext : extended_parameter_descriptors()) {
        double norm = 0.0;
        if (read_extended_parameter(controls.extended, ext.id, norm)) {
            beginEdit(ext.id);
            (void)setParamNormalized(ext.id, norm);
            performEdit(ext.id, norm);
            endEdit(ext.id);
        }
    }
}

void Controller::send_editor_note(Manual manual, std::uint8_t midi_note, bool pressed) {
    send_note_message(static_cast<unsigned>(manual), midi_note, pressed);
}

void Controller::send_editor_pedal(std::uint8_t midi_note, bool pressed) {
    send_note_message(kPedalDivision, midi_note, pressed);
}

void Controller::send_note_message(unsigned division, std::uint8_t midi_note, bool pressed) {
    auto message = Steinberg::owned(allocateMessage());
    if (!message) return;
    message->setMessageID(kEditorNoteMessageId);
    message->getAttributes()->setInt(
        kEditorNoteAttribute,
        static_cast<Steinberg::int64>(midi_note) |
            (static_cast<Steinberg::int64>(division) << 8) |
            (static_cast<Steinberg::int64>(pressed ? 1 : 0) << 16));
    sendMessage(message);
}

void Controller::request_live_telemetry() {
    auto message = Steinberg::owned(allocateMessage());
    if (!message) return;
    message->setMessageID(kLiveTelemetryMessageId);
    sendMessage(message);
}

Steinberg::tresult PLUGIN_API Controller::notify(Steinberg::Vst::IMessage* message) {
    if (message == nullptr || std::strcmp(message->getMessageID(), kLiveTelemetryMessageId) != 0) {
        return EditControllerEx1::notify(message);
    }
    static_assert(std::is_trivially_copyable_v<LiveTelemetry>);
    const void* bytes = nullptr;
    Steinberg::uint32 size = 0;
    if (message->getAttributes()->getBinary(kLiveTelemetryAttribute, bytes, size) !=
            Steinberg::kResultOk ||
        size != sizeof live_) {
        return Steinberg::kResultFalse;
    }
    std::memcpy(&live_, bytes, sizeof live_);
    return Steinberg::kResultOk;
}

void Controller::add_view(EditorView* view) { views_.push_back(view); }

void Controller::remove_view(EditorView* view) noexcept { std::erase(views_, view); }

void Controller::refresh_views() {
    for (auto* view : views_) view->notify_state_changed();
}

} // namespace hammond::vst3
