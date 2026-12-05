#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hammond::ui {

struct Color {
    std::uint8_t r{0};
    std::uint8_t g{0};
    std::uint8_t b{0};
    std::uint8_t a{255};
};

struct Rect {
    float x{0.0F};
    float y{0.0F};
    float w{0.0F};
    float h{0.0F};

    [[nodiscard]] constexpr bool contains(float px, float py) const noexcept {
        return w > 0.0F && h > 0.0F && px >= x && py >= y && px < x + w && py < y + h;
    }
};

enum class FontFace : std::uint8_t { Sans = 0, Serif = 1 };

// Pure C++20, zero-dependency RGBA8888 software framebuffer for cross-platform
// VST3 IPlugView (Win32/Cocoa/X11) and headless UI visual verification.
class SoftwareSurface {
public:
    SoftwareSurface() = default;
    void resize(int width, int height);

    [[nodiscard]] int width() const noexcept { return width_; }
    [[nodiscard]] int height() const noexcept { return height_; }
    [[nodiscard]] const std::uint8_t* rgba_data() const noexcept { return pixels_.data(); }
    [[nodiscard]] std::uint8_t* rgba_data() noexcept { return pixels_.data(); }

    // Convert RGBA8888 to BGRA8888 (for Win32 DIB / X11 ZPixmap) into caller buffer.
    void copy_bgra(std::vector<std::uint8_t>& out_bgra) const;

    void clear(Color c) noexcept;
    void fill_rect(Rect r, Color c) noexcept;
    void outline_rect(Rect r, Color c, float thickness = 1.0F) noexcept;
    void fill_rounded_rect(Rect r, float radius, Color c) noexcept;
    void outline_rounded_rect(Rect r, float radius, Color c, float thickness = 1.0F) noexcept;
    void gradient_v(Rect r, Color top, Color bottom) noexcept;
    void line(float x0, float y0, float x1, float y1, Color c, float thickness = 1.0F) noexcept;
    void fill_circle(float cx, float cy, float radius, Color c) noexcept;
    void outline_circle(float cx, float cy, float radius, Color c, float thickness = 1.5F) noexcept;
    void arc(float cx, float cy, float radius, float start_rad, float end_rad,
             Color c, float thickness = 2.5F) noexcept;

    [[nodiscard]] float text_width(std::string_view text, float size,
                                   FontFace face = FontFace::Sans) const noexcept;
    void draw_text(std::string_view text, float x, float top, float size,
                   Color c, FontFace face = FontFace::Sans) noexcept;
    void draw_text_centered(std::string_view text, Rect bounds, float size,
                            Color c, FontFace face = FontFace::Sans) noexcept;

    [[nodiscard]] bool save_bmp(const std::string& path, std::string& error) const;

private:
    void ensure_fonts_decoded() const;
    void blend_pixel(int x, int y, Color c) noexcept;

    int width_{0};
    int height_{0};
    std::vector<std::uint8_t> pixels_{};
};

} // namespace hammond::ui
