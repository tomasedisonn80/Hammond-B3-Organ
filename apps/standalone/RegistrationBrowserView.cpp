#include "RegistrationBrowserView.h"
#include "Drawing.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>

namespace hammond::standalone {
namespace {

constexpr float kBodySize = 13.0F;
constexpr float kNameSize = 14.0F;
constexpr float kNameInset = 10.0F;
constexpr UiColor kPlate{19, 21, 20};
constexpr UiColor kText{242, 231, 207};
constexpr UiColor kSecondary{192, 187, 173};
constexpr UiColor kEdge{109, 99, 80};
constexpr UiColor kSelected{61, 50, 33};
constexpr UiColor kSuccess{172, 210, 157};
constexpr UiColor kWarning{245, 191, 105};
constexpr UiColor kError{255, 170, 145};

[[nodiscard]] UiRect inset(UiRect rect, float amount) noexcept {
    return {rect.x + amount, rect.y + amount,
            std::max(0.0F, rect.width - 2.0F * amount),
            std::max(0.0F, rect.height - 2.0F * amount)};
}

[[nodiscard]] std::string single_line(std::string_view text) {
    std::string result(text);
    for (char& character : result) {
        if (static_cast<unsigned char>(character) < 32U || character == '\x7f')
            character = ' ';
    }
    return result;
}

[[nodiscard]] std::size_t fitting_prefix(Drawing& drawing, std::string_view text,
                                        float width, float size) {
    std::size_t first = 0;
    std::size_t last = text.size();
    while (first < last) {
        const auto middle = first + (last - first + 1) / 2;
        if (drawing.text_width(text.substr(0, middle), size) <= width) first = middle;
        else last = middle - 1;
    }
    return first;
}

// Only rows, the library folder and bounded status summaries ellipsize. Names
// in the selected preview and result band have complete allocations below.
void text_line(Drawing& drawing, std::string_view value, UiRect bounds,
               float size, UiColor color) {
    if (bounds.width <= 0.0F || bounds.height < size) return;
    auto text = single_line(value);
    if (drawing.text_width(text, size) > bounds.width) {
        const float remaining = bounds.width - drawing.text_width("...", size);
        text.resize(fitting_prefix(drawing, text, std::max(0.0F, remaining), size));
        text += "...";
    }
    drawing.text(text, bounds.x, bounds.y, size, color);
}

void wrapped(Drawing& drawing, std::string_view value, UiRect bounds,
             float size, float line_height, UiColor color, bool complete = false) {
    if (bounds.width <= 0.0F || bounds.height < size) return;
    const auto clean = single_line(value);
    std::string_view remainder(clean);
    const auto lines = static_cast<std::size_t>(std::floor(bounds.height / line_height));
    for (std::size_t row = 0; row < lines && !remainder.empty(); ++row) {
        const UiRect line{bounds.x, bounds.y + static_cast<float>(row) * line_height,
                          bounds.width, line_height};
        if (drawing.text_width(remainder, size) <= bounds.width) {
            drawing.text(remainder, line.x, line.y, size, color);
            return;
        }
        if (row + 1 == lines && !complete) {
            text_line(drawing, remainder, line, size, color);
            return;
        }
        std::size_t count = fitting_prefix(drawing, remainder, bounds.width, size);
        if (count == 0) return;
        if (!complete) {
            const auto space = remainder.substr(0, count).find_last_of(' ');
            if (space != std::string_view::npos && space > count / 2) count = space + 1;
        }
        // Complete names/diagnostics use the maximal measured prefix. Moving
        // to an earlier word boundary could otherwise need an extra line.
        drawing.text(remainder.substr(0, count), line.x, line.y, size, color);
        remainder.remove_prefix(count);
    }
}

void focus_ring(Drawing& drawing, UiRect bounds) {
    drawing.outline(inset(bounds, 3.0F), kUiFocusCyan, 2.0F);
}

void button(Drawing& drawing, UiRect bounds, std::string_view label,
            bool enabled, bool focused, bool flat, bool primary = false) {
    const UiColor fill = enabled && primary ? UiColor{68, 54, 33} : UiColor{39, 42, 39};
    if (flat) drawing.rect(bounds, fill);
    else {
        drawing.rect(bounds, {11, 12, 11});
        drawing.gradient(inset(bounds, 1.0F), fill,
                         enabled && primary ? UiColor{47, 38, 25} : UiColor{27, 29, 27});
    }
    drawing.outline(bounds, enabled ? kUiBrass : kEdge);
    const float width = drawing.text_width(label, 12.0F);
    drawing.text(label, bounds.x + (bounds.width - width) / 2.0F,
                 bounds.y + 8.0F, 12.0F, enabled ? kText : kSecondary);
    if (focused) focus_ring(drawing, bounds);
}

[[nodiscard]] std::string_view short_scope(RegistrationScope scope) noexcept {
    return scope == RegistrationScope::Registration ? "R" :
        scope == RegistrationScope::Performance ? "P" : "?";
}

[[nodiscard]] std::string_view scope_label(RegistrationScope scope) noexcept {
    return scope == RegistrationScope::Registration ? "Registration" :
        scope == RegistrationScope::Performance ? "Performance" : "Invalid scope";
}

[[nodiscard]] std::string_view entry_status(LibraryEntryStatus status) noexcept {
    switch (status) {
    case LibraryEntryStatus::Valid: return "valid";
    case LibraryEntryStatus::Ambiguous: return "ambiguous name";
    case LibraryEntryStatus::InvalidPayload: return "invalid controls";
    case LibraryEntryStatus::TooLarge: return "file too large";
    case LibraryEntryStatus::NotRegularFile: return "not a regular file";
    case LibraryEntryStatus::Unavailable: return "unavailable";
    case LibraryEntryStatus::InvalidKey: return "invalid name";
    }
    return "invalid entry";
}

[[nodiscard]] bool unsuccessful(LibraryOutcome outcome) noexcept {
    return outcome != LibraryOutcome::None && outcome != LibraryOutcome::Accepted &&
        outcome != LibraryOutcome::Applied && outcome != LibraryOutcome::Saved &&
        outcome != LibraryOutcome::SavedWithWarning;
}

[[nodiscard]] std::string_view outcome_category(LibraryOutcome outcome) noexcept {
    switch (outcome) {
    case LibraryOutcome::Busy: return "Operation pending";
    case LibraryOutcome::InvalidInput: return "Invalid input";
    case LibraryOutcome::CatalogUnavailable: return "Library unavailable";
    case LibraryOutcome::NoSelection: return "No selection";
    case LibraryOutcome::InvalidEntry: return "Invalid entry";
    case LibraryOutcome::EntryChanged: return "Entry changed; review and Recall again";
    case LibraryOutcome::NoAudio: return "Audio unavailable";
    case LibraryOutcome::SnapshotUnavailable: return "Fresh audio state unavailable";
    case LibraryOutcome::NoAcknowledgedControls: return "Controls not acknowledged";
    case LibraryOutcome::Rejected: return "Request rejected";
    case LibraryOutcome::Superseded: return "Superseded by newer controls";
    case LibraryOutcome::Unconfirmed: return "Acknowledgment unconfirmed";
    case LibraryOutcome::Cancelled: return "Operation cancelled";
    case LibraryOutcome::Exhausted: return "Named operations unavailable";
    case LibraryOutcome::SaveFailed: return "Save failed";
    case LibraryOutcome::StaleResult: return "Stale result refused";
    case LibraryOutcome::ProtocolError: return "Operation protocol error";
    case LibraryOutcome::SavedWithWarning: return "Saved with warning";
    case LibraryOutcome::Applied: return "Applied";
    case LibraryOutcome::Saved: return "Saved / current";
    case LibraryOutcome::Accepted: return "Request accepted";
    case LibraryOutcome::None: return "No named operation";
    }
    return "Operation unavailable";
}

[[nodiscard]] std::string concise_unavailable(
    const RegistrationBrowserActionAvailability& action, bool recall) {
    switch (action.outcome) {
    case LibraryOutcome::Busy: return "A named operation is already pending.";
    case LibraryOutcome::CatalogUnavailable:
        if (!recall && !action.reason.empty()) return single_line(action.reason);
        return "Refresh the library first.";
    case LibraryOutcome::NoSelection: return "Select an entry first.";
    case LibraryOutcome::InvalidEntry: return "Selected entry is invalid; see its preview.";
    case LibraryOutcome::EntryChanged: return "Review the changed preview, then Recall again.";
    case LibraryOutcome::NoAudio:
        return recall ? "Start audio to recall." : "Prepare audio controls before saving.";
    case LibraryOutcome::SnapshotUnavailable: return "Waiting for a fresh audio snapshot.";
    case LibraryOutcome::NoAcknowledgedControls: return "Controls need a confirmed acknowledgment.";
    case LibraryOutcome::Exhausted: return "Named operation tracking is exhausted.";
    default: break;
    }
    return action.reason.empty() ? "Action is unavailable." : single_line(action.reason);
}

[[nodiscard]] std::string operation_heading(const LibraryOperationView& operation) {
    const bool recall = operation.kind == LibraryOperationKind::Recall;
    std::string heading;
    if (operation.phase != LibraryOperationPhase::Finished) {
        heading = recall ? "Pending recall" : "Pending save";
    } else {
        switch (operation.outcome) {
        case LibraryOutcome::Applied: heading = "Applied"; break;
        case LibraryOutcome::Saved: heading = "Saved / current"; break;
        case LibraryOutcome::SavedWithWarning: heading = "Saved with warning"; break;
        case LibraryOutcome::Unconfirmed:
            heading = recall ? "Recall unconfirmed" : "Save cancelled"; break;
        case LibraryOutcome::Superseded:
            heading = recall ? "Recall superseded" : "Save superseded"; break;
        case LibraryOutcome::Cancelled:
            heading = recall ? "Recall cancelled" : "Save cancelled"; break;
        default: heading = recall ? "Recall failed" : "Save failed"; break;
        }
    }
    heading += " (";
    heading += short_scope(operation.target_scope);
    heading += "): ";
    heading += operation.target_name;
    return heading;
}

[[nodiscard]] UiColor operation_color(const LibraryOperationView& operation) noexcept {
    if (operation.phase != LibraryOperationPhase::Finished) return kWarning;
    if (operation.outcome == LibraryOutcome::Applied || operation.outcome == LibraryOutcome::Saved)
        return kSuccess;
    if (operation.outcome == LibraryOutcome::SavedWithWarning ||
        operation.outcome == LibraryOutcome::Unconfirmed ||
        operation.outcome == LibraryOutcome::Superseded ||
        operation.outcome == LibraryOutcome::Cancelled) return kWarning;
    return kError;
}

void paint_summary(Drawing& drawing, const RegistrationBrowserLayout& layout,
                   const RegistrationBrowserViewState& view) {
    const auto& library = view.library;
    std::string summary;
    UiColor color = kSecondary;
    if (library.catalog_stale || !library.catalog.complete()) {
        summary = library.catalog.entries.empty() ? "Library unavailable" : "Refresh incomplete";
        if (library.last_scan_status == LibraryCatalogStatus::CapacityExceeded)
            summary += " / library capacity exceeded";
        else if (library.last_scan_status == LibraryCatalogStatus::InvalidRoot)
            summary += " / invalid library directory";
        summary += " / " + std::to_string(library.catalog.entries.size()) +
            " retained entries are stale / Recall unavailable";
        color = kWarning;
    } else if (library.last_scan_status == LibraryCatalogStatus::MissingDirectory) {
        summary = "Library directory is missing / Save new may create it / No saved entries";
    } else {
        summary = "Library ready / " + std::to_string(library.catalog.candidate_count) +
            " candidates / " + std::to_string(library.catalog.invalid_entry_count) +
            " invalid / " + std::to_string(library.catalog.ambiguous_entry_count) +
            " ambiguous / " + std::to_string(library.catalog.invalid_name_count) + " names omitted";
        if (library.catalog.warning_count() != 0) color = kWarning;
    }
    text_line(drawing, summary, layout.scan_summary, 12.5F, color);
    std::string folder = "Library folder: ";
    folder += view.library_root_display.empty() ? "Unavailable" : view.library_root_display;
    text_line(drawing, folder,
              {layout.panel.x + 24.0F, layout.panel.y + 76.0F,
               layout.panel.width - 48.0F, 16.0F}, 12.0F, kSecondary);
}

void paint_list(Drawing& drawing, const RegistrationBrowserLayout& layout,
                const RegistrationBrowserViewState& view, bool flat) {
    const auto& library = view.library;
    drawing.rect(layout.list, {15, 17, 16});
    drawing.outline(layout.list, kEdge);
    const auto count = std::min(library.catalog.entries.size(), kRegistrationLibraryMaxEntries);
    const auto first = std::min(view.first_visible_row,
        count > kRegistrationBrowserVisibleRows ? count - kRegistrationBrowserVisibleRows : 0);
    bool focused_selection = false;
    for (std::size_t slot = 0; slot < layout.rows.size(); ++slot) {
        const auto& bounds = layout.rows[slot];
        const auto index = first + slot;
        if (index >= count) continue;
        const auto& entry = library.catalog.entries[index];
        const bool selected = library.selected_key && entry.key == *library.selected_key;
        if (selected) {
            if (flat) drawing.rect(inset(bounds, 1.0F), kSelected);
            else drawing.gradient(inset(bounds, 1.0F), kSelected, {42, 36, 27});
            drawing.rect({bounds.x + 1.0F, bounds.y + 1.0F, 3.0F, bounds.height - 2.0F}, kUiBrass);
            drawing.text(">", bounds.x + 9.0F, bounds.y + 9.0F, 14.0F, kUiBrass);
        } else if (slot % 2 != 0) {
            drawing.rect(inset(bounds, 1.0F), {23, 25, 23});
        }
        text_line(drawing, entry.name,
                  {bounds.x + 24.0F, bounds.y + 3.0F, bounds.width - 32.0F, 18.0F},
                  14.0F, kText);
        std::string detail(scope_label(entry.scope));
        if (!entry.valid()) detail += " / " + std::string(entry_status(entry.status));
        if (library.catalog_stale) detail += " / stale";
        text_line(drawing, detail,
                  {bounds.x + 24.0F, bounds.y + 22.0F, bounds.width - 32.0F, 15.0F},
                  11.5F, !entry.valid() || library.catalog_stale ? kWarning : kSecondary);
        if (selected && view.focus == RegistrationBrowserFocus::List) {
            focus_ring(drawing, bounds);
            focused_selection = true;
        }
    }
    if (count == 0) {
        wrapped(drawing, library.catalog_stale ? "Library unavailable. Use Refresh to try again." :
                "No saved entries. Enter a name below to save current controls.",
                {layout.list.x + 18.0F, layout.list.y + 22.0F,
                 layout.list.width - 44.0F, 126.0F}, kBodySize, 20.0F, kSecondary);
    }
    drawing.rect(layout.scrollbar, {10, 12, 11});
    drawing.rect(inset(layout.scrollbar_thumb, 2.0F),
                 view.scrollbar_dragging ? kUiFocusCyan : count > kRegistrationBrowserVisibleRows ?
                     kUiBrass : UiColor{91, 94, 85});
    if (view.focus == RegistrationBrowserFocus::List && !focused_selection)
        focus_ring(drawing, layout.list);
    const auto end = std::min(count, first + kRegistrationBrowserVisibleRows);
    const std::string range = count == 0 ? "0 entries" :
        std::to_string(first + 1) + "-" + std::to_string(end) + " of " + std::to_string(count) + " entries";
    text_line(drawing, range + " / selection previews", layout.list_count, 12.0F, kSecondary);
}

[[nodiscard]] std::string bank_string(const DrawbarPositions& values) {
    std::string result;
    result.reserve(values.size());
    for (const auto value : values) result += value <= 8 ? static_cast<char>('0' + value) : '?';
    return result;
}

[[nodiscard]] std::string manual_detail(const ControlSnapshot& controls, std::size_t manual) {
    std::string result = manual == 0 ? "Upper: " : "Lower: ";
    result += controls.route_enabled[manual] ? "route On" : "route Cancelled";
    result += " / remembered bank ";
    result += controls.selected_banks[manual] == DrawbarBank::A ? "A" : "B";
    result += " / fixed ";
    result += controls.fixed_registrations[manual] == FixedRegistration::None ? "None" :
        fixed_registration_label(controls.fixed_registrations[manual]);
    return result;
}

[[nodiscard]] std::string expression_value(double value) {
    std::array<char, 64> buffer{};
    const auto converted = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value,
        std::chars_format::general, std::numeric_limits<double>::max_digits10);
    if (converted.ec != std::errc{}) return "unavailable";
    return std::string(buffer.data(), converted.ptr);
}

void paint_preview(Drawing& drawing, const RegistrationBrowserLayout& layout,
                   const RegistrationBrowserViewState& view) {
    const auto& library = view.library;
    const auto& bounds = layout.preview;
    const float x = bounds.x + 14.0F;
    const float width = bounds.width - 28.0F;
    const auto row = [x, width, bounds](float y, float height = 18.0F) {
        return UiRect{x, bounds.y + y, width, height};
    };
    drawing.rect(bounds, kPlate);
    drawing.outline(bounds, kEdge);
    if (!library.selected_key || !library.selected_preview ||
        library.selected_preview->key != *library.selected_key) {
        const bool unavailable = library.catalog_stale || !library.catalog.complete();
        drawing.text(unavailable ? "Library unavailable" : "Browse registrations",
                     x, bounds.y + 20.0F, 22.0F, kText, TextFace::Serif);
        wrapped(drawing, unavailable ? library.last_scan_reason :
                library.catalog.entries.empty() ?
                    "No saved entries. Enter a name to save current controls." :
                    "Select an entry to inspect its saved controls. Selection does not recall it.",
                row(62.0F, 144.0F), kBodySize, 18.0F,
                unavailable ? kWarning : kSecondary, true);
        wrapped(drawing, unavailable ?
                "Resolve the library directory or capacity problem, then use Refresh." :
                "Registration recall keeps expression at its current value. Performance recall includes saved expression.",
                row(222.0F, 54.0F), kBodySize, 18.0F, kSecondary);
        text_line(drawing, "Save new creates a new file; existing files are preserved.",
                  row(300.0F), kBodySize, kSecondary);
        return;
    }

    const auto& entry = *library.selected_preview;
    const bool same_reference_name = library.current_reference &&
        library.current_reference->key == entry.key;
    drawing.text(same_reference_name ? "SELECTED PREVIEW - RECALL TO APPLY" :
                 "SELECTED - NOT RECALLED", x, bounds.y + 10.0F, 11.0F, kUiBrass);
    // At the minimum 520-unit text width, even forty-eight widest admitted
    // Sans glyphs at size 18 fit in these two complete 22-unit lines.
    wrapped(drawing, entry.name, row(28.0F, 44.0F), 18.0F, 22.0F, kText, true);
    const std::string scope = entry.scope == RegistrationScope::Performance ?
        "Performance - current controls" : std::string(scope_label(entry.scope));
    text_line(drawing, scope, row(76.0F), 14.0F, kUiBrass);

    if (!entry.valid() || !is_valid_registration_scope(entry.scope) ||
        !is_valid_control_snapshot(*entry.controls)) {
        text_line(drawing, "Cannot recall: " + std::string(entry.status == LibraryEntryStatus::Valid ?
                      "invalid controls" : entry_status(entry.status)),
                  row(104.0F), 14.0F, kError);
        const std::string_view reason = entry.reason.empty() ?
            "The selected entry does not contain valid saved controls." : std::string_view(entry.reason);
        // The copied diagnostic is bounded to 256 bytes; eight lines at the
        // minimum width retain all admitted glyphs, even without word breaks.
        wrapped(drawing, reason, row(132.0F, 144.0F), kBodySize, 18.0F, kText, true);
        wrapped(drawing, "Correct or replace this file outside the browser, then Refresh. No controls have been recalled by selecting it.",
                row(290.0F, 36.0F), kBodySize, 18.0F, kSecondary);
        return;
    }

    const auto& controls = *entry.controls;
    const std::string expression = entry.scope == RegistrationScope::Registration ?
        "Expression stays at its current value." :
        "Includes expression: " + expression_value(controls.expression) + " (saved normalized gain).";
    text_line(drawing, expression, row(96.0F), kBodySize, kText);
    drawing.rect({x, bounds.y + 120.0F, width, 1.0F}, {66, 64, 54});
    for (std::size_t manual = 0; manual < kManualCount; ++manual) {
        const float y = manual == 0 ? 130.0F : 176.0F;
        text_line(drawing, manual_detail(controls, manual), row(y), kBodySize, kText);
        const std::string banks = "A  " + bank_string(controls.drawbars[manual][0]) +
            "       B  " + bank_string(controls.drawbars[manual][1]);
        text_line(drawing, banks, row(y + 20.0F), 14.0F, kUiBrass);
    }
    text_line(drawing, "Pedals: nominal mixture 1 = " + std::to_string(controls.pedal_drawbars[0]) +
              " / mixture 2 = " + std::to_string(controls.pedal_drawbars[1]),
              row(222.0F), kBodySize, kText);
    const auto& percussion = controls.percussion;
    const std::string percussion_text = std::string("Percussion: ") + (percussion.enabled ? "On" : "Off") +
        " / " + (percussion.harmonic == PercussionHarmonic::Second ? "2nd" : "3rd") +
        " / " + (percussion.volume == PercussionVolume::Normal ? "Normal" : "Soft") +
        " / " + (percussion.decay == PercussionDecay::Slow ? "Slow decay" : "Fast decay");
    text_line(drawing, percussion_text, row(242.0F), kBodySize, kText);
    drawing.text("Not stored: notes/history, devices/MIDI, editor/focus/view,",
                 x, bounds.y + 272.0F, kBodySize, kSecondary);
    drawing.text("output trim, specimen profile or scanner/rotary/mic settings.",
                 x, bounds.y + 290.0F, kBodySize, kSecondary);
    const std::string recall = view.recall_availability.available ?
        "Selection previews. Recall applies this entry." :
        "Recall unavailable: " + concise_unavailable(view.recall_availability, true);
    text_line(drawing, recall, row(316.0F), kBodySize,
              view.recall_availability.available ? kSecondary : kWarning);
}

void paint_result(Drawing& drawing, const RegistrationBrowserLayout& layout,
                  const RegistrationBrowserViewState& view) {
    const auto& library = view.library;
    drawing.rect(layout.result, {14, 17, 15});
    drawing.outline(layout.result, {86, 84, 70});
    const float x = layout.result.x + 12.0F;
    const float width = layout.result.width - 24.0F;
    std::string current = "Current: no named reference";
    if (library.current_reference) {
        const auto& reference = *library.current_reference;
        current = "Current (" + std::string(short_scope(reference.scope)) + "): " + reference.name;
        if (reference.modified) current += " / Modified";
        if (reference.missing) current += " / Source missing";
    }
    // A fixed size-12 line fits the complete 48-byte name plus both current
    // qualifiers at the 960x700 minimum. Scope tags are explained by the title.
    drawing.text(current, x, layout.result.y + 5.0F, 12.0F, kText);
    if (library.operation) {
        drawing.text(operation_heading(*library.operation), x, layout.result.y + 25.0F,
                     kBodySize, operation_color(*library.operation));
    } else {
        const std::string status = unsuccessful(library.action_outcome) ?
            "Request refused: " + std::string(outcome_category(library.action_outcome)) :
            "No named operation. Selection has not applied controls.";
        text_line(drawing, status, {x, layout.result.y + 25.0F, width, 18.0F},
                  kBodySize, unsuccessful(library.action_outcome) ? kWarning : kSecondary);
    }
}

struct NameMetrics {
    std::string_view text;
    UiRect viewport;
    std::size_t caret{};
    std::size_t anchor{};
    float scroll{};
    float caret_width{};
};

[[nodiscard]] NameMetrics name_metrics(Drawing& drawing,
    const RegistrationBrowserLayout& layout, const RegistrationBrowserViewState& view) {
    NameMetrics result;
    result.text = std::string_view(view.library.name_draft).substr(0, kRegistrationLibraryMaxNameBytes);
    result.viewport = {layout.name.x + kNameInset, layout.name.y + 6.0F,
                       std::max(0.0F, layout.name.width - 2.0F * kNameInset),
                       std::max(0.0F, layout.name.height - 12.0F)};
    result.caret = std::min(view.name_caret, result.text.size());
    result.anchor = std::min(view.name_anchor, result.text.size());
    result.caret_width = drawing.text_width(result.text.substr(0, result.caret), kNameSize);
    const float available = std::max(0.0F, result.viewport.width - 2.0F);
    result.scroll = std::max(0.0F, result.caret_width - available);
    return result;
}

// Clip only the scrolling Name ink/selection. Read and restore clips at scale
// one so fractional drawable scales cannot gradually round the caller's clip.
// No viewport, blend mode, target or other renderer state is changed.
class NameClip {
public:
    NameClip(Drawing& drawing, UiRect bounds) noexcept : renderer_(drawing.renderer()) {
        if (renderer_ == nullptr) return;
        SDL_RenderGetScale(renderer_, &scale_x_, &scale_y_);
        if (!std::isfinite(scale_x_) || !std::isfinite(scale_y_) ||
            scale_x_ <= 0.0F || scale_y_ <= 0.0F ||
            SDL_RenderSetScale(renderer_, 1.0F, 1.0F) != 0) return;
        was_clipped_ = SDL_RenderIsClipEnabled(renderer_) == SDL_TRUE;
        SDL_RenderGetClipRect(renderer_, &previous_);
        SDL_Rect viewport{};
        SDL_RenderGetViewport(renderer_, &viewport);
        const auto boundary = [](double edge, int extent) {
            return static_cast<int>(std::clamp(std::ceil(edge - 0.5), 0.0,
                                              static_cast<double>(std::max(0, extent))));
        };
        const int left = boundary(static_cast<double>(bounds.x) * scale_x_, viewport.w);
        const int right = boundary(static_cast<double>(bounds.x + bounds.width) * scale_x_, viewport.w);
        const int top = boundary(static_cast<double>(bounds.y) * scale_y_, viewport.h);
        const int bottom = boundary(static_cast<double>(bounds.y + bounds.height) * scale_y_, viewport.h);
        SDL_Rect clip{left, top, std::max(0, right - left), std::max(0, bottom - top)};
        if (was_clipped_) {
            SDL_Rect intersection{};
            if (SDL_IntersectRect(&clip, &previous_, &intersection) != SDL_TRUE) intersection = {0, 0, 0, 0};
            clip = intersection;
        }
        active_ = SDL_RenderSetClipRect(renderer_, &clip) == 0;
        (void)SDL_RenderSetScale(renderer_, scale_x_, scale_y_);
    }

    ~NameClip() {
        if (!active_) return;
        (void)SDL_RenderSetScale(renderer_, 1.0F, 1.0F);
        (void)SDL_RenderSetClipRect(renderer_, was_clipped_ ? &previous_ : nullptr);
        (void)SDL_RenderSetScale(renderer_, scale_x_, scale_y_);
    }
    NameClip(const NameClip&) = delete;
    NameClip& operator=(const NameClip&) = delete;
    [[nodiscard]] bool active() const noexcept { return active_; }

private:
    SDL_Renderer* renderer_{};
    SDL_Rect previous_{};
    float scale_x_{1.0F};
    float scale_y_{1.0F};
    bool was_clipped_{false};
    bool active_{false};
};

void paint_name(Drawing& drawing, const RegistrationBrowserLayout& layout,
                const RegistrationBrowserViewState& view) {
    drawing.rect(layout.name, {10, 13, 12});
    drawing.outline(layout.name, kEdge);
    const bool focused = view.focus == RegistrationBrowserFocus::Name;
    if (focused) focus_ring(drawing, layout.name);
    const auto metrics = name_metrics(drawing, layout, view);
    const NameClip clip(drawing, metrics.viewport);
    if (!clip.active()) return;
    const float origin = metrics.viewport.x - metrics.scroll;
    if (metrics.caret != metrics.anchor) {
        const auto begin = std::min(metrics.caret, metrics.anchor);
        const auto end = std::max(metrics.caret, metrics.anchor);
        const float left = drawing.text_width(metrics.text.substr(0, begin), kNameSize);
        const float right = drawing.text_width(metrics.text.substr(0, end), kNameSize);
        drawing.rounded({origin + left, metrics.viewport.y, right - left, metrics.viewport.height},
                        0.0F, focused ? UiColor{45, 83, 81} : UiColor{52, 62, 57});
    }
    if (metrics.text.empty() && !focused)
        drawing.text("New entry name", metrics.viewport.x, layout.name.y + 7.0F,
                     kNameSize, kSecondary);
    else drawing.text(metrics.text, origin, layout.name.y + 7.0F, kNameSize, kText);
    if (focused) {
        // Match NameClip's pixel-center interval at fractional drawable scales.
        drawing.rounded({origin + metrics.caret_width, metrics.viewport.y, 1.5F,
                         metrics.viewport.height}, 0.0F, kUiFocusCyan);
    }
}

void paint_form(Drawing& drawing, const RegistrationBrowserLayout& layout,
                const RegistrationBrowserViewState& view, bool flat) {
    const auto& library = view.library;
    const auto used = std::min(library.name_draft.size(), kRegistrationLibraryMaxNameBytes);
    text_line(drawing, "Name / new entry (" + std::to_string(used) + "/48)",
              layout.name_label, 12.0F, kText);
    text_line(drawing, "Save scope", layout.scope_label, 12.0F, kText);
    paint_name(drawing, layout, view);
    button(drawing, layout.save_scope, scope_label(library.save_scope), true,
           view.focus == RegistrationBrowserFocus::SaveScope, flat);
    button(drawing, layout.save_new, "SAVE NEW", view.save_new_availability.available,
           view.focus == RegistrationBrowserFocus::SaveNew, flat);
    std::string name_hint;
    if (!view.edit_reason.empty()) name_hint = "Input rejected: " + view.edit_reason;
    else if (!view.save_new_availability.available)
        name_hint = "Save unavailable: " + concise_unavailable(view.save_new_availability, false);
    else name_hint = "Create-only save from acknowledged controls.";
    text_line(drawing, name_hint,
              {layout.name.x, layout.name.y + 37.0F, layout.name.width, 16.0F},
              12.0F, view.edit_reason.empty() && view.save_new_availability.available ? kSecondary : kWarning);
    const std::string_view scope_hint = library.save_scope == RegistrationScope::Registration ?
        "On recall: expression stays current." : "On recall: includes saved expression.";
    text_line(drawing, scope_hint,
              {layout.save_scope.x, layout.save_scope.y + 37.0F,
               layout.save_new.x + layout.save_new.width - layout.save_scope.x, 16.0F},
              12.0F, kSecondary);
}

void paint_footer(Drawing& drawing, const RegistrationBrowserLayout& layout,
                  const RegistrationBrowserViewState& view, bool flat) {
    button(drawing, layout.refresh, "REFRESH", view.refresh_availability.available,
           view.focus == RegistrationBrowserFocus::Refresh, flat);
    button(drawing, layout.recall, "RECALL", view.recall_availability.available,
           view.focus == RegistrationBrowserFocus::Recall, flat, true);
    const auto& library = view.library;
    std::string message;
    UiColor color = kSecondary;
    if (view.focus == RegistrationBrowserFocus::SaveNew && !view.save_new_availability.available) {
        message = "Save unavailable: " + view.save_new_availability.reason;
        color = kWarning;
    } else if (view.focus == RegistrationBrowserFocus::Recall && !view.recall_availability.available) {
        message = "Recall unavailable: " + view.recall_availability.reason;
        color = kWarning;
    } else if (view.focus == RegistrationBrowserFocus::Refresh &&
               (library.catalog_stale || !view.refresh_availability.available)) {
        message = "Refresh: " + (view.refresh_availability.available ?
            library.last_scan_reason : view.refresh_availability.reason);
        color = kWarning;
    } else if (view.focus == RegistrationBrowserFocus::Name && !view.edit_reason.empty()) {
        message = "Input rejected: " + view.edit_reason;
        color = kWarning;
    } else if (unsuccessful(library.action_outcome)) {
        message = std::string(outcome_category(library.action_outcome)) + ": " + library.action_reason;
        color = kWarning;
    } else if (library.operation && (library.operation->phase != LibraryOperationPhase::Finished ||
               unsuccessful(library.operation->outcome) ||
               library.operation->outcome == LibraryOutcome::SavedWithWarning)) {
        const auto& operation = *library.operation;
        if (operation.phase != LibraryOperationPhase::Finished) {
            if (operation.kind == LibraryOperationKind::Recall)
                message = "Pending recall: waiting for audio confirmation. ";
            else if (operation.phase == LibraryOperationPhase::AwaitingAcknowledgment)
                message = "Pending save: waiting for acknowledged controls. ";
            else message = "Pending save: file commitment is not yet confirmed. ";
        } else if (operation.outcome == LibraryOutcome::Unconfirmed) {
            message = operation.kind == LibraryOperationKind::Recall ?
                "Recall unconfirmed; it may still reach audio. " :
                "Save cancelled; no file was committed. ";
        } else if (operation.outcome == LibraryOutcome::Superseded) {
            message = "Superseded by newer controls. ";
        } else if (operation.outcome == LibraryOutcome::SavedWithWarning) {
            message = "Saved with warning; the file was committed. ";
        } else message = std::string(outcome_category(operation.outcome)) + ": ";
        message += operation.reason;
        color = operation_color(operation);
    } else if (view.focus == RegistrationBrowserFocus::Name) {
        message = "Use 1-48 ASCII letters/digits, spaces, hyphens or underscores. Start/end with a letter/digit; reserved names cannot be saved.";
    } else if (view.focus == RegistrationBrowserFocus::SaveScope) {
        message = library.save_scope == RegistrationScope::Registration ?
            "Registration recall keeps current expression. Left/Right chooses scope; Enter toggles." :
            "Performance recall includes saved expression. Left/Right chooses scope; Enter toggles.";
    } else {
        drawing.text("Selection previews. Recall applies.", layout.footer.x, layout.footer.y,
                     12.0F, kText);
        text_line(drawing, "Tab / Shift+Tab: focus. Enter: action. Esc: close. F7: Flat.",
                  {layout.footer.x, layout.footer.y + 16.0F, layout.footer.width, 16.0F},
                  12.0F, kSecondary);
        return;
    }
    wrapped(drawing, message, layout.footer, 12.0F, 16.0F, color);
}

} // namespace

std::size_t browser_name_byte_at(Drawing& drawing,
    const RegistrationBrowserLayout& layout, const RegistrationBrowserViewState& view, float x) {
    const auto metrics = name_metrics(drawing, layout, view);
    if (!std::isfinite(x)) return metrics.caret;
    const float point = std::clamp(x, metrics.viewport.x,
        metrics.viewport.x + metrics.viewport.width) - metrics.viewport.x + metrics.scroll;
    float left = 0.0F;
    for (std::size_t index = 0; index < metrics.text.size(); ++index) {
        const float right = drawing.text_width(metrics.text.substr(0, index + 1), kNameSize);
        if (point < (left + right) / 2.0F) return index;
        left = right;
    }
    return metrics.text.size();
}

void paint_registration_browser(Drawing& drawing,
    const RegistrationBrowserLayout& layout, const RegistrationBrowserViewState& view,
    UiPresentation presentation) {
    if (!view.open) return;
    const bool flat = presentation == UiPresentation::Flat;
    // Opaque coverage is restricted to the model's centered panel. No dimmer,
    // outside shadow, generated artwork or instrument paint is performed here.
    // Radius zero uses Drawing's existing pixel-center raster. SDL's software
    // float-rectangle path truncates fractional origins, shifting a border row
    // outside the panel and leaving its opposite row uncovered at scale 1.5.
    drawing.rounded(layout.panel, 0.0F, flat ? UiColor{85, 88, 79} : kUiWalnut);
    drawing.rect(inset(layout.panel, 2.0F), flat ? UiColor{22, 26, 23} : UiColor{13, 15, 13});
    if (flat) drawing.rect(inset(layout.panel, 5.0F), {29, 33, 29});
    else {
        drawing.gradient(inset(layout.panel, 5.0F), {40, 40, 34}, {24, 27, 23});
        drawing.rect({layout.panel.x + 6.0F, layout.panel.y + 5.0F,
                      layout.panel.width - 12.0F, 1.0F}, kUiBrass);
    }
    drawing.outline(inset(layout.panel, 4.0F), kEdge);
    constexpr std::string_view title = "Registration library";
    drawing.text(title, layout.title.x, layout.title.y, 26.0F, kText, TextFace::Serif);
    const float legend_x = layout.title.x + drawing.text_width(title, 26.0F, TextFace::Serif) + 20.0F;
    const float pending_width = view.library.controls_pending ? 136.0F : 0.0F;
    text_line(drawing, "R: Registration / P: Performance",
              {legend_x, layout.title.y + 9.0F,
               layout.title.x + layout.title.width - legend_x - pending_width, 16.0F}, 11.0F, kSecondary);
    if (view.library.controls_pending) {
        const UiRect pending{layout.title.x + layout.title.width - 126.0F,
                             layout.title.y + 4.0F, 126.0F, 22.0F};
        drawing.rect(pending, {67, 50, 26});
        drawing.text("Controls pending", pending.x + 8.0F, pending.y + 3.0F, 12.0F, kWarning);
    }
    button(drawing, layout.close, "CLOSE", true,
           view.focus == RegistrationBrowserFocus::Close, flat);
    paint_summary(drawing, layout, view);
    paint_list(drawing, layout, view, flat);
    paint_preview(drawing, layout, view);
    paint_result(drawing, layout, view);
    paint_form(drawing, layout, view, flat);
    paint_footer(drawing, layout, view, flat);
}

} // namespace hammond::standalone
