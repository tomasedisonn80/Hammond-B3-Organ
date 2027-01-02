#include "Processor.h"

#include "EmbeddedProfile.h"
#include "PluginIds.h"
#include "StateStream.h"
#include "hammond/ConsoleModel.h"
#include "hammond/Playability.h"
#include "hammond/Profile.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <sstream>
#include <string>
#include <variant>

namespace hammond::vst3 {
namespace {

namespace sv = Steinberg::Vst;
using Steinberg::int32;
using Steinberg::tresult;
using ParamIdType = sv::ParamID;

[[nodiscard]] bool valid_boolean(Steinberg::TBool value) noexcept {
    return value == 0 || value == 1;
}

[[nodiscard]] bool valid_mode(int32 value) noexcept {
    return value == sv::kRealtime || value == sv::kPrefetch || value == sv::kOffline;
}

[[nodiscard]] bool valid_channel(Steinberg::int16 value) noexcept {
    return value >= 0 && value < 16;
}

[[nodiscard]] bool valid_pitch(Steinberg::int16 value) noexcept {
    return value >= 0 && value <= 127;
}

[[nodiscard]] bool normalized(double value) noexcept {
    return std::isfinite(value) && value >= 0.0 && value <= 1.0;
}

// No external data/text pointer is dereferenced or retained for an unsupported
// event. Validate its declared scalar domain and necessary pointer/count shape.
// Unsupported custom expression type IDs have no advertised semantics here.
[[nodiscard]] bool valid_unsupported_event(const sv::Event& event) noexcept {
    switch (event.type) {
    case sv::Event::kDataEvent:
        return event.data.type == sv::DataEvent::kMidiSysEx &&
            (event.data.size == 0 || event.data.bytes != nullptr);
    case sv::Event::kPolyPressureEvent:
        return valid_channel(event.polyPressure.channel) &&
            valid_pitch(event.polyPressure.pitch) &&
            normalized(event.polyPressure.pressure) && event.polyPressure.noteId >= -1;
    case sv::Event::kNoteExpressionValueEvent:
        return event.noteExpressionValue.noteId >= 0 &&
            normalized(event.noteExpressionValue.value);
    case sv::Event::kNoteExpressionIntValueEvent:
        return event.noteExpressionIntValue.noteId >= 0;
    case sv::Event::kNoteExpressionTextEvent:
        return event.noteExpressionText.noteId >= 0 &&
            (event.noteExpressionText.textLen == 0 || event.noteExpressionText.text != nullptr);
    case sv::Event::kChordEvent:
        return valid_pitch(event.chord.root) && valid_pitch(event.chord.bassNote) &&
            (event.chord.textLen == 0 || event.chord.text != nullptr);
    case sv::Event::kScaleEvent:
        return valid_pitch(event.scale.root) &&
            (event.scale.textLen == 0 || event.scale.text != nullptr);
    default:
        // Unknown types and output-only LegacyMIDICCOut are not valid input.
        return false;
    }
}

// Positive velocity is a Boolean press in this organ. Retain a bounded 7-bit
// value without allowing a tiny positive native velocity to round to release.
[[nodiscard]] std::uint8_t note_velocity(float velocity) noexcept {
    if (velocity == 0.0F) {
        return 0;
    }
    const double rounded = std::floor(static_cast<double>(velocity) * 127.0 + 0.5);
    return static_cast<std::uint8_t>(std::max(1.0, rounded));
}

[[nodiscard]] bool valid_sample_range(float* address, std::size_t frames,
                                      std::uintptr_t& begin,
                                      std::uintptr_t& end) noexcept {
    if (address == nullptr || frames > std::numeric_limits<std::size_t>::max() / sizeof(float)) {
        return false;
    }
    const auto bytes = frames * sizeof(float);
    begin = reinterpret_cast<std::uintptr_t>(address);
    if (begin % alignof(float) != 0 ||
        bytes > std::numeric_limits<std::uintptr_t>::max() - begin) {
        return false;
    }
    end = begin + bytes;
    return true;
}

// Continuous parameter ramps are re-evaluated at least this often.
constexpr std::int32_t kRampStepFrames = 64;

[[nodiscard]] bool generator_parameter(std::uint32_t id) noexcept {
    switch (static_cast<ExtendedParamId>(id)) {
    case ExtendedParamId::TonewheelModel:
    case ExtendedParamId::LeakageLevel:
    case ExtendedParamId::TapLoading:
    case ExtendedParamId::PedalSustain:
    case ExtendedParamId::GeneratorRun:
    case ExtendedParamId::DryBypassMode: return true;
    default: return false;
    }
}

[[nodiscard]] std::uint32_t host_offset(const HostMusicalEvent& event) noexcept {
    return std::visit([](const auto& note) noexcept { return note.offset; }, event);
}

} // namespace

// Consumes every point at or before `sample`. A host ramp starts from the value
// held before the block (offset -1); switches hold until their point.
void Processor::AutomationLane::advance(std::int32_t sample) noexcept {
    while (next < count) {
        std::int32_t offset = 0;
        double value = 0.0;
        if (source->getPoint(next, offset, value) != Steinberg::kResultOk) {
            next = count;
            return;
        }
        if (offset > sample) {
            right_offset = offset;
            right_value = value;
            return;
        }
        left_offset = offset;
        left_value = value;
        reached = true;
        ++next;
    }
}

bool Processor::AutomationLane::ramping() const noexcept {
    return !discrete && next < count && right_value != left_value;
}

double Processor::AutomationLane::value(std::int32_t sample) const noexcept {
    if (!ramping()) return left_value;
    return left_value + (right_value - left_value) *
        static_cast<double>(sample - left_offset) /
        static_cast<double>(right_offset - left_offset);
}

void Processor::apply_lanes(std::int32_t sample) noexcept {
    for (std::size_t i = 0; i < lane_count_; ++i) {
        auto& lane = lanes_[i];
        lane.advance(sample);
        if (!lane.reached && !lane.ramping()) continue;
        const double value = lane.value(sample);
        if (lane.id == kBypassParamId) {
            bypass_now_ = value >= 0.5;
        } else if (lane.id == kLeslieSwitchParamId) {
            extended_.leslie_speed = value >= 0.5 ? LeslieSpeed::Fast : LeslieSpeed::Slow;
        } else {
            (void)apply_extended_parameter(extended_, lane.id, value);
        }
    }
}

std::int32_t Processor::next_boundary(std::int32_t sample, std::int32_t frames) const noexcept {
    std::int32_t next = frames;
    for (std::size_t i = 0; i < lane_count_; ++i) {
        const auto& lane = lanes_[i];
        if (lane.next >= lane.count) continue;
        next = std::min(next, lane.right_offset);
        if (lane.ramping()) next = std::min(next, sample + kRampStepFrames);
    }
    return next;
}

// Host values reached by the end of the block, for state saving.
void Processor::publish_lanes() noexcept {
    for (std::size_t i = 0; i < lane_count_; ++i) {
        const auto id = lanes_[i].id;
        if (id == kBypassParamId) {
            bypass_.store(bypass_now_, std::memory_order_relaxed);
            continue;
        }
        const auto target = id == kLeslieSwitchParamId
            ? static_cast<std::uint32_t>(ExtendedParamId::LeslieSpeed) : id;
        double norm = 0.0;
        (void)read_extended_parameter(extended_, target, norm);
        extended_atomic_[target - kExtendedParameterIdBase].store(norm, std::memory_order_relaxed);
    }
}

// Rebases frames [begin, end) of this block's core curves and notes. A curve
// that continues past `end` gets a point on the last frame of the segment, so
// cutting the block does not bend it.
bool Processor::slice_input(std::int32_t begin, std::int32_t end, bool last,
                            std::size_t queue_count, std::size_t musical_count,
                            std::size_t& sliced_music) noexcept {
    std::size_t used = 0;
    for (std::size_t q = 0; q < queue_count; ++q) {
        const auto source = queues_[q].points;
        const auto start = used;
        std::int32_t left_offset = begin - 1;
        double left = 0.0;
        if (!timeline_.normalized_anchor(queues_[q].parameter_id, left)) return false;
        HostCarryEvent carried{};
        for (std::size_t i = 0; begin == 0 && timeline_.carry_event(i, carried); ++i) {
            const auto* point = std::get_if<HostParameterCarry>(&carried);
            if (point != nullptr && point->parameter_id == queues_[q].parameter_id) {
                left = point->normalized;
                left_offset = 0;
            }
        }
        std::size_t index = 0;
        while (index < source.size() && source[index].offset < begin) ++index;
        for (; index < source.size() &&
               (source[index].offset < end || (last && source[index].offset == end)); ++index) {
            if (used == sliced_points_.size()) return false;
            left_offset = source[index].offset;
            left = source[index].normalized;
            sliced_points_[used++] = {left_offset - begin, left};
        }
        if (!last && index < source.size() && left_offset < end - 1 &&
            source[index].normalized != left) {
            if (used == sliced_points_.size()) return false;
            const double value = left + (source[index].normalized - left) *
                static_cast<double>(end - 1 - left_offset) /
                static_cast<double>(source[index].offset - left_offset);
            sliced_points_[used++] = {end - 1 - begin, std::clamp(value, 0.0, 1.0)};
        }
        sliced_queues_[q] = {queues_[q].parameter_id,
                             {sliced_points_.data() + start, used - start}};
    }
    sliced_music = 0;
    for (std::size_t i = 0; i < musical_count; ++i) {
        const auto offset = static_cast<std::int32_t>(host_offset(musical_[i]));
        if (offset < begin || offset > end || (!last && offset == end)) continue;
        auto& copy = sliced_musical_[sliced_music++];
        copy = musical_[i];
        std::visit([begin](auto& note) noexcept {
            note.offset -= static_cast<std::uint32_t>(begin);
        }, copy);
    }
    return true;
}

HostTimelineResult Processor::render_timeline(
    std::size_t begin, std::size_t frames, std::span<const HostParameterQueue> queues,
    std::span<const HostMusicalEvent> musical,
    std::span<const ControlSnapshot> restores) noexcept {
    const auto count = static_cast<std::uint32_t>(frames);
    if (extended_.dry_bypass_mode || !split_bufs_) {
        return timeline_.process(count, {mono_.data() + begin, frames}, queues, musical, restores);
    }
    const auto voicing = (extended_.tonewheel_model == TonewheelModel::RecappedClean)
                             ? TonewheelVoicing::RecappedClean
                         : (extended_.tonewheel_model == TonewheelModel::AgedGritty)
                             ? TonewheelVoicing::AgedGritty
                             : TonewheelVoicing::Vintage1958;
    PhysicalSplitOptions options{};
    options.voicing = voicing;
    options.leakage_level = extended_.leakage_level;
    options.pedal_sustain = extended_.pedal_sustain;
    options.tap_loading = extended_.tap_loading;
    options.generator_run = extended_.generator_run;
    options.percussion_output = {split_bufs_->percussion.data() + begin, frames};
    options.wheel_gains = production_post_.wheel_gains();
    options.key_thump_output = {split_bufs_->key_thump.data() + begin, frames};
    options.pedal_thump_output = {split_bufs_->pedal_thump.data() + begin, frames};
    options.expression_output = {split_bufs_->expression.data() + begin, frames};
    options.shaft_speed_output = {split_bufs_->shaft_speed.data() + begin, frames};
    options.percussion_click_output = {split_bufs_->percussion_click.data() + begin, frames};
    auto& b = *split_bufs_;
    return timeline_.process_split(
        count, {b.upper.data() + begin, frames}, {b.lower.data() + begin, frames},
        {b.pedal.data() + begin, frames}, {b.click_upper.data() + begin, frames},
        {b.click_lower.data() + begin, frames}, {b.busbar_load.data() + begin, frames},
        queues, musical, restores, options);
}

bool Processor::render_post(std::size_t begin, std::size_t frames, bool dry) noexcept {
    if (frames == 0) return true;
    const auto count = static_cast<std::uint32_t>(frames);
    const std::span<float> left{left_buf_.data() + begin, frames};
    const std::span<float> right{right_buf_.data() + begin, frames};
    const double expression = timeline_.engine().expression();
    if (dry) {
        return production_post_.process_post_chain(
                   count, {mono_.data() + begin, frames}, expression, left, right) == Status::Ok;
    }
    auto& b = *split_bufs_;
    return production_post_.process_split_chain(
               count, {b.upper.data() + begin, frames}, {b.lower.data() + begin, frames},
               {b.pedal.data() + begin, frames}, {b.click_upper.data() + begin, frames},
               {b.click_lower.data() + begin, frames}, {b.busbar_load.data() + begin, frames},
               expression, left, right, {b.percussion.data() + begin, frames},
               {b.key_thump.data() + begin, frames},
               {b.pedal_thump.data() + begin, frames},
               {b.expression.data() + begin, frames},
               {b.percussion_click.data() + begin, frames},
               {b.shaft_speed.data() + begin, frames}) == Status::Ok;
}

// Host bypass: the organ keeps playing underneath; its output fades out.
void Processor::fade_bypass(std::size_t begin, std::size_t frames) noexcept {
    if (!bypass_now_ && bypass_gain_ == 1.0) return;
    const double step = 1.0 / (0.01 * processSetup.sampleRate);
    for (std::size_t i = begin; i < begin + frames; ++i) {
        bypass_gain_ = bypass_now_ ? std::max(0.0, bypass_gain_ - step)
                                   : std::min(1.0, bypass_gain_ + step);
        left_buf_[i] *= static_cast<float>(bypass_gain_);
        right_buf_[i] *= static_cast<float>(bypass_gain_);
    }
}

Processor::Processor() : split_bufs_(std::make_unique<SplitBuffers>()) {
    setControllerClass(kControllerClassId);
    for (std::size_t i = 0; i < kExtendedParameterCount; ++i) {
        double norm = 0.0;
        (void)read_extended_parameter(extended_, kExtendedParameterIdBase + static_cast<std::uint32_t>(i), norm);
        extended_atomic_[i].store(norm, std::memory_order_relaxed);
    }
}

Steinberg::FUnknown* Processor::createInstance(void* /*context*/) {
    try {
        return static_cast<sv::IAudioProcessor*>(new Processor());
    } catch (...) {
        return nullptr;
    }
}

tresult PLUGIN_API Processor::initialize(Steinberg::FUnknown* context) {
    if (initialized_) {
        return Steinberg::kResultFalse;
    }
    // Parsing and all SDK bus construction happen before audio can start.
    try {
        if (!profile_loaded_) {
            if (kEmbeddedProfileText.empty() || kEmbeddedProfileText.size() > kMaxCompiledProfileBytes) {
                return Steinberg::kResultFalse;
            }
            std::istringstream input{std::string{kEmbeddedProfileText}};
            std::string error;
            RuntimeProfile candidate{};
            if (!load_runtime_profile(input, candidate, error)) {
                return Steinberg::kResultFalse;
            }
            profile_ = candidate;
            profile_loaded_ = true;
        }
        const auto result = AudioEffect::initialize(context);
        if (result != Steinberg::kResultOk) {
            return result;
        }
        addAudioOutput(STR16("Dry stereo"), sv::SpeakerArr::kStereo);
        addEventInput(STR16("Upper"), 16);
        addEventInput(STR16("Lower"), 16, sv::kAux);
        addEventInput(STR16("Pedals"), 16, sv::kAux);
        initialized_ = true;
        return Steinberg::kResultOk;
    } catch (...) {
        // A partially constructed bus set is never published as initialized.
        (void)AudioEffect::terminate();
        return Steinberg::kOutOfMemory;
    }
}

tresult PLUGIN_API Processor::terminate() {
    if (!initialized_ || active_ || processing_) {
        return Steinberg::kResultFalse;
    }
    const auto result = AudioEffect::terminate();
    if (result == Steinberg::kResultOk) {
        initialized_ = false;
    }
    // A host reinitializing this same object does not reset its musical epoch
    // or accepted state queue. Object destruction/construction creates a new one.
    return result;
}

tresult PLUGIN_API Processor::setActive(Steinberg::TBool state) {
    if (!valid_boolean(state)) {
        return Steinberg::kInvalidArgument;
    }
    if (!initialized_ || processing_ || active_ == (state != 0) ||
        (state != 0 && !prepared_)) {
        return Steinberg::kResultFalse;
    }
    if (state == 0) {
        const auto reset = reset_processing_state();
        if (reset != Steinberg::kResultOk) return reset;
    }
    active_ = state != 0;
    return Steinberg::kResultOk;
}

// Deactivation is not real time: drop held notes, pedals and every tail, but
// keep the sound that was set up.
tresult Processor::reset_processing_state() noexcept {
    const auto controls = timeline_.engine().controls_snapshot();
    const auto maximum = static_cast<std::uint32_t>(processSetup.maxSamplesPerBlock);
    if (timeline_.prepare(profile_,
                          ProcessSpec{processSetup.sampleRate, maximum, kNativeInitialSeed, 0},
                          make_vintage_console_model()) != Status::Ok ||
        !timeline_.process(0, {}, {}, {}, {&controls, 1}) ||
        production_post_.prepare_post_chain(processSetup.sampleRate, maximum) != Status::Ok) {
        return Steinberg::kResultFalse;
    }
    (void)production_post_.set_extended_settings(extended_);
    note_read_.store(note_write_.load(std::memory_order_acquire), std::memory_order_release);
    bypass_gain_ = bypass_.load(std::memory_order_relaxed) ? 0.0 : 1.0;
    return Steinberg::kResultOk;
}

tresult PLUGIN_API Processor::activateBus(
    sv::MediaType type, sv::BusDirection direction, int32 index, Steinberg::TBool state) {
    if (!valid_boolean(state) || index < 0 ||
        (direction != sv::kInput && direction != sv::kOutput) ||
        (type != sv::kAudio && type != sv::kEvent)) {
        return Steinberg::kInvalidArgument;
    }
    if (!initialized_ || processing_) {
        return Steinberg::kResultFalse;
    }
    return AudioEffect::activateBus(type, direction, index, state);
}

tresult PLUGIN_API Processor::getRoutingInfo(sv::RoutingInfo& input, sv::RoutingInfo& output) {
    if (!initialized_ || input.mediaType != sv::kEvent || input.busIndex < 0 ||
        input.busIndex >= 3 || input.channel < -1 || input.channel >= 16) {
        return Steinberg::kInvalidArgument;
    }
    output = {sv::kAudio, 0, -1};
    return Steinberg::kResultOk;
}

tresult PLUGIN_API Processor::setBusArrangements(
    sv::SpeakerArrangement* /*inputs*/, int32 input_count,
    sv::SpeakerArrangement* outputs, int32 output_count) {
    if (input_count < 0 || output_count < 0 || (output_count > 0 && outputs == nullptr)) {
        return Steinberg::kInvalidArgument;
    }
    if (!initialized_ || processing_ || input_count != 0 || output_count != 1) {
        return Steinberg::kResultFalse;
    }
    return outputs[0] == sv::SpeakerArr::kStereo ? Steinberg::kResultOk : Steinberg::kResultFalse;
}

tresult PLUGIN_API Processor::canProcessSampleSize(int32 symbolic_sample_size) {
    return symbolic_sample_size == sv::kSample32 ? Steinberg::kResultTrue : Steinberg::kResultFalse;
}

tresult PLUGIN_API Processor::setupProcessing(sv::ProcessSetup& setup) {
    if (!initialized_ || active_ || processing_) {
        return Steinberg::kResultFalse;
    }
    if (!valid_mode(setup.processMode) || setup.symbolicSampleSize != sv::kSample32 ||
        setup.maxSamplesPerBlock < 1 ||
        setup.maxSamplesPerBlock > static_cast<int32>(kHardMaxBlockFrames) ||
        !is_supported_sample_rate(setup.sampleRate)) {
        return Steinberg::kInvalidArgument;
    }
    const auto maximum = static_cast<std::uint32_t>(setup.maxSamplesPerBlock);
    const auto result = prepared_ ? timeline_.reconfigure(setup.sampleRate, maximum) :
        timeline_.prepare(profile_, ProcessSpec{setup.sampleRate, maximum, kNativeInitialSeed, 0},
                          make_vintage_console_model());
    if (result != Status::Ok) {
        return Steinberg::kResultFalse;
    }
    if (production_post_.prepare_post_chain(setup.sampleRate, maximum) != Status::Ok) {
        return Steinberg::kResultFalse;
    }
    (void)production_post_.set_extended_settings(extended_);
    processSetup = setup;
    prepared_ = true;
    return Steinberg::kResultOk;
}

tresult PLUGIN_API Processor::setProcessing(Steinberg::TBool state) {
    if (!valid_boolean(state)) {
        return Steinberg::kInvalidArgument;
    }
    if (!initialized_ || !prepared_ || !active_) {
        return Steinberg::kResultFalse;
    }
    processing_ = state != 0;
    return Steinberg::kResultOk;
}

Steinberg::uint32 PLUGIN_API Processor::getTailSamples() {
    // Held notes and the shared generator are not suspended by a silence hint.
    // This conservative declaration is not a delay/reverb or device guarantee.
    return sv::kInfiniteTail;
}

bool Processor::admit_output(sv::ProcessData& data, OutputView& output) noexcept {
    if (data.numInputs != 0 || data.numOutputs < 0 || data.numOutputs > 1) {
        return false;
    }
    if (data.numOutputs == 0) {
        return true;
    }
    if (data.outputs == nullptr) {
        return false;
    }
    auto& bus = data.outputs[0];
    if (bus.numChannels == 0 && data.numSamples == 0) {
        output = {&bus, nullptr, nullptr, false, true};
        return true;
    }
    if (bus.numChannels != 2 || bus.channelBuffers32 == nullptr) {
        return false;
    }
    const auto* configured = getAudioOutput(0);
    if (configured == nullptr) {
        return false;
    }
    if (!configured->isActive()) {
        // Inactive buses have a channel array but may have null sample pointers.
        // Neither their samples nor their existing flags are written.
        output = {&bus, nullptr, nullptr, false, false};
        return true;
    }
    auto* const left = bus.channelBuffers32[0];
    auto* const right = bus.channelBuffers32[1];
    if (data.numSamples > 0) {
        std::uintptr_t left_begin = 0;
        std::uintptr_t left_end = 0;
        std::uintptr_t right_begin = 0;
        std::uintptr_t right_end = 0;
        const auto frames = static_cast<std::size_t>(data.numSamples);
        if (!valid_sample_range(left, frames, left_begin, left_end) ||
            !valid_sample_range(right, frames, right_begin, right_end)) {
            return false;
        }
        if (left_begin != right_begin && left_begin < right_end && right_begin < left_end) {
            return false;
        }
    }
    output = {&bus, left, right, data.numSamples > 0, true};
    return true;
}

bool Processor::admit_input(sv::ProcessData& data, NativeProcessDiagnostics& report,
                            std::size_t& queue_count, std::size_t& musical_count) noexcept {
    const auto event_count = data.inputEvents == nullptr ? 0 : data.inputEvents->getEventCount();
    const auto parameter_count = data.inputParameterChanges == nullptr ? 0 :
        data.inputParameterChanges->getParameterCount();
    if (event_count < 0 || event_count > static_cast<int32>(kMaxEventsPerBlock) ||
        parameter_count < 0 || parameter_count > static_cast<int32>(kTotalProductionParameterCount + kPerformanceParameterCount)) {
        return false;
    }
    auto raw_count = static_cast<std::size_t>(event_count) + timeline_.carry_count();
    if (raw_count > kMaxEventsPerBlock) {
        return false;
    }
    report.raw_events = static_cast<std::uint32_t>(event_count);
    std::size_t point_count = 0;
    std::array<bool, kExtendedParameterCount> seen_extended{};
    // A program change goes first, so that knob moves in the same block win.
    program_pending_ = false;
    std::array<bool, 3> seen_performance{};
    lane_count_ = 0;
    const auto add_lane = [&](sv::IParamValueQueue* source, std::uint32_t id, int32 count,
                              bool discrete, double initial) noexcept {
        auto& lane = lanes_[lane_count_++];
        lane = {};
        lane.source = source;
        lane.id = id;
        lane.count = count;
        lane.discrete = discrete;
        lane.left_value = initial;
        std::int32_t offset = 0;
        double value = 0.0;
        if (source->getPoint(0, offset, value) == Steinberg::kResultOk) {
            lane.right_offset = offset;
            lane.right_value = value;
        }
    };
    for (int32 queue_index = 0; queue_index < parameter_count; ++queue_index) {
        auto* const source = data.inputParameterChanges->getParameterData(queue_index);
        if (source == nullptr) {
            return false;
        }
        const auto id = source->getParameterId();
        if (id != kLeslieSwitchParamId && id != kBypassParamId && id != kProgramParamId) {
            continue;
        }
        const auto slot = static_cast<std::size_t>(id - kLeslieSwitchParamId);
        if (seen_performance[slot]) return false;
        seen_performance[slot] = true;
        const auto count = source->getPointCount();
        if (count < 0) return false;
        int32 offset = -1;
        double value = 0.0;
        int32 previous_offset = -1;
        for (int32 point_index = 0; point_index < count; ++point_index) {
            if (source->getPoint(point_index, offset, value) != Steinberg::kResultOk ||
                offset < 0 || offset > data.numSamples || offset < previous_offset ||
                !normalized(value)) {
                return false;
            }
            previous_offset = offset;
        }
        if (count == 0) continue;
        if (id == kBypassParamId) {
            add_lane(source, id, count, true, bypass_now_ ? 1.0 : 0.0);
        } else if (id == kProgramParamId) {
            FactoryPreset preset{};
            if (factory_preset_by_index(program_index(value), preset)) {
                extended_ = preset.controls.extended;
                program_console_ = preset.controls.console;
                program_pending_ = true;
                for (std::size_t i = 0; i < kExtendedParameterCount; ++i) {
                    double norm = 0.0;
                    (void)read_extended_parameter(
                        extended_, kExtendedParameterIdBase + static_cast<std::uint32_t>(i), norm);
                    extended_atomic_[i].store(norm, std::memory_order_relaxed);
                }
            }
        }
    }
    // The Slow/Fast switch lane goes before the parameter lanes, so an explicit
    // Leslie Speed curve in the same block wins.
    for (int32 queue_index = 0; queue_index < parameter_count; ++queue_index) {
        auto* const source = data.inputParameterChanges->getParameterData(queue_index);
        const auto count = source->getPointCount();
        if (source->getParameterId() == kLeslieSwitchParamId && count > 0) {
            add_lane(source, kLeslieSwitchParamId, count, true, 0.0);
        }
    }
    for (int32 queue_index = 0; queue_index < parameter_count; ++queue_index) {
        auto* const source = data.inputParameterChanges->getParameterData(queue_index);
        if (source == nullptr) {
            return false;
        }
        const auto id = source->getParameterId();
        if (id == kLeslieSwitchParamId || id == kBypassParamId || id == kProgramParamId) {
            continue;
        }
        if (is_extended_parameter_id(id)) {
            const auto ext_idx = static_cast<std::size_t>(id - kExtendedParameterIdBase);
            if (seen_extended[ext_idx]) return false;
            seen_extended[ext_idx] = true;
            const auto count = source->getPointCount();
            if (count < 0) return false;
            int32 previous_offset = -1;
            for (int32 point_index = 0; point_index < count; ++point_index) {
                int32 offset = -1;
                double value = 0.0;
                if (source->getPoint(point_index, offset, value) != Steinberg::kResultOk ||
                    offset < 0 || offset > data.numSamples || offset < previous_offset ||
                    !normalized(value)) {
                    return false;
                }
                previous_offset = offset;
            }
            if (count > 0) {
                double current = 0.0;
                ExtendedParameterDescriptor info{};
                if (!read_extended_parameter(extended_, id, current) ||
                    !extended_parameter_descriptor(id, info)) {
                    return false;
                }
                add_lane(source, id, count, info.step_count > 0, current);
            }
            continue;
        }
        ParameterDescriptor descriptor{};
        if (!parameter_descriptor(id, descriptor)) {
            return false;
        }
        for (std::size_t previous = 0; previous < queue_count; ++previous) {
            if (queues_[previous].parameter_id == id) {
                return false;
            }
        }
        const auto count = source->getPointCount();
        if (count < 0 || static_cast<std::size_t>(count) > kMaxEventsPerBlock - raw_count) {
            return false;
        }
        const auto start = point_count;
        int32 previous_offset = -1;
        for (int32 point_index = 0; point_index < count; ++point_index) {
            int32 offset = -1;
            double value = 0.0;
            if (source->getPoint(point_index, offset, value) != Steinberg::kResultOk ||
                offset < 0 || offset > data.numSamples || offset < previous_offset ||
                !normalized(value)) {
                return false;
            }
            points_[point_count++] = {offset, value};
            previous_offset = offset;
        }
        const auto size = static_cast<std::size_t>(count);
        queues_[queue_count++] = {id, {points_.data() + start, size}};
        raw_count += size;
    }
    report.raw_parameter_points = static_cast<std::uint32_t>(point_count);

    // Keys clicked in the plugin's own editor play at the start of the block.
    for (auto read = note_read_.load(std::memory_order_relaxed);
         read != note_write_.load(std::memory_order_acquire) && musical_count < musical_.size();
         note_read_.store(++read, std::memory_order_release)) {
        const std::uint32_t packed = editor_notes_[read % editor_notes_.size()];
        const auto pitch = static_cast<std::uint8_t>(packed & 0xFFU);
        const bool down = (packed & 0x10000U) != 0;
        const auto division = static_cast<std::uint8_t>((packed >> 8U) & 3U);
        const auto velocity = static_cast<std::uint8_t>(down ? 100 : 0);
        const auto note_id = static_cast<std::int32_t>(0x7FFF0000U + pitch);
        if (division == kPedalDivision) {
            musical_[musical_count++] = PedalNoteEvent{
                0, down ? PedalNoteKind::On : PedalNoteKind::Off, 0, 15,
                PedalId{static_cast<std::uint8_t>(pitch - 35)}, velocity, note_id};
        } else {
            musical_[musical_count++] = HostNoteEvent{
                0, down ? HostNoteKind::On : HostNoteKind::Off, division, 15, pitch, velocity,
                note_id};
        }
    }

    int32 previous_offset = -1;
    for (int32 event_index = 0; event_index < event_count; ++event_index) {
        sv::Event event{};
        if (data.inputEvents->getEvent(event_index, event) != Steinberg::kResultOk ||
            event.busIndex < 0 || event.busIndex >= 3 ||
            event.sampleOffset < 0 || event.sampleOffset > data.numSamples ||
            event.sampleOffset < previous_offset || !std::isfinite(event.ppqPosition)) {
            return false;
        }
        previous_offset = event.sampleOffset;
        const bool on = event.type == sv::Event::kNoteOnEvent;
        if (!on && event.type != sv::Event::kNoteOffEvent) {
            if (!valid_unsupported_event(event)) {
                return false;
            }
            ++report.filtered_unsupported_events;
            continue;
        }
        const auto channel = on ? event.noteOn.channel : event.noteOff.channel;
        const auto pitch = on ? event.noteOn.pitch : event.noteOff.pitch;
        const auto velocity = on ? event.noteOn.velocity : event.noteOff.velocity;
        const auto note_id = on ? event.noteOn.noteId : event.noteOff.noteId;
        const auto tuning = on ? event.noteOn.tuning : event.noteOff.tuning;
        if (!valid_channel(channel) || !valid_pitch(pitch) || !normalized(velocity) ||
            note_id < -1 || !std::isfinite(tuning)) {
            return false;
        }
        if (tuning != 0.0F) {
            ++report.ignored_note_tuning;
        }
        // Bus 0 follows MIDI channels 1/2/3; the Lower and Pedals buses are fixed.
        const int32 division = event.busIndex == 0
            ? midi_division(static_cast<std::uint8_t>(channel)) : event.busIndex;
        const int32 maximum_pitch = division == kPedalDivision ? 60 : kMaxManualMidiNote;
        if (pitch < kMinManualMidiNote || pitch > maximum_pitch) {
            ++report.filtered_pitch_events;
            continue;
        }
        const auto* const bus = getEventInput(event.busIndex);
        if (bus == nullptr || !bus->isActive()) {
            return false;
        }
        const auto offset = static_cast<std::uint32_t>(event.sampleOffset);
        const auto native_channel = static_cast<std::uint8_t>(channel);
        const auto native_velocity = on ? note_velocity(velocity) : std::uint8_t{0};
        if (musical_count == musical_.size()) {
            return false;
        }
        if (division == kPedalDivision) {
            musical_[musical_count++] = PedalNoteEvent{
                offset, on ? PedalNoteKind::On : PedalNoteKind::Off, 0, native_channel,
                PedalId{static_cast<std::uint8_t>(pitch - 35)}, native_velocity, note_id};
        } else {
            // Bus stays the physical input; channel and split only pick the manual.
            // The split settings in force at this note's own sample.
            ExtendedSettings split = extended_;
            for (std::size_t i = 0; i < lane_count_; ++i) {
                if (lanes_[i].id != static_cast<std::uint32_t>(ExtendedParamId::MidiSplitEnabled) &&
                    lanes_[i].id != static_cast<std::uint32_t>(ExtendedParamId::MidiSplitNote)) {
                    continue;
                }
                auto lane = lanes_[i];
                lane.advance(event.sampleOffset);
                if (lane.reached) {
                    (void)apply_extended_parameter(split, lane.id, lane.left_value);
                }
            }
            musical_[musical_count++] = HostNoteEvent{
                offset, on ? HostNoteKind::On : HostNoteKind::Off,
                static_cast<std::uint8_t>(event.busIndex), native_channel,
                static_cast<std::uint8_t>(pitch), native_velocity, note_id,
                midi_note_route(split, static_cast<std::uint8_t>(division),
                                static_cast<std::uint8_t>(pitch))};
        }
    }
    report.translated_notes = static_cast<std::uint32_t>(musical_count);
    return true;
}

tresult PLUGIN_API Processor::process(sv::ProcessData& data) {
    if (!initialized_ || !prepared_ || !active_ || !processing_) {
        return Steinberg::kResultFalse;
    }
    if (data.symbolicSampleSize != sv::kSample32 || !valid_mode(data.processMode) ||
        ((data.processMode == sv::kOffline) != (processSetup.processMode == sv::kOffline)) ||
        data.numSamples < 0 || data.numSamples > processSetup.maxSamplesPerBlock) {
        return Steinberg::kInvalidArgument;
    }
    OutputView output{};
    if (!admit_output(data, output)) {
        return Steinberg::kInvalidArgument;
    }
    if (extended_dirty_.exchange(false, std::memory_order_acquire)) {
        for (std::size_t i = 0; i < kExtendedParameterCount; ++i) {
            const double val = extended_atomic_[i].load(std::memory_order_relaxed);
            (void)apply_extended_parameter(extended_, kExtendedParameterIdBase + static_cast<std::uint32_t>(i), val);
        }
    }
    NativeProcessDiagnostics report{};
    report.frames = static_cast<std::uint32_t>(data.numSamples);
    std::size_t queue_count = 0;
    std::size_t musical_count = 0;
    bypass_now_ = bypass_.load(std::memory_order_relaxed);
    if (!admit_input(data, report, queue_count, musical_count)) {
        return Steinberg::kInvalidArgument;
    }
    StateExchangeBatch batch{};
    if (state_exchange_.audio_peek(batch) != StateExchangeStatus::Ok ||
        state_exchange_.audio_can_commit(batch) != StateExchangeStatus::Ok) {
        return Steinberg::kResultFalse;
    }
    // Restores for this block: saved states, then any program change.
    std::array<ControlSnapshot, 4> restores{};
    std::size_t restore_count = 0;
    for (const auto& snapshot : batch.snapshots()) {
        if (restore_count < restores.size()) restores[restore_count++] = snapshot;
    }
    if (program_pending_) {
        restore_count = std::min(restore_count, restores.size() - 1);
        restores[restore_count++] = program_console_;
    }
    const std::span<const ControlSnapshot> pending{restores.data(), restore_count};
    const auto frames = static_cast<std::size_t>(data.numSamples);
    const auto total = data.numSamples;

    // The block is cut wherever an automated value changes. The organ itself is
    // only cut when a generator setting moves; the effects follow every cut.
    bool cut_generator = false;
    for (std::size_t i = 0; i < lane_count_; ++i) {
        cut_generator = cut_generator || generator_parameter(lanes_[i].id);
    }
    // A zero-frame call takes every value at once.
    apply_lanes(total == 0 ? std::numeric_limits<std::int32_t>::max() : 0);

    const std::span<const HostParameterQueue> all_queues{queues_.data(), queue_count};
    const std::span<const HostMusicalEvent> all_musical{musical_.data(), musical_count};
    bool dry = extended_.dry_bypass_mode || !split_bufs_;
    if (!cut_generator) {
        report.timeline = render_timeline(0, frames, all_queues, all_musical, pending);
        if (!report.timeline) {
            return Steinberg::kResultFalse;
        }
    } else {
        rollback_ = timeline_;
    }
    std::int32_t begin = 0;
    do {
        const auto end = total == 0 ? 0 : next_boundary(begin, total);
        const auto length = static_cast<std::size_t>(end - begin);
        const auto start = static_cast<std::size_t>(begin);
        (void)production_post_.set_extended_settings(extended_);
        if (cut_generator) {
            std::size_t sliced_music = 0;
            HostTimelineResult part{};
            const bool sliced = slice_input(begin, end, end == total, queue_count,
                                            musical_count, sliced_music);
            if (sliced) {
                part = render_timeline(start, length, {sliced_queues_.data(), queue_count},
                    {sliced_musical_.data(), sliced_music},
                    begin == 0 ? pending : std::span<const ControlSnapshot>{});
            }
            if (!sliced || !part) {
                timeline_ = rollback_;
                return Steinberg::kResultFalse;
            }
            report.timeline.status = part.status;
            report.timeline.input_records_consumed += part.input_records_consumed;
            report.timeline.carried_records_consumed += part.carried_records_consumed;
            report.timeline.restores_consumed += part.restores_consumed;
            report.timeline.physical_events_applied += part.physical_events_applied;
            report.timeline.engine_calls += part.engine_calls;
            dry = extended_.dry_bypass_mode || !split_bufs_;
        }
        if (!render_post(start, length, dry)) {
            return Steinberg::kResultFalse;
        }
        fade_bypass(start, length);
        begin = end;
        if (begin < total) apply_lanes(begin);
    } while (begin < total);
    // Points on the block boundary take effect from the next block.
    apply_lanes(std::numeric_limits<std::int32_t>::max());
    publish_lanes();
    (void)state_exchange_.audio_commit(batch, timeline_.engine().controls_snapshot());
    (void)production_post_.set_extended_settings(extended_);
    // Meters show what leaves the plugin, after any bypass fade.
    auto rotor = production_post_.telemetry();
    rotor.peak_left = 0.0F;
    rotor.peak_right = 0.0F;
    report.rendered_silence = true;
    for (std::size_t i = 0; i < frames; ++i) {
        if (left_buf_[i] != 0.0F || right_buf_[i] != 0.0F) report.rendered_silence = false;
        rotor.peak_left = std::max(rotor.peak_left, std::fabs(left_buf_[i]));
        rotor.peak_right = std::max(rotor.peak_right, std::fabs(right_buf_[i]));
    }
    live_.publish(rotor, held_keys(timeline_.engine()));
    report.connected_output = output.write_samples;
    if (output.write_samples) {
        std::copy_n(left_buf_.data(), frames, output.left);
        if (output.right != output.left) {
            std::copy_n(right_buf_.data(), frames, output.right);
        }
    }
    if (output.write_flags) {
        output.bus->silenceFlags = output.bus->numChannels == 0 ? 0U :
            (report.rendered_silence ? 3U : 0U);
    }
    last_process_ = report;
    return Steinberg::kResultOk;
}

tresult PLUGIN_API Processor::notify(sv::IMessage* message) {
    if (message == nullptr) {
        return Steinberg::kInvalidArgument;
    }
    if (std::strcmp(message->getMessageID(), kLiveTelemetryMessageId) == 0) {
        auto reply = Steinberg::owned(allocateMessage());
        if (!reply) return Steinberg::kResultFalse;
        const LiveTelemetry live = live_.read();
        reply->setMessageID(kLiveTelemetryMessageId);
        reply->getAttributes()->setBinary(kLiveTelemetryAttribute, &live,
                                          static_cast<Steinberg::uint32>(sizeof live));
        return sendMessage(reply);
    }
    if (std::strcmp(message->getMessageID(), kEditorNoteMessageId) != 0) {
        return AudioEffect::notify(message);
    }
    Steinberg::int64 packed = 0;
    if (message->getAttributes()->getInt(kEditorNoteAttribute, packed) != Steinberg::kResultOk ||
        !is_valid_manual_midi_note(static_cast<std::uint32_t>(packed & 0xFF)) ||
        ((packed >> 8) & 0xFF) > kPedalDivision ||
        (((packed >> 8) & 0xFF) == kPedalDivision && (packed & 0xFF) > 60)) {
        return Steinberg::kInvalidArgument;
    }
    const auto write = note_write_.load(std::memory_order_relaxed);
    if (write - note_read_.load(std::memory_order_acquire) >= editor_notes_.size()) {
        return Steinberg::kResultFalse;
    }
    editor_notes_[write % editor_notes_.size()] = static_cast<std::uint32_t>(packed);
    note_write_.store(write + 1, std::memory_order_release);
    return Steinberg::kResultOk;
}

tresult PLUGIN_API Processor::setState(Steinberg::IBStream* state) {
    if (!initialized_) {
        return Steinberg::kResultFalse;
    }
    ProductionControls controls{};
    for (std::size_t i = 0; i < kExtendedParameterCount; ++i) {
        const double norm = extended_atomic_[i].load(std::memory_order_relaxed);
        (void)apply_extended_parameter(controls.extended,
                                       kExtendedParameterIdBase + static_cast<std::uint32_t>(i), norm);
    }
    const auto result = read_production_state(state, controls);
    if (result != Steinberg::kResultOk) {
        return result;
    }
    for (std::size_t i = 0; i < kExtendedParameterCount; ++i) {
        double norm = 0.0;
        (void)read_extended_parameter(controls.extended,
                                      kExtendedParameterIdBase + static_cast<std::uint32_t>(i), norm);
        extended_atomic_[i].store(norm, std::memory_order_relaxed);
    }
    bypass_.store(controls.extended.host_bypass, std::memory_order_relaxed);
    extended_dirty_.store(true, std::memory_order_release);
    return state_exchange_.ui_enqueue(controls.console) ? Steinberg::kResultOk : Steinberg::kResultFalse;
}

tresult PLUGIN_API Processor::getState(Steinberg::IBStream* state) {
    if (!initialized_ || state == nullptr) {
        return state == nullptr ? Steinberg::kInvalidArgument : Steinberg::kResultFalse;
    }
    ProductionControls controls{};
    if (!state_exchange_.ui_snapshot_for_save(controls.console)) {
        return Steinberg::kResultFalse;
    }
    for (std::size_t i = 0; i < kExtendedParameterCount; ++i) {
        const double norm = extended_atomic_[i].load(std::memory_order_relaxed);
        (void)apply_extended_parameter(controls.extended,
                                       kExtendedParameterIdBase + static_cast<std::uint32_t>(i), norm);
    }
    controls.extended.host_bypass = bypass_.load(std::memory_order_relaxed);
    return write_production_state(state, controls);
}

} // namespace hammond::vst3
