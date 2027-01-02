#include "Spinner.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace hammond::ui {
namespace {

// Pixel values are close to the square root of light, so light is what gets
// averaged: a pale edge smears into the dark the way it does on film.
constexpr std::uint32_t kWhole = 1024U; // Sum of the weights.

[[nodiscard]] const std::vector<std::uint8_t>& root_table() {
    static const std::vector<std::uint8_t> table = [] {
        std::vector<std::uint8_t> t(255U * 255U + 1U);
        for (std::size_t i = 0; i < t.size(); ++i) t[i] = static_cast<std::uint8_t>(std::lround(std::sqrt(static_cast<double>(i))));
        return t;
    }();
    return table;
}

struct Tap {
    const std::uint8_t* from{nullptr};
    std::uint32_t weight{0};
};

} // namespace

void Spinner::fit(const Pixmap& strip, const Layer& layer, const Canvas& canvas) {
    frames_ = 0;
    std::vector<Sprite> fitted;
    const int height = layer.region.height();
    if (strip.width != layer.region.width() || strip.height != height * layer.frames) return;
    std::vector<std::uint8_t> low;
    std::vector<std::uint8_t> high;
    std::vector<std::uint8_t> rgb; // Every frame whole, before the still pixels are left out.
    for (int f = 0; f < layer.frames; ++f) {
        const Sprite s = fit_art(strip, {0, f * height, strip.width, (f + 1) * height}, static_cast<float>(layer.region.x0),
                                 static_cast<float>(layer.region.y0), canvas.scale);
        if (s.empty()) return;
        const std::size_t pixels = s.image.rgba.size() / 4U;
        if (f == 0) {
            box_ = {s.x + canvas.x, s.y + canvas.y, s.x + canvas.x + s.image.width, s.y + canvas.y + s.image.height};
            low.assign(pixels * 3U, 255U);
            high.assign(pixels * 3U, 0U);
            rgb.resize(pixels * 3U * static_cast<std::size_t>(layer.frames));
        }
        std::uint8_t* to = rgb.data() + static_cast<std::size_t>(f) * pixels * 3U;
        for (std::size_t i = 0; i < pixels; ++i) {
            for (std::size_t c = 0; c < 3U; ++c) {
                const std::uint8_t v = s.image.rgba[i * 4U + c];
                to[i * 3U + c] = v;
                low[i * 3U + c] = std::min(low[i * 3U + c], v);
                high[i * 3U + c] = std::max(high[i * 3U + c], v);
            }
        }
    }
    const int width = box_.width();
    spans_.assign(static_cast<std::size_t>(box_.height()), {});
    std::size_t kept = 0;
    for (int y = 0; y < box_.height(); ++y) {
        const auto moves = [&](int x) {
            const std::size_t at = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 3U;
            return high[at] - low[at] > 3 || high[at + 1U] - low[at + 1U] > 3 || high[at + 2U] - low[at + 2U] > 3;
        };
        int x0 = 0;
        int x1 = width;
        while (x0 < x1 && !moves(x0)) ++x0;
        while (x1 > x0 && !moves(x1 - 1)) --x1;
        spans_[static_cast<std::size_t>(y)] = {x0, x1, kept};
        kept += static_cast<std::size_t>(x1 - x0);
    }
    bytes_ = kept * 3U;
    frames_ = layer.frames;
    single_.resize(bytes_ * static_cast<std::size_t>(frames_));
    const std::size_t whole_frame = static_cast<std::size_t>(width) * static_cast<std::size_t>(box_.height()) * 3U;
    for (int f = 0; f < frames_; ++f) {
        for (int y = 0; y < box_.height(); ++y) {
            const Span& s = spans_[static_cast<std::size_t>(y)];
            const std::uint8_t* from = rgb.data() + static_cast<std::size_t>(f) * whole_frame +
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(s.x0)) * 3U;
            std::copy_n(from, static_cast<std::size_t>(s.x1 - s.x0) * 3U, single_.data() + static_cast<std::size_t>(f) * bytes_ + s.at * 3U);
        }
    }
    const int runs = frames_ / kRun;
    runs_.resize(bytes_ * static_cast<std::size_t>(runs));
    const auto& root = root_table();
    for (int r = 0; r < runs; ++r) {
        std::uint8_t* to = runs_.data() + static_cast<std::size_t>(r) * bytes_;
        for (std::size_t i = 0; i < bytes_; ++i) {
            std::uint32_t sum = kRun / 2;
            for (int k = 0; k < kRun; ++k) {
                const std::uint32_t v = frame(r * kRun + k)[i];
                sum += v * v;
            }
            to[i] = root[sum / kRun];
        }
    }
}

void Spinner::draw(SoftwareSurface& surface, Box clip, double from, double to) {
    const Box b = box_.clipped(clip).clipped(whole(surface));
    if (frames_ == 0 || b.empty()) return;
    if (to < from) std::swap(from, to);
    const double total = frames_;
    const double arc = std::min(to - from, total);
    const auto wrap = [](int i, int n) { return ((i % n) + n) % n; };

    std::array<Tap, 64> taps{};
    std::size_t count = 0;
    if (arc < 1e-3) {
        taps[count++] = {frame(wrap(static_cast<int>(std::lround(std::fmod(from, total))), frames_)), kWhole};
    } else {
        // Frame i stands for [i - 1/2, i + 1/2).
        const bool wide = arc >= 3.0 * kRun && frames_ % kRun == 0;
        const double step = wide ? kRun : 1.0;
        const double begin = (std::fmod(from, total) + 0.5) / step;
        const double end = begin + arc / step;
        const int n = wide ? frames_ / kRun : frames_;
        std::uint32_t spent = 0;
        std::size_t heaviest = 0;
        for (int i = static_cast<int>(std::floor(begin)); i < end && count < taps.size(); ++i) {
            const double cover = std::min(end, i + 1.0) - std::max(begin, static_cast<double>(i));
            const auto weight = static_cast<std::uint32_t>(std::lround(cover / (end - begin) * kWhole));
            if (weight == 0U) continue;
            taps[count] = {wide ? run(wrap(i, n)) : frame(wrap(i, n)), weight};
            if (weight > taps[heaviest].weight) heaviest = count;
            spent += weight;
            ++count;
        }
        taps[heaviest].weight += kWhole - spent; // Rounding may leave the sum a little off.
    }

    const auto& root = root_table();
    light_.resize(static_cast<std::size_t>(b.width()) * 3U);
    for (int y = b.y0; y < b.y1; ++y) {
        const Span& s = spans_[static_cast<std::size_t>(y - box_.y0)];
        const int x0 = std::max(b.x0, box_.x0 + s.x0);
        const int x1 = std::min(b.x1, box_.x0 + s.x1);
        if (x0 >= x1) continue;
        const std::size_t offset = (s.at + static_cast<std::size_t>(x0 - box_.x0 - s.x0)) * 3U;
        const auto n = static_cast<std::size_t>(x1 - x0);
        std::uint8_t* out = surface.rgba_data() +
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(surface.width()) + static_cast<std::size_t>(x0)) * 4U;
        if (count == 1U) {
            const std::uint8_t* px = taps[0].from + offset;
            for (std::size_t i = 0; i < n; ++i, px += 3, out += 4) std::copy_n(px, 3, out);
            continue;
        }
        std::uint32_t* light = light_.data();
        std::fill_n(light, n * 3U, kWhole / 2U);
        for (std::size_t t = 0; t < count; ++t) {
            const std::uint8_t* px = taps[t].from + offset;
            const std::uint32_t weight = taps[t].weight;
            for (std::size_t i = 0; i < n * 3U; ++i) light[i] += weight * (static_cast<std::uint32_t>(px[i]) * px[i]);
        }
        for (std::size_t i = 0; i < n; ++i, light += 3, out += 4) {
            for (std::size_t c = 0; c < 3U; ++c) out[c] = root[light[c] / kWhole];
        }
    }
}

} // namespace hammond::ui
