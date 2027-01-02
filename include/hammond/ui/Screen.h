#pragma once

#include "hammond/ui/Art.h"
#include "hammond/ui/EditorModel.h"
#include "hammond/ui/Lettering.h"
#include "hammond/ui/SoftwareSurface.h"

#include <algorithm>
#include <cmath>

namespace hammond::ui {

// Where the 1280 x 800 picture lies on a surface.
struct Canvas {
    float scale{1.0F}; // Surface pixels per logical pixel.
    int x{0};
    int y{0};

    [[nodiscard]] static Canvas fit(int width, int height) noexcept {
        Canvas c;
        c.scale = std::max(0.05F, std::min(static_cast<float>(width) / static_cast<float>(kCanvasWidth),
                                           static_cast<float>(height) / static_cast<float>(kCanvasHeight)));
        c.x = static_cast<int>(std::lround((static_cast<float>(width) - c.scale * static_cast<float>(kCanvasWidth)) * 0.5F));
        c.y = static_cast<int>(std::lround((static_cast<float>(height) - c.scale * static_cast<float>(kCanvasHeight)) * 0.5F));
        return c;
    }
    // Every surface pixel a logical rectangle touches.
    [[nodiscard]] Box box(const Rect& r) const noexcept {
        return {x + static_cast<int>(std::floor(r.x * scale)), y + static_cast<int>(std::floor(r.y * scale)),
                x + static_cast<int>(std::ceil((r.x + r.w) * scale)), y + static_cast<int>(std::ceil((r.y + r.h) * scale))};
    }
    [[nodiscard]] bool operator==(const Canvas&) const noexcept = default;
};

// One page of the editor: everything below the header. Pointer positions are
// logical, and keep arriving after a press until the release, even outside.
class Screen {
public:
    Screen(EditorModel& model, Lettering& lettering) : model_(model), lettering_(lettering) {}
    virtual ~Screen() = default;
    Screen(const Screen&) = delete;
    Screen& operator=(const Screen&) = delete;

    // Paints the whole page. With `settle`, moving parts jump to where they belong.
    virtual void render(SoftwareSurface& surface, const Canvas& canvas, bool settle) = 0;
    // Advances moving parts by `seconds` over a surface this page last painted,
    // repaints what changed and returns it. Called about 60 times a second.
    virtual Box animate(SoftwareSurface& surface, const Canvas& canvas, double seconds) = 0;

    virtual void pointer_down(float x, float y) = 0;
    virtual void pointer_move(float x, float y) = 0; // Also without a button held.
    virtual void pointer_up() = 0;
    virtual void pointer_leave() {}
    virtual void wheel(float x, float y, float notches) = 0;

protected:
    EditorModel& model_;
    Lettering& lettering_;
};

} // namespace hammond::ui
