#include "hammond/ui/Art.h"

#include <array>
#include <cmath>
#include <map>
#include <mutex>
#include <string>

namespace hammond::ui {

namespace detail {

bool decode_alpha(std::span<const std::uint8_t> file, int& width, int& height,
                  std::vector<std::uint8_t>& out) {
    out.clear();
    if (file.size() < 8 || file[0] != 'B' || file[1] != '3' || file[2] != 'A' || file[3] != '1') return false;
    width = file[4] | file[5] << 8;
    height = file[6] | file[7] << 8;
    const std::size_t total = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    out.reserve(total);
    std::size_t at = 8;
    while (out.size() < total && at < file.size()) {
        const std::uint8_t token = file[at++];
        if (token < 0x80U) { // That many plus one literal bytes.
            const std::size_t n = token + 1U;
            if (at + n > file.size() || out.size() + n > total) return false;
            out.insert(out.end(), file.begin() + static_cast<std::ptrdiff_t>(at),
                       file.begin() + static_cast<std::ptrdiff_t>(at + n));
            at += n;
            continue;
        }
        std::size_t n = (token & 0x3FU) + 1U; // A run of 0 or of 255.
        if (n == 64U) {
            if (at + 2 > file.size()) return false;
            n = static_cast<std::size_t>(file[at] | file[at + 1] << 8);
            at += 2;
        }
        if (out.size() + n > total) return false;
        out.insert(out.end(), n, (token & 0x40U) != 0U ? std::uint8_t{255} : std::uint8_t{0});
    }
    return out.size() == total;
}

} // namespace detail

std::shared_ptr<const Pixmap> load_art(std::string_view name) {
    static std::mutex mutex;
    static std::map<std::string, std::weak_ptr<const Pixmap>, std::less<>> cache;
    std::string key(name);
    const auto kept = [&]() -> std::shared_ptr<const Pixmap> {
        const auto found = cache.find(key);
        return found != cache.end() ? found->second.lock() : nullptr;
    };
    {
        const std::lock_guard<std::mutex> lock(mutex);
        if (auto alive = kept()) return alive;
    }
    // Decoded outside the lock, so several files can be read at once.
    auto art = std::make_shared<Pixmap>();
    if (!detail::decode_jpeg(detail::art_file(key + ".jpg"), *art)) return nullptr;
    if (const auto mask = detail::art_file(key + ".alpha"); !mask.empty()) {
        int width = 0;
        int height = 0;
        std::vector<std::uint8_t> alpha;
        if (!detail::decode_alpha(mask, width, height, alpha) || width != art->width || height != art->height) {
            return nullptr;
        }
        art->opaque = false;
        for (std::size_t i = 0; i < alpha.size(); ++i) {
            std::uint8_t* px = art->rgba.data() + i * 4U;
            const unsigned a = alpha[i];
            for (int c = 0; c < 3; ++c) px[c] = static_cast<std::uint8_t>((px[c] * a + 127U) / 255U);
            px[3] = static_cast<std::uint8_t>(a);
        }
    }
    const std::lock_guard<std::mutex> lock(mutex);
    if (auto alive = kept()) return alive; // Another editor was quicker.
    cache[key] = art;
    return art;
}

namespace {

// Source pixels and weights that make up each destination pixel along one axis.
struct Taps {
    int first{0};
    std::vector<int> start{};
    std::vector<int> count{};
    std::vector<float> weight{};
    int stride{0};
};

Taps make_taps(float origin, int length, float ratio, bool clamp) {
    // ratio: surface pixels per art pixel. Destination pixel d covers art [d, d + 1) / ratio.
    Taps t;
    const double r = ratio;
    const double begin = origin * r;
    const double end = (static_cast<double>(origin) + length) * r;
    t.first = static_cast<int>(std::floor(begin + 1e-4));
    const int last = static_cast<int>(std::ceil(end - 1e-4));
    const int n = std::max(0, last - t.first);
    t.stride = static_cast<int>(std::ceil(1.0 / r)) + 2;
    t.start.resize(static_cast<std::size_t>(n));
    t.count.resize(static_cast<std::size_t>(n));
    t.weight.assign(static_cast<std::size_t>(n) * static_cast<std::size_t>(t.stride), 0.0F);
    for (int i = 0; i < n; ++i) {
        const double a = (t.first + i) / r - origin;
        const double b = (t.first + i + 1) / r - origin;
        const int s0 = std::clamp(static_cast<int>(std::floor(a + 1e-6)), 0, length - 1);
        const int s1 = std::clamp(static_cast<int>(std::ceil(b - 1e-6)), s0 + 1, length);
        const auto at = static_cast<std::size_t>(i);
        t.start[at] = s0;
        t.count[at] = std::min(s1 - s0, t.stride);
        double sum = 0.0;
        for (int k = 0; k < t.count[at]; ++k) {
            const double cover = std::max(0.0, std::min(b, s0 + k + 1.0) - std::max(a, static_cast<double>(s0 + k)));
            t.weight[at * static_cast<std::size_t>(t.stride) + static_cast<std::size_t>(k)] = static_cast<float>(cover);
            sum += cover;
        }
        const double norm = clamp ? sum : b - a; // Opaque art runs to the edge; cut-outs fade.
        for (int k = 0; k < t.count[at]; ++k) {
            auto& w = t.weight[at * static_cast<std::size_t>(t.stride) + static_cast<std::size_t>(k)];
            w = static_cast<float>(w / std::max(norm, 1e-9));
        }
    }
    return t;
}

} // namespace

Sprite fit_art(const Pixmap& art, Box cut, float art_x, float art_y, float scale) {
    Sprite out;
    cut = cut.clipped(art.box());
    const float ratio = scale / kArtScale;
    if (cut.empty() || !(ratio > 0.0F)) return out;
    out.image.opaque = art.opaque;
    const auto whole_number = [](float v) { return std::fabs(v - std::round(v)) < 1e-4F; };
    if (std::fabs(ratio - 1.0F) < 1e-5F && whole_number(art_x) && whole_number(art_y)) {
        out.x = static_cast<int>(std::lround(art_x));
        out.y = static_cast<int>(std::lround(art_y));
        out.image.width = cut.width();
        out.image.height = cut.height();
        out.image.rgba.reserve(static_cast<std::size_t>(cut.width()) * static_cast<std::size_t>(cut.height()) * 4U);
        for (int y = cut.y0; y < cut.y1; ++y) {
            const auto* from = art.at(cut.x0, y);
            out.image.rgba.insert(out.image.rgba.end(), from, from + static_cast<std::ptrdiff_t>(cut.width()) * 4);
        }
        return out;
    }
    const Taps tx = make_taps(art_x, cut.width(), ratio, art.opaque);
    const Taps ty = make_taps(art_y, cut.height(), ratio, art.opaque);
    const std::size_t w = tx.start.size();
    const std::size_t h = ty.start.size();
    if (w == 0 || h == 0) return out;
    out.x = tx.first;
    out.y = ty.first;
    out.image.width = static_cast<int>(w);
    out.image.height = static_cast<int>(h);
    out.image.rgba.resize(w * h * 4U);

    // Rows first, kept as floats only for the few source rows still needed.
    const std::size_t rows = static_cast<std::size_t>(cut.height());
    std::vector<float> cache(static_cast<std::size_t>(ty.stride) * w * 4U);
    std::vector<int> cached(static_cast<std::size_t>(ty.stride), -1);
    const auto row = [&](int y) -> const float* {
        const auto slot = static_cast<std::size_t>(y % ty.stride);
        float* to = cache.data() + slot * w * 4U;
        if (cached[slot] == y) return to;
        cached[slot] = y;
        const std::uint8_t* from = art.at(cut.x0, cut.y0 + y);
        for (std::size_t x = 0; x < w; ++x) {
            std::array<float, 4> sum{};
            const std::uint8_t* px = from + static_cast<std::ptrdiff_t>(tx.start[x]) * 4;
            const float* weight = tx.weight.data() + x * static_cast<std::size_t>(tx.stride);
            for (int k = 0; k < tx.count[x]; ++k, px += 4) {
                for (std::size_t c = 0; c < 4; ++c) sum[c] += weight[k] * static_cast<float>(px[c]);
            }
            for (std::size_t c = 0; c < 4; ++c) to[x * 4U + c] = sum[c];
        }
        return to;
    };
    std::vector<float> line(w * 4U);
    for (std::size_t y = 0; y < h; ++y) {
        std::fill(line.begin(), line.end(), 0.5F);
        for (int k = 0; k < ty.count[y]; ++k) {
            const int source = ty.start[y] + k;
            if (static_cast<std::size_t>(source) >= rows) break;
            const float weight = ty.weight[y * static_cast<std::size_t>(ty.stride) + static_cast<std::size_t>(k)];
            const float* from = row(source);
            for (std::size_t i = 0; i < w * 4U; ++i) line[i] += weight * from[i];
        }
        std::uint8_t* to = out.image.rgba.data() + y * w * 4U;
        for (std::size_t i = 0; i < w * 4U; ++i) to[i] = static_cast<std::uint8_t>(std::min(line[i], 255.0F));
    }
    return out;
}

void draw_sprite(SoftwareSurface& surface, const Sprite& sprite, Box clip, float opacity) noexcept {
    const Box b = sprite.box().clipped(clip).clipped(whole(surface));
    const auto fade = static_cast<unsigned>(std::lround(std::clamp(opacity, 0.0F, 1.0F) * 256.0F));
    if (b.empty() || fade == 0U) return;
    const std::size_t stride = static_cast<std::size_t>(surface.width()) * 4U;
    const std::size_t bytes = static_cast<std::size_t>(b.width()) * 4U;
    for (int y = b.y0; y < b.y1; ++y) {
        const std::uint8_t* from = sprite.image.at(b.x0 - sprite.x, y - sprite.y);
        std::uint8_t* to = surface.rgba_data() + static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(b.x0) * 4U;
        if (sprite.image.opaque && fade == 256U) {
            std::copy_n(from, bytes, to);
            continue;
        }
        for (std::size_t i = 0; i < bytes; i += 4U) {
            const unsigned a = from[i + 3U] * fade;            // 0..65280
            if (a == 0U) continue;
            const unsigned keep = 65280U - a;
            for (std::size_t c = 0; c < 3U; ++c) {
                to[i + c] = static_cast<std::uint8_t>((from[i + c] * fade * 255U + to[i + c] * keep + 32640U) / 65280U);
            }
        }
    }
}

void shade_sprite(SoftwareSurface& surface, const Sprite& sprite, Box clip, float opacity) noexcept {
    const Box b = sprite.box().clipped(clip).clipped(whole(surface));
    const auto fade = static_cast<unsigned>(std::lround(std::clamp(opacity, 0.0F, 1.0F) * 256.0F));
    if (b.empty() || fade == 0U) return;
    const std::size_t stride = static_cast<std::size_t>(surface.width()) * 4U;
    for (int y = b.y0; y < b.y1; ++y) {
        const std::uint8_t* from = sprite.image.at(b.x0 - sprite.x, y - sprite.y);
        std::uint8_t* to = surface.rgba_data() + static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(b.x0) * 4U;
        for (int x = b.x0; x < b.x1; ++x, from += 4, to += 4) {
            for (int c = 0; c < 3; ++c) {
                const unsigned factor = 255U * (256U - fade) + from[c] * fade; // 0..65280
                to[c] = static_cast<std::uint8_t>((to[c] * factor + 32640U) / 65280U);
            }
        }
    }
}

} // namespace hammond::ui
