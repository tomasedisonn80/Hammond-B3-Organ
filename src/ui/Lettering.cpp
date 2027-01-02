#include "hammond/ui/Lettering.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace hammond::ui {
namespace {

struct Glyph {
    std::uint8_t cut;
    std::uint16_t code;
    std::int16_t x, y, w, h, left, top;
    float advance;
};

constexpr std::array kGlyphs = std::to_array<Glyph>({
#include "LetteringMetrics.inc"
});
constexpr float kAtlasCap = 72.0F;
constexpr std::size_t kGlyphsPerCut = kGlyphs.size() / 3U;
constexpr float kPhases = 4.0F; // Quarter-pixel placement keeps the spacing even.

[[nodiscard]] char32_t next_code(std::string_view& text) noexcept {
    const auto lead = static_cast<unsigned char>(text.front());
    const std::size_t extra = lead < 0x80U ? 0U : lead < 0xE0U ? 1U : lead < 0xF0U ? 2U : 3U;
    char32_t code = extra == 0U ? lead : lead & (0x3FU >> extra);
    const std::size_t length = std::min(extra + 1U, text.size());
    for (std::size_t i = 1; i < length; ++i) code = (code << 6U) | (static_cast<unsigned char>(text[i]) & 0x3FU);
    text.remove_prefix(length);
    return code;
}

[[nodiscard]] std::size_t glyph_index(Lettering::Cut cut, char32_t code) noexcept {
    const std::size_t base = static_cast<std::size_t>(cut) * kGlyphsPerCut;
    if (code >= 32U && code < 127U) return base + code - 32U;
    for (std::size_t i = base + 95U; i < base + kGlyphsPerCut; ++i) {
        if (kGlyphs[i].code == code) return i;
    }
    return base + static_cast<std::size_t>('?' - 32);
}

} // namespace

Lettering::Lettering() {
    if (!detail::decode_alpha(detail::art_file("lettering.alpha"), atlas_width_, atlas_height_, atlas_)) {
        atlas_width_ = atlas_height_ = 0;
    }
}

float Lettering::width(std::string_view text, const Style& style) const noexcept {
    float total = 0.0F;
    while (!text.empty()) {
        total += kGlyphs[glyph_index(style.cut, next_code(text))].advance / kAtlasCap + style.tracking;
    }
    return std::max(0.0F, total - style.tracking) * style.cap;
}

const Lettering::Stamp& Lettering::stamp(const Key& key) {
    if (const auto found = stamps_.find(key); found != stamps_.end()) return found->second;
    if (stamps_.size() > 4096U) stamps_.clear(); // A window being dragged to size.
    const auto& [index, size, phase_x, phase_y] = key;
    const Glyph& g = kGlyphs[index];
    const float ratio = static_cast<float>(size) / 16.0F / kAtlasCap;
    const float left = static_cast<float>(g.left) * ratio + static_cast<float>(phase_x) / kPhases;
    const float top = static_cast<float>(g.top) * ratio + static_cast<float>(phase_y) / kPhases;
    Stamp out;
    out.x = static_cast<int>(std::floor(left));
    out.y = static_cast<int>(std::floor(top));
    out.width = static_cast<int>(std::ceil(left + static_cast<float>(g.w) * ratio)) - out.x;
    out.height = static_cast<int>(std::ceil(top + static_cast<float>(g.h) * ratio)) - out.y;
    out.cover.assign(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height), 0U);
    for (int y = 0; y < out.height; ++y) {
        const float v0 = (static_cast<float>(out.y + y) - top) / ratio;
        const float v1 = v0 + 1.0F / ratio;
        for (int x = 0; x < out.width; ++x) {
            const float u0 = (static_cast<float>(out.x + x) - left) / ratio;
            const float u1 = u0 + 1.0F / ratio;
            float sum = 0.0F;
            for (int v = std::max(0, static_cast<int>(v0)); v < g.h && static_cast<float>(v) < v1; ++v) {
                const float wy = std::min(v1, static_cast<float>(v + 1)) - std::max(v0, static_cast<float>(v));
                const auto row = static_cast<std::size_t>(g.y + v) * static_cast<std::size_t>(atlas_width_);
                for (int u = std::max(0, static_cast<int>(u0)); u < g.w && static_cast<float>(u) < u1; ++u) {
                    const float wx = std::min(u1, static_cast<float>(u + 1)) - std::max(u0, static_cast<float>(u));
                    sum += wx * wy * static_cast<float>(atlas_[row + static_cast<std::size_t>(g.x + u)]);
                }
            }
            out.cover[static_cast<std::size_t>(y) * static_cast<std::size_t>(out.width) + static_cast<std::size_t>(x)] =
                static_cast<std::uint8_t>(std::clamp(sum * ratio * ratio + 0.5F, 0.0F, 255.0F));
        }
    }
    return stamps_.emplace(key, std::move(out)).first->second;
}

void Lettering::draw(SoftwareSurface& surface, std::string_view text, float x, float baseline,
                     const Style& style, Color color, Box clip) {
    if (atlas_.empty() || !(style.cap > 1.0F)) return;
    clip = clip.clipped(whole(surface));
    const int size = static_cast<int>(std::lround(style.cap * 16.0F));
    const auto place = [](float v) {
        const int quarters = static_cast<int>(std::floor(v * kPhases + 0.5F));
        const int whole_part = static_cast<int>(std::floor(static_cast<float>(quarters) / kPhases));
        return std::pair{whole_part, quarters - whole_part * static_cast<int>(kPhases)};
    };
    const auto [by, fy] = place(baseline);
    while (!text.empty()) {
        const std::size_t index = glyph_index(style.cut, next_code(text));
        const auto [bx, fx] = place(x);
        x += (kGlyphs[index].advance / kAtlasCap + style.tracking) * style.cap;
        const Stamp& s = stamp({index, size, fx, fy});
        const Box b = Box{bx + s.x, by + s.y, bx + s.x + s.width, by + s.y + s.height}.clipped(clip);
        for (int py = b.y0; py < b.y1; ++py) {
            std::uint8_t* to = surface.rgba_data() +
                (static_cast<std::size_t>(py) * static_cast<std::size_t>(surface.width()) + static_cast<std::size_t>(b.x0)) * 4U;
            const std::uint8_t* cover = s.cover.data() + static_cast<std::ptrdiff_t>(py - by - s.y) * s.width + (b.x0 - bx - s.x);
            for (int px = b.x0; px < b.x1; ++px, to += 4, ++cover) {
                const unsigned a = static_cast<unsigned>(*cover) * color.a; // 0..65025
                if (a == 0U) continue;
                const auto mix = [a](unsigned from, unsigned over) {
                    return static_cast<std::uint8_t>((over * a + from * (65025U - a) + 32512U) / 65025U);
                };
                to[0] = mix(to[0], color.r);
                to[1] = mix(to[1], color.g);
                to[2] = mix(to[2], color.b);
            }
        }
    }
}

void Lettering::draw_centered(SoftwareSurface& surface, std::string_view text, float middle, float baseline,
                              Style style, Color color, Box clip, float room) {
    float w = width(text, style);
    if (w > room && style.cut != Cut::Narrow) {
        style.cut = Cut::Narrow;
        w = width(text, style);
    }
    if (w > room) {
        style.cap *= room / w;
        w = room;
    }
    draw(surface, text, middle - w * 0.5F, baseline, style, color, clip);
}

} // namespace hammond::ui
