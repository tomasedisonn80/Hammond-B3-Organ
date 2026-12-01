#include "RegistrationBrowserModel.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

// Public-API physical ownership tests. Literal catalog/snapshot fixtures are
// applied through LibraryModel and observed before the next browser event.
// No private access, source parsing, SDL, filesystem or running Session is used.
namespace {
using namespace hammond;
using namespace hammond::standalone;
using Key = RegistrationBrowserKey;
using Focus = RegistrationBrowserFocus;
using Kind = RegistrationBrowserIntentKind;
using Input = RegistrationBrowserKeyInput;
using Intent = std::optional<RegistrationBrowserIntent>;

std::size_t checks{};
std::string_view current_case;

void check(bool condition, std::string_view expression, int line) {
    ++checks;
    if (!condition) {
        throw std::runtime_error(std::string(current_case) + ": line " +
            std::to_string(line) + ": " + std::string(expression));
    }
}
#define REQUIRE(...) check(static_cast<bool>((__VA_ARGS__)), #__VA_ARGS__, __LINE__)

UiPoint center(const UiRect& bounds) {
    return {bounds.x + bounds.width / 2.0F, bounds.y + bounds.height / 2.0F};
}

void kind(const Intent& intent, Kind expected) {
    REQUIRE(intent.has_value());
    REQUIRE(intent->kind == expected);
}

ControlSnapshot fixture_controls() {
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

LibraryEntry fixture_entry(std::string name) {
    LibraryEntry value;
    value.name = std::move(name);
    value.key = value.name + ".b3registration";
    value.status = LibraryEntryStatus::Valid;
    value.controls = fixture_controls();
    return value;
}

struct Rig {
    LibraryModel library;
    RegistrationBrowserModel browser;
    SessionSnapshot actual;
    std::uint64_t now{1};
    std::uint64_t sequence{7};
    std::array<std::size_t, 9> emitted{};

    Rig() {
        LibraryCatalog catalog;
        catalog.status = LibraryCatalogStatus::Ready;
        for (const std::string_view name : {
                 "Alpha", "Bravo", "Charlie", "Delta", "Echo", "Foxtrot", "Golf", "Hotel",
                 "India", "Juliet", "Kilo", "Lima", "Mike", "November", "Oscar", "Papa"}) {
            catalog.entries.push_back(fixture_entry(std::string(name)));
        }
        catalog.candidate_count = 16;
        catalog.directory_items = 16;
        const auto refresh = library.request_refresh();
        REQUIRE(refresh);
        catalog.generation = refresh->generation;
        REQUIRE(library.replace_catalog(catalog));
        REQUIRE(library.set_name("Warm Draft"));

        actual.controls = fixture_controls();
        actual.prepared = true;
        actual.running = true;
        actual.sample_rate = 48000.0;
        actual.publication_revision = 10;
        library.observe({actual, true}, 0);
        const auto submitted = library.note_control_intent(actual.controls, {actual, true});
        REQUIRE(submitted);
        REQUIRE(library.submitted({SessionStatus::Ok, 7}, submitted) == LibraryOutcome::Accepted);
        actual.publication_revision = 12;
        actual.resolved_sequence = 7;
        actual.last_applied_sequence = 7;
        library.observe({actual, true}, now);
        REQUIRE(library.view().control_basis.phase == LibraryControlBasisPhase::Proved);
        browser.set_context({true, false, {}});
        sync();
        browser.open({UiControlKind::Help});
        REQUIRE(browser.view().focus == Focus::List);
        REQUIRE(browser.view().recall_availability.available);
        REQUIRE(browser.view().save_new_availability.available);
    }

    void sync() { browser.observe(library.view()); }

    std::size_t count(Kind value) const {
        return emitted[static_cast<std::size_t>(value)];
    }

    // A successful copied receipt is completed before the next event. Thus
    // repeated actions cannot appear safe merely because Busy disabled them.
    void apply(const RegistrationBrowserIntent& intent) {
        ++emitted[static_cast<std::size_t>(intent.kind)];
        switch (intent.kind) {
        case Kind::SelectKey:
            (void)library.select(intent.key);
            REQUIRE(library.view().selected_key == intent.key);
            break;
        case Kind::SelectRelative:
            (void)library.select_relative(intent.relative_rows);
            break;
        case Kind::SetName:
            REQUIRE(library.set_name(intent.name));
            break;
        case Kind::SetSaveScope:
            REQUIRE(library.set_save_scope(intent.scope));
            break;
        case Kind::Refresh: {
            auto catalog = library.view().catalog;
            const auto refresh = library.request_refresh();
            REQUIRE(refresh);
            catalog.generation = refresh->generation;
            REQUIRE(library.replace_catalog(catalog));
            break;
        }
        case Kind::Recall: {
            const auto view = library.view();
            REQUIRE(view.selected_preview);
            const auto request = library.request_recall(*view.selected_preview,
                actual.controls, {actual, true}, ++now);
            REQUIRE(request.outcome == LibraryOutcome::Accepted && request.recall);
            REQUIRE(library.submitted({SessionStatus::Ok, ++sequence},
                request.recall->control_intent) == LibraryOutcome::Accepted);
            actual.controls = request.recall->control_intent.expected_controls;
            actual.publication_revision += 2;
            actual.resolved_sequence = sequence;
            actual.last_applied_sequence = sequence;
            library.observe({actual, true}, ++now);
            const auto completed = library.view();
            REQUIRE(completed.operation);
            REQUIRE(completed.operation->phase == LibraryOperationPhase::Finished);
            REQUIRE(completed.operation->outcome == LibraryOutcome::Applied);
            break;
        }
        case Kind::SaveNew: {
            const auto request = library.request_save_new({actual, true}, ++now);
            REQUIRE(request.outcome == LibraryOutcome::Accepted && !request.recall);
            const auto effect = library.take_save_intent({actual, true}, ++now);
            REQUIRE(effect);
            REQUIRE(library.authorize_save(effect->operation_id, {actual, true}, ++now).permitted);
            LibrarySaveResult result;
            result.status = LibrarySaveStatus::Saved;
            auto entry = fixture_entry(effect->name);
            entry.key = effect->key;
            entry.scope = effect->scope;
            entry.controls = effect->acknowledged_controls;
            result.committed_entry = entry;
            result.refreshed_catalog = library.view().catalog;
            result.refreshed_catalog->generation = 0;
            // These fixtures save Warm Draft, then Warm Draft 2: both append
            // after Papa in the already literal, admitted catalog order.
            result.refreshed_catalog->entries.push_back(entry);
            ++result.refreshed_catalog->candidate_count;
            ++result.refreshed_catalog->directory_items;
            REQUIRE(library.complete_save(effect->operation_id, result) == LibraryOutcome::Saved);
            REQUIRE(library.set_name("Warm Draft " + std::to_string(count(Kind::SaveNew) + 1)));
            REQUIRE(library.view().save_new_availability.available);
            break;
        }
        case Kind::Close:
            (void)browser.close();
            break;
        case Kind::ToggleFlat:
            // Flat is a presentation request for main. The browser has
            // already ended its own drag; this fixture records the request.
            break;
        }
        sync();
    }

    Intent send(const Input& input, std::string_view paste = {}) {
        auto intent = browser.key(input, paste);
        if (intent) apply(*intent);
        return intent;
    }

    void release(std::uint16_t physical, Key semantic = Key::Other) {
        // A real Up is identified physically even after all semantic gates
        // and modifier mappings change, including while the panel is closed.
        REQUIRE(!send({semantic, physical, false, true, true, true, true, true}));
    }

    Intent tap(Key key, std::uint16_t physical = 500, bool shift = false) {
        const auto result = send({key, physical, true, false, shift});
        release(physical);
        return result;
    }

    Intent pointer(UiPointerKind event, UiPoint point,
                   std::optional<std::size_t> offset = std::nullopt) {
        auto intent = browser.pointer({event, point}, false, offset);
        if (intent) apply(*intent);
        return intent;
    }

    void focus(Focus target) {
        for (unsigned step = 0; step < 7 && browser.view().focus != target; ++step)
            REQUIRE(!tap(Key::Tab));
        REQUIRE(browser.view().focus == target);
    }

    void name(std::string_view text, std::size_t caret) {
        REQUIRE(library.set_name(text));
        sync();
        REQUIRE(!pointer(UiPointerKind::Down, center(browser.layout().name), caret));
        REQUIRE(!pointer(UiPointerKind::Up, {0, 0}));
        REQUIRE(browser.view().focus == Focus::Name);
        REQUIRE(browser.view().name_caret == caret && browser.view().name_anchor == caret);
    }

    void select(std::string_view key) {
        (void)library.select(key);
        sync();
        REQUIRE(browser.view().library.selected_key == key);
    }

    // Observable presentation, authority and request counts. Physical release
    // bookkeeping is intentionally private and is proved by later fresh Downs.
    auto stamp() const {
        const auto view = browser.view();
        const auto& owned = view.library;
        return std::tuple{
            view.open, view.focus, view.first_visible_row, view.name_caret, view.name_anchor,
            view.text_input_active, view.scrollbar_dragging, view.return_focus, view.edit_reason,
            owned.selected_key, owned.name_draft, owned.save_scope, owned.catalog.generation,
            owned.catalog.entries.size(), owned.catalog_stale, owned.controls_pending,
            owned.action_outcome, owned.action_reason,
            owned.operation ? owned.operation->operation_id : 0,
            owned.operation ? owned.operation->phase : LibraryOperationPhase::Finished,
            owned.operation ? owned.operation->outcome : LibraryOutcome::None,
            owned.current_reference ? owned.current_reference->key : std::string{},
            owned.current_reference ? owned.current_reference->modified : false,
            emitted};
    }

    void suppressed(const Input& input, std::string_view paste = {}) {
        const auto before = stamp();
        REQUIRE(!send(input, paste));
        REQUIRE(stamp() == before);
    }

    void pointer_suppressed(UiPointerKind event, UiPoint point) {
        const auto before = stamp();
        REQUIRE(!pointer(event, point));
        REQUIRE(stamp() == before);
    }
};

void selected(const Rig& rig, std::string_view expected) {
    REQUIRE(rig.library.view().selected_key == expected);
    REQUIRE(rig.browser.view().library.selected_key == expected);
}

void edited(const Rig& rig, std::string_view expected, std::size_t caret, std::size_t anchor) {
    const auto view = rig.browser.view();
    REQUIRE(rig.library.view().name_draft == expected && view.library.name_draft == expected);
    REQUIRE(view.name_caret == caret && view.name_anchor == anchor);
}

void closed_keys_and_opening_event_need_real_up() {
    struct Case { Focus focus; Key key; std::optional<Kind> intent; };
    const std::array<Case, 13> cases{{
        {Focus::List, Key::Down, Kind::SelectRelative},
        {Focus::Name, Key::Left, std::nullopt},
        {Focus::Name, Key::Backspace, Kind::SetName},
        {Focus::Name, Key::SelectAll, std::nullopt},
        {Focus::Name, Key::Paste, Kind::SetName},
        {Focus::SaveScope, Key::Enter, Kind::SetSaveScope},
        {Focus::SaveNew, Key::Enter, Kind::SaveNew},
        {Focus::Recall, Key::Space, Kind::Recall},
        {Focus::Refresh, Key::Enter, Kind::Refresh},
        {Focus::Close, Key::Enter, Kind::Close},
        {Focus::List, Key::Tab, std::nullopt},
        {Focus::List, Key::Escape, Kind::Close},
        {Focus::List, Key::F7, Kind::ToggleFlat}
    }};
    for (const auto& test : cases) {
        Rig rig;
        rig.focus(test.focus);
        if (test.focus == Focus::Name) rig.name("ABCDE", 5);
        (void)rig.browser.close();
        const Input original{test.key, 40, true};
        rig.suppressed(original, "X");
        rig.browser.open({UiControlKind::AudioSettings});
        rig.suppressed({test.key, 40, true, true}, "X");
        rig.suppressed(original, "X");
        rig.release(41); // Another physical key cannot release this press.
        rig.suppressed(original, "X");
        rig.release(40, static_cast<Key>(255));
        const auto result = rig.send(original, "X");
        if (test.intent) kind(result, *test.intent);
        else REQUIRE(!result);
        if (test.key == Key::Down) selected(rig, "Bravo.b3registration");
        if (test.key == Key::Left) edited(rig, "ABCDE", 4, 4);
        if (test.key == Key::Backspace) edited(rig, "ABCD", 4, 4);
        if (test.key == Key::SelectAll) edited(rig, "ABCDE", 5, 0);
        if (test.key == Key::Paste) edited(rig, "ABCDEX", 6, 6);
        if (test.key == Key::Tab) REQUIRE(rig.browser.view().focus == Focus::Name);
        rig.release(40);
    }

    Rig rig;
    (void)rig.browser.close();
    rig.suppressed({Key::Other, 21, true, false, false, true});
    rig.browser.open(); // Opening shortcut was consumed in its old context.
    rig.focus(Focus::Recall);
    rig.suppressed({Key::Enter, 21, true, true});
    rig.suppressed({Key::Enter, 21, true});
    rig.release(21);
    kind(rig.send({Key::Enter, 21, true}), Kind::Recall);
    REQUIRE(rig.count(Kind::Recall) == 1);
}

void orphan_repeats_cannot_become_initial_downs() {
    struct ListCase { Key key; std::string_view result; };
    const std::array<ListCase, 6> list{{
        {Key::Up, "Golf.b3registration"}, {Key::Down, "India.b3registration"},
        {Key::Home, "Alpha.b3registration"}, {Key::End, "Papa.b3registration"},
        {Key::PageUp, "Alpha.b3registration"}, {Key::PageDown, "Papa.b3registration"}
    }};
    for (const auto& test : list) {
        Rig rig;
        rig.select("Hotel.b3registration");
        rig.suppressed({test.key, 60, true, true});
        rig.suppressed({test.key, 60, true});
        rig.suppressed({test.key, 60, true, true});
        (void)rig.browser.close();
        rig.browser.open();
        rig.suppressed({test.key, 60, true});
        rig.release(60);
        REQUIRE(rig.send({test.key, 60, true}));
        selected(rig, test.result);
        REQUIRE(!rig.library.view().operation && !rig.library.view().current_reference);
    }

    struct NameCase { Key key; std::string_view draft; std::size_t caret; };
    const std::array<NameCase, 6> name{{
        {Key::Left, "ABCDE", 1}, {Key::Right, "ABCDE", 3},
        {Key::Home, "ABCDE", 0}, {Key::End, "ABCDE", 5},
        {Key::Backspace, "ACDE", 1}, {Key::Delete, "ABDE", 2}
    }};
    for (const auto& test : name) {
        Rig rig;
        rig.name("ABCDE", 2);
        rig.suppressed({test.key, 61, true, true});
        rig.suppressed({test.key, 61, true});
        rig.suppressed({test.key, 61, true, true});
        rig.release(61);
        const auto result = rig.send({test.key, 61, true});
        if (test.key == Key::Backspace || test.key == Key::Delete) kind(result, Kind::SetName);
        else REQUIRE(!result);
        edited(rig, test.draft, test.caret, test.caret);
    }
}

void admitted_list_repeats_follow_each_authoritative_selection() {
    struct Case { Key key; std::string_view first; std::string_view repeat; };
    const std::array<Case, 6> cases{{
        {Key::Up, "Golf.b3registration", "Foxtrot.b3registration"},
        {Key::Down, "India.b3registration", "Juliet.b3registration"},
        {Key::Home, "Alpha.b3registration", "Alpha.b3registration"},
        {Key::End, "Papa.b3registration", "Papa.b3registration"},
        {Key::PageUp, "Alpha.b3registration", "Alpha.b3registration"},
        {Key::PageDown, "Papa.b3registration", "Papa.b3registration"}
    }};
    for (const auto& test : cases) {
        Rig rig;
        rig.select("Hotel.b3registration");
        REQUIRE(rig.send({test.key, 70, true}));
        selected(rig, test.first);
        rig.suppressed({test.key, 70, true});
        // Home/End/Page boundaries are made actionable again, without moving
        // focus or pretending the original physical key has been released.
        if (test.key != Key::Up && test.key != Key::Down)
            rig.select("Hotel.b3registration");
        REQUIRE(rig.send({test.key, 70, true, true}));
        selected(rig, test.repeat);
        REQUIRE(rig.count(Kind::Recall) == 0 && rig.count(Kind::SaveNew) == 0);
        rig.release(70);
        rig.suppressed({test.key, 70, true, true});
        rig.suppressed({test.key, 70, true});
    }
}

void admitted_name_repeats_use_the_updated_draft_and_caret() {
    struct Case {
        Key key;
        std::string_view first;
        std::size_t first_caret;
        std::string_view repeated;
        std::size_t repeat_caret;
    };
    const std::array<Case, 6> cases{{
        {Key::Left, "ABCDE", 1, "ABCDE", 0},
        {Key::Right, "ABCDE", 3, "ABCDE", 4},
        {Key::Home, "ABCDE", 0, "ABCDE", 0},
        {Key::End, "ABCDE", 5, "ABCDE", 5},
        {Key::Backspace, "ACDE", 1, "CDE", 0},
        {Key::Delete, "ABDE", 2, "ABE", 2}
    }};
    for (const auto& test : cases) {
        Rig rig;
        rig.name("ABCDE", 2);
        const auto first = rig.send({test.key, 71, true});
        if (test.key == Key::Backspace || test.key == Key::Delete) kind(first, Kind::SetName);
        else REQUIRE(!first);
        edited(rig, test.first, test.first_caret, test.first_caret);
        rig.suppressed({test.key, 71, true});
        if (test.key == Key::Home || test.key == Key::End) {
            // Same-focus caret placement does not manufacture a new key Down.
            REQUIRE(!rig.pointer(UiPointerKind::Down, center(rig.browser.layout().name), 2));
            REQUIRE(!rig.pointer(UiPointerKind::Up, {0, 0}));
        }
        const auto repeat = rig.send({test.key, 71, true, true});
        if (test.key == Key::Backspace || test.key == Key::Delete) kind(repeat, Kind::SetName);
        else REQUIRE(!repeat);
        edited(rig, test.repeated, test.repeat_caret, test.repeat_caret);
        REQUIRE(rig.count(Kind::Recall) == 0 && rig.count(Kind::SaveNew) == 0);
    }
}

void focus_round_trips_revoke_repeat_without_releasing_keys() {
    for (const bool pointer_focus : {false, true}) {
        Rig rig;
        kind(rig.send({Key::Down, 80, true}), Kind::SelectRelative);
        selected(rig, "Bravo.b3registration");
        if (pointer_focus) {
            REQUIRE(!rig.pointer(UiPointerKind::Down, center(rig.browser.layout().name), 0));
            REQUIRE(!rig.pointer(UiPointerKind::Up, {0, 0}));
        } else rig.focus(Focus::Name);
        rig.suppressed({Key::Down, 80, true, true});
        if (pointer_focus) {
            kind(rig.pointer(UiPointerKind::Down, center(rig.browser.layout().rows[1])), Kind::SelectKey);
            REQUIRE(!rig.pointer(UiPointerKind::Up, {0, 0}));
        } else rig.focus(Focus::List);
        rig.suppressed({Key::Down, 80, true, true});
        rig.suppressed({Key::Down, 80, true});
        selected(rig, "Bravo.b3registration");
        rig.release(80);
        kind(rig.send({Key::Down, 80, true}), Kind::SelectRelative);
        selected(rig, "Charlie.b3registration");
    }

    Rig rig;
    rig.name("ABCDE", 3);
    REQUIRE(!rig.send({Key::Left, 81, true}));
    edited(rig, "ABCDE", 2, 2);
    rig.focus(Focus::List);
    rig.suppressed({Key::Left, 81, true, true});
    rig.focus(Focus::Name);
    rig.suppressed({Key::Left, 81, true, true});
    rig.suppressed({Key::Left, 81, true});
    rig.release(81);
    REQUIRE(!rig.send({Key::Left, 81, true, false, true}));
    edited(rig, "ABCDE", 1, 2);
    REQUIRE(!rig.send({Key::Left, 81, true, true, true}));
    edited(rig, "ABCDE", 0, 2);
}

void semantic_and_modifier_changes_cannot_reassign_a_physical_press() {
    for (const Input rejected : {
             Input{Key::Other, 90, true},
             Input{Key::Left, 90, true, false, false, true},
             Input{Key::Left, 90, true, false, false, false, true},
             Input{Key::Left, 90, true, false, false, false, false, true},
             Input{static_cast<Key>(255), 90, true}}) {
        Rig rig;
        rig.name("ABCDE", 3);
        rig.suppressed(rejected);
        for (const auto key : {Key::Left, Key::Backspace, Key::SelectAll, Key::Paste}) {
            rig.suppressed({key, 90, true, true}, "X");
            rig.suppressed({key, 90, true}, "X");
        }
        rig.release(90, Key::Paste);
        REQUIRE(!rig.send({Key::Left, 90, true}));
        edited(rig, "ABCDE", 2, 2);
    }

    Rig rig;
    rig.name("ABCDE", 4);
    REQUIRE(!rig.send({Key::Left, 91, true}));
    edited(rig, "ABCDE", 3, 3);
    rig.suppressed({Key::Backspace, 91, true, true});
    rig.suppressed({Key::Paste, 91, true, true, false, true}, "X");
    rig.suppressed({Key::Left, 91, true, true, false, true});
    rig.suppressed({Key::Left, 91, true, true, false, false, true});
    REQUIRE(!rig.send({Key::Left, 92, true})); // Separate physical press is fresh.
    edited(rig, "ABCDE", 2, 2);
    rig.release(92);
    rig.suppressed({Key::Left, 91, true});
    (void)rig.browser.close();
    rig.release(91, static_cast<Key>(255));
    rig.browser.open();
    kind(rig.send({Key::Paste, 91, true, false, false, false, false, true}, "X"), Kind::SetName);
    edited(rig, "ABXCDE", 3, 3);

    // The top valid identity is independent from both rejected boundary IDs.
    rig.suppressed({Key::Left, 512, true});
    rig.suppressed({Key::Paste, 65535, true}, "Y");
    REQUIRE(!rig.send({Key::Left, 511, true}));
    edited(rig, "ABXCDE", 2, 2);
    rig.release(512);
    rig.release(65535);
    rig.suppressed({Key::Left, 511, true});
    rig.release(511);
    REQUIRE(!rig.send({Key::Left, 511, true}));
    edited(rig, "ABXCDE", 1, 1);
}

void select_all_paste_tab_escape_and_flat_are_single_press_commands() {
    for (const bool command_modifier : {false, true}) {
        Rig rig;
        rig.name("ABCDE", 2);
        const Input select_all{Key::SelectAll, 100, true, false, false,
            !command_modifier, false, command_modifier};
        REQUIRE(!rig.send(select_all));
        edited(rig, "ABCDE", 5, 0);
        REQUIRE(!rig.pointer(UiPointerKind::Down, center(rig.browser.layout().name), 2));
        REQUIRE(!rig.pointer(UiPointerKind::Up, {0, 0}));
        rig.suppressed({Key::SelectAll, 100, true, true, false,
            !command_modifier, false, command_modifier});
        rig.suppressed(select_all);
        rig.release(100);
        REQUIRE(!rig.send(select_all));
        edited(rig, "ABCDE", 5, 0);

        const Input paste{Key::Paste, 101, true, false, false,
            !command_modifier, false, command_modifier};
        kind(rig.send(paste, "XY"), Kind::SetName);
        edited(rig, "XY", 2, 2);
        rig.suppressed({Key::Paste, 101, true, true, false,
            !command_modifier, false, command_modifier}, "Z");
        rig.suppressed(paste, "Z");
        rig.release(101);
        kind(rig.send(paste, "Z"), Kind::SetName);
        edited(rig, "XYZ", 3, 3);
        REQUIRE(rig.count(Kind::SetName) == 2);
    }

    {
        Rig rig;
        rig.name("ABCDE", 2);
        REQUIRE(!rig.send({Key::Paste, 105, true, false, false, true}, "/"));
        REQUIRE(!rig.browser.view().edit_reason.empty());
        // Even an atomically rejected paste consumes its physical Down. A
        // subsequently valid clipboard value cannot make its repeat fresh.
        rig.suppressed({Key::Paste, 105, true, true, false, true}, "X");
        rig.suppressed({Key::Paste, 105, true, false, false, true}, "X");
        rig.release(105);
        kind(rig.send({Key::Paste, 105, true, false, false, true}, "X"), Kind::SetName);
        edited(rig, "ABXCDE", 3, 3);
    }

    Rig rig;
    REQUIRE(!rig.send({Key::Tab, 102, true}));
    REQUIRE(rig.browser.view().focus == Focus::Name);
    rig.suppressed({Key::Tab, 102, true, true});
    rig.suppressed({Key::Tab, 102, true, false, true});
    rig.release(102);
    REQUIRE(!rig.send({Key::Tab, 102, true, false, true}));
    REQUIRE(rig.browser.view().focus == Focus::List);

    kind(rig.send({Key::Escape, 103, true}), Kind::Close);
    REQUIRE(!rig.browser.is_open());
    rig.suppressed({Key::Escape, 103, true, true});
    rig.browser.open();
    rig.suppressed({Key::Escape, 103, true});
    rig.suppressed({Key::Escape, 103, true, true});
    rig.release(103);
    kind(rig.send({Key::Escape, 103, true}), Kind::Close);
    REQUIRE(rig.count(Kind::Close) == 2);
    rig.browser.open();
    kind(rig.send({Key::F7, 104, true}), Kind::ToggleFlat);
    rig.suppressed({Key::F7, 104, true, true});
    rig.suppressed({Key::F7, 104, true});
    REQUIRE(rig.browser.resize(960, 700));
    rig.suppressed({Key::F7, 104, true});
    rig.release(104);
    kind(rig.send({Key::F7, 104, true}), Kind::ToggleFlat);
    REQUIRE(rig.count(Kind::ToggleFlat) == 2);
}

void actions_and_scope_stay_single_press_after_becoming_available_again() {
    struct Case { Focus focus; Kind intent; };
    const std::array<Case, 5> cases{{
        {Focus::SaveScope, Kind::SetSaveScope}, {Focus::SaveNew, Kind::SaveNew},
        {Focus::Recall, Kind::Recall}, {Focus::Refresh, Kind::Refresh},
        {Focus::Close, Kind::Close}
    }};
    for (const auto key : {Key::Enter, Key::Space}) {
        for (const auto& test : cases) {
            Rig rig;
            rig.focus(test.focus);
            kind(rig.send({key, 110, true}), test.intent);
            if (test.focus == Focus::Close) rig.browser.open();
            if (test.focus == Focus::Recall)
                REQUIRE(rig.browser.view().recall_availability.available);
            if (test.focus == Focus::SaveNew)
                REQUIRE(rig.browser.view().save_new_availability.available);
            rig.suppressed({key, 110, true, true});
            rig.suppressed({key, 110, true});
            REQUIRE(rig.count(test.intent) == 1);
            rig.release(110);
            kind(rig.send({key, 110, true}), test.intent);
            REQUIRE(rig.count(test.intent) == 2);
        }
    }

    for (const auto key : {Key::Left, Key::Right, Key::Home, Key::End}) {
        Rig rig;
        rig.focus(Focus::SaveScope);
        const bool registration = key == Key::Left || key == Key::Home;
        REQUIRE(rig.library.set_save_scope(registration ?
            RegistrationScope::Performance : RegistrationScope::Registration));
        rig.sync();
        kind(rig.send({key, 111, true}), Kind::SetSaveScope);
        REQUIRE(rig.library.view().save_scope == (registration ?
            RegistrationScope::Registration : RegistrationScope::Performance));
        // An external form update makes the same direction actionable again.
        REQUIRE(rig.library.set_save_scope(registration ?
            RegistrationScope::Performance : RegistrationScope::Registration));
        rig.sync();
        rig.suppressed({key, 111, true, true});
        rig.suppressed({key, 111, true});
        rig.release(111);
        kind(rig.send({key, 111, true}), Kind::SetSaveScope);
        REQUIRE(rig.count(Kind::SetSaveScope) == 2);
    }
}

void disabled_and_inert_presses_cannot_activate_after_context_changes() {
    for (const auto target : {Focus::Recall, Focus::SaveNew}) {
        Rig rig;
        rig.focus(target);
        rig.browser.set_context({false, true, "Unresolved startup controls"});
        rig.suppressed({Key::Enter, 120, true});
        rig.browser.set_context({true, false, {}});
        REQUIRE(rig.browser.view().recall_availability.available);
        REQUIRE(rig.browser.view().save_new_availability.available);
        rig.suppressed({Key::Enter, 120, true, true});
        rig.suppressed({Key::Enter, 120, true});
        (void)rig.browser.close();
        rig.browser.open();
        rig.suppressed({Key::Enter, 120, true});
        rig.release(120);
        kind(rig.send({Key::Enter, 120, true}), target == Focus::Recall ? Kind::Recall : Kind::SaveNew);
    }
    for (const auto initial : {Focus::List, Focus::Name}) {
        for (const auto key : {Key::Enter, Key::Space}) {
            Rig rig;
            rig.focus(initial);
            rig.suppressed({key, 121, true});
            rig.focus(Focus::Recall);
            rig.suppressed({key, 121, true, true});
            (void)rig.browser.close();
            rig.browser.open();
            rig.suppressed({key, 121, true});
            rig.release(121);
            kind(rig.send({key, 121, true}), Kind::Recall);
            REQUIRE(rig.count(Kind::Recall) == 1);
        }
    }
}

void resize_flat_and_close_preserve_physical_down_bookkeeping() {
    Rig rig;
    kind(rig.send({Key::Down, 130, true}), Kind::SelectRelative);
    selected(rig, "Bravo.b3registration");
    rig.browser.open({UiControlKind::AudioSettings}); // Already open is inert.
    REQUIRE(rig.browser.view().return_focus == UiControlId{UiControlKind::Help});
    rig.suppressed({Key::Down, 130, true});
    REQUIRE(rig.browser.resize(960, 700));
    kind(rig.tap(Key::F7, 131), Kind::ToggleFlat);
    rig.suppressed({Key::Down, 130, true});
    kind(rig.send({Key::Down, 130, true, true}), Kind::SelectRelative);
    selected(rig, "Charlie.b3registration");
    (void)rig.browser.close();
    rig.suppressed({Key::Down, 130, true, true});
    REQUIRE(rig.browser.resize(1280, 900));
    rig.browser.open();
    kind(rig.tap(Key::F7, 131), Kind::ToggleFlat);
    rig.suppressed({Key::Down, 130, true, true});
    rig.suppressed({Key::Down, 130, true});
    rig.release(130);
    kind(rig.send({Key::Down, 130, true}), Kind::SelectRelative);
    selected(rig, "Delta.b3registration");

    // A key first pressed while closed also survives resize and Flat changes.
    (void)rig.browser.close();
    rig.suppressed({Key::Other, 132, true});
    rig.browser.open();
    REQUIRE(rig.browser.resize(1672, 941));
    kind(rig.tap(Key::F7, 131), Kind::ToggleFlat);
    rig.suppressed({Key::Escape, 132, true, true});
    rig.suppressed({Key::Escape, 132, true});
    (void)rig.browser.close();
    rig.release(132);
    rig.browser.open();
    kind(rig.send({Key::Escape, 132, true}), Kind::Close);
    REQUIRE(!rig.browser.is_open());
}

void preheld_and_modal_pointers_cannot_acquire_new_actions() {
    for (const bool pressed_while_closed : {false, true}) {
        Rig rig;
        if (pressed_while_closed) (void)rig.browser.close();
        rig.pointer_suppressed(UiPointerKind::Down, {0, 0});
        rig.browser.open();
        const auto original_focus = rig.browser.view().focus;
        rig.pointer_suppressed(UiPointerKind::Move, center(rig.browser.layout().recall));
        rig.pointer_suppressed(UiPointerKind::Down, center(rig.browser.layout().recall));
        rig.pointer_suppressed(UiPointerKind::Down, center(rig.browser.layout().scrollbar_thumb));
        REQUIRE(rig.browser.view().focus == original_focus);
        REQUIRE(!rig.browser.view().scrollbar_dragging);
        (void)rig.browser.close();
        REQUIRE(rig.browser.resize(960, 700));
        rig.browser.open();
        kind(rig.tap(Key::F7, 140), Kind::ToggleFlat);
        rig.pointer_suppressed(UiPointerKind::Down, center(rig.browser.layout().save_new));
        REQUIRE(!rig.pointer(UiPointerKind::Up, {-20, -20}));
        kind(rig.pointer(UiPointerKind::Down, center(rig.browser.layout().recall)), Kind::Recall);
        REQUIRE(rig.count(Kind::Recall) == 1 && rig.count(Kind::SaveNew) == 0);
        REQUIRE(rig.browser.view().recall_availability.available);
        rig.pointer_suppressed(UiPointerKind::Down, center(rig.browser.layout().recall));
        REQUIRE(!rig.pointer(UiPointerKind::Up, {0, 0}));
        kind(rig.pointer(UiPointerKind::Down, center(rig.browser.layout().recall)), Kind::Recall);
        REQUIRE(rig.count(Kind::Recall) == 2);
    }

    Rig rig;
    kind(rig.pointer(UiPointerKind::Down, center(rig.browser.layout().close)), Kind::Close);
    REQUIRE(!rig.browser.is_open());
    rig.browser.open();
    rig.pointer_suppressed(UiPointerKind::Down, center(rig.browser.layout().recall));
    rig.pointer_suppressed(UiPointerKind::Move, center(rig.browser.layout().recall));
    (void)rig.browser.close();
    REQUIRE(!rig.pointer(UiPointerKind::Up, {0, 0}));
    rig.browser.open();
    kind(rig.pointer(UiPointerKind::Down, center(rig.browser.layout().recall)), Kind::Recall);
    REQUIRE(rig.count(Kind::Close) == 1 && rig.count(Kind::Recall) == 1);

    for (const auto action : {Kind::SetSaveScope, Kind::SaveNew, Kind::Recall,
                              Kind::Refresh, Kind::Close}) {
        Rig buttons;
        const auto bounds = [&buttons, action]() {
            const auto& layout = buttons.browser.layout();
            switch (action) {
            case Kind::SetSaveScope: return layout.save_scope;
            case Kind::SaveNew: return layout.save_new;
            case Kind::Recall: return layout.recall;
            case Kind::Refresh: return layout.refresh;
            default: return layout.close;
            }
        };
        kind(buttons.pointer(UiPointerKind::Down, center(bounds())), action);
        if (action == Kind::Close) buttons.browser.open();
        REQUIRE(buttons.browser.view().recall_availability.available);
        REQUIRE(buttons.browser.view().save_new_availability.available);
        buttons.pointer_suppressed(UiPointerKind::Down, center(bounds()));
        buttons.pointer_suppressed(UiPointerKind::Move, center(buttons.browser.layout().recall));
        buttons.pointer_suppressed(UiPointerKind::Down, center(buttons.browser.layout().recall));
        REQUIRE(buttons.count(action) == 1);
        REQUIRE(!buttons.pointer(UiPointerKind::Up, {0, 0}));
        kind(buttons.pointer(UiPointerKind::Down, center(bounds())), action);
        REQUIRE(buttons.count(action) == 2);
    }
}

void ending_scrollbar_drag_is_distinct_from_real_pointer_release() {
    enum class End { Explicit, Close, Resize, Flat, Catalog };
    for (const auto ending : {End::Explicit, End::Close, End::Resize, End::Flat, End::Catalog}) {
        Rig rig;
        REQUIRE(!rig.pointer(UiPointerKind::Down, center(rig.browser.layout().scrollbar_thumb)));
        REQUIRE(rig.browser.view().scrollbar_dragging);
        REQUIRE(!rig.pointer(UiPointerKind::Move, {0, 8192}));
        REQUIRE(rig.browser.view().first_visible_row == 8);
        switch (ending) {
        case End::Explicit: REQUIRE(rig.browser.close_scrollbar_drag()); break;
        case End::Close: (void)rig.browser.close(); rig.browser.open(); break;
        case End::Resize: REQUIRE(rig.browser.resize(960, 700)); break;
        case End::Flat: kind(rig.tap(Key::F7, 150), Kind::ToggleFlat); break;
        case End::Catalog: {
            auto catalog = rig.library.view().catalog;
            catalog.entries.pop_back();
            catalog.candidate_count = 15;
            catalog.directory_items = 15;
            const auto refresh = rig.library.request_refresh();
            REQUIRE(refresh);
            catalog.generation = refresh->generation;
            REQUIRE(rig.library.replace_catalog(catalog));
            rig.sync();
            break;
        }
        }
        REQUIRE(!rig.browser.view().scrollbar_dragging);
        REQUIRE(!rig.browser.close_scrollbar_drag());
        rig.pointer_suppressed(UiPointerKind::Move, {0, 0});
        rig.pointer_suppressed(UiPointerKind::Down, center(rig.browser.layout().scrollbar_thumb));
        rig.pointer_suppressed(UiPointerKind::Down, center(rig.browser.layout().recall));
        REQUIRE(!rig.pointer(UiPointerKind::Up, {0, 0}));
        REQUIRE(!rig.pointer(UiPointerKind::Down, center(rig.browser.layout().scrollbar_thumb)));
        REQUIRE(rig.browser.view().scrollbar_dragging);
        REQUIRE(!rig.pointer(UiPointerKind::CaptureLost, {0, 0}));
        REQUIRE(!rig.browser.view().scrollbar_dragging);
        REQUIRE(!rig.browser.close_scrollbar_drag());
        // Genuine capture loss clears the old pointer owner. A subsequent
        // fresh Down can start a gesture without fabricating an extra Up.
        REQUIRE(!rig.pointer(UiPointerKind::Down, center(rig.browser.layout().scrollbar_thumb)));
        REQUIRE(rig.browser.view().scrollbar_dragging);
        REQUIRE(!rig.pointer(UiPointerKind::CaptureLost, {0, 0}));
        REQUIRE(!rig.pointer(UiPointerKind::CaptureLost, {0, 0}));
        REQUIRE(!rig.pointer(UiPointerKind::Up, {0, 0}));
        kind(rig.pointer(UiPointerKind::Down, center(rig.browser.layout().recall)), Kind::Recall);
        REQUIRE(rig.count(Kind::Recall) == 1);
    }

    Rig rig;
    (void)rig.browser.close();
    rig.pointer_suppressed(UiPointerKind::Down, {0, 0});
    REQUIRE(!rig.pointer(UiPointerKind::CaptureLost, {0, 0}));
    rig.browser.open();
    kind(rig.pointer(UiPointerKind::Down, center(rig.browser.layout().refresh)), Kind::Refresh);
    REQUIRE(rig.count(Kind::Refresh) == 1);
}
} // namespace

int main() {
    struct Test { std::string_view name; void (*run)(); };
    const std::array<Test, 12> tests{{
        {"closed keys and consumed opening event", closed_keys_and_opening_event_need_real_up},
        {"orphan repeats cannot admit later Downs", orphan_repeats_cannot_become_initial_downs},
        {"list repeats consume authoritative selection", admitted_list_repeats_follow_each_authoritative_selection},
        {"name repeats consume authoritative edits", admitted_name_repeats_use_the_updated_draft_and_caret},
        {"focus round trips revoke repeat admission", focus_round_trips_revoke_repeat_without_releasing_keys},
        {"physical identity survives semantic and modifier changes", semantic_and_modifier_changes_cannot_reassign_a_physical_press},
        {"single-press editing and global commands", select_all_paste_tab_escape_and_flat_are_single_press_commands},
        {"enabled actions and scopes reject held repetition", actions_and_scope_stay_single_press_after_becoming_available_again},
        {"disabled and inert Downs cannot become actions", disabled_and_inert_presses_cannot_activate_after_context_changes},
        {"resize Flat and close retain physical Downs", resize_flat_and_close_preserve_physical_down_bookkeeping},
        {"closed and modal pointer ownership", preheld_and_modal_pointers_cannot_acquire_new_actions},
        {"scrollbar cancellation versus actual capture loss", ending_scrollbar_drag_is_distinct_from_real_pointer_release}
    }};
    try {
        for (const auto& test : tests) {
            current_case = test.name;
            test.run();
            std::cout << "PASS " << test.name << '\n';
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "Standalone browser holds: " << tests.size() << " groups, "
        << checks << " checks (public browser and LibraryModel APIs)\n";
}
