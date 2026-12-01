#include "Drawing.h"
#include "RegistrationBrowserModel.h"
#include "RegistrationBrowserView.h"

#include <SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Real SDL software renderer, Drawing, browser model and browser painter.
// Expected rectangles and advances below are literal contract/font inputs, not
// painter output or generated golden images. Pixel-centre containment, opaque
// coverage, dedicated text gutters, individual glyph cells and solid selection/
// caret pixels have independent oracles. No window, filesystem or audio runs.
namespace {
using namespace hammond;
using namespace hammond::standalone;
using Pixel = std::array<std::uint8_t, 4>;
using Focus = RegistrationBrowserFocus;
using Key = RegistrationBrowserKey;
static_assert(sizeof(Pixel) == 4);

constexpr Pixel kSentinel{113, 3, 201, 255};
constexpr Pixel kPreview{19, 21, 20, 255};
constexpr Pixel kResult{14, 17, 15, 255};
constexpr Pixel kName{10, 13, 12, 255};
constexpr Pixel kSelection{45, 83, 81, 255};
constexpr Pixel kFocus{165, 228, 223, 255};
constexpr Pixel kDisabledEdge{109, 99, 80, 255};
std::size_t checks{}, frames{}, glyph_cells{}, restored_states{};
std::uint64_t examined_pixels{};
std::string current_case;

void require(bool condition, std::string_view message) {
    ++checks;
    if (!condition) throw std::runtime_error(current_case + ": " + std::string(message));
}

// Printable ASCII advances in nominal 32-pixel Sans units, transcribed from
// the pinned DejaVu 2.37 asset. No Drawing measurement places an oracle cell.
constexpr std::array<unsigned, 95> kAdvances{
    10,13,15,27,20,30,25,9,12,12,16,27,10,12,10,11,
    20,20,20,20,20,20,20,20,20,20,11,11,27,27,27,17,
    32,22,22,22,25,20,18,25,24,9,9,21,18,28,24,25,
    19,25,22,20,20,23,22,32,22,20,22,12,11,12,27,16,
    16,20,20,18,20,20,11,20,20,9,9,19,9,31,20,20,
    20,20,13,17,13,20,19,26,19,19,17,20,11,20,27};

float advance(char character, float size) {
    const auto byte = static_cast<unsigned char>(character);
    require(byte >= 32U && byte <= 126U, "oracle text uses printable ASCII");
    return static_cast<float>(kAdvances[static_cast<std::size_t>(byte - 32U)]) * size / 32.0F;
}

float literal_width(std::string_view text, float size) {
    float result = 0.0F;
    for (const char character : text) result += advance(character, size);
    return result;
}

bool inside(UiRect bounds, double x, double y) {
    return x >= bounds.x && y >= bounds.y &&
        x < static_cast<double>(bounds.x) + bounds.width &&
        y < static_cast<double>(bounds.y) + bounds.height;
}

bool same_rect(UiRect a, UiRect b) {
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

bool same_rect(SDL_Rect a, SDL_Rect b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

struct Geometry {
    int width, height;
    UiRect panel, list, preview, result, name, scope, save, recall, refresh, footer;
    std::size_t selected_first_line;
    float name_scroll, caret_x, selection_x;
};

constexpr Geometry kMinimum{
    960, 700, {32,32,896,636}, {56,128,280,320}, {356,128,548,340},
    {56,480,848,48}, {56,558,484,32}, {552,558,208,32}, {772,558,132,32},
    {784,614,120,32}, {56,614,112,32}, {184,614,584,32}, 28, 210, 528, 444};
constexpr Geometry kCanonical{
    1672, 941, {316,150.5F,1040,640}, {340,246.5F,328,320}, {688,246.5F,644,344},
    {340,602.5F,992,48}, {340,680.5F,628,32}, {980,680.5F,208,32},
    {1200,680.5F,132,32}, {1212,736.5F,120,32}, {340,736.5F,112,32},
    {468,736.5F,728,32}, 34, 66, 956, 872};

void geometry(const RegistrationBrowserLayout& actual, const Geometry& expected) {
    require(actual.width == static_cast<float>(expected.width) &&
            actual.height == static_cast<float>(expected.height), "literal logical dimensions");
    const std::array<std::pair<UiRect, UiRect>, 10> pairs{{
        {actual.panel, expected.panel}, {actual.list, expected.list},
        {actual.preview, expected.preview}, {actual.result, expected.result},
        {actual.name, expected.name}, {actual.save_scope, expected.scope},
        {actual.save_new, expected.save}, {actual.recall, expected.recall},
        {actual.refresh, expected.refresh}, {actual.footer, expected.footer}}};
    for (const auto& [a, b] : pairs) require(same_rect(a, b), "literal frozen modal rectangle");
    const auto& p = expected.panel;
    require(same_rect(actual.title, {p.x+24, p.y+18, p.width-160, 28}), "title allocation");
    require(same_rect(actual.close, {p.x+p.width-112, p.y+16, 88, 32}), "Close allocation");
    require(same_rect(actual.scan_summary, {p.x+24, p.y+56, p.width-48, 20}), "scan allocation");
    require(same_rect(actual.name_label, {expected.name.x, expected.name.y-22,
                                        expected.name.width, 16}), "Name label allocation");
    require(same_rect(actual.scope_label, {expected.scope.x, expected.scope.y-22, 208, 16}),
            "scope label allocation");
    require(same_rect(actual.list_count, {expected.list.x, expected.list.y+320,
                                        expected.list.width, 20}), "list count allocation");
    for (std::size_t row = 0; row < 8; ++row)
        require(same_rect(actual.rows[row], {expected.list.x,
            expected.list.y+40.0F*static_cast<float>(row), expected.list.width-12, 40}),
            "eight literal row endpoints exclude scrollbar");
    require(same_rect(actual.scrollbar, {expected.list.x+expected.list.width-12,
                expected.list.y, 12, 320}), "scrollbar allocation");
    require(same_rect(actual.scrollbar_thumb, actual.scrollbar), "one-entry thumb fills track");
}

struct State {
    float sx{}, sy{};
    SDL_Rect viewport{}, clip{};
    SDL_bool clipping{};
    SDL_BlendMode blend{};
    SDL_Texture* target{};
};

State renderer_state(SDL_Renderer* renderer) {
    State result;
    SDL_RenderGetScale(renderer, &result.sx, &result.sy);
    require(SDL_RenderSetScale(renderer, 1, 1) == 0, "read physical renderer coordinates");
    SDL_RenderGetViewport(renderer, &result.viewport);
    SDL_RenderGetClipRect(renderer, &result.clip);
    result.clipping = SDL_RenderIsClipEnabled(renderer);
    result.target = SDL_GetRenderTarget(renderer);
    require(SDL_GetRenderDrawBlendMode(renderer, &result.blend) == 0, "read renderer blend mode");
    require(SDL_RenderSetScale(renderer, result.sx, result.sy) == 0, "restore observation scale");
    return result;
}

void state_unchanged(SDL_Renderer* renderer, const State& before) {
    const auto after = renderer_state(renderer);
    require(before.sx == after.sx && before.sy == after.sy &&
        same_rect(before.viewport, after.viewport) && same_rect(before.clip, after.clip) &&
        before.clipping == after.clipping && before.blend == after.blend &&
        before.target == after.target, "paint restores exact scale, clip/enabled, viewport, blend and target");
    ++restored_states;
}

struct Frame {
    int width{}, height{};
    float scale{};
    std::vector<Pixel> pixels;

    const Pixel& at(int x, int y) const {
        return pixels[static_cast<std::size_t>(y)*static_cast<std::size_t>(width)+
                      static_cast<std::size_t>(x)];
    }
};

struct Canvas {
    using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)>;
    using Renderer = std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)>;
    int width, height;
    float scale;
    Surface surface;
    Renderer renderer;
    std::unique_ptr<Drawing> drawing;

    Canvas(const Geometry& size, float requested_scale)
        : width(static_cast<int>(std::lround(static_cast<float>(size.width)*requested_scale))),
          height(static_cast<int>(std::lround(static_cast<float>(size.height)*requested_scale))),
          scale(requested_scale),
          surface(SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_RGBA32),
                  SDL_FreeSurface), renderer(nullptr, SDL_DestroyRenderer) {
        require(surface != nullptr, "create RGBA32 backing surface");
        renderer.reset(SDL_CreateSoftwareRenderer(surface.get()));
        require(renderer != nullptr, "create actual SDL software renderer");
        SDL_RendererInfo info{};
        require(SDL_GetRendererInfo(renderer.get(), &info) == 0 &&
            (info.flags & SDL_RENDERER_SOFTWARE) != 0, "renderer identifies software implementation");
        drawing = std::make_unique<Drawing>(renderer.get());
        std::string error;
        const bool initialized = drawing->initialize(error);
        require(initialized, "initialize production Drawing: " + error);
        clear();
    }

    void clear() {
        require(SDL_RenderSetScale(renderer.get(), 1, 1) == 0, "reset physical scale");
        require(SDL_RenderSetClipRect(renderer.get(), nullptr) == 0, "disable prior clip");
        require(SDL_SetRenderDrawColor(renderer.get(), kSentinel[0], kSentinel[1],
                kSentinel[2], kSentinel[3]) == 0 && SDL_RenderClear(renderer.get()) == 0,
                "clear target to independent sentinel");
        require(SDL_RenderSetScale(renderer.get(), scale, scale) == 0, "set admitted drawable scale");
    }

    void clip(SDL_Rect physical) {
        require(SDL_RenderSetScale(renderer.get(), 1, 1) == 0, "set clip at physical scale");
        require(SDL_RenderSetClipRect(renderer.get(), &physical) == 0, "enable physical clip");
        require(SDL_RenderSetScale(renderer.get(), scale, scale) == 0, "restore requested scale");
    }

    void paint(const RegistrationBrowserModel& browser, UiPresentation presentation) {
        const auto before = renderer_state(renderer.get());
        const auto copied = browser.view();
        paint_registration_browser(*drawing, browser.layout(), copied, presentation);
        require(SDL_RenderFlush(renderer.get()) == 0, "flush actual painter");
        state_unchanged(renderer.get(), before);
        ++frames;
    }

    Frame read() const {
        require(SDL_RenderFlush(renderer.get()) == 0, "flush before pixel observation");
        require(SDL_LockSurface(surface.get()) == 0, "lock complete backing surface");
        Frame result{width, height, scale, std::vector<Pixel>(
            static_cast<std::size_t>(width)*static_cast<std::size_t>(height))};
        const auto* source = static_cast<const std::uint8_t*>(surface->pixels);
        for (int y = 0; y < height; ++y)
            std::memcpy(result.pixels.data()+static_cast<std::size_t>(y)*static_cast<std::size_t>(width),
                source+static_cast<std::size_t>(y)*static_cast<std::size_t>(surface->pitch),
                static_cast<std::size_t>(width)*sizeof(Pixel));
        SDL_UnlockSurface(surface.get());
        return result;
    }
};

template <typename Check>
void region(const Frame& frame, UiRect bounds, Check check) {
    const int x0 = std::max(0, static_cast<int>(std::floor(bounds.x*frame.scale)));
    const int y0 = std::max(0, static_cast<int>(std::floor(bounds.y*frame.scale)));
    const int x1 = std::min(frame.width, static_cast<int>(std::ceil((bounds.x+bounds.width)*frame.scale)));
    const int y1 = std::min(frame.height, static_cast<int>(std::ceil((bounds.y+bounds.height)*frame.scale)));
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const double lx = (static_cast<double>(x)+0.5)/frame.scale;
            const double ly = (static_cast<double>(y)+0.5)/frame.scale;
            if (inside(bounds, lx, ly)) check(x, y, lx, ly, frame.at(x, y));
        }
    }
}

void panel_pixels(const Frame& frame, const Geometry& expected,
                  std::optional<SDL_Rect> physical_clip = std::nullopt) {
    std::size_t painted = 0;
    for (int y = 0; y < frame.height; ++y) {
        for (int x = 0; x < frame.width; ++x) {
            const bool in_clip = !physical_clip || (x >= physical_clip->x && y >= physical_clip->y &&
                x < physical_clip->x+physical_clip->w && y < physical_clip->y+physical_clip->h);
            const bool in_panel = inside(expected.panel, (static_cast<double>(x)+0.5)/frame.scale,
                (static_cast<double>(y)+0.5)/frame.scale);
            const bool changed = frame.at(x, y) != kSentinel;
            if (changed != (in_clip && in_panel)) {
                require(false, "exact opaque panel/clip confinement at pixel " +
                        std::to_string(x) + "," + std::to_string(y));
            }
            painted += changed ? 1U : 0U;
        }
    }
    examined_pixels += static_cast<std::uint64_t>(frame.pixels.size());
    require(painted != 0 || (physical_clip && (physical_clip->w == 0 || physical_clip->h == 0)),
            "nonempty panel paints, enabled empty clip paints nothing");
}

bool visible_text(Pixel pixel) {
    // All inspected text cells have dark backing (maximum red 61); this also
    // excludes cyan focus and the blue-green selection fill. Geometry checks
    // below compare every changed pixel, including weaker antialiased edges.
    return pixel[0] >= 80U && pixel[0] >= pixel[1] && pixel[1] >= pixel[2];
}

void line_cells(const Frame& frame, std::string_view text, float x, float y,
                float size, float height = 18.0F) {
    float pen = x;
    for (std::size_t index = 0; index < text.size(); ++index) {
        const float width = advance(text[index], size);
        if (text[index] != ' ') {
            std::size_t ink = 0;
            region(frame, {pen, y, width, height},
                [&ink](int, int, double, double, Pixel pixel) { ink += visible_text(pixel) ? 1U : 0U; });
            require(ink != 0, "visible literal glyph " + std::to_string(index) + " in `" +
                    std::string(text) + "`");
            ++glyph_cells;
        }
        pen += width;
    }
}

void measured_line(Canvas& canvas, const Frame& frame, std::string_view text,
                   float x, float y, float size, float expected_width) {
    require(literal_width(text, size) == expected_width, "literal font-width arithmetic");
    require(canvas.drawing->text_width(text, size) == expected_width, "Drawing matches pinned text width");
    line_cells(frame, text, x, y, size);
}

void text_band(const Frame& frame, UiRect guard, UiRect allowed, Pixel background) {
    region(frame, guard, [&](int, int, double x, double y, Pixel pixel) {
        if (pixel != background) require(inside(allowed, x, y), "all text ink stays in its exact dedicated bounds");
    });
}

LibraryView valid_library() {
    ControlSnapshot controls;
    controls.drawbars[0][0] = {8,7,6,5,4,3,2,1,0};
    controls.drawbars[0][1] = {0,1,2,3,4,5,6,7,8};
    controls.drawbars[1][0] = {8,0,8,0,8,0,8,0,8};
    controls.drawbars[1][1] = {1,2,3,4,5,6,7,8,0};
    controls.route_enabled = {false, true};
    controls.selected_banks = {DrawbarBank::A, DrawbarBank::B};
    controls.fixed_registrations = {FixedRegistration::F, FixedRegistration::None};
    controls.pedal_drawbars = {8, 3};
    controls.percussion = {true, PercussionHarmonic::Third, PercussionVolume::Soft, PercussionDecay::Fast};
    controls.expression = 0.25;
    require(is_valid_control_snapshot(controls), "fixture is a valid complete control copy");
    LibraryEntry entry;
    entry.name = std::string(48, 'W');
    entry.key = entry.name + ".b3performance";
    entry.scope = RegistrationScope::Performance;
    entry.status = LibraryEntryStatus::Valid;
    entry.controls = controls;
    LibraryView result;
    result.catalog.entries = {entry};
    result.catalog.generation = 1;
    result.catalog.status = LibraryCatalogStatus::Ready;
    result.catalog.candidate_count = 1;
    result.last_scan_status = LibraryCatalogStatus::Ready;
    result.catalog_stale = false;
    result.selected_key = entry.key;
    result.selected_preview = entry;
    result.name_draft = entry.name;
    result.observation_fresh = true;
    result.save_new_availability = {true, LibraryOutcome::Accepted, "Save acknowledged controls"};
    result.current_reference = LibraryCurrentReferenceView{
        entry.name + ".b3registration", entry.name, RegistrationScope::Registration,
        LibraryReferenceOrigin::AcknowledgedSave, true, true};
    LibraryOperationView operation;
    operation.operation_id = 7;
    operation.kind = LibraryOperationKind::SaveNew;
    operation.phase = LibraryOperationPhase::Finished;
    operation.target_key = entry.name + ".b3registration";
    operation.target_name = entry.name;
    operation.target_scope = RegistrationScope::Registration;
    operation.outcome = LibraryOutcome::SavedWithWarning;
    operation.reason = "File committed; refresh needs attention.";
    result.operation = operation;
    result.controls_pending = true;
    return result;
}

void tap(RegistrationBrowserModel& browser, Key key, bool shift = false) {
    RegistrationBrowserKeyInput input;
    input.key = key;
    input.physical_key = static_cast<std::uint16_t>(64U+static_cast<unsigned>(key));
    input.down = true;
    input.shift = shift;
    require(!browser.key(input), "presentation-only key emits no library intent");
    input.down = false;
    require(!browser.key(input), "real key Up emits no library intent");
}

void select_last_six(Canvas& canvas, RegistrationBrowserModel& browser, const Geometry& g) {
    tap(browser, Key::Tab);
    tap(browser, Key::End);
    const auto end = browser.view();
    require(end.focus == Focus::Name && end.name_caret == 48 && end.name_anchor == 48,
            "public keyboard route focuses Name and reaches byte 48");
    const auto offset = browser_name_byte_at(*canvas.drawing, browser.layout(), end, g.selection_x);
    require(offset == 42, "scrolled measured pointer reaches literal byte 42");
    const UiPoint point{g.selection_x, g.name.y+16};
    require(!browser.pointer({UiPointerKind::Down, point}, false, offset), "Name pointer positions caret only");
    require(!browser.pointer({UiPointerKind::Up, point}), "Name pointer releases physical ownership");
    tap(browser, Key::End, true);
    const auto selected = browser.view();
    require(selected.name_caret == 48 && selected.name_anchor == 42 && selected.text_input_active,
            "Shift+End selects six complete trailing bytes");
}

struct RootCase {
    std::string input, displayed, painted;
    float width{};
};

RootCase root_case(unsigned index, const Geometry& g) {
    constexpr std::string_view overflow = "Path too long to display; see diagnostics";
    switch (index) {
    case 0: return {"/srv/organ/Registrations", "/srv/organ/Registrations",
        "Library folder: /srv/organ/Registrations", 234};
    case 1: return {"", "", "Library folder: Unavailable", 159.375F};
    case 2: {
        const std::string path = "/" + std::string(400, 'W');
        return {path, path, "Library folder: /" + std::string(g.width == 960 ? 62U : 74U, 'W') + "...",
            g.width == 960 ? 847.875F : 991.875F};
    }
    case 3: return {"/srv/\xC3\xA9\\takes\n", "[escaped bytes] /srv/\\xC3\\xA9\\\\takes\\x0A",
        "Library folder: [escaped bytes] /srv/\\xC3\\xA9\\\\takes\\x0A", 338.25F};
    case 4: return {std::string(32769, 'W'), std::string(overflow),
        "Library folder: Path too long to display; see diagnostics", 333};
    case 5: return {std::string(8193, '\x80'), std::string(overflow),
        "Library folder: Path too long to display; see diagnostics", 333};
    default: throw std::runtime_error("undeclared root-display fixture");
    }
}

void root_pixels(Canvas& canvas, const Frame& frame, const Geometry& g, const RootCase& root) {
    const UiRect allowed{g.panel.x+24, g.panel.y+76, g.panel.width-48, 16};
    measured_line(canvas, frame, root.painted, allowed.x, allowed.y, 12, root.width);
    require(root.width <= allowed.width, "literal folder string fits its fixed allocation");
    // The horizontal panel gradient is constant along each row. The untouched
    // x+8 sample is outside all text, borders and the root's padded allocation.
    const int reference_x = static_cast<int>(std::floor((g.panel.x+8)*frame.scale));
    region(frame, {g.panel.x+6, g.panel.y+74, g.panel.width-12, 20},
        [&](int, int y, double x, double ly, Pixel pixel) {
            if (pixel != frame.at(reference_x, y))
                require(inside(allowed, x, ly), "root ink cannot enter summary, list or horizontal gutters");
        });
}

void long_names(Canvas& canvas, const Frame& frame, const Geometry& g) {
    const float x = g.preview.x+14;
    const float width = g.preview.width-28;
    const std::string widest(48, 'W');
    require(canvas.drawing->text_width(widest, 18) == 864, "48 W selected name has literal 864-unit width");
    line_cells(frame, std::string(g.selected_first_line, 'W'), x, g.preview.y+28, 18, 22);
    line_cells(frame, std::string(48-g.selected_first_line, 'W'), x, g.preview.y+50, 18, 22);
    text_band(frame, {g.preview.x+1, g.preview.y+26, g.preview.width-2, 48},
              {x, g.preview.y+28, width, 44}, kPreview);

    const std::string current = "Current (R): " + widest + " / Modified / Source missing";
    measured_line(canvas, frame, current, g.result.x+12, g.result.y+5, 12, 816.375F);
    const std::string operation = "Saved with warning (R): " + widest;
    measured_line(canvas, frame, operation, g.result.x+12, g.result.y+25, 13, 783.25F);
    require(g.result.width-24 == (g.width == 960 ? 824 : 968), "literal result text width");
    text_band(frame, {g.result.x+1, g.result.y+1, g.result.width-2, 23},
              {g.result.x+12, g.result.y+5, g.result.width-24, 18}, kResult);
    text_band(frame, {g.result.x+1, g.result.y+24, g.result.width-2, 23},
              {g.result.x+12, g.result.y+25, g.result.width-24, 18}, kResult);
}

void full_preview(const Frame& frame, const Geometry& g) {
    const float x = g.preview.x+14;
    line_cells(frame, "SELECTED - NOT RECALLED", x, g.preview.y+10, 11, 16);
    line_cells(frame, "Performance - current controls", x, g.preview.y+76, 14);
    line_cells(frame, "Includes expression: 0.25 (saved normalized gain).", x, g.preview.y+96, 13);
    line_cells(frame, "Upper: route Cancelled / remembered bank A / fixed F", x, g.preview.y+130, 13);
    line_cells(frame, "A  876543210       B  012345678", x, g.preview.y+150, 14);
    line_cells(frame, "Lower: route On / remembered bank B / fixed None", x, g.preview.y+176, 13);
    line_cells(frame, "A  808080808       B  123456780", x, g.preview.y+196, 14);
    line_cells(frame, "Pedals: nominal mixture 1 = 8 / mixture 2 = 3", x, g.preview.y+222, 13);
    line_cells(frame, "Percussion: On / 3rd / Soft / Fast decay", x, g.preview.y+242, 13);
    line_cells(frame, "Not stored: notes/history, devices/MIDI, editor/focus/view,", x, g.preview.y+272, 13);
    line_cells(frame, "output trim, specimen profile or scanner/rotary/mic settings.", x, g.preview.y+290, 13);
    line_cells(frame, "Selection previews. Recall applies this entry.", x, g.preview.y+316, 13);
}

void name_pixels(Canvas& canvas, const Frame& frame, const Geometry& g,
                 const RegistrationBrowserModel& browser) {
    const UiRect viewport{g.name.x+10, g.name.y+6, g.name.width-20, 20};
    require(canvas.drawing->text_width(std::string(48, 'W'), 14) == 672, "literal full draft width");
    require(viewport.x-g.name_scroll+672 == g.caret_x, "literal caret-following scroll");
    region(frame, {viewport.x, viewport.y, viewport.width, 2},
        [&](int, int, double x, double, Pixel pixel) {
            const Pixel wanted = x >= g.caret_x && x < g.caret_x+1.5 ? kFocus :
                x >= g.selection_x && x < g.caret_x ? kSelection : kName;
            require(pixel == wanted, "exact Name selection/caret pixels above glyph ink");
        });
    region(frame, {g.caret_x, viewport.y, 1.5F, 20},
        [](int, int, double, double, Pixel pixel) { require(pixel == kFocus, "complete 20-unit visible caret"); });
    for (const float left : {g.name.x+5, g.name.x+g.name.width-10})
        region(frame, {left, viewport.y, 5, 20},
            [](int, int, double, double, Pixel pixel) { require(pixel == kName, "scrolling text cannot cross Name clip gutters"); });
    const auto view = browser.view();
    for (std::size_t byte = 0; byte < 48; ++byte) {
        const float midpoint = viewport.x-g.name_scroll+(static_cast<float>(byte)+0.5F)*14;
        if (midpoint <= viewport.x || midpoint >= viewport.x+viewport.width) continue;
        require(browser_name_byte_at(*canvas.drawing, browser.layout(), view, midpoint-0.015625F) == byte,
                "visible W midpoint left chooses preceding byte");
        require(browser_name_byte_at(*canvas.drawing, browser.layout(), view, midpoint) == byte+1,
                "visible W exact midpoint chooses following byte");
        require(browser_name_byte_at(*canvas.drawing, browser.layout(), view, midpoint+0.015625F) == byte+1,
                "visible W midpoint right chooses following byte");
    }
}

void closed_noop(Canvas& canvas, RegistrationBrowserModel& browser,
                 UiPresentation presentation, const Frame& before) {
    (void)browser.close();
    canvas.paint(browser, presentation);
    require(canvas.read().pixels == before.pixels, "closed painter is an exact whole-target no-op");
    browser.open();
}

void clip_cases(Canvas& canvas, RegistrationBrowserModel& browser, const Geometry& g, unsigned scale_index) {
    constexpr std::array<SDL_Rect, 3> clips{{{63,563,470,24}, {95,845,705,36}, {127,1127,940,48}}};
    tap(browser, Key::SelectAll);
    require(browser.view().name_caret == 48 && browser.view().name_anchor == 0,
            "public SelectAll extends the scrolling selection beyond the left clip");
    canvas.clear();
    canvas.clip(clips[scale_index]);
    const auto before = renderer_state(canvas.renderer.get());
    require(before.clipping == SDL_TRUE && same_rect(before.clip, clips[scale_index]),
            "pre-existing nonempty physical clip is exact");
    for (unsigned repeat = 0; repeat < 3; ++repeat) canvas.paint(browser, UiPresentation::Dimensional);
    const auto clipped = canvas.read();
    panel_pixels(clipped, g, clips[scale_index]);
    closed_noop(canvas, browser, UiPresentation::Dimensional, clipped);
    canvas.clear();
    constexpr SDL_Rect empty{13,17,0,0};
    canvas.clip(empty);
    require(SDL_RenderIsClipEnabled(canvas.renderer.get()) == SDL_TRUE, "empty clip remains enabled");
    canvas.paint(browser, UiPresentation::Dimensional);
    const auto empty_frame = canvas.read();
    panel_pixels(empty_frame, g, empty);
    closed_noop(canvas, browser, UiPresentation::Dimensional, empty_frame);
}

void main_frames() {
    constexpr std::array scales{1.0F, 1.5F, 2.0F};
    for (const Geometry& g : {kMinimum, kCanonical}) {
        for (unsigned scale_index = 0; scale_index < scales.size(); ++scale_index) {
            for (unsigned skin = 0; skin < 2; ++skin) {
                const auto presentation = skin == 0 ? UiPresentation::Dimensional : UiPresentation::Flat;
                current_case = std::to_string(g.width) + "x" + std::to_string(g.height) +
                    "/scale=" + std::to_string(scales[scale_index]) + (skin == 0 ? "/Dimensional" : "/Flat");
                Canvas canvas(g, scales[scale_index]);
                RegistrationBrowserModel browser;
                browser.observe(valid_library());
                require(browser.resize(static_cast<float>(g.width), static_cast<float>(g.height)), "resize browser model");
                geometry(browser.layout(), g);
                const auto root = root_case(scale_index*2+skin, g);
                browser.set_context({true, false, {}, root.input});
                browser.open();
                require(browser.view().library_root_display == root.displayed, "bounded literal root-display transformation");
                require(browser.view().recall_availability.available && browser.view().save_new_availability.available,
                        "valid copied preview and acknowledged Save projection are enabled");
                select_last_six(canvas, browser, g);
                require(SDL_RenderIsClipEnabled(canvas.renderer.get()) == SDL_FALSE, "caller begins with clip disabled");
                canvas.paint(browser, presentation);
                const auto frame = canvas.read();
                panel_pixels(frame, g);
                root_pixels(canvas, frame, g, root);
                long_names(canvas, frame, g);
                full_preview(frame, g);
                name_pixels(canvas, frame, g, browser);
                closed_noop(canvas, browser, presentation, frame);
                if (g.width == 960 && skin == 0) clip_cases(canvas, browser, g, scale_index);
            }
        }
    }
}

void variable_width_hits() {
    current_case = "literal variable-width Name hit midpoints";
    Canvas canvas(kMinimum, 1.5F);
    auto library = valid_library();
    library.name_draft = "WiIlMWj 0";
    RegistrationBrowserModel browser;
    browser.observe(library);
    require(browser.resize(960, 700), "minimum Name geometry");
    browser.open();
    tap(browser, Key::Tab);
    tap(browser, Key::End);
    constexpr std::array<float, 10> positions{0,14,17.9375F,21.875F,25.8125F,38.0625F,
                                             52.0625F,56,60.375F,69.125F};
    require(canvas.drawing->text_width(library.name_draft, 14) == 69.125F, "literal mixed-glyph width");
    const auto view = browser.view();
    for (std::size_t index = 0; index+1 < positions.size(); ++index) {
        const float middle = 66+(positions[index]+positions[index+1])/2;
        require(browser_name_byte_at(*canvas.drawing, browser.layout(), view, middle-0.015625F) == index,
                "mixed-glyph left half has exact byte identity");
        require(browser_name_byte_at(*canvas.drawing, browser.layout(), view, middle) == index+1 &&
                browser_name_byte_at(*canvas.drawing, browser.layout(), view, middle+0.015625F) == index+1,
                "mixed-glyph midpoint/right half has exact byte identity");
    }
    require(browser_name_byte_at(*canvas.drawing, browser.layout(), view, -100) == 0 &&
            browser_name_byte_at(*canvas.drawing, browser.layout(), view, 10000) == 9,
            "Name hit clamps at both literal endpoints");
    require(browser_name_byte_at(*canvas.drawing, browser.layout(), view,
                std::numeric_limits<float>::quiet_NaN()) == 9 &&
            browser_name_byte_at(*canvas.drawing, browser.layout(), view,
                std::numeric_limits<float>::infinity()) == 9, "nonfinite hit retains current caret");
}

void disabled_button(const Frame& frame, UiRect button, std::string_view label, bool focused) {
    region(frame, {button.x, button.y, button.width, 1},
        [](int, int, double, double, Pixel pixel) { require(pixel == kDisabledEdge, "disabled button keeps literal legible edge"); });
    const float label_width = literal_width(label, 12);
    line_cells(frame, label, button.x+(button.width-label_width)/2, button.y+8, 12, 16);
    if (focused)
        region(frame, {button.x+3, button.y+3, button.width-6, 2},
            [](int, int, double, double, Pixel pixel) { require(pixel == kFocus, "disabled Recall retains separate visible focus"); });
}

void unavailable_previews() {
    for (unsigned fixture = 0; fixture < 5; ++fixture) {
        current_case = "minimum Flat unavailable preview " + std::to_string(fixture);
        auto library = valid_library();
        library.operation.reset();
        library.current_reference.reset();
        library.controls_pending = false;
        library.name_draft.clear();
        library.save_new_availability = {false, LibraryOutcome::NoAcknowledgedControls,
                                        "Controls need a confirmed acknowledgment."};
        if (fixture == 0 || fixture == 4) {
            library.selected_key.reset();
            library.selected_preview.reset();
            if (fixture == 4) {
                library.catalog.entries.clear();
                library.catalog.candidate_count = 0;
                library.catalog.status = LibraryCatalogStatus::Empty;
                library.last_scan_status = LibraryCatalogStatus::Empty;
            }
        } else if (fixture == 1) {
            library.selected_preview->status = LibraryEntryStatus::InvalidPayload;
            library.selected_preview->controls.reset();
            library.selected_preview->reason = std::string(256, 'W');
            library.catalog.entries.front() = *library.selected_preview;
            library.catalog.invalid_entry_count = 1;
        } else if (fixture == 2) {
            library.catalog_stale = true;
            library.last_scan_status = LibraryCatalogStatus::DirectoryUnavailable;
            library.last_scan_reason = "Library directory cannot be read.";
        }
        Canvas canvas(kMinimum, 1);
        RegistrationBrowserModel browser;
        browser.observe(library);
        require(browser.resize(960, 700), "minimum unavailable geometry");
        browser.set_context({fixture != 3, false, {}, "/srv/organ/Registrations"});
        browser.open();
        const UiPoint recall_point{844, 630};
        require(!browser.pointer({UiPointerKind::Down, recall_point}), "disabled Recall emits no intention");
        require(!browser.pointer({UiPointerKind::Up, recall_point}), "disabled Recall pointer releases");
        const auto view = browser.view();
        require(view.focus == Focus::Recall && !view.recall_availability.available &&
                !view.save_new_availability.available, "disabled actions remain focusable");
        constexpr std::array outcomes{LibraryOutcome::NoSelection, LibraryOutcome::InvalidEntry,
            LibraryOutcome::CatalogUnavailable, LibraryOutcome::NoAudio, LibraryOutcome::NoSelection};
        require(view.recall_availability.outcome == outcomes[fixture], "truthful disabled reason identity");
        canvas.paint(browser, UiPresentation::Flat);
        const auto frame = canvas.read();
        panel_pixels(frame, kMinimum);
        disabled_button(frame, kMinimum.recall, "RECALL", true);
        disabled_button(frame, kMinimum.save, "SAVE NEW", false);
        line_cells(frame, "Current: no named reference", 68, 485, 12);
        line_cells(frame, "No named operation. Selection has not applied controls.", 68, 505, 13);
        if (fixture == 0) {
            line_cells(frame, "Select an entry to inspect its saved controls. Selection does not recall it.",
                       370, 190, 13);
        } else if (fixture == 1) {
            line_cells(frame, "Cannot recall: invalid controls", 370, 232, 14);
            for (unsigned row = 0; row < 7; ++row)
                line_cells(frame, std::string(row < 6 ? 40U : 16U, 'W'), 370,
                           260+18.0F*static_cast<float>(row), 13);
            text_band(frame, {357,258,546,148}, {370,260,520,144}, kPreview);
        } else if (fixture == 2) {
            line_cells(frame, "Refresh incomplete / 1 retained entries are stale / Recall unavailable", 56, 88, 12.5F);
            line_cells(frame, "Performance / stale", 80, 150, 11.5F);
            line_cells(frame, "A  876543210       B  012345678", 370, 278, 14);
            line_cells(frame, "A  808080808       B  123456780", 370, 324, 14);
            line_cells(frame, "Recall unavailable: Refresh the library first.", 370, 444, 13);
        } else if (fixture == 3) {
            line_cells(frame, "Recall unavailable: Start audio to recall.", 370, 444, 13);
            line_cells(frame, "Recall unavailable: Start audio to recall", 184, 614, 12);
        } else {
            line_cells(frame, "No saved entries. Enter a name to save current controls.", 370, 190, 13);
            line_cells(frame, "0 entries / selection previews", 56, 448, 12);
        }
    }
}

// Complete catalogs at either independent storage limit must explain why Save
// is unavailable before Save receives focus. Obtain the projection from the
// real LibraryModel; no copied availability is manufactured for these cases.
LibraryView capacity_library(std::size_t candidates, std::size_t directory_items) {
    ControlSnapshot controls;
    controls.drawbars[0][0] = {8,4,0,0,2,0,1,0,0};
    controls.expression = 0.375;
    require(is_valid_control_snapshot(controls), "capacity fixture has valid controls");
    LibraryCatalog catalog;
    catalog.status = LibraryCatalogStatus::Ready;
    catalog.reason = "Complete capacity fixture";
    catalog.candidate_count = candidates;
    catalog.directory_items = directory_items;
    for (std::size_t index = 0; index < candidates; ++index) {
        LibraryEntry entry;
        entry.name = "Entry" + std::to_string(1000+index);
        entry.key = entry.name + ".b3registration";
        entry.scope = RegistrationScope::Registration;
        entry.status = LibraryEntryStatus::Valid;
        entry.controls = controls;
        catalog.entries.push_back(std::move(entry));
    }
    LibraryModel library;
    const auto refresh = library.request_refresh();
    require(refresh.has_value(), "public refresh creates a catalog generation");
    catalog.generation = refresh->generation;
    require(library.replace_catalog(catalog), "complete capacity catalog is admitted");
    require(library.select("Entry1000.b3registration"), "select a valid existing entry");
    require(library.set_name("New registration") &&
            library.set_save_scope(RegistrationScope::Registration),
            "valid noncolliding Save draft is admitted");

    SessionSnapshot before;
    before.prepared = true;
    before.running = true;
    before.publication_revision = 10;
    before.sample_rate = 48000;
    before.frame_clock = 256;
    library.observe({before, true}, 0);
    const auto intent = library.note_control_intent(controls, {before, true});
    require(intent.has_value(), "public control intent captures a fresh basis");
    require(library.submitted({SessionStatus::Ok, 7}, intent) == LibraryOutcome::Accepted,
            "public submission records the control sequence");
    auto after = before;
    after.controls = controls;
    after.publication_revision = 12;
    after.resolved_sequence = 7;
    after.last_applied_sequence = 7;
    after.frame_clock = 320;
    library.observe({after, true}, 1);
    const auto view = library.view();
    require(view.catalog.complete() && view.catalog.status == LibraryCatalogStatus::Ready &&
            view.last_scan_status == LibraryCatalogStatus::Ready && !view.catalog_stale &&
            view.catalog.entries.size() == candidates && view.catalog.candidate_count == candidates &&
            view.catalog.directory_items == directory_items && view.catalog.warning_count() == 0,
            "capacity is a complete ready catalog, not a failed or partial refresh");
    require(view.observation_fresh && !view.controls_pending &&
            view.control_basis.phase == LibraryControlBasisPhase::Proved &&
            view.control_basis.submitted_sequence == 7 && !view.operation && !view.current_reference,
            "capacity fixture has proved controls without a named operation or footer error");
    require(!view.save_new_availability.available &&
            view.save_new_availability.outcome == LibraryOutcome::CatalogUnavailable &&
            view.save_new_availability.reason == "Library has no capacity for another entry",
            "LibraryModel owns the exact capacity refusal");
    return view;
}

void capacity_previews() {
    constexpr std::array capacities{
        std::pair<std::size_t, std::size_t>{128, 128},
        std::pair<std::size_t, std::size_t>{1, 512}};
    constexpr std::string_view hint =
        "Save unavailable: Library has no capacity for another entry";
    for (const auto& [candidates, directory_items] : capacities) {
        for (const auto presentation : {UiPresentation::Dimensional, UiPresentation::Flat}) {
            for (const auto focus : {Focus::List, Focus::Name}) {
                current_case = "minimum capacity " + std::to_string(candidates) + " candidates/" +
                    std::to_string(directory_items) + " directory items/" +
                    (presentation == UiPresentation::Flat ? "Flat/" : "Dimensional/") +
                    (focus == Focus::Name ? "Name" : "List");
                const auto library = capacity_library(candidates, directory_items);
                Canvas canvas(kMinimum, 1);
                RegistrationBrowserModel browser;
                browser.observe(library);
                require(browser.resize(960, 700), "minimum capacity geometry");
                browser.set_context({true, false, {}, "/srv/organ/Registrations"});
                browser.open();
                if (focus == Focus::Name) tap(browser, Key::Tab);
                const auto view = browser.view();
                require(view.focus == focus && view.focus != Focus::SaveNew && view.edit_reason.empty() &&
                        view.text_input_active == (focus == Focus::Name),
                        "capacity reason must be visible with ordinary List or Name focus");
                require(!view.save_new_availability.available &&
                        view.save_new_availability.outcome == LibraryOutcome::CatalogUnavailable &&
                        view.save_new_availability.reason == "Library has no capacity for another entry" &&
                        view.recall_availability.available && view.refresh_availability.available,
                        "full capacity disables Save while valid Recall and Refresh remain available");
                const auto& layout = browser.layout();
                require(same_rect(layout.panel, {32,32,896,636}) &&
                        same_rect(layout.name, {56,558,484,32}) &&
                        same_rect(layout.save_new, {772,558,132,32}) &&
                        same_rect(layout.footer, {184,614,584,32}),
                        "literal minimum panel, Name, Save and footer bounds");
                require(view.first_visible_row == 0 &&
                        same_rect(layout.scrollbar_thumb,
                            candidates == 128 ? UiRect{324,128,12,24} : UiRect{324,128,12,320}),
                        "complete full catalog retains the literal bounded list thumb");

                canvas.paint(browser, presentation);
                const auto frame = canvas.read();
                panel_pixels(frame, kMinimum);
                disabled_button(frame, {772,558,132,32}, "SAVE NEW", false);
                region(frame, {772,558,132,32},
                    [](int, int, double, double, Pixel pixel) {
                        require(pixel != kFocus, "disabled Save has no borrowed Name or List focus");
                    });
                const UiRect focus_edge = focus == Focus::Name ?
                    UiRect{59,561,478,2} : UiRect{59,131,262,2};
                region(frame, focus_edge,
                    [](int, int, double, double, Pixel pixel) {
                        require(pixel == kFocus, "actual Name or List focus stays visible");
                    });
                // Literal final-word cells start at x=383. The incorrect
                // Refresh hint ends at x=310.25 and cannot satisfy them.
                measured_line(canvas, frame, hint, 56, 595, 12, 358.875F);
                line_cells(frame, "entry", 383, 595, 12, 16);
                constexpr UiRect hint_ink{56,595,358.875F,16};
                require(hint_ink.width < 484, "complete capacity reason fits the minimum Name hint");
                // Both skins have row-constant panel backing here. x=40 is
                // untouched; this checks all four gutters without exempting
                // the whole Name textbox or the adjacent scope explanation.
                region(frame, {50,592,496,22},
                    [&](int, int y, double x, double ly, Pixel pixel) {
                        if (pixel != frame.at(40, y))
                            require(inside(hint_ink, x, ly), "capacity hint stays inside exact literal ink bounds");
                    });
                line_cells(frame, candidates == 128 ?
                    "Library ready / 128 candidates / 0 invalid / 0 ambiguous / 0 names omitted" :
                    "Library ready / 1 candidates / 0 invalid / 0 ambiguous / 0 names omitted",
                    56, 88, 12.5F);
                line_cells(frame, "Selection previews. Recall applies this entry.", 370, 444, 13);

                // Check disabled activation only after the non-Save-focus
                // raster; no accurate Save-focus footer can mask the defect.
                const UiPoint save_point{838,574};
                require(!browser.pointer({UiPointerKind::Down, save_point}), "full-capacity Save click emits no intent");
                require(!browser.pointer({UiPointerKind::Up, save_point}), "disabled Save pointer releases");
                require(browser.view().focus == Focus::SaveNew, "disabled Save remains focusable");
                tap(browser, Key::Enter);
                tap(browser, Key::Space);
            }
        }
    }
}

// A052: public-model Unconfirmed receipts and independent literal presentation.
enum class UnconfirmedFixture {
    SaveDeadlineAction, SaveDeadlineOperation,
    SaveMismatchAction, SaveMismatchOperation, RecallDeadline
};

LibraryView unconfirmed_library(UnconfirmedFixture fixture) {
    const bool recall = fixture == UnconfirmedFixture::RecallDeadline;
    const bool action = fixture == UnconfirmedFixture::SaveDeadlineAction ||
        fixture == UnconfirmedFixture::SaveMismatchAction;
    const bool mismatch = fixture == UnconfirmedFixture::SaveMismatchAction ||
        fixture == UnconfirmedFixture::SaveMismatchOperation;
    const bool ready = fixture == UnconfirmedFixture::SaveDeadlineAction;
    constexpr std::string_view deadline_reason = "The two-second acknowledgment deadline expired";
    constexpr std::string_view mismatch_reason =
        "Resolved controls did not confirm the original control intention";
    const auto reason = mismatch ? mismatch_reason : deadline_reason;
    const std::string target_name(48, 'W');
    const auto target_scope = recall ? RegistrationScope::Performance : RegistrationScope::Registration;
    const std::string target_key = target_name + (recall ? ".b3performance" : ".b3registration");

    ControlSnapshot earlier_controls;
    earlier_controls.drawbars[0][0] = {8,4,0,0,2,0,1,0,0};
    earlier_controls.expression = 0.375;
    auto requested_controls = earlier_controls;
    if (!ready) {
        requested_controls.drawbars[0][0][0] = 6;
        requested_controls.expression = 0.625;
    }
    require(is_valid_control_snapshot(earlier_controls) &&
            is_valid_control_snapshot(requested_controls), "unconfirmed fixture has valid complete controls");
    const auto entry = [](std::string name, RegistrationScope scope, const ControlSnapshot& controls) {
        LibraryEntry result;
        result.name = std::move(name);
        result.key = result.name + (scope == RegistrationScope::Registration ?
            ".b3registration" : ".b3performance");
        result.scope = scope;
        result.status = LibraryEntryStatus::Valid;
        result.controls = controls;
        return result;
    };
    const auto earlier = entry("Earlier reference", RegistrationScope::Registration, earlier_controls);
    const auto selected = entry("Selected preview", RegistrationScope::Registration, earlier_controls);
    const auto target = entry(target_name, target_scope, requested_controls);
    LibraryCatalog catalog;
    catalog.status = LibraryCatalogStatus::Ready;
    catalog.entries = {earlier, selected};
    if (recall) catalog.entries.push_back(target);
    catalog.candidate_count = catalog.entries.size();
    catalog.directory_items = catalog.entries.size();
    LibraryModel library;
    const auto refresh = library.request_refresh();
    require(refresh.has_value(), "public refresh allocates the unconfirmed fixture generation");
    catalog.generation = refresh->generation;
    require(library.replace_catalog(catalog) && library.select(earlier.key),
            "public catalog admission selects the earlier reference");

    SessionSnapshot before;
    before.controls = earlier_controls;
    before.prepared = true;
    before.running = true;
    before.publication_revision = 10;
    before.sample_rate = 48000;
    before.frame_clock = 256;
    library.observe({before, true}, 0);
    const auto previous = library.request_recall(earlier, earlier_controls, {before, true}, 1);
    require(previous.outcome == LibraryOutcome::Accepted && previous.recall.has_value(),
            "an explicit prior Recall creates the retained reference receipt");
    require(library.submitted({SessionStatus::Ok, 3}, previous.recall->control_intent) ==
            LibraryOutcome::Accepted, "prior Recall records its one copied submission");
    auto actual = before;
    actual.publication_revision = 12;
    actual.resolved_sequence = 3;
    actual.last_applied_sequence = 3;
    actual.frame_clock = 320;
    library.observe({actual, true}, 2);
    const auto established = library.view();
    require(established.operation && established.operation->outcome == LibraryOutcome::Applied &&
            established.current_reference && established.current_reference->key == earlier.key &&
            established.current_reference->origin == LibraryReferenceOrigin::Recall &&
            established.control_basis.phase == LibraryControlBasisPhase::Proved,
            "newer matching public observation establishes the earlier reference");

    if (recall) {
        require(library.select(target.key), "explicit Recall selects its complete 48-byte target");
        const auto request = library.request_recall(target, actual.controls, {actual, true}, 10);
        require(request.outcome == LibraryOutcome::Accepted && request.recall &&
                request.recall->control_intent.expected_controls == requested_controls,
                "Performance Recall copies its exact complete target controls");
        require(library.submitted({SessionStatus::Ok, 7}, request.recall->control_intent) ==
                LibraryOutcome::Accepted, "unconfirmed Recall records one original submission");
    } else {
        require(library.set_name(target_name) && library.set_save_scope(RegistrationScope::Registration),
                "Save admits its original full-length target and scope");
        if (!ready) {
            const auto intent = library.note_control_intent(requested_controls, {actual, true});
            require(intent && intent->expected_controls == requested_controls,
                    "waiting Save uses a real public whole-control intention");
            require(library.submitted({SessionStatus::Ok, 7}, intent) == LibraryOutcome::Accepted,
                    "waiting Save records its original control sequence");
        }
        const auto request = library.request_save_new({actual, true}, 10);
        require(request.outcome == LibraryOutcome::Accepted && !request.recall,
                "Save request emits no Recall control effect");
    }
    const auto pending = library.view();
    require(pending.operation && pending.operation->phase == (ready ?
                LibraryOperationPhase::ReadyToSave : LibraryOperationPhase::AwaitingAcknowledgment) &&
            pending.operation->outcome == LibraryOutcome::Accepted &&
            pending.operation->operation_id != previous.recall->operation_id &&
            pending.operation->submitted_sequence == (ready ? 3U : 7U),
            "public receipt reaches the intended pre-timeout or pre-mismatch phase");
    const auto operation_id = pending.operation->operation_id;
    require(library.select(selected.key) && library.set_name("Retained draft") &&
            library.set_save_scope(RegistrationScope::Performance),
            "later selection, draft and scope edits cannot retarget the outstanding receipt");

    auto terminal_observation = actual;
    if (mismatch) {
        terminal_observation.publication_revision = 14;
        terminal_observation.resolved_sequence = 7;
        terminal_observation.last_applied_sequence = 7;
        terminal_observation.frame_clock = 384;
        require(terminal_observation.controls != requested_controls,
                "mismatch resolves the sequence with different complete controls before the deadline");
    }
    const std::uint64_t terminal_time = mismatch ? 11U : 2010U;
    if (action) {
        require(!library.take_save_intent({terminal_observation, true}, terminal_time),
                "public Save take refuses an effect and exposes its actual Unconfirmed action reason");
    } else library.observe({terminal_observation, true}, terminal_time);
    const auto view = library.view();
    require(view.operation && view.operation->kind == (recall ?
                LibraryOperationKind::Recall : LibraryOperationKind::SaveNew) &&
            view.operation->operation_id == operation_id &&
            view.operation->phase == LibraryOperationPhase::Finished &&
            view.operation->outcome == LibraryOutcome::Unconfirmed && view.operation->reason == reason &&
            view.operation->target_name == target_name && view.operation->target_key == target_key &&
            view.operation->target_scope == target_scope &&
            view.operation->submitted_sequence == (ready ? 3U : 7U),
            "terminal receipt retains the exact kind, identity, full target, scope, sequence and actual reason");
    require(view.action_outcome == (action ? LibraryOutcome::Unconfirmed : LibraryOutcome::Accepted) &&
            (!action || view.action_reason == reason),
            "public action and operation inputs independently select both footer branches");
    require(view.selected_key == selected.key && view.selected_preview &&
            view.selected_preview->name == "Selected preview" && view.name_draft == "Retained draft" &&
            view.save_scope == RegistrationScope::Performance && view.current_reference &&
            view.current_reference->key == earlier.key && view.current_reference->name == earlier.name &&
            view.current_reference->scope == RegistrationScope::Registration &&
            view.current_reference->origin == LibraryReferenceOrigin::Recall &&
            !view.current_reference->modified && !view.current_reference->missing,
            "selection, retained draft and earlier current reference remain distinct from the failed target");
    require(view.observation_fresh && !view.catalog_stale && view.catalog.complete() &&
            view.catalog.generation == catalog.generation &&
            view.catalog.entries.size() == catalog.entries.size() &&
            view.catalog.candidate_count == catalog.candidate_count &&
            view.catalog.directory_items == catalog.directory_items &&
            view.control_basis.phase == (ready ? LibraryControlBasisPhase::Proved : mismatch ?
                LibraryControlBasisPhase::Invalid : LibraryControlBasisPhase::AwaitingAcknowledgment) &&
            view.controls_pending == (!ready && !mismatch),
            "the actual terminal observation changes neither the catalog nor the receipt's control history");

    // Preserve the actual view above before negative effect probes update the
    // model's generic action diagnostic. No copied outcome is edited for paint.
    require(!library.take_save_intent({terminal_observation, true}, terminal_time+1),
            "terminal Unconfirmed cannot release any Save storage effect");
    const auto denied = library.authorize_save(operation_id, {terminal_observation, true}, terminal_time+1);
    require(!denied.permitted && denied.reason == "No matching Save new storage effect",
            "no issued storage effect means no file commit authorization");
    auto late = terminal_observation;
    late.controls = requested_controls;
    late.publication_revision = 16;
    late.resolved_sequence = ready ? 3U : 7U;
    late.last_applied_sequence = ready ? 3U : 7U;
    late.frame_clock = 448;
    library.observe({late, true}, terminal_time+2);
    const auto after_late = library.view();
    require(after_late.operation && after_late.operation->operation_id == operation_id &&
            after_late.operation->phase == LibraryOperationPhase::Finished &&
            after_late.operation->outcome == LibraryOutcome::Unconfirmed &&
            after_late.operation->reason == reason && after_late.operation->target_key == target_key &&
            after_late.current_reference && after_late.current_reference->key == earlier.key &&
            after_late.name_draft == "Retained draft" && after_late.selected_key == selected.key &&
            after_late.catalog.generation == catalog.generation &&
            after_late.catalog.entries.size() == catalog.entries.size(),
            "late matching controls never revive, retarget, commit or promote the terminal receipt");
    require(!library.take_save_intent({late, true}, terminal_time+3) &&
            !library.authorize_save(operation_id, {late, true}, terminal_time+3).permitted,
            "late matching controls still release no Save effect or commit authorization");
    return view;
}

struct UnconfirmedFooter {
    std::string_view first, second;
    float first_width, second_width;
};

UnconfirmedFooter unconfirmed_footer(UnconfirmedFixture fixture) {
    switch (fixture) {
    case UnconfirmedFixture::SaveDeadlineAction:
        return {"Acknowledgment unconfirmed: The two-second acknowledgment deadline expired",
            "", 499.5F, 0};
    case UnconfirmedFixture::SaveDeadlineOperation:
        return {"Save cancelled; no file was committed. The two-second acknowledgment deadline expired",
            "", 548.25F, 0};
    case UnconfirmedFixture::SaveMismatchAction:
        return {"Acknowledgment unconfirmed: Resolved controls did not confirm the original control intention",
            "", 570.75F, 0};
    case UnconfirmedFixture::SaveMismatchOperation:
        return {"Save cancelled; no file was committed. Resolved controls did not confirm the original control ",
            "intention", 565.5F, 54};
    case UnconfirmedFixture::RecallDeadline:
        return {"Recall unconfirmed; it may still reach audio. The two-second acknowledgment deadline expired",
            "", 577.875F, 0};
    }
    throw std::runtime_error("undeclared Unconfirmed presentation fixture");
}

void unconfirmed_previews() {
    constexpr std::array fixtures{
        UnconfirmedFixture::SaveDeadlineAction, UnconfirmedFixture::SaveDeadlineOperation,
        UnconfirmedFixture::SaveMismatchAction, UnconfirmedFixture::SaveMismatchOperation,
        UnconfirmedFixture::RecallDeadline};
    constexpr std::array<std::string_view, 5> labels{
        "Save deadline/action", "Save deadline/operation", "Save mismatch/action",
        "Save mismatch/operation", "Recall deadline/operation"};
    for (std::size_t index = 0; index < fixtures.size(); ++index) {
        const auto fixture = fixtures[index];
        for (const auto presentation : {UiPresentation::Dimensional, UiPresentation::Flat}) {
            current_case = "minimum Unconfirmed/" + std::string(labels[index]) +
                (presentation == UiPresentation::Flat ? "/Flat" : "/Dimensional");
            const auto library = unconfirmed_library(fixture);
            Canvas canvas(kMinimum, 1);
            RegistrationBrowserModel browser;
            browser.observe(library);
            require(browser.resize(960, 700), "minimum Unconfirmed geometry");
            geometry(browser.layout(), kMinimum);
            browser.set_context({true, false, {}, "/srv/organ/Registrations"});
            browser.open();
            const auto view = browser.view();
            require(view.focus == Focus::List && view.edit_reason.empty() &&
                    view.recall_availability.available && view.refresh_availability.available,
                    "ordinary List focus leaves the actual operation/action footer visible");
            canvas.paint(browser, presentation);
            const auto frame = canvas.read();
            panel_pixels(frame, kMinimum);

            measured_line(canvas, frame, "Current (R): Earlier reference", 68, 485, 12, 175.125F);
            text_band(frame, {57,481,846,23}, {68,485,175.125F,18}, kResult);
            const bool recall = fixture == UnconfirmedFixture::RecallDeadline;
            const std::string heading = std::string(recall ?
                "Recall unconfirmed (P): " : "Save cancelled (R): ") + std::string(48, 'W');
            const float heading_width = recall ? 780.0F : 754.0F;
            measured_line(canvas, frame, heading, 68, 505, 13, heading_width);
            line_cells(frame, std::string(48, 'W'), recall ? 224.0F : 198.0F, 505, 13);
            // Old Save-as-Recall wording extends to x=849.21875, beyond
            // the exact correct Save endpoint x=822; no textbox exemption.
            text_band(frame, {57,504,846,23}, {68,505,heading_width,18}, kResult);
            measured_line(canvas, frame, "Selected preview", 370, 156, 18, 155.8125F);
            measured_line(canvas, frame, "Retained draft", 66, 565, 14, 101.0625F);
            text_band(frame, {61,562,474,24}, {66,565,101.0625F,18}, kName);

            const auto footer = unconfirmed_footer(fixture);
            measured_line(canvas, frame, footer.first, 184, 614, 12, footer.first_width);
            if (!footer.second.empty())
                measured_line(canvas, frame, footer.second, 184, 630, 12, footer.second_width);
            require(footer.first_width <= 584 && footer.second_width <= 584,
                    "complete literal reason fits the two-line minimum footer");
            if (fixture == UnconfirmedFixture::SaveDeadlineAction)
                line_cells(frame, "expired", 638.125F, 614, 12, 16);
            if (fixture == UnconfirmedFixture::SaveMismatchAction)
                line_cells(frame, "intention", 700.75F, 614, 12, 16);
            if (fixture == UnconfirmedFixture::SaveDeadlineOperation ||
                fixture == UnconfirmedFixture::SaveMismatchOperation)
                line_cells(frame, "no file was committed.", 283, 614, 12, 16);
            // The old generic strings end at x=616 and x=687.25, before
            // the separately pinned final-word cells above. Row-constant
            // panel backing supplies exact bounds for both lines and gutters.
            const UiRect first_ink{184,614,footer.first_width,16};
            const UiRect second_ink{184,630,footer.second_width,16};
            region(frame, {178,612,596,36},
                [&](int, int y, double x, double ly, Pixel pixel) {
                    if (pixel != frame.at(40, y))
                        require(inside(first_ink, x, ly) || inside(second_ink, x, ly),
                                "Unconfirmed footer ink stays inside its exact literal lines and gutters");
                });
        }
    }
}
// End A052 append-only regression block.

} // namespace

int main() {
    SDL_SetMainReady();
    try {
        require(SDL_Init(0) == 0, "initialize SDL without hardware subsystems");
        main_frames();
        variable_width_hits();
        unavailable_previews();
        capacity_previews();
        unconfirmed_previews();
        SDL_Quit();
        std::cout << "Registration browser raster: " << frames << " painter calls, " << checks
            << " checks, " << glyph_cells << " literal glyph cells, " << examined_pixels
            << " exact panel/clip pixel checks, " << restored_states
            << " renderer-state restorations; no window/audio/filesystem.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << "; SDL: " << SDL_GetError() << '\n';
        SDL_Quit();
        return 1;
    }
}
