#pragma once

#include "LibraryModel.h"
#include "UiModel.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace hammond::standalone {

// Main-thread presentation only: no SDL, Session calls, storage or receipt
// ownership. LibraryView is the sole catalog/name/selection/current authority.
inline constexpr std::string_view kRegistrationBrowserModelId =
    "standalone-registration-browser-v1";
inline constexpr std::size_t kRegistrationBrowserVisibleRows = 8;
inline constexpr std::size_t kRegistrationBrowserFocusCount = 7;
inline constexpr std::size_t kRegistrationBrowserPhysicalKeyCount = 512;
// Presentation budget only, never a filesystem-path admission limit. The
// application retains the complete resolved root in its existing diagnostics.
inline constexpr std::size_t kRegistrationBrowserMaxRootDisplayBytes = 32768;

enum class RegistrationBrowserFocus : std::uint8_t {
    List, Name, SaveScope, SaveNew, Recall, Refresh, Close, Count
};

// The semantic key can change with modifiers; physical_key must not. Main
// supplies every real Down/Up, including unmapped keys and while closed. SDL
// scancodes fit the bounded physical namespace without an SDK dependency.
enum class RegistrationBrowserKey : std::uint8_t {
    Other, Tab, Left, Right, Up, Down, Home, End, PageUp, PageDown,
    Backspace, Delete, Enter, Space, Escape, F7, SelectAll, Paste, Count
};

struct RegistrationBrowserKeyInput {
    RegistrationBrowserKey key{RegistrationBrowserKey::Other};
    std::uint16_t physical_key{};
    bool down{false};
    bool repeat{false};
    bool shift{false};
    bool control{false};
    bool alt{false};
    bool meta{false};
};

enum class RegistrationBrowserIntentKind : std::uint8_t {
    SelectKey, SelectRelative, SetName, SetSaveScope,
    Refresh, Recall, SaveNew, Close, ToggleFlat
};

// Each input produces zero or one intent. Only the named payload applies.
// Keys come from the admitted copied catalog, relative_rows is at most eight
// in magnitude, and name is a complete validated 0..48-byte editing draft.
struct RegistrationBrowserIntent {
    RegistrationBrowserIntentKind kind{RegistrationBrowserIntentKind::Refresh};
    LibraryEntryKey key;
    int relative_rows{};
    std::string name;
    RegistrationScope scope{RegistrationScope::Registration};
};

struct RegistrationBrowserLayout {
    float width{kUiReferenceWidth};
    float height{kUiReferenceHeight};
    UiRect panel{};
    UiRect title{};
    UiRect close{};
    UiRect scan_summary{};
    UiRect list{};
    std::array<UiRect, kRegistrationBrowserVisibleRows> rows{};
    UiRect scrollbar{};
    UiRect scrollbar_thumb{};
    UiRect list_count{};
    UiRect preview{};
    UiRect result{};
    UiRect name_label{};
    UiRect scope_label{};
    UiRect name{};
    UiRect save_scope{};
    UiRect save_new{};
    UiRect refresh{};
    UiRect recall{};
    UiRect footer{};
};

// Application-owned presentation gates, never evidence of acknowledgment.
// recall_audio_available combines prepared/running and the actual dispatch
// gate. save_request_blocked represents unresolved startup/stopped-Load work;
// false does not grant Save: the exact LibraryView projection must also allow it.
struct RegistrationBrowserContext {
    bool recall_audio_available{false};
    bool save_request_blocked{false};
    std::string save_block_reason;
    // Main supplies the fixed resolved root or an unavailable description.
    // Display only: never used to derive storage paths or authorize actions.
    std::string library_root_display{};
};

struct RegistrationBrowserActionAvailability {
    bool available{false};
    LibraryOutcome outcome{LibraryOutcome::None};
    std::string reason;
};

struct RegistrationBrowserViewState {
    LibraryView library;
    bool open{false};
    RegistrationBrowserFocus focus{RegistrationBrowserFocus::List};
    std::size_t first_visible_row{};
    std::size_t name_caret{};
    std::size_t name_anchor{};
    bool text_input_active{false};
    bool scrollbar_dragging{false};
    UiControlId return_focus{UiControlKind::Help};
    // Presentation validation only. Retains whole-event rejection feedback;
    // never replaces LibraryView's operation/action diagnostics.
    std::string edit_reason;
    RegistrationBrowserActionAvailability recall_availability;
    RegistrationBrowserActionAvailability save_new_availability;
    RegistrationBrowserActionAvailability refresh_availability;
    // Bounded copied presentation text; an empty value means unavailable.
    std::string library_root_display{};
};

class RegistrationBrowserModel {
public:
    RegistrationBrowserModel();

    // Apply each returned library intent synchronously and observe its new
    // owned view before the next input. observe itself issues no intention.
    void observe(const LibraryView& library);
    void set_context(const RegistrationBrowserContext& context);
    [[nodiscard]] RegistrationBrowserViewState view() const;
    [[nodiscard]] const RegistrationBrowserLayout& layout() const noexcept;

    // No scan, cancellation, note release or sound command. First open focuses
    // List; later opens retain browser focus. Main validates the returned focus
    // with UiModel::restore_focus and falls back to the common Help control.
    void open(UiControlId return_focus = {UiControlKind::Help}) noexcept;
    [[nodiscard]] UiControlId close() noexcept;
    [[nodiscard]] bool is_open() const noexcept;
    [[nodiscard]] bool text_input_active() const noexcept;

    // Finite 960x700..8192x8192 only. Invalid resize preserves all state.
    // Valid resize ends only this browser's scrollbar drag. Main owns the
    // capture release, comparing scrollbar_dragging before/after the call.
    [[nodiscard]] bool resize(float width, float height) noexcept;
    [[nodiscard]] bool close_scrollbar_drag() noexcept;

    // Paste bytes are supplied only for the Paste key command. The same fresh
    // physical Down guard applies to paste, activation, scope, Tab and Escape.
    // Clipboard access and real SDL text-input lifetime belong to main.
    [[nodiscard]] std::optional<RegistrationBrowserIntent> key(
        const RegistrationBrowserKeyInput& input, std::string_view paste_text = {});
    [[nodiscard]] std::optional<RegistrationBrowserIntent> text_input(std::string_view text);

    // All primary pointer events also arrive while closed, after UiModel's
    // owner-release/bookkeeping path. An optional font-measured byte offset
    // places the Name caret; omission focuses the field without guessing glyph
    // widths. Keyboard caret/selection editing is always available.
    [[nodiscard]] std::optional<RegistrationBrowserIntent> pointer(
        const UiPointerInput& input, bool shift = false,
        std::optional<std::size_t> name_byte_offset = std::nullopt);
    // Positive steps move the viewport down. Main applies SDL's flipped sign.
    // Only list/scrollbar hover accepts finite vertical input; selection stays.
    void wheel(UiPoint point, float row_steps) noexcept;

private:
    struct PhysicalPress {
        bool down{false};
        bool repeat_admitted{false};
        RegistrationBrowserKey key{RegistrationBrowserKey::Other};
        RegistrationBrowserFocus focus{RegistrationBrowserFocus::List};
    };

    RegistrationBrowserViewState state_{};
    RegistrationBrowserLayout layout_{};
    RegistrationBrowserContext context_{};
    std::array<PhysicalPress, kRegistrationBrowserPhysicalKeyCount> keys_{};
    bool pointer_down_{false};
    float scrollbar_drag_offset_{};
    std::optional<std::size_t> pending_name_caret_;
    bool reveal_selection_{false};

    [[nodiscard]] std::size_t row_count() const noexcept;
    [[nodiscard]] std::optional<std::size_t> selected_row() const noexcept;
    void clamp_scroll() noexcept;
    void reveal_selected_row() noexcept;
    void update_thumb() noexcept;
    void focus(RegistrationBrowserFocus target) noexcept;
    void move_caret(std::size_t destination, bool extend) noexcept;
    [[nodiscard]] std::optional<RegistrationBrowserIntent> replace_name_range(
        std::size_t begin, std::size_t end, std::string_view text);
    [[nodiscard]] std::optional<RegistrationBrowserIntent> replace_selection(std::string_view text);
    [[nodiscard]] std::optional<RegistrationBrowserIntent> erase_name(bool backwards);
    [[nodiscard]] std::optional<RegistrationBrowserIntent> select_row(std::size_t row);
    [[nodiscard]] std::optional<RegistrationBrowserIntent> activate(RegistrationBrowserFocus target);
    [[nodiscard]] RegistrationBrowserActionAvailability recall_availability() const;
    [[nodiscard]] RegistrationBrowserActionAvailability save_new_availability() const;
    [[nodiscard]] RegistrationBrowserActionAvailability refresh_availability() const;
};

static_assert(static_cast<std::size_t>(RegistrationBrowserFocus::Count) ==
              kRegistrationBrowserFocusCount);

} // namespace hammond::standalone
