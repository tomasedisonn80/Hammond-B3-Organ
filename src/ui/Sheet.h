#pragma once

#include "Jpeg.h"
#include "hammond/ui/Art.h"
#include "hammond/ui/Screen.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hammond::ui {

// Frames of one opaque region stacked on a sheet, as tools/ui3d/passes.py packs them.
struct Layer {
    Box region{}; // On the 2560 x 1600 artwork.
    int frames{0};
};

// One trimmed part in one pose: where it is on its sheet and where it goes.
struct Cut {
    std::int16_t u{0};
    std::int16_t v{0};
    std::int16_t w{0};
    std::int16_t h{0};
    std::int16_t x{0};
    std::int16_t y{0};
};

// Cuts of one piece of artwork, each resampled for the window on first use.
class Sheet {
public:
    explicit Sheet(std::string_view name) : name_(name) {}

    // Forgets the resampled cuts when the window changes size.
    void fit(const Canvas& canvas) {
        if (canvas == canvas_) return;
        canvas_ = canvas;
        sprites_.clear();
    }
    // Reads the artwork now rather than at the first cut. Sheets may do so on several threads at once.
    void load() {
        if (!art_) art_ = load_art(name_);
    }
    // Lets go of the artwork and keeps the cuts made from it. It is read again for the next new cut.
    void rest() noexcept { art_.reset(); }
    [[nodiscard]] const Sprite& get(std::size_t slot, const Cut& c) {
        return fetch(slot, {c.u, c.v, c.u + c.w, c.v + c.h}, c.x, c.y);
    }
    // `box`, on the artwork, out of one frame of an opaque layer. When the file's rows
    // can be read apart, only this frame is.
    [[nodiscard]] const Sprite& get(std::size_t slot, const Layer& layer, int frame, const Box& box) {
        const int top = frame * layer.region.height() - layer.region.y0;
        if (const bool made = slot < sprites_.size() && sprites_[slot]; !made && !art_) {
            if (!file_) (void)file_.emplace().open(detail::art_file(std::string(name_) + ".jpg"));
            if (file_->any_row()) return strip(slot, {box.x0 - layer.region.x0, box.y0 + top, box.x1 - layer.region.x0, box.y1 + top}, box.x0, box.y0);
        }
        return fetch(slot, {box.x0 - layer.region.x0, box.y0 + top, box.x1 - layer.region.x0, box.y1 + top}, box.x0, box.y0);
    }
    // The same for artwork kept at half size; `x`, `y` stay full-size positions.
    [[nodiscard]] const Sprite& get_half(std::size_t slot, const Box& cut, int x, int y) {
        return fetch(slot, cut, x, y, 2.0F);
    }

private:
    // Reads just the rows of `cut`.
    [[nodiscard]] const Sprite& strip(std::size_t slot, Box cut, int x, int y) {
        if (sprites_.size() <= slot) sprites_.resize(slot + 1U);
        Sprite& sprite = sprites_[slot].emplace();
        Pixmap rows;
        rows.width = file_->width();
        rows.height = cut.height();
        rows.rgba.resize(static_cast<std::size_t>(rows.width) * static_cast<std::size_t>(std::max(0, rows.height)) * 4U);
        if (cut.y1 > file_->height() || !file_->read(cut.y0, cut.y1, rows.rgba.data())) return sprite;
        sprite = fit_art(rows, {cut.x0, 0, cut.x1, rows.height}, static_cast<float>(x), static_cast<float>(y), canvas_.scale);
        sprite.x += canvas_.x;
        sprite.y += canvas_.y;
        return sprite;
    }
    [[nodiscard]] const Sprite& fetch(std::size_t slot, Box cut, int x, int y, float shrink = 1.0F) {
        if (sprites_.size() <= slot) sprites_.resize(slot + 1U);
        auto& sprite = sprites_[slot];
        if (!sprite) {
            load();
            sprite = art_ ? fit_art(*art_, cut, static_cast<float>(x) / shrink, static_cast<float>(y) / shrink,
                                     canvas_.scale * shrink)
                           : Sprite{};
            sprite->x += canvas_.x;
            sprite->y += canvas_.y;
        }
        return *sprite;
    }

    std::string_view name_;
    Canvas canvas_{0.0F, 0, 0};
    std::shared_ptr<const Pixmap> art_{};
    std::optional<detail::Jpeg> file_{};
    std::vector<std::optional<Sprite>> sprites_{};
};

} // namespace hammond::ui
