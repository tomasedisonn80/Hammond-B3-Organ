#include "TestSupport.h"
#include "UiModel.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <tuple>
#include <variant>

namespace {
using namespace hammond;
using namespace hammond::standalone;

constexpr UiNote upper_c{UiTarget::Upper, 60};
constexpr UiNote lower_e{UiTarget::Lower, 64};
constexpr UiNote pedal_c{UiTarget::Pedals, 13};

constexpr UiControlId note_control(UiNote note) {
    if (note.target == UiTarget::Pedals) {
        return {UiControlKind::PedalKey, Manual::Upper, DrawbarBank::A,
            static_cast<std::uint8_t>(note.value - 1)};
    }
    return {UiControlKind::ManualKey,
        note.target == UiTarget::Upper ? Manual::Upper : Manual::Lower,
        DrawbarBank::A, static_cast<std::uint8_t>(note.value - 36)};
}

void no_actions(const UiActions& actions) {
    CHECK(actions.count == 0 && actions.span().empty());
}

const SessionCommand& command(const UiActions& actions, std::size_t index = 0) {
    CHECK(actions.count <= actions.items.size() && index < actions.count);
    CHECK(actions.span().size() == actions.count);
    CHECK(std::holds_alternative<SessionCommand>(actions.items[index]));
    return std::get<SessionCommand>(actions.items[index]);
}

const ControlSnapshot& one_snapshot(const UiActions& actions) {
    CHECK(actions.count == 1);
    CHECK(std::holds_alternative<ControlSnapshot>(command(actions)));
    return std::get<ControlSnapshot>(command(actions));
}

void note_event(const UiActions& actions, std::size_t index, bool down,
                UiNote note, std::int32_t owner) {
    CHECK(std::holds_alternative<PerformanceInputEvent>(command(actions, index)));
    const auto& input = std::get<PerformanceInputEvent>(command(actions, index));
    if (note.target == UiTarget::Pedals) {
        CHECK(std::holds_alternative<PedalNoteEvent>(input));
        const auto& event = std::get<PedalNoteEvent>(input);
        CHECK(event.kind == (down ? PedalNoteKind::On : PedalNoteKind::Off));
        CHECK(event.offset == 0 && event.bus == 0 && event.channel == 0);
        CHECK(event.pedal.value == note.value && event.note_id == owner);
        CHECK(event.velocity == (down ? 127 : 0));
    } else {
        CHECK(std::holds_alternative<HostNoteEvent>(input));
        const auto& event = std::get<HostNoteEvent>(input);
        CHECK(event.kind == (down ? HostNoteKind::On : HostNoteKind::Off));
        CHECK(event.offset == 0 && event.channel == 0);
        CHECK(event.bus == (note.target == UiTarget::Upper ? 0 : 1));
        CHECK(event.midi_note == note.value && event.note_id == owner);
        CHECK(event.velocity == (down ? 127 : 0));
    }
}

void one_note(const UiActions& actions, bool down, UiNote note, std::int32_t owner) {
    CHECK(actions.count == 1);
    note_event(actions, 0, down, note, owner);
}

void save_request(const UiActions& actions) {
    CHECK(actions.count == 1);
    CHECK(std::holds_alternative<UiAppRequest>(actions.items[0]));
    CHECK(std::get<UiAppRequest>(actions.items[0]) == UiAppRequest::SaveControls);
}

void same_view(const UiViewState& actual, const UiViewState& expected) {
    CHECK(std::tie(actual.controls, actual.edited_banks, actual.focus,
        actual.roving_manual_keys, actual.roving_pedal_key, actual.keyboard_target,
        actual.manual_base_midi, actual.pedal_octave, actual.controls_pending,
        actual.controls_dirty, actual.text_entry_active, actual.pointer_captured,
        actual.input_recovery, actual.last_submit_status, actual.workspace,
        actual.presentation, actual.workspace_focus) ==
        std::tie(expected.controls, expected.edited_banks, expected.focus,
        expected.roving_manual_keys, expected.roving_pedal_key, expected.keyboard_target,
        expected.manual_base_midi, expected.pedal_octave, expected.controls_pending,
        expected.controls_dirty, expected.text_entry_active, expected.pointer_captured,
        expected.input_recovery, expected.last_submit_status, expected.workspace,
        expected.presentation, expected.workspace_focus));
    const auto& a = actual.applied;
    const auto& b = expected.applied;
    CHECK(std::tie(a.controls, a.held_keys, a.held_pedals, a.frame_clock,
        a.sample_rate, a.peak, a.prepared, a.running, a.publication_revision,
        a.resolved_sequence, a.last_applied_sequence, a.recovery_count,
        a.queue_overflows, a.rejected_commands, a.discarded_commands,
        a.fault_flags, a.last_core_status) ==
        std::tie(b.controls, b.held_keys, b.held_pedals, b.frame_clock,
        b.sample_rate, b.peak, b.prepared, b.running, b.publication_revision,
        b.resolved_sequence, b.last_applied_sequence, b.recovery_count,
        b.queue_overflows, b.rejected_commands, b.discarded_commands,
        b.fault_flags, b.last_core_status));
}

UiPoint key_point(const UiModel& model, UiNote note) {
    const auto id = note_control(note);
    const auto& key = note.target == UiTarget::Pedals ?
        model.layout().pedal_keys[id.index] :
        model.layout().manual_keys[static_cast<std::size_t>(id.manual)][id.index];
    const auto& corners = key.hit.points;
    const float depth = key.accidental ? 0.5F : 0.9F;
    const float left = corners[0].x + depth * (corners[3].x - corners[0].x);
    const float right = corners[1].x + depth * (corners[2].x - corners[1].x);
    const UiPoint point{(left + right) * 0.5F,
        corners[0].y + depth * (corners[3].y - corners[0].y)};
    CHECK(ui_hit_test(model.layout(), point) == id);
    return point;
}

UiControlGeometry geometry(const UiModel& model, UiControlId id) {
    for (std::size_t index = 0; index < model.layout().control_count; ++index) {
        if (model.layout().controls[index].id == id) return model.layout().controls[index];
    }
    hammond_test::fail("requested control is visible", __FILE__, __LINE__);
}

void tap_without_actions(UiModel& model, UiKey key) {
    no_actions(model.key({key, true}));
    no_actions(model.key({key, false}));
}

// Exercise the public Session boundary as well as the emitted note identities.
// Zero-frame rendering resolves commands without advancing the source clock.
struct Rig {
    Session session;
    UiModel model;
    std::uint64_t last_sequence{0};

    Rig() {
        CHECK(session.prepare(load_test_profile(), {48000.0, 64, 17, 0}) == SessionStatus::Ok);
        CHECK(session.start() == SessionStatus::Ok);
        model.observe(snapshot());
    }

    SessionSnapshot snapshot() {
        SessionSnapshot value;
        CHECK(session.read_snapshot(value));
        return value;
    }

    void dispatch(const UiActions& actions) {
        for (std::size_t index = 0; index < actions.count; ++index) {
            const auto& item = command(actions, index);
            const auto result = session.post(item);
            CHECK(result.ok());
            last_sequence = result.sequence;
            no_actions(model.submitted(item, result));
        }
    }

    void flush() {
        CHECK(session.render(0, {}).ok());
        const auto state = snapshot();
        CHECK(state.fault_flags == 0 && state.recovery_count == 0);
        CHECK(state.rejected_commands == 0 && state.discarded_commands == 0);
        model.observe(state);
    }

    void holds(std::initializer_list<UiNote> notes) const {
        std::array<std::array<bool, kManualKeyCount>, kManualCount> manuals{};
        std::array<bool, kPedalCount> pedals{};
        for (const auto note : notes) {
            if (note.target == UiTarget::Pedals) {
                pedals[static_cast<std::size_t>(note.value - 1)] = true;
            } else {
                manuals[note.target == UiTarget::Upper ? 0U : 1U]
                    [static_cast<std::size_t>(note.value - 36)] = true;
            }
        }
        CHECK(model.view().applied.held_keys == manuals);
        CHECK(model.view().applied.held_pedals == pedals);
    }
};

void start_common_owners(Rig& rig) {
    const auto keyboard = rig.model.key({UiKey::A, true});
    one_note(keyboard, true, upper_c, 1);
    rig.dispatch(keyboard);
    CHECK(rig.model.restore_focus(note_control(lower_e)));
    const auto audition = rig.model.key({UiKey::Space, true});
    one_note(audition, true, lower_e, 101);
    rig.dispatch(audition);
    const auto pointer = rig.model.pointer({UiPointerKind::Down, key_point(rig.model, pedal_c)});
    one_note(pointer, true, pedal_c, 100);
    rig.dispatch(pointer);
    rig.flush();
    rig.holds({upper_c, lower_e, pedal_c});
}

void release_common_owners(Rig& rig) {
    const auto keyboard = rig.model.key({UiKey::A, false, true, true, true, true, true});
    one_note(keyboard, false, upper_c, 1);
    rig.dispatch(keyboard);
    const auto audition = rig.model.key({UiKey::Space, false, true, true, true, true, true});
    one_note(audition, false, lower_e, 101);
    rig.dispatch(audition);
    const auto pointer = rig.model.pointer({UiPointerKind::Up, {-100.0F, -100.0F}});
    one_note(pointer, false, pedal_c, 100);
    rig.dispatch(pointer);
    rig.flush();
    rig.holds({});
}

void original_releases_before_and_after_close() {
    struct Owners { UiKey target; UiNote keyboard; UiNote audition; UiNote pointer; };
    constexpr std::array<Owners, 3> cases{{
        {UiKey::F1, upper_c, lower_e, pedal_c},
        {UiKey::F2, {UiTarget::Lower, 60}, pedal_c, {UiTarget::Upper, 67}},
        {UiKey::F3, {UiTarget::Pedals, 1}, {UiTarget::Upper, 72}, {UiTarget::Lower, 67}}
    }};
    for (const auto& owners : cases) {
        for (const bool release_after_close : {false, true}) {
            Rig rig;
            tap_without_actions(rig.model, owners.target);
            const auto keyboard = rig.model.key({UiKey::A, true});
            one_note(keyboard, true, owners.keyboard, 1);
            rig.dispatch(keyboard);
            CHECK(rig.model.restore_focus(note_control(owners.audition)));
            const auto audition = rig.model.key({UiKey::Space, true});
            one_note(audition, true, owners.audition, 101);
            rig.dispatch(audition);
            const auto pointer = rig.model.pointer({UiPointerKind::Down,
                key_point(rig.model, owners.pointer)});
            one_note(pointer, true, owners.pointer, 100);
            rig.dispatch(pointer);
            tap_without_actions(rig.model, owners.target == UiKey::F1 ? UiKey::F3 : UiKey::F1);
            tap_without_actions(rig.model, UiKey::RightBracket);
            rig.flush();
            rig.holds({owners.keyboard, owners.audition, owners.pointer});

            const auto before = rig.model.view();
            rig.model.set_browser_input_active(true);
            rig.model.set_browser_input_active(true);
            same_view(rig.model.view(), before);
            CHECK(!rig.model.close_parameter_gesture());
            CHECK(rig.model.view().pointer_captured);
            for (const auto key : {UiKey::A, UiKey::Space}) {
                no_actions(rig.model.key({key, true, true}));
                no_actions(rig.model.key({key, true}));
            }
            rig.model.set_text_entry_active(true);
            CHECK(rig.model.restore_focus(note_control({UiTarget::Upper, 96})));
            CHECK(rig.model.resize(960.0F, 700.0F));
            CHECK(rig.model.set_presentation(UiPresentation::Flat));
            CHECK(rig.model.set_workspace(UiWorkspace::Service));
            if (release_after_close) rig.model.set_browser_input_active(false);
            no_actions(rig.model.key({UiKey::A, true, true}));
            no_actions(rig.model.key({UiKey::Space, true}));
            no_actions(rig.model.pointer({UiPointerKind::Move, {-100.0F, -100.0F}}));
            CHECK(rig.model.view().controls == before.controls);

            const auto keyboard_up = rig.model.key({UiKey::A, false, true, true, true, true, true});
            one_note(keyboard_up, false, owners.keyboard, 1);
            rig.dispatch(keyboard_up);
            rig.flush();
            rig.holds({owners.audition, owners.pointer});
            const auto space_up = rig.model.key({UiKey::Space, false, true, true, true, true, true});
            one_note(space_up, false, owners.audition, 101);
            rig.dispatch(space_up);
            rig.flush();
            rig.holds({owners.pointer});
            const auto pointer_up = rig.model.pointer({UiPointerKind::Up, {100.0F, 100.0F}});
            one_note(pointer_up, false, owners.pointer, 100);
            rig.dispatch(pointer_up);
            rig.flush();
            rig.holds({});
            CHECK(!rig.model.view().pointer_captured);
            no_actions(rig.model.key({UiKey::A, false}));
            no_actions(rig.model.key({UiKey::Space, false}));
            no_actions(rig.model.pointer({UiPointerKind::Up, {}}));
            CHECK(!rig.model.close_parameter_gesture());

            rig.model.set_browser_input_active(false);
            rig.model.set_text_entry_active(false);
            CHECK(rig.model.set_workspace(UiWorkspace::Play));
            const UiNote next = owners.target == UiKey::F1 ? pedal_c : UiNote{UiTarget::Upper, 72};
            one_note(rig.model.key({UiKey::A, true}), true, next, 1);
            one_note(rig.model.key({UiKey::A, false}), false, next, 1);
        }
    }
}

void same_pitch_owners_release_independently() {
    std::array<unsigned, 3> order{0, 1, 2};
    do {
        Rig rig;
        rig.dispatch(rig.model.key({UiKey::A, true}));
        CHECK(rig.model.restore_focus(note_control(upper_c)));
        rig.dispatch(rig.model.key({UiKey::Space, true}));
        rig.dispatch(rig.model.pointer({UiPointerKind::Down, key_point(rig.model, upper_c)}));
        rig.flush();
        rig.holds({upper_c});
        rig.model.set_browser_input_active(true);
        CHECK(!rig.model.close_parameter_gesture());
        for (std::size_t index = 0; index < order.size(); ++index) {
            if (index == 1) rig.model.set_browser_input_active(false);
            const auto released = order[index] == 0 ? rig.model.key({UiKey::A, false}) :
                order[index] == 1 ? rig.model.key({UiKey::Space, false}) :
                rig.model.pointer({UiPointerKind::Up, {-100.0F, -100.0F}});
            const std::int32_t owner = order[index] == 0 ? 1 : order[index] == 1 ? 101 : 100;
            one_note(released, false, upper_c, owner);
            rig.dispatch(released);
            rig.flush();
            if (index + 1 < order.size()) rig.holds({upper_c});
            else rig.holds({});
        }
        CHECK(!rig.model.view().pointer_captured);
    } while (std::next_permutation(order.begin(), order.end()));
}

void modal_escape_and_explicit_release_scopes() {
    Rig rig;
    start_common_owners(rig);
    CHECK(rig.session.post(PerformanceInputEvent{
        HostNoteEvent{0, HostNoteKind::On, 0, 2, 72, 127, 700}}).ok());
    CHECK(rig.session.post(PerformanceInputEvent{
        PedalNoteEvent{0, PedalNoteKind::On, 0, 3, PedalId{25}, 127, 701}}).ok());
    rig.flush();
    CHECK(rig.model.restore_focus({UiControlKind::Panic}));
    const auto before = rig.model.view();
    rig.model.set_browser_input_active(true);
    no_actions(rig.model.key({UiKey::Escape, true}));
    no_actions(rig.model.key({UiKey::Escape, true, true}));
    no_actions(rig.model.key({UiKey::Enter, true}));
    no_actions(rig.model.activate({UiControlKind::Panic}));
    same_view(rig.model.view(), before);
    rig.flush();
    rig.holds({upper_c, lower_e, pedal_c, {UiTarget::Upper, 72}, {UiTarget::Pedals, 25}});
    CHECK(rig.model.view().applied.last_applied_sequence == before.applied.last_applied_sequence);

    rig.model.set_browser_input_active(false);
    no_actions(rig.model.key({UiKey::Escape, true}));
    no_actions(rig.model.key({UiKey::Escape, true, true}));
    no_actions(rig.model.key({UiKey::Enter, true, true}));
    no_actions(rig.model.key({UiKey::Escape, false}));
    const auto release = rig.model.key({UiKey::Escape, true});
    CHECK(release.count == 1 && std::holds_alternative<ReleaseUiNotes>(command(release)));
    rig.dispatch(release);
    rig.flush();
    rig.holds({{UiTarget::Upper, 72}, {UiTarget::Pedals, 25}});
    no_actions(rig.model.key({UiKey::A, false}));
    no_actions(rig.model.key({UiKey::Space, false}));
    no_actions(rig.model.pointer({UiPointerKind::Up, {}}));
    no_actions(rig.model.key({UiKey::Enter, false}));

    // The explicit application panic API remains available. Only it retires
    // the independent external owners in this sequence.
    rig.model.set_browser_input_active(true);
    const auto panic = rig.model.panic();
    CHECK(panic.count == 1 && std::holds_alternative<Panic>(command(panic)));
    rig.dispatch(panic);
    rig.flush();
    rig.holds({});
}

void modal_keyboard_downs_need_real_up() {
    struct InputCase { UiKey key; UiControlId focus; };
    constexpr UiControlId drawbar{UiControlKind::ManualDrawbar, Manual::Upper, DrawbarBank::B, 2};
    const std::array<InputCase, 10> cases{{
        {UiKey::A, note_control(lower_e)}, {UiKey::Space, note_control(lower_e)},
        {UiKey::Enter, {UiControlKind::SaveControls}}, {UiKey::Up, drawbar},
        {UiKey::Tab, note_control(lower_e)}, {UiKey::F2, note_control(lower_e)},
        {UiKey::RightBracket, note_control(lower_e)}, {UiKey::F5, note_control(lower_e)},
        {UiKey::F7, note_control(lower_e)}, {UiKey::Escape, note_control(lower_e)}
    }};
    for (const auto& entry : cases) {
        UiModel model;
        CHECK(model.restore_focus(entry.focus));
        const auto before = model.view();
        model.set_browser_input_active(true);
        no_actions(model.key({entry.key, true}));
        no_actions(model.key({entry.key, true, true}));
        no_actions(model.key({entry.key, true}));
        same_view(model.view(), before);
        model.set_browser_input_active(false);
        no_actions(model.key({entry.key, true, true}));
        no_actions(model.key({entry.key, true}));
        same_view(model.view(), before);
        no_actions(model.key({entry.key, false}));

        const auto fresh = model.key({entry.key, true});
        switch (entry.key) {
        case UiKey::A: one_note(fresh, true, upper_c, 1); break;
        case UiKey::Space: one_note(fresh, true, lower_e, 101); break;
        case UiKey::Enter: save_request(fresh); break;
        case UiKey::Up: CHECK(one_snapshot(fresh).drawbars[0][1][2] == 1); break;
        case UiKey::Tab: no_actions(fresh); CHECK(model.view().focus != before.focus); break;
        case UiKey::F2: no_actions(fresh); CHECK(model.view().keyboard_target == UiTarget::Lower); break;
        case UiKey::RightBracket: no_actions(fresh); CHECK(model.view().manual_base_midi == 72); break;
        case UiKey::F5: no_actions(fresh); CHECK(model.view().workspace == UiWorkspace::Rotary); break;
        case UiKey::F7: no_actions(fresh); CHECK(model.view().presentation == UiPresentation::Flat); break;
        case UiKey::Escape:
            CHECK(fresh.count == 1 && std::holds_alternative<ReleaseUiNotes>(command(fresh)));
            break;
        default: hammond_test::fail("covered keyboard case", __FILE__, __LINE__);
        }
        const auto up = model.key({entry.key, false});
        if (entry.key == UiKey::A) one_note(up, false, upper_c, 1);
        else if (entry.key == UiKey::Space) one_note(up, false, lower_e, 101);
        else no_actions(up);
    }
}

void preheld_parameter_request_and_presentation_keys() {
    for (const auto key : {UiKey::Up, UiKey::Enter, UiKey::F7}) {
        UiModel model;
        CHECK(model.restore_focus(key == UiKey::Up ?
            UiControlId{UiControlKind::ManualDrawbar, Manual::Upper, DrawbarBank::B, 2} :
            UiControlId{UiControlKind::SaveControls}));
        const auto first = model.key({key, true});
        if (key == UiKey::Up) CHECK(one_snapshot(first).drawbars[0][1][2] == 1);
        else if (key == UiKey::Enter) save_request(first);
        else { no_actions(first); CHECK(model.view().presentation == UiPresentation::Flat); }
        const auto before = model.view();
        model.set_browser_input_active(true);
        no_actions(model.key({key, true, true}));
        no_actions(model.key({key, true}));
        model.set_browser_input_active(false);
        no_actions(model.key({key, true, true}));
        no_actions(model.key({key, true}));
        same_view(model.view(), before);
        no_actions(model.key({key, false}));
        const auto fresh = model.key({key, true});
        if (key == UiKey::Up) CHECK(one_snapshot(fresh).drawbars[0][1][2] == 2);
        else if (key == UiKey::Enter) save_request(fresh);
        else { no_actions(fresh); CHECK(model.view().presentation == UiPresentation::Dimensional); }
        no_actions(model.key({key, false}));
    }
}

void pointer_glissando_waits_for_real_up() {
    for (const auto presentation : {UiPresentation::Dimensional, UiPresentation::Flat}) {
        Rig rig;
        CHECK(rig.model.set_presentation(presentation));
        rig.dispatch(rig.model.key({UiKey::A, true}));
        const auto original = rig.model.pointer({UiPointerKind::Down, key_point(rig.model, lower_e)});
        one_note(original, true, lower_e, 100);
        rig.dispatch(original);
        rig.flush();
        const UiNote other{UiTarget::Upper, 67};
        const auto other_point = key_point(rig.model, other);
        rig.model.set_browser_input_active(true);
        no_actions(rig.model.pointer({UiPointerKind::Move, other_point}));
        no_actions(rig.model.pointer({UiPointerKind::Move, {-100.0F, -100.0F}}));
        rig.model.set_browser_input_active(false);
        no_actions(rig.model.pointer({UiPointerKind::Move, other_point}));
        no_actions(rig.model.pointer({UiPointerKind::Move, {-100.0F, -100.0F}}));
        no_actions(rig.model.pointer({UiPointerKind::Down, other_point}));
        CHECK(rig.model.view().pointer_captured && !rig.model.close_parameter_gesture());
        rig.flush();
        rig.holds({upper_c, lower_e});
        const auto up = rig.model.pointer({UiPointerKind::Up, other_point});
        one_note(up, false, lower_e, 100);
        rig.dispatch(up);
        rig.flush();
        rig.holds({upper_c});

        const auto fresh = rig.model.pointer({UiPointerKind::Down, other_point});
        one_note(fresh, true, other, 100);
        rig.dispatch(fresh);
        const auto moved = rig.model.pointer({UiPointerKind::Move, key_point(rig.model, pedal_c)});
        CHECK(moved.count == 2);
        note_event(moved, 0, false, other, 100);
        note_event(moved, 1, true, pedal_c, 100);
        rig.dispatch(moved);
        rig.flush();
        rig.holds({upper_c, pedal_c});

        rig.model.set_browser_input_active(true);
        const auto capture_lost = rig.model.pointer({UiPointerKind::CaptureLost, {}});
        one_note(capture_lost, false, pedal_c, 100);
        rig.dispatch(capture_lost);
        rig.flush();
        rig.holds({upper_c});
        CHECK(!rig.model.view().pointer_captured && !rig.model.close_parameter_gesture());
        no_actions(rig.model.pointer({UiPointerKind::Up, {}}));
        no_actions(rig.model.pointer({UiPointerKind::Move, other_point}));
        const auto keyboard_up = rig.model.key({UiKey::A, false});
        one_note(keyboard_up, false, upper_c, 1);
        rig.dispatch(keyboard_up);
        rig.flush();
        rig.holds({});
    }
}

void modal_pointer_downs_need_real_up() {
    for (const bool expression : {false, true}) {
        UiModel model;
        CHECK(model.restore_focus(note_control(lower_e)));
        const auto slider = geometry(model, {UiControlKind::Expression});
        const UiPoint slider_point{slider.track.x + slider.track.width * 0.25F, slider.track.y};
        const auto point = expression ? slider_point : key_point(model, upper_c);
        const auto before = model.view();
        model.set_browser_input_active(true);
        no_actions(model.pointer({UiPointerKind::Down, point}));
        no_actions(model.pointer({UiPointerKind::Move, point}));
        same_view(model.view(), before);
        model.set_browser_input_active(false);
        no_actions(model.pointer({UiPointerKind::Down, point}));
        no_actions(model.pointer({UiPointerKind::Move, key_point(model, lower_e)}));
        no_actions(model.pointer({UiPointerKind::Move, slider_point}));
        same_view(model.view(), before);
        no_actions(model.pointer({UiPointerKind::Up, {-100.0F, -100.0F}}));
        const auto fresh = model.pointer({UiPointerKind::Down, point});
        CHECK(model.view().pointer_captured);
        if (expression) CHECK_NEAR(one_snapshot(fresh).expression, 0.25, 1e-6);
        else one_note(fresh, true, upper_c, 100);
        const auto up = model.pointer({UiPointerKind::Up, {}});
        if (expression) no_actions(up);
        else one_note(up, false, upper_c, 100);
        CHECK(!model.view().pointer_captured);
    }
}

void close_parameter_drag_preserves_value_and_owners() {
    constexpr std::array<UiControlId, 3> controls{{
        {UiControlKind::ManualDrawbar, Manual::Upper, DrawbarBank::B, 2},
        {UiControlKind::PedalDrawbar, Manual::Upper, DrawbarBank::A, 1},
        {UiControlKind::Expression}
    }};
    for (const auto control : controls) {
        for (const bool enter_first : {false, true}) {
            Rig rig;
            CHECK(!rig.model.close_parameter_gesture());
            rig.dispatch(rig.model.key({UiKey::A, true}));
            CHECK(rig.model.restore_focus(note_control(lower_e)));
            rig.dispatch(rig.model.key({UiKey::Space, true}));
            const auto drag = geometry(rig.model, control);
            const bool expression = control.kind == UiControlKind::Expression;
            const UiPoint start{drag.track.x + (expression ? 0.0F : 1.0F), drag.track.y};
            const UiPoint maximum = expression ? UiPoint{drag.track.x + drag.track.width, start.y} :
                UiPoint{start.x, drag.track.y + drag.track.height};
            const UiPoint middle{(start.x + maximum.x) * 0.5F, (start.y + maximum.y) * 0.5F};
            const auto down = rig.model.pointer({UiPointerKind::Down, start});
            if (expression) CHECK(one_snapshot(down).expression == 0.0);
            else no_actions(down);
            rig.dispatch(down);
            const auto top = rig.model.pointer({UiPointerKind::Move, maximum});
            CHECK(top.count == 1);
            (void)one_snapshot(top);
            rig.dispatch(top);
            const auto last = rig.model.pointer({UiPointerKind::Move, middle});
            const auto desired = one_snapshot(last);
            if (expression) CHECK_NEAR(desired.expression, 0.5, 1e-6);
            else if (control.kind == UiControlKind::ManualDrawbar) CHECK(desired.drawbars[0][1][2] == 4);
            else CHECK(desired.pedal_drawbars[1] == 4);
            rig.dispatch(last);
            CHECK(rig.model.view().pointer_captured && rig.model.view().controls_pending);
            const auto last_sequence = rig.last_sequence;
            auto expected = rig.model.view();
            expected.pointer_captured = false;
            if (enter_first) rig.model.set_browser_input_active(true);
            CHECK(rig.model.close_parameter_gesture());
            same_view(rig.model.view(), expected);
            CHECK(!rig.model.close_parameter_gesture());
            no_actions(rig.model.pointer({UiPointerKind::Move, maximum}));
            if (!enter_first) rig.model.set_browser_input_active(true);
            no_actions(rig.model.pointer({UiPointerKind::Move, start}));
            rig.flush();
            CHECK(rig.model.view().applied.last_applied_sequence == last_sequence);
            CHECK(rig.model.view().controls == desired && !rig.model.view().controls_pending);
            rig.holds({upper_c, lower_e});

            rig.model.set_browser_input_active(false);
            no_actions(rig.model.pointer({UiPointerKind::Down, maximum}));
            no_actions(rig.model.pointer({UiPointerKind::Move, maximum}));
            CHECK(rig.model.view().controls == desired);
            CHECK(!rig.model.close_parameter_gesture());
            no_actions(rig.model.pointer({UiPointerKind::Up, {}}));
            const auto keyboard_up = rig.model.key({UiKey::A, false});
            one_note(keyboard_up, false, upper_c, 1);
            rig.dispatch(keyboard_up);
            const auto space_up = rig.model.key({UiKey::Space, false});
            one_note(space_up, false, lower_e, 101);
            rig.dispatch(space_up);
            const auto fresh = rig.model.pointer({UiPointerKind::Down, start});
            const auto next = one_snapshot(fresh);
            if (expression) CHECK(next.expression == 0.0);
            else if (control.kind == UiControlKind::ManualDrawbar) CHECK(next.drawbars[0][1][2] == 0);
            else CHECK(next.pedal_drawbars[1] == 0);
            rig.dispatch(fresh);
            CHECK(rig.model.view().pointer_captured && rig.model.close_parameter_gesture());
            CHECK(!rig.model.close_parameter_gesture());
            no_actions(rig.model.pointer({UiPointerKind::Up, {}}));
            rig.flush();
            rig.holds({});
        }
    }
}

void gate_without_explicit_drag_close_suppresses_motion() {
    UiModel model;
    const auto drag = geometry(model,
        {UiControlKind::ManualDrawbar, Manual::Upper, DrawbarBank::B, 2});
    const UiPoint start{drag.track.x + 1.0F, drag.track.y};
    const UiPoint end{start.x, drag.track.y + drag.track.height};
    no_actions(model.pointer({UiPointerKind::Down, start}));
    CHECK(one_snapshot(model.pointer({UiPointerKind::Move, end})).drawbars[0][1][2] == 8);
    const auto before = model.view();
    model.set_browser_input_active(true);
    no_actions(model.pointer({UiPointerKind::Move, start}));
    model.set_browser_input_active(false);
    no_actions(model.pointer({UiPointerKind::Move, start}));
    same_view(model.view(), before);
    no_actions(model.pointer({UiPointerKind::Up, start}));
    CHECK(!model.view().pointer_captured);
    CHECK(one_snapshot(model.pointer({UiPointerKind::Down, start})).drawbars[0][1][2] == 0);
    no_actions(model.pointer({UiPointerKind::Up, start}));
}

void focus_restoration_validates_without_activation() {
    constexpr std::array<UiControlId, 10> rejected{{
        {}, {static_cast<UiControlKind>(255)},
        {UiControlKind::ManualKey, static_cast<Manual>(2), DrawbarBank::A, 24},
        {UiControlKind::ManualKey, Manual::Upper, DrawbarBank::B, 24},
        {UiControlKind::ManualKey, Manual::Upper, DrawbarBank::A, 61},
        {UiControlKind::PedalKey, Manual::Upper, DrawbarBank::A, 25},
        {UiControlKind::Expression, Manual::Lower},
        {UiControlKind::Workspace, Manual::Upper, DrawbarBank::A, 3},
        {UiControlKind::ManualDrawbar, Manual::Upper, DrawbarBank::A, 0},
        {UiControlKind::PresetKey, Manual::Upper, DrawbarBank::B, 1}
    }};
    for (const auto presentation : {UiPresentation::Dimensional, UiPresentation::Flat}) {
        Rig rig;
        start_common_owners(rig);
        CHECK(rig.model.set_presentation(presentation));
        rig.model.set_browser_input_active(true);
        const auto controls = rig.model.view().controls;
        const auto sequence = rig.model.view().applied.last_applied_sequence;
        for (const UiNote note : {UiNote{UiTarget::Upper, 79}, UiNote{UiTarget::Lower, 53},
                                 UiNote{UiTarget::Pedals, 19}}) {
            CHECK(rig.model.restore_focus(note_control(note)));
            CHECK(rig.model.view().focus == note_control(note));
        }
        CHECK((rig.model.view().roving_manual_keys == std::array<std::uint8_t, 2>{43, 17}));
        CHECK(rig.model.view().roving_pedal_key == 18);
        CHECK(rig.model.restore_focus({UiControlKind::Percussion}));
        CHECK(rig.model.restore_focus({UiControlKind::SaveControls}));
        CHECK(rig.model.view().controls == controls && !rig.model.view().controls_pending);
        const auto before = rig.model.view();
        for (const auto target : rejected) {
            CHECK(!rig.model.restore_focus(target));
            same_view(rig.model.view(), before);
        }

        const auto play_focus = note_control({UiTarget::Upper, 79});
        CHECK(rig.model.restore_focus(play_focus));
        CHECK(rig.model.set_workspace(UiWorkspace::Rotary));
        CHECK(rig.model.restore_focus({UiControlKind::Help}));
        const auto rotary = rig.model.view();
        CHECK(!rig.model.restore_focus(note_control(upper_c)));
        CHECK(!rig.model.restore_focus({UiControlKind::Expression}));
        same_view(rig.model.view(), rotary);
        CHECK(rig.model.set_workspace(UiWorkspace::Service));
        CHECK(rig.model.restore_focus({UiControlKind::AudioSettings}));
        const auto service = rig.model.view();
        CHECK(!rig.model.restore_focus(note_control(pedal_c)));
        same_view(rig.model.view(), service);
        CHECK(rig.model.set_workspace(UiWorkspace::Play));
        CHECK(rig.model.view().focus == play_focus);
        CHECK(rig.model.view().workspace_focus[1] == UiControlId{UiControlKind::Help});
        CHECK(rig.model.view().workspace_focus[2] == UiControlId{UiControlKind::AudioSettings});
        rig.flush();
        CHECK(rig.model.view().controls == controls);
        CHECK(rig.model.view().applied.last_applied_sequence == sequence);
        rig.holds({upper_c, lower_e, pedal_c});
        release_common_owners(rig);
    }
}

void recall_external_expression_and_explicit_flat_remain_live() {
    for (const bool retain_current_expression : {false, true}) {
        Rig rig;
        start_common_owners(rig);
        rig.model.mark_saved(rig.model.view().controls);
        const auto earlier = rig.snapshot();
        rig.model.set_browser_input_active(true);
        rig.model.set_text_entry_active(true);
        const auto pedal = rig.model.external_parameter(8192, 0.25);
        CHECK(one_snapshot(pedal).expression == 0.25);
        rig.dispatch(pedal);

        // Scope resolution belongs to LibraryModel. UiModel must accept either
        // resolved whole snapshot, including a Registration's latest CC11 value.
        auto recalled = rig.model.view().controls;
        recalled.drawbars[0][1][2] = 7;
        recalled.pedal_drawbars[1] = 5;
        recalled.percussion.enabled = true;
        recalled.expression = retain_current_expression ? rig.model.view().controls.expression : 0.875;
        const auto recall = rig.model.recall_controls(recalled);
        CHECK(one_snapshot(recall) == recalled);
        rig.dispatch(recall);
        CHECK(rig.model.view().controls_pending && rig.model.view().controls_dirty);
        rig.model.observe(earlier);
        CHECK(rig.model.view().controls == recalled);

        auto desired = recalled;
        desired.expression = 0.625;
        const auto later_pedal = rig.model.external_parameter(8192, 0.625);
        CHECK(one_snapshot(later_pedal) == desired);
        rig.dispatch(later_pedal);
        CHECK(rig.model.set_presentation(UiPresentation::Flat));
        CHECK(rig.model.view().presentation == UiPresentation::Flat);
        CHECK(rig.model.restore_focus(note_control({UiTarget::Upper, 84})));
        no_actions(rig.model.key({UiKey::F7, true}));
        no_actions(rig.model.activate({UiControlKind::Presentation}));
        CHECK(rig.model.view().presentation == UiPresentation::Flat);
        CHECK(rig.model.view().controls == desired && rig.model.view().pointer_captured);
        rig.flush();
        CHECK(rig.model.view().controls == desired && rig.model.view().applied.controls == desired);
        CHECK(!rig.model.view().controls_pending && rig.model.view().controls_dirty);
        CHECK(rig.model.view().applied.last_applied_sequence == rig.last_sequence);
        CHECK(rig.model.view().applied.frame_clock == earlier.frame_clock);
        rig.holds({upper_c, lower_e, pedal_c});

        rig.model.set_browser_input_active(false);
        no_actions(rig.model.key({UiKey::F7, true, true}));
        CHECK(rig.model.view().presentation == UiPresentation::Flat);
        no_actions(rig.model.key({UiKey::F7, false}));
        release_common_owners(rig);
        CHECK(rig.model.view().controls == desired);
    }
}
} // namespace

int main() {
    struct TestCase { const char* name; void (*run)(); };
    const std::array<TestCase, 11> cases{{
        {"original owners release before and after close", original_releases_before_and_after_close},
        {"same-pitch owners release independently", same_pitch_owners_release_independently},
        {"modal Escape and explicit release scopes", modal_escape_and_explicit_release_scopes},
        {"modal keyboard Downs require real Up", modal_keyboard_downs_need_real_up},
        {"preheld parameter, request and presentation repeats", preheld_parameter_request_and_presentation_keys},
        {"pointer glissando and genuine capture loss", pointer_glissando_waits_for_real_up},
        {"modal pointer Downs require real Up", modal_pointer_downs_need_real_up},
        {"parameter closure keeps value and original owners", close_parameter_drag_preserves_value_and_owners},
        {"modal gate alone suppresses retained drag", gate_without_explicit_drag_close_suppresses_motion},
        {"validated focus restoration without activation", focus_restoration_validates_without_activation},
        {"recall, external expression and explicit Flat", recall_external_expression_and_explicit_flat_remain_live}
    }};
    for (const auto& test : cases) {
        test.run();
        std::cout << "PASS " << test.name << '\n';
    }
    std::cout << "Standalone browser input: " << cases.size()
        << " behavioral groups (public UiModel actions and Session held-state observations)\n";
}
