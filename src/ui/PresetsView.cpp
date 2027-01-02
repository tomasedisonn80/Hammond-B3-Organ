#include "PresetsView.h"

#include <algorithm>
#include <cmath>

namespace hammond::ui {
namespace {

// A factory preset's page, and the middle of its line in logical pixels.
struct PageLine {
    int page{0};
    float y{0.0F};
};

#include "BookArt.inc"

static_assert(kLines.size() == kFactoryPresetCount, "run tools/ui3d/book.py again: the ledger lists other presets");

constexpr Box kPlate{0, 112, 2560, 1600}; // Below the header.
constexpr float kRow = 23.0F;
constexpr std::array<float, 2> kPageEdge{31.0F, 1003.0F}; // Outer edges of the open pages,
constexpr float kSpine = 517.0F;                          // and where they meet.
constexpr Rect kPad{1036.0F, 92.0F, 224.0F, 512.0F};
constexpr float kPadFirst = 148.0F; // Middle of the pad's first line.
constexpr int kPadRows = 19;
constexpr float kPadMargin = 16.0F;
constexpr std::size_t kPadLetters = 24; // That fit across it.
constexpr Color kInk{43, 34, 25, 214};

// The saved names are UTF-8; the machine has the letters of western Europe.
[[nodiscard]] std::vector<int> cells_of(std::string_view text) {
    std::vector<int> cells;
    while (!text.empty()) {
        const auto lead = static_cast<unsigned char>(text.front());
        const std::size_t extra = lead < 0x80U ? 0U : lead < 0xE0U ? 1U : lead < 0xF0U ? 2U : 3U;
        const std::size_t length = std::min(extra + 1U, text.size());
        unsigned code = extra == 0U ? lead : lead & (0x3FU >> extra);
        for (std::size_t i = 1; i < length; ++i) code = (code << 6U) | (static_cast<unsigned char>(text[i]) & 0x3FU);
        text.remove_prefix(length);
        if (code == 32U || code == 160U) cells.push_back(-1);
        else if (code > 32U && code < 127U) cells.push_back(static_cast<int>(code) - 33);
        else if (code > 160U && code < 256U) cells.push_back(static_cast<int>(code) - 161 + 94);
        else cells.push_back('?' - 33);
    }
    return cells;
}

} // namespace

PresetsView::PresetsView(EditorModel& model, Lettering& lettering) : Screen(model, lettering) {
    if (!detail::decode_alpha(detail::art_file("typewriter.alpha"), letters_width_, letters_height_, letters_)) letters_.clear();
}

void PresetsView::fit(const Canvas& canvas) {
    if (canvas != canvas_) typed_from_ = -1;
    canvas_ = canvas;
    for (Sheet* sheet : {&plate_, &save_, &guide_}) sheet->fit(canvas);
}

// ------------------------------------------------------------------- the pad
// One line struck on a strip of artwork, then resampled like everything else.
Sprite PresetsView::type(std::string_view text, float x, float y) {
    auto cells = cells_of(text);
    if (cells.size() > kPadLetters) { // Cut short, as a typist would.
        cells.resize(kPadLetters);
        std::fill(cells.end() - 3, cells.end(), '.' - 33);
    }
    constexpr int kOver = kTypeWidth / 2;
    Pixmap line;
    line.opaque = false;
    line.width = static_cast<int>(std::ceil(static_cast<float>(cells.size()) * kTypePitch * kArtScale)) + 2 * kOver;
    line.height = kTypeHeight;
    line.rgba.assign(static_cast<std::size_t>(line.width) * static_cast<std::size_t>(line.height) * 4U, 0U);
    for (std::size_t i = 0; i < cells.size(); ++i) {
        if (cells[i] < 0 || letters_.empty()) continue;
        const int cell = cells[i] * 2 + static_cast<int>((i + text.size()) % 2U);
        const int u = cell % kTypeColumns * kTypeWidth;
        const int v = cell / kTypeColumns * kTypeHeight;
        const int left = kOver + static_cast<int>(std::lround((static_cast<float>(i) + 0.5F) * kTypePitch * kArtScale)) - kTypeWidth / 2;
        for (int row = 0; row < kTypeHeight; ++row) {
            for (int c = 0; c < kTypeWidth; ++c) {
                const unsigned cover = letters_[static_cast<std::size_t>(v + row) * static_cast<std::size_t>(letters_width_) + static_cast<std::size_t>(u + c)];
                const unsigned a = cover * kInk.a / 255U;
                std::uint8_t* px = line.rgba.data() + (static_cast<std::size_t>(row) * static_cast<std::size_t>(line.width) + static_cast<std::size_t>(left + c)) * 4U;
                if (a <= px[3]) continue; // Neighbouring slugs may overlap.
                px[0] = static_cast<std::uint8_t>(kInk.r * a / 255U);
                px[1] = static_cast<std::uint8_t>(kInk.g * a / 255U);
                px[2] = static_cast<std::uint8_t>(kInk.b * a / 255U);
                px[3] = static_cast<std::uint8_t>(a);
            }
        }
    }
    Sprite s = fit_art(line, line.box(), x * kArtScale - static_cast<float>(kOver),
                       (y + 4.4F) * kArtScale - static_cast<float>(kTypeBase), canvas_.scale);
    s.x += canvas_.x;
    s.y += canvas_.y;
    return s;
}

void PresetsView::type_pad() {
    const auto& names = model_.user_presets;
    if (typed_from_ == first_ && typed_names_ == names) return;
    typed_names_ = names;
    typed_from_ = first_;
    typed_.clear();
    for (int row = 0; row < kPadRows && first_ + row < static_cast<int>(names.size()); ++row) {
        typed_.push_back(type(names[static_cast<std::size_t>(first_ + row)], kPad.x + kPadMargin, kPadFirst + kRow * static_cast<float>(row)));
    }
}

void PresetsView::scroll(int lines) {
    const int last = std::max(0, static_cast<int>(model_.user_presets.size()) - kPadRows);
    first_ = std::clamp(first_ + lines, 0, last);
}

// ------------------------------------------------------------- the line guide
PresetsView::Place PresetsView::in_use() const noexcept {
    if (!model_.active_user.empty()) {
        const auto& names = model_.user_presets;
        const auto found = std::find(names.begin(), names.end(), model_.active_user);
        const int row = static_cast<int>(found - names.begin()) - first_;
        if (found == names.end() || row < 0 || row >= kPadRows) return {};
        return {Pad, kPadFirst + kRow * static_cast<float>(row)};
    }
    if (model_.active_preset >= kLines.size()) return {};
    const PageLine& line = kLines[model_.active_preset];
    return {line.page, line.y};
}

Sprite PresetsView::guide_sprite() {
    if (guide_at_.leaf == Nowhere) return {};
    const auto leaf = static_cast<std::size_t>(guide_at_.leaf);
    Sprite s = guide_.get(leaf, kGuides[leaf]);
    s.y += static_cast<int>(std::lround(guide_at_.y * canvas_.scale));
    return s;
}

Box PresetsView::guide_box() {
    if (guide_at_.leaf == Nowhere) return {};
    Box b = guide_.get(static_cast<std::size_t>(guide_at_.leaf), kGuides[static_cast<std::size_t>(guide_at_.leaf)]).box();
    const int down = static_cast<int>(std::lround(guide_at_.y * canvas_.scale));
    b.y0 += down;
    b.y1 += down;
    return b;
}

// ---------------------------------------------------------------- composition
void PresetsView::paint(SoftwareSurface& surface, Box clip) {
    clip = clip.clipped(whole(surface));
    if (clip.empty()) return;
    draw_sprite(surface, plate_.get(0, {kPlate, 1}, 0, kPlate), clip);
    const int key = static_cast<int>(std::lround(key_ * static_cast<float>(kSave.frames - 1)));
    draw_sprite(surface, save_.get(static_cast<std::size_t>(key), kSave, key, kSave.region), clip);
    for (const Sprite& line : typed_) draw_sprite(surface, line, clip);
    if (guide_shown_ > 0.0F && !guide_box().clipped(clip).empty()) draw_sprite(surface, guide_sprite(), clip, guide_shown_);
}

void PresetsView::render(SoftwareSurface& surface, const Canvas& canvas, bool settle) {
    fit(canvas);
    if (settle) {
        key_ = on_key_ ? 1.0F : 0.0F;
        seen_users_ = model_.user_presets.size();
        seen_active_ = model_.active_user;
        scroll(0);
        guide_at_ = in_use();
        guide_shown_ = guide_at_.leaf == Nowhere ? 0.0F : 1.0F;
    }
    type_pad();
    paint(surface, canvas.box({0.0F, kHeaderHeight, static_cast<float>(kCanvasWidth), static_cast<float>(kCanvasHeight) - kHeaderHeight}));
}

Box PresetsView::animate(SoftwareSurface& surface, const Canvas& canvas, double elapsed) {
    fit(canvas);
    const auto seconds = static_cast<float>(elapsed);
    std::array<Box, 3> dirty{};
    const auto logical = [&](const Box& b) {
        return canvas.box({static_cast<float>(b.x0) / kArtScale, static_cast<float>(b.y0) / kArtScale,
                           static_cast<float>(b.width()) / kArtScale, static_cast<float>(b.height()) / kArtScale});
    };
    const float key = key_;
    const float to = on_key_ ? 1.0F : 0.0F;
    key_ = std::fabs(to - key_) <= 14.0F * seconds ? to : key_ + std::copysign(14.0F * seconds, to - key_);
    if (key != key_) dirty[0] = logical(kSave.region);

    // A new name, or one chosen elsewhere, brings its line into view.
    if (model_.user_presets.size() != seen_users_ || model_.active_user != seen_active_) {
        seen_users_ = model_.user_presets.size();
        seen_active_ = model_.active_user;
        const auto& names = model_.user_presets;
        if (const auto found = std::find(names.begin(), names.end(), model_.active_user); found != names.end()) {
            const int row = static_cast<int>(found - names.begin());
            first_ = std::clamp(first_, row - kPadRows + 1, row);
        }
        scroll(0);
    }
    if (typed_from_ != first_ || typed_names_ != model_.user_presets) {
        type_pad();
        dirty[1] = canvas.box(kPad);
    }

    // The guide slides down its page; to another page it is lifted and laid.
    const Place goal = in_use();
    const Box before = guide_box();
    const Place at = guide_at_;
    const float shown = guide_shown_;
    if (goal.leaf != guide_at_.leaf) {
        guide_shown_ = std::max(0.0F, guide_shown_ - 9.0F * seconds);
        if (guide_shown_ == 0.0F) guide_at_ = goal;
    } else if (goal.leaf != Nowhere) {
        guide_shown_ = std::min(1.0F, guide_shown_ + 9.0F * seconds);
        guide_at_.y += (goal.y - guide_at_.y) * (1.0F - std::exp(-seconds * 17.0F));
        if (std::fabs(goal.y - guide_at_.y) < 0.2F) guide_at_.y = goal.y;
    }
    if (at.leaf != guide_at_.leaf || at.y != guide_at_.y || shown != guide_shown_) dirty[2] = before.joined(guide_box());

    Box all;
    for (std::size_t i = 0; i < dirty.size(); ++i) {
        for (std::size_t k = i + 1; k < dirty.size(); ++k) { // Overlapping patches are painted once.
            if (dirty[i].clipped(dirty[k]).empty()) continue;
            dirty[k] = dirty[k].joined(dirty[i]);
            dirty[i] = {};
            break;
        }
        paint(surface, dirty[i]);
        all = all.joined(dirty[i].clipped(whole(surface)));
    }
    return all;
}

// -------------------------------------------------------------------- playing
void PresetsView::pointer_down(float x, float y) {
    const auto inside = [&](const Rect& r) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; };
    const Rect key{static_cast<float>(kSave.region.x0) / kArtScale + 8.0F, static_cast<float>(kSave.region.y0) / kArtScale + 8.0F,
                   static_cast<float>(kSave.region.width()) / kArtScale - 16.0F, static_cast<float>(kSave.region.height()) / kArtScale - 16.0F};
    if (inside(key)) {
        pressing_ = on_key_ = true;
        return;
    }
    if (inside(kPad)) {
        const int row = static_cast<int>(std::floor((y - kPadFirst) / kRow + 0.5F));
        if (row >= 0 && row < kPadRows && first_ + row < static_cast<int>(model_.user_presets.size())) {
            model_.load_user(static_cast<std::size_t>(first_ + row));
        }
        return;
    }
    if (x < kPageEdge[0] || x >= kPageEdge[1]) return;
    const int page = x < kSpine ? 0 : 1;
    for (std::size_t i = 0; i < kLines.size(); ++i) {
        if (kLines[i].page == page && std::fabs(y - kLines[i].y) < kRow * 0.5F) {
            model_.load_factory(i);
            return;
        }
    }
}

void PresetsView::pointer_move(float x, float y) {
    if (!pressing_) return;
    on_key_ = x * kArtScale >= static_cast<float>(kSave.region.x0) && x * kArtScale < static_cast<float>(kSave.region.x1) &&
              y * kArtScale >= static_cast<float>(kSave.region.y0) && y * kArtScale < static_cast<float>(kSave.region.y1);
}

void PresetsView::pointer_up() {
    if (pressing_ && on_key_) model_.save_user(); // Slide off the key to think better of it.
    pressing_ = on_key_ = false;
}

void PresetsView::wheel(float x, float, float notches) {
    if (x >= kPad.x && notches != 0.0F) scroll(notches > 0.0F ? -2 : 2);
}

} // namespace hammond::ui
