#include "hammond/ui/SoftwareSurface.h"
#include "FontData.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <vector>

namespace hammond::ui {
namespace {

struct DecodedFont {
    int width{0};
    int height{0};
    std::vector<std::uint8_t> alpha{};
    bool ready{false};
};

DecodedFont& cached_font(FontFace face) {
    static DecodedFont sans{};
    static DecodedFont serif{};
    DecodedFont& target = (face == FontFace::Sans) ? sans : serif;
    if (!target.ready) {
        const auto& atlas = (face == FontFace::Sans)
            ? hammond::standalone::font_data::kSans
            : hammond::standalone::font_data::kSerif;
        target.width = static_cast<int>(atlas.width);
        target.height = static_cast<int>(atlas.height);
        target.alpha.resize(static_cast<std::size_t>(target.width) *
                            static_cast<std::size_t>(target.height));
        (void)hammond::standalone::font_data::decode_alpha(atlas, target.alpha);
        target.ready = true;
    }
    return target;
}

} // namespace

void SoftwareSurface::resize(int width, int height) {
    width_ = std::clamp(width, 1, 8192);
    height_ = std::clamp(height, 1, 8192);
    pixels_.assign(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_) * 4U, 0U);
}

void SoftwareSurface::copy_bgra(std::vector<std::uint8_t>& out_bgra) const {
    const std::size_t count = static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_);
    out_bgra.resize(count * 4U);
    for (std::size_t i = 0; i < count; ++i) {
        out_bgra[i * 4 + 0] = pixels_[i * 4 + 2]; // B
        out_bgra[i * 4 + 1] = pixels_[i * 4 + 1]; // G
        out_bgra[i * 4 + 2] = pixels_[i * 4 + 0]; // R
        out_bgra[i * 4 + 3] = pixels_[i * 4 + 3]; // A
    }
}

void SoftwareSurface::blend_pixel(int x, int y, Color c) noexcept {
    if (x < 0 || y < 0 || x >= width_ || y >= height_ || c.a == 0) return;
    const std::size_t idx =
        (static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)) * 4U;
    if (c.a == 255) {
        pixels_[idx + 0] = c.r;
        pixels_[idx + 1] = c.g;
        pixels_[idx + 2] = c.b;
        pixels_[idx + 3] = 255;
        return;
    }
    const std::uint32_t a = c.a;
    const std::uint32_t inv = 255U - a;
    pixels_[idx + 0] = static_cast<std::uint8_t>((c.r * a + pixels_[idx + 0] * inv + 127U) / 255U);
    pixels_[idx + 1] = static_cast<std::uint8_t>((c.g * a + pixels_[idx + 1] * inv + 127U) / 255U);
    pixels_[idx + 2] = static_cast<std::uint8_t>((c.b * a + pixels_[idx + 2] * inv + 127U) / 255U);
    pixels_[idx + 3] = 255;
}

void SoftwareSurface::clear(Color c) noexcept {
    const std::size_t count = static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_);
    for (std::size_t i = 0; i < count; ++i) {
        pixels_[i * 4 + 0] = c.r;
        pixels_[i * 4 + 1] = c.g;
        pixels_[i * 4 + 2] = c.b;
        pixels_[i * 4 + 3] = 255;
    }
}

void SoftwareSurface::fill_rect(Rect r, Color c) noexcept {
    if (r.w <= 0.0F || r.h <= 0.0F || c.a == 0) return;
    const int x0 = std::clamp(static_cast<int>(std::floor(r.x)), 0, width_);
    const int y0 = std::clamp(static_cast<int>(std::floor(r.y)), 0, height_);
    const int x1 = std::clamp(static_cast<int>(std::ceil(r.x + r.w)), 0, width_);
    const int y1 = std::clamp(static_cast<int>(std::ceil(r.y + r.h)), 0, height_);
    for (int y = y0; y < y1; ++y) {
        if (c.a == 255) {
            std::uint8_t* row = pixels_.data() +
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x0)) * 4U;
            for (int x = x0; x < x1; ++x) {
                row[0] = c.r;
                row[1] = c.g;
                row[2] = c.b;
                row[3] = 255;
                row += 4;
            }
        } else {
            for (int x = x0; x < x1; ++x) {
                blend_pixel(x, y, c);
            }
        }
    }
}

void SoftwareSurface::outline_rect(Rect r, Color c, float thickness) noexcept {
    const float t = std::max(1.0F, thickness);
    fill_rect({r.x, r.y, r.w, t}, c);
    fill_rect({r.x, r.y + r.h - t, r.w, t}, c);
    fill_rect({r.x, r.y, t, r.h}, c);
    fill_rect({r.x + r.w - t, r.y, t, r.h}, c);
}

void SoftwareSurface::fill_rounded_rect(Rect r, float radius, Color c) noexcept {
    if (r.w <= 0.0F || r.h <= 0.0F || c.a == 0) return;
    const float rad = std::clamp(radius, 0.0F, std::min(r.w, r.h) * 0.5F);
    const int y0 = std::clamp(static_cast<int>(std::floor(r.y)), 0, height_);
    const int y1 = std::clamp(static_cast<int>(std::ceil(r.y + r.h)), 0, height_);
    for (int y = y0; y < y1; ++y) {
        const float py = static_cast<float>(y) + 0.5F;
        const float edge = std::min(py - r.y, (r.y + r.h) - py);
        float inset = 0.0F;
        if (edge < rad) {
            const float d = rad - edge;
            inset = rad - std::sqrt(std::max(0.0F, rad * rad - d * d));
        }
        const int x0 = std::clamp(static_cast<int>(std::ceil(r.x + inset - 0.5F)), 0, width_);
        const int x1 = std::clamp(static_cast<int>(std::ceil(r.x + r.w - inset - 0.5F)), 0, width_);
        for (int x = x0; x < x1; ++x) {
            blend_pixel(x, y, c);
        }
    }
}

void SoftwareSurface::outline_rounded_rect(Rect r, float radius, Color c, float thickness) noexcept {
    if (r.w <= 0.0F || r.h <= 0.0F || c.a == 0) return;
    const float t = std::max(1.0F, thickness);
    const float rad = std::clamp(radius, 0.0F, std::min(r.w, r.h) * 0.5F);
    const int y0 = std::clamp(static_cast<int>(std::floor(r.y)), 0, height_);
    const int y1 = std::clamp(static_cast<int>(std::ceil(r.y + r.h)), 0, height_);
    const float cx_l = r.x + rad;
    const float cx_r = r.x + r.w - rad;
    const float cy_t = r.y + rad;
    const float cy_b = r.y + r.h - rad;
    const int x0 = std::clamp(static_cast<int>(std::floor(r.x)), 0, width_);
    const int x1 = std::clamp(static_cast<int>(std::ceil(r.x + r.w)), 0, width_);
    for (int y = y0; y < y1; ++y) {
        const float py = static_cast<float>(y) + 0.5F;
        for (int x = x0; x < x1; ++x) {
            const float px = static_cast<float>(x) + 0.5F;
            const float qx = std::clamp(px, cx_l, cx_r);
            const float qy = std::clamp(py, cy_t, cy_b);
            const float dist = std::hypot(px - qx, py - qy);
            if (dist <= rad && dist >= rad - t) {
                blend_pixel(x, y, c);
            }
        }
    }
}

void SoftwareSurface::gradient_v(Rect r, Color top, Color bottom) noexcept {
    if (r.w <= 0.0F || r.h <= 0.0F) return;
    const int x0 = std::clamp(static_cast<int>(std::floor(r.x)), 0, width_);
    const int x1 = std::clamp(static_cast<int>(std::ceil(r.x + r.w)), 0, width_);
    const int y0 = std::clamp(static_cast<int>(std::floor(r.y)), 0, height_);
    const int y1 = std::clamp(static_cast<int>(std::ceil(r.y + r.h)), 0, height_);
    for (int y = y0; y < y1; ++y) {
        const float t = r.h <= 1.0F ? 0.0F : std::clamp((static_cast<float>(y) + 0.5F - r.y) / r.h, 0.0F, 1.0F);
        const auto mix = [t](std::uint8_t a, std::uint8_t b) {
            return static_cast<std::uint8_t>(std::clamp(
                std::round(static_cast<float>(a) + (static_cast<float>(b) - static_cast<float>(a)) * t),
                0.0F, 255.0F));
        };
        const Color row_c{mix(top.r, bottom.r), mix(top.g, bottom.g), mix(top.b, bottom.b), mix(top.a, bottom.a)};
        for (int x = x0; x < x1; ++x) {
            blend_pixel(x, y, row_c);
        }
    }
}

void SoftwareSurface::line(float x0, float y0, float x1, float y1, Color c, float thickness) noexcept {
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float len = std::hypot(dx, dy);
    if (len < 0.001F) {
        fill_circle(x0, y0, thickness * 0.5F, c);
        return;
    }
    const int steps = std::max(1, static_cast<int>(std::ceil(len * 1.5F)));
    const float r = std::max(0.5F, thickness * 0.5F);
    for (int i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        const float px = x0 + dx * t;
        const float py = y0 + dy * t;
        if (thickness <= 1.1F) {
            blend_pixel(static_cast<int>(std::round(px)), static_cast<int>(std::round(py)), c);
        } else {
            fill_circle(px, py, r, c);
        }
    }
}

void SoftwareSurface::fill_circle(float cx, float cy, float radius, Color c) noexcept {
    if (radius <= 0.0F || c.a == 0) return;
    const int x0 = std::clamp(static_cast<int>(std::floor(cx - radius - 1.0F)), 0, width_);
    const int x1 = std::clamp(static_cast<int>(std::ceil(cx + radius + 1.0F)), 0, width_);
    const int y0 = std::clamp(static_cast<int>(std::floor(cy - radius - 1.0F)), 0, height_);
    const int y1 = std::clamp(static_cast<int>(std::ceil(cy + radius + 1.0F)), 0, height_);
    for (int y = y0; y < y1; ++y) {
        const float dy = (static_cast<float>(y) + 0.5F) - cy;
        for (int x = x0; x < x1; ++x) {
            const float dx = (static_cast<float>(x) + 0.5F) - cx;
            const float dist = std::hypot(dx, dy);
            if (dist <= radius - 0.5F) {
                blend_pixel(x, y, c);
            } else if (dist < radius + 0.5F) {
                const float cov = radius + 0.5F - dist;
                Color aa = c;
                aa.a = static_cast<std::uint8_t>(std::round(static_cast<float>(c.a) * cov));
                blend_pixel(x, y, aa);
            }
        }
    }
}

void SoftwareSurface::outline_circle(float cx, float cy, float radius, Color c, float thickness) noexcept {
    if (radius <= 0.0F || c.a == 0) return;
    const float half = std::max(0.5F, thickness * 0.5F);
    const int x0 = std::clamp(static_cast<int>(std::floor(cx - radius - half - 1.0F)), 0, width_);
    const int x1 = std::clamp(static_cast<int>(std::ceil(cx + radius + half + 1.0F)), 0, width_);
    const int y0 = std::clamp(static_cast<int>(std::floor(cy - radius - half - 1.0F)), 0, height_);
    const int y1 = std::clamp(static_cast<int>(std::ceil(cy + radius + half + 1.0F)), 0, height_);
    for (int y = y0; y < y1; ++y) {
        const float dy = (static_cast<float>(y) + 0.5F) - cy;
        for (int x = x0; x < x1; ++x) {
            const float dx = (static_cast<float>(x) + 0.5F) - cx;
            const float d = std::fabs(std::hypot(dx, dy) - radius);
            if (d <= half) {
                blend_pixel(x, y, c);
            } else if (d < half + 1.0F) {
                Color aa = c;
                aa.a = static_cast<std::uint8_t>(std::round(static_cast<float>(c.a) * (half + 1.0F - d)));
                blend_pixel(x, y, aa);
            }
        }
    }
}

void SoftwareSurface::arc(float cx, float cy, float radius, float start_rad, float end_rad,
                          Color c, float thickness) noexcept {
    const int segments = std::max(8, static_cast<int>(std::ceil(std::fabs(end_rad - start_rad) * radius * 0.4F)));
    float px = cx + std::cos(start_rad) * radius;
    float py = cy + std::sin(start_rad) * radius;
    for (int i = 1; i <= segments; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(segments);
        const float ang = start_rad + (end_rad - start_rad) * t;
        const float nx = cx + std::cos(ang) * radius;
        const float ny = cy + std::sin(ang) * radius;
        line(px, py, nx, ny, c, thickness);
        px = nx;
        py = ny;
    }
}

void SoftwareSurface::ensure_fonts_decoded() const {
    (void)cached_font(FontFace::Sans);
    (void)cached_font(FontFace::Serif);
}

float SoftwareSurface::text_width(std::string_view text, float size, FontFace face) const noexcept {
    const auto& atlas = (face == FontFace::Sans)
        ? hammond::standalone::font_data::kSans
        : hammond::standalone::font_data::kSerif;
    const float scale = size / static_cast<float>(atlas.pixel_height);
    float w = 0.0F;
    float max_w = 0.0F;
    for (const char ch : text) {
        if (ch == '\n') {
            max_w = std::max(max_w, w);
            w = 0.0F;
        } else {
            const auto& g = hammond::standalone::font_data::glyph(atlas, static_cast<unsigned char>(ch));
            w += static_cast<float>(g.advance_64) * scale / 64.0F;
        }
    }
    return std::max(max_w, w);
}

void SoftwareSurface::draw_text(std::string_view text, float x, float top, float size,
                                Color c, FontFace face) noexcept {
    if (size <= 0.0F || text.empty() || c.a == 0) return;
    ensure_fonts_decoded();
    const auto& atlas = (face == FontFace::Sans)
        ? hammond::standalone::font_data::kSans
        : hammond::standalone::font_data::kSerif;
    const auto& decoded = cached_font(face);
    const float scale = size / static_cast<float>(atlas.pixel_height);
    const float origin_x = x;
    float baseline = top + static_cast<float>(atlas.ascent) * scale;

    for (const char ch : text) {
        if (ch == '\n') {
            x = origin_x;
            baseline += size * 1.3F;
            continue;
        }
        const auto& g = hammond::standalone::font_data::glyph(atlas, static_cast<unsigned char>(ch));
        if (g.width > 0 && g.height > 0) {
            const float dst_x = x + static_cast<float>(g.bearing_x) * scale;
            const float dst_y = baseline + static_cast<float>(g.bearing_y) * scale;
            const float dst_w = static_cast<float>(g.width) * scale;
            const float dst_h = static_cast<float>(g.height) * scale;
            const int ix0 = std::clamp(static_cast<int>(std::floor(dst_x)), 0, width_);
            const int iy0 = std::clamp(static_cast<int>(std::floor(dst_y)), 0, height_);
            const int ix1 = std::clamp(static_cast<int>(std::ceil(dst_x + dst_w)), 0, width_);
            const int iy1 = std::clamp(static_cast<int>(std::ceil(dst_y + dst_h)), 0, height_);
            for (int py = iy0; py < iy1; ++py) {
                const float sy = (static_cast<float>(py) + 0.5F - dst_y) / scale;
                const int gy = std::clamp(static_cast<int>(std::floor(sy)), 0, static_cast<int>(g.height) - 1);
                for (int px = ix0; px < ix1; ++px) {
                    const float sx = (static_cast<float>(px) + 0.5F - dst_x) / scale;
                    const int gx = std::clamp(static_cast<int>(std::floor(sx)), 0, static_cast<int>(g.width) - 1);
                    const int ax = static_cast<int>(g.x) + gx;
                    const int ay = static_cast<int>(g.y) + gy;
                    const std::uint8_t ga = decoded.alpha[
                        static_cast<std::size_t>(ay) * static_cast<std::size_t>(decoded.width) +
                        static_cast<std::size_t>(ax)];
                    if (ga > 0) {
                        Color pc = c;
                        pc.a = static_cast<std::uint8_t>((static_cast<std::uint32_t>(c.a) * ga + 127U) / 255U);
                        blend_pixel(px, py, pc);
                    }
                }
            }
        }
        x += static_cast<float>(g.advance_64) * scale / 64.0F;
    }
}

void SoftwareSurface::draw_text_centered(std::string_view text, Rect bounds, float size,
                                         Color c, FontFace face) noexcept {
    if (bounds.w <= 0.0F || bounds.h <= 0.0F) return;
    float s = std::min(size, bounds.h * 0.80F);
    const float w = text_width(text, s, face);
    if (w > bounds.w - 6.0F && w > 0.0F) {
        s *= std::max(0.2F, (bounds.w - 6.0F) / w);
    }
    const float tw = text_width(text, s, face);
    draw_text(text, bounds.x + (bounds.w - tw) * 0.5F,
              bounds.y + (bounds.h - s * 1.15F) * 0.5F, s, c, face);
}

bool SoftwareSurface::save_bmp(const std::string& path, std::string& error) const {
    if (width_ <= 0 || height_ <= 0) {
        error = "Empty surface";
        return false;
    }
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        error = "Unable to open BMP for writing: " + path;
        return false;
    }
    const std::uint32_t row_bytes = static_cast<std::uint32_t>(width_) * 3U;
    const std::uint32_t pad = (4U - (row_bytes & 3U)) & 3U;
    const std::uint32_t stride = row_bytes + pad;
    const std::uint32_t img_size = stride * static_cast<std::uint32_t>(height_);
    const std::uint32_t file_size = 54U + img_size;

    auto write_u16 = [&](std::uint16_t v) {
        const char b[2]{static_cast<char>(v & 0xFFU), static_cast<char>((v >> 8U) & 0xFFU)};
        out.write(b, 2);
    };
    auto write_u32 = [&](std::uint32_t v) {
        const char b[4]{static_cast<char>(v & 0xFFU), static_cast<char>((v >> 8U) & 0xFFU),
                        static_cast<char>((v >> 16U) & 0xFFU), static_cast<char>((v >> 24U) & 0xFFU)};
        out.write(b, 4);
    };

    out.write("BM", 2);
    write_u32(file_size);
    write_u16(0);
    write_u16(0);
    write_u32(54U);
    write_u32(40U);
    write_u32(static_cast<std::uint32_t>(width_));
    write_u32(static_cast<std::uint32_t>(height_));
    write_u16(1U);
    write_u16(24U);
    write_u32(0U);
    write_u32(img_size);
    write_u32(2835U);
    write_u32(2835U);
    write_u32(0U);
    write_u32(0U);

    std::vector<std::uint8_t> row(stride, 0U);
    for (int y = height_ - 1; y >= 0; --y) {
        for (int x = 0; x < width_; ++x) {
            const std::size_t idx =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)) * 4U;
            row[static_cast<std::size_t>(x) * 3U + 0U] = pixels_[idx + 2U];
            row[static_cast<std::size_t>(x) * 3U + 1U] = pixels_[idx + 1U];
            row[static_cast<std::size_t>(x) * 3U + 2U] = pixels_[idx + 0U];
        }
        out.write(reinterpret_cast<const char*>(row.data()), static_cast<std::streamsize>(stride));
    }
    if (!out) {
        error = "BMP write failed";
        return false;
    }
    error.clear();
    return true;
}

} // namespace hammond::ui
