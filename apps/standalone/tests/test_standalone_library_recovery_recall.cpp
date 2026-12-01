#include "LibraryModel.h"
#include "TestSupport.h"
#include "UiModel.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>

// Public-API adapter-order regression, NOT execution of Application/main.cpp.
// Every LibraryObservation is an actual Session::read_snapshot result. Queue
// overflow, consumer rejection, discard and recovery come from real post/render
// calls, never edited snapshots or private hooks. Catalog rows are copied
// in-memory fixtures; filesystem, SDL, MIDI hardware and event-loop wiring are
// outside this suite. The deliberately stale adapter below is a negative control.
namespace {
using namespace hammond;
using namespace hammond::standalone;

struct Counts {
    std::size_t assertions{}, snapshots{}, renders{}, posts{}, negative_controls{};
} counts;
std::string_view current_case;

void require(bool condition, std::string_view expression, int line) {
    ++counts.assertions;
    if (!condition) {
        throw std::runtime_error(std::string(current_case) + ": line " +
            std::to_string(line) + ": " + std::string(expression));
    }
}
#define REQUIRE(expression) require(static_cast<bool>(expression), #expression, __LINE__)

ControlSnapshot legacy_controls() {
    ControlSnapshot value;
    value.drawbars[0][0] = {0, 2, 4, 6, 8, 1, 3, 5, 7};
    value.drawbars[0][1] = {8, 0, 8, 0, 4, 0, 2, 0, 1};
    value.drawbars[1][0] = {5, 0, 7, 0, 3, 0, 2, 0, 1};
    value.drawbars[1][1] = {6, 4, 2, 0, 7, 5, 3, 1, 8};
    value.selected_banks = {DrawbarBank::B, DrawbarBank::A};
    value.route_enabled = {true, true};
    value.fixed_registrations = {FixedRegistration::None, FixedRegistration::None};
    value.pedal_drawbars = {6, 4};
    value.percussion = {true, PercussionHarmonic::Second,
        PercussionVolume::Normal, PercussionDecay::Slow};
    value.expression = 0.25;
    return value;
}

ControlSnapshot entry_controls() {
    ControlSnapshot value;
    value.drawbars[0][0] = {8, 1, 6, 0, 5, 2, 7, 3, 4};
    value.drawbars[0][1] = {3, 8, 2, 7, 1, 6, 0, 5, 4};
    value.drawbars[1][0] = {4, 0, 7, 2, 8, 1, 6, 3, 5};
    value.drawbars[1][1] = {5, 7, 1, 8, 2, 6, 3, 0, 4};
    value.selected_banks = {DrawbarBank::A, DrawbarBank::B};
    value.route_enabled = {false, true};
    value.fixed_registrations = {FixedRegistration::DSharp, FixedRegistration::GSharp};
    value.pedal_drawbars = {7, 3};
    value.percussion = {true, PercussionHarmonic::Third,
        PercussionVolume::Soft, PercussionDecay::Fast};
    value.expression = 0.125;
    return value;
}

// No production merge/equality helper supplies this oracle. All non-expression
// fields must come from the entry, including inactive banks and cancelled fixed
// memory; callers provide a literal expression independently of adapter order.
bool matches_entry(const ControlSnapshot& actual, double expression) {
    auto expected = entry_controls();
    expected.expression = expression;
    return actual == expected && std::bit_cast<std::uint64_t>(actual.expression) ==
        std::bit_cast<std::uint64_t>(expression);
}

void same_controls(const ControlSnapshot& actual, const ControlSnapshot& expected) {
    REQUIRE(actual == expected);
    REQUIRE(std::bit_cast<std::uint64_t>(actual.expression) ==
        std::bit_cast<std::uint64_t>(expected.expression));
}

void same_instrument_context(const UiViewState& actual, const UiViewState& expected) {
    REQUIRE(std::tie(actual.edited_banks, actual.focus, actual.roving_manual_keys,
        actual.roving_pedal_key, actual.keyboard_target, actual.manual_base_midi,
        actual.pedal_octave, actual.workspace, actual.presentation,
        actual.workspace_focus, actual.text_entry_active) ==
        std::tie(expected.edited_banks, expected.focus, expected.roving_manual_keys,
        expected.roving_pedal_key, expected.keyboard_target, expected.manual_base_midi,
        expected.pedal_octave, expected.workspace, expected.presentation,
        expected.workspace_focus, expected.text_entry_active));
}

bool held(const SessionSnapshot& value, Manual manual, std::uint8_t pitch) {
    return value.held_keys[static_cast<std::size_t>(manual)][
        static_cast<std::size_t>(pitch - kMinManualMidiNote)];
}

void no_holds(const SessionSnapshot& value) {
    for (const auto& manual : value.held_keys) {
        REQUIRE(std::none_of(manual.begin(), manual.end(), [](bool down) { return down; }));
    }
    REQUIRE(std::none_of(value.held_pedals.begin(), value.held_pedals.end(),
        [](bool down) { return down; }));
}

SessionCommand note(bool down, std::uint8_t bus, std::uint8_t channel,
    std::uint8_t pitch, std::int32_t owner) {
    return PerformanceInputEvent{HostNoteEvent{0,
        down ? HostNoteKind::On : HostNoteKind::Off, bus, channel, pitch,
        static_cast<std::uint8_t>(down ? 93 : 0), owner}};
}

SessionCommand pedal(bool down) {
    return PerformanceInputEvent{PedalNoteEvent{0,
        down ? PedalNoteKind::On : PedalNoteKind::Off, 1, 4, PedalId{7},
        static_cast<std::uint8_t>(down ? 87 : 0), 92}};
}

const SessionCommand& one_command(const UiActions& actions) {
    REQUIRE(actions.count == 1);
    REQUIRE(std::holds_alternative<SessionCommand>(actions.items[0]));
    return std::get<SessionCommand>(actions.items[0]);
}

LibraryOperationView operation(const LibraryModel& library) {
    const auto view = library.view();
    REQUIRE(view.operation.has_value());
    return *view.operation;
}

enum class Order { AdoptFreshBeforeCopy, StaleCopyBeforeRead };
enum class Interruption { None, Overflow, ConsumerRejection };

struct PostedControl {
    LibraryControlIntent intent;
    std::uint64_t sequence{};
};

struct Recall {
    LibraryRecallIntent intent;
    ControlSnapshot captured_desired;
    std::uint64_t sequence{};
};

class Rig {
public:
    Rig(const RuntimeProfile& profile, RegistrationScope scope) {
        REQUIRE(session.prepare(profile, {48000.0, 128, 0xa029ULL, 417}) == SessionStatus::Ok);
        library.audio_lifecycle_changed(LibraryAudioTransition::Prepare);
        observe();
        REQUIRE(session.start() == SessionStatus::Ok);
        library.audio_lifecycle_changed(LibraryAudioTransition::Start);
        observe(); // Consume the real running transition before the first intent.

        target.name = "Recovery target";
        target.key = scope == RegistrationScope::Registration ?
            "Recovery target.b3registration" : "Recovery target.b3performance";
        target.scope = scope;
        target.status = LibraryEntryStatus::Valid;
        target.controls = entry_controls();
        const auto refresh = library.request_refresh();
        REQUIRE(refresh.has_value());
        LibraryCatalog catalog;
        catalog.generation = refresh->generation;
        catalog.status = LibraryCatalogStatus::Ready;
        catalog.directory_items = 1;
        catalog.candidate_count = 1;
        catalog.entries = {target};
        REQUIRE(library.replace_catalog(catalog));
        REQUIRE(library.select(target.key));

        (void)control(ui.load_controls(legacy_controls()));
        render();
        observe();
        REQUIRE(!ui.view().controls_pending && !ui.view().controls_dirty);
        REQUIRE(library.view().control_basis.phase == LibraryControlBasisPhase::Proved);
        REQUIRE(!library.view().current_reference);

        // One UI owner overlaps an independent MIDI owner. Both manual domains
        // and the pedal domain are genuinely charged before any failure/Recall.
        REQUIRE(post_ui(one_command(ui.key({UiKey::A, true}))).ok());
        REQUIRE(post_midi(note(true, 0, 2, 60, 90)).ok());
        REQUIRE(post_midi(note(true, 1, 3, 55, 91)).ok());
        REQUIRE(post_midi(pedal(true)).ok());
        render(17);
        observe();
        REQUIRE(held(read(), Manual::Upper, 60));
        REQUIRE(held(read(), Manual::Lower, 55));
        REQUIRE(read().held_pedals[6]);

        // The outstanding A release must retain Upper/C4 even though the live
        // keyboard target, octave, edited bank, presentation and focus now differ.
        REQUIRE(ui.key({UiKey::F2, true}).count == 0);
        REQUIRE(ui.key({UiKey::F2, false}).count == 0);
        REQUIRE(ui.key({UiKey::RightBracket, true}).count == 0);
        REQUIRE(ui.key({UiKey::RightBracket, false}).count == 0);
        REQUIRE(ui.set_presentation(UiPresentation::Flat));
        REQUIRE(ui.activate({UiControlKind::EditBank, Manual::Upper, DrawbarBank::A}).count == 0);
        REQUIRE(ui.restore_focus({UiControlKind::Expression}));
        REQUIRE(ui.view().keyboard_target == UiTarget::Lower && ui.view().manual_base_midi == 72);
        REQUIRE(ui.view().edited_banks[0] == DrawbarBank::A);
    }

    SessionSnapshot read() {
        SessionSnapshot value;
        REQUIRE(session.read_snapshot(value));
        ++counts.snapshots;
        REQUIRE(value.prepared && value.publication_revision != 0);
        REQUIRE((value.publication_revision & 1U) == 0);
        return value;
    }

    LibraryObservation fresh() { return {read(), true}; }

    void adopt(const LibraryObservation& observation) {
        REQUIRE(observation.snapshot.has_value() && library.view().observation_fresh);
        ui.observe(*observation.snapshot);
    }

    void observe() {
        const auto observation = fresh();
        library.observe(observation, ++now);
        adopt(observation);
    }

    void render(std::uint32_t frames = 0) {
        REQUIRE(frames <= 128);
        const auto before = read();
        constexpr float sentinel = -7029.25F;
        std::array<float, 258> samples;
        samples.fill(sentinel);
        const auto output = std::span<float>{samples}.subspan(1, static_cast<std::size_t>(frames) * 2);
        const auto result = session.render(frames, output);
        ++counts.renders;
        REQUIRE(result.status == SessionStatus::Ok && result.frames_rendered == frames);
        REQUIRE(samples.front() == sentinel && samples.back() == sentinel);
        REQUIRE(std::all_of(output.begin(), output.end(), [](float sample) { return std::isfinite(sample); }));
        const auto after = read();
        REQUIRE(after.frame_clock == before.frame_clock + frames);
        REQUIRE(after.publication_revision == before.publication_revision + 2);
        // Deliberately no model observation here: the next explicit Recall may
        // be the first adapter boundary that learns about this publication.
    }

    SubmitResult post_ui(const SessionCommand& command,
        const std::optional<LibraryControlIntent>& token = std::nullopt) {
        const auto result = post(command, token);
        ++ui_reports;
        REQUIRE(ui.submitted(command, result).count == 0);
        return result;
    }

    SubmitResult post_midi(const SessionCommand& command) {
        REQUIRE(!std::holds_alternative<ControlSnapshot>(command));
        ++direct_posts;
        // Match the intentional native direct-note path: every result reaches
        // LibraryModel, but no result is passed to UiModel::submitted.
        return post(command, std::nullopt);
    }

    PostedControl control(const UiActions& actions) {
        const auto& command = one_command(actions);
        REQUIRE(std::holds_alternative<ControlSnapshot>(command));
        const auto& desired = std::get<ControlSnapshot>(command);
        same_controls(ui.view().controls, desired);
        const auto observation = fresh();
        const auto token = library.note_control_intent(desired, observation);
        REQUIRE(token.has_value());
        ++ordinary_intents;
        REQUIRE(token->desired_revision == ordinary_intents + named_intents);
        const auto result = post_ui(command, token);
        REQUIRE(result.ok());
        adopt(observation);
        REQUIRE(ui.view().controls_pending && library.view().controls_pending);
        return {*token, result.sequence};
    }

    PostedControl expression(double value) {
        std::uint32_t parameter = 0;
        REQUIRE(ui_parameter_id({UiControlKind::Expression}, parameter));
        return control(ui.external_parameter(parameter, value));
    }

    Recall recall(Order order) {
        const auto context = ui.view();
        const auto revision_before = library.view().control_basis.desired_revision;
        const auto posts_before = posts;
        const auto ordinary_before = ordinary_intents;
        ControlSnapshot desired;
        LibraryObservation observation;
        LibraryRequestResult request;
        if (order == Order::AdoptFreshBeforeCopy) {
            // Integration requirement: one read, one now, admit/adopt, THEN
            // copy desired and request. No post, render or event pump intervenes.
            observation = fresh();
            const auto activation_time = ++now;
            library.observe(observation, activation_time);
            adopt(observation);
            desired = ui.view().controls;
            request = library.request_recall(target, desired, observation, activation_time);
        } else {
            // Historical-order negative control. A request can be internally
            // valid while its explicitly supplied expression is already stale.
            desired = ui.view().controls;
            observation = fresh();
            request = library.request_recall(target, desired, observation, ++now);
            adopt(observation);
        }
        REQUIRE(request.outcome == LibraryOutcome::Accepted && request.recall.has_value());
        const auto intent = *request.recall;
        ++named_intents;
        REQUIRE(intent.control_intent.desired_revision == revision_before + 1);
        REQUIRE(intent.control_intent.desired_revision == ordinary_intents + named_intents);
        REQUIRE(intent.operation_id == named_intents);
        REQUIRE(operation(library).phase == LibraryOperationPhase::AwaitingSubmission);
        REQUIRE(operation(library).submitted_sequence == 0);
        REQUIRE(!library.view().current_reference);
        same_instrument_context(ui.view(), context);

        const auto actions = ui.recall_controls(intent.control_intent.expected_controls);
        const auto& command = one_command(actions);
        REQUIRE(std::holds_alternative<ControlSnapshot>(command));
        same_controls(std::get<ControlSnapshot>(command), intent.control_intent.expected_controls);
        same_instrument_context(ui.view(), context);
        const auto posted = post_ui(command, intent.control_intent);
        REQUIRE(posted.ok());
        ++named_posts;
        REQUIRE(posts == posts_before + 1 && ordinary_intents == ordinary_before);
        REQUIRE(operation(library).phase == LibraryOperationPhase::AwaitingAcknowledgment);
        REQUIRE(operation(library).submitted_sequence == posted.sequence);
        same_controls(read().controls, observation.snapshot->controls);
        REQUIRE(read().held_keys == observation.snapshot->held_keys);
        REQUIRE(read().held_pedals == observation.snapshot->held_pedals);
        REQUIRE(read().publication_revision == observation.snapshot->publication_revision);
        observe(); // Same real publication cannot acknowledge the queued Recall.
        REQUIRE(operation(library).phase == LibraryOperationPhase::AwaitingAcknowledgment);
        REQUIRE(!library.view().current_reference);
        REQUIRE(ui.view().controls_pending && library.view().controls_pending);
        check_accounting();
        return {intent, desired, posted.sequence};
    }

    void acknowledge(const Recall& recalled) {
        const auto before = read();
        const auto context = ui.view();
        const auto posts_before = posts;
        render();
        observe();
        const auto after = read();
        REQUIRE(after.frame_clock == before.frame_clock);
        REQUIRE(after.held_keys == before.held_keys && after.held_pedals == before.held_pedals);
        REQUIRE(after.recovery_count == before.recovery_count);
        REQUIRE(after.rejected_commands == before.rejected_commands);
        REQUIRE(after.discarded_commands == before.discarded_commands);
        REQUIRE(after.last_applied_sequence == recalled.sequence && after.resolved_sequence == recalled.sequence);
        same_controls(after.controls, recalled.intent.control_intent.expected_controls);
        same_controls(ui.view().controls, after.controls);
        same_instrument_context(ui.view(), context);
        REQUIRE(!ui.view().controls_pending && !library.view().controls_pending);
        REQUIRE(ui.view().controls_dirty); // Entry differs from legacy Save/Load.
        REQUIRE(operation(library).phase == LibraryOperationPhase::Finished);
        REQUIRE(operation(library).outcome == LibraryOutcome::Applied);
        REQUIRE(operation(library).operation_id == recalled.intent.operation_id);
        const auto view = library.view();
        REQUIRE(view.current_reference.has_value());
        REQUIRE(view.current_reference->key == target.key && view.current_reference->scope == target.scope);
        REQUIRE(view.current_reference->origin == LibraryReferenceOrigin::Recall);
        REQUIRE(!view.current_reference->modified && !view.current_reference->missing);
        REQUIRE(view.control_basis.phase == LibraryControlBasisPhase::Proved);
        REQUIRE(view.control_basis.desired_revision == recalled.intent.control_intent.desired_revision);
        REQUIRE(view.control_basis.submitted_sequence == recalled.sequence);
        REQUIRE(posts == posts_before); // Observation must not echo or retry.
    }

    void verify_baselines() {
        (void)expression(0.625);
        render();
        observe();
        REQUIRE(library.view().current_reference->modified ==
            (target.scope == RegistrationScope::Performance));
        REQUIRE(ui.view().controls_dirty);
        // A forced ordinary restore to the original legacy file is clean only
        // if no named Recall moved its private saved-controls baseline.
        (void)control(ui.recall_controls(legacy_controls()));
        render();
        observe();
        REQUIRE(!ui.view().controls_dirty && !ui.view().controls_pending);
        REQUIRE(library.view().current_reference->modified);
        check_accounting();
    }

    void verify_original_releases(bool recovered) {
        const auto posts_before = posts;
        REQUIRE(ui.key({UiKey::A, true, true}).count == 0);
        const auto released = ui.key({UiKey::A, false});
        if (recovered) {
            REQUIRE(released.count == 0);
            no_holds(read());
        } else {
            const auto& command = one_command(released);
            REQUIRE(std::holds_alternative<PerformanceInputEvent>(command));
            const auto& input = std::get<PerformanceInputEvent>(command);
            REQUIRE(std::holds_alternative<HostNoteEvent>(input));
            const auto& off = std::get<HostNoteEvent>(input);
            REQUIRE(off.kind == HostNoteKind::Off && off.offset == 0);
            REQUIRE(off.bus == 0 && off.channel == kUiInputChannel && off.midi_note == 60);
            REQUIRE(off.note_id == kUiKeyboardOwnerBase && off.velocity == 0);
            REQUIRE(post_ui(command).ok());
            render();
            observe();
            REQUIRE(held(read(), Manual::Upper, 60)); // Independent owner remains.
            REQUIRE(post_midi(note(false, 0, 2, 60, 90)).ok());
            REQUIRE(post_midi(note(false, 1, 3, 55, 91)).ok());
            REQUIRE(post_midi(pedal(false)).ok());
            render();
            observe();
            no_holds(read());
        }
        REQUIRE(ui.key({UiKey::A, false}).count == 0);
        REQUIRE(posts == posts_before + (recovered ? 0U : 4U));
        render(23);
        observe();
        no_holds(read()); // Neither old commands nor Recall resurrect a note.
        check_accounting();
    }

    void check_accounting() const {
        REQUIRE(posts == library_reports);
        REQUIRE(posts == ui_reports + direct_posts);
        REQUIRE(control_posts == ordinary_intents + named_posts);
        REQUIRE(named_intents == named_posts);
    }

    Session session;
    UiModel ui;
    LibraryModel library;
    LibraryEntry target;
    std::uint64_t sequence{};
    std::size_t posts{}, library_reports{}, ui_reports{}, direct_posts{};
    std::size_t ordinary_intents{}, named_intents{}, named_posts{}, control_posts{};

private:
    SubmitResult post(const SessionCommand& command,
        const std::optional<LibraryControlIntent>& token) {
        REQUIRE(std::holds_alternative<ControlSnapshot>(command) == token.has_value());
        const auto result = session.post(command);
        ++posts;
        ++counts.posts;
        if (token) ++control_posts;
        const auto reported = library.submitted(result, token);
        ++library_reports;
        REQUIRE(reported == (result.ok() ? LibraryOutcome::Accepted : LibraryOutcome::Rejected));
        if (result.ok()) {
            REQUIRE(result.sequence == sequence + 1);
            sequence = result.sequence;
        } else REQUIRE(result.sequence == 0);
        return result;
    }

    std::uint64_t now{};
};

struct PendingState {
    ControlSnapshot expected_at_activation;
    ControlSnapshot stale_desired;
};

PendingState prepare_pending(Rig& rig, Interruption interruption) {
    const auto before = rig.read();
    const auto context = rig.ui.view();
    ControlSnapshot expected = before.controls;
    PostedControl pending;
    if (interruption == Interruption::ConsumerRejection) {
        // A successful FIFO prefix must survive a later rejected note. The
        // recovered expression 0.5 is neither legacy 0.25 nor discarded 0.875.
        expected.expression = 0.5;
        expected.drawbars[1][0][1] = 7;
        const auto prefix = rig.control(rig.ui.recall_controls(expected));
        REQUIRE(rig.post_midi(note(true, 2, 3, 66, 94)).ok()); // Bad bus: consumer admission.
        auto discarded = entry_controls();
        discarded.drawbars[0][0] = {1, 2, 3, 4, 5, 6, 7, 8, 0};
        discarded.percussion.enabled = false;
        discarded.expression = 0.875;
        pending = rig.control(rig.ui.recall_controls(discarded));
        REQUIRE(rig.post_midi(note(true, 1, 3, 66, 95)).ok()); // Discarded note suffix.
        rig.render();
        const auto recovered = rig.read();
        REQUIRE(recovered.last_applied_sequence == prefix.sequence);
        REQUIRE(recovered.resolved_sequence == rig.sequence);
        REQUIRE(recovered.rejected_commands == before.rejected_commands + 1);
        REQUIRE(recovered.discarded_commands == before.discarded_commands + 2);
        REQUIRE(recovered.queue_overflows == before.queue_overflows);
        REQUIRE(recovered.last_core_status != Status::Ok);
        REQUIRE((recovered.fault_flags & static_cast<std::uint32_t>(SessionFault::RejectedCommand)) != 0);
        REQUIRE(rig.library.view().control_basis.phase == LibraryControlBasisPhase::AwaitingAcknowledgment);
    } else {
        pending = rig.expression(0.75); // The real CC11 route publishes a whole snapshot once.
        if (interruption == Interruption::Overflow) {
            const auto filler = note(false, 0, 5, 67, 96);
            for (std::size_t index = 1; index < kSessionCommandCapacity; ++index) {
                REQUIRE(rig.post_midi(filler).ok());
            }
            const auto ui_reports_before = rig.ui_reports;
            const auto overflow = rig.post_midi(note(false, 0, 2, 60, 90));
            REQUIRE(overflow.status == SessionStatus::QueueFull && overflow.sequence == 0);
            const auto blocked = rig.post_midi(pedal(false));
            REQUIRE(blocked.status == SessionStatus::RecoveryPending && blocked.sequence == 0);
            REQUIRE(rig.ui_reports == ui_reports_before);
            REQUIRE(rig.library.view().control_basis.phase == LibraryControlBasisPhase::Invalid);
            REQUIRE(!rig.library.view().controls_pending && rig.ui.view().controls_pending);
            REQUIRE(rig.read().publication_revision == before.publication_revision);
            rig.render();
            const auto recovered = rig.read();
            REQUIRE(recovered.last_applied_sequence == before.last_applied_sequence);
            REQUIRE(recovered.resolved_sequence == rig.sequence);
            REQUIRE(recovered.discarded_commands == before.discarded_commands + kSessionCommandCapacity);
            REQUIRE(recovered.queue_overflows == before.queue_overflows + 1);
            REQUIRE(recovered.rejected_commands == before.rejected_commands);
            REQUIRE((recovered.fault_flags & static_cast<std::uint32_t>(SessionFault::QueueOverflow)) != 0);
        } else expected.expression = 0.75;
    }
    const auto actual = rig.read();
    const bool recovered = interruption != Interruption::None;
    REQUIRE(actual.frame_clock == before.frame_clock);
    REQUIRE(actual.recovery_count == before.recovery_count + (recovered ? 1U : 0U));
    REQUIRE(actual.publication_revision == before.publication_revision + (recovered ? 2U : 0U));
    if (recovered) {
        same_controls(actual.controls, expected);
        no_holds(actual);
        REQUIRE(actual.resolved_sequence >= pending.sequence);
        REQUIRE(actual.last_applied_sequence < pending.sequence);
    } else {
        same_controls(actual.controls, before.controls);
        REQUIRE(actual.resolved_sequence < pending.sequence);
        REQUIRE(actual.held_keys == before.held_keys && actual.held_pedals == before.held_pedals);
    }
    // Neither raw read nor render has adopted the recovery into UiModel yet.
    same_controls(rig.ui.view().applied.controls, before.controls);
    same_controls(rig.ui.view().controls, pending.intent.expected_controls);
    REQUIRE(rig.ui.view().controls_pending && rig.ui.view().controls_dirty);
    REQUIRE(rig.ui.view().applied.recovery_count == before.recovery_count);
    same_instrument_context(rig.ui.view(), context);
    rig.check_accounting();
    return {expected, pending.intent.expected_controls};
}

void registration_journey(const RuntimeProfile& profile, Interruption interruption,
    double expected_expression) {
    Rig rig(profile, RegistrationScope::Registration);
    const auto pending = prepare_pending(rig, interruption);
    const auto recalled = rig.recall(Order::AdoptFreshBeforeCopy);
    same_controls(recalled.captured_desired, pending.expected_at_activation);
    REQUIRE(matches_entry(recalled.intent.control_intent.expected_controls, expected_expression));
    REQUIRE(rig.ui.view().input_recovery == (interruption != Interruption::None));
    rig.acknowledge(recalled);
    REQUIRE(matches_entry(rig.read().controls, expected_expression));
    rig.verify_original_releases(interruption != Interruption::None);
    rig.verify_baselines();
}

void overflowed_cc11_is_not_reasserted(const RuntimeProfile& profile) {
    registration_journey(profile, Interruption::Overflow, 0.25);
}

void rejected_suffix_uses_actual_successful_prefix(const RuntimeProfile& profile) {
    registration_journey(profile, Interruption::ConsumerRejection, 0.5);
}

void still_valid_pending_cc11_is_preserved(const RuntimeProfile& profile) {
    registration_journey(profile, Interruption::None, 0.75);
}

void performance_restores_stored_expression(const RuntimeProfile& profile) {
    for (const auto interruption : {Interruption::None, Interruption::Overflow,
                                   Interruption::ConsumerRejection}) {
        Rig rig(profile, RegistrationScope::Performance);
        const auto pending = prepare_pending(rig, interruption);
        const auto recalled = rig.recall(Order::AdoptFreshBeforeCopy);
        same_controls(recalled.captured_desired, pending.expected_at_activation);
        REQUIRE(matches_entry(recalled.intent.control_intent.expected_controls, 0.125));
        rig.acknowledge(recalled);
        REQUIRE(matches_entry(rig.read().controls, 0.125));
        rig.verify_original_releases(interruption != Interruption::None);
        rig.verify_baselines();
    }
}

void stale_order_negative_controls_really_reassert_discarded_values(const RuntimeProfile& profile) {
    for (const auto interruption : {Interruption::Overflow, Interruption::ConsumerRejection}) {
        Rig rig(profile, RegistrationScope::Registration);
        const auto pending = prepare_pending(rig, interruption);
        const double expected_expression = interruption == Interruption::Overflow ? 0.25 : 0.5;
        const double discarded_expression = interruption == Interruption::Overflow ? 0.75 : 0.875;
        const auto recalled = rig.recall(Order::StaleCopyBeforeRead);
        same_controls(recalled.captured_desired, pending.stale_desired);
        REQUIRE(recalled.captured_desired != pending.expected_at_activation);
        // These are the SAME field/expression oracles used by the positive
        // journeys. The old order demonstrably violates both, before and after
        // actual Session application, despite obtaining a new Applied receipt.
        REQUIRE(!matches_entry(recalled.intent.control_intent.expected_controls, expected_expression));
        REQUIRE(matches_entry(recalled.intent.control_intent.expected_controls, discarded_expression));
        rig.acknowledge(recalled);
        REQUIRE(!matches_entry(rig.read().controls, expected_expression));
        REQUIRE(matches_entry(rig.read().controls, discarded_expression));
        no_holds(rig.read());
        ++counts.negative_controls;
        rig.verify_original_releases(true);
        rig.verify_baselines();
    }
}

} // namespace

int main() {
    const auto profile = load_test_profile();
    using Test = std::pair<std::string_view, void (*)(const RuntimeProfile&)>;
    const std::array tests{
        Test{"overflowed pending CC11 adopts recovered expression", overflowed_cc11_is_not_reasserted},
        Test{"rejected whole-control suffix retains actual prefix", rejected_suffix_uses_actual_successful_prefix},
        Test{"valid pending CC11 survives fresh observation", still_valid_pending_cc11_is_preserved},
        Test{"Performance restores saved expression in every state", performance_restores_stored_expression},
        Test{"stale-copy ordering fails the expression oracle", stale_order_negative_controls_really_reassert_discarded_values}
    };
    std::size_t failures = 0;
    for (const auto& [name, test] : tests) {
        current_case = name;
        try { test(profile); }
        catch (const std::exception& error) {
            ++failures;
            std::cerr << error.what() << '\n';
        }
    }
    std::cout << "Real Session/UI/library recovery Recall protocol: " << tests.size()
        << " groups, " << counts.assertions << " assertions, " << counts.snapshots
        << " real snapshots, " << counts.renders << " renders, " << counts.posts
        << " actual posts, " << counts.negative_controls << " stale-order negative controls, "
        << failures << " failed groups\n";
    return failures == 0 ? 0 : 1;
}
