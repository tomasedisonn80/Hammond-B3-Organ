#include "RegistrationBrowserModel.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace hammond::standalone {
namespace {

[[nodiscard]] bool valid_focus(RegistrationBrowserFocus focus) noexcept {
    return static_cast<std::size_t>(focus) < kRegistrationBrowserFocusCount;
}

[[nodiscard]] bool valid_key(RegistrationBrowserKey key) noexcept {
    return static_cast<std::size_t>(key) <
        static_cast<std::size_t>(RegistrationBrowserKey::Count);
}

[[nodiscard]] bool list_navigation(RegistrationBrowserKey key) noexcept {
    return key == RegistrationBrowserKey::Up || key == RegistrationBrowserKey::Down ||
        key == RegistrationBrowserKey::Home || key == RegistrationBrowserKey::End ||
        key == RegistrationBrowserKey::PageUp || key == RegistrationBrowserKey::PageDown;
}

[[nodiscard]] bool name_navigation(RegistrationBrowserKey key) noexcept {
    return key == RegistrationBrowserKey::Left || key == RegistrationBrowserKey::Right ||
        key == RegistrationBrowserKey::Home || key == RegistrationBrowserKey::End ||
        key == RegistrationBrowserKey::Backspace || key == RegistrationBrowserKey::Delete;
}

[[nodiscard]] bool named_operation_active(const LibraryView& view) noexcept {
    return view.operation && view.operation->phase != LibraryOperationPhase::Finished;
}

[[nodiscard]] std::string bounded_reason(std::string_view reason) {
    return std::string(reason.substr(0, kRegistrationLibraryMaxDiagnosticBytes));
}

[[nodiscard]] std::string bounded_root_display(std::string_view root) {
    constexpr std::string_view too_long = "Path too long to display; see diagnostics";
    if (root.size() > kRegistrationBrowserMaxRootDisplayBytes) return std::string(too_long);
    const bool printable = std::all_of(root.begin(), root.end(), [](char character) {
        const auto byte = static_cast<unsigned char>(character);
        return byte >= 32U && byte <= 126U;
    });
    if (printable) return std::string(root);

    // The pinned font has only printable ASCII. Label a byte-escaped display
    // rather than silently replacing path characters with spaces or '?'.
    std::string result = "[escaped bytes] ";
    constexpr std::string_view hex = "0123456789ABCDEF";
    for (const char character : root) {
        const auto byte = static_cast<unsigned char>(character);
        const bool literal = byte >= 32U && byte <= 126U && byte != '\\';
        const std::size_t width = literal ? 1U : byte == '\\' ? 2U : 4U;
        if (width > kRegistrationBrowserMaxRootDisplayBytes - result.size())
            return std::string(too_long);
        if (literal) result += static_cast<char>(byte);
        else if (byte == '\\') result += "\\\\";
        else {
            result += "\\x";
            result += hex[static_cast<std::size_t>(byte) >> 4U];
            result += hex[static_cast<std::size_t>(byte) & 15U];
        }
    }
    return result;
}

[[nodiscard]] RegistrationBrowserActionAvailability availability(
    LibraryOutcome outcome, std::string_view reason) {
    return {outcome == LibraryOutcome::Accepted, outcome, bounded_reason(reason)};
}

[[nodiscard]] RegistrationBrowserIntent simple_intent(RegistrationBrowserIntentKind kind) {
    RegistrationBrowserIntent result;
    result.kind = kind;
    return result;
}

[[nodiscard]] bool bounded_entry_key(const LibraryEntry& entry) noexcept {
    if (!is_valid_registration_name(entry.name) || !is_valid_registration_scope(entry.scope))
        return false;
    const auto suffix = registration_scope_suffix(entry.scope);
    return entry.key.size() == entry.name.size() + suffix.size() &&
        entry.key.starts_with(entry.name) && entry.key.ends_with(suffix);
}

[[nodiscard]] bool finite_point(UiPoint point) noexcept {
    return std::isfinite(point.x) && std::isfinite(point.y);
}

} // namespace

RegistrationBrowserModel::RegistrationBrowserModel() {
    (void)resize(kUiReferenceWidth, kUiReferenceHeight);
}

void RegistrationBrowserModel::observe(const LibraryView& library) {
    const auto previous_selected = state_.library.selected_key;
    const auto previous_row = selected_row();
    const auto previous_count = row_count();
    const bool catalog_changed = state_.library.catalog.generation != library.catalog.generation;
    state_.library = library;

    const auto size = std::min(state_.library.name_draft.size(), kRegistrationLibraryMaxNameBytes);
    if (pending_name_caret_) {
        // The adapter applies the returned complete draft before observing.
        // Only a caret destination is retained here; there is no second draft.
        state_.name_caret = std::min(*pending_name_caret_, size);
        state_.name_anchor = state_.name_caret;
        pending_name_caret_.reset();
    } else {
        state_.name_caret = std::min(state_.name_caret, size);
        state_.name_anchor = std::min(state_.name_anchor, size);
    }

    clamp_scroll();
    if (previous_selected != state_.library.selected_key || previous_row != selected_row() ||
        catalog_changed || reveal_selection_) {
        reveal_selected_row();
    }
    reveal_selection_ = false;
    if (previous_count != row_count() || row_count() <= kRegistrationBrowserVisibleRows)
        (void)close_scrollbar_drag();
    update_thumb();
}

void RegistrationBrowserModel::set_context(const RegistrationBrowserContext& context) {
    context_.recall_audio_available = context.recall_audio_available;
    context_.save_request_blocked = context.save_request_blocked;
    context_.save_block_reason = bounded_reason(context.save_block_reason);
    context_.library_root_display = bounded_root_display(context.library_root_display);
}

RegistrationBrowserViewState RegistrationBrowserModel::view() const {
    auto result = state_;
    result.text_input_active = text_input_active();
    result.recall_availability = recall_availability();
    result.save_new_availability = save_new_availability();
    result.refresh_availability = refresh_availability();
    result.library_root_display = context_.library_root_display;
    return result;
}

const RegistrationBrowserLayout& RegistrationBrowserModel::layout() const noexcept {
    return layout_;
}

void RegistrationBrowserModel::open(UiControlId return_focus) noexcept {
    if (state_.open) return;
    state_.return_focus = return_focus.kind == UiControlKind::None ?
        UiControlId{UiControlKind::Help} : return_focus;
    if (!valid_focus(state_.focus)) state_.focus = RegistrationBrowserFocus::List;
    state_.open = true;
    state_.text_input_active = text_input_active();
    // Held keys remain physically down. Reopening cannot readmit their repeats.
    for (auto& press : keys_) press.repeat_admitted = false;
}

UiControlId RegistrationBrowserModel::close() noexcept {
    state_.open = false;
    state_.text_input_active = false;
    (void)close_scrollbar_drag();
    for (auto& press : keys_) press.repeat_admitted = false;
    return state_.return_focus;
}

bool RegistrationBrowserModel::is_open() const noexcept {
    return state_.open;
}

bool RegistrationBrowserModel::text_input_active() const noexcept {
    return state_.open && state_.focus == RegistrationBrowserFocus::Name;
}

bool RegistrationBrowserModel::resize(float width, float height) noexcept {
    if (!std::isfinite(width) || !std::isfinite(height) ||
        width < kUiMinimumWidth || height < kUiMinimumHeight ||
        width > kUiMaximumDimension || height > kUiMaximumDimension) return false;

    RegistrationBrowserLayout candidate;
    candidate.width = width;
    candidate.height = height;
    const float panel_width = std::min(1040.0F, width - 64.0F);
    const float panel_height = std::min(640.0F, height - 64.0F);
    const float left = (width - panel_width) / 2.0F;
    const float top = (height - panel_height) / 2.0F;
    const float list_width = std::clamp(std::floor(0.34F * (panel_width - 72.0F)),
                                      280.0F, 328.0F);
    const auto rect = [left, top](float x, float y, float w, float h) noexcept {
        return UiRect{left + x, top + y, w, h};
    };
    candidate.panel = {left, top, panel_width, panel_height};
    candidate.title = rect(24.0F, 18.0F, panel_width - 160.0F, 28.0F);
    candidate.close = rect(panel_width - 112.0F, 16.0F, 88.0F, 32.0F);
    candidate.scan_summary = rect(24.0F, 56.0F, panel_width - 48.0F, 20.0F);
    candidate.list = rect(24.0F, 96.0F, list_width, 320.0F);
    for (std::size_t row = 0; row < candidate.rows.size(); ++row) {
        candidate.rows[row] = rect(24.0F, 96.0F + 40.0F * static_cast<float>(row),
                                   list_width - 12.0F, 40.0F);
    }
    candidate.scrollbar = rect(24.0F + list_width - 12.0F, 96.0F, 12.0F, 320.0F);
    candidate.scrollbar_thumb = candidate.scrollbar;
    candidate.list_count = rect(24.0F, 416.0F, list_width, 20.0F);
    candidate.preview = rect(44.0F + list_width, 96.0F,
                              panel_width - 68.0F - list_width, panel_height - 296.0F);
    candidate.result = rect(24.0F, panel_height - 188.0F, panel_width - 48.0F, 48.0F);
    candidate.name_label = rect(24.0F, panel_height - 132.0F, panel_width - 412.0F, 16.0F);
    candidate.scope_label = rect(panel_width - 376.0F, panel_height - 132.0F, 208.0F, 16.0F);
    candidate.name = rect(24.0F, panel_height - 110.0F, panel_width - 412.0F, 32.0F);
    candidate.save_scope = rect(panel_width - 376.0F, panel_height - 110.0F, 208.0F, 32.0F);
    candidate.save_new = rect(panel_width - 156.0F, panel_height - 110.0F, 132.0F, 32.0F);
    candidate.refresh = rect(24.0F, panel_height - 54.0F, 112.0F, 32.0F);
    candidate.recall = rect(panel_width - 144.0F, panel_height - 54.0F, 120.0F, 32.0F);
    candidate.footer = rect(152.0F, panel_height - 54.0F, panel_width - 312.0F, 32.0F);

    // The admitted size interval gives every declared rectangle positive
    // finite extents wholly within the centered panel. Commit only afterward.
    layout_ = candidate;
    (void)close_scrollbar_drag();
    clamp_scroll();
    update_thumb();
    return true;
}

bool RegistrationBrowserModel::close_scrollbar_drag() noexcept {
    const bool was_dragging = state_.scrollbar_dragging;
    state_.scrollbar_dragging = false;
    scrollbar_drag_offset_ = 0.0F;
    // The primary Down remains held until the real Up/CaptureLost arrives.
    return was_dragging;
}

std::size_t RegistrationBrowserModel::row_count() const noexcept {
    return std::min(state_.library.catalog.entries.size(), kRegistrationLibraryMaxEntries);
}

std::optional<std::size_t> RegistrationBrowserModel::selected_row() const noexcept {
    if (!state_.library.selected_key) return std::nullopt;
    for (std::size_t index = 0; index < row_count(); ++index) {
        if (state_.library.catalog.entries[index].key == *state_.library.selected_key) return index;
    }
    return std::nullopt;
}

void RegistrationBrowserModel::clamp_scroll() noexcept {
    const auto count = row_count();
    const auto maximum = count > kRegistrationBrowserVisibleRows ?
        count - kRegistrationBrowserVisibleRows : 0;
    state_.first_visible_row = std::min(state_.first_visible_row, maximum);
}

void RegistrationBrowserModel::reveal_selected_row() noexcept {
    if (const auto selected = selected_row()) {
        if (*selected < state_.first_visible_row) state_.first_visible_row = *selected;
        else if (*selected >= state_.first_visible_row + kRegistrationBrowserVisibleRows)
            state_.first_visible_row = *selected + 1 - kRegistrationBrowserVisibleRows;
    }
    clamp_scroll();
}

void RegistrationBrowserModel::update_thumb() noexcept {
    const auto count = row_count();
    layout_.scrollbar_thumb = layout_.scrollbar;
    if (count <= kRegistrationBrowserVisibleRows) return;
    const float thumb_height = std::max(24.0F, layout_.scrollbar.height *
        static_cast<float>(kRegistrationBrowserVisibleRows) / static_cast<float>(count));
    const float proportion = static_cast<float>(state_.first_visible_row) /
        static_cast<float>(count - kRegistrationBrowserVisibleRows);
    layout_.scrollbar_thumb.y += proportion * (layout_.scrollbar.height - thumb_height);
    layout_.scrollbar_thumb.height = thumb_height;
}

void RegistrationBrowserModel::focus(RegistrationBrowserFocus target) noexcept {
    if (!valid_focus(target) || target == state_.focus) return;
    state_.focus = target;
    state_.text_input_active = text_input_active();
    // A held navigation key cannot acquire a new target when focus moves,
    // including after a round trip back to its original focus.
    for (auto& press : keys_) press.repeat_admitted = false;
}

void RegistrationBrowserModel::move_caret(std::size_t destination, bool extend) noexcept {
    state_.name_caret = std::min(destination,
        std::min(state_.library.name_draft.size(), kRegistrationLibraryMaxNameBytes));
    if (!extend) state_.name_anchor = state_.name_caret;
}

std::optional<RegistrationBrowserIntent> RegistrationBrowserModel::replace_name_range(
    std::size_t begin, std::size_t end, std::string_view text) {
    if (pending_name_caret_) return std::nullopt;
    const auto& draft = state_.library.name_draft;
    if (!is_valid_registration_name_draft(draft) || begin > end || end > draft.size()) {
        state_.edit_reason = "The copied name draft is unavailable for editing";
        return std::nullopt;
    }
    const auto retained = draft.size() - (end - begin);
    if (text.size() > kRegistrationLibraryMaxNameBytes - retained) {
        state_.edit_reason = "Name drafts may contain at most 48 ASCII bytes";
        return std::nullopt;
    }
    // Validate the entire replacement before touching the caret or selection.
    // std::string_view length preserves embedded NUL and multibyte input for
    // atomic rejection; no C-string truncation or Unicode normalization occurs.
    std::string candidate;
    candidate.reserve(retained + text.size());
    candidate.append(draft, 0, begin);
    candidate.append(text);
    candidate.append(draft, end, draft.size() - end);
    if (!is_valid_registration_name_draft(candidate)) {
        state_.edit_reason = "Use ASCII letters, digits, spaces, hyphens and underscores";
        return std::nullopt;
    }
    state_.edit_reason.clear();
    const auto destination = begin + text.size();
    if (candidate == draft) {
        move_caret(destination, false);
        return std::nullopt;
    }
    pending_name_caret_ = destination;
    auto result = simple_intent(RegistrationBrowserIntentKind::SetName);
    result.name = std::move(candidate);
    return result;
}

std::optional<RegistrationBrowserIntent> RegistrationBrowserModel::replace_selection(
    std::string_view text) {
    return replace_name_range(std::min(state_.name_caret, state_.name_anchor),
                              std::max(state_.name_caret, state_.name_anchor), text);
}

std::optional<RegistrationBrowserIntent> RegistrationBrowserModel::erase_name(bool backwards) {
    auto begin = std::min(state_.name_caret, state_.name_anchor);
    auto end = std::max(state_.name_caret, state_.name_anchor);
    if (begin == end) {
        if (backwards) {
            if (begin == 0) return std::nullopt;
            --begin;
        } else {
            if (end >= state_.library.name_draft.size()) return std::nullopt;
            ++end;
        }
    }
    return replace_name_range(begin, end, {});
}

std::optional<RegistrationBrowserIntent> RegistrationBrowserModel::select_row(std::size_t row) {
    if (row >= row_count()) return std::nullopt;
    const auto& entry = state_.library.catalog.entries[row];
    if (!bounded_entry_key(entry)) return std::nullopt;
    auto result = simple_intent(RegistrationBrowserIntentKind::SelectKey);
    result.key = entry.key;
    reveal_selection_ = true;
    return result;
}

RegistrationBrowserActionAvailability RegistrationBrowserModel::recall_availability() const {
    const auto& library = state_.library;
    if (named_operation_active(library))
        return availability(LibraryOutcome::Busy, "A named operation is already in progress");
    if (library.mutations_exhausted)
        return availability(LibraryOutcome::Exhausted, "Named mutation tracking is exhausted");
    if (library.catalog_stale || !library.catalog.complete())
        return availability(LibraryOutcome::CatalogUnavailable, "Refresh the library before recalling an entry");
    if (!selected_row() || !library.selected_preview || !library.selected_key ||
        library.selected_preview->key != *library.selected_key)
        return availability(LibraryOutcome::NoSelection, "Select a library entry to recall");
    const auto& selected = *library.selected_preview;
    if (!bounded_entry_key(selected) || !selected.valid()) {
        return availability(LibraryOutcome::InvalidEntry, selected.reason.empty() ?
            "The selected entry is unavailable or invalid" : std::string_view(selected.reason));
    }
    if (!context_.recall_audio_available)
        return availability(LibraryOutcome::NoAudio, "Start audio to recall");
    if (!library.observation_fresh)
        return availability(LibraryOutcome::SnapshotUnavailable, "A fresh Session snapshot is unavailable");
    return availability(LibraryOutcome::Accepted, "Recall the selected entry");
}

RegistrationBrowserActionAvailability RegistrationBrowserModel::save_new_availability() const {
    const auto& source = state_.library.save_new_availability;
    // Do not reimplement LibraryModel's counter/basis/receipt admission here.
    // In particular, controls_pending == false and Proved alone grant nothing.
    auto result = availability(source.outcome, source.reason.empty() ?
        "Save availability is unavailable" : std::string_view(source.reason));
    result.available = source.available && source.outcome == LibraryOutcome::Accepted;
    if (result.available && context_.save_request_blocked) {
        return availability(LibraryOutcome::NoAcknowledgedControls,
            context_.save_block_reason.empty() ?
            "Startup or loaded controls still need acknowledgment" :
            std::string_view(context_.save_block_reason));
    }
    return result;
}

RegistrationBrowserActionAvailability RegistrationBrowserModel::refresh_availability() const {
    // Refresh is read-only and remains useful during a pending operation or
    // after mutation exhaustion. Its own generation admission belongs to the
    // model at activation; this browser must not consume/probe a generation.
    return availability(LibraryOutcome::Accepted, "Refresh saved entries");
}

std::optional<RegistrationBrowserIntent> RegistrationBrowserModel::activate(
    RegistrationBrowserFocus target) {
    switch (target) {
    case RegistrationBrowserFocus::SaveScope: {
        if (!is_valid_registration_scope(state_.library.save_scope)) return std::nullopt;
        auto result = simple_intent(RegistrationBrowserIntentKind::SetSaveScope);
        result.scope = state_.library.save_scope == RegistrationScope::Registration ?
            RegistrationScope::Performance : RegistrationScope::Registration;
        return result;
    }
    case RegistrationBrowserFocus::SaveNew:
        if (save_new_availability().available)
            return simple_intent(RegistrationBrowserIntentKind::SaveNew);
        break;
    case RegistrationBrowserFocus::Recall:
        if (recall_availability().available)
            return simple_intent(RegistrationBrowserIntentKind::Recall);
        break;
    case RegistrationBrowserFocus::Refresh:
        if (refresh_availability().available)
            return simple_intent(RegistrationBrowserIntentKind::Refresh);
        break;
    case RegistrationBrowserFocus::Close:
        return simple_intent(RegistrationBrowserIntentKind::Close);
    case RegistrationBrowserFocus::List:
    case RegistrationBrowserFocus::Name:
    case RegistrationBrowserFocus::Count: break;
    }
    return std::nullopt;
}

std::optional<RegistrationBrowserIntent> RegistrationBrowserModel::key(
    const RegistrationBrowserKeyInput& input, std::string_view paste_text) {
    if (input.physical_key >= keys_.size()) return std::nullopt;
    auto& press = keys_[input.physical_key];
    // Release uses only the immutable physical identity, even if modifiers or
    // the semantic mapping changed and even after the panel has closed.
    if (!input.down) {
        press = {};
        return std::nullopt;
    }

    const bool was_down = press.down;
    if (!was_down) {
        press.down = true;
        press.repeat_admitted = false;
        press.key = valid_key(input.key) ? input.key : RegistrationBrowserKey::Other;
        press.focus = state_.focus;
    }
    if (!state_.open || !valid_key(input.key)) return std::nullopt;
    if (was_down) {
        if (!input.repeat || !press.repeat_admitted || press.key != input.key ||
            press.focus != state_.focus) return std::nullopt;
    } else if (input.repeat) {
        // Missing/pre-open initial Down can never be reconstructed from repeat.
        return std::nullopt;
    }

    const bool edit_command = input.key == RegistrationBrowserKey::SelectAll ||
        input.key == RegistrationBrowserKey::Paste;
    if (input.alt || (!edit_command && (input.control || input.meta))) return std::nullopt;
    if (!was_down) {
        press.repeat_admitted =
            (state_.focus == RegistrationBrowserFocus::List && list_navigation(input.key)) ||
            (state_.focus == RegistrationBrowserFocus::Name && name_navigation(input.key));
    }

    if (input.key == RegistrationBrowserKey::Tab) {
        const auto current = static_cast<std::size_t>(state_.focus);
        const auto next = input.shift ?
            (current + kRegistrationBrowserFocusCount - 1) % kRegistrationBrowserFocusCount :
            (current + 1) % kRegistrationBrowserFocusCount;
        focus(static_cast<RegistrationBrowserFocus>(next));
        return std::nullopt;
    }
    if (input.key == RegistrationBrowserKey::Escape)
        return simple_intent(RegistrationBrowserIntentKind::Close);
    if (input.key == RegistrationBrowserKey::F7) {
        (void)close_scrollbar_drag();
        return simple_intent(RegistrationBrowserIntentKind::ToggleFlat);
    }

    if (state_.focus == RegistrationBrowserFocus::Name) {
        if (pending_name_caret_) return std::nullopt;
        const auto count = std::min(state_.library.name_draft.size(), kRegistrationLibraryMaxNameBytes);
        switch (input.key) {
        case RegistrationBrowserKey::Left:
            if (!input.shift && state_.name_caret != state_.name_anchor)
                move_caret(std::min(state_.name_caret, state_.name_anchor), false);
            else move_caret(state_.name_caret == 0 ? 0 : state_.name_caret - 1, input.shift);
            break;
        case RegistrationBrowserKey::Right:
            if (!input.shift && state_.name_caret != state_.name_anchor)
                move_caret(std::max(state_.name_caret, state_.name_anchor), false);
            else move_caret(std::min(count, state_.name_caret + 1), input.shift);
            break;
        case RegistrationBrowserKey::Home: move_caret(0, input.shift); break;
        case RegistrationBrowserKey::End: move_caret(count, input.shift); break;
        case RegistrationBrowserKey::Backspace: return erase_name(true);
        case RegistrationBrowserKey::Delete: return erase_name(false);
        case RegistrationBrowserKey::SelectAll:
            state_.name_anchor = 0;
            state_.name_caret = count;
            break;
        case RegistrationBrowserKey::Paste:
            if (!paste_text.empty()) return replace_selection(paste_text);
            break;
        default: break; // Text arrives only through text_input; Enter is inert.
        }
        return std::nullopt;
    }

    if (state_.focus == RegistrationBrowserFocus::List && list_navigation(input.key)) {
        if (row_count() == 0) return std::nullopt;
        if (input.key == RegistrationBrowserKey::Home) return select_row(0);
        if (input.key == RegistrationBrowserKey::End) return select_row(row_count() - 1);
        auto result = simple_intent(RegistrationBrowserIntentKind::SelectRelative);
        result.relative_rows = input.key == RegistrationBrowserKey::Up ? -1 :
            input.key == RegistrationBrowserKey::Down ? 1 :
            input.key == RegistrationBrowserKey::PageUp ?
                -static_cast<int>(kRegistrationBrowserVisibleRows) :
                static_cast<int>(kRegistrationBrowserVisibleRows);
        reveal_selection_ = true;
        return result;
    }

    if (state_.focus == RegistrationBrowserFocus::SaveScope &&
        (input.key == RegistrationBrowserKey::Left || input.key == RegistrationBrowserKey::Right ||
         input.key == RegistrationBrowserKey::Home || input.key == RegistrationBrowserKey::End)) {
        const auto scope = input.key == RegistrationBrowserKey::Left ||
            input.key == RegistrationBrowserKey::Home ?
            RegistrationScope::Registration : RegistrationScope::Performance;
        if (scope == state_.library.save_scope) return std::nullopt;
        auto result = simple_intent(RegistrationBrowserIntentKind::SetSaveScope);
        result.scope = scope;
        return result;
    }

    if (input.key == RegistrationBrowserKey::Enter || input.key == RegistrationBrowserKey::Space)
        return activate(state_.focus);
    return std::nullopt;
}

std::optional<RegistrationBrowserIntent> RegistrationBrowserModel::text_input(std::string_view text) {
    if (!text_input_active() || text.empty()) return std::nullopt;
    return replace_selection(text);
}

std::optional<RegistrationBrowserIntent> RegistrationBrowserModel::pointer(
    const UiPointerInput& input, bool shift, std::optional<std::size_t> name_byte_offset) {
    if (input.kind == UiPointerKind::Up || input.kind == UiPointerKind::CaptureLost) {
        pointer_down_ = false;
        (void)close_scrollbar_drag();
        return std::nullopt;
    }
    if (input.kind == UiPointerKind::Move) {
        if (!state_.open || !pointer_down_ || !state_.scrollbar_dragging || !finite_point(input.point))
            return std::nullopt;
        const auto count = row_count();
        const float travel = layout_.scrollbar.height - layout_.scrollbar_thumb.height;
        if (count <= kRegistrationBrowserVisibleRows || travel <= 0.0F) return std::nullopt;
        const double displacement = static_cast<double>(input.point.y) - scrollbar_drag_offset_ -
            layout_.scrollbar.y;
        const double fraction = std::clamp(displacement / travel, 0.0, 1.0);
        state_.first_visible_row = static_cast<std::size_t>(std::round(fraction *
            static_cast<double>(count - kRegistrationBrowserVisibleRows)));
        update_thumb();
        return std::nullopt;
    }
    if (input.kind != UiPointerKind::Down || pointer_down_) return std::nullopt;
    pointer_down_ = true;
    if (!state_.open || !finite_point(input.point) || !layout_.panel.contains(input.point))
        return std::nullopt;

    if (layout_.scrollbar.contains(input.point)) {
        focus(RegistrationBrowserFocus::List);
        const auto count = row_count();
        if (count <= kRegistrationBrowserVisibleRows) return std::nullopt;
        if (layout_.scrollbar_thumb.contains(input.point)) {
            state_.scrollbar_dragging = true;
            scrollbar_drag_offset_ = input.point.y - layout_.scrollbar_thumb.y;
        } else if (input.point.y < layout_.scrollbar_thumb.y) {
            state_.first_visible_row = state_.first_visible_row > kRegistrationBrowserVisibleRows ?
                state_.first_visible_row - kRegistrationBrowserVisibleRows : 0;
        } else {
            state_.first_visible_row = std::min(state_.first_visible_row + kRegistrationBrowserVisibleRows,
                                               count - kRegistrationBrowserVisibleRows);
        }
        update_thumb();
        return std::nullopt;
    }
    for (std::size_t slot = 0; slot < layout_.rows.size(); ++slot) {
        if (layout_.rows[slot].contains(input.point)) {
            focus(RegistrationBrowserFocus::List);
            return select_row(state_.first_visible_row + slot);
        }
    }
    if (layout_.name.contains(input.point)) {
        focus(RegistrationBrowserFocus::Name);
        if (!pending_name_caret_ && name_byte_offset &&
            *name_byte_offset <= state_.library.name_draft.size())
            move_caret(*name_byte_offset, shift);
        return std::nullopt;
    }

    const std::array<std::pair<UiRect, RegistrationBrowserFocus>, 5> controls{{
        {layout_.save_scope, RegistrationBrowserFocus::SaveScope},
        {layout_.save_new, RegistrationBrowserFocus::SaveNew},
        {layout_.recall, RegistrationBrowserFocus::Recall},
        {layout_.refresh, RegistrationBrowserFocus::Refresh},
        {layout_.close, RegistrationBrowserFocus::Close},
    }};
    for (const auto& [bounds, target] : controls) {
        if (!bounds.contains(input.point)) continue;
        focus(target);
        return activate(target);
    }
    return std::nullopt;
}

void RegistrationBrowserModel::wheel(UiPoint point, float row_steps) noexcept {
    if (!state_.open || !finite_point(point) || !std::isfinite(row_steps) ||
        !layout_.list.contains(point)) return;
    const auto count = row_count();
    if (count <= kRegistrationBrowserVisibleRows) return;
    const double destination = static_cast<double>(state_.first_visible_row) +
        std::round(static_cast<double>(row_steps));
    state_.first_visible_row = static_cast<std::size_t>(std::clamp(destination, 0.0,
        static_cast<double>(count - kRegistrationBrowserVisibleRows)));
    update_thumb();
}

} // namespace hammond::standalone
