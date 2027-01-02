#pragma once

#include "Sheet.h"
#include "hammond/ui/Screen.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hammond::ui {

// Areas to paint again. Overlapping ones are joined, so nothing is painted twice.
class Patches {
public:
    explicit Patches(Box limit) : limit_(limit) {}
    void add(Box b);
    [[nodiscard]] const std::vector<Box>& boxes() const noexcept { return boxes_; }

private:
    Box limit_;
    std::vector<Box> boxes_{};
};

// A page made of a photographed plate and parts that turn, throw or slide on it.
class PartsScreen : public Screen {
public:
    void render(SoftwareSurface& surface, const Canvas& canvas, bool settle) final;
    Box animate(SoftwareSurface& surface, const Canvas& canvas, double seconds) final;
    void pointer_down(float x, float y) final;
    void pointer_move(float x, float y) final;
    void pointer_up() final;
    void pointer_leave() final;
    void wheel(float x, float y, float notches) final;

protected:
    enum class Grip : std::uint8_t {
        Dial,   // Turns with the pointer's height.
        Stops,  // Three positions, by its lettering or by dragging round.
        Switch, // Over and back.
        Throw,  // A lever with three positions, left to right.
    };
    struct Control {
        std::uint32_t id{0};
        std::string_view art{};  // Its poses, one file.
        Layer strip{};
        Grip grip{Grip::Dial};
        float room{0.0F};        // Logical pixels around it that also answer: its lettering.
    };
    static constexpr int kNone = -1;

    PartsScreen(EditorModel& model, Lettering& lettering, std::string_view plate, std::vector<Control> controls);

    // What a page has besides its controls. Extras are numbered by the page.
    virtual void prepare() {}                                            // The window may have changed size.
    virtual void rest() {}                                               // Nothing has moved for a while: let artwork go.
    virtual void settle() {}                                             // Jump to where things belong.
    virtual void advance(float /*seconds*/, Patches& /*dirty*/) {}       // Move, and say what changed.
    virtual void draw_under(SoftwareSurface& /*surface*/, Box /*clip*/) {} // On the plate, below the controls.
    virtual void draw_over(SoftwareSurface& /*surface*/, Box /*clip*/) {}
    [[nodiscard]] virtual int find_extra(float /*x*/, float /*y*/) { return kNone; }
    virtual void grab_extra(int /*extra*/, float /*x*/, float /*y*/) {}
    virtual void drag_extra(int /*extra*/, float /*x*/, float /*y*/) {}
    virtual void drop_extra(int /*extra*/) {}
    virtual void roll_extra(int /*extra*/, int /*by*/) {}
    virtual void hover(float /*x*/, float /*y*/) {} // No button held.
    virtual void unhover() {}

    // Hangs the brass value tag over a place for `seconds`, or while `hold` is set.
    void show_tag(std::string text, Box over, float seconds = 1.1F);
    void drop_tag() noexcept { tag_hold_ = 0.0F; }
    [[nodiscard]] int held_extra() const noexcept { return held_extra_; }
    // Frame a control shows now.
    [[nodiscard]] float pose(std::size_t control) const noexcept { return poses_[control]; }
    [[nodiscard]] Box art_box(const Box& b) const noexcept;
    // A setting in the units its scale is lettered in.
    [[nodiscard]] static std::string reading(std::uint32_t id, double norm);

    // Moves `at` towards `to` by at most `step`; true while it moves.
    static bool approach(float& at, float to, float step) noexcept;

    Canvas canvas_{};

private:
    void paint(SoftwareSurface& surface, Box clip);
    void fit(const Canvas& canvas);
    void read_artwork();
    [[nodiscard]] float goal(std::size_t control) const noexcept;
    [[nodiscard]] int find(float x, float y) const noexcept;
    void tag_control(std::size_t control);
    [[nodiscard]] Box tag_box() const noexcept;
    void draw_tag(SoftwareSurface& surface, Box clip);
    void turn_stop(std::size_t control, int by, bool wrap);

    Sheet plate_;
    std::vector<Control> controls_;
    std::vector<Sheet> sheets_;
    std::vector<float> poses_;
    float idle_{0.0F}; // Seconds since a control last moved.
    bool opened_{false};
    int held_{kNone};
    int held_extra_{kNone};
    bool moved_{false};
    float grab_x_{0.0F};
    float grab_y_{0.0F};
    double grab_norm_{0.0};
    int last_pressed_{kNone};
    std::chrono::steady_clock::time_point last_press_{};

    Sheet tag_;
    Box tag_size_{};
    Box tag_over_{}; // On the artwork.
    std::string tag_text_{};
    std::string tag_painted_{};
    Box tag_painted_box_{};
    float tag_hold_{0.0F};
    float tag_shown_{0.0F};
};

} // namespace hammond::ui
