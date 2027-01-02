#pragma once

#include "hammond/Engine.h"
#include "hammond/LeslieCrossover.h"
#include "hammond/ProductionParams.h"
#include "hammond/ScannerLineFoh.h"
#include "hammond/ScannerRotor.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>

namespace hammond {

// Live copied telemetry for UI animation (spinning horn/drum rotors & stereo meters).
struct RotorTelemetry {
    double horn_angle_turns{0.0}; // [0, 1)
    double drum_angle_turns{0.0}; // [0, 1)
    double horn_hz{0.0};
    double drum_hz{0.0};
    float peak_left{0.0F};
    float peak_right{0.0F};
    bool leslie_active{false};
};

// Complete real-time Hammond B-3 / AO-28 / Leslie 122 & 147 / Studio FX engine.
// Composes the verified dry Engine, ScannerLineFoh, ScannerRotor, and LeslieCrossover
// with oversampled AO-28 & 6550 tube stages, dual-rotor Doppler/baffle acoustics,
// Hammond spring reverb, studio room FDN, 3-band EQ, and transparent limiter.
//
// Allocation-free and lock-free in process_stereo() and set_extended_settings().
// All large delay buffers live in PIMPL storage allocated once at construction.
class ProductionEngine {
public:
    ProductionEngine();
    ~ProductionEngine();
    ProductionEngine(const ProductionEngine&) = delete;
    ProductionEngine& operator=(const ProductionEngine&) = delete;
    ProductionEngine(ProductionEngine&&) = delete;
    ProductionEngine& operator=(ProductionEngine&&) = delete;

    [[nodiscard]] Status prepare(const RuntimeProfile& profile,
                                 const ProcessSpec& spec) noexcept;
    // Lightweight preparation for callers (e.g. VST3 Processor / Standalone Session)
    // that already run Engine/HostTimeline for tonewheels and feed dry mono frames in.
    [[nodiscard]] Status prepare_post_chain(double sample_rate,
                                            std::uint32_t max_block_frames) noexcept;
    [[nodiscard]] Status reconfigure_sample_rate(double sample_rate) noexcept;

    [[nodiscard]] bool prepared() const noexcept { return prepared_; }
    [[nodiscard]] double sample_rate() const noexcept { return sample_rate_; }

    // Real-time safe parameter update (no allocations, no locks).
    [[nodiscard]] bool set_extended_settings(const ExtendedSettings& settings) noexcept;
    [[nodiscard]] ExtendedSettings extended_settings() const noexcept { return extended_; }

    [[nodiscard]] bool restore_production_controls(const ProductionControls& controls) noexcept;
    [[nodiscard]] ProductionControls production_controls() const noexcept;

    [[nodiscard]] bool restore_controls(const ControlSnapshot& snapshot) noexcept;
    [[nodiscard]] ControlSnapshot controls_snapshot() const noexcept;
    // This organ's per-wheel tolerances, for hosts that run the tone generator
    // themselves and hand the result to process_split_chain.
    [[nodiscard]] const std::array<double, kToneSourceCount>* wheel_gains() const noexcept;

    // Real-time stereo processing callback. Zero heap allocations, zero locks.
    // When extended_.dry_bypass_mode is true, delegates bit-exactly to Engine::process()
    // and copies mono dry output to both left and right channels.
    [[nodiscard]] ProcessResult process_stereo(
        std::uint32_t frames,
        std::span<float> left_output,
        std::span<float> right_output,
        std::span<const Event> events) noexcept;

    // Real-time zero-allocation split-bus processor (per-manual keyclick, tap-loading,
    // physical 36-state LC ScannerLineFoh -> multi-stage AO-28 -> dispersive Accutronics
    // Spring Reverb -> Leslie 122/147 6550 Amp + Crossover + 3D Cabinet Acoustics ->
    // 8-ch Modulated Room FDN -> EQ -> Smooth Limiter).
    // Shared identically by ProductionEngine::process_stereo() and VST3 Processor.
    // `expression_in` is the per-sample pedal position from
    // PhysicalSplitOptions::expression_output; `expression` is used only when it
    // is empty, and then holds for the whole block.
    [[nodiscard]] Status process_split_chain(
        std::uint32_t frames,
        std::span<const double> upper_in,
        std::span<const double> lower_in,
        std::span<const double> pedal_in,
        std::span<const double> keyclick_upper,
        std::span<const double> keyclick_lower,
        std::span<const double> busbar_load,
        double expression,
        std::span<float> left_output,
        std::span<float> right_output,
        std::span<const double> percussion_in = {},
        std::span<const double> key_thumps = {},
        std::span<const double> pedal_thumps = {},
        std::span<const double> expression_in = {},
        std::span<const double> percussion_click = {},
        std::span<const double> shaft_speed = {}) noexcept;

    // Real-time zero-allocation mono post-tonewheel convenience wrapper.
    [[nodiscard]] Status process_post_chain(
        std::uint32_t frames,
        std::span<const float> mono_dry,
        double expression,
        std::span<float> left_output,
        std::span<float> right_output) noexcept;

    // Access underlying dry Engine diagnostics (read-only).
    [[nodiscard]] const Engine& dry_engine() const noexcept { return engine_; }
    [[nodiscard]] RotorTelemetry telemetry() const noexcept { return telemetry_; }

private:
    struct DspStorage;

    void update_filter_coefficients() noexcept;
    void reset_dsp_state() noexcept;
    // Production/dry switching: drop stale histories and remove the step.
    void enter_mode(bool dry) noexcept;
    void declick(std::span<float> left, std::span<float> right, std::uint32_t frames) noexcept;

    Engine engine_{};
    ExtendedSettings extended_{};
    RotorTelemetry telemetry_{};
    std::unique_ptr<DspStorage> dsp_;
    double sample_rate_{0.0};
    std::uint32_t max_block_frames_{0};
    bool prepared_{false};
    // Last output and the fade away from it after a mode change.
    std::array<float, 2> last_out_{};
    std::array<float, 2> held_out_{};
    double mode_fade_{1.0};
    bool dry_active_{false};
    bool mode_known_{false};
};

} // namespace hammond
