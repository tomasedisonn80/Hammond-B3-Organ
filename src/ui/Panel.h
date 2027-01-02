#pragma once

#include "hammond/ui/Screen.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace hammond::ui {

inline constexpr Color kBgDark{20, 21, 20, 255};
inline constexpr Color kWalnutTop{88, 52, 30, 255};
inline constexpr Color kWalnutBot{46, 26, 15, 255};
inline constexpr Color kPanelTop{40, 39, 36, 255};
inline constexpr Color kPanelBot{24, 24, 23, 255};
inline constexpr Color kPanelBorder{84, 72, 54, 255};
inline constexpr Color kBrass{218, 184, 118, 255};
inline constexpr Color kIvory{242, 232, 209, 255};
inline constexpr Color kMuted{162, 154, 138, 255};
inline constexpr Color kAmber{235, 169, 73, 255};
inline constexpr Color kCyan{130, 214, 208, 255};
inline constexpr Color kGreen{128, 198, 134, 255};
inline constexpr Color kRed{218, 102, 86, 255};
inline constexpr Color kBrownCap{129, 77, 43, 255};
inline constexpr Color kBlackCap{34, 33, 30, 255};


// A page drawn from flat shapes, with its controls found by rectangle.
class Panel : public Screen {
public:
    using Screen::Screen;

    void render(SoftwareSurface& surface, const Canvas& canvas, bool settle) override;
    Box animate(SoftwareSurface& surface, const Canvas& canvas, double seconds) override;
    void pointer_down(float x, float y) override;
    void pointer_move(float x, float y) override;
    void pointer_up() override;
    void wheel(float x, float y, float notches) override;

protected:
    struct ControlHit {
        Rect bounds{};
        std::uint32_t param_id{0};
        bool is_toggle{false};
        bool is_stepped{false};
        bool is_vertical{false};
        std::uint32_t steps{0};
        double fixed_value{-1.0}; // >=0 means clicking sets exact normalized value
        int action_kind{0};       // 0 = parameter, others belong to the page
        int action_arg{0};
        int action_arg2{0};
    };

    // Lays the page out in surface pixels, and draws it when `s` is given.
    virtual void layout(SoftwareSurface* s, Rect area) = 0;
    virtual void action(const ControlHit&) {}
    virtual void scroll(int) {}
    [[nodiscard]] virtual bool moving() const { return false; }

    void draw_knob(SoftwareSurface* s, Rect bounds, std::string_view label,
                   std::uint32_t param_id, double norm, std::string_view val_text);
    void draw_toggle(SoftwareSurface* s, Rect bounds, std::string_view label,
                     std::uint32_t param_id, bool active);
    void draw_selector(SoftwareSurface* s, Rect bounds, std::string_view label,
                       std::uint32_t param_id, std::uint32_t steps, double norm,
                       std::string_view val_text);

    std::vector<ControlHit> hits_{};

private:
    void paint(SoftwareSurface* s);

    Canvas canvas_{};
    bool dragging_{false};
    ControlHit drag_hit_{};
    float drag_start_y_{0.0F};
    double drag_start_norm_{0.0};
};

} // namespace hammond::ui
