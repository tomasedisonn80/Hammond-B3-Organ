#include "Spinner.h"

#include <algorithm>
#include <cmath>

namespace hammond::ui {
namespace {

// Pixel values are close to the square root of light, so light is what gets
// averaged: a pale edge smears into the dark the way it does on film.
constexpr std::uint32_t kWhole = 1024U; // Sum of the weights.
constexpr int kStill = 3;               // Changes no larger than this are noise in the pictures.

[[nodiscard]] const std::vector<std::uint8_t>& root_table() {
    static const std::vector<std::uint8_t> table = [] {
        std::vector<std::uint8_t> t(255U * 255U + 1U);
        for (std::size_t i = 0; i < t.size(); ++i) t[i] = static_cast<std::uint8_t>(std::lround(std::sqrt(static_cast<double>(i))));
        return t;
    }();
    return table;
}

[[nodiscard]] constexpr std::uint8_t byte(int v) noexcept { return static_cast<std::uint8_t>(v < 0 ? 0 : v > 255 ? 255 : v); }

// BT.601, full range, in 16-bit fractions.
void put(std::uint8_t* rgba, int y, int cb, int cr) noexcept {
    const int base = (y << 16) + 32768;
    rgba[0] = byte((base + 91881 * cr) >> 16);
    rgba[1] = byte((base - 22554 * cb - 46802 * cr) >> 16);
    rgba[2] = byte((base + 116130 * cb) >> 16);
}

} // namespace

// The part of each row in which anything ever moves.
void Spinner::find_spans(const Pixmap& still, const Layer& layer, const Canvas& canvas) {
    const int width = layer.region.width();
    const int height = layer.region.height();
    const auto row_bytes = static_cast<std::size_t>(width) * 4U;
    std::vector<std::uint8_t> low(row_bytes);
    std::vector<std::uint8_t> high(row_bytes);
    std::vector<int> first(static_cast<std::size_t>(height), width);
    std::vector<int> last(static_cast<std::size_t>(height), 0);
    for (int y = 0; y < height; ++y) {
        std::fill(low.begin(), low.end(), std::uint8_t{255});
        std::fill(high.begin(), high.end(), std::uint8_t{0});
        for (int f = 0; f < layer.frames; ++f) {
            const std::uint8_t* px = still.at(0, f * height + y);
            for (std::size_t i = 0; i < row_bytes; ++i) {
                low[i] = std::min(low[i], px[i]);
                high[i] = std::max(high[i], px[i]);
            }
        }
        for (std::size_t i = 0; i < row_bytes; ++i) {
            if (high[i] - low[i] <= kStill) continue;
            const int x = static_cast<int>(i / 4U);
            first[static_cast<std::size_t>(y)] = std::min(first[static_cast<std::size_t>(y)], x);
            last[static_cast<std::size_t>(y)] = x + 1;
        }
    }

    // On to the window's pixels, with room for what resampling spreads.
    const double ratio = canvas.scale / kArtScale;
    const double reach = 2.0 * std::max(1.0, 1.0 / ratio) + 1.0;
    const auto art = [&](int v, int origin, int start) { return (v - origin) / ratio - start; };
    spans_.assign(static_cast<std::size_t>(box_.height()), {});
    std::size_t kept = 0;
    for (int row = 0; row < box_.height(); ++row) {
        const int y = box_.y0 + row;
        const int top = std::max(0, static_cast<int>(std::floor(art(y, canvas.y, layer.region.y0) - reach)));
        const int bottom = std::min(height, static_cast<int>(std::ceil(art(y + 1, canvas.y, layer.region.y0) + reach)));
        int a = width;
        int b = 0;
        for (int i = top; i < bottom; ++i) {
            a = std::min(a, first[static_cast<std::size_t>(i)]);
            b = std::max(b, last[static_cast<std::size_t>(i)]);
        }
        if (a >= b) continue;
        const auto window = [&](double x) { return (x + layer.region.x0) * ratio + canvas.x - box_.x0; };
        const int x0 = std::max(0, static_cast<int>(std::floor(window(a - reach))));
        const int x1 = std::min(box_.width(), static_cast<int>(std::ceil(window(b + reach))));
        if (x1 - x0 < 2) continue;
        Span& s = spans_[static_cast<std::size_t>(row)];
        s = {x0, x1 - (x1 - x0) % 2, kept};
        kept += static_cast<std::size_t>(s.x1 - s.x0) * 2U;
    }
    bytes_ = kept;
}

void Spinner::store(const Sprite& picture, std::uint8_t* to) const {
    for (int row = 0; row < box_.height(); ++row) {
        const Span& s = spans_[static_cast<std::size_t>(row)];
        const int n = s.x1 - s.x0;
        if (n == 0) continue;
        const std::uint8_t* px = picture.image.at(s.x0, row);
        std::uint8_t* light = to + s.at;
        std::uint8_t* tint = light + n;
        for (int x = 0; x < n; x += 2, px += 8) {
            int cb = 0;
            int cr = 0;
            for (int k = 0; k < 2; ++k) {
                const int r = px[4 * k];
                const int g = px[4 * k + 1];
                const int b = px[4 * k + 2];
                light[x + k] = byte((19595 * r + 38470 * g + 7471 * b + 32768) >> 16);
                cb += -11059 * r - 21709 * g + 32768 * b;
                cr += 32768 * r - 27439 * g - 5329 * b;
            }
            tint[x] = byte((cb + (128 << 17) + 65536) >> 17);
            tint[x + 1] = byte((cr + (128 << 17) + 65536) >> 17);
        }
    }
}

void Spinner::fit(const Pixmap& still, const Pixmap& swept, const Layer& layer, const Canvas& canvas) {
    frames_ = 0;
    const int height = layer.region.height();
    for (const Pixmap* strip : {&still, &swept}) {
        if (strip->width != layer.region.width() || strip->height != height * layer.frames) return;
    }
    const auto picture = [&](const Pixmap& strip, int f) {
        return fit_art(strip, {0, f * height, strip.width, (f + 1) * height}, static_cast<float>(layer.region.x0),
                       static_cast<float>(layer.region.y0), canvas.scale);
    };
    const Sprite one = picture(still, 0);
    if (one.empty()) return;
    box_ = {one.x + canvas.x, one.y + canvas.y, one.x + canvas.x + one.image.width, one.y + canvas.y + one.image.height};
    find_spans(still, layer, canvas);
    const auto frames = static_cast<std::size_t>(layer.frames);
    still_.resize(bytes_ * frames);
    swept_.resize(bytes_ * frames);
    for (std::size_t f = 0; f < frames; ++f) {
        store(picture(still, static_cast<int>(f)), still_.data() + f * bytes_);
        store(picture(swept, static_cast<int>(f)), swept_.data() + f * bytes_);
    }

    const std::size_t runs = frames / kRun;
    runs_.resize(bytes_ * runs);
    const auto& root = root_table();
    for (std::size_t r = 0; r < runs; ++r) {
        for (const Span& s : spans_) {
            const auto n = static_cast<std::size_t>(s.x1 - s.x0);
            std::uint8_t* to = runs_.data() + r * bytes_ + s.at;
            const std::uint8_t* from = swept_.data() + r * kRun * bytes_ + s.at;
            for (std::size_t i = 0; i < 2U * n; ++i) {
                std::uint32_t sum = kRun / 2;
                for (std::size_t k = 0; k < kRun; ++k) {
                    const std::uint32_t v = from[k * bytes_ + i];
                    sum += i < n ? v * v : v;
                }
                to[i] = i < n ? root[sum / kRun] : static_cast<std::uint8_t>(sum / kRun);
            }
        }
    }
    frames_ = layer.frames;
}

// Picture i of a set stands for the stretch [i - 1/2, i + 1/2) of frames, or for `step` of them together.
void Spinner::gather(const std::vector<std::uint8_t>& set, int step, double begin, double end, double share) {
    const int n = frames_ / step;
    begin = (begin + 0.5) / step;
    end = (end + 0.5) / step;
    for (int i = static_cast<int>(std::floor(begin)); i < end; ++i) {
        const double cover = std::min(end, i + 1.0) - std::max(begin, static_cast<double>(i));
        const auto weight = static_cast<std::uint32_t>(std::lround(share * cover / (end - begin) * kWhole));
        if (weight != 0U) taps_.push_back({set.data() + static_cast<std::size_t>(((i % n) + n) % n) * bytes_, weight});
    }
}

void Spinner::draw(SoftwareSurface& surface, Box clip, double from, double to) {
    const Box b = box_.clipped(clip).clipped(whole(surface));
    if (frames_ == 0 || b.empty()) return;
    if (to < from) std::swap(from, to);
    const double total = frames_;
    const double arc = std::min(to - from, total);
    from = std::fmod(from, total);

    taps_.clear();
    if (arc < 1e-3) {
        const int i = static_cast<int>(std::lround(from));
        taps_.push_back({still_.data() + static_cast<std::size_t>(((i % frames_) + frames_) % frames_) * bytes_, kWhole});
    } else if (arc < 1.0) {
        // Creeping, it is sharp, and each picture melts into the next.
        const double middle = from + 0.5 * arc;
        const double half = 0.5 * std::min(1.0, arc * 8.0);
        gather(still_, 1, middle - half, middle + half, 1.0 - arc);
        gather(swept_, 1, middle - 0.5, middle + 0.5, arc);
    } else if (arc >= 3.0 * kRun && frames_ % kRun == 0) {
        gather(runs_, kRun, from, from + arc, 1.0);
    } else {
        gather(swept_, 1, from, from + arc, 1.0);
    }
    if (taps_.empty()) return;
    std::uint32_t spent = 0;
    for (const Tap& t : taps_) spent += t.weight;
    auto heaviest = std::max_element(taps_.begin(), taps_.end(), [](const Tap& a, const Tap& c) { return a.weight < c.weight; });
    heaviest->weight += kWhole - spent; // Rounding may leave the sum a little off.

    const auto& root = root_table();
    light_.resize(static_cast<std::size_t>(box_.width()) * 2U);
    for (int y = b.y0; y < b.y1; ++y) {
        const Span& s = spans_[static_cast<std::size_t>(y - box_.y0)];
        const int left = box_.x0 + s.x0;
        const int x0 = std::max(b.x0, left);
        const int x1 = std::min(b.x1, box_.x0 + s.x1);
        if (x0 >= x1) continue;
        // Whole pairs, for their colour.
        const auto n = static_cast<std::size_t>(s.x1 - s.x0);
        const auto a = static_cast<std::size_t>(x0 - left) & ~std::size_t{1};
        const auto e = (static_cast<std::size_t>(x1 - left) + 1U) & ~std::size_t{1};
        std::uint32_t* light = light_.data();
        std::uint32_t* tint = light + n;
        std::fill(light + a, light + e, kWhole / 2U);
        std::fill(tint + a, tint + e, kWhole / 2U);
        for (const Tap& t : taps_) {
            const std::uint8_t* px = t.from + s.at;
            const std::uint32_t weight = t.weight;
            for (std::size_t i = a; i < e; ++i) light[i] += weight * (static_cast<std::uint32_t>(px[i]) * px[i]);
            px += n;
            for (std::size_t i = a; i < e; ++i) tint[i] += weight * px[i];
        }
        std::uint8_t* out = surface.rgba_data() +
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(surface.width()) + static_cast<std::size_t>(x0)) * 4U;
        for (auto i = static_cast<std::size_t>(x0 - left); i < static_cast<std::size_t>(x1 - left); ++i, out += 4) {
            const std::size_t pair = i & ~std::size_t{1};
            put(out, root[light[i] / kWhole], static_cast<int>(tint[pair] / kWhole) - 128, static_cast<int>(tint[pair + 1U] / kWhole) - 128);
        }
    }
}

} // namespace hammond::ui
