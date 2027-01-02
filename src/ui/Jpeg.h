#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace hammond::ui::detail {

// Baseline JPEG, exactly as tools/ui3d/artfile.py writes it: 8 bits, Huffman
// coded, one or three components without chroma subsampling. Files with a
// restart marker after every row of blocks can be read from any row on.
class Jpeg {
public:
    // Reads the tables. False when the file is not of this kind. The data must outlive the object.
    [[nodiscard]] bool open(std::span<const std::uint8_t> file);

    [[nodiscard]] int width() const noexcept { return width_; }
    [[nodiscard]] int height() const noexcept { return height_; }
    [[nodiscard]] bool any_row() const noexcept { return !starts_.empty(); }
    // Writes pixel rows [y0, y1) as opaque RGBA. y0 must be 0 unless any_row().
    [[nodiscard]] bool read(int y0, int y1, std::uint8_t* rgba) const;

private:
    struct Huffman {
        std::array<std::uint8_t, 256> symbols{};
        std::array<std::int32_t, 18> max_code{}; // Exclusive bound, left-aligned to 16 bits.
        std::array<std::int32_t, 17> offset{};
        std::array<std::int16_t, 512> fast{};    // symbol << 4 | length for codes of up to 9 bits.
        bool valid{false};

        [[nodiscard]] bool build(const std::uint8_t* counts, const std::uint8_t* values, int total) noexcept;
    };
    struct Component {
        std::uint8_t id{0};
        std::size_t quant{0};
        std::size_t dc{0};
        std::size_t ac{0};
    };
    class Bits;

    [[nodiscard]] bool find_rows(int interval);
    [[nodiscard]] bool read_band(int y0, int y1, std::uint8_t* rgba) const noexcept;
    [[nodiscard]] bool read_blocks(Bits& bits, std::array<std::int32_t, 3>& previous, int by, int y0, int y1,
                                   std::uint8_t* rgba) const noexcept;

    std::span<const std::uint8_t> file_{};
    std::array<std::array<float, 64>, 4> quant_{};
    std::array<Huffman, 4> dc_{};
    std::array<Huffman, 4> ac_{};
    std::array<Component, 3> components_{};
    std::size_t count_{0};
    int width_{0};
    int height_{0};
    std::size_t scan_{0};               // Where the picture data begins,
    std::vector<std::size_t> starts_{}; // and each row of blocks in it, when they are marked.
};

} // namespace hammond::ui::detail
