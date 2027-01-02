#pragma once

#include "Sheet.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace hammond::ui {

// A turning part, photographed at even steps of one repeat of its motion: once
// standing at each step, and once smeared over the whole step. It is drawn as
// the eye or a shutter has it, with the light of everything it swept since the
// last picture averaged.
class Spinner {
public:
    // Resamples both strips for the window and keeps only the pixels that change.
    void fit(const Pixmap& still, const Pixmap& swept, const Layer& layer, const Canvas& canvas);

    [[nodiscard]] bool empty() const noexcept { return frames_ == 0; }
    [[nodiscard]] Box box() const noexcept { return box_; }
    // Draws the arc between two positions, in frames; any length, either way round.
    void draw(SoftwareSurface& surface, Box clip, double from, double to);

private:
    static constexpr int kRun = 4; // Frames averaged ahead of time for wide arcs.
    // Pixels are kept as brightness and, for each pair, colour: two bytes each.
    struct Span {
        int x0{0}; // Within the box; an even number of pixels wide.
        int x1{0};
        std::size_t at{0}; // Of its first byte within a frame: brightness, then colour.
    };
    struct Tap {
        const std::uint8_t* from{nullptr};
        std::uint32_t weight{0};
    };

    void find_spans(const Pixmap& still, const Layer& layer, const Canvas& canvas);
    void store(const Sprite& picture, std::uint8_t* to) const;
    void gather(const std::vector<std::uint8_t>& set, int step, double begin, double end, double share);

    Box box_{};
    int frames_{0};
    std::size_t bytes_{0}; // Of one frame.
    std::vector<Span> spans_{}; // One for each row.
    std::vector<std::uint8_t> still_{};
    std::vector<std::uint8_t> swept_{};
    std::vector<std::uint8_t> runs_{};
    std::vector<Tap> taps_{};
    std::vector<std::uint32_t> light_{};
};

} // namespace hammond::ui
