#pragma once

#include "hammond/ControlState.h"
#include "hammond/detail/MatchingTransformer.h"
#include "hammond/ConsoleModel.h"
#include "hammond/PedalVoice.h"
#include "hammond/Profile.h"
#include "hammond/SourceLeakage.h"
#include "hammond/TonewheelBank.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace hammond {

struct PercussionRoutingDiagnostics {
    bool prepared{false};
    double readiness{0.0};
    bool physical_detector{false};
    bool eligible{false};
    bool routed_detector{false};
    double gain{0.0};
    double upper_sustain_gain{1.0};

    [[nodiscard]] bool operator==(const PercussionRoutingDiagnostics&) const noexcept = default;
};

// The last actual rendered pedal frame, separate from current controls/contacts.
// Frame is the absolute zero-based sample identity; rate is the rate used then.
// Fresh preparation leaves valid=false. Zero-frame edits, control restores and
// rate changes preserve this historical record until another sample renders.
struct PedalRenderDiagnostics {
    bool valid{false};
    std::uint64_t frame{0};
    double sample_rate{0.0};
    PedalDrawbarPositions positions{};
    PedalBusFrame buses{};
    PedalVoiceFrame voice{};

    [[nodiscard]] bool operator==(const PedalRenderDiagnostics&) const noexcept = default;
};

// Optional stopped source preparation, independent of musical controls/state.
// The guarded bound applies to each shared source before contact routing, not
// to the polyphonic output. Unconfigured preparation is the exact legacy path.
struct SourceLeakageConfiguration {
    bool configured{false};
    double input_gain{1.0};
    std::size_t edge_count{0};
    double maximum_row_absolute_gain_sum{0.0};
    double guarded_output_bound{1.0};

    [[nodiscard]] bool operator==(const SourceLeakageConfiguration&) const noexcept = default;
};

struct PhysicalSplitOptions {
    TonewheelVoicing voicing{TonewheelVoicing::Vintage1958};
    double leakage_level{0.30};
    double pedal_sustain{0.25};
    bool velocity_key_travel{true};
    // 0..1: busbar loading (more contacts on one drawbar busbar add less than
    // linearly) and tone robbing (one wheel feeding several contacts).
    double tap_loading{0.35};
    // Percussion joins the AO-28 after the vibrato scanner. When connected it
    // receives the percussion stem; when empty percussion stays in upper.
    std::span<double> percussion_output{};
    // Optional per-wheel level tolerances of one particular organ. Null or all
    // ones is the factory-fresh generator. Changes are smoothed.
    const std::array<double, kToneSourceCount>* wheel_gains{nullptr};
    // The generator's motor switch; see TonewheelBank::set_motor_running.
    bool generator_run{true};
    // Optional: one impulse per key or pedal that lands (weighted by velocity)
    // or lifts, for the console's mechanical noise.
    std::span<double> key_thump_output{};
    std::span<double> pedal_thump_output{};
    // Optional: the expression (swell pedal) position at every sample, with each
    // event taking effect at its own offset. The stems are pre-expression.
    std::span<double> expression_output{};
    // Optional: the chatter of the wires that feed the percussion amplifier.
    // Like the percussion stem it must join after the vibrato scanner. When
    // empty it stays in keyclick_upper.
    std::span<double> percussion_click_output{};
    // Optional: main shaft speed relative to synchronous, per frame. The
    // vibrato scanner is driven by the same shaft as the tonewheels.
    std::span<double> shaft_speed_output{};
};

// Nominal organ: independent contacts, retained manual drawbar banks, one shared
// percussion readiness state, nominal ideal-contact pedals, and one free-running
// source field. Default manual contact
// preparation preserves the legacy immediate key behavior. No measured console,
// scanner, AO-28 or cabinet model is implied.
// Prepare and all diagnostics require stopped or same-processing-thread access;
// no concurrent UI snapshot or live profile publication protocol is provided.
class Engine {
public:
    // Success installs an owned profile and starts a new seeded source field.
    // Initial controls: no keys/pedals, all banks and both pedal mixtures zero,
    // bank B selected, no fixed modes, routes enabled,
    // expression one, percussion Off/Second/Normal/Slow, and readiness one.
    // The two-argument overload uses ideal contacts. Any failure preserves the
    // complete previous engine, including contact/readiness histories and clock.
    [[nodiscard]] Status prepare(const RuntimeProfile& profile,
                                 const ProcessSpec& spec) noexcept;
    [[nodiscard]] Status prepare(const RuntimeProfile& profile,
                                 const ProcessSpec& spec,
                                 const ConsoleModel& console_model) noexcept;

    // Stopped or same-processing-thread lifecycle operation; never call it
    // concurrently with processing or diagnostics. Validate the owned source
    // profile and all three rate-dependent module candidates before installing
    // any change. Success preserves controls, keys, current contact positions/
    // targets/connections, readiness, all source phases, caches and frame clock.
    // No sample elapses and no source is reseeded. Only the installed rate and
    // rate-dependent coefficients/trajectory segment bookkeeping change.
    // NotPrepared precedes InvalidSpec; an unsupported source increment reports
    // InvalidProfile. Failure preserves the complete engine and future output.
    // The same rate is an exact no-op. The render clock remains a count of frames,
    // so elapsed seconds across rate changes require an external segment record.
    [[nodiscard]] Status reconfigure_sample_rate(double sample_rate) noexcept;

    // Stopped-thread only. Applies measured wheel values to the physical
    // generator path (null removes them). prepare() discards them.
    [[nodiscard]] Status set_generator_calibration(
        const GeneratorCalibration* calibration) noexcept {
        return prepared_ ? source_bank_.set_calibration(calibration) : Status::NotPrepared;
    }

    // Stopped/same-thread setup only; neither operation is a callback/live-swap
    // facility. Copies the prepared graph; retains no caller storage. Gain must
    // be finite in [0,1] and leave the contracted numerical headroom. Failure
    // preserves all state and future output. Success changes only this optional
    // configuration, preserving source phase, controls, histories and clock.
    // Ordinary successful prepare resets it; rate changes and control restore
    // preserve it. An explicit empty graph at gain one uses the exact bypass.
    [[nodiscard]] Status set_source_leakage(const SourceLeakage& prepared_leakage,
                                           double input_gain) noexcept;
    [[nodiscard]] Status clear_source_leakage() noexcept;
    // Before the first successful prepare, returns the struct defaults.
    [[nodiscard]] SourceLeakageConfiguration source_leakage_configuration() const noexcept {
        return source_leakage_configuration_;
    }

    // Preflights the entire request. Rejection changes no state or output and
    // consumes no events. Positive calls accept empty (disconnected) output or
    // at least frames samples; extra output samples are untouched. Events use
    // half-open offsets and retain input order for ties. Zero-frame calls apply
    // offset-zero events once without advancing sources, contact travel,
    // readiness or the frame clock. Positive samples render current state before
    // advancing each dynamic module exactly once, even with disconnected output.
    // KeyPosition accepts finite normalized targets in [0,1] on either manual;
    // Ideal contacts accept only 0/1. Any invalid partial target rejects the full
    // call before mutation. Targets are idempotent and preserve contact history;
    // NoteOn commands full press even after a partial hold. Direct key events
    // require coordinated note authority when an ownership adapter is in use.
    [[nodiscard]] ProcessResult process(std::uint32_t frames,
                                        std::span<float> mono_output,
                                        std::span<const Event> events) noexcept;

    // Additive per-manual/pedal dry stem renderer for downstream Scanner/AO-28/Leslie
    // routing. Leaves Engine::process() bit-exact unchanged. Buffers must have size >= frames.
    // Outputs are pre-expression normalized doubles scaled by profile_.output_gain;
    // keyclick_upper/keyclick_lower emit the contact chatter (the signal chopped by each
    // bouncing contact) per manual so each manual's keyclick passes through its own Vibrato/Chorus route.
    [[nodiscard]] ProcessResult process_split(
        std::uint32_t frames,
        std::span<double> upper_output,
        std::span<double> lower_output,
        std::span<double> pedal_output,
        std::span<double> keyclick_upper,
        std::span<double> keyclick_lower,
        std::span<double> busbar_load,
        std::span<const Event> events,
        const PhysicalSplitOptions& options = {}) noexcept;

    // Keeps an engine that is not being heard in step with one that is: applies
    // the same already accepted events and advances sources, contacts,
    // percussion and the clock without rendering. physical_generator selects the
    // motor-driven, geared generator of process_split (and uses generator_run).
    void track(std::uint32_t frames, std::span<const Event> events,
               bool physical_generator, bool generator_run = true) noexcept;

    [[nodiscard]] std::uint64_t frame_clock() const noexcept { return frame_clock_; }
    [[nodiscard]] bool prepared() const noexcept { return prepared_; }
    // Installed samples per second, or zero before the first successful prepare.
    [[nodiscard]] double sample_rate() const noexcept {
        return prepared_ ? spec_.sample_rate : 0.0;
    }

    // Copied diagnostics only. Invalid manuals/notes report zero/false; checked
    // output-parameter queries leave the destination unchanged on failure.
    // Active/down means target > 0, including partial holds; it does not mean
    // that any or all contacts have closed, or that releasing contacts are open.
    [[nodiscard]] std::size_t active_key_count() const noexcept;
    [[nodiscard]] std::size_t active_key_count(Manual manual) const noexcept;
    [[nodiscard]] bool key_down(Manual manual, std::uint32_t midi_note) const noexcept;
    // Pedals have a distinct identity and count; active_key_count stays manual-
    // only with a maximum of 122. Invalid/unprepared pedal_down reports false.
    [[nodiscard]] std::size_t active_pedal_count() const noexcept;
    [[nodiscard]] bool pedal_down(PedalId pedal) const noexcept;
    [[nodiscard]] bool pedal_drawbar_position(std::size_t index,
                                              std::uint8_t& destination) const noexcept;
    // All 200 independent states are exposed, including the five disconnected
    // positions. Checked queries preserve their destination on invalid input or
    // before preparation. There is no independently editable live contact API.
    [[nodiscard]] bool pedal_contact_closed(PedalId pedal, std::uint32_t contact,
                                           bool& destination) const noexcept;
    [[nodiscard]] bool pedal_contacts_snapshot(PedalContactStates& destination) const noexcept;
    [[nodiscard]] PedalRenderDiagnostics last_pedal_frame() const noexcept {
        return pedal_frame_;
    }
    // Checked control queries require preparation. drawbar_position returns the
    // remembered bank's retained position, including while fixed or cancelled.
    [[nodiscard]] bool drawbar_position(Manual manual, std::size_t index,
                                        std::uint8_t& destination) const noexcept;
    [[nodiscard]] bool bank_drawbar_position(Manual manual, DrawbarBank bank,
                                             std::size_t index,
                                             std::uint8_t& destination) const noexcept;
    [[nodiscard]] bool selected_bank(Manual manual, DrawbarBank& destination) const noexcept;
    [[nodiscard]] bool selected_preset(Manual manual,
                                       PresetSelection& destination) const noexcept;
    [[nodiscard]] bool route_enabled(Manual manual, bool& destination) const noexcept;
    [[nodiscard]] double expression() const noexcept { return controls_.expression(); }
    [[nodiscard]] bool source_phase_turns(ToneId id, double& destination) const noexcept;

    // Current state for the next sample to render. Held-key diagnostics above
    // describe targets, while these contacts may still be releasing. Invalid
    // checked queries preserve their destination. No concurrent UI protocol.
    [[nodiscard]] bool contact_snapshot(Manual manual, std::uint32_t midi_note,
                                         ContactKeySnapshot& destination) const noexcept;
    [[nodiscard]] ContactMode contact_mode() const noexcept { return contact_bank_.mode(); }
    [[nodiscard]] PercussionRoutingDiagnostics percussion_diagnostics() const noexcept;

    // Copied musical controls only, not a DSP checkpoint. Same-thread or stopped
    // access only. Restore requires preparation and validates before mutation;
    // rejection preserves all state, and success preserves keys, contact motion,
    // readiness, source phases and clock. Routing eligibility changes immediately.
    [[nodiscard]] ControlSnapshot controls_snapshot() const noexcept { return controls_.snapshot(); }
    [[nodiscard]] bool restore_controls(const ControlSnapshot& snapshot) noexcept;

private:
    [[nodiscard]] Status preflight(std::uint32_t frames,
                                    std::span<float> mono_output,
                                    std::span<const Event> events) const noexcept;
    void apply_event(const Event& event) noexcept;
    void apply_event_split(const Event& event, bool velocity_key_travel) noexcept;
    void apply_pedal(PedalId pedal, bool closed) noexcept;
    // Brings state that only process_split moves to rest at the current keys.
    void settle_split_state() noexcept;
    void rebuild_coefficients() noexcept;
    void start_bounce(const ContactTransition& transition, double weight,
                      double percussion_weight,
                      std::size_t tone) noexcept;
    void clear_bounces(std::size_t manual) noexcept;

    // A contact wire that has just made or broken against its busbar. It
    // alternates between flight (open) and touching, then wipes along the bar
    // with a rough, unsettled conductance. Times are in samples and may be
    // fractional, so the chatter sounds the same at every sample rate.
    struct Bounce {
        double weight{0.0};     // into the drawbar busbar
        double percussion_weight{0.0};  // into the percussion amplifier
        double until{0.0};      // left in the current segment
        double flight{0.0};     // next open gap; each rebound is shorter
        double rebound{0.0};    // gap ratio from one bounce to the next
        double wipe{0.0};       // rubbing time left once the wire stays down
        double roughness{0.0};  // depth of the conductance fluctuation
        double conductance{1.0};
        std::uint8_t flights{0};
        std::uint8_t manual{0};
        std::uint8_t key{0};
        std::uint8_t contact{0};
        std::uint8_t tone{0};
        bool closing{false};
        bool open{false};
        bool live{false};
    };
    [[nodiscard]] double bounce_uniform() noexcept;
    void next_bounce_segment(Bounce& bounce) noexcept;
    [[nodiscard]] double advance_bounce(Bounce& bounce) noexcept;
    static constexpr std::size_t kMaxBounces = 96;
    std::array<Bounce, kMaxBounces> bounces_{};
    std::uint64_t bounce_rng_{0x2545f4914f6cdd1dULL};
    double tap_loading_{0.0};
    std::array<busbar::MatchingTransformer, kManualCount> transformers_{};
    std::array<busbar::MatchingTransformer::Corners, kManualCount> transformer_corners_{};
    std::array<double, kToneSourceCount> wheel_gains_{};
    bool wheel_gains_primed_{false};
    bool tap_loading_primed_{false};

    RuntimeProfile profile_{};
    ProcessSpec spec_{};
    TonewheelBank source_bank_{};
    SourceLeakage source_leakage_{};
    SourceLeakageConfiguration source_leakage_configuration_{};
    ContactBank contact_bank_{};
    PercussionState percussion_state_{};
    PedalBusKernel pedal_kernel_{};
    std::array<std::array<bool, kManualKeyCount>, kManualCount> held_keys_{};
    std::array<bool, kPedalCount> held_pedals_{};
    // Each of a pedal's eight contacts makes and breaks on its own, and each
    // discharges at its own bus's rate when sustain is up.
    struct PedalContactMotion {
        double level{0.0};
        std::uint32_t make_delay{0};
        std::uint32_t break_delay{0};
        bool closed{false};
    };
    std::array<std::array<PedalContactMotion, kPedalContactCount>, kPedalCount> pedal_motion_{};
    std::array<bool, kPedalCount> pedal_moving_{};
    std::array<double, kPedalDrawbarCount> pedal_filter_{};
    void move_pedal_contacts(std::size_t pedal, bool down, double velocity) noexcept;
    PedalRenderDiagnostics pedal_frame_{};
    ControlState controls_{};
    std::array<double, kToneSourceCount> coefficients_{};
    std::array<std::array<double, kToneSourceCount>, kManualCount> manual_coefficients_{};
    std::array<double, kToneSourceCount> percussion_coefficients_{};
    std::array<double, kToneSourceCount> split_percussion_coefficients_{};
    double active_busbar_load_{0.0};
    std::uint32_t pending_keyclick_events_{0};
    double pending_key_thump_{0.0};
    double pending_pedal_thump_{0.0};
    std::uint64_t frame_clock_{0};
    bool percussion_eligible_{false};
    bool coefficients_dirty_{false};
    bool prepared_{false};
};

} // namespace hammond
