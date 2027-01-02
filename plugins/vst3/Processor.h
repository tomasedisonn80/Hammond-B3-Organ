#pragma once

#include "hammond/HostTimeline.h"
#include "hammond/LiveTelemetry.h"
#include "hammond/ProductionEngine.h"
#include "hammond/ProductionParams.h"
#include "hammond/StateExchange.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "public.sdk/source/vst/vstaudioeffect.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>

namespace hammond::vst3 {

inline constexpr std::string_view kNativeProcessorModelId =
    "nominal-vst3-processor-v1";
inline constexpr std::string_view kNativePedalMappingId =
    "vst3-pedal-midi36-v1";
inline constexpr std::string_view kNativeEventFilterId =
    "vst3-valid-unsupported-and-pitch-filter-v1";
inline constexpr std::uint64_t kNativeInitialSeed = 0;

// Last successful callback only. A rejected callback preserves this report.
// These copied diagnostics and timeline_for_testing() belong to the sole audio
// owner or a genuinely quiescent test; neither is a concurrent UI interface.
struct NativeProcessDiagnostics {
    std::uint32_t frames{0};
    std::uint32_t raw_parameter_points{0};
    std::uint32_t raw_events{0};
    std::uint32_t translated_notes{0};
    std::uint32_t filtered_unsupported_events{0};
    std::uint32_t filtered_pitch_events{0};
    std::uint32_t ignored_note_tuning{0};
    bool connected_output{false};
    bool rendered_silence{true};
    HostTimelineResult timeline{};
};

// Native SDK boundary only: all instrument DSP, ownership and curve semantics
// remain in the SDK-independent core. Construct/destroy this large fixed-storage
// object outside audio. The host must serialize lifecycle changes and establish
// actual processing quiescence; the lifecycle Booleans are not synchronization.
class Processor final : public Steinberg::Vst::AudioEffect {
public:
    Processor();
    static Steinberg::FUnknown* createInstance(void* context);

    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) override;
    Steinberg::tresult PLUGIN_API terminate() override;
    Steinberg::tresult PLUGIN_API setActive(Steinberg::TBool state) override;
    Steinberg::tresult PLUGIN_API activateBus(
        Steinberg::Vst::MediaType type, Steinberg::Vst::BusDirection direction,
        Steinberg::int32 index, Steinberg::TBool state) override;
    Steinberg::tresult PLUGIN_API getRoutingInfo(
        Steinberg::Vst::RoutingInfo& input,
        Steinberg::Vst::RoutingInfo& output) override;
    Steinberg::tresult PLUGIN_API setBusArrangements(
        Steinberg::Vst::SpeakerArrangement* inputs, Steinberg::int32 input_count,
        Steinberg::Vst::SpeakerArrangement* outputs,
        Steinberg::int32 output_count) override;
    Steinberg::tresult PLUGIN_API canProcessSampleSize(
        Steinberg::int32 symbolic_sample_size) override;
    Steinberg::tresult PLUGIN_API setupProcessing(
        Steinberg::Vst::ProcessSetup& setup) override;
    Steinberg::tresult PLUGIN_API setProcessing(Steinberg::TBool state) override;
    Steinberg::tresult PLUGIN_API process(Steinberg::Vst::ProcessData& data) override;
    Steinberg::uint32 PLUGIN_API getTailSamples() override;
    // UI thread: notes clicked in the editor.
    Steinberg::tresult PLUGIN_API notify(Steinberg::Vst::IMessage* message) override;

    // Serialized host UI/main thread, including while process() is active.
    // Parsing/serialization uses copied state and never accesses live Engine.
    Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream* state) override;
    Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream* state) override;

    [[nodiscard]] NativeProcessDiagnostics last_process_diagnostics() const noexcept {
        return last_process_;
    }
    [[nodiscard]] const HostTimeline& timeline_for_testing() const noexcept {
        return timeline_;
    }

private:
    struct OutputView {
        Steinberg::Vst::AudioBusBuffers* bus{nullptr};
        float* left{nullptr};
        float* right{nullptr};
        bool write_samples{false};
        bool write_flags{false};
    };

    [[nodiscard]] bool admit_output(Steinberg::Vst::ProcessData& data,
                                    OutputView& output) noexcept;
    [[nodiscard]] bool admit_input(Steinberg::Vst::ProcessData& data,
                                   NativeProcessDiagnostics& report,
                                   std::size_t& queue_count,
                                   std::size_t& musical_count) noexcept;

    struct SplitBuffers {
        std::array<double, kHardMaxBlockFrames> upper{};
        std::array<double, kHardMaxBlockFrames> lower{};
        std::array<double, kHardMaxBlockFrames> pedal{};
        std::array<double, kHardMaxBlockFrames> click_upper{};
        std::array<double, kHardMaxBlockFrames> click_lower{};
        std::array<double, kHardMaxBlockFrames> busbar_load{};
        std::array<double, kHardMaxBlockFrames> percussion{};
        std::array<double, kHardMaxBlockFrames> percussion_click{};
        std::array<double, kHardMaxBlockFrames> shaft_speed{};
        std::array<double, kHardMaxBlockFrames> key_thump{};
        std::array<double, kHardMaxBlockFrames> pedal_thump{};
        std::array<double, kHardMaxBlockFrames> expression{};
    };

    // One automated setting's points for the current block.
    struct AutomationLane {
        Steinberg::Vst::IParamValueQueue* source{nullptr};
        std::uint32_t id{0};
        Steinberg::int32 count{0};
        Steinberg::int32 next{0};
        std::int32_t left_offset{-1};
        std::int32_t right_offset{0};
        double left_value{0.0};
        double right_value{0.0};
        bool discrete{false};
        bool reached{false};
        void advance(std::int32_t sample) noexcept;
        [[nodiscard]] bool ramping() const noexcept;
        [[nodiscard]] double value(std::int32_t sample) const noexcept;
    };

    void apply_lanes(std::int32_t sample) noexcept;
    [[nodiscard]] std::int32_t next_boundary(std::int32_t sample,
                                             std::int32_t frames) const noexcept;
    void publish_lanes() noexcept;
    [[nodiscard]] bool slice_input(std::int32_t begin, std::int32_t end, bool last,
                                   std::size_t queue_count, std::size_t musical_count,
                                   std::size_t& sliced_music) noexcept;
    [[nodiscard]] HostTimelineResult render_timeline(
        std::size_t begin, std::size_t frames, std::span<const HostParameterQueue> queues,
        std::span<const HostMusicalEvent> musical,
        std::span<const ControlSnapshot> restores) noexcept;
    [[nodiscard]] bool render_post(std::size_t begin, std::size_t frames, bool dry) noexcept;
    void fade_bypass(std::size_t begin, std::size_t frames) noexcept;

    // Extended parameters plus the Slow/Fast switch and bypass.
    std::array<AutomationLane, kExtendedParameterCount + 2> lanes_{};
    std::size_t lane_count_{0};
    bool bypass_now_{false};
    std::array<HostParameterPoint, kMaxEventsPerBlock> sliced_points_{};
    std::array<HostParameterQueue, kParameterCount> sliced_queues_{};
    std::array<HostMusicalEvent, kMaxEventsPerBlock> sliced_musical_{};
    // The organ before a cut block, restored if any part of it is rejected.
    HostTimeline rollback_{};

    RuntimeProfile profile_{};
    HostTimeline timeline_{};
    ProductionEngine production_post_{};
    StateExchange state_exchange_{};
    ExtendedSettings extended_{};
    std::array<std::atomic<double>, kExtendedParameterCount> extended_atomic_{};
    std::atomic<bool> extended_dirty_{false};
    std::array<HostParameterPoint, kMaxEventsPerBlock> points_{};
    std::array<HostParameterQueue, kParameterCount> queues_{};
    std::array<HostMusicalEvent, kMaxEventsPerBlock> musical_{};
    std::array<float, kHardMaxBlockFrames> mono_{};
    std::array<float, kHardMaxBlockFrames> left_buf_{};
    std::array<float, kHardMaxBlockFrames> right_buf_{};
    std::unique_ptr<SplitBuffers> split_bufs_{};
    NativeProcessDiagnostics last_process_{};
    // Single producer (UI) / single consumer (audio) editor key queue.
    std::array<std::uint32_t, 64> editor_notes_{};
    std::atomic<std::uint32_t> note_write_{0};
    std::atomic<std::uint32_t> note_read_{0};
    // What the editor shows moving, published once per block.
    LiveTelemetryMailbox live_{};
    [[nodiscard]] Steinberg::tresult reset_processing_state() noexcept;

    ControlSnapshot program_console_{};
    bool program_pending_{false};
    // Written by the audio thread and setState, read by getState.
    std::atomic<bool> bypass_{false};
    double bypass_gain_{1.0};
    bool initialized_{false};
    bool profile_loaded_{false};
    bool prepared_{false};
    bool active_{false};
    bool processing_{false};
};

} // namespace hammond::vst3
