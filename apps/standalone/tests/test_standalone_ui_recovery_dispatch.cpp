#include "LibraryModel.h"
#include "MidiInput.h"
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
#include <utility>
#include <variant>

// Public adapter-order specification, not execution of Application/main.cpp.
// All observations and submission results come from real Session calls. Real
// overflow/rejection produces recovery; no snapshot, counter or sequence is
// fabricated. Synthetic CC11 packets exercise the SDK-free production decoder.
// The stale orders below are deliberate negative controls, not proposed fixes.
namespace {
using namespace hammond;
using namespace hammond::standalone;

struct Counts {
    std::size_t assertions{}, snapshots{}, renders{}, posts{}, cc11{}, negative_controls{};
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

constexpr std::uint8_t kNewCc11 = 80;
constexpr std::uint8_t kDiscardedCc11 = 96;
constexpr double kNewExpression = 80.0 / 127.0;
constexpr double kDiscardedExpression = 96.0 / 127.0;

ControlSnapshot baseline_controls() {
    ControlSnapshot value;
    value.drawbars[0][0] = {0, 2, 4, 6, 8, 1, 3, 5, 7};
    value.drawbars[0][1] = {8, 6, 4, 2, 0, 7, 5, 3, 1};
    value.drawbars[1][0] = {1, 3, 5, 7, 0, 2, 4, 6, 8};
    value.drawbars[1][1] = {7, 5, 3, 1, 8, 6, 4, 2, 0};
    value.selected_banks = {DrawbarBank::B, DrawbarBank::A};
    value.route_enabled = {true, false};
    value.fixed_registrations = {FixedRegistration::CSharp, FixedRegistration::GSharp};
    value.pedal_drawbars = {3, 6};
    value.percussion = {true, PercussionHarmonic::Second,
        PercussionVolume::Normal, PercussionDecay::Slow};
    value.expression = 0.25;
    return value;
}

ControlSnapshot discarded_controls() {
    auto value = baseline_controls();
    value.drawbars[0][1][3] = 6;
    value.drawbars[1][0][1] = 8;
    value.pedal_drawbars[0] = 7;
    value.percussion.enabled = false;
    value.expression = kDiscardedExpression;
    return value;
}

ControlSnapshot prefix_controls() {
    auto value = baseline_controls();
    value.drawbars[1][0][1] = 7;
    value.expression = 0.5;
    return value;
}

ControlSnapshot registration_controls(double expression) {
    auto value = baseline_controls();
    value.drawbars[0][0] = {8, 8, 0, 0, 6, 4, 2, 0, 1};
    value.drawbars[1][1] = {2, 0, 4, 0, 6, 0, 8, 0, 3};
    value.selected_banks = {DrawbarBank::A, DrawbarBank::B};
    value.route_enabled = {false, true};
    value.fixed_registrations = {FixedRegistration::DSharp, FixedRegistration::None};
    value.pedal_drawbars = {5, 2};
    value.percussion = {false, PercussionHarmonic::Third,
        PercussionVolume::Soft, PercussionDecay::Fast};
    value.expression = expression;
    return value;
}

// Literal expected fields above never call the production parameter/merge
// helpers. Whole-value equality also checks every unrelated/inactive field.
void same_controls(const ControlSnapshot& actual, const ControlSnapshot& expected) {
    REQUIRE(actual == expected);
    REQUIRE(std::bit_cast<std::uint64_t>(actual.expression) ==
        std::bit_cast<std::uint64_t>(expected.expression));
}

void no_holds(const SessionSnapshot& snapshot) {
    for (const auto& manual : snapshot.held_keys) {
        REQUIRE(std::none_of(manual.begin(), manual.end(), [](bool held) { return held; }));
    }
    REQUIRE(std::none_of(snapshot.held_pedals.begin(), snapshot.held_pedals.end(),
        [](bool held) { return held; }));
}

SessionCommand note(bool down, std::uint8_t bus = 0) {
    return PerformanceInputEvent{HostNoteEvent{0,
        down ? HostNoteKind::On : HostNoteKind::Off, bus, 3, 67,
        static_cast<std::uint8_t>(down ? 93 : 0), 57}};
}

SessionCommand one_command(const UiActions& actions) {
    REQUIRE(actions.count == 1);
    REQUIRE(std::holds_alternative<SessionCommand>(actions.items[0]));
    return std::get<SessionCommand>(actions.items[0]);
}

enum class Order { ObserveBeforeEdit, ObserveAfterSubmitted, ObserveAfterEditBeforePost };
enum class Recovery { Overflow, ConsumerRejection };

struct Posted {
    LibraryControlIntent intent;
    SubmitResult result;
    LibraryObservation before_post;
};

class Rig {
public:
    explicit Rig(const RuntimeProfile& profile) {
        REQUIRE(session.prepare(profile, {48000.0, 64, 0xa057ULL, 631}) == SessionStatus::Ok);
        library.audio_lifecycle_changed(LibraryAudioTransition::Prepare);
        observe();
        REQUIRE(session.start() == SessionStatus::Ok);
        library.audio_lifecycle_changed(LibraryAudioTransition::Start);
        observe();
        REQUIRE(midi.begin_epoch());
        const auto initial = edit([](UiModel& model) { return model.load_controls(baseline_controls()); });
        settle(initial);
        REQUIRE(!ui.view().controls_dirty && !ui.view().controls_pending);
    }

    SessionSnapshot read() {
        SessionSnapshot snapshot;
        REQUIRE(session.read_snapshot(snapshot));
        ++counts.snapshots;
        REQUIRE(snapshot.prepared && snapshot.publication_revision != 0);
        REQUIRE((snapshot.publication_revision & 1U) == 0);
        REQUIRE(is_valid_control_snapshot(snapshot.controls));
        return snapshot;
    }

    LibraryObservation fresh() { return {read(), true}; }

    void adopt(const LibraryObservation& observation) {
        library.observe(observation, ++now);
        REQUIRE(observation.snapshot.has_value() && library.view().observation_fresh);
        ui.observe(*observation.snapshot);
    }

    void observe() { adopt(fresh()); }

    void render(std::uint32_t frames = 0) {
        REQUIRE(frames <= 64);
        const auto before = read();
        constexpr float sentinel = -7057.25F;
        std::array<float, 130> samples;
        samples.fill(sentinel);
        const auto output = std::span<float>{samples}.subspan(1, static_cast<std::size_t>(frames) * 2);
        const auto result = session.render(frames, output);
        ++counts.renders;
        REQUIRE(result.ok() && result.frames_rendered == frames);
        REQUIRE(samples.front() == sentinel && samples.back() == sentinel);
        REQUIRE(std::all_of(output.begin(), output.end(), [](float sample) { return std::isfinite(sample); }));
        const auto after = read();
        REQUIRE(after.frame_clock == before.frame_clock + frames);
        REQUIRE(after.publication_revision == before.publication_revision + 2);
        // Deliberately leave UiModel unaware until an explicit adoption.
    }

    SubmitResult direct(const SessionCommand& command) {
        REQUIRE(!std::holds_alternative<ControlSnapshot>(command));
        ++direct_posts;
        return post(command, std::nullopt, false);
    }

    template<class MakeActions>
    Posted edit(MakeActions make_actions, Order order = Order::ObserveBeforeEdit) {
        LibraryObservation before;
        UiActions actions;
        if (order == Order::ObserveBeforeEdit) {
            before = fresh();
            adopt(before);
            actions = make_actions(ui);
        } else {
            actions = make_actions(ui);
            before = fresh();
        }
        const auto command = one_command(actions);
        REQUIRE(std::holds_alternative<ControlSnapshot>(command));
        const auto desired = std::get<ControlSnapshot>(command);
        same_controls(ui.view().controls, desired);
        const auto intent = library.note_control_intent(desired, before);
        REQUIRE(intent.has_value());
        ++intents;
        REQUIRE(intent->desired_revision == intents);
        REQUIRE(library.view().control_basis.phase == LibraryControlBasisPhase::Unsubmitted);
        REQUIRE(library.view().control_basis.submitted_sequence == 0);
        if (order == Order::ObserveAfterEditBeforePost) {
            // Merely moving adoption above submitted cannot repair an action
            // already formed from discarded whole-control desired state.
            ui.observe(*before.snapshot);
        }
        const auto result = post(command, intent, true);
        // Re-adopt the genuine before-post publication. The positive order
        // has already consumed this recovery; it must not erase the new post.
        ui.observe(*before.snapshot);
        check_accounting();
        return {*intent, result, before};
    }

    MidiParameterEdit decode_cc11(std::uint8_t raw) {
        const auto decoded = midi.decode(MidiPacket{{0xb0, 11, raw}, 3, ++arrival});
        ++counts.cc11;
        REQUIRE(decoded.status == MidiDecodeStatus::Action);
        REQUIRE(std::holds_alternative<MidiParameterEdit>(decoded.action));
        const auto edit_value = std::get<MidiParameterEdit>(decoded.action);
        REQUIRE(edit_value.parameter_id == 8192);
        REQUIRE(edit_value.normalized == static_cast<double>(raw) / 127.0);
        return edit_value;
    }

    Posted cc11(std::uint8_t raw, Order order = Order::ObserveBeforeEdit) {
        const auto edit_value = decode_cc11(raw);
        return edit([edit_value](UiModel& model) {
            return model.external_parameter(edit_value.parameter_id, edit_value.normalized);
        }, order);
    }

    void pending(const Posted& posted, const ControlSnapshot& expected) {
        REQUIRE(posted.result.ok());
        same_controls(posted.intent.expected_controls, expected);
        const auto& before = *posted.before_post.snapshot;
        REQUIRE(posted.result.sequence > before.resolved_sequence);
        const auto actual = read();
        REQUIRE(actual.publication_revision == before.publication_revision);
        REQUIRE(actual.resolved_sequence == before.resolved_sequence);
        same_controls(actual.controls, before.controls);
        const auto posts_before = posts;
        // Neither a repeated copy nor a newly read equal publication can prove
        // application of a sequence accepted after that publication.
        adopt(posted.before_post);
        observe();
        REQUIRE(posts == posts_before);
        REQUIRE(ui.view().controls_pending && library.view().controls_pending);
        same_controls(ui.view().controls, expected);
        same_controls(ui.view().applied.controls, before.controls);
        const auto basis = library.view().control_basis;
        REQUIRE(basis.phase == LibraryControlBasisPhase::AwaitingAcknowledgment);
        REQUIRE(basis.desired_revision == posted.intent.desired_revision);
        REQUIRE(basis.submitted_sequence == posted.result.sequence);
    }

    void settle(const Posted& posted) {
        REQUIRE(posted.result.ok());
        const auto before = read();
        const auto posts_before = posts;
        render();
        observe();
        const auto after = read();
        REQUIRE(after.frame_clock == before.frame_clock);
        REQUIRE(after.recovery_count == before.recovery_count);
        REQUIRE(after.queue_overflows == before.queue_overflows);
        REQUIRE(after.rejected_commands == before.rejected_commands);
        REQUIRE(after.discarded_commands == before.discarded_commands);
        REQUIRE(after.last_applied_sequence == posted.result.sequence);
        REQUIRE(after.resolved_sequence == posted.result.sequence);
        same_controls(after.controls, posted.intent.expected_controls);
        same_controls(ui.view().controls, after.controls);
        REQUIRE(!ui.view().controls_pending && !library.view().controls_pending);
        REQUIRE(ui.view().controls_dirty == (after.controls != baseline_controls()));
        const auto basis = library.view().control_basis;
        REQUIRE(basis.phase == LibraryControlBasisPhase::Proved);
        REQUIRE(basis.desired_revision == posted.intent.desired_revision);
        REQUIRE(basis.submitted_sequence == posted.result.sequence);
        no_holds(after);
        REQUIRE(posts == posts_before);
        check_accounting();
    }

    Posted recall_registration() {
        LibraryEntry entry;
        entry.name = "Dispatch target";
        entry.key = "Dispatch target.b3registration";
        entry.scope = RegistrationScope::Registration;
        entry.status = LibraryEntryStatus::Valid;
        entry.controls = registration_controls(0.125);
        const auto refresh = library.request_refresh();
        REQUIRE(refresh.has_value());
        LibraryCatalog catalog;
        catalog.generation = refresh->generation;
        catalog.status = LibraryCatalogStatus::Ready;
        catalog.directory_items = 1;
        catalog.candidate_count = 1;
        catalog.entries = {entry};
        REQUIRE(library.replace_catalog(catalog));
        REQUIRE(library.select(entry.key));
        const auto before = fresh();
        adopt(before); // Correct Recall order in both positive and negative journeys.
        const auto desired = ui.view().controls;
        const auto requested = library.request_recall(entry, desired, before, ++now);
        REQUIRE(requested.outcome == LibraryOutcome::Accepted && requested.recall.has_value());
        const auto intent = requested.recall->control_intent;
        ++intents;
        REQUIRE(intent.desired_revision == intents);
        const auto posts_before = posts;
        const auto command = one_command(ui.recall_controls(intent.expected_controls));
        const auto result = post(command, intent, true);
        ui.observe(*before.snapshot);
        REQUIRE(result.ok() && posts == posts_before + 1);
        const auto operation = library.view().operation;
        REQUIRE(operation.has_value());
        REQUIRE(operation->phase == LibraryOperationPhase::AwaitingAcknowledgment);
        REQUIRE(operation->submitted_sequence == result.sequence);
        REQUIRE(!library.view().current_reference);
        return {intent, result, before};
    }

    void check_accounting() const {
        REQUIRE(posts == library_reports);
        REQUIRE(posts == ui_reports + direct_posts);
        REQUIRE(control_posts == intents);
    }

    Session session;
    UiModel ui;
    LibraryModel library;
    MidiInput midi;
    std::uint64_t sequence{};
    std::size_t posts{}, direct_posts{}, control_posts{}, intents{}, ui_reports{}, library_reports{};

private:
    SubmitResult post(const SessionCommand& command,
        const std::optional<LibraryControlIntent>& token, bool report_ui) {
        REQUIRE(std::holds_alternative<ControlSnapshot>(command) == token.has_value());
        const auto result = session.post(command);
        ++posts;
        ++counts.posts;
        if (token) ++control_posts;
        const auto reported = library.submitted(result, token);
        ++library_reports;
        REQUIRE(reported == (result.ok() ? LibraryOutcome::Accepted : LibraryOutcome::Rejected));
        if (report_ui) {
            REQUIRE(ui.submitted(command, result).count == 0);
            ++ui_reports;
        }
        if (result.ok()) {
            REQUIRE(result.sequence == sequence + 1);
            sequence = result.sequence;
        } else REQUIRE(result.sequence == 0);
        return result;
    }

    std::uint64_t now{}, arrival{};
};

ControlSnapshot recover_without_ui_observation(Rig& rig, Recovery reason) {
    const auto before = rig.read();
    const auto expected = reason == Recovery::Overflow ? baseline_controls() : prefix_controls();
    std::uint64_t applied = before.last_applied_sequence;
    if (reason == Recovery::ConsumerRejection) {
        const auto prefix = rig.edit([](UiModel& ui) { return ui.recall_controls(prefix_controls()); });
        REQUIRE(prefix.result.ok());
        applied = prefix.result.sequence;
        REQUIRE(rig.direct(note(true, 2)).ok()); // Admitted shape, invalid consumer bus.
    }
    const auto discarded = rig.edit([](UiModel& ui) { return ui.recall_controls(discarded_controls()); });
    REQUIRE(discarded.result.ok());
    if (reason == Recovery::Overflow) {
        for (std::size_t index = 1; index < kSessionCommandCapacity; ++index) {
            REQUIRE(rig.direct(note(false)).ok());
        }
        const auto ui_reports_before = rig.ui_reports;
        const auto overflow = rig.direct(note(false));
        REQUIRE(overflow.status == SessionStatus::QueueFull && overflow.sequence == 0);
        const auto blocked = rig.direct(note(false));
        REQUIRE(blocked.status == SessionStatus::RecoveryPending && blocked.sequence == 0);
        REQUIRE(rig.ui_reports == ui_reports_before); // Native direct-MIDI result routing.
    } else {
        REQUIRE(rig.direct(note(true, 1)).ok()); // Real discarded note suffix.
    }
    REQUIRE(rig.read().publication_revision == before.publication_revision);
    rig.render();
    const auto recovered = rig.read();
    same_controls(recovered.controls, expected);
    REQUIRE(recovered.recovery_count == before.recovery_count + 1);
    REQUIRE(recovered.resolved_sequence == rig.sequence);
    REQUIRE(recovered.last_applied_sequence == applied);
    REQUIRE(recovered.last_applied_sequence < discarded.result.sequence);
    REQUIRE(recovered.discarded_commands == before.discarded_commands +
        (reason == Recovery::Overflow ? kSessionCommandCapacity : 2U));
    REQUIRE(recovered.queue_overflows == before.queue_overflows + (reason == Recovery::Overflow ? 1U : 0U));
    REQUIRE(recovered.rejected_commands == before.rejected_commands + (reason == Recovery::ConsumerRejection ? 1U : 0U));
    const auto fault = reason == Recovery::Overflow ? SessionFault::QueueOverflow : SessionFault::RejectedCommand;
    REQUIRE((recovered.fault_flags & static_cast<std::uint32_t>(fault)) != 0);
    REQUIRE((recovered.last_core_status != Status::Ok) == (reason == Recovery::ConsumerRejection));
    REQUIRE(recovered.frame_clock == before.frame_clock);
    no_holds(recovered);
    same_controls(rig.ui.view().controls, discarded_controls());
    same_controls(rig.ui.view().applied.controls, baseline_controls());
    REQUIRE(rig.ui.view().controls_pending);
    REQUIRE(rig.ui.view().applied.recovery_count == before.recovery_count);
    rig.check_accounting();
    return expected;
}

void recovered_cc11_keeps_its_new_sequence(const RuntimeProfile& profile) {
    for (const auto reason : {Recovery::Overflow, Recovery::ConsumerRejection}) {
        Rig rig(profile);
        auto expected = recover_without_ui_observation(rig, reason);
        expected.expression = kNewExpression;
        const auto posted = rig.cc11(kNewCc11);
        rig.pending(posted, expected);
        REQUIRE(rig.ui.view().input_recovery);
        rig.settle(posted);
        same_controls(rig.read().controls, expected);
        rig.render(19);
        rig.observe();
        same_controls(rig.read().controls, expected);
        REQUIRE(rig.read().last_applied_sequence == posted.result.sequence);
        no_holds(rig.read());
    }
}

void recovered_ordinary_toggle_uses_actual_prefix(const RuntimeProfile& profile) {
    Rig rig(profile);
    auto expected = recover_without_ui_observation(rig, Recovery::ConsumerRejection);
    expected.percussion.harmonic = PercussionHarmonic::Third;
    const auto posted = rig.edit([](UiModel& ui) {
        return ui.activate({UiControlKind::Percussion, Manual::Upper, DrawbarBank::A, 1});
    });
    rig.pending(posted, expected);
    rig.settle(posted);
    same_controls(rig.read().controls, expected);
}

void valid_pending_ordinary_fields_survive(const RuntimeProfile& profile) {
    Rig rig(profile);
    auto expected = baseline_controls();
    expected.percussion.enabled = false;
    const auto toggle = rig.edit([](UiModel& ui) {
        return ui.activate({UiControlKind::Percussion, Manual::Upper, DrawbarBank::A, 0});
    });
    rig.pending(toggle, expected);
    expected.expression = kNewExpression;
    const auto cc = rig.cc11(kNewCc11);
    REQUIRE(cc.result.sequence == toggle.result.sequence + 1);
    rig.pending(cc, expected);
    REQUIRE(!rig.ui.view().input_recovery && rig.read().recovery_count == 0);
    rig.settle(cc);
    same_controls(rig.read().controls, expected);
}

void stale_orders_fail_control_and_pending_oracles(const RuntimeProfile& profile) {
    for (const auto reason : {Recovery::Overflow, Recovery::ConsumerRejection}) {
        for (const auto order : {Order::ObserveAfterSubmitted, Order::ObserveAfterEditBeforePost}) {
            Rig rig(profile);
            const auto recovered = recover_without_ui_observation(rig, reason);
            auto expected = recovered;
            expected.expression = kNewExpression;
            auto resurrected = discarded_controls();
            resurrected.expression = kNewExpression;
            const auto posted = rig.cc11(kNewCc11, order);
            REQUIRE(posted.result.ok());
            REQUIRE(posted.result.sequence > posted.before_post.snapshot->resolved_sequence);
            same_controls(posted.intent.expected_controls, resurrected);
            REQUIRE(posted.intent.expected_controls != expected);
            same_controls(rig.ui.view().controls, recovered);
            REQUIRE(rig.ui.view().controls != expected);
            REQUIRE(rig.ui.view().controls_pending == (order == Order::ObserveAfterEditBeforePost));
            REQUIRE(rig.library.view().controls_pending);
            REQUIRE(rig.library.view().control_basis.submitted_sequence == posted.result.sequence);
            rig.settle(posted);
            same_controls(rig.read().controls, resurrected);
            REQUIRE(rig.read().controls != expected); // A Proved receipt alone misses the wrong intent.
            ++counts.negative_controls;
        }
    }
}

void equal_stale_cc11_must_not_disappear(const RuntimeProfile& profile) {
    for (const bool correct_order : {true, false}) {
        Rig rig(profile);
        auto expected = recover_without_ui_observation(rig, Recovery::Overflow);
        expected.expression = kDiscardedExpression;
        const auto posts_before = rig.posts;
        if (correct_order) {
            const auto posted = rig.cc11(kDiscardedCc11);
            REQUIRE(rig.posts == posts_before + 1);
            rig.pending(posted, expected);
            rig.settle(posted);
            same_controls(rig.read().controls, expected);
        } else {
            const auto cc = rig.decode_cc11(kDiscardedCc11);
            const auto suppressed = rig.ui.external_parameter(cc.parameter_id, cc.normalized);
            REQUIRE(suppressed.count == 0); // No action exists for dispatch to reconcile.
            rig.observe();
            rig.render();
            rig.observe();
            REQUIRE(rig.posts == posts_before && !rig.ui.view().controls_pending);
            same_controls(rig.read().controls, baseline_controls());
            REQUIRE(rig.read().controls != expected);
            ++counts.negative_controls;
        }
    }
}

void rejected_new_edit_never_gains_an_acknowledgment(const RuntimeProfile& profile) {
    for (const bool already_blocked : {false, true}) {
        Rig rig(profile);
        const auto before = rig.read();
        for (std::size_t index = 0; index < kSessionCommandCapacity; ++index) {
            REQUIRE(rig.direct(note(false)).ok());
        }
        if (already_blocked) REQUIRE(rig.direct(note(false)).status == SessionStatus::QueueFull);
        const auto sequence_before = rig.sequence;
        const auto rejected = rig.cc11(kNewCc11);
        REQUIRE(rejected.result.status == (already_blocked ? SessionStatus::RecoveryPending : SessionStatus::QueueFull));
        REQUIRE(rejected.result.sequence == 0 && rig.sequence == sequence_before);
        REQUIRE(!rig.ui.view().controls_pending && !rig.library.view().controls_pending);
        REQUIRE(rig.ui.view().last_submit_status == rejected.result.status);
        REQUIRE(rig.library.view().control_basis.phase == LibraryControlBasisPhase::Invalid);
        REQUIRE(rig.library.view().control_basis.submitted_sequence == 0);
        same_controls(rig.ui.view().controls, baseline_controls());
        const auto posts_before_render = rig.posts;
        rig.render();
        rig.observe();
        const auto recovered = rig.read();
        REQUIRE(recovered.recovery_count == before.recovery_count + 1);
        REQUIRE(recovered.queue_overflows == before.queue_overflows + 1);
        REQUIRE(recovered.discarded_commands == before.discarded_commands + kSessionCommandCapacity);
        REQUIRE(recovered.last_applied_sequence == before.last_applied_sequence);
        REQUIRE(recovered.resolved_sequence == sequence_before);
        same_controls(recovered.controls, baseline_controls());
        REQUIRE(rig.posts == posts_before_render); // No automatic retry or echo.
        const auto explicit_retry = rig.cc11(kNewCc11);
        auto expected = baseline_controls();
        expected.expression = kNewExpression;
        rig.pending(explicit_retry, expected);
        REQUIRE(explicit_retry.result.sequence == sequence_before + 1);
        rig.settle(explicit_retry);
        same_controls(rig.read().controls, expected);
    }
}

void pending_cc11_then_registration_uses_latest_intent(const RuntimeProfile& profile) {
    for (const auto order : {Order::ObserveBeforeEdit, Order::ObserveAfterSubmitted}) {
        Rig rig(profile);
        (void)recover_without_ui_observation(rig, Recovery::Overflow);
        const auto cc = rig.cc11(kNewCc11, order);
        REQUIRE(cc.result.ok());
        const auto recalled = rig.recall_registration();
        REQUIRE(recalled.result.sequence == cc.result.sequence + 1);
        REQUIRE(recalled.intent.desired_revision == cc.intent.desired_revision + 1);
        const auto expected = registration_controls(kNewExpression);
        const auto submitted = registration_controls(order == Order::ObserveBeforeEdit ? kNewExpression : 0.25);
        rig.pending(recalled, submitted);
        rig.settle(recalled);
        same_controls(rig.read().controls, submitted);
        const auto view = rig.library.view();
        REQUIRE(view.operation.has_value() && view.operation->phase == LibraryOperationPhase::Finished);
        REQUIRE(view.operation->outcome == LibraryOutcome::Applied);
        REQUIRE(view.current_reference.has_value());
        REQUIRE(view.current_reference->key == "Dispatch target.b3registration");
        REQUIRE(!view.current_reference->modified && !view.current_reference->missing);
        if (order == Order::ObserveBeforeEdit) same_controls(rig.read().controls, expected);
        else {
            REQUIRE(rig.read().controls != expected); // Correct Recall cannot reconstruct erased CC intent.
            ++counts.negative_controls;
        }
    }
}

} // namespace

int main() {
    const auto profile = load_test_profile();
    using Test = std::pair<std::string_view, void (*)(const RuntimeProfile&)>;
    const std::array tests{
        Test{"fresh recovery before CC11 preserves new submission", recovered_cc11_keeps_its_new_sequence},
        Test{"ordinary toggle retains the successful FIFO prefix", recovered_ordinary_toggle_uses_actual_prefix},
        Test{"valid pending unrelated controls survive fresh read", valid_pending_ordinary_fields_survive},
        Test{"stale ordering fails controls and pending oracles", stale_orders_fail_control_and_pending_oracles},
        Test{"equal stale CC11 still requires a new command", equal_stale_cc11_must_not_disappear},
        Test{"real rejected edits cannot acquire an acknowledgment", rejected_new_edit_never_gains_an_acknowledgment},
        Test{"pending CC11 survives immediate Registration Recall", pending_cc11_then_registration_uses_latest_intent}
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
    std::cout << "Real Session ordinary dispatch recovery: " << tests.size() << " groups, "
        << counts.assertions << " assertions, " << counts.snapshots << " real snapshots, "
        << counts.renders << " renders, " << counts.posts << " actual posts, " << counts.cc11
        << " decoded CC11 packets, " << counts.negative_controls << " stale-order negative controls, "
        << failures << " failed groups\n";
    return failures == 0 ? 0 : 1;
}
