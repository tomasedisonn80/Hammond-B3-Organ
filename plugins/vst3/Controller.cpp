#include "Controller.h"

#include "EditorView.h"
#include "StateStream.h"
#include "hammond/ParameterBridge.h"
#include "hammond/detail/Decimal.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"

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
    const auto result = EditController::initialize(context);
    if (result != Steinberg::kResultOk) return result;
    values_ = defaults;
    cached_console_ = ControlSnapshot{};
    cached_extended_ = ExtendedSettings{};
    initialized_ = true;
    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API Controller::terminate() {
    if (!initialized_) return Steinberg::kResultFalse;
    initialized_ = false;
    return EditController::terminate();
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
    values_ = values;
    cached_console_ = candidate.console;
    cached_extended_ = candidate.extended;
    return Steinberg::kResultOk;
}

Steinberg::int32 PLUGIN_API Controller::getParameterCount() {
    return initialized_ ? static_cast<Steinberg::int32>(kTotalProductionParameterCount) : 0;
}

Steinberg::tresult PLUGIN_API Controller::getParameterInfo(
    Steinberg::int32 index, ParameterInfo& info) {
    if (!initialized_ || index < 0 ||
        static_cast<std::size_t>(index) >= kTotalProductionParameterCount) {
        return Steinberg::kInvalidArgument;
    }
    const auto idx = static_cast<std::size_t>(index);
    if (idx < kParameterCount) {
        return make_parameter_info(parameter_descriptors()[idx], info)
            ? Steinberg::kResultOk : Steinberg::kInternalError;
    }
    return make_extended_parameter_info(extended_parameter_descriptors()[idx - kParameterCount], info)
        ? Steinberg::kResultOk : Steinberg::kInternalError;
}

ParamValue PLUGIN_API Controller::getParamNormalized(ParamID id) {
    const auto index = parameter_index(id);
    return initialized_ && index < values_.size() ? values_[index] : 0.0;
}

Steinberg::tresult PLUGIN_API Controller::setParamNormalized(ParamID id, ParamValue value) {
    if (!initialized_) return Steinberg::kInvalidArgument;
    if (is_extended_parameter_id(id)) {
        ExtendedSettings candidate = cached_extended_;
        if (!apply_extended_parameter(candidate, id, value)) return Steinberg::kInvalidArgument;
        const auto index = parameter_index(id);
        if (index >= values_.size()) return Steinberg::kResultFalse;
        values_[index] = value;
        cached_extended_ = candidate;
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
    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API Controller::getParamStringByValue(
    ParamID id, ParamValue value, String128 text) {
    if (!initialized_ || text == nullptr) return Steinberg::kInvalidArgument;
    try {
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
        return parse_value(id, text, value) ? Steinberg::kResultOk : Steinberg::kResultFalse;
    } catch (const std::bad_alloc&) {
        return Steinberg::kOutOfMemory;
    } catch (...) {
        return Steinberg::kInternalError;
    }
}

ParamValue PLUGIN_API Controller::normalizedParamToPlain(ParamID id, ParamValue value) {
    if (!initialized_) return 0.0;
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
    if (is_extended_parameter_id(id)) {
        return extended_plain_to_normalized(id, value, normalized) ? normalized : 0.0;
    }
    return plain_to_normalized(id, value, normalized) ? normalized : 0.0;
}

Steinberg::tresult PLUGIN_API Controller::getMidiControllerAssignment(
    Steinberg::int32 busIndex, Steinberg::int16 channel,
    Steinberg::Vst::CtrlNumber midiControllerNumber, ParamID& id) {
    (void)busIndex;
    (void)channel;
    if (!initialized_) return Steinberg::kResultFalse;
    // CC1 (Mod Wheel) and CC64 (Sustain Pedal) control Leslie Speed.
    if (midiControllerNumber == Steinberg::Vst::kCtrlModWheel ||
        midiControllerNumber == Steinberg::Vst::kCtrlSustainOnOff) {
        id = static_cast<ParamID>(ExtendedParamId::LeslieSpeed);
        return Steinberg::kResultTrue;
    }
    // CC11 controls Expression Swell.
    if (midiControllerNumber == Steinberg::Vst::kCtrlExpression) {
        for (const auto& d : parameter_descriptors()) {
            if (d.event_type == EventType::Expression) {
                id = d.id;
                return Steinberg::kResultTrue;
            }
        }
    }
    // CC12..CC20 map to Upper Bank B drawbars 16'..1'.
    if (midiControllerNumber >= 12 && midiControllerNumber <= 20) {
        const auto drawbar = static_cast<std::uint8_t>(midiControllerNumber - 12);
        for (const auto& d : parameter_descriptors()) {
            if (d.event_type == EventType::BankDrawbar && d.manual == Manual::Upper &&
                d.index == kDrawbarCount + drawbar) {
                id = d.id;
                return Steinberg::kResultTrue;
            }
        }
    }
    return Steinberg::kResultFalse;
}

ProductionControls Controller::current_production_controls() const noexcept {
    return {cached_console_, cached_extended_};
}

void Controller::apply_factory_preset(std::size_t index) {
    FactoryPreset fp{};
    if (!initialized_ || !factory_preset_by_index(index, fp)) return;
    for (const auto& d : parameter_descriptors()) {
        double plain = 0.0;
        double norm = 0.0;
        if (snapshot_plain(fp.controls.console, d, plain) &&
            plain_to_normalized(d.id, plain, norm)) {
            beginEdit(d.id);
            (void)setParamNormalized(d.id, norm);
            performEdit(d.id, norm);
            endEdit(d.id);
        }
    }
    for (const auto& ext : extended_parameter_descriptors()) {
        double norm = 0.0;
        if (read_extended_parameter(fp.controls.extended, ext.id, norm)) {
            beginEdit(ext.id);
            (void)setParamNormalized(ext.id, norm);
            performEdit(ext.id, norm);
            endEdit(ext.id);
        }
    }
}

} // namespace hammond::vst3
