#include "LibraryModel.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Public-API tests of standalone-library-availability-v1. The observations and
// catalogs below are literal copied fixtures, not Session, parser, filesystem,
// production admission, or scope-merge oracles. Real adapters have other suites.
namespace {
using namespace hammond;
using namespace hammond::standalone;

std::size_t checks = 0;
std::string_view current_case;

void check(bool condition, std::string_view expression, int line) {
    ++checks;
    if (!condition) {
        throw std::runtime_error(std::string(current_case) + ": line " +
            std::to_string(line) + ": " + std::string(expression));
    }
}
#define REQUIRE(expression) check(static_cast<bool>(expression), #expression, __LINE__)

constexpr auto kMax = std::numeric_limits<std::uint64_t>::max();
constexpr std::string_view kBusy = "A named operation is already in progress";
constexpr std::string_view kTracking = "Named mutation tracking is exhausted";
constexpr std::string_view kCatalog = "Refresh the library before saving a new entry";
constexpr std::string_view kName = "Choose a valid portable name and save scope";
constexpr std::string_view kCapacity = "Library has no capacity for another entry";
constexpr std::string_view kCollision = "An entry with this name and scope already exists";
constexpr std::string_view kFresh = "A fresh Session snapshot is unavailable";
constexpr std::string_view kPrepared = "Prepared audio controls are required to save";
constexpr std::string_view kCounters = "Saturated Session counters cannot authorize a save";
constexpr std::string_view kBasis = "No valid submitted or proved control basis is available";
constexpr std::string_view kIds = "Named operation IDs are exhausted";
constexpr std::string_view kAwaiting = "Save awaits the original control acknowledgment";
constexpr std::string_view kProved = "Acknowledged controls are ready to save";

ControlSnapshot starting_controls() {
    ControlSnapshot value;
    value.drawbars[0][0] = {8, 4, 0, 0, 2, 0, 1, 0, 0};
    value.drawbars[0][1] = {0, 2, 4, 6, 8, 6, 4, 2, 0};
    value.drawbars[1][0] = {6, 0, 6, 0, 3, 0, 0, 0, 0};
    value.drawbars[1][1] = {1, 1, 2, 2, 3, 3, 4, 4, 5};
    value.selected_banks = {DrawbarBank::B, DrawbarBank::A};
    value.route_enabled = {true, false};
    value.fixed_registrations = {FixedRegistration::CSharp, FixedRegistration::A};
    value.pedal_drawbars = {6, 1};
    value.expression = 0.375;
    value.percussion = {false, PercussionHarmonic::Second,
        PercussionVolume::Normal, PercussionDecay::Slow};
    return value;
}

ControlSnapshot intended_controls() {
    ControlSnapshot value;
    value.drawbars[0][0] = {5, 8, 3, 0, 4, 1, 2, 0, 6};
    value.drawbars[0][1] = {7, 0, 5, 0, 3, 0, 1, 0, 0};
    value.drawbars[1][0] = {2, 8, 2, 8, 1, 6, 1, 4, 0};
    value.drawbars[1][1] = {0, 0, 8, 4, 2, 1, 0, 0, 0};
    value.selected_banks = {DrawbarBank::A, DrawbarBank::B};
    value.route_enabled = {false, true};
    value.fixed_registrations = {FixedRegistration::GSharp, FixedRegistration::DSharp};
    value.pedal_drawbars = {3, 7};
    value.expression = 0.625;
    value.percussion = {true, PercussionHarmonic::Third,
        PercussionVolume::Soft, PercussionDecay::Fast};
    return value;
}

SessionSnapshot starting_snapshot() {
    SessionSnapshot value;
    value.controls = starting_controls();
    value.prepared = true;
    value.running = true;
    value.publication_revision = 10;
    value.sample_rate = 48000.0;
    value.frame_clock = 256;
    value.peak = 0.25F;
    value.held_keys[0][12] = true;
    value.held_keys[1][31] = true;
    value.held_pedals[8] = true;
    return value;
}

SessionSnapshot proved_snapshot() {
    auto value = starting_snapshot();
    value.controls = intended_controls();
    value.publication_revision = 12;
    value.resolved_sequence = 7;
    value.last_applied_sequence = 7;
    value.frame_clock = 320;
    return value;
}

LibraryObservation fresh(const SessionSnapshot& snapshot, bool dispatch = true) {
    return {snapshot, dispatch};
}

LibraryObservation unread(bool dispatch = true) {
    return {std::nullopt, dispatch};
}

LibraryCatalog empty_catalog() {
    LibraryCatalog value;
    value.status = LibraryCatalogStatus::Empty;
    value.reason = "Literal empty catalog";
    return value;
}

LibraryEntry chorale_entry() {
    LibraryEntry value;
    value.key = "Chorale.b3registration";
    value.name = "Chorale";
    value.scope = RegistrationScope::Registration;
    value.status = LibraryEntryStatus::Valid;
    value.controls = intended_controls();
    value.reason = "Literal valid row";
    return value;
}

LibraryCatalog chorale_catalog() {
    LibraryCatalog value;
    value.status = LibraryCatalogStatus::Ready;
    value.reason = "Literal one-row catalog";
    value.entries = {chorale_entry()};
    value.directory_items = 1;
    value.candidate_count = 1;
    return value;
}

std::uint64_t publish(LibraryModel& model, LibraryCatalog catalog) {
    const auto request = model.request_refresh();
    REQUIRE(request.has_value());
    catalog.generation = request->generation;
    REQUIRE(model.replace_catalog(catalog));
    return request->generation;
}

void initialize(LibraryModel& model, LibraryCatalog catalog = empty_catalog()) {
    REQUIRE(publish(model, std::move(catalog)) == 1);
    model.observe(fresh(starting_snapshot()), 0);
    REQUIRE(model.set_name("New registration"));
}

LibraryControlIntent submit_intention(LibraryModel& model,
    const LibraryObservation& before = fresh(starting_snapshot()),
    std::uint64_t sequence = 7) {
    const auto intent = model.note_control_intent(intended_controls(), before);
    REQUIRE(intent.has_value());
    REQUIRE(intent->expected_controls == intended_controls());
    REQUIRE(model.submitted({SessionStatus::Ok, sequence}, intent) == LibraryOutcome::Accepted);
    return *intent;
}

void prove(LibraryModel& model) {
    REQUIRE(submit_intention(model).desired_revision == 1);
    model.observe(fresh(proved_snapshot()), 1);
}

void basis(const LibraryModel& model, LibraryControlBasisPhase phase,
    std::uint64_t revision, std::uint64_t sequence, bool pending) {
    const auto view = model.view();
    REQUIRE(view.control_basis.phase == phase);
    REQUIRE(view.control_basis.desired_revision == revision);
    REQUIRE(view.control_basis.submitted_sequence == sequence);
    REQUIRE(view.controls_pending == pending);
}

void availability(const LibraryModel& model, LibraryOutcome outcome,
    std::string_view reason) {
    const auto view = model.view();
    REQUIRE(view.save_new_availability.available == (outcome == LibraryOutcome::Accepted));
    REQUIRE(view.save_new_availability.outcome == outcome);
    REQUIRE(view.save_new_availability.reason == reason);
    REQUIRE(!view.save_new_availability.reason.empty());
    REQUIRE(view.save_new_availability.reason.size() <= 256);
    REQUIRE(view.save_new_availability.reason.size() <= kRegistrationLibraryMaxDiagnosticBytes);
}

// The caller first admits precisely this observation and time. Requesting with
// the identical pair then changes no non-time admission input before evaluation.
void request_matches_view(LibraryModel& model, const LibraryObservation& observation,
    std::uint64_t now, LibraryOutcome outcome, std::string_view reason) {
    model.observe(observation, now);
    availability(model, outcome, reason);
    const auto projected = model.view().save_new_availability;
    const auto request = model.request_save_new(observation, now);
    REQUIRE(request.outcome == outcome);
    REQUIRE(request.outcome == projected.outcome);
    REQUIRE(request.reason == reason);
    REQUIRE(request.reason == projected.reason);
    REQUIRE(!request.recall);
}

LibraryOperationView operation(const LibraryModel& model) {
    const auto view = model.view();
    REQUIRE(view.operation.has_value());
    return *view.operation;
}

void terminal(const LibraryModel& model, LibraryOutcome outcome) {
    const auto value = operation(model);
    REQUIRE(value.phase == LibraryOperationPhase::Finished);
    REQUIRE(value.outcome == outcome);
}

void same_entry(const LibraryEntry& left, const LibraryEntry& right) {
    REQUIRE(left.key == right.key);
    REQUIRE(left.name == right.name);
    REQUIRE(left.scope == right.scope);
    REQUIRE(left.status == right.status);
    REQUIRE(left.reason == right.reason);
    REQUIRE(left.controls == right.controls);
}

void same_operation(const LibraryOperationView& left, const LibraryOperationView& right) {
    REQUIRE(left.operation_id == right.operation_id);
    REQUIRE(left.kind == right.kind);
    REQUIRE(left.phase == right.phase);
    REQUIRE(left.target_key == right.target_key);
    REQUIRE(left.target_name == right.target_name);
    REQUIRE(left.target_scope == right.target_scope);
    REQUIRE(left.submitted_sequence == right.submitted_sequence);
    REQUIRE(left.outcome == right.outcome);
    REQUIRE(left.reason == right.reason);
}

// Structural comparison only: no admission or proof decision is reconstructed.
void same_view(const LibraryView& left, const LibraryView& right) {
    REQUIRE(left.catalog.entries.size() == right.catalog.entries.size());
    for (std::size_t i = 0; i < left.catalog.entries.size(); ++i) {
        same_entry(left.catalog.entries[i], right.catalog.entries[i]);
    }
    REQUIRE(left.catalog.generation == right.catalog.generation);
    REQUIRE(left.catalog.status == right.catalog.status);
    REQUIRE(left.catalog.reason == right.catalog.reason);
    REQUIRE(left.catalog.directory_items == right.catalog.directory_items);
    REQUIRE(left.catalog.candidate_count == right.catalog.candidate_count);
    REQUIRE(left.catalog.invalid_name_count == right.catalog.invalid_name_count);
    REQUIRE(left.catalog.invalid_entry_count == right.catalog.invalid_entry_count);
    REQUIRE(left.catalog.ambiguous_entry_count == right.catalog.ambiguous_entry_count);
    REQUIRE(left.last_scan_status == right.last_scan_status);
    REQUIRE(left.last_scan_reason == right.last_scan_reason);
    REQUIRE(left.catalog_stale == right.catalog_stale);
    REQUIRE(left.selected_key == right.selected_key);
    REQUIRE(left.selected_preview.has_value() == right.selected_preview.has_value());
    if (left.selected_preview) same_entry(*left.selected_preview, *right.selected_preview);
    REQUIRE(left.name_draft == right.name_draft);
    REQUIRE(left.save_scope == right.save_scope);
    REQUIRE(left.current_reference.has_value() == right.current_reference.has_value());
    if (left.current_reference) {
        REQUIRE(left.current_reference->key == right.current_reference->key);
        REQUIRE(left.current_reference->name == right.current_reference->name);
        REQUIRE(left.current_reference->scope == right.current_reference->scope);
        REQUIRE(left.current_reference->origin == right.current_reference->origin);
        REQUIRE(left.current_reference->modified == right.current_reference->modified);
        REQUIRE(left.current_reference->missing == right.current_reference->missing);
    }
    REQUIRE(left.operation.has_value() == right.operation.has_value());
    if (left.operation) same_operation(*left.operation, *right.operation);
    REQUIRE(left.controls_pending == right.controls_pending);
    REQUIRE(left.observation_fresh == right.observation_fresh);
    REQUIRE(left.mutations_exhausted == right.mutations_exhausted);
    REQUIRE(left.action_outcome == right.action_outcome);
    REQUIRE(left.action_reason == right.action_reason);
    REQUIRE(left.control_basis.phase == right.control_basis.phase);
    REQUIRE(left.control_basis.desired_revision == right.control_basis.desired_revision);
    REQUIRE(left.control_basis.submitted_sequence == right.control_basis.submitted_sequence);
    REQUIRE(left.save_new_availability.available == right.save_new_availability.available);
    REQUIRE(left.save_new_availability.outcome == right.save_new_availability.outcome);
    REQUIRE(left.save_new_availability.reason == right.save_new_availability.reason);
}

void repeated_views(const LibraryModel& model) {
    const auto original = model.view();
    for (unsigned repeat = 0; repeat < 32; ++repeat) same_view(original, model.view());
}

LibrarySaveResult committed_new_registration() {
    LibraryEntry row;
    row.key = "New registration.b3registration";
    row.name = "New registration";
    row.scope = RegistrationScope::Registration;
    row.status = LibraryEntryStatus::Valid;
    row.controls = intended_controls();
    LibraryCatalog catalog;
    catalog.status = LibraryCatalogStatus::Ready;
    catalog.entries = {row};
    catalog.directory_items = 1;
    catalog.candidate_count = 1;
    LibrarySaveResult result;
    result.status = LibrarySaveStatus::Saved;
    result.committed_entry = row;
    result.refreshed_catalog = catalog;
    return result;
}

void constructor_defaults_and_unrelated_posts_have_no_basis() {
    LibraryModel model;
    basis(model, LibraryControlBasisPhase::None, 0, 0, false);
    availability(model, LibraryOutcome::CatalogUnavailable, kCatalog);
    REQUIRE(model.view().action_outcome == LibraryOutcome::None);
    REQUIRE(model.view().action_reason.empty());
    repeated_views(model);
    REQUIRE(publish(model, empty_catalog()) == 1);
    REQUIRE(model.set_name("Untouched controls"));
    request_matches_view(model, fresh(SessionSnapshot{}, false), 0,
        LibraryOutcome::NoAudio, kPrepared);
    basis(model, LibraryControlBasisPhase::None, 0, 0, false);
    request_matches_view(model, fresh(starting_snapshot()), 1,
        LibraryOutcome::NoAcknowledgedControls, kBasis);
    REQUIRE(model.submitted({SessionStatus::Ok, 9}) == LibraryOutcome::Accepted);
    auto note_applied = starting_snapshot();
    note_applied.publication_revision = 12;
    note_applied.resolved_sequence = 9;
    note_applied.last_applied_sequence = 9;
    request_matches_view(model, fresh(note_applied), 2,
        LibraryOutcome::NoAcknowledgedControls, kBasis);
    basis(model, LibraryControlBasisPhase::None, 0, 0, false);
    REQUIRE(!model.view().operation && !model.view().current_reference);
}

void all_basis_phases_and_equal_value_identities() {
    LibraryModel model;
    initialize(model);
    const auto intent = model.note_control_intent(intended_controls(), fresh(starting_snapshot()));
    REQUIRE(intent && intent->desired_revision == 1);
    basis(model, LibraryControlBasisPhase::Unsubmitted, 1, 0, true);
    availability(model, LibraryOutcome::NoAcknowledgedControls, kBasis);
    REQUIRE(model.submitted({SessionStatus::Ok, 7}, intent) == LibraryOutcome::Accepted);
    basis(model, LibraryControlBasisPhase::AwaitingAcknowledgment, 1, 7, true);
    availability(model, LibraryOutcome::Accepted, kAwaiting);
    repeated_views(model);
    model.observe(fresh(proved_snapshot()), 1);
    basis(model, LibraryControlBasisPhase::Proved, 1, 7, false);
    availability(model, LibraryOutcome::Accepted, kProved);
    REQUIRE(!model.view().current_reference);

    const auto equal = model.note_control_intent(intended_controls(), fresh(proved_snapshot()));
    REQUIRE(equal && equal->desired_revision == 2);
    basis(model, LibraryControlBasisPhase::Unsubmitted, 2, 0, true);
    availability(model, LibraryOutcome::NoAcknowledgedControls, kBasis);
    REQUIRE(model.submitted({SessionStatus::Ok, 8}, equal) == LibraryOutcome::Accepted);
    model.observe(fresh(proved_snapshot()), 2);
    basis(model, LibraryControlBasisPhase::AwaitingAcknowledgment, 2, 8, true);
    availability(model, LibraryOutcome::Accepted, kAwaiting);
    auto equal_applied = proved_snapshot();
    equal_applied.publication_revision = 14;
    equal_applied.resolved_sequence = 8;
    equal_applied.last_applied_sequence = 8;
    model.observe(fresh(equal_applied), 3);
    basis(model, LibraryControlBasisPhase::Proved, 2, 8, false);
    model.audio_lifecycle_changed(LibraryAudioTransition::Prepare);
    basis(model, LibraryControlBasisPhase::Invalid, 2, 8, false);
    availability(model, LibraryOutcome::SnapshotUnavailable, kFresh);
    request_matches_view(model, fresh(equal_applied), 4,
        LibraryOutcome::NoAcknowledgedControls, kBasis);
    REQUIRE(model.submitted({SessionStatus::Ok, 19}) == LibraryOutcome::Accepted);
    equal_applied.publication_revision = 16;
    equal_applied.resolved_sequence = 19;
    equal_applied.last_applied_sequence = 19;
    request_matches_view(model, fresh(equal_applied), 5,
        LibraryOutcome::NoAcknowledgedControls, kBasis);
    basis(model, LibraryControlBasisPhase::Invalid, 2, 8, false);
}

void absent_original_read_is_not_repaired_by_later_publication() {
    for (unsigned variant = 0; variant < 4; ++variant) {
        LibraryModel model;
        initialize(model);
        auto bad = starting_snapshot();
        if (variant == 1) bad.publication_revision = 8;
        if (variant == 2) bad.publication_revision = 11;
        if (variant == 3) bad.peak = 0.5F; // Changed bytes at the same publication.
        const auto before = variant == 0 ? unread() : fresh(bad);
        const auto intent = model.note_control_intent(intended_controls(), before);
        REQUIRE(intent && intent->desired_revision == 1);
        basis(model, LibraryControlBasisPhase::Unsubmitted, 1, 0, true);
        REQUIRE(!model.view().observation_fresh);
        REQUIRE(model.submitted({SessionStatus::Ok, 7}, intent) == LibraryOutcome::Accepted);
        basis(model, LibraryControlBasisPhase::AwaitingAcknowledgment, 1, 7, true);
        request_matches_view(model, fresh(starting_snapshot()), 1,
            LibraryOutcome::NoAcknowledgedControls, kBasis);
        basis(model, LibraryControlBasisPhase::AwaitingAcknowledgment, 1, 7, true);
        request_matches_view(model, fresh(proved_snapshot()), 2,
            LibraryOutcome::NoAcknowledgedControls, kBasis);
        basis(model, LibraryControlBasisPhase::Invalid, 1, 7, false);
        repeated_views(model);
    }

    LibraryModel failed_post;
    initialize(failed_post);
    const auto intent = failed_post.note_control_intent(intended_controls(), fresh(starting_snapshot()));
    REQUIRE(intent);
    REQUIRE(failed_post.submitted({SessionStatus::QueueFull, 0}, intent) == LibraryOutcome::Rejected);
    basis(failed_post, LibraryControlBasisPhase::Invalid, 1, 0, false);
    request_matches_view(failed_post, fresh(proved_snapshot()), 1,
        LibraryOutcome::NoAcknowledgedControls, kBasis);
    basis(failed_post, LibraryControlBasisPhase::Invalid, 1, 0, false);
}

void awaiting_save_is_advisory_and_busy_through_synchronous_result() {
    LibraryModel model;
    initialize(model);
    (void)submit_intention(model);
    // Running controls remain eligible when the separate dispatch gate is false.
    request_matches_view(model, fresh(starting_snapshot(), false), 100,
        LibraryOutcome::Accepted, kAwaiting);
    const auto waiting = model.view();
    REQUIRE(waiting.operation && waiting.operation->operation_id == 1);
    REQUIRE(waiting.operation->phase == LibraryOperationPhase::AwaitingAcknowledgment);
    REQUIRE(waiting.operation->submitted_sequence == 7);
    availability(model, LibraryOutcome::Busy, kBusy);
    repeated_views(model);
    REQUIRE(!model.take_save_intent(fresh(starting_snapshot(), false), 101));
    REQUIRE(operation(model).phase == LibraryOperationPhase::AwaitingAcknowledgment);
    request_matches_view(model, unread(false), 102, LibraryOutcome::Busy, kBusy);
    model.observe(fresh(proved_snapshot(), false), 103);
    basis(model, LibraryControlBasisPhase::Proved, 1, 7, false);
    REQUIRE(operation(model).phase == LibraryOperationPhase::ReadyToSave);
    availability(model, LibraryOutcome::Busy, kBusy);
    const auto effect = model.take_save_intent(fresh(proved_snapshot(), false), 104);
    REQUIRE(effect && effect->operation_id == 1);
    REQUIRE(effect->key == "New registration.b3registration");
    REQUIRE(effect->acknowledged_controls == intended_controls());
    REQUIRE(operation(model).phase == LibraryOperationPhase::Saving);
    REQUIRE(!model.take_save_intent(fresh(proved_snapshot(), false), 105));
    availability(model, LibraryOutcome::Busy, kBusy);
    repeated_views(model);
    REQUIRE(model.authorize_save(1, fresh(proved_snapshot(), false), 106).permitted);
    REQUIRE(!model.authorize_save(1, fresh(proved_snapshot(), false), 106).permitted);
    availability(model, LibraryOutcome::Busy, kBusy);
    request_matches_view(model, fresh(proved_snapshot(), false), 107,
        LibraryOutcome::Busy, kBusy);
    REQUIRE(model.complete_save(1, committed_new_registration()) == LibraryOutcome::Saved);
    terminal(model, LibraryOutcome::Saved);
    REQUIRE(model.view().current_reference.has_value());
    availability(model, LibraryOutcome::InvalidInput, kCollision);
    REQUIRE(model.set_name("Following save"));
    availability(model, LibraryOutcome::Accepted, kProved);
    REQUIRE(waiting.operation->phase == LibraryOperationPhase::AwaitingAcknowledgment);
    REQUIRE(waiting.control_basis.phase == LibraryControlBasisPhase::AwaitingAcknowledgment);
    REQUIRE(waiting.catalog.entries.empty());
    REQUIRE(!waiting.current_reference);
}

void stopped_proved_copy_requires_freshness_but_not_dispatch() {
    LibraryModel model;
    initialize(model);
    prove(model);
    model.audio_lifecycle_changed(LibraryAudioTransition::Stop);
    model.audio_lifecycle_changed(LibraryAudioTransition::Start);
    model.audio_lifecycle_changed(LibraryAudioTransition::Stop);
    basis(model, LibraryControlBasisPhase::Proved, 1, 7, false);
    availability(model, LibraryOutcome::SnapshotUnavailable, kFresh);
    repeated_views(model);
    auto stopped = proved_snapshot();
    stopped.publication_revision = 14;
    stopped.running = false;
    stopped.peak = 0.0F;
    request_matches_view(model, fresh(stopped, false), 10,
        LibraryOutcome::Accepted, kProved);
    REQUIRE(operation(model).phase == LibraryOperationPhase::ReadyToSave);
    const auto effect = model.take_save_intent(fresh(stopped, false), 11);
    REQUIRE(effect && effect->acknowledged_controls == intended_controls());
    // Both acquisitions deliberately use the identical stopped publication.
    REQUIRE(model.authorize_save(effect->operation_id, fresh(stopped, false), 12).permitted);
    REQUIRE(model.complete_save(effect->operation_id, committed_new_registration()) == LibraryOutcome::Saved);
    REQUIRE(model.set_name("After prepare"));
    model.audio_lifecycle_changed(LibraryAudioTransition::Prepare);
    basis(model, LibraryControlBasisPhase::Invalid, 1, 7, false);
    availability(model, LibraryOutcome::SnapshotUnavailable, kFresh);
    request_matches_view(model, fresh(stopped, false), 13,
        LibraryOutcome::NoAcknowledgedControls, kBasis);
}

void stopped_staging_and_prestart_ack_need_a_new_identity() {
    LibraryModel model;
    REQUIRE(publish(model, empty_catalog()) == 1);
    REQUIRE(model.set_name("Staged Load"));
    auto stopped = starting_snapshot();
    stopped.running = false;
    stopped.peak = 0.0F;
    model.observe(fresh(stopped, false), 0);
    const auto staged = model.note_control_intent(intended_controls(), fresh(stopped, false));
    REQUIRE(staged && staged->desired_revision == 1);
    basis(model, LibraryControlBasisPhase::Unsubmitted, 1, 0, true);
    request_matches_view(model, fresh(stopped, false), 1,
        LibraryOutcome::NoAcknowledgedControls, kBasis);
    REQUIRE(model.submitted({SessionStatus::Ok, 7}, staged) == LibraryOutcome::Accepted);
    basis(model, LibraryControlBasisPhase::AwaitingAcknowledgment, 1, 7, true);
    request_matches_view(model, fresh(stopped, false), 2,
        LibraryOutcome::NoAcknowledgedControls, kBasis);
    model.audio_lifecycle_changed(LibraryAudioTransition::Start);
    basis(model, LibraryControlBasisPhase::Invalid, 1, 7, false);
    request_matches_view(model, fresh(proved_snapshot()), 3,
        LibraryOutcome::NoAcknowledgedControls, kBasis);
    basis(model, LibraryControlBasisPhase::Invalid, 1, 7, false);
    REQUIRE(submit_intention(model, fresh(proved_snapshot()), 8).desired_revision == 2);
    basis(model, LibraryControlBasisPhase::AwaitingAcknowledgment, 2, 8, true);
    auto poststart = proved_snapshot();
    poststart.publication_revision = 14;
    poststart.resolved_sequence = 8;
    poststart.last_applied_sequence = 8;
    request_matches_view(model, fresh(poststart), 4, LibraryOutcome::Accepted, kProved);
    basis(model, LibraryControlBasisPhase::Proved, 2, 8, false);
    REQUIRE(operation(model).submitted_sequence == 8);
    REQUIRE(!model.view().current_reference);
}

void failed_stale_and_malformed_reads_preserve_basis_but_remove_availability() {
    for (unsigned variant = 0; variant < 5; ++variant) {
        LibraryModel model;
        initialize(model);
        prove(model);
        auto bad = proved_snapshot();
        if (variant == 1) bad = starting_snapshot();
        if (variant == 2) bad.publication_revision = 13;
        if (variant == 3) bad.held_keys[0][12] = false;
        if (variant == 4) {
            bad.publication_revision = 14;
            bad.controls.expression = std::numeric_limits<double>::quiet_NaN();
        }
        const auto observation = variant == 0 ? unread(false) : fresh(bad, false);
        request_matches_view(model, observation, 10, LibraryOutcome::SnapshotUnavailable, kFresh);
        basis(model, LibraryControlBasisPhase::Proved, 1, 7, false);
        repeated_views(model);
        REQUIRE(!model.view().observation_fresh);
        model.observe(fresh(proved_snapshot(), false), 11);
        availability(model, LibraryOutcome::Accepted, kProved);
        REQUIRE(!model.view().operation);
    }

    LibraryModel awaiting;
    initialize(awaiting);
    (void)submit_intention(awaiting);
    request_matches_view(awaiting, unread(), 1, LibraryOutcome::SnapshotUnavailable, kFresh);
    basis(awaiting, LibraryControlBasisPhase::AwaitingAcknowledgment, 1, 7, true);
    awaiting.observe(fresh(starting_snapshot(), false), 2);
    availability(awaiting, LibraryOutcome::Accepted, kAwaiting);
}

void matching_values_without_resolved_and_applied_coverage_do_not_prove() {
    for (unsigned variant = 0; variant < 2; ++variant) {
        LibraryModel model;
        initialize(model);
        (void)submit_intention(model);
        auto early = proved_snapshot();
        early.resolved_sequence = 6;
        early.last_applied_sequence = 6;
        model.observe(fresh(early), 1);
        // Equal actual values do not resolve the accepted sequence seven.
        basis(model, LibraryControlBasisPhase::AwaitingAcknowledgment, 1, 7, true);
        availability(model, LibraryOutcome::Accepted, kAwaiting);
        auto resolved = proved_snapshot();
        resolved.publication_revision = 14;
        if (variant == 0) resolved.last_applied_sequence = 6;
        if (variant == 1) resolved.controls = starting_controls();
        request_matches_view(model, fresh(resolved), 2,
            LibraryOutcome::NoAcknowledgedControls, kBasis);
        basis(model, LibraryControlBasisPhase::Invalid, 1, 7, false);
        REQUIRE(model.submitted({SessionStatus::Ok, 9}) == LibraryOutcome::Accepted);
        auto later_note = proved_snapshot();
        later_note.publication_revision = 16;
        later_note.resolved_sequence = 9;
        later_note.last_applied_sequence = 9;
        request_matches_view(model, fresh(later_note), 3,
            LibraryOutcome::NoAcknowledgedControls, kBasis);
        basis(model, LibraryControlBasisPhase::Invalid, 1, 7, false);
    }
}

void changed_guards_invalidate_waiting_basis_and_reject_existing_receipt() {
    for (unsigned variant = 0; variant < 4; ++variant) {
        LibraryModel model;
        initialize(model);
        (void)submit_intention(model);
        request_matches_view(model, fresh(starting_snapshot()), 100,
            LibraryOutcome::Accepted, kAwaiting);
        auto changed = proved_snapshot();
        if (variant == 0) changed.recovery_count = 1;
        if (variant == 1) changed.rejected_commands = 1;
        if (variant == 2) changed.discarded_commands = 1;
        if (variant == 3) {
            REQUIRE(model.submitted({SessionStatus::RecoveryPending, 0}) == LibraryOutcome::Rejected);
        }
        model.observe(fresh(changed), 101);
        terminal(model, LibraryOutcome::Rejected);
        basis(model, LibraryControlBasisPhase::Invalid, 1, 7, false);
        request_matches_view(model, fresh(changed), 102,
            LibraryOutcome::NoAcknowledgedControls, kBasis);
        REQUIRE(model.submitted({SessionStatus::Ok, 20}) == LibraryOutcome::Accepted);
        changed.publication_revision = 14;
        changed.resolved_sequence = 20;
        changed.last_applied_sequence = 20;
        request_matches_view(model, fresh(changed), 103,
            LibraryOutcome::NoAcknowledgedControls, kBasis);
        basis(model, LibraryControlBasisPhase::Invalid, 1, 7, false);
        terminal(model, LibraryOutcome::Rejected);
        REQUIRE(!model.view().current_reference);
    }
}

void proved_basis_can_support_a_new_save_after_unrelated_failure() {
    for (unsigned variant = 0; variant < 4; ++variant) {
        LibraryModel model;
        initialize(model);
        prove(model);
        request_matches_view(model, fresh(proved_snapshot()), 100,
            LibraryOutcome::Accepted, kProved);
        auto changed = proved_snapshot();
        changed.publication_revision = 14;
        if (variant == 0) changed.recovery_count = 1;
        if (variant == 1) changed.rejected_commands = 1;
        if (variant == 2) changed.discarded_commands = 1;
        if (variant == 3) {
            REQUIRE(model.submitted({SessionStatus::QueueFull, 0}) == LibraryOutcome::Rejected);
        }
        model.observe(fresh(changed), 101);
        terminal(model, LibraryOutcome::Rejected);
        basis(model, LibraryControlBasisPhase::Proved, 1, 7, false);
        availability(model, LibraryOutcome::Accepted, kProved);
        const auto rejected = model.view();
        repeated_views(model);
        REQUIRE(!model.take_save_intent(fresh(changed), 102));
        terminal(model, LibraryOutcome::Rejected);
        request_matches_view(model, fresh(changed), 103, LibraryOutcome::Accepted, kProved);
        REQUIRE(operation(model).operation_id == 2);
        const auto effect = model.take_save_intent(fresh(changed), 104);
        REQUIRE(effect && effect->operation_id == 2);
        REQUIRE(model.authorize_save(2, fresh(changed), 105).permitted);
        REQUIRE(rejected.operation->operation_id == 1);
        REQUIRE(rejected.operation->outcome == LibraryOutcome::Rejected);
    }
}

void saturated_session_counters_are_advisory_exhaustion() {
    for (unsigned variant = 0; variant < 3; ++variant) {
        LibraryModel model;
        initialize(model);
        prove(model);
        auto saturated = proved_snapshot();
        saturated.publication_revision = 14;
        if (variant == 0) saturated.recovery_count = kMax;
        if (variant == 1) saturated.rejected_commands = kMax;
        if (variant == 2) saturated.discarded_commands = kMax;
        request_matches_view(model, fresh(saturated), 10, LibraryOutcome::Exhausted, kCounters);
        basis(model, LibraryControlBasisPhase::Proved, 1, 7, false);
        REQUIRE(!model.view().mutations_exhausted);
        REQUIRE(!model.view().operation);
        repeated_views(model);
    }
}

void first_failure_order_is_identical_for_projection_and_request() {
    {
        LibraryModelLimits limits;
        limits.desired_revisions = 0;
        LibraryModel model(limits);
        REQUIRE(!model.note_control_intent(intended_controls(), unread()));
        // Exhaustion precedes the initial stale catalog, empty draft and read.
        request_matches_view(model, unread(), 0, LibraryOutcome::Exhausted, kTracking);
    }
    {
        LibraryModel model;
        // Catalog precedes the invalid draft, failed read and absent controls.
        request_matches_view(model, unread(), 0, LibraryOutcome::CatalogUnavailable, kCatalog);
        const auto scan = model.request_refresh();
        REQUIRE(scan);
        auto failed = empty_catalog();
        failed.generation = scan->generation;
        failed.status = LibraryCatalogStatus::DirectoryUnavailable;
        failed.reason = "Literal failed scan";
        REQUIRE(!model.replace_catalog(failed));
        request_matches_view(model, unread(), 1, LibraryOutcome::CatalogUnavailable, kCatalog);
    }
    {
        LibraryModel model;
        auto full = chorale_catalog();
        full.invalid_name_count = 127;
        full.candidate_count = 128;
        full.directory_items = 128;
        REQUIRE(publish(model, full) == 1);
        REQUIRE(model.set_name("CON"));
        request_matches_view(model, unread(), 0, LibraryOutcome::InvalidInput, kName);
        REQUIRE(model.set_name("cHoRaLe"));
        // Capacity wins over the simultaneously colliding name and failed read.
        request_matches_view(model, unread(), 1, LibraryOutcome::CatalogUnavailable, kCapacity);
        REQUIRE(publish(model, chorale_catalog()) == 2);
        request_matches_view(model, unread(), 2, LibraryOutcome::InvalidInput, kCollision);
        REQUIRE(model.set_name("Available name"));
        request_matches_view(model, unread(), 3, LibraryOutcome::SnapshotUnavailable, kFresh);
        SessionSnapshot unprepared;
        unprepared.recovery_count = kMax;
        request_matches_view(model, fresh(unprepared, false), 4, LibraryOutcome::NoAudio, kPrepared);
    }
    {
        LibraryModelLimits limits;
        limits.operation_ids = 0;
        LibraryModel model(limits);
        initialize(model);
        auto saturated = starting_snapshot();
        saturated.publication_revision = 12;
        saturated.recovery_count = kMax;
        request_matches_view(model, fresh(saturated), 1, LibraryOutcome::Exhausted, kCounters);
        REQUIRE(!model.view().mutations_exhausted);
        basis(model, LibraryControlBasisPhase::None, 0, 0, false);
    }
    {
        LibraryModelLimits limits;
        limits.operation_ids = 0;
        LibraryModel model(limits);
        initialize(model);
        request_matches_view(model, fresh(starting_snapshot()), 1,
            LibraryOutcome::NoAcknowledgedControls, kBasis);
        REQUIRE(!model.view().mutations_exhausted);
        (void)submit_intention(model);
        availability(model, LibraryOutcome::Exhausted, kIds);
        REQUIRE(!model.view().mutations_exhausted);
        request_matches_view(model, fresh(starting_snapshot()), 2, LibraryOutcome::Exhausted, kIds);
        REQUIRE(model.view().mutations_exhausted);
    }
}

void authorized_saving_remains_busy_even_with_all_later_refusals() {
    LibraryModelLimits limits;
    limits.desired_revisions = 1;
    LibraryModel model(limits);
    initialize(model);
    prove(model);
    request_matches_view(model, fresh(proved_snapshot()), 10, LibraryOutcome::Accepted, kProved);
    const auto effect = model.take_save_intent(fresh(proved_snapshot()), 11);
    REQUIRE(effect);
    REQUIRE(model.authorize_save(effect->operation_id, fresh(proved_snapshot()), 12).permitted);
    REQUIRE(!model.note_control_intent(intended_controls(), fresh(proved_snapshot())));
    REQUIRE(model.view().mutations_exhausted);
    REQUIRE(model.request_refresh());
    REQUIRE(model.set_name(""));
    model.audio_lifecycle_changed(LibraryAudioTransition::Prepare);
    request_matches_view(model, unread(false), 13, LibraryOutcome::Busy, kBusy);
    REQUIRE(model.view().catalog_stale);
    REQUIRE(!model.view().observation_fresh);
    REQUIRE(operation(model).phase == LibraryOperationPhase::Saving);
    repeated_views(model);
    REQUIRE(model.complete_save(effect->operation_id, committed_new_registration()) == LibraryOutcome::Saved);
    terminal(model, LibraryOutcome::Saved);
    availability(model, LibraryOutcome::Exhausted, kTracking);
}

void final_names_and_scope_are_taken_from_owned_form_state() {
    LibraryModel model;
    initialize(model);
    prove(model);
    for (const auto name : {"", " ", "CON", "aux", "COM9", "Lpt1", " Leading", "Trailing "}) {
        REQUIRE(model.set_name(name));
        request_matches_view(model, fresh(proved_snapshot()), 10, LibraryOutcome::InvalidInput, kName);
        REQUIRE(!model.view().operation);
    }
    const std::string longest(48, 'Q');
    REQUIRE(model.set_name(longest));
    REQUIRE(model.set_save_scope(RegistrationScope::Performance));
    REQUIRE(!model.set_save_scope(static_cast<RegistrationScope>(255)));
    REQUIRE(!model.set_name("Bad/name"));
    REQUIRE(!model.set_name(std::string(49, 'Q')));
    REQUIRE(model.view().action_outcome == LibraryOutcome::InvalidInput);
    REQUIRE(model.view().name_draft == longest);
    REQUIRE(model.view().save_scope == RegistrationScope::Performance);
    availability(model, LibraryOutcome::Accepted, kProved);
    request_matches_view(model, fresh(proved_snapshot()), 11, LibraryOutcome::Accepted, kProved);
    REQUIRE(operation(model).operation_id == 1);
    REQUIRE(operation(model).target_name == longest);
    REQUIRE(operation(model).target_scope == RegistrationScope::Performance);
}

void stale_complete_catalog_stays_unavailable_until_a_new_complete_result() {
    LibraryModel model;
    initialize(model, chorale_catalog());
    prove(model);
    availability(model, LibraryOutcome::Accepted, kProved);
    const auto refresh = model.request_refresh();
    REQUIRE(refresh && refresh->generation == 2);
    availability(model, LibraryOutcome::CatalogUnavailable, kCatalog);
    auto failed = empty_catalog();
    failed.generation = 2;
    failed.status = LibraryCatalogStatus::DirectoryUnavailable;
    failed.reason = std::string(400, 'R');
    REQUIRE(!model.replace_catalog(failed));
    const auto retained = model.view();
    REQUIRE(retained.catalog_stale);
    REQUIRE(retained.catalog.status == LibraryCatalogStatus::Ready);
    REQUIRE(retained.catalog.generation == 1);
    REQUIRE(retained.catalog.entries.size() == 1);
    REQUIRE(retained.catalog.entries[0].key == "Chorale.b3registration");
    REQUIRE(retained.last_scan_reason.size() == 256);
    REQUIRE(retained.action_reason.size() == 256);
    repeated_views(model);
    request_matches_view(model, fresh(proved_snapshot()), 10,
        LibraryOutcome::CatalogUnavailable, kCatalog);
    REQUIRE(publish(model, empty_catalog()) == 3);
    availability(model, LibraryOutcome::Accepted, kProved);
    REQUIRE(retained.catalog_stale && retained.catalog.entries.size() == 1);
}

void folded_collisions_include_disabled_and_ambiguous_rows_only_in_same_scope() {
    for (unsigned variant = 0; variant < 3; ++variant) {
        LibraryModel model;
        auto catalog = chorale_catalog();
        if (variant == 1) {
            catalog.entries[0].status = LibraryEntryStatus::InvalidPayload;
            catalog.entries[0].controls.reset();
            catalog.entries[0].reason = "Literal unreadable payload";
            catalog.invalid_entry_count = 1;
        }
        if (variant == 2) {
            catalog.entries[0].status = LibraryEntryStatus::Ambiguous;
            catalog.entries[0].controls.reset();
            auto lower = catalog.entries[0];
            lower.key = "chorale.b3registration";
            lower.name = "chorale";
            catalog.entries.push_back(lower);
            catalog.candidate_count = 2;
            catalog.directory_items = 2;
            catalog.ambiguous_entry_count = 2;
        }
        initialize(model, catalog);
        prove(model);
        REQUIRE(model.set_name("cHoRaLe"));
        request_matches_view(model, fresh(proved_snapshot()), 10, LibraryOutcome::InvalidInput, kCollision);
        REQUIRE(model.set_save_scope(RegistrationScope::Performance));
        request_matches_view(model, fresh(proved_snapshot()), 11, LibraryOutcome::Accepted, kProved);
        REQUIRE(operation(model).operation_id == 1);
        REQUIRE(operation(model).target_key == "cHoRaLe.b3performance");
    }
}

void capacity_boundaries_and_missing_directory_follow_the_catalog_contract() {
    struct Case {
        std::size_t candidates;
        std::size_t directory_items;
        LibraryCatalogStatus status;
        LibraryOutcome expected;
    };
    const std::array cases{
        Case{127, 127, LibraryCatalogStatus::Empty, LibraryOutcome::Accepted},
        Case{128, 128, LibraryCatalogStatus::Empty, LibraryOutcome::CatalogUnavailable},
        Case{0, 511, LibraryCatalogStatus::Empty, LibraryOutcome::Accepted},
        Case{0, 512, LibraryCatalogStatus::Empty, LibraryOutcome::CatalogUnavailable},
        Case{0, 0, LibraryCatalogStatus::MissingDirectory, LibraryOutcome::Accepted}
    };
    for (const auto& test : cases) {
        LibraryModel model;
        auto catalog = empty_catalog();
        catalog.status = test.status;
        catalog.candidate_count = test.candidates;
        catalog.invalid_name_count = test.candidates;
        catalog.directory_items = test.directory_items;
        initialize(model, catalog);
        prove(model);
        request_matches_view(model, fresh(proved_snapshot()), 10, test.expected,
            test.expected == LibraryOutcome::Accepted ? kProved : kCapacity);
    }
}

void repeated_views_are_owned_copies_and_consume_no_public_id_budget() {
    LibraryModelLimits limits;
    limits.operation_ids = 2;
    limits.desired_revisions = 2;
    limits.submission_failure_revisions = 1;
    limits.catalog_generations = 3;
    LibraryModel model(limits);
    initialize(model, chorale_catalog());
    REQUIRE(model.select("Chorale.b3registration"));
    // Use identical desired expression so the literal Registration fixture
    // remains the expected complete copy without any production merge helper.
    const auto recall = model.request_recall(chorale_entry(), intended_controls(), fresh(starting_snapshot()), 10);
    REQUIRE(recall.outcome == LibraryOutcome::Accepted && recall.recall);
    REQUIRE(recall.recall->operation_id == 1);
    REQUIRE(recall.recall->control_intent.desired_revision == 1);
    REQUIRE(operation(model).phase == LibraryOperationPhase::AwaitingSubmission);
    request_matches_view(model, fresh(starting_snapshot()), 10, LibraryOutcome::Busy, kBusy);
    repeated_views(model);
    REQUIRE(model.submitted({SessionStatus::Ok, 7}, recall.recall->control_intent) == LibraryOutcome::Accepted);
    REQUIRE(operation(model).phase == LibraryOperationPhase::AwaitingAcknowledgment);
    availability(model, LibraryOutcome::Busy, kBusy);
    model.observe(fresh(proved_snapshot()), 11);
    terminal(model, LibraryOutcome::Applied);
    const auto original = model.view();
    REQUIRE(original.selected_preview && original.current_reference && original.operation);
    REQUIRE(original.action_outcome == LibraryOutcome::Accepted);
    REQUIRE(original.action_reason == "Session command accepted; application is not yet established");
    availability(model, LibraryOutcome::Accepted, kProved);
    repeated_views(model);

    auto changed_copy = original;
    changed_copy.catalog.entries[0].name = "External row";
    changed_copy.catalog.entries[0].controls->expression = 0.0;
    changed_copy.catalog.reason = "External catalog";
    changed_copy.catalog.generation = 90;
    changed_copy.selected_key = "External.b3registration";
    changed_copy.selected_preview->controls->pedal_drawbars[0] = 0;
    changed_copy.name_draft = "External draft";
    changed_copy.save_scope = RegistrationScope::Performance;
    changed_copy.current_reference->name = "External reference";
    changed_copy.operation->reason = "External receipt";
    changed_copy.control_basis = {LibraryControlBasisPhase::Invalid, 99, 99};
    changed_copy.save_new_availability = {false, LibraryOutcome::Rejected, "External availability"};
    same_view(original, model.view());

    REQUIRE(publish(model, chorale_catalog()) == 2);
    const auto next = model.note_control_intent(intended_controls(), fresh(proved_snapshot()));
    REQUIRE(next && next->desired_revision == 2);
    REQUIRE(model.submitted({SessionStatus::Ok, 8}, next) == LibraryOutcome::Accepted);
    auto second = proved_snapshot();
    second.publication_revision = 14;
    second.resolved_sequence = 8;
    second.last_applied_sequence = 8;
    model.observe(fresh(second), 12);
    request_matches_view(model, fresh(second), 100, LibraryOutcome::Accepted, kProved);
    REQUIRE(operation(model).operation_id == 2);
    repeated_views(model);
    const auto effect = model.take_save_intent(fresh(second), 101);
    REQUIRE(effect && effect->operation_id == 2);
    repeated_views(model);
    REQUIRE(model.authorize_save(2, fresh(second), 102).permitted);
    // Any view-induced failure-counter drift would reject the captured guard.
    REQUIRE(model.submitted({SessionStatus::QueueFull, 0}) == LibraryOutcome::Rejected);
    REQUIRE(!model.view().mutations_exhausted);
    REQUIRE(original.control_basis.desired_revision == 1);
    REQUIRE(original.catalog.generation == 1);
    REQUIRE(original.operation->outcome == LibraryOutcome::Applied);
}

void views_do_not_advance_time_or_resurrect_a_timed_out_receipt() {
    LibraryModel model;
    initialize(model);
    (void)submit_intention(model);
    request_matches_view(model, fresh(starting_snapshot()), 100, LibraryOutcome::Accepted, kAwaiting);
    repeated_views(model);
    model.observe(unread(), 2099);
    REQUIRE(operation(model).phase == LibraryOperationPhase::AwaitingAcknowledgment);
    repeated_views(model);
    model.observe(unread(), 2100);
    terminal(model, LibraryOutcome::Unconfirmed);
    basis(model, LibraryControlBasisPhase::AwaitingAcknowledgment, 1, 7, true);
    availability(model, LibraryOutcome::SnapshotUnavailable, kFresh);
    const auto expired = operation(model);
    repeated_views(model);
    model.observe(fresh(proved_snapshot()), 2101);
    basis(model, LibraryControlBasisPhase::Proved, 1, 7, false);
    same_operation(expired, operation(model));
    availability(model, LibraryOutcome::Accepted, kProved);
    request_matches_view(model, fresh(proved_snapshot()), 2102, LibraryOutcome::Accepted, kProved);
    REQUIRE(operation(model).operation_id == 2);
}

void later_proof_does_not_reopen_cancelled_rejected_or_superseded_receipts() {
    const std::array outcomes{
        LibraryOutcome::Cancelled, LibraryOutcome::Rejected, LibraryOutcome::Superseded
    };
    for (const auto expected : outcomes) {
        LibraryModel model;
        initialize(model);
        (void)submit_intention(model);
        request_matches_view(model, fresh(starting_snapshot()), 100, LibraryOutcome::Accepted, kAwaiting);
        if (expected == LibraryOutcome::Cancelled) {
            model.audio_lifecycle_changed(LibraryAudioTransition::Stop);
            model.audio_lifecycle_changed(LibraryAudioTransition::Start);
        }
        if (expected == LibraryOutcome::Rejected) {
            REQUIRE(model.submitted({SessionStatus::QueueFull, 0}) == LibraryOutcome::Rejected);
        }
        const auto newer = model.note_control_intent(intended_controls(), fresh(starting_snapshot()));
        REQUIRE(newer && newer->desired_revision == 2);
        terminal(model, expected);
        const auto ended = operation(model);
        REQUIRE(model.submitted({SessionStatus::Ok, 8}, newer) == LibraryOutcome::Accepted);
        auto later = proved_snapshot();
        later.publication_revision = 14;
        later.resolved_sequence = 8;
        later.last_applied_sequence = 8;
        model.observe(fresh(later), 101);
        basis(model, LibraryControlBasisPhase::Proved, 2, 8, false);
        same_operation(ended, operation(model));
        availability(model, LibraryOutcome::Accepted, kProved);
        repeated_views(model);
    }
}

void operation_id_projection_does_not_latch_exhaustion_before_a_real_request() {
    LibraryModelLimits limits;
    limits.operation_ids = 0;
    LibraryModel model(limits);
    initialize(model);
    (void)submit_intention(model);
    availability(model, LibraryOutcome::Exhausted, kIds);
    const auto untouched = model.view();
    REQUIRE(!untouched.mutations_exhausted && !untouched.operation);
    REQUIRE(untouched.action_outcome == LibraryOutcome::Accepted);
    repeated_views(model);
    // A view must leave ordinary intention tracking usable at this boundary.
    const auto next = model.note_control_intent(intended_controls(), fresh(starting_snapshot()));
    REQUIRE(next && next->desired_revision == 2);
    REQUIRE(model.submitted({SessionStatus::Ok, 8}, next) == LibraryOutcome::Accepted);
    basis(model, LibraryControlBasisPhase::AwaitingAcknowledgment, 2, 8, true);
    availability(model, LibraryOutcome::Exhausted, kIds);
    repeated_views(model);
    REQUIRE(!model.view().mutations_exhausted);
    request_matches_view(model, fresh(starting_snapshot()), 10, LibraryOutcome::Exhausted, kIds);
    REQUIRE(model.view().mutations_exhausted);
    REQUIRE(model.view().action_reason == kIds);
    REQUIRE(!model.view().operation);
    basis(model, LibraryControlBasisPhase::Invalid, 2, 8, false);
    availability(model, LibraryOutcome::Exhausted, kTracking);
    REQUIRE(!model.note_control_intent(intended_controls(), fresh(starting_snapshot())));
    REQUIRE(!untouched.mutations_exhausted);
    REQUIRE(untouched.control_basis.desired_revision == 1);
}

void last_operation_id_is_usable_and_later_exhaustion_keeps_terminal_receipt() {
    LibraryModelLimits limits;
    limits.operation_ids = 1;
    LibraryModel model(limits);
    initialize(model);
    prove(model);
    repeated_views(model);
    request_matches_view(model, fresh(proved_snapshot()), 10, LibraryOutcome::Accepted, kProved);
    REQUIRE(operation(model).operation_id == 1);
    availability(model, LibraryOutcome::Busy, kBusy);
    REQUIRE(!model.view().mutations_exhausted);
    const auto effect = model.take_save_intent(fresh(proved_snapshot()), 11);
    REQUIRE(effect && effect->operation_id == 1);
    LibrarySaveResult failed;
    failed.status = LibrarySaveStatus::WriteFailed;
    failed.reason = "Literal failed write before publication";
    REQUIRE(model.complete_save(1, failed) == LibraryOutcome::SaveFailed);
    const auto ended = operation(model);
    availability(model, LibraryOutcome::Exhausted, kIds);
    repeated_views(model);
    REQUIRE(!model.view().mutations_exhausted);
    request_matches_view(model, fresh(proved_snapshot()), 12, LibraryOutcome::Exhausted, kIds);
    REQUIRE(model.view().mutations_exhausted);
    same_operation(ended, operation(model));
    basis(model, LibraryControlBasisPhase::Proved, 1, 7, false);
    availability(model, LibraryOutcome::Exhausted, kTracking);
}

void other_last_issuable_counters_do_not_preempt_save_admission() {
    LibraryModelLimits limits;
    limits.desired_revisions = 1;
    limits.submission_failure_revisions = 1;
    limits.catalog_generations = 1;
    LibraryModel model(limits);
    initialize(model);
    REQUIRE(model.submitted({SessionStatus::InvalidCommand, 0}) == LibraryOutcome::Rejected);
    prove(model);
    REQUIRE(model.view().catalog.generation == 1);
    REQUIRE(!model.view().mutations_exhausted);
    basis(model, LibraryControlBasisPhase::Proved, 1, 7, false);
    availability(model, LibraryOutcome::Accepted, kProved);
    repeated_views(model);
    request_matches_view(model, fresh(proved_snapshot()), 10, LibraryOutcome::Accepted, kProved);
    REQUIRE(operation(model).operation_id == 1);
    REQUIRE(!model.view().mutations_exhausted);
    // Only actual effect acquisition needs another catalog generation.
    REQUIRE(!model.take_save_intent(fresh(proved_snapshot()), 11));
    REQUIRE(model.view().mutations_exhausted);
    terminal(model, LibraryOutcome::Exhausted);
    REQUIRE(operation(model).reason == "Catalog generations are exhausted");
    REQUIRE(model.view().catalog.generation == 1);
    availability(model, LibraryOutcome::Exhausted, kTracking);
    REQUIRE(!model.authorize_save(1, fresh(proved_snapshot()), 12).permitted);

    LibraryModelLimits no_failures;
    no_failures.submission_failure_revisions = 0;
    LibraryModel clean(no_failures);
    initialize(clean);
    prove(clean);
    request_matches_view(clean, fresh(proved_snapshot()), 10, LibraryOutcome::Accepted, kProved);
    REQUIRE(!clean.view().mutations_exhausted);
}

void activation_uses_its_own_time_and_observation_after_an_accepted_projection() {
    LibraryModel model;
    initialize(model);
    prove(model);
    model.observe(fresh(proved_snapshot()), 100);
    availability(model, LibraryOutcome::Accepted, kProved);
    repeated_views(model);
    const auto regressed = model.request_save_new(fresh(proved_snapshot()), 99);
    REQUIRE(regressed.outcome == LibraryOutcome::InvalidInput);
    REQUIRE(regressed.reason == "Save time regressed or its deadline would overflow");
    REQUIRE(!model.view().observation_fresh);
    REQUIRE(!model.view().operation);
    model.observe(fresh(proved_snapshot()), 100);
    availability(model, LibraryOutcome::Accepted, kProved);
    const auto overflow = model.request_save_new(fresh(proved_snapshot()), kMax - 1999);
    REQUIRE(overflow.outcome == LibraryOutcome::InvalidInput);
    REQUIRE(!model.view().operation);
    model.observe(fresh(proved_snapshot()), 101);
    availability(model, LibraryOutcome::Accepted, kProved);
    const auto failed_read = model.request_save_new(unread(), 102);
    REQUIRE(failed_read.outcome == LibraryOutcome::SnapshotUnavailable);
    REQUIRE(!model.view().operation);
    model.observe(fresh(proved_snapshot()), 103);
    availability(model, LibraryOutcome::Accepted, kProved);
    auto different = proved_snapshot();
    different.publication_revision = 14;
    different.controls.expression = 0.5;
    const auto changed = model.request_save_new(fresh(different), 104);
    REQUIRE(changed.outcome == LibraryOutcome::NoAcknowledgedControls);
    basis(model, LibraryControlBasisPhase::Invalid, 1, 7, false);
    REQUIRE(!model.view().operation);
}

} // namespace

int main() {
    using Test = std::pair<std::string_view, void (*)()>;
    const std::array tests{
        Test{"constructor and unrelated posts have no basis", constructor_defaults_and_unrelated_posts_have_no_basis},
        Test{"all basis phases and equal intentions", all_basis_phases_and_equal_value_identities},
        Test{"missing original observation cannot be repaired", absent_original_read_is_not_repaired_by_later_publication},
        Test{"Awaiting Save and Busy through result", awaiting_save_is_advisory_and_busy_through_synchronous_result},
        Test{"stopped proved controls and fresh authorization", stopped_proved_copy_requires_freshness_but_not_dispatch},
        Test{"staged and pre-Start identities", stopped_staging_and_prestart_ack_need_a_new_identity},
        Test{"failed stale and malformed current observations", failed_stale_and_malformed_reads_preserve_basis_but_remove_availability},
        Test{"resolved and applied coverage cannot be inferred from values", matching_values_without_resolved_and_applied_coverage_do_not_prove},
        Test{"changed original guards invalidate waits", changed_guards_invalidate_waiting_basis_and_reject_existing_receipt},
        Test{"new Save after unrelated proved-copy failure", proved_basis_can_support_a_new_save_after_unrelated_failure},
        Test{"saturated Session counters", saturated_session_counters_are_advisory_exhaustion},
        Test{"first-failure refusal precedence", first_failure_order_is_identical_for_projection_and_request},
        Test{"authorized Saving retains Busy precedence", authorized_saving_remains_busy_even_with_all_later_refusals},
        Test{"final literal names and retained scope", final_names_and_scope_are_taken_from_owned_form_state},
        Test{"stale complete catalogs retain rows and require refresh", stale_complete_catalog_stays_unavailable_until_a_new_complete_result},
        Test{"disabled ambiguous and scope-specific collisions", folded_collisions_include_disabled_and_ambiguous_rows_only_in_same_scope},
        Test{"capacity boundaries and MissingDirectory", capacity_boundaries_and_missing_directory_follow_the_catalog_contract},
        Test{"owned views and unchanged ID budgets", repeated_views_are_owned_copies_and_consume_no_public_id_budget},
        Test{"view time purity and terminal timeout", views_do_not_advance_time_or_resurrect_a_timed_out_receipt},
        Test{"terminal receipts never reopen on later proof", later_proof_does_not_reopen_cancelled_rejected_or_superseded_receipts},
        Test{"ID exhaustion projection and real-request latch", operation_id_projection_does_not_latch_exhaustion_before_a_real_request},
        Test{"last operation ID and retained terminal receipt", last_operation_id_is_usable_and_later_exhaustion_keeps_terminal_receipt},
        Test{"other final counters and effect-only reservation", other_last_issuable_counters_do_not_preempt_save_admission},
        Test{"activation time and fresh observation remain authoritative", activation_uses_its_own_time_and_observation_after_an_accepted_projection}
    };
    std::size_t failures = 0;
    for (const auto& [name, test] : tests) {
        current_case = name;
        try {
            test();
        } catch (const std::exception& error) {
            ++failures;
            std::cerr << error.what() << '\n';
        }
    }
    std::cout << "Library availability: " << tests.size() << " groups, "
              << checks << " assertions, " << failures << " failed groups\n";
    return failures == 0 ? 0 : 1;
}
