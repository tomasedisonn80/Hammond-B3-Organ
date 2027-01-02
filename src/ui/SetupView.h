#pragma once

#include "PartsScreen.h"
#include "Spinner.h"

#include <array>

namespace hammond::ui {

// Behind the console: the tonewheel generator and the preamplifier over the
// service panel that adjusts them.
class SetupView final : public PartsScreen {
public:
    SetupView(EditorModel& model, Lettering& lettering);

private:
    enum Extra : int { Hundreds = 0, Tens = 1, Units = 2, Split = 3 };

    void prepare() override;
    void rest() override;
    void settle() override;
    void advance(float seconds, Patches& dirty) override;
    void draw_under(SoftwareSurface& surface, Box clip) override;
    void draw_over(SoftwareSurface& surface, Box clip) override;
    [[nodiscard]] int find_extra(float x, float y) override;
    void grab_extra(int extra, float x, float y) override;
    void drag_extra(int extra, float x, float y) override;
    void drop_extra(int extra) override;
    void roll_extra(int extra, int by) override;

    [[nodiscard]] int serial() const noexcept;
    [[nodiscard]] int split_note() const noexcept;
    void dial_serial(int to);
    [[nodiscard]] std::array<int, 3> wheel_frames() const noexcept;
    [[nodiscard]] Sprite cursor_sprite();

    Spinner generator_{};
    Canvas fitted_{};
    double turned_{0.0}; // Frames of the generator's loop.
    double arc_{0.0};    // Swept since the last picture.
    float speed_{0.0F};  // 0 stopped, 1 synchronous.
    float heat_{0.0F};   // Of the valves, 0 cold.
    float serial_{0.0F}; // As the wheels stand; whole numbers at rest.
    std::array<Sheet, 3> wheels_{Sheet("service.digit.0"), Sheet("service.digit.1"), Sheet("service.digit.2")};
    std::array<int, 3> wheel_frames_{};
    Sheet valves_{"service.valves"};
    Sheet cursor_{"service.cursor"};
    float cursor_x_{0.0F}; // Logical pixels.
    float grab_x_{0.0F};
    float grab_y_{0.0F};
    int grab_serial_{0};
    bool dragged_{false};
};

} // namespace hammond::ui
