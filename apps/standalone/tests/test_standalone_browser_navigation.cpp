#include "RegistrationBrowserModel.h"

#include <array>
#include <cmath>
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

// Independent public-API expectations from REGISTRATION_BROWSER_UI_CONTRACT
// sections 5--7. No production geometry, merge or admission helper supplies
// expected results. Native event routing and text/repeat ownership have their
// own suites; these tests exercise copied presentation and real LibraryModel
// selection without Session, SDL or filesystem effects.
namespace {
using namespace hammond;
using namespace hammond::standalone;
using Focus = RegistrationBrowserFocus;
using Key = RegistrationBrowserKey;
using Intent = RegistrationBrowserIntent;
using IntentKind = RegistrationBrowserIntentKind;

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

void near(float actual, double expected) {
    REQUIRE(std::isfinite(actual));
    REQUIRE(std::fabs(static_cast<double>(actual) - expected) <= 0.001);
}

void rect(const UiRect& actual, const UiRect& expected) {
    near(actual.x, expected.x);
    near(actual.y, expected.y);
    near(actual.width, expected.width);
    near(actual.height, expected.height);
}

UiPoint center(const UiRect& bounds) {
    return {bounds.x + bounds.width / 2.0F, bounds.y + bounds.height / 2.0F};
}

ControlSnapshot controls() {
    ControlSnapshot value;
    value.drawbars[0][0] = {8, 0, 1, 2, 3, 4, 5, 6, 7};
    value.drawbars[0][1] = {1, 2, 3, 4, 5, 6, 7, 8, 0};
    value.drawbars[1][0] = {2, 4, 6, 8, 0, 1, 3, 5, 7};
    value.drawbars[1][1] = {7, 5, 3, 1, 8, 6, 4, 2, 0};
    value.selected_banks = {DrawbarBank::B, DrawbarBank::A};
    value.route_enabled = {false, true};
    value.fixed_registrations = {FixedRegistration::DSharp, FixedRegistration::GSharp};
    value.pedal_drawbars = {6, 2};
    value.expression = 0.375;
    value.percussion = {true, PercussionHarmonic::Third,
        PercussionVolume::Soft, PercussionDecay::Fast};
    return value;
}

LibraryEntry entry(std::string name) {
    LibraryEntry value;
    value.name = std::move(name);
    value.key = value.name + ".b3registration";
    value.status = LibraryEntryStatus::Valid;
    value.controls = controls();
    return value;
}

// Fixed, finite presentation fixtures: zero-padded names already have the
// admitted lexical order. This does not call a scanner, sorter or name helper.
LibraryCatalog catalog(std::size_t count, bool invalid_ninth = false) {
    REQUIRE(count <= 128);
    LibraryCatalog value;
    value.status = count == 0 ? LibraryCatalogStatus::Empty : LibraryCatalogStatus::Ready;
    for (std::size_t index = 0; index < count; ++index) {
        const auto digits = std::to_string(index);
        value.entries.push_back(entry("Entry " + std::string(3 - digits.size(), '0') + digits));
    }
    value.candidate_count = count;
    value.directory_items = count;
    if (invalid_ninth) {
        REQUIRE(count >= 9);
        auto& row = value.entries[8];
        row.status = LibraryEntryStatus::InvalidPayload;
        row.controls.reset();
        row.reason = "Invalid controls; repair the saved file and refresh";
        value.invalid_entry_count = 1;
    }
    return value;
}

void publish(LibraryModel& library, LibraryCatalog value) {
    const auto refresh = library.request_refresh();
    REQUIRE(refresh.has_value());
    value.generation = refresh->generation;
    REQUIRE(library.replace_catalog(value));
    REQUIRE(!library.view().catalog_stale);
}

std::optional<Intent> tap(RegistrationBrowserModel& browser, Key key, bool shift = false) {
    const auto physical = static_cast<std::uint16_t>(40U + static_cast<unsigned>(key));
    const auto intent = browser.key({key, physical, true, false, shift});
    REQUIRE(!browser.key({key, physical, false, false, shift}));
    return intent;
}

std::optional<Intent> click(RegistrationBrowserModel& browser, UiPoint point) {
    const auto intent = browser.pointer({UiPointerKind::Down, point});
    REQUIRE(!browser.pointer({UiPointerKind::Up, point}));
    return intent;
}

void tabs_to(RegistrationBrowserModel& browser, Focus target) {
    for (unsigned step = 0; step < 7 && browser.view().focus != target; ++step) {
        REQUIRE(!tap(browser, Key::Tab));
    }
    REQUIRE(browser.view().focus == target);
}

void apply_selection(RegistrationBrowserModel& browser, LibraryModel& library,
                     const std::optional<Intent>& intent) {
    if (intent) {
        REQUIRE(intent->kind == IntentKind::SelectKey || intent->kind == IntentKind::SelectRelative);
        if (intent->kind == IntentKind::SelectKey) {
            (void)library.select(intent->key);
            REQUIRE(library.view().selected_key == intent->key);
        } else {
            REQUIRE(intent->relative_rows >= -8 && intent->relative_rows <= 8);
            (void)library.select_relative(intent->relative_rows);
        }
    }
    browser.observe(library.view());
    REQUIRE(!library.view().operation);
    REQUIRE(!library.view().current_reference);
}

void selected(const RegistrationBrowserModel& browser, const LibraryModel& library,
              std::size_t index, bool visible = true) {
    const auto state = library.view();
    REQUIRE(index < state.catalog.entries.size());
    REQUIRE(state.selected_key == state.catalog.entries[index].key);
    REQUIRE(browser.view().library.selected_key == state.selected_key);
    REQUIRE(browser.view().library.selected_preview.has_value());
    REQUIRE(browser.view().library.selected_preview->key == *state.selected_key);
    if (visible) {
        REQUIRE(browser.view().first_visible_row <= index);
        REQUIRE(index < browser.view().first_visible_row + 8);
    }
}

void seven_stops_and_disabled_actions() {
    RegistrationBrowserModel browser;
    LibraryModel library;
    publish(library, catalog(0));
    browser.observe(library.view());
    browser.open({UiControlKind::Help});
    constexpr std::array<Focus, 7> order{
        Focus::List, Focus::Name, Focus::SaveScope, Focus::SaveNew,
        Focus::Recall, Focus::Refresh, Focus::Close};
    REQUIRE(kRegistrationBrowserFocusCount == 7);
    REQUIRE(browser.view().focus == Focus::List);
    REQUIRE(!browser.view().save_new_availability.available);
    REQUIRE(!browser.view().recall_availability.available);
    REQUIRE(!browser.view().save_new_availability.reason.empty());
    REQUIRE(!browser.view().recall_availability.reason.empty());
    for (const auto target : order) {
        REQUIRE(browser.view().focus == target);
        REQUIRE(browser.text_input_active() == (target == Focus::Name));
        if (target == Focus::SaveNew || target == Focus::Recall) {
            REQUIRE(!tap(browser, Key::Enter));
            REQUIRE(!tap(browser, Key::Space));
        }
        REQUIRE(!tap(browser, Key::Tab));
    }
    REQUIRE(browser.view().focus == Focus::List);
    for (std::size_t index = order.size(); index > 0; --index) {
        REQUIRE(!tap(browser, Key::Tab, true));
        REQUIRE(browser.view().focus == order[index - 1]);
    }
    REQUIRE(browser.view().focus == Focus::List);

    // Refresh is read-only and remains available during a named operation.
    // The immutable pending target is independent of a newer catalog request.
    auto pending = library.view();
    pending.operation = LibraryOperationView{};
    pending.operation->operation_id = 41;
    pending.operation->target_key = "Pending.b3registration";
    pending.operation->target_name = "Pending";
    pending.operation->submitted_sequence = 5;
    pending.operation->phase = LibraryOperationPhase::AwaitingAcknowledgment;
    pending.operation->outcome = LibraryOutcome::Accepted;
    browser.observe(pending);
    tabs_to(browser, Focus::Refresh);
    REQUIRE(browser.view().refresh_availability.available);
    REQUIRE(!browser.view().refresh_availability.reason.empty());
    const auto keyboard_refresh = tap(browser, Key::Enter);
    REQUIRE(keyboard_refresh.has_value());
    REQUIRE(keyboard_refresh->kind == IntentKind::Refresh);
    const auto pointer_refresh = click(browser, center(browser.layout().refresh));
    REQUIRE(pointer_refresh.has_value());
    REQUIRE(pointer_refresh->kind == IntentKind::Refresh);
    REQUIRE(browser.view().library.operation->operation_id == 41);
    REQUIRE(browser.view().library.operation->target_key == "Pending.b3registration");
    REQUIRE(browser.view().focus == Focus::Refresh);
    REQUIRE(!tap(browser, Key::Tab));
    REQUIRE(browser.view().focus == Focus::Close);
}

void reopen_restores_browser_focus_and_returns_exact_instrument_identity() {
    LibraryModel library;
    publish(library, catalog(3));
    REQUIRE(library.set_name("Sunday warm"));
    REQUIRE(library.set_save_scope(RegistrationScope::Performance));
    RegistrationBrowserModel browser;
    browser.observe(library.view());
    constexpr UiControlId first{UiControlKind::ManualDrawbar, Manual::Lower, DrawbarBank::B, 8};
    constexpr UiControlId second{UiControlKind::PedalKey, Manual::Upper, DrawbarBank::A, 24};
    browser.open(first);
    REQUIRE(browser.view().focus == Focus::List);
    REQUIRE(browser.view().return_focus == first);
    tabs_to(browser, Focus::Name);
    REQUIRE(browser.text_input_active());
    REQUIRE(browser.close() == first);
    REQUIRE(!browser.is_open() && !browser.text_input_active());
    browser.open(second);
    REQUIRE(browser.view().focus == Focus::Name);
    REQUIRE(browser.view().return_focus == second);
    REQUIRE(browser.text_input_active());
    REQUIRE(browser.view().library.name_draft == "Sunday warm");
    REQUIRE(browser.view().library.save_scope == RegistrationScope::Performance);
    tabs_to(browser, Focus::SaveScope);
    REQUIRE(browser.close() == second);
    browser.open(first);
    REQUIRE(browser.view().focus == Focus::SaveScope);
    REQUIRE(!browser.text_input_active());
    const auto escape = tap(browser, Key::Escape);
    REQUIRE(escape && escape->kind == IntentKind::Close);
    REQUIRE(browser.close() == first);
    REQUIRE(!library.view().operation && !library.view().current_reference);
}

void list_navigation_selects_without_default_recall() {
    LibraryModel library;
    publish(library, catalog(20, true));
    RegistrationBrowserModel browser;
    browser.observe(library.view());
    browser.set_context({true, false, {}});
    browser.open();
    selected(browser, library, 0);
    struct Move { Key key; std::size_t index; };
    constexpr std::array<Move, 10> moves{{
        {Key::Down, 1}, {Key::PageDown, 9}, {Key::Up, 8},
        {Key::PageUp, 0}, {Key::End, 19}, {Key::Down, 19},
        {Key::PageUp, 11}, {Key::PageDown, 19}, {Key::Home, 0}, {Key::Up, 0}
    }};
    for (const auto& move : moves) {
        apply_selection(browser, library, tap(browser, move.key));
        selected(browser, library, move.index);
        REQUIRE(browser.view().focus == Focus::List);
        REQUIRE(!tap(browser, Key::Enter));
        REQUIRE(!tap(browser, Key::Space));
        if (move.index == 8) {
            REQUIRE(!browser.view().library.selected_preview->valid());
            REQUIRE(!browser.view().recall_availability.available);
        }
    }
    // Two distinct clicks on the same row are still only preview selection.
    for (unsigned click_index = 0; click_index < 2; ++click_index) {
        apply_selection(browser, library, click(browser, center(browser.layout().rows[3])));
        selected(browser, library, 3);
    }
    REQUIRE(!library.view().operation && !library.view().current_reference);
    REQUIRE(!library.view().controls_pending);
}

std::array<UiRect, 20> rectangles(const RegistrationBrowserLayout& layout) {
    return {layout.panel, layout.title, layout.close, layout.scan_summary,
        layout.list, layout.scrollbar, layout.scrollbar_thumb, layout.list_count,
        layout.preview, layout.result, layout.name_label, layout.scope_label,
        layout.name, layout.save_scope, layout.save_new, layout.refresh,
        layout.recall, layout.footer, layout.rows.front(), layout.rows.back()};
}

void geometry_at_admitted_sizes() {
    struct Size {
        float width, height;
        UiRect panel, list, preview;
    };
    constexpr std::array<Size, 4> sizes{{
        {960, 700, {32, 32, 896, 636}, {56, 128, 280, 320}, {356, 128, 548, 340}},
        {1280, 900, {120, 130, 1040, 640}, {144, 226, 328, 320}, {492, 226, 644, 344}},
        {1672, 941, {316, 150.5F, 1040, 640}, {340, 246.5F, 328, 320}, {688, 246.5F, 644, 344}},
        {8192, 8192, {3576, 3776, 1040, 640}, {3600, 3872, 328, 320}, {3948, 3872, 644, 344}}
    }};
    RegistrationBrowserModel browser;
    for (const auto& size : sizes) {
        REQUIRE(browser.resize(size.width, size.height));
        const auto& actual = browser.layout();
        const auto& b = size.panel;
        near(actual.width, size.width);
        near(actual.height, size.height);
        rect(actual.panel, b);
        rect(actual.list, size.list);
        rect(actual.preview, size.preview);
        rect(actual.title, {b.x + 24, b.y + 18, b.width - 160, 28});
        rect(actual.close, {b.x + b.width - 112, b.y + 16, 88, 32});
        rect(actual.scan_summary, {b.x + 24, b.y + 56, b.width - 48, 20});
        rect(actual.scrollbar, {size.list.x + size.list.width - 12, size.list.y, 12, 320});
        rect(actual.scrollbar_thumb, actual.scrollbar);
        rect(actual.list_count, {b.x + 24, b.y + 416, size.list.width, 20});
        rect(actual.result, {b.x + 24, b.y + b.height - 188, b.width - 48, 48});
        rect(actual.name, {b.x + 24, b.y + b.height - 110, b.width - 412, 32});
        rect(actual.save_scope, {b.x + b.width - 376, b.y + b.height - 110, 208, 32});
        rect(actual.save_new, {b.x + b.width - 156, b.y + b.height - 110, 132, 32});
        rect(actual.refresh, {b.x + 24, b.y + b.height - 54, 112, 32});
        rect(actual.recall, {b.x + b.width - 144, b.y + b.height - 54, 120, 32});
        rect(actual.footer, {b.x + 152, b.y + b.height - 54, b.width - 312, 32});
        near(actual.name_label.y, b.y + b.height - 132);
        near(actual.name_label.height, 16);
        near(actual.scope_label.y, b.y + b.height - 132);
        near(actual.scope_label.height, 16);
        REQUIRE(actual.rows.size() == 8);
        for (std::size_t row = 0; row < 8; ++row) {
            rect(actual.rows[row], {size.list.x, size.list.y + 40.0F * static_cast<float>(row),
                size.list.width - 12, 40});
        }
        const std::array<UiRect, 7> stops{actual.list, actual.name, actual.save_scope,
            actual.save_new, actual.recall, actual.refresh, actual.close};
        for (std::size_t index = 0; index < stops.size(); ++index) {
            const auto& a = stops[index];
            REQUIRE(a.width > 0 && a.height > 0);
            REQUIRE(a.x >= b.x && a.y >= b.y);
            REQUIRE(a.x + a.width <= b.x + b.width && a.y + a.height <= b.y + b.height);
            for (std::size_t other = index + 1; other < stops.size(); ++other) {
                const auto& c = stops[other];
                REQUIRE(a.x + a.width <= c.x || c.x + c.width <= a.x ||
                    a.y + a.height <= c.y || c.y + c.height <= a.y);
            }
        }
    }
}

void invalid_resize_preserves_layout_scroll_drag_and_identity() {
    LibraryModel library;
    publish(library, catalog(20));
    REQUIRE(library.set_name("Retained draft"));
    REQUIRE(library.set_save_scope(RegistrationScope::Performance));
    auto fixture = library.view();
    fixture.current_reference = LibraryCurrentReferenceView{
        "Current.b3registration", "Current", RegistrationScope::Registration,
        LibraryReferenceOrigin::Recall, true, true};
    fixture.operation = LibraryOperationView{};
    fixture.operation->operation_id = 73;
    fixture.operation->target_key = "Pending.b3registration";
    fixture.operation->target_name = "Pending";
    fixture.operation->submitted_sequence = 11;
    fixture.operation->phase = LibraryOperationPhase::AwaitingAcknowledgment;
    fixture.operation->outcome = LibraryOutcome::Accepted;
    RegistrationBrowserModel browser;
    browser.observe(fixture);
    browser.open({UiControlKind::ManualKey, Manual::Lower, DrawbarBank::A, 60});
    browser.wheel(center(browser.layout().list), 5);
    REQUIRE(browser.view().first_visible_row == 5);
    REQUIRE(!browser.pointer({UiPointerKind::Down, center(browser.layout().scrollbar_thumb)}));
    REQUIRE(browser.view().scrollbar_dragging);
    const auto before_layout = browser.layout();
    const auto before = browser.view();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    const std::array<UiPoint, 10> invalid{{
        {959, 700}, {960, 699}, {8193, 900}, {1280, 8193}, {0, 0},
        {-960, 700}, {nan, 900}, {1280, nan}, {inf, 900}, {1280, -inf}
    }};
    for (const auto size : invalid) {
        REQUIRE(!browser.resize(size.x, size.y));
        const auto actual_rectangles = rectangles(browser.layout());
        const auto expected_rectangles = rectangles(before_layout);
        for (std::size_t index = 0; index < actual_rectangles.size(); ++index) {
            rect(actual_rectangles[index], expected_rectangles[index]);
        }
        for (std::size_t row = 0; row < 8; ++row) rect(browser.layout().rows[row], before_layout.rows[row]);
        near(browser.layout().width, before_layout.width);
        near(browser.layout().height, before_layout.height);
        const auto after = browser.view();
        REQUIRE(after.open == before.open && after.focus == before.focus);
        REQUIRE(after.first_visible_row == before.first_visible_row);
        REQUIRE(after.scrollbar_dragging && after.return_focus == before.return_focus);
        REQUIRE(after.name_caret == before.name_caret && after.name_anchor == before.name_anchor);
        REQUIRE(after.text_input_active == before.text_input_active);
        REQUIRE(after.library.selected_key == before.library.selected_key);
        REQUIRE(after.library.name_draft == "Retained draft");
        REQUIRE(after.library.save_scope == RegistrationScope::Performance);
        REQUIRE(after.library.current_reference && after.library.current_reference->key == "Current.b3registration");
        REQUIRE(after.library.operation && after.library.operation->operation_id == 73);
    }
    REQUIRE(browser.resize(960, 700));
    REQUIRE(!browser.view().scrollbar_dragging);
    REQUIRE(browser.view().first_visible_row == 5);
    REQUIRE(browser.view().library.selected_key == before.library.selected_key);
    REQUIRE(browser.view().library.operation->operation_id == 73);
    REQUIRE(!browser.pointer({UiPointerKind::Up, {0, 0}}));
}

void eight_rows_and_half_open_pointer_edges() {
    LibraryModel library;
    publish(library, catalog(20));
    RegistrationBrowserModel browser;
    browser.observe(library.view());
    REQUIRE(browser.resize(960, 700));
    browser.open();
    for (std::size_t row = 0; row < 8; ++row) {
        const auto bounds = browser.layout().rows[row];
        apply_selection(browser, library, click(browser, {bounds.x, bounds.y}));
        selected(browser, library, row);
        apply_selection(browser, library, click(browser,
            {bounds.x + bounds.width - 0.01F, bounds.y + bounds.height - 0.01F}));
        selected(browser, library, row);
        if (row < 7) {
            apply_selection(browser, library, click(browser, {bounds.x, bounds.y + 40}));
            selected(browser, library, row + 1);
        }
    }
    const auto before = library.view().selected_key;
    const auto list = browser.layout().list;
    for (const auto point : std::array<UiPoint, 5>{{
            {list.x - 0.01F, list.y + 20}, {list.x, list.y - 0.01F},
            {list.x, list.y + 320}, {list.x + list.width, list.y + 20}, {0, 0}}}) {
        REQUIRE(!click(browser, point));
        REQUIRE(browser.view().library.selected_key == before);
    }
    // The shared right edge belongs to the scrollbar, never to a row hit.
    for (std::size_t row = 0; row < 8; ++row) {
        REQUIRE(!click(browser, {list.x + list.width - 12,
            list.y + 40.0F * static_cast<float>(row) + 20}));
        REQUIRE(browser.view().library.selected_key == before);
    }
    REQUIRE(!library.view().operation && !library.view().current_reference);
}

void wheel_moves_only_hovered_viewport() {
    LibraryModel library;
    publish(library, catalog(20));
    RegistrationBrowserModel browser;
    browser.observe(library.view());
    browser.open();
    const auto initial_key = library.view().selected_key;
    const auto list = browser.layout().list;
    browser.wheel(center(list), 3);
    REQUIRE(browser.view().first_visible_row == 3);
    browser.observe(library.view());
    REQUIRE(browser.view().first_visible_row == 3);
    browser.wheel(center(list), 1000);
    REQUIRE(browser.view().first_visible_row == 12);
    browser.wheel(center(list), -4);
    REQUIRE(browser.view().first_visible_row == 8);
    browser.wheel(center(list), -1000);
    REQUIRE(browser.view().first_visible_row == 0);
    browser.wheel(center(browser.layout().scrollbar), 5);
    REQUIRE(browser.view().first_visible_row == 5);
    for (const auto point : std::array<UiPoint, 5>{{
            center(browser.layout().preview), {0, 0},
            {list.x + list.width, list.y}, {list.x, list.y + 320},
            {std::numeric_limits<float>::quiet_NaN(), list.y}}}) {
        browser.wheel(point, 3);
        REQUIRE(browser.view().first_visible_row == 5);
    }
    for (const float steps : {0.0F, std::numeric_limits<float>::infinity(),
            -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        browser.wheel(center(list), steps);
        REQUIRE(browser.view().first_visible_row == 5);
    }
    REQUIRE(browser.view().library.selected_key == initial_key);
    REQUIRE(library.view().selected_key == initial_key);
    REQUIRE(browser.view().focus == Focus::List);
    REQUIRE(!browser.view().library.operation && !browser.view().library.current_reference);
    (void)browser.close();
    browser.wheel(center(list), 3);
    REQUIRE(browser.view().first_visible_row == 5);
}

void thumb_sizes_and_track_pages() {
    struct Count { std::size_t count; double height; std::size_t last; };
    constexpr std::array<Count, 5> counts{{
        {0, 320, 0}, {1, 320, 0}, {8, 320, 0}, {9, 2560.0 / 9.0, 1}, {128, 24, 120}
    }};
    for (const auto& count : counts) {
        LibraryModel library;
        publish(library, catalog(count.count));
        RegistrationBrowserModel browser;
        browser.observe(library.view());
        browser.open();
        const auto track = browser.layout().scrollbar;
        near(browser.layout().scrollbar_thumb.height, count.height);
        near(browser.layout().scrollbar_thumb.y, track.y);
        near(browser.layout().scrollbar_thumb.x, track.x);
        near(browser.layout().scrollbar_thumb.width, 12);
        if (count.count <= 8) {
            REQUIRE(!browser.pointer({UiPointerKind::Down, center(track)}));
            REQUIRE(!browser.view().scrollbar_dragging);
            REQUIRE(!browser.pointer({UiPointerKind::Move, {track.x + 6, track.y + 400}}));
            REQUIRE(browser.view().first_visible_row == 0);
            REQUIRE(!browser.pointer({UiPointerKind::Up, center(track)}));
        }
        browser.wheel(center(track), 1000);
        REQUIRE(browser.view().first_visible_row == count.last);
        near(browser.layout().scrollbar_thumb.y, track.y + 320 - count.height);
        REQUIRE(browser.layout().scrollbar_thumb.y + browser.layout().scrollbar_thumb.height <=
            track.y + track.height + 0.001F);
    }

    LibraryModel library;
    publish(library, catalog(20));
    RegistrationBrowserModel browser;
    browser.observe(library.view());
    browser.open();
    const auto track = browser.layout().scrollbar;
    const auto selected_key = library.view().selected_key;
    near(browser.layout().scrollbar_thumb.height, 128);
    for (const auto expected : {8U, 12U}) {
        REQUIRE(!click(browser, {track.x + 6, track.y + 319}));
        REQUIRE(browser.view().first_visible_row == expected);
        REQUIRE(!browser.view().scrollbar_dragging);
        near(browser.layout().scrollbar_thumb.y, track.y + 16.0F * static_cast<float>(expected));
    }
    for (const auto expected : {4U, 0U}) {
        REQUIRE(!click(browser, {track.x + 6, track.y}));
        REQUIRE(browser.view().first_visible_row == expected);
        REQUIRE(!browser.view().scrollbar_dragging);
    }
    REQUIRE(browser.view().library.selected_key == selected_key);
}

void scrollbar_drag_rounds_clamps_and_ends_on_resize() {
    LibraryModel library;
    publish(library, catalog(20));
    RegistrationBrowserModel browser;
    browser.observe(library.view());
    browser.open();
    const auto track = browser.layout().scrollbar;
    const auto selected_key = library.view().selected_key;
    const UiPoint grab{track.x + 6, track.y + 10};
    REQUIRE(!browser.pointer({UiPointerKind::Down, grab}));
    REQUIRE(browser.view().scrollbar_dragging);
    struct Drag { float row_position; std::size_t first; };
    constexpr std::array<Drag, 6> drags{{
        {4, 4}, {4.49F, 4}, {4.51F, 5}, {50, 12}, {-50, 0}, {7, 7}
    }};
    // For 20 rows: 12 possible starting offsets and 192 units of travel,
    // hence exactly 16 units per row, independent of the model's geometry code.
    for (const auto& drag : drags) {
        REQUIRE(!browser.pointer({UiPointerKind::Move,
            {track.x + 6, track.y + 10 + 16 * drag.row_position}}));
        REQUIRE(browser.view().first_visible_row == drag.first);
        near(browser.layout().scrollbar_thumb.y, track.y + 16.0F * static_cast<float>(drag.first));
        REQUIRE(browser.view().library.selected_key == selected_key);
    }
    REQUIRE(browser.resize(960, 700));
    REQUIRE(!browser.view().scrollbar_dragging);
    REQUIRE(browser.view().first_visible_row == 7);
    REQUIRE(!browser.pointer({UiPointerKind::Move, {0, 0}}));
    REQUIRE(browser.view().first_visible_row == 7);
    REQUIRE(!browser.pointer({UiPointerKind::Up, {0, 0}}));
    REQUIRE(!browser.close_scrollbar_drag());
    REQUIRE(!browser.pointer({UiPointerKind::Down, center(browser.layout().scrollbar_thumb)}));
    REQUIRE(browser.view().scrollbar_dragging);
    REQUIRE(browser.close_scrollbar_drag());
    REQUIRE(!browser.close_scrollbar_drag());
    REQUIRE(!browser.pointer({UiPointerKind::Up, {0, 0}}));

    // A copied catalog can shrink while a scrollbar gesture is in progress.
    // Its new eight-row bound must win over the old drag's travel range.
    browser.wheel(center(browser.layout().list), 1000);
    REQUIRE(browser.view().first_visible_row == 12);
    REQUIRE(!browser.pointer({UiPointerKind::Down, center(browser.layout().scrollbar_thumb)}));
    publish(library, catalog(8));
    browser.observe(library.view());
    REQUIRE(browser.view().first_visible_row == 0);
    rect(browser.layout().scrollbar_thumb, browser.layout().scrollbar);
    REQUIRE(!browser.pointer({UiPointerKind::Move, {0, 8192}}));
    REQUIRE(browser.view().first_visible_row == 0);
    REQUIRE(!browser.pointer({UiPointerKind::Up, {0, 8192}}));
    REQUIRE(!browser.view().scrollbar_dragging);
    REQUIRE(browser.view().library.selected_key == selected_key);
    REQUIRE(!library.view().operation && !library.view().current_reference);
}

void refreshed_catalog_preserves_key_and_reconciles_scroll() {
    LibraryModel library;
    auto original = catalog(20);
    publish(library, original);
    REQUIRE(library.set_name("Keep this draft"));
    REQUIRE(library.set_save_scope(RegistrationScope::Performance));
    REQUIRE(library.select("Entry 015.b3registration"));
    RegistrationBrowserModel browser;
    browser.observe(library.view());
    browser.open();
    browser.wheel(center(browser.layout().list), 1000);
    REQUIRE(browser.view().first_visible_row == 12);
    tabs_to(browser, Focus::Name);

    auto inserted = original;
    inserted.entries.insert(inserted.entries.begin(), entry("Ahead"));
    inserted.candidate_count = 21;
    inserted.directory_items = 21;
    publish(library, inserted);
    browser.observe(library.view());
    selected(browser, library, 16);
    REQUIRE(browser.view().focus == Focus::Name);
    REQUIRE(browser.view().library.name_draft == "Keep this draft");
    REQUIRE(browser.view().library.save_scope == RegistrationScope::Performance);

    auto smaller = original;
    smaller.entries = {original.entries[14], original.entries[15], original.entries[16], original.entries[17]};
    smaller.candidate_count = 4;
    smaller.directory_items = 4;
    publish(library, smaller);
    browser.observe(library.view());
    selected(browser, library, 1);
    REQUIRE(browser.view().first_visible_row == 0);
    rect(browser.layout().scrollbar_thumb, browser.layout().scrollbar);
    REQUIRE(browser.view().focus == Focus::Name);

    publish(library, catalog(0));
    browser.observe(library.view());
    REQUIRE(!browser.view().library.selected_key && !browser.view().library.selected_preview);
    REQUIRE(browser.view().first_visible_row == 0);
    REQUIRE(!click(browser, center(browser.layout().rows[0])));
    REQUIRE(!browser.view().recall_availability.available);
    publish(library, catalog(9));
    browser.observe(library.view());
    REQUIRE(!browser.view().library.selected_key);
    // Refresh does not silently replace a previously removed selection.
    tabs_to(browser, Focus::List);
    apply_selection(browser, library, tap(browser, Key::Down));
    selected(browser, library, 0);
    near(browser.layout().scrollbar_thumb.height, 2560.0 / 9.0);
    REQUIRE(browser.view().library.name_draft == "Keep this draft");
    REQUIRE(!library.view().operation && !library.view().current_reference);
}
} // namespace

int main() {
    struct Test { std::string_view name; void (*run)(); };
    const std::array<Test, 10> tests{{
        {"seven stops include disabled actions", seven_stops_and_disabled_actions},
        {"reopen focus and exact return identity", reopen_restores_browser_focus_and_returns_exact_instrument_identity},
        {"list navigation never defaults to Recall", list_navigation_selects_without_default_recall},
        {"literal geometry at four admitted sizes", geometry_at_admitted_sizes},
        {"invalid resize is transactional", invalid_resize_preserves_layout_scroll_drag_and_identity},
        {"eight rows and half-open pointer edges", eight_rows_and_half_open_pointer_edges},
        {"wheel viewport and selection separation", wheel_moves_only_hovered_viewport},
        {"thumb bounds and track pages", thumb_sizes_and_track_pages},
        {"drag rounding, clamps and resize", scrollbar_drag_rounds_clamps_and_ends_on_resize},
        {"catalog identity and viewport reconciliation", refreshed_catalog_preserves_key_and_reconciles_scroll}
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
    std::cout << "Standalone browser navigation: " << tests.size() << " groups, "
        << checks << " checks (public browser and LibraryModel APIs)\n";
}
