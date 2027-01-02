#include "hammond/Engine.h"

#include "dsp/Busbar.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>

namespace hammond {
namespace {

[[nodiscard]] bool is_integer_in_range(double value, double maximum) noexcept {
    return value >= 0.0 && value <= maximum && std::trunc(value) == value;
}

[[nodiscard]] bool upper_percussion_eligible(const ControlSnapshot& controls) noexcept {
    return controls.percussion.enabled && controls.route_enabled[0] &&
           controls.fixed_registrations[0] == FixedRegistration::None &&
           controls.selected_banks[0] == DrawbarBank::B;
}

[[nodiscard]] bool valid_event_payload(const Event& event, ContactMode mode) noexcept {
    if (!is_valid_manual(event.manual) || !std::isfinite(event.value)) {
        return false;
    }
    switch (event.type) {
    case EventType::NoteOn:
        return is_valid_manual_midi_note(event.index) &&
               is_integer_in_range(event.value, 127.0);
    case EventType::NoteOff:
        return is_valid_manual_midi_note(event.index) && event.value == 0.0;
    case EventType::KeyPosition:
        return is_valid_manual_midi_note(event.index) &&
               event.value >= 0.0 && event.value <= 1.0 &&
               (mode == ContactMode::LinearTravel ||
                event.value == 0.0 || event.value == 1.0);
    case EventType::Drawbar:
        return event.index < kDrawbarCount && is_integer_in_range(event.value, 8.0);
    case EventType::Expression:
        return event.index == 0 && event.value >= 0.0 && event.value <= 1.0;
    case EventType::AllNotesOff:
        return event.index == 0 && event.value == 0.0;
    case EventType::BankDrawbar:
        return event.index < kDrawbarBankCount * kDrawbarCount &&
               is_integer_in_range(event.value, 8.0);
    case EventType::SelectBank:
        return event.index == 0 && is_integer_in_range(event.value, 1.0);
    case EventType::SelectPreset:
        return event.index == 0 && is_integer_in_range(event.value, 11.0);
    case EventType::Cancel:
        return event.index == 0 && event.value == 0.0;
    case EventType::Percussion:
        return event.manual == Manual::Upper && event.index < 4 &&
               is_integer_in_range(event.value, 1.0);
    case EventType::PedalOn:
        return event.manual == Manual::Lower && is_valid_pedal_id(PedalId{event.index}) &&
               is_integer_in_range(event.value, 127.0);
    case EventType::PedalOff:
        return event.manual == Manual::Lower && is_valid_pedal_id(PedalId{event.index}) &&
               event.value == 0.0;
    case EventType::PedalDrawbar:
        return event.manual == Manual::Lower && event.index < kPedalDrawbarCount &&
               is_integer_in_range(event.value, 8.0);
    case EventType::PedalAllNotesOff:
        return event.manual == Manual::Lower && event.index == 0 && event.value == 0.0;
    }
    return false;
}

} // namespace

Status Engine::prepare(const RuntimeProfile& profile, const ProcessSpec& spec) noexcept {
    return prepare(profile, spec, make_legacy_console_model());
}

Status Engine::prepare(const RuntimeProfile& profile, const ProcessSpec& spec,
                       const ConsoleModel& console_model) noexcept {
    if (!is_supported_sample_rate(spec.sample_rate) || spec.max_block_frames == 0 ||
        spec.max_block_frames > kHardMaxBlockFrames) {
        return Status::InvalidSpec;
    }

    const Status console_status = validate_console_model(console_model, spec.sample_rate);
    if (console_status != Status::Ok) {
        return console_status;
    }

    // Every fallible preparation occurs in local, value-owned candidates before
    // any installed state changes. No candidate retains caller-owned memory.
    TonewheelBank candidate_bank;
    const Status status = candidate_bank.prepare(profile, spec.sample_rate, spec.seed);
    if (status != Status::Ok) {
        return status;
    }
    ContactBank candidate_contacts;
    const Status contact_status = candidate_contacts.prepare(console_model.contacts,
                                                             spec.sample_rate);
    if (contact_status != Status::Ok) {
        return contact_status;
    }
    PercussionState candidate_percussion;
    const Status percussion_status = candidate_percussion.prepare(console_model.percussion,
                                                                  spec.sample_rate);
    if (percussion_status != Status::Ok) {
        return percussion_status;
    }
    PedalBusKernel candidate_pedals;
    const Status pedal_status = candidate_pedals.prepare(compiled_pedal_routes(),
                                                        nominal_pedal_reference_weights());
    if (pedal_status != Status::Ok) {
        return pedal_status;
    }

    profile_ = profile;
    spec_ = spec;
    source_bank_ = candidate_bank;
    source_leakage_ = {};
    source_leakage_configuration_ = {};
    contact_bank_ = candidate_contacts;
    percussion_state_ = candidate_percussion;
    pedal_kernel_ = candidate_pedals;
    held_keys_ = {};
    held_pedals_ = {};
    pedal_motion_ = {};
    pedal_moving_ = {};
    pedal_filter_ = {};
    pedal_frame_ = {};
    controls_ = ControlState{};
    coefficients_.fill(0.0);
    manual_coefficients_[0].fill(0.0);
    manual_coefficients_[1].fill(0.0);
    percussion_coefficients_.fill(0.0);
    active_busbar_load_ = 0.0;
    pending_keyclick_events_ = 0;
    pending_key_thump_ = pending_pedal_thump_ = 0.0;
    bounces_ = {};
    bounce_rng_ = 0x2545f4914f6cdd1dULL;
    tap_loading_ = 0.0;
    transformers_ = {};
    transformer_corners_ = {};
    tap_loading_primed_ = false;
    wheel_gains_primed_ = false;
    frame_clock_ = spec.initial_frame;
    percussion_eligible_ = false;
    coefficients_dirty_ = false;
    prepared_ = true;
    return Status::Ok;
}

Status Engine::set_source_leakage(const SourceLeakage& prepared_leakage,
                                 double input_gain) noexcept {
    if (!prepared_) {
        return Status::NotPrepared;
    }
    if (!std::isfinite(input_gain) || input_gain < 0.0 || input_gain > 1.0) {
        return Status::InvalidSpec;
    }
    if (!prepared_leakage.prepared()) {
        return Status::InvalidProfile;
    }

    const auto edge_count = prepared_leakage.edge_count();
    const double row_sum = prepared_leakage.max_row_absolute_gain_sum();
    double guarded_bound = input_gain;
    if (edge_count != 0) {
        if (input_gain == 0.0) {
            guarded_bound = 0.0;
        } else {
            // Preserve this grouping. The relative reserve encloses canonical
            // row/product/addition rounding; the absolute allowance also covers
            // gradual underflow. Outward rounding is part of the admission.
            const double row_bound = (1.0 + row_sum) +
                (64.0 * std::numeric_limits<double>::epsilon());
            const double product_bound = input_gain * row_bound;
            guarded_bound = std::nextafter(
                product_bound + (16.0 * std::numeric_limits<double>::denorm_min()),
                std::numeric_limits<double>::infinity());
        }
    }
    if (!std::isfinite(guarded_bound) || guarded_bound > 1.0) {
        return Status::InvalidSpec;
    }

    // No mutation precedes admission. All storage is fixed and value-owned;
    // even the last pedal diagnostic remains the actual previously heard frame.
    source_leakage_ = prepared_leakage;
    source_leakage_configuration_ = {true, input_gain, edge_count, row_sum, guarded_bound};
    return Status::Ok;
}

Status Engine::clear_source_leakage() noexcept {
    if (!prepared_) {
        return Status::NotPrepared;
    }
    if (source_leakage_configuration_.configured) {
        source_leakage_ = {};
        source_leakage_configuration_ = {};
    }
    return Status::Ok;
}

Status Engine::reconfigure_sample_rate(double sample_rate) noexcept {
    if (!prepared_) {
        return Status::NotPrepared;
    }
    if (!is_supported_sample_rate(sample_rate)) {
        return Status::InvalidSpec;
    }
    if (sample_rate == spec_.sample_rate) {
        return Status::Ok;
    }

    const Status profile_status = validate_runtime_profile(profile_, sample_rate);
    if (profile_status != Status::Ok) {
        return profile_status;
    }

    // Every fallible transition acts on an owned candidate. In particular,
    // contact trajectories and readiness cannot change if a later module fails.
    auto candidate_sources = source_bank_;
    const Status source_status = candidate_sources.reconfigure_sample_rate(sample_rate);
    if (source_status != Status::Ok) {
        return source_status;
    }
    auto candidate_contacts = contact_bank_;
    const Status contact_status = candidate_contacts.reconfigure_sample_rate(sample_rate);
    if (contact_status != Status::Ok) {
        return contact_status;
    }
    auto candidate_percussion = percussion_state_;
    const Status percussion_status = candidate_percussion.reconfigure_sample_rate(sample_rate);
    if (percussion_status != Status::Ok) {
        return percussion_status;
    }

    source_bank_ = candidate_sources;
    contact_bank_ = candidate_contacts;
    percussion_state_ = candidate_percussion;
    spec_.sample_rate = sample_rate;
    // Routing, source amplitudes and current contact connections are unchanged;
    // both coefficient arrays and their existing dirty/eligibility flags remain
    // valid. Pedal routing/voice has no rate-dependent state. Its contacts and
    // last-rendered diagnostic retain their history, including the old rate tag.
    // Preserve all other ProcessSpec fields and the independent clock.
    return Status::Ok;
}

Status Engine::preflight(std::uint32_t frames, std::span<float> mono_output,
                          std::span<const Event> events) const noexcept {
    if (!prepared_) {
        return Status::NotPrepared;
    }
    if (frames > spec_.max_block_frames) {
        return Status::BlockTooLarge;
    }
    if (!mono_output.empty() && mono_output.size() < frames) {
        return Status::InvalidBuffer;
    }
    if (events.size() > kMaxEventsPerBlock) {
        return Status::TooManyEvents;
    }
    if (frames > std::numeric_limits<std::uint64_t>::max() - frame_clock_) {
        return Status::TimelineOverflow;
    }

    std::uint32_t previous_offset = 0;
    for (const Event& event : events) {
        if ((frames == 0 ? event.offset != 0 : event.offset >= frames) ||
            event.offset < previous_offset ||
            !valid_event_payload(event, contact_bank_.mode())) {
            return Status::InvalidEvent;
        }
        previous_offset = event.offset;
    }
    return Status::Ok;
}

ProcessResult Engine::process(std::uint32_t frames, std::span<float> mono_output,
                              std::span<const Event> events) noexcept {
    const Status status = preflight(frames, mono_output, events);
    if (status != Status::Ok) {
        return ProcessResult{status, 0};
    }

    if (frames == 0) {
        for (const Event& event : events) {
            apply_event(event);
        }
        return ProcessResult{Status::Ok, static_cast<std::uint32_t>(events.size())};
    }

    std::array<double, kToneSourceCount> source_samples{};
    std::size_t next_event = 0;
    for (std::uint32_t frame = 0; frame < frames; ++frame) {
        while (next_event < events.size() && events[next_event].offset == frame) {
            apply_event(events[next_event]);
            ++next_event;
        }
        // Same-offset events are dispatched in supplied order. At most one
        // complete routing scan follows the cluster before its sample is mixed.
        if (coefficients_dirty_) {
            rebuild_coefficients();
        }

        const auto percussion_settings = controls_.percussion_settings();
        bool physical_detector = false;
        if (percussion_eligible_) {
            (void)contact_bank_.any_closed(Manual::Upper, kDrawbarCount - 1, physical_detector);
        }
        const bool routed_detector = percussion_eligible_ && physical_detector;

        // Sources advance through silence and disconnected output alike. Every
        // branch referencing a tone consumes this one shared sample of that tone.
        source_bank_.process_frame(source_samples);
        // This is the single source-field boundary: any future selected source
        // bank must emit its bounded frame above, before this shared insertion.
        // Default and explicit empty/gain-one paths perform no new arithmetic.
        if (source_leakage_configuration_.configured &&
            (source_leakage_configuration_.edge_count != 0 ||
             source_leakage_configuration_.input_gain != 1.0)) {
            for (double& sample : source_samples) {
                sample *= source_leakage_configuration_.input_gain;
            }
            if (source_leakage_configuration_.edge_count != 0) {
                [[maybe_unused]] const auto leakage_status =
                    source_leakage_.process_frame(source_samples, source_samples);
                assert(leakage_status == Status::Ok);
            }
        }
        // Source preparation guarantees [-1,1]; optional installation's outward
        // headroom bound preserves that exact pedal domain. Owned unit weights
        // and fixed nominal controls then guarantee both pedal operations below.
        // These invariant checks never introduce a partial-block rejection.
        // Compute even with no connected output, so the last-frame diagnostic
        // describes the same actual source sample regardless of output wiring.
        PedalRenderDiagnostics rendered_pedal;
        rendered_pedal.valid = true;
        rendered_pedal.frame = frame_clock_ + frame;
        rendered_pedal.sample_rate = spec_.sample_rate;
        rendered_pedal.positions = controls_.pedal_drawbar_positions();
        [[maybe_unused]] const auto pedal_status =
            pedal_kernel_.render_frame(source_samples, rendered_pedal.buses);
        assert(pedal_status == Status::Ok);
        [[maybe_unused]] const auto voice_status = render_nominal_pedal_voice(
            rendered_pedal.buses, rendered_pedal.positions, rendered_pedal.voice);
        assert(voice_status == Status::Ok);
        pedal_frame_ = rendered_pedal;
        if (!mono_output.empty()) {
            double mixed = 0.0;
            for (std::size_t tone = 0; tone < kToneSourceCount; ++tone) {
                mixed += coefficients_[tone] * source_samples[tone];
            }
            if (percussion_eligible_) {
                double harmonic = 0.0;
                for (std::size_t tone = 0; tone < kToneSourceCount; ++tone) {
                    harmonic += percussion_coefficients_[tone] * source_samples[tone];
                }
                mixed += harmonic * percussion_state_.gain(percussion_settings);
            }
            // Preserve the complete legacy arithmetic, including signed zero,
            // when the separate lower-path pedal contribution is inaudible.
            if (rendered_pedal.voice.output != 0.0) {
                mixed += rendered_pedal.voice.output;
            }
            mono_output[frame] =
                static_cast<float>(mixed * profile_.output_gain * controls_.expression());
        }

        // Audio used q[n] and the current contact connections. No note event or
        // routing edit can synthesize elapsed recovery time. Both histories also
        // advance when no output is connected; source_bank already advanced once.
        (void)percussion_state_.advance_frame(routed_detector, percussion_settings);
        if (contact_bank_.advance_frame()) {
            coefficients_dirty_ = true;
        }
    }

    frame_clock_ += frames;
    settle_split_state();
    return ProcessResult{Status::Ok, static_cast<std::uint32_t>(events.size())};
}

void Engine::track(std::uint32_t frames, std::span<const Event> events,
                   bool physical_generator, bool generator_run) noexcept {
    if (!prepared_) return;
    if (physical_generator) source_bank_.set_motor_running(generator_run);
    const auto apply = [this](Event event) noexcept {
        // Ideal contacts have no travel: a partly held key counts as held.
        if (event.type == EventType::KeyPosition && contact_bank_.mode() == ContactMode::Ideal) {
            event.value = event.value > 0.0 ? 1.0 : 0.0;
        }
        apply_event(event);
    };
    std::size_t next_event = 0;
    for (std::uint32_t frame = 0; frame < frames; ++frame) {
        while (next_event < events.size() && events[next_event].offset == frame) {
            apply(events[next_event++]);
        }
        if (coefficients_dirty_) rebuild_coefficients();
        bool detector = false;
        if (percussion_eligible_) {
            (void)contact_bank_.any_closed(Manual::Upper, kDrawbarCount - 1, detector);
        }
        source_bank_.advance_frame(physical_generator);
        (void)percussion_state_.advance_frame(detector, controls_.percussion_settings());
        if (contact_bank_.advance_frame()) coefficients_dirty_ = true;
    }
    if (frames == 0) {
        for (const Event& event : events) apply(event);
        return;
    }
    frame_clock_ += frames;
    settle_split_state();
}

void Engine::settle_split_state() noexcept {
    for (std::size_t p = 0; p < kPedalCount; ++p) {
        if (!pedal_moving_[p]) continue;
        bool sounding = false;
        for (auto& contact : pedal_motion_[p]) {
            if (contact.make_delay != 0) contact.closed = true;
            if (contact.break_delay != 0) contact.closed = false;
            contact.make_delay = contact.break_delay = 0;
            contact.level = contact.closed ? 1.0 : 0.0;
            sounding = sounding || contact.closed;
        }
        pedal_moving_[p] = sounding;
    }
    for (Bounce& bounce : bounces_) bounce.live = false;
    pedal_filter_.fill(0.0);
    transformers_ = {};
}

ProcessResult Engine::process_split(
    std::uint32_t frames,
    std::span<double> upper_output,
    std::span<double> lower_output,
    std::span<double> pedal_output,
    std::span<double> keyclick_upper,
    std::span<double> keyclick_lower,
    std::span<double> busbar_load,
    std::span<const Event> events,
    const PhysicalSplitOptions& options) noexcept {
    const Status status = preflight(frames, std::span<float>{}, events);
    if (status != Status::Ok) {
        return ProcessResult{status, 0};
    }
    if ((!upper_output.empty() && upper_output.size() < frames) ||
        (!lower_output.empty() && lower_output.size() < frames) ||
        (!pedal_output.empty() && pedal_output.size() < frames) ||
        (!keyclick_upper.empty() && keyclick_upper.size() < frames) ||
        (!keyclick_lower.empty() && keyclick_lower.size() < frames) ||
        (!busbar_load.empty() && busbar_load.size() < frames) ||
        (!options.percussion_output.empty() && options.percussion_output.size() < frames) ||
        (!options.percussion_click_output.empty() &&
         options.percussion_click_output.size() < frames) ||
        (!options.key_thump_output.empty() && options.key_thump_output.size() < frames) ||
        (!options.pedal_thump_output.empty() && options.pedal_thump_output.size() < frames) ||
        (!options.expression_output.empty() && options.expression_output.size() < frames) ||
        (!options.shaft_speed_output.empty() && options.shaft_speed_output.size() < frames)) {
        return ProcessResult{Status::InvalidBuffer, 0};
    }

    source_bank_.set_motor_running(options.generator_run);
    if (frames == 0) {
        for (const Event& event : events) {
            apply_event_split(event, options.velocity_key_travel);
        }
        return ProcessResult{Status::Ok, static_cast<std::uint32_t>(events.size())};
    }

    const double dt = 1.0 / spec_.sample_rate;
    const double pedal_att_alpha = 1.0 - std::exp(-dt / 0.0007);
    // The B-3 has no pedal sustain, so the low end of the control stays tight.
    // Upper buses discharge faster, so a sustained note darkens as it dies.
    const double pedal_sustain = std::clamp(options.pedal_sustain, 0.0, 1.0);
    const double pedal_rel_tau = 0.008 + pedal_sustain * pedal_sustain * 1.6;
    constexpr std::array<double, kPedalBusCount> kBusDecay{1.0, 0.85, 0.65, 0.5};
    std::array<double, kPedalBusCount> pedal_rel_coeff{};
    for (std::size_t bus = 0; bus < kPedalBusCount; ++bus) {
        pedal_rel_coeff[bus] = std::exp(-dt / (pedal_rel_tau * kBusDecay[bus]));
    }
    // The filter reactor behind the two drawbars: a gentle treble shelf, darker
    // on the 16' mixture than on the 8'. Estimated, not measured.
    constexpr std::array<double, kPedalDrawbarCount> kReactorHz{260.0, 620.0};
    constexpr std::array<double, kPedalDrawbarCount> kReactorDirect{0.30, 0.45};
    std::array<double, kPedalDrawbarCount> reactor_a{};
    for (std::size_t m = 0; m < kPedalDrawbarCount; ++m) {
        reactor_a[m] = 1.0 - std::exp(-2.0 * 3.14159265358979323846 * kReactorHz[m] * dt);
    }
    const auto& pedal_routes = compiled_pedal_routes();

    std::array<double, kToneSourceCount> source_samples{};
    std::array<ContactTransition, 128> transitions{};
    std::size_t next_event = 0;

    auto controls = controls_.snapshot();
    bool detector_dirty = true;
    bool physical_detector = false;

    const double loading_target = std::clamp(options.tap_loading, 0.0, 1.0);
    const double loading_alpha = 1.0 - std::exp(-16.0 / (spec_.sample_rate * 0.010));
    if (!tap_loading_primed_) {
        tap_loading_ = loading_target;
        tap_loading_primed_ = true;
        coefficients_dirty_ = true;
    }

    bool wheels_moving = false;
    if (options.wheel_gains != nullptr) {
        if (!wheel_gains_primed_) {
            wheel_gains_ = *options.wheel_gains;
            wheel_gains_primed_ = true;
        }
        wheels_moving = wheel_gains_ != *options.wheel_gains;
    }

    for (std::uint32_t frame = 0; frame < frames; ++frame) {
        pending_keyclick_events_ = 0;
        if (wheels_moving && ((frame_clock_ + frame) & 15U) == 0U) {
            for (std::size_t w = 0; w < kToneSourceCount; ++w) {
                const double target = (*options.wheel_gains)[w];
                wheel_gains_[w] += loading_alpha * (target - wheel_gains_[w]);
                if (std::fabs(target - wheel_gains_[w]) < 1.0e-4) wheel_gains_[w] = target;
            }
        }
        if (tap_loading_ != loading_target && ((frame_clock_ + frame) & 15U) == 0U) {
            tap_loading_ += loading_alpha * (loading_target - tap_loading_);
            if (std::fabs(loading_target - tap_loading_) < 1.0e-4) tap_loading_ = loading_target;
            coefficients_dirty_ = true;
        }
        bool had_event = false;
        while (next_event < events.size() && events[next_event].offset == frame) {
            apply_event_split(events[next_event], options.velocity_key_travel);
            ++next_event;
            had_event = true;
        }
        if (had_event) {
            controls = controls_.snapshot();
            detector_dirty = true;
        }
        if (!options.expression_output.empty()) {
            options.expression_output[frame] = controls.expression;
        }
        if (coefficients_dirty_) {
            rebuild_coefficients();
            detector_dirty = true;
        }

        const auto percussion_settings = controls.percussion;
        if (percussion_eligible_ && detector_dirty) {
            (void)contact_bank_.any_closed(Manual::Upper, kDrawbarCount - 1, physical_detector);
            detector_dirty = false;
        }
        const bool routed_detector = percussion_eligible_ && physical_detector;

        double ambient_hash = 0.0;
        source_bank_.process_frame_physical(
            source_samples, options.voicing, options.leakage_level, &ambient_hash);
        if (options.wheel_gains != nullptr) {
            for (std::size_t w = 0; w < kToneSourceCount; ++w) {
                source_samples[w] *= wheel_gains_[w];
            }
        }

        if (source_leakage_configuration_.configured &&
            (source_leakage_configuration_.edge_count != 0 ||
             source_leakage_configuration_.input_gain != 1.0)) {
            for (double& sample : source_samples) {
                sample *= source_leakage_configuration_.input_gain;
            }
            if (source_leakage_configuration_.edge_count != 0) {
                [[maybe_unused]] const auto leakage_status =
                    source_leakage_.process_frame(source_samples, source_samples);
                assert(leakage_status == Status::Ok);
            }
        }

        // Authentic pitch-preserving polyphonic pedalboard sustain on live complex wheels 1..12.
        PedalBusFrame sustained_buses{};
        bool any_pedal_active = false;
        double conducting = 0.0;
        for (std::size_t p = 0; p < kPedalCount; ++p) {
            if (!pedal_moving_[p]) continue;
            bool live = held_pedals_[p];
            const std::size_t base = p * kPedalContactCount;
            for (std::size_t c = 0; c < kPedalContactCount; ++c) {
                auto& contact = pedal_motion_[p][c];
                const auto& route = pedal_routes[base + c];
                const auto bus = static_cast<std::size_t>(route.bus);
                if (contact.make_delay != 0 && --contact.make_delay == 0) contact.closed = true;
                if (contact.break_delay != 0 && --contact.break_delay == 0) contact.closed = false;
                if (contact.closed) {
                    contact.level += pedal_att_alpha * (1.0 - contact.level);
                } else if (contact.level > 0.0) {
                    contact.level *= pedal_rel_coeff[bus];
                    if (contact.level < 1.0e-6) contact.level = 0.0;
                }
                live = live || contact.level > 0.0 || contact.make_delay != 0 ||
                       contact.break_delay != 0;
                if (contact.level > 0.0 && route.tone.has_value()) {
                    const auto tone_idx = static_cast<std::size_t>(*route.tone) - 1U;
                    sustained_buses[bus] += contact.level * source_samples[tone_idx];
                    conducting += contact.level;
                }
            }
            pedal_moving_[p] = live;
            any_pedal_active = any_pedal_active || live;
        }
        // Pedals share the four buses' load, so each added note gets a bit less.
        const double extra = conducting / static_cast<double>(kPedalContactCount) - 1.0;
        if (extra > 0.0) {
            const double load = 1.0 / (1.0 + 0.10 * extra);
            for (double& bus : sustained_buses) bus *= load;
        }

        double pedal_voice_out = 0.0;
        if (any_pedal_active || frame + 1U == frames) {
            PedalRenderDiagnostics rendered_pedal;
            rendered_pedal.valid = true;
            rendered_pedal.frame = frame_clock_ + frame;
            rendered_pedal.sample_rate = spec_.sample_rate;
            rendered_pedal.positions = controls.pedal_drawbars;
            rendered_pedal.buses = sustained_buses;
            if (any_pedal_active) {
                [[maybe_unused]] const auto voice_status = render_nominal_pedal_voice(
                    rendered_pedal.buses, rendered_pedal.positions, rendered_pedal.voice);
                assert(voice_status == Status::Ok);
            }
            pedal_frame_ = rendered_pedal;
        }
        const bool ringing = pedal_filter_[0] != 0.0 || pedal_filter_[1] != 0.0;
        if (any_pedal_active || ringing) {
            for (std::size_t m = 0; m < kPedalDrawbarCount; ++m) {
                double mixture = 0.0;
                for (std::size_t bus = 0; bus < kPedalBusCount; ++bus) {
                    mixture += kNominalPedalMixtureMatrix[m][bus] * sustained_buses[bus];
                }
                double& state = pedal_filter_[m];
                state += reactor_a[m] * (mixture - state);
                if (!any_pedal_active && std::fabs(state) < 1.0e-9) state = 0.0;
                pedal_voice_out += profile_.drawbar_gains[controls.pedal_drawbars[m]] *
                                   (state + kReactorDirect[m] * (mixture - state));
            }
        }

        double upper = 0.0;
        double lower = 0.0;
        if (active_busbar_load_ > 0.0) {
            for (std::size_t tone = 0; tone < kToneSourceCount; ++tone) {
                const double s = source_samples[tone];
                upper += manual_coefficients_[0][tone] * s;
                lower += manual_coefficients_[1][tone] * s;
            }
        }
        upper = transformers_[0].process(upper, transformer_corners_[0]);
        lower = transformers_[1].process(lower, transformer_corners_[1]);
        double percussion = 0.0;
        if (percussion_eligible_) {
            const double pg = percussion_state_.gain(percussion_settings) *
                              percussion_tube_law(percussion_state_.readiness());
            if (pg > 0.0) {
                double harmonic = 0.0;
                for (std::size_t tone = 0; tone < kToneSourceCount; ++tone) {
                    harmonic += split_percussion_coefficients_[tone] * source_samples[tone];
                }
                percussion = percussion_tube_saturation(harmonic) * pg;
            }
        }
        if (options.percussion_output.empty()) upper += percussion;

        // Contact chatter: the difference between what each bouncing wire really
        // connects and the settled routing above, i.e. the signal it chops.
        double click_u = 0.0;
        double click_l = 0.0;
        double click_p = 0.0;
        for (Bounce& bounce : bounces_) {
            if (!bounce.live) continue;
            const double chop = source_samples[bounce.tone] *
                                (advance_bounce(bounce) - (bounce.closing ? 1.0 : 0.0));
            (bounce.manual == 0U ? click_u : click_l) += bounce.weight * chop;
            click_p += bounce.percussion_weight * chop;
        }
        if (options.percussion_click_output.empty()) click_u += click_p;

        (void)percussion_state_.advance_frame(routed_detector, percussion_settings);
        std::size_t trans_count = 0;
        if (contact_bank_.advance_frame_transitions(transitions.data(), transitions.size(), trans_count)) {
            coefficients_dirty_ = true;
            detector_dirty = true;
            for (std::size_t t = 0; t < trans_count; ++t) {
                const auto& tr = transitions[t];
                const auto m_idx = static_cast<std::size_t>(tr.manual);
                if (!controls.route_enabled[m_idx]) continue;
                const auto bank = static_cast<std::size_t>(controls.selected_banks[m_idx]);
                auto positions = controls.drawbars[m_idx][bank];
                if (controls.fixed_registrations[m_idx] != FixedRegistration::None) {
                    (void)fixed_registration_positions(tr.manual, controls.fixed_registrations[m_idx], positions);
                }
                const auto tone = static_cast<std::size_t>(profile_.manual_map[tr.key_index][tr.contact]) - 1U;
                double w = profile_.drawbar_gains[positions[tr.contact]];
                double percussion_w = 0.0;
                if (m_idx == 0U && percussion_eligible_) {
                    const std::size_t harmonic_contact =
                        controls.percussion.harmonic == PercussionHarmonic::Second ? 3 : 4;
                    w *= percussion_state_.upper_sustain_gain(controls.percussion);
                    if (tr.contact == kDrawbarCount - 1) w = 0.0;
                    if (tr.contact == harmonic_contact) {
                        percussion_w = percussion_state_.gain(controls.percussion) *
                                       percussion_tube_law(percussion_state_.readiness());
                    }
                }
                const double taper = busbar::taper_level(
                    busbar::wire_ohms(tr.contact, tr.key_index, tone + 1U));
                start_bounce(tr, w * taper, percussion_w * taper, tone);
            }
        }

        const double gain = profile_.output_gain;
        const double active_hash = (active_busbar_load_ > 0.0 || any_pedal_active) ? ambient_hash : 0.0;
        if (!upper_output.empty()) upper_output[frame] = (upper + active_hash) * gain;
        if (!options.percussion_output.empty()) {
            options.percussion_output[frame] = percussion * gain;
        }
        if (!lower_output.empty()) lower_output[frame] = lower * gain;
        if (!pedal_output.empty()) pedal_output[frame] = pedal_voice_out * gain;
        if (!keyclick_upper.empty()) keyclick_upper[frame] = click_u * gain;
        if (!keyclick_lower.empty()) keyclick_lower[frame] = click_l * gain;
        if (!options.percussion_click_output.empty()) {
            options.percussion_click_output[frame] = click_p * gain;
        }
        if (!busbar_load.empty()) busbar_load[frame] = active_busbar_load_;
        if (!options.key_thump_output.empty()) options.key_thump_output[frame] = pending_key_thump_;
        if (!options.pedal_thump_output.empty()) {
            options.pedal_thump_output[frame] = pending_pedal_thump_;
        }
        pending_key_thump_ = pending_pedal_thump_ = 0.0;
        if (!options.shaft_speed_output.empty()) {
            options.shaft_speed_output[frame] = source_bank_.motor_speed();
        }
    }

    frame_clock_ += frames;
    return ProcessResult{Status::Ok, static_cast<std::uint32_t>(events.size())};
}

void Engine::apply_event_split(const Event& event, bool velocity_key_travel) noexcept {
    if (event.type == EventType::NoteOn || event.type == EventType::NoteOff) {
        const auto manual = static_cast<std::size_t>(event.manual);
        const auto key = static_cast<std::size_t>(event.index - kMinManualMidiNote);
        const bool down = (event.type == EventType::NoteOn && event.value != 0.0);
        const double target = down ? 1.0 : 0.0;
        held_keys_[manual][key] = down;
        double previous_target = 0.0;
        (void)contact_bank_.position_target(event.manual, event.index, previous_target);
        if (previous_target != target) {
            if (velocity_key_travel && down) {
                const auto vel = static_cast<std::uint8_t>(std::clamp(event.value, 1.0, 127.0));
                (void)contact_bank_.set_key_target_with_velocity(event.manual, event.index, true, vel);
            } else {
                (void)contact_bank_.set_position_target(event.manual, event.index, target);
            }
            coefficients_dirty_ = true;
            ++pending_keyclick_events_;
            pending_key_thump_ +=
                down ? 0.4 + 0.6 * std::clamp(event.value, 0.0, 127.0) / 127.0 : 0.45;
        }
        return;
    }
    if (event.type == EventType::PedalOn || event.type == EventType::PedalOff) {
        const auto pedal = static_cast<std::size_t>(event.index) - 1U;
        const bool was_down = held_pedals_[pedal];
        apply_event(event);
        if (held_pedals_[pedal] != was_down) {
            pending_pedal_thump_ +=
                was_down ? 0.45 : 0.4 + 0.6 * std::clamp(event.value, 0.0, 127.0) / 127.0;
        }
        return;
    }
    apply_event(event);
}

void Engine::apply_event(const Event& event) noexcept {
    // The full call has already been validated; enum and index conversions are
    // safe here and cannot create a partially accepted process request.
    const auto manual = static_cast<std::size_t>(event.manual);
    switch (event.type) {
    case EventType::NoteOn:
    case EventType::NoteOff:
    case EventType::KeyPosition: {
        const auto key = static_cast<std::size_t>(event.index - kMinManualMidiNote);
        const double target = event.type == EventType::KeyPosition ? event.value :
            (event.type == EventType::NoteOn && event.value != 0.0 ? 1.0 : 0.0);
        held_keys_[manual][key] = target > 0.0;
        double previous_target = 0.0;
        (void)contact_bank_.position_target(event.manual, event.index, previous_target);
        // Compare the actual target, not its held-key Boolean: a positive partial
        // hold must still respond to a subsequent full NoteOn. Equal targets leave
        // the existing trajectory segment and all contact histories untouched.
        if (previous_target != target) {
            (void)contact_bank_.set_position_target(event.manual, event.index, target);
            coefficients_dirty_ = true;
            ++pending_keyclick_events_;
        }
        break;
    }
    case EventType::Drawbar: {
        const auto position = static_cast<std::uint8_t>(event.value);
        std::uint8_t previous = 0;
        (void)controls_.drawbar_position(event.manual, event.index, previous);
        if (previous != position) {
            (void)controls_.set_drawbar(event.manual, event.index, position);
            coefficients_dirty_ = true;
        }
        break;
    }
    case EventType::Expression:
        (void)controls_.set_expression(event.value);
        break;
    case EventType::AllNotesOff:
        for (auto& down : held_keys_[manual]) {
            down = false;
        }
        // A key may have a released target while contacts are still travelling.
        // The explicit panic must open those contacts too, without resetting q.
        (void)contact_bank_.panic_manual(event.manual);
        clear_bounces(manual);
        coefficients_dirty_ = true;
        break;
    case EventType::BankDrawbar: {
        const auto bank = static_cast<DrawbarBank>(event.index / kDrawbarCount);
        const auto drawbar = static_cast<std::size_t>(event.index) % kDrawbarCount;
        const auto position = static_cast<std::uint8_t>(event.value);
        std::uint8_t previous = 0;
        (void)controls_.bank_drawbar_position(event.manual, bank, drawbar, previous);
        if (previous != position) {
            (void)controls_.set_bank_drawbar(event.manual, bank, drawbar, position);
            coefficients_dirty_ = true;
        }
        break;
    }
    case EventType::SelectBank: {
        const auto bank = static_cast<DrawbarBank>(static_cast<std::uint8_t>(event.value));
        const auto previous = controls_.snapshot();
        if (previous.selected_banks[manual] != bank || !previous.route_enabled[manual] ||
            previous.fixed_registrations[manual] != FixedRegistration::None) {
            (void)controls_.select_bank(event.manual, bank);
            coefficients_dirty_ = true;
        }
        break;
    }
    case EventType::SelectPreset: {
        const auto selection =
            static_cast<PresetSelection>(static_cast<std::uint8_t>(event.value));
        const auto previous = controls_.snapshot();
        (void)controls_.select_preset(event.manual, selection);
        const auto current = controls_.snapshot();
        if (previous.selected_banks[manual] != current.selected_banks[manual] ||
            previous.fixed_registrations[manual] != current.fixed_registrations[manual] ||
            previous.route_enabled[manual] != current.route_enabled[manual]) {
            coefficients_dirty_ = true;
        }
        break;
    }
    case EventType::Cancel: {
        bool enabled = false;
        (void)controls_.route_enabled(event.manual, enabled);
        if (enabled) {
            (void)controls_.cancel(event.manual);
            coefficients_dirty_ = true;
        }
        break;
    }
    case EventType::Percussion: {
        auto settings = controls_.percussion_settings();
        const auto selection = static_cast<std::uint8_t>(event.value);
        switch (event.index) {
        case 0: settings.enabled = selection != 0; break;
        case 1: settings.harmonic = static_cast<PercussionHarmonic>(selection); break;
        case 2: settings.volume = static_cast<PercussionVolume>(selection); break;
        case 3: settings.decay = static_cast<PercussionDecay>(selection); break;
        default: break; // Full preflight has already excluded this case.
        }
        if (settings != controls_.percussion_settings()) {
            (void)controls_.set_percussion_settings(settings);
            coefficients_dirty_ = true;
        }
        break;
    }
    case EventType::PedalOn:
    case EventType::PedalOff: {
        const auto index = static_cast<std::size_t>(event.index) - 1U;
        const bool down = event.type == EventType::PedalOn && event.value != 0.0;
        if (held_pedals_[index] != down) {
            // A soft stomp spreads the contacts further apart than a hard one.
            move_pedal_contacts(index, down, down ? event.value : 90.0);
        }
        apply_pedal(PedalId{event.index}, down);
        break;
    }
    case EventType::PedalDrawbar:
        (void)controls_.set_pedal_drawbar(event.index, static_cast<std::uint8_t>(event.value));
        break;
    case EventType::PedalAllNotesOff: {
        std::array<PedalContactEdit, kPedalContactPositionCount> edits{};
        for (std::size_t position = 0; position < edits.size(); ++position) {
            edits[position] = {
                PedalId{static_cast<std::uint8_t>(position / kPedalContactCount + 1)},
                static_cast<std::uint8_t>(position % kPedalContactCount), false};
        }
        (void)pedal_kernel_.apply_contacts(edits);
        for (std::size_t p = 0; p < kPedalCount; ++p) {
            if (held_pedals_[p]) move_pedal_contacts(p, false, 90.0);
        }
        held_pedals_.fill(false);
        break;
    }
    }
}

void Engine::move_pedal_contacts(std::size_t pedal, bool down, double velocity) noexcept {
    const double softness = 1.0 - std::clamp(velocity, 1.0, 127.0) / 127.0;
    const double spread = (down ? 0.003 + 0.011 * softness : 0.004) * spec_.sample_rate;
    for (std::size_t c = 0; c < kPedalContactCount; ++c) {
        // Fixed per-contact adjustment, as bent by this organ's pedal springs.
        const auto slot = static_cast<double>((pedal * 5U + c * 3U + (down ? 0U : 5U)) %
                                              kPedalContactCount);
        auto delay = static_cast<std::uint32_t>(spread * slot / (kPedalContactCount - 1)) + 1U;
        auto& contact = pedal_motion_[pedal][c];
        if (down) {
            contact.break_delay = 0;
            contact.make_delay = delay;
        } else {
            // A very short tap still makes the contact before breaking it.
            contact.break_delay = contact.make_delay + delay;
        }
    }
    pedal_moving_[pedal] = true;
}

void Engine::apply_pedal(PedalId pedal, bool closed) noexcept {
    const auto index = static_cast<std::size_t>(pedal.value) - 1;
    if (held_pedals_[index] == closed) return;
    std::array<PedalContactEdit, kPedalContactCount> edits{};
    for (std::size_t contact = 0; contact < edits.size(); ++contact) {
        edits[contact] = {pedal, static_cast<std::uint8_t>(contact), closed};
    }
    (void)pedal_kernel_.apply_contacts(edits);
    held_pedals_[index] = closed;
}

void Engine::rebuild_coefficients() noexcept {
    coefficients_.fill(0.0);
    manual_coefficients_[0].fill(0.0);
    manual_coefficients_[1].fill(0.0);
    percussion_coefficients_.fill(0.0);
    active_busbar_load_ = 0.0;
    const auto controls = controls_.snapshot();
    percussion_eligible_ = upper_percussion_eligible(controls);
    const std::size_t harmonic_contact =
        controls.percussion.harmonic == PercussionHarmonic::Second ? 3 : 4;
    const double upper_sustain_gain = percussion_state_.upper_sustain_gain(controls.percussion);
    for (std::size_t manual = 0; manual < kManualCount; ++manual) {
        if (!controls.route_enabled[manual]) {
            continue;
        }
        const auto bank = static_cast<std::size_t>(controls.selected_banks[manual]);
        auto positions = controls.drawbars[manual][bank];
        if (controls.fixed_registrations[manual] != FixedRegistration::None) {
            // Resolve once per enabled manual. The installed snapshot is valid,
            // and the immutable row uses the same nominal profile gain indices.
            (void)fixed_registration_positions(static_cast<Manual>(manual),
                                                controls.fixed_registrations[manual], positions);
        }
        for (std::size_t key = 0; key < kManualKeyCount; ++key) {
            const auto midi_note = static_cast<std::uint32_t>(key) + kMinManualMidiNote;
            for (std::size_t drawbar = 0; drawbar < kDrawbarCount; ++drawbar) {
                bool closed = false;
                (void)contact_bank_.contact_closed(static_cast<Manual>(manual), midi_note,
                                                   drawbar, closed);
                if (!closed) {
                    continue;
                }
                const auto tone = static_cast<std::size_t>(profile_.manual_map[key][drawbar]) - 1;
                const auto position = static_cast<std::size_t>(positions[drawbar]);
                if (manual == 0 && percussion_eligible_) {
                    if (drawbar == harmonic_contact) {
                        // Each currently connected branch shares its existing
                        // source, independent of sustained drawbar position and
                        // physical keying contact. No extra oscillator/return.
                        percussion_coefficients_[tone] += 1.0;
                    }
                    if (drawbar != kDrawbarCount - 1) {
                        const double w = profile_.drawbar_gains[position] * upper_sustain_gain;
                        coefficients_[tone] += w;
                        manual_coefficients_[manual][tone] += w;
                        active_busbar_load_ += w;
                    }
                } else {
                    // Preserve the legacy order and exact arithmetic when the
                    // nominal percussion routing is ineligible or disabled.
                    const double w = profile_.drawbar_gains[position];
                    coefficients_[tone] += w;
                    manual_coefficients_[manual][tone] += w;
                    active_busbar_load_ += w;
                }
            }
        }
    }

    // Resistance wires, busbar loading and matching transformer for the physical
    // split path (the legacy mix is untouched). See dsp/Busbar.h.
    {
        const double source_ohms = busbar::kMaxSourceOhms * tap_loading_;
        const double load_ohms = busbar::kMaxLoadOhms * tap_loading_;
        std::array<double, kToneSourceCount> wheel_siemens{};
        std::array<double, kManualCount> reflected_siemens{};
        std::array<std::array<double, 9>, kManualCount> tap_siemens{};
        struct Closed { std::uint8_t manual, tone, position; double turns, g, level; };
        std::array<Closed, kManualCount * kManualKeyCount * kDrawbarCount> list{};
        std::size_t count = 0;
        struct Tapped { std::uint8_t tone; double g, level; };
        std::array<Tapped, kManualKeyCount> tapped{};
        std::size_t percussion_count = 0;
        double percussion_siemens = 0.0;
        for (std::size_t manual = 0; manual < kManualCount; ++manual) {
            if (!controls.route_enabled[manual]) continue;
            const auto bank = static_cast<std::size_t>(controls.selected_banks[manual]);
            auto positions = controls.drawbars[manual][bank];
            if (controls.fixed_registrations[manual] != FixedRegistration::None) {
                (void)fixed_registration_positions(static_cast<Manual>(manual),
                                                    controls.fixed_registrations[manual], positions);
            }
            const bool perc = manual == 0 && percussion_eligible_;
            for (std::size_t key = 0; key < kManualKeyCount; ++key) {
                const auto midi_note = static_cast<std::uint32_t>(key) + kMinManualMidiNote;
                for (std::size_t drawbar = 0; drawbar < kDrawbarCount; ++drawbar) {
                    bool closed = false;
                    (void)contact_bank_.contact_closed(static_cast<Manual>(manual), midi_note,
                                                       drawbar, closed);
                    if (!closed || (perc && drawbar == kDrawbarCount - 1)) continue;
                    const std::size_t tone = profile_.manual_map[key][drawbar] - 1U;
                    const double ohms = busbar::wire_ohms(drawbar, key, tone + 1U);
                    const double g = 1.0 / ohms;
                    const double turns = profile_.drawbar_gains[positions[drawbar]];
                    wheel_siemens[tone] += g;
                    if (perc && drawbar == harmonic_contact) {
                        percussion_siemens += g;
                        tapped[percussion_count++] = {static_cast<std::uint8_t>(tone), g,
                                                      busbar::taper_level(ohms)};
                    }
                    if (turns <= 0.0) continue;
                    reflected_siemens[manual] += turns * turns * g;
                    tap_siemens[manual][positions[drawbar]] += g;
                    const double level = busbar::taper_level(ohms) * (perc ? upper_sustain_gain : 1.0);
                    list[count++] = {static_cast<std::uint8_t>(manual),
                                     static_cast<std::uint8_t>(tone), positions[drawbar],
                                     turns, g, level};
                }
            }
        }
        // Percussion borrows the selected harmonic busbar and has its own
        // transformer tap, so chords and shared wheels load it the same way.
        split_percussion_coefficients_.fill(0.0);
        for (std::size_t i = 0; i < percussion_count; ++i) {
            const Tapped& t = tapped[i];
            const double core = (1.0 + load_ohms * t.g) / (1.0 + load_ohms * percussion_siemens);
            const double wheel = (1.0 + source_ohms * t.g) /
                                 (1.0 + source_ohms * wheel_siemens[t.tone]);
            split_percussion_coefficients_[t.tone] += t.level * core * wheel;
        }
        manual_coefficients_[0].fill(0.0);
        manual_coefficients_[1].fill(0.0);
        for (std::size_t i = 0; i < count; ++i) {
            const Closed& c = list[i];
            const double core = (1.0 + load_ohms * c.turns * c.turns * c.g) /
                                (1.0 + load_ohms * reflected_siemens[c.manual]);
            const double wheel = (1.0 + source_ohms * c.g) /
                                 (1.0 + source_ohms * wheel_siemens[c.tone]);
            const double tap_ohms = busbar::kMaxTapOhms * tap_loading_ * c.turns;
            const double tap = (1.0 + tap_ohms * c.g) /
                               (1.0 + tap_ohms * tap_siemens[c.manual][c.position]);
            manual_coefficients_[c.manual][c.tone] += c.turns * c.level * core * wheel * tap;
        }
        for (std::size_t manual = 0; manual < kManualCount; ++manual) {
            transformer_corners_[manual] = busbar::MatchingTransformer::corners(
                load_ohms * std::max(0.0, reflected_siemens[manual] -
                                               busbar::kIsolatedContactSiemens),
                spec_.sample_rate);
        }
    }
    coefficients_dirty_ = false;
}

double Engine::bounce_uniform() noexcept {
    bounce_rng_ ^= bounce_rng_ << 13U;
    bounce_rng_ ^= bounce_rng_ >> 7U;
    bounce_rng_ ^= bounce_rng_ << 17U;
    return static_cast<double>(bounce_rng_ >> 11U) * 0x1.0p-53;
}

void Engine::next_bounce_segment(Bounce& bounce) noexcept {
    const double fs = spec_.sample_rate;
    if (bounce.open) {
        // Landed again. It stays down briefly before the next, shorter flight.
        bounce.open = false;
        bounce.until = bounce.flight * (0.7 + 1.1 * bounce_uniform());
        bounce.flight *= bounce.rebound;
    } else if (bounce.flights != 0U) {
        bounce.open = true;
        --bounce.flights;
        bounce.until = bounce.flight * (0.75 + 0.5 * bounce_uniform());
        return;
    } else if (bounce.wipe > 0.0) {
        // Rubbing through tarnish: short grains of uneven contact resistance.
        bounce.until = fs * (25.0e-6 + 60.0e-6 * bounce_uniform());
        bounce.wipe -= bounce.until;
        bounce.roughness *= 0.86;
    } else {
        bounce.live = false;
        return;
    }
    const double u = bounce_uniform();
    bounce.conductance = 1.0 - bounce.roughness * u * u;
}

// Mean conductance of the wire over the next sample.
double Engine::advance_bounce(Bounce& bounce) noexcept {
    double mean = 0.0;
    double left = 1.0;
    while (bounce.live) {
        const double step = std::min(left, bounce.until);
        if (!bounce.open) mean += step * bounce.conductance;
        left -= step;
        bounce.until -= step;
        if (left <= 0.0) return mean;
        next_bounce_segment(bounce);
    }
    return mean + (bounce.closing ? left : 0.0);
}

void Engine::start_bounce(const ContactTransition& transition, double weight,
                          double percussion_weight,
                          std::size_t tone) noexcept {
    const auto manual = static_cast<std::uint8_t>(transition.manual);
    Bounce* slot = &bounces_[0];
    for (Bounce& bounce : bounces_) {
        // The same wire moving again replaces its own chatter.
        if (bounce.live && bounce.manual == manual &&
            bounce.key == transition.key_index && bounce.contact == transition.contact) {
            slot = &bounce;
            break;
        }
        if (slot->live && (!bounce.live || bounce.wipe < slot->wipe)) slot = &bounce;
    }

    // Each of the 1,098 wires keeps its own tarnish; most are fairly clean.
    std::uint32_t hash = (static_cast<std::uint32_t>(manual) * 61U + transition.key_index) * 9U +
                         transition.contact;
    hash = (hash ^ 0x5bd1e995U) * 0x9e3779b1U;
    hash ^= hash >> 15U;
    hash *= 0x85ebca6bU;
    const double grime = static_cast<double>(hash >> 24U) / 255.0;
    const double wear = key_contact_wear(transition.manual, transition.key_index);
    // A worn key's contacts are all a little rougher than a fresh key's.
    const double dirt = std::min(1.0, 0.75 * grime * grime + 0.5 * wear * wear);

    // A hard strike throws the wire further and more often; a slow press
    // barely bounces but drags longer across the busbar.
    const double speed = std::clamp(static_cast<double>(transition.speed), 0.15, 2.0);
    const double fs = spec_.sample_rate;
    Bounce next{};
    next.weight = weight;
    next.percussion_weight = percussion_weight;
    next.manual = manual;
    next.key = transition.key_index;
    next.contact = transition.contact;
    next.tone = static_cast<std::uint8_t>(tone);
    next.closing = transition.closed;
    next.live = true;
    next.rebound = 0.45 + 0.2 * bounce_uniform();
    if (transition.closed) {
        const double r = bounce_uniform();
        next.flights = static_cast<std::uint8_t>(
            1.0 + std::floor(speed * (0.6 + dirt) + 1.5 * r));
        next.flights = std::min<std::uint8_t>(next.flights, 4U);
        next.flight = fs * (50.0e-6 + 300.0e-6 * r * r) * (0.35 + 0.45 * speed);
        next.wipe = fs * (0.15e-3 + 0.6e-3 * dirt + 0.3e-3 * bounce_uniform()) /
                    std::max(speed, 0.6);
        next.roughness = 0.2 + 0.6 * dirt;
        next.until = next.flight * (0.5 + bounce_uniform());  // first touch
    } else {
        // Lifting: a short scrape, and a dirty wire may catch once more.
        next.flights = bounce_uniform() < 0.25 + 0.6 * dirt ? 1U : 0U;
        next.flight = fs * (30.0e-6 + 110.0e-6 * bounce_uniform());
        next.wipe = fs * (0.08e-3 + 0.4e-3 * dirt * bounce_uniform());
        next.roughness = 0.35 + 0.55 * dirt;
        next.until = next.flight;
    }
    const double u = bounce_uniform();
    next.conductance = 1.0 - next.roughness * u * u;
    *slot = next;
}

void Engine::clear_bounces(std::size_t manual) noexcept {
    for (Bounce& bounce : bounces_) {
        if (bounce.manual == manual) bounce.live = false;
    }
}

std::size_t Engine::active_key_count() const noexcept {
    return active_key_count(Manual::Upper) + active_key_count(Manual::Lower);
}

std::size_t Engine::active_key_count(Manual manual) const noexcept {
    if (!is_valid_manual(manual)) {
        return 0;
    }
    std::size_t count = 0;
    for (const bool down : held_keys_[static_cast<std::size_t>(manual)]) {
        if (down) {
            ++count;
        }
    }
    return count;
}

bool Engine::key_down(Manual manual, std::uint32_t midi_note) const noexcept {
    std::size_t key = 0;
    return is_valid_manual(manual) && manual_midi_to_key_index(midi_note, key) &&
           held_keys_[static_cast<std::size_t>(manual)][key];
}

std::size_t Engine::active_pedal_count() const noexcept {
    std::size_t count = 0;
    for (const bool down : held_pedals_) {
        if (down) ++count;
    }
    return count;
}

bool Engine::pedal_down(PedalId pedal) const noexcept {
    std::size_t index = 0;
    return prepared_ && pedal_id_to_index(pedal, index) && held_pedals_[index];
}

bool Engine::pedal_drawbar_position(std::size_t index,
                                    std::uint8_t& destination) const noexcept {
    return prepared_ && controls_.pedal_drawbar_position(index, destination);
}

bool Engine::pedal_contact_closed(PedalId pedal, std::uint32_t contact,
                                  bool& destination) const noexcept {
    return prepared_ && pedal_kernel_.contact_closed(pedal, contact, destination);
}

bool Engine::pedal_contacts_snapshot(PedalContactStates& destination) const noexcept {
    if (!prepared_) return false;
    destination = pedal_kernel_.contacts_snapshot();
    return true;
}

bool Engine::drawbar_position(Manual manual, std::size_t index,
                              std::uint8_t& destination) const noexcept {
    return prepared_ && controls_.drawbar_position(manual, index, destination);
}

bool Engine::bank_drawbar_position(Manual manual, DrawbarBank bank, std::size_t index,
                                   std::uint8_t& destination) const noexcept {
    return prepared_ && controls_.bank_drawbar_position(manual, bank, index, destination);
}

bool Engine::selected_bank(Manual manual, DrawbarBank& destination) const noexcept {
    return prepared_ && controls_.selected_bank(manual, destination);
}

bool Engine::selected_preset(Manual manual, PresetSelection& destination) const noexcept {
    return prepared_ && controls_.selected_preset(manual, destination);
}

bool Engine::route_enabled(Manual manual, bool& destination) const noexcept {
    return prepared_ && controls_.route_enabled(manual, destination);
}

bool Engine::restore_controls(const ControlSnapshot& snapshot) noexcept {
    if (!prepared_ || !controls_.restore(snapshot)) {
        return false;
    }
    coefficients_dirty_ = true;
    return true;
}

bool Engine::source_phase_turns(ToneId id, double& destination) const noexcept {
    return source_bank_.phase_turns(id, destination);
}

bool Engine::contact_snapshot(Manual manual, std::uint32_t midi_note,
                              ContactKeySnapshot& destination) const noexcept {
    return prepared_ && contact_bank_.key_snapshot(manual, midi_note, destination);
}

PercussionRoutingDiagnostics Engine::percussion_diagnostics() const noexcept {
    if (!prepared_) {
        return {};
    }
    // Derive routes from current controls rather than the audio coefficient
    // cache: zero-frame events and stopped control restoration may dirty it.
    const auto controls = controls_.snapshot();
    bool physical_detector = false;
    (void)contact_bank_.any_closed(Manual::Upper, kDrawbarCount - 1, physical_detector);
    const bool eligible = upper_percussion_eligible(controls);
    return {true, percussion_state_.readiness(), physical_detector, eligible,
            eligible && physical_detector,
            eligible ? percussion_state_.gain(controls.percussion) : 0.0,
            eligible ? percussion_state_.upper_sustain_gain(controls.percussion) : 1.0};
}

} // namespace hammond
