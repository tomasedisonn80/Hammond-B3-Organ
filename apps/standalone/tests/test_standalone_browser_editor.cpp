#include "RegistrationBrowserModel.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

// Independent public-API editor tests. Expected strings and caret endpoints
// are literal contract examples; no private state, source parsing, production
// edit algorithm, SDL, filesystem or running Session supplies the oracle.
namespace {
using namespace hammond;
using namespace hammond::standalone;
using Key = RegistrationBrowserKey;
using Focus = RegistrationBrowserFocus;
using Intent = std::optional<RegistrationBrowserIntent>;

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

struct Editor {
    LibraryModel library;
    RegistrationBrowserModel browser;

    explicit Editor(std::string_view draft = {}, bool focus_name = true) {
        REQUIRE(library.set_name(draft));
        browser.observe(library.view());
        browser.open({UiControlKind::Help});
        REQUIRE(browser.view().focus == Focus::List);
        if (focus_name) {
            REQUIRE(!tap(Key::Tab));
            REQUIRE(browser.text_input_active());
        }
    }

    // Each command gets a genuine fresh Down/Up pair. Repeat ownership is
    // exercised by a separate suite, not synthesized by this editor helper.
    Intent tap(Key key, bool shift = false, bool control = false,
               bool meta = false, std::string_view paste = {}) {
        RegistrationBrowserKeyInput input;
        input.key = key;
        input.physical_key = static_cast<std::uint16_t>(64U + static_cast<unsigned>(key));
        input.down = true;
        input.shift = shift;
        input.control = control;
        input.meta = meta;
        auto result = browser.key(input, paste);
        input.down = false;
        REQUIRE(!browser.key(input));
        return result;
    }

    void expect(std::string_view draft, std::size_t caret, std::size_t anchor) const {
        const auto view = browser.view();
        REQUIRE(library.view().name_draft == draft);
        REQUIRE(view.library.name_draft == draft);
        REQUIRE(view.name_caret == caret);
        REQUIRE(view.name_anchor == anchor);
    }

    void caret(std::size_t position, std::size_t anchor) const {
        const auto view = browser.view();
        REQUIRE(view.name_caret == position);
        REQUIRE(view.name_anchor == anchor);
    }

    void move(Key key, std::size_t position, std::size_t anchor, bool shift = false) {
        REQUIRE(!tap(key, shift));
        caret(position, anchor);
    }

    void apply(const Intent& intent, std::string_view expected, std::size_t position) {
        REQUIRE(intent.has_value());
        REQUIRE(intent->kind == RegistrationBrowserIntentKind::SetName);
        REQUIRE(intent->name == expected);
        // The browser has not speculatively replaced its authoritative copy.
        REQUIRE(browser.view().library.name_draft == library.view().name_draft);
        REQUIRE(library.set_name(intent->name));
        browser.observe(library.view());
        expect(expected, position, position);
        REQUIRE(browser.view().edit_reason.empty());
    }

    void type(std::string_view text, std::string_view expected, std::size_t position) {
        apply(browser.text_input(text), expected, position);
    }

    void erase(Key key, std::string_view expected, std::size_t position) {
        apply(tap(key), expected, position);
    }

    void click_name(std::optional<std::size_t> offset = std::nullopt,
                    bool shift = false, bool near_right = false) {
        const auto bounds = browser.layout().name;
        const UiPoint point{bounds.x + (near_right ? bounds.width - 1.0F : 1.0F),
                            bounds.y + bounds.height * 0.5F};
        REQUIRE(!browser.pointer({UiPointerKind::Down, point}, shift, offset));
        REQUIRE(!browser.pointer({UiPointerKind::Up, point}));
    }
};

void allow_valid_save(Editor& editor) {
    const auto refresh = editor.library.request_refresh();
    REQUIRE(refresh.has_value());
    LibraryCatalog empty;
    empty.status = LibraryCatalogStatus::Empty;
    empty.generation = refresh->generation;
    REQUIRE(editor.library.replace_catalog(empty));

    // Literal copied observations make final-name availability observable.
    // They do not assert a real Session, filesystem or audio-device journey.
    SessionSnapshot before;
    before.prepared = true;
    before.running = true;
    before.sample_rate = 48000.0;
    before.publication_revision = 10;
    editor.library.observe({before, true}, 0);
    const auto intent = editor.library.note_control_intent(before.controls, {before, true});
    REQUIRE(intent.has_value());
    REQUIRE(editor.library.submitted({SessionStatus::Ok, 7}, intent) == LibraryOutcome::Accepted);
    auto after = before;
    after.publication_revision = 12;
    after.resolved_sequence = 7;
    after.last_applied_sequence = 7;
    editor.library.observe({after, true}, 1);
    REQUIRE(editor.library.view().control_basis.phase == LibraryControlBasisPhase::Proved);
    editor.browser.observe(editor.library.view());
}

void final_name(Editor& editor, bool allowed) {
    const auto source = editor.library.view().save_new_availability;
    const auto displayed = editor.browser.view().save_new_availability;
    REQUIRE(source.available == allowed);
    REQUIRE(source.outcome == (allowed ? LibraryOutcome::Accepted : LibraryOutcome::InvalidInput));
    REQUIRE(displayed.available == allowed);
    REQUIRE(displayed.outcome == source.outcome);
    REQUIRE(!source.reason.empty());
}

void actual_text_and_allowed_draft_bytes() {
    Editor editor;
    editor.expect("", 0, 0);
    REQUIRE(!editor.browser.text_input(""));
    // Printable physical keys are represented by Other; neither these Downs,
    // Space nor Enter is a second character or an implicit Save/Recall path.
    REQUIRE(!editor.tap(Key::Other));
    REQUIRE(!editor.tap(Key::Space));
    REQUIRE(!editor.tap(Key::Enter));
    REQUIRE(!editor.tap(Key::Other, false, true));
    editor.expect("", 0, 0);
    editor.type("AWS", "AWS", 3);
    editor.type(" 09-az_Z", "AWS 09-az_Z", 11);
    REQUIRE(!editor.tap(Key::Space));
    REQUIRE(!editor.tap(Key::Enter));
    editor.expect("AWS 09-az_Z", 11, 11);
}

void draft_edges_and_reserved_stems_remain_editable() {
    Editor editor;
    allow_valid_save(editor);
    final_name(editor, false);
    editor.type(" Sunday", " Sunday", 7);
    final_name(editor, false);
    editor.move(Key::Home, 0, 0);
    editor.erase(Key::Delete, "Sunday", 0);
    final_name(editor, true);
    editor.move(Key::End, 6, 6);
    editor.type(" ", "Sunday ", 7);
    final_name(editor, false);
    editor.type("warm", "Sunday warm", 11);
    final_name(editor, true);

    REQUIRE(!editor.tap(Key::SelectAll, false, true));
    editor.type("CON", "CON", 3);
    final_name(editor, false);
    editor.type("temporary", "CONtemporary", 12);
    final_name(editor, true);
    REQUIRE(!editor.tap(Key::SelectAll, false, true));
    editor.type("-_", "-_", 2);
    final_name(editor, false);
    REQUIRE(!editor.tap(Key::SelectAll, false, true));
    editor.erase(Key::Backspace, "", 0);
    final_name(editor, false);
}

void caret_navigation_selection_and_collapse() {
    Editor editor("ABCDE");
    editor.move(Key::Home, 0, 0);
    editor.move(Key::Left, 0, 0);
    editor.move(Key::End, 5, 5);
    editor.move(Key::Right, 5, 5);
    editor.move(Key::Left, 4, 4);
    editor.move(Key::Right, 5, 5);
    editor.move(Key::Home, 0, 5, true);
    editor.move(Key::Right, 5, 5); // Collapse to the right edge, without a step.
    editor.move(Key::Left, 4, 5, true);
    editor.move(Key::Left, 3, 5, true);
    editor.move(Key::Left, 3, 3); // Collapse to the left edge, without a step.
    editor.move(Key::Right, 4, 3, true);
    editor.move(Key::Right, 4, 4);
    editor.move(Key::Home, 0, 0);
    editor.move(Key::End, 5, 0, true);
    editor.move(Key::Left, 0, 0);
    editor.move(Key::Right, 1, 0, true);
    editor.move(Key::Right, 2, 0, true);
    editor.move(Key::Left, 1, 0, true);
    editor.move(Key::Home, 0, 0);
    editor.expect("ABCDE", 0, 0);
}

void backspace_delete_and_selected_deletion() {
    Editor editor("ABCDE");
    editor.move(Key::End, 5, 5);
    editor.erase(Key::Backspace, "ABCD", 4);
    editor.move(Key::Home, 0, 0);
    editor.erase(Key::Delete, "BCD", 0);
    editor.move(Key::Right, 1, 1);
    editor.move(Key::End, 3, 1, true);
    editor.erase(Key::Backspace, "B", 1);
    editor.move(Key::Home, 0, 0);
    REQUIRE(!editor.tap(Key::Backspace));
    editor.expect("B", 0, 0);
    editor.move(Key::End, 1, 1);
    REQUIRE(!editor.tap(Key::Delete));
    editor.expect("B", 1, 1);
    editor.move(Key::Home, 0, 1, true);
    editor.erase(Key::Delete, "", 0);
    REQUIRE(!editor.tap(Key::Backspace));
    REQUIRE(!editor.tap(Key::Delete));
    editor.expect("", 0, 0);
}

void control_and_command_select_all_paste() {
    for (const bool command : {false, true}) {
        Editor editor("Old phrase");
        REQUIRE(!editor.tap(Key::SelectAll, false, !command, command));
        editor.expect("Old phrase", 10, 0);
        editor.apply(editor.tap(Key::Paste, false, !command, command, "New_Name-2"),
                     "New_Name-2", 10);
        editor.move(Key::Home, 0, 0);
        editor.move(Key::Right, 1, 1);
        editor.move(Key::Right, 2, 1, true);
        editor.move(Key::Right, 3, 1, true);
        editor.apply(editor.tap(Key::Paste, false, !command, command, "XY"),
                     "NXY_Name-2", 3);

        // Replacing a range by the same bytes collapses the selection without
        // manufacturing a changed draft or an outstanding library handoff.
        editor.move(Key::Home, 0, 0);
        editor.move(Key::Right, 1, 0, true);
        REQUIRE(!editor.tap(Key::Paste, false, !command, command, "N"));
        editor.expect("NXY_Name-2", 1, 1);
        editor.type("Z", "NZXY_Name-2", 2);
    }
}

void invalid_events_preserve_the_complete_selection() {
    // Each contains a distinct forbidden condition. Prefixes/suffixes prove
    // rejection is whole-event, including the explicitly sized embedded NUL.
    const std::array<std::string, 6> rejected{{
        std::string("ok") + '\xC3' + '\xA9' + "tail",
        "ok\ntail",
        std::string("ok\0tail", 7),
        std::string(42, 'Q'), // Seven retained bytes would make 49.
        "valid/invalid",
        std::string("ok") + '\x7F' + "tail"
    }};
    for (const bool paste : {false, true}) {
        Editor editor("AlphaBeta");
        editor.move(Key::End, 9, 9);
        editor.move(Key::Left, 8, 9, true);
        editor.move(Key::Left, 7, 9, true);
        const auto original_action = editor.library.view().action_outcome;
        const auto original_reason = editor.library.view().action_reason;
        for (const auto& bytes : rejected) {
            const auto intent = paste ? editor.tap(Key::Paste, false, true, false, bytes) :
                editor.browser.text_input(bytes);
            REQUIRE(!intent);
            editor.expect("AlphaBeta", 7, 9);
            const auto view = editor.browser.view();
            REQUIRE(view.open && view.focus == Focus::Name && view.text_input_active);
            REQUIRE(!view.edit_reason.empty());
            REQUIRE(view.edit_reason.size() <= 256);
            REQUIRE(editor.library.view().action_outcome == original_action);
            REQUIRE(editor.library.view().action_reason == original_reason);
        }
        editor.type("Z", "AlphaBeZ", 8);
    }
}

void forty_eight_byte_replacement_and_empty_draft() {
    constexpr std::string_view first = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijkl";
    constexpr std::string_view second = "zyxwvutsrqponmlkjihgfedcba9876543210ABCDEFGHIJKL";
    REQUIRE(first.size() == 48 && second.size() == 48);
    Editor editor;
    editor.type(first, first, 48);
    REQUIRE(!editor.browser.text_input("Z"));
    editor.expect(first, 48, 48);
    REQUIRE(!editor.browser.view().edit_reason.empty());
    REQUIRE(!editor.tap(Key::SelectAll, false, true));
    editor.expect(first, 48, 0);
    editor.apply(editor.tap(Key::Paste, false, true, false, second), second, 48);
    editor.move(Key::Home, 0, 0);
    editor.move(Key::Right, 1, 0, true);
    REQUIRE(!editor.browser.text_input("QQ"));
    editor.expect(second, 1, 0);
    editor.type("Q", "Qyxwvutsrqponmlkjihgfedcba9876543210ABCDEFGHIJKL", 1);
    REQUIRE(!editor.tap(Key::SelectAll, false, true));
    editor.erase(Key::Backspace, "", 0);
    REQUIRE(!editor.browser.text_input(""));
    REQUIRE(!editor.tap(Key::Paste, false, true, false, ""));
    editor.expect("", 0, 0);
}

void authoritative_round_trip_and_pending_caret() {
    Editor editor("abcd");
    editor.move(Key::Right, 1, 1);
    editor.move(Key::Right, 2, 1, true);
    const auto pending = editor.browser.text_input("XYZ");
    REQUIRE(pending.has_value());
    REQUIRE(pending->kind == RegistrationBrowserIntentKind::SetName);
    REQUIRE(pending->name == "aXYZcd");
    editor.expect("abcd", 2, 1);
    REQUIRE(!editor.browser.text_input("K"));
    REQUIRE(!editor.tap(Key::Paste, false, true, false, "Q"));
    REQUIRE(!editor.tap(Key::Left));
    editor.click_name(0);
    editor.expect("abcd", 2, 1);
    editor.apply(pending, "aXYZcd", 4);

    REQUIRE(editor.library.set_name("q"));
    auto detached_copy = editor.library.view();
    editor.browser.observe(detached_copy);
    detached_copy.name_draft = "Detached modification";
    editor.expect("q", 1, 1);

    REQUIRE(editor.library.set_name("wxyz"));
    editor.browser.observe(editor.library.view());
    editor.expect("wxyz", 1, 1);
    const auto second = editor.browser.text_input("PQ");
    REQUIRE(second.has_value() && second->name == "wPQxyz");
    editor.expect("wxyz", 1, 1);
    // Even when the owner returns a different, shorter authoritative value,
    // observation must copy that value and clamp the pending caret to it.
    REQUIRE(editor.library.set_name("r"));
    editor.browser.observe(editor.library.view());
    editor.expect("r", 1, 1);
    editor.type("S", "rS", 2);

    REQUIRE(editor.library.set_name("ABCDE"));
    editor.browser.observe(editor.library.view());
    editor.move(Key::Home, 0, 0);
    editor.move(Key::End, 5, 0, true);
    REQUIRE(editor.library.set_name("XY"));
    editor.browser.observe(editor.library.view());
    editor.expect("XY", 2, 0);
    REQUIRE(editor.library.set_name(""));
    editor.browser.observe(editor.library.view());
    editor.expect("", 0, 0);
}

void clicked_name_uses_only_supplied_measured_offsets() {
    Editor editor("ABCDE", false);
    REQUIRE(!editor.browser.text_input("X"));
    REQUIRE(!editor.browser.text_input_active());
    editor.click_name(std::nullopt, false, true);
    REQUIRE(editor.browser.view().focus == Focus::Name);
    REQUIRE(editor.browser.text_input_active());
    editor.expect("ABCDE", 0, 0); // No guessed right-edge glyph offset.
    editor.move(Key::End, 5, 5);
    editor.click_name(2);
    editor.expect("ABCDE", 2, 2);
    editor.click_name(4, true);
    editor.expect("ABCDE", 4, 2);
    editor.click_name();
    editor.expect("ABCDE", 4, 2);
    editor.click_name(6);
    editor.expect("ABCDE", 4, 2);
    editor.click_name(std::numeric_limits<std::size_t>::max(), true);
    editor.expect("ABCDE", 4, 2);
    editor.click_name(0);
    editor.expect("ABCDE", 0, 0);
    editor.click_name(5, true);
    editor.expect("ABCDE", 5, 0);
}

void focus_close_and_reopen_retain_editor_state() {
    Editor editor("Draft 7");
    editor.move(Key::End, 7, 7);
    editor.move(Key::Left, 6, 7, true);
    REQUIRE(editor.library.set_save_scope(RegistrationScope::Performance));
    editor.browser.observe(editor.library.view());
    REQUIRE(!editor.tap(Key::Tab));
    REQUIRE(editor.browser.view().focus == Focus::SaveScope);
    REQUIRE(!editor.browser.text_input_active());
    REQUIRE(!editor.browser.text_input("X"));
    editor.expect("Draft 7", 6, 7);
    REQUIRE(!editor.tap(Key::Tab, true));
    REQUIRE(editor.browser.text_input_active());
    editor.expect("Draft 7", 6, 7);

    REQUIRE(editor.browser.close() == UiControlId{UiControlKind::Help});
    REQUIRE(!editor.browser.is_open() && !editor.browser.text_input_active());
    REQUIRE(!editor.browser.view().text_input_active);
    REQUIRE(!editor.browser.text_input("X"));
    editor.expect("Draft 7", 6, 7);
    REQUIRE(editor.browser.view().focus == Focus::Name);
    REQUIRE(editor.library.view().save_scope == RegistrationScope::Performance);

    editor.browser.open({UiControlKind::Expression});
    REQUIRE(editor.browser.is_open() && editor.browser.text_input_active());
    editor.expect("Draft 7", 6, 7);
    REQUIRE(editor.browser.view().library.save_scope == RegistrationScope::Performance);
    REQUIRE(!editor.tap(Key::Tab));
    REQUIRE(editor.browser.close() == UiControlId{UiControlKind::Expression});
    editor.browser.open({UiControlKind::Help});
    REQUIRE(editor.browser.view().focus == Focus::SaveScope);
    REQUIRE(!editor.browser.text_input_active());
    REQUIRE(!editor.tap(Key::Tab, true));
    REQUIRE(editor.browser.text_input_active());
    editor.expect("Draft 7", 6, 7);
}
} // namespace

int main() {
    struct TestCase { const char* name; void (*run)(); };
    const std::array<TestCase, 10> cases{{
        {"actual text and allowed draft bytes", actual_text_and_allowed_draft_bytes},
        {"incomplete draft versus final name", draft_edges_and_reserved_stems_remain_editable},
        {"caret navigation and selection collapse", caret_navigation_selection_and_collapse},
        {"Backspace, Delete and selected deletion", backspace_delete_and_selected_deletion},
        {"Control and Command selection/paste", control_and_command_select_all_paste},
        {"whole invalid text/paste rejection", invalid_events_preserve_the_complete_selection},
        {"48-byte replacement and empty draft", forty_eight_byte_replacement_and_empty_draft},
        {"authoritative draft and pending caret", authoritative_round_trip_and_pending_caret},
        {"optional measured click offsets", clicked_name_uses_only_supplied_measured_offsets},
        {"focus and close/reopen retention", focus_close_and_reopen_retain_editor_state}
    }};
    try {
        for (const auto& test : cases) {
            current_case = test.name;
            test.run();
            std::cout << "PASS " << current_case << '\n';
        }
    } catch (const std::exception& error) {
        std::cerr << "FAIL " << error.what() << '\n';
        return 1;
    }
    std::cout << "Standalone browser editor: " << cases.size() << " groups, " << checks
              << " public-API checks\n";
}
