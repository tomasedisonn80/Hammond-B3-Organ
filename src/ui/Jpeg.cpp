#include "hammond/ui/Art.h"

#include <array>
#include <cstring>

// Baseline JPEG, exactly as tools/ui3d/artfile.py writes it: 8 bits, Huffman
// coded, one or three components without chroma subsampling.

namespace hammond::ui::detail {
namespace {

struct Huffman {
    std::array<std::uint8_t, 256> symbols{};
    std::array<std::int32_t, 18> max_code{}; // Exclusive bound, left-aligned to 16 bits.
    std::array<std::int32_t, 17> offset{};
    std::array<std::int16_t, 512> fast{};    // symbol << 4 | length for codes of up to 9 bits.
    bool valid{false};

    bool build(const std::uint8_t* counts, const std::uint8_t* values, int total) noexcept {
        std::int32_t code = 0;
        std::int32_t index = 0;
        fast.fill(-1);
        for (int length = 1; length <= 16; ++length) {
            const auto l = static_cast<std::size_t>(length);
            offset[l] = index - code;
            for (int i = 0; i < counts[length - 1]; ++i, ++code, ++index) {
                if (index >= total || code >= (1 << length)) return false;
                const std::uint8_t symbol = values[index];
                symbols[static_cast<std::size_t>(index)] = symbol;
                if (length <= 9) {
                    const int first = code << (9 - length);
                    for (int k = 0; k < (1 << (9 - length)); ++k) {
                        fast[static_cast<std::size_t>(first + k)] = static_cast<std::int16_t>((symbol << 4) | length);
                    }
                }
            }
            max_code[l] = code << (16 - length);
            code <<= 1;
        }
        max_code[17] = 0x7FFFFFFF;
        valid = true;
        return true;
    }
};

class Bits {
public:
    Bits(const std::uint8_t* at, const std::uint8_t* end) noexcept : at_(at), end_(end) {}

    [[nodiscard]] std::uint32_t peek(int count) noexcept {
        fill(count);
        return static_cast<std::uint32_t>(hold_ >> (held_ - count)) & ((1U << count) - 1U);
    }
    void skip(int count) noexcept { held_ -= count; }
    [[nodiscard]] std::int32_t take_signed(int count) noexcept {
        if (count == 0) return 0;
        const auto raw = static_cast<std::int32_t>(peek(count));
        skip(count);
        return raw < (1 << (count - 1)) ? raw - (1 << count) + 1 : raw;
    }
    [[nodiscard]] int symbol(const Huffman& table) noexcept {
        const auto window = static_cast<std::int32_t>(peek(16));
        if (const int quick = table.fast[static_cast<std::size_t>(window >> 7)]; quick >= 0) {
            skip(quick & 15);
            return quick >> 4;
        }
        for (int length = 10; length <= 16; ++length) {
            const auto l = static_cast<std::size_t>(length);
            if (window < table.max_code[l]) {
                skip(length);
                const std::int32_t index = (window >> (16 - length)) + table.offset[l];
                return index >= 0 && index < 256 ? table.symbols[static_cast<std::size_t>(index)] : -1;
            }
        }
        return -1;
    }

private:
    void fill(int count) noexcept {
        while (held_ < count) {
            std::uint32_t next = 0;
            if (at_ < end_) {
                next = *at_;
                if (next == 0xFF) {
                    if (at_ + 1 < end_ && at_[1] == 0) at_ += 2;
                    else next = 0, at_ = end_; // A marker ends the scan; feed zeros.
                } else {
                    ++at_;
                }
            }
            hold_ = (hold_ << 8) | next;
            held_ += 8;
        }
    }

    const std::uint8_t* at_;
    const std::uint8_t* end_;
    std::uint64_t hold_{0};
    int held_{0};
};

constexpr std::array<std::uint8_t, 64> kZigzag{
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
    30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

// Loeffler-Ligtenberg-Moschytz inverse DCT on eight values.
inline void idct8(const float* in, std::size_t step, float* out, std::size_t out_step) noexcept {
    const float s0 = in[0], s1 = in[step], s2 = in[2 * step], s3 = in[3 * step];
    const float s4 = in[4 * step], s5 = in[5 * step], s6 = in[6 * step], s7 = in[7 * step];
    const float e = (s2 + s6) * 0.5411961F;
    const float e2 = e - s6 * 1.847759065F;
    const float e3 = e + s2 * 0.765366865F;
    const float a0 = s0 + s4 + e3, a3 = s0 + s4 - e3;
    const float a1 = s0 - s4 + e2, a2 = s0 - s4 - e2;
    const float o5 = (s7 + s3 + s5 + s1) * 1.175875602F;
    const float o1 = o5 - (s7 + s1) * 0.899976223F;
    const float o2 = o5 - (s5 + s3) * 2.562915447F;
    const float o3 = (s7 + s3) * -1.961570560F;
    const float o4 = (s5 + s1) * -0.390180644F;
    const float b0 = s7 * 0.298631336F + o1 + o3;
    const float b1 = s5 * 2.053119869F + o2 + o4;
    const float b2 = s3 * 3.072711026F + o2 + o3;
    const float b3 = s1 * 1.501321110F + o1 + o4;
    out[0] = a0 + b3;
    out[7 * out_step] = a0 - b3;
    out[out_step] = a1 + b2;
    out[6 * out_step] = a1 - b2;
    out[2 * out_step] = a2 + b1;
    out[5 * out_step] = a2 - b1;
    out[3 * out_step] = a3 + b0;
    out[4 * out_step] = a3 - b0;
}

[[nodiscard]] inline std::uint8_t to_byte(float v) noexcept {
    return static_cast<std::uint8_t>(std::clamp(v + 0.5F, 0.0F, 255.0F));
}

} // namespace

bool decode_jpeg(std::span<const std::uint8_t> file, Pixmap& out) {
    out = {};
    std::array<std::array<float, 64>, 4> quant{};
    std::array<Huffman, 4> dc{};
    std::array<Huffman, 4> ac{};
    struct Component {
        std::uint8_t id{0};
        std::size_t quant{0};
        std::size_t dc{0};
        std::size_t ac{0};
        std::int32_t previous{0};
    };
    std::array<Component, 3> components{};
    std::size_t count = 0;
    int width = 0;
    int height = 0;
    std::size_t at = 2;
    if (file.size() < 4 || file[0] != 0xFF || file[1] != 0xD8) return false;

    while (at + 4 <= file.size()) {
        if (file[at] != 0xFF) return false;
        const std::uint8_t marker = file[at + 1];
        const std::size_t length = static_cast<std::size_t>(file[at + 2]) << 8U | file[at + 3];
        if (length < 2 || at + 2 + length > file.size()) return false;
        const std::uint8_t* p = file.data() + at + 4;
        const std::uint8_t* end = file.data() + at + 2 + length;
        at += 2 + length;

        if (marker == 0xDB) {
            while (end - p >= 65) {
                if (*p > 3) return false; // 8-bit tables 0..3 only.
                auto& table = quant[*p++];
                for (std::size_t i = 0; i < 64; ++i) table[kZigzag[i]] = static_cast<float>(*p++);
            }
        } else if (marker == 0xC4) {
            while (end - p >= 17) {
                const std::uint8_t which = *p++;
                if ((which & 0x0FU) > 3 || (which >> 4U) > 1) return false;
                int total = 0;
                for (int i = 0; i < 16; ++i) total += p[i];
                if (total > 256 || end - p < 16 + total) return false;
                auto& table = (which >> 4U) != 0 ? ac[which & 0x0FU] : dc[which & 0x0FU];
                if (!table.build(p, p + 16, total)) return false;
                p += 16 + total;
            }
        } else if (marker == 0xC0) {
            if (end - p < 6 || p[0] != 8) return false;
            height = p[1] << 8 | p[2];
            width = p[3] << 8 | p[4];
            count = p[5];
            if (width <= 0 || height <= 0 || (count != 1 && count != 3) ||
                end - p < static_cast<std::ptrdiff_t>(6 + 3 * count)) return false;
            for (std::size_t c = 0; c < count; ++c) {
                const std::uint8_t* q = p + 6 + 3 * c;
                if ((count == 3 && q[1] != 0x11) || q[2] > 3) return false;
                components[c].id = q[0];
                components[c].quant = q[2];
            }
        } else if (marker == 0xC1 || marker == 0xC2 || marker == 0xDD) {
            return false; // Extended, progressive and restart intervals are never written.
        } else if (marker == 0xDA) {
            if (count == 0 || p[0] != count || end - p < static_cast<std::ptrdiff_t>(1 + 2 * count)) return false;
            for (std::size_t c = 0; c < count; ++c) {
                const std::uint8_t tables = p[2 + 2 * c];
                if (p[1 + 2 * c] != components[c].id || (tables >> 4U) > 3 || (tables & 0x0FU) > 3) return false;
                components[c].dc = tables >> 4U;
                components[c].ac = tables & 0x0FU;
                if (!dc[components[c].dc].valid || !ac[components[c].ac].valid) return false;
            }
            break;
        } else if (marker == 0xD9) {
            return false;
        }
    }
    if (count == 0 || at >= file.size()) return false;

    Pixmap image;
    image.width = width;
    image.height = height;
    image.rgba.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U, 255U);
    Bits bits(file.data() + at, file.data() + file.size());
    std::array<std::array<float, 64>, 3> pixels{};
    for (int by = 0; by < height; by += 8) {
        for (int bx = 0; bx < width; bx += 8) {
            for (std::size_t c = 0; c < count; ++c) {
                Component& comp = components[c];
                std::array<float, 64> block{};
                const auto& table = quant[comp.quant];
                const int size = bits.symbol(dc[comp.dc]);
                if (size < 0 || size > 11) return false;
                comp.previous += bits.take_signed(size);
                block[0] = static_cast<float>(comp.previous) * table[0];
                bool flat = true;
                for (std::size_t k = 1; k < 64;) {
                    const int rs = bits.symbol(ac[comp.ac]);
                    if (rs < 0) return false;
                    const int magnitude = rs & 15;
                    if (magnitude == 0) {
                        if (rs != 0xF0) break;
                        k += 16;
                        continue;
                    }
                    k += static_cast<std::size_t>(rs >> 4);
                    if (k > 63 || magnitude > 10) return false;
                    const std::size_t to = kZigzag[k++];
                    block[to] = static_cast<float>(bits.take_signed(magnitude)) * table[to];
                    flat = false;
                }
                if (flat) {
                    pixels[c].fill(block[0] * 0.125F + 128.0F);
                    continue;
                }
                std::array<float, 64> columns{};
                for (std::size_t i = 0; i < 8; ++i) idct8(block.data() + i, 8, columns.data() + i, 8);
                for (std::size_t i = 0; i < 8; ++i) idct8(columns.data() + i * 8, 1, pixels[c].data() + i * 8, 1);
                for (float& v : pixels[c]) v = v * 0.125F + 128.0F;
            }
            const int rows = std::min(8, height - by);
            const int cols = std::min(8, width - bx);
            for (int y = 0; y < rows; ++y) {
                std::uint8_t* to = image.rgba.data() +
                    (static_cast<std::size_t>(by + y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(bx)) * 4U;
                for (int x = 0; x < cols; ++x, to += 4) {
                    const auto i = static_cast<std::size_t>(y * 8 + x);
                    const float luma = pixels[0][i];
                    if (count == 1) {
                        to[0] = to[1] = to[2] = to_byte(luma);
                        continue;
                    }
                    const float cb = pixels[1][i] - 128.0F;
                    const float cr = pixels[2][i] - 128.0F;
                    to[0] = to_byte(luma + 1.402F * cr);
                    to[1] = to_byte(luma - 0.344136F * cb - 0.714136F * cr);
                    to[2] = to_byte(luma + 1.772F * cb);
                }
            }
        }
    }
    out = std::move(image);
    return true;
}

} // namespace hammond::ui::detail
