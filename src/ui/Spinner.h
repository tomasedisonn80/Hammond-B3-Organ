#pragma once

#include "Sheet.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace hammond::ui {

// A turning part, photographed at even steps of one repeat of its motion. It is
// drawn as the eye or a shutter has it: the light of every step it swept since
// the last picture, averaged.
class Spinner {
public:
    // Resamples the frames for the window and keeps only the pixels that change.
    void fit(const Pixmap& strip, const Layer& layer, const Canvas& canvas);

    [[nodiscard]] bool empty() const noexcept { return frames_ == 0; }
    [[nodiscard]] Box box() const noexcept { return box_; }
    // Draws the arc between two positions, in frames; any length, either way round.
    void draw(SoftwareSurface& surface, Box clip, double from, double to);

private:
    static constexpr int kRun = 4; // Frames averaged ahead of time for wide arcs.
    struct Span {
        int x0{0};
        int x1{0};
        std::size_t at{0}; // Of its first pixel within a frame.
    };

    [[nodiscard]] const std::uint8_t* frame(int i) const noexcept { return single_.data() + static_cast<std::size_t>(i) * bytes_; }
    [[nodiscard]] const std::uint8_t* run(int i) const noexcept { return runs_.data() + static_cast<std::size_t>(i) * bytes_; }

    Box box_{};
    int frames_{0};
    std::size_t bytes_{0}; // Of one frame: RGB of the changing pixels.
    std::vector<Span> spans_{}; // One for each row.
    std::vector<std::uint8_t> single_{};
    std::vector<std::uint8_t> runs_{};
    std::vector<std::uint32_t> light_{};
};

} // namespace hammond::ui
