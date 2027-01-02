#pragma once

#include "hammond/ui/Art.h"
#include "hammond/ui/SoftwareSurface.h"

#include <cstdint>
#include <map>
#include <string_view>
#include <tuple>
#include <vector>

namespace hammond::ui {

// The routed lettering of the panels, for text that changes while playing.
// Sizes and positions are surface pixels. ASCII plus the drawbar fractions.
class Lettering {
public:
    enum class Cut : std::uint8_t { Regular = 0, Narrow = 1, Wide = 2 };

    struct Style {
        float cap{10.0F};      // Height of a capital.
        Cut cut{Cut::Regular};
        float tracking{0.0F};  // Extra space after each letter, in cap heights.
    };

    Lettering();

    [[nodiscard]] float width(std::string_view text, const Style& style) const noexcept;
    void draw(SoftwareSurface& surface, std::string_view text, float x, float baseline,
              const Style& style, Color color, Box clip);
    // Centred on `middle`, narrowed then shrunk to stay within `room`.
    void draw_centered(SoftwareSurface& surface, std::string_view text, float middle, float baseline,
                       Style style, Color color, Box clip, float room = 1.0e9F);

private:
    struct Stamp {
        int x{0};
        int y{0};
        int width{0};
        int height{0};
        std::vector<std::uint8_t> cover{};
    };
    using Key = std::tuple<std::size_t, int, int, int>; // glyph, size, x phase, y phase

    [[nodiscard]] const Stamp& stamp(const Key& key);

    int atlas_width_{0};
    int atlas_height_{0};
    std::vector<std::uint8_t> atlas_{};
    std::map<Key, Stamp> stamps_{};
};

} // namespace hammond::ui
