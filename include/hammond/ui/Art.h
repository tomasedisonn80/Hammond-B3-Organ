#pragma once

#include "hammond/ui/SoftwareSurface.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace hammond::ui {

// Ray-traced artwork. tools/ui3d renders it, assets/ui/art stores it, and the
// build embeds every file there in the library. <name>.jpg holds the colour and
// an optional <name>.alpha the coverage.

// Artwork is rendered at two pixels per logical pixel of the 1280 x 800 canvas.
inline constexpr int kCanvasWidth = 1280;
inline constexpr int kCanvasHeight = 800;
inline constexpr float kHeaderHeight = 56.0F;
inline constexpr float kArtScale = 2.0F;

// Half-open pixel box.
struct Box {
    int x0{0};
    int y0{0};
    int x1{0};
    int y1{0};

    [[nodiscard]] constexpr int width() const noexcept { return x1 - x0; }
    [[nodiscard]] constexpr int height() const noexcept { return y1 - y0; }
    [[nodiscard]] constexpr bool empty() const noexcept { return x1 <= x0 || y1 <= y0; }
    [[nodiscard]] constexpr Box clipped(const Box& o) const noexcept {
        return {std::max(x0, o.x0), std::max(y0, o.y0), std::min(x1, o.x1), std::min(y1, o.y1)};
    }
    [[nodiscard]] constexpr Box joined(const Box& o) const noexcept {
        if (empty()) return o;
        if (o.empty()) return *this;
        return {std::min(x0, o.x0), std::min(y0, o.y0), std::max(x1, o.x1), std::max(y1, o.y1)};
    }
    [[nodiscard]] Rect rect() const noexcept {
        if (empty()) return {};
        return {static_cast<float>(x0), static_cast<float>(y0),
                static_cast<float>(width()), static_cast<float>(height())};
    }
};

[[nodiscard]] inline Box whole(const SoftwareSurface& s) noexcept { return {0, 0, s.width(), s.height()}; }

// RGBA8 pixels; colour is premultiplied by alpha.
struct Pixmap {
    int width{0};
    int height{0};
    bool opaque{true};
    std::vector<std::uint8_t> rgba{};

    [[nodiscard]] const std::uint8_t* at(int x, int y) const noexcept {
        return rgba.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                              static_cast<std::size_t>(x)) * 4U;
    }
    [[nodiscard]] Box box() const noexcept { return {0, 0, width, height}; }
};

// Decoded artwork, shared by all open editors and released with the last user.
// Null when there is no such file.
[[nodiscard]] std::shared_ptr<const Pixmap> load_art(std::string_view name);

// A cut of some artwork resampled for one window size, and where it goes.
struct Sprite {
    int x{0};
    int y{0};
    Pixmap image{};

    [[nodiscard]] Box box() const noexcept { return {x, y, x + image.width, y + image.height}; }
    [[nodiscard]] bool empty() const noexcept { return image.rgba.empty(); }
};

// Area-averages `cut` of `art` whose top left belongs at (art_x, art_y) on the
// 2560 x 1600 art canvas. `scale` is surface pixels per logical pixel.
[[nodiscard]] Sprite fit_art(const Pixmap& art, Box cut, float art_x, float art_y, float scale);

// Composites onto the surface inside `clip`, faded by `opacity` 0..1.
void draw_sprite(SoftwareSurface& surface, const Sprite& sprite, Box clip, float opacity = 1.0F) noexcept;

// Multiplies the surface by the sprite's colour: a shadow falling on what is there.
void shade_sprite(SoftwareSurface& surface, const Sprite& sprite, Box clip, float opacity = 1.0F) noexcept;

namespace detail {
// Embedded file by name with its extension; empty when absent.
[[nodiscard]] std::span<const std::uint8_t> art_file(std::string_view file) noexcept;
// Baseline 4:4:4 or greyscale JPEG to opaque RGBA. False leaves `out` empty.
[[nodiscard]] bool decode_jpeg(std::span<const std::uint8_t> file, Pixmap& out);
// Coverage mask written by tools/ui3d/artfile.py.
[[nodiscard]] bool decode_alpha(std::span<const std::uint8_t> file, int& width, int& height,
                                std::vector<std::uint8_t>& out);
} // namespace detail

} // namespace hammond::ui
