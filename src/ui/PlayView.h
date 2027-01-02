#pragma once

#include "Sheet.h"
#include "hammond/ui/Screen.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace hammond::ui {

// The console itself: a photograph-like plate with every key, drawbar, tablet,
// switch and pedal laid over it in the pose it has now.
class PlayView final : public Screen {
public:
    PlayView(EditorModel& model, Lettering& lettering);

    void render(SoftwareSurface& surface, const Canvas& canvas, bool settle) override;
    Box animate(SoftwareSurface& surface, const Canvas& canvas, double seconds) override;
    void pointer_down(float x, float y) override;
    void pointer_move(float x, float y) override;
    void pointer_up() override;
    void pointer_leave() override;
    void wheel(float x, float y, float notches) override;

private:
    static constexpr std::size_t kKeys = 73; // Twelve preset keys, then C2..C7.
    static constexpr std::size_t kBarCount = 38;
    static constexpr std::size_t kPedals = 25;
    static constexpr std::size_t kTablets = 6;

    enum class Kind : std::uint8_t { None, Key, Pedal, Bar, Tablet, Knob, Toggle, Lever, Pot, Swell };
    struct Part {
        Kind kind{Kind::None};
        std::size_t index{0}; // Keys: manual * kKeys + key.
        [[nodiscard]] bool operator==(const Part&) const noexcept = default;
    };

    // Where every moving part stands, in frames of its artwork.
    struct Pose {
        std::array<std::array<float, kKeys>, 2> keys{};
        std::array<float, kPedals> pedals{};
        std::array<float, kBarCount> bars{};
        std::array<float, kTablets> tablets{};
        std::array<float, 2> toggles{};
        std::array<float, 2> pots{};
        float knob{0.0F};
        float lever{0.0F};
        float swell{0.0F};
        float tag{0.0F}; // Opacity of the value plate.
    };

    void prepare(const Canvas& canvas);
    // Cuts a few more poses for this window size, and lets the artwork go after the last.
    void cut_ahead();
    [[nodiscard]] Pose target() const;
    [[nodiscard]] bool approach(const Pose& goal, float seconds);
    void paint(SoftwareSurface& surface, Box clip);

    [[nodiscard]] int key_frame(const Pose& pose, std::size_t manual, std::size_t key) const noexcept;
    [[nodiscard]] const Sprite& key_sprite(std::size_t manual, std::size_t key, int frame);
    [[nodiscard]] const Sprite& bar_sprite(std::size_t bar, int frame);
    [[nodiscard]] const Sprite& bar_shade(std::size_t bar, int frame);
    [[nodiscard]] const Sprite& pedal_sprite(std::size_t pedal, int frame);
    [[nodiscard]] const Sprite& swell_sprite(int frame);

    [[nodiscard]] Part find(float x, float y);
    [[nodiscard]] std::uint32_t parameter(const Part& part) const noexcept;
    void press(const Part& part, bool down);
    void drag_bar(float y);
    void turn_knob(int by, bool wrap);
    [[nodiscard]] Box tag_box() const noexcept;
    void draw_tag(SoftwareSurface& surface, Box clip);

    [[nodiscard]] std::array<Sheet*, 14> sheets() noexcept;

    Sheet plate_, shade_, bars_, pedals_, swell_, tag_;
    std::array<Sheet, 2> keys_;
    Sheet tabs_left_, tabs_right_, knob_, toggles_, lever_, pots_;
    std::array<std::uint32_t, kBarCount> bar_ids_{};
    std::array<std::uint32_t, kTablets> tablet_ids_{};
    std::array<std::uint32_t, 2> preset_ids_{};
    std::uint32_t swell_id_{0};

    Canvas canvas_{0.0F, 0, 0};
    std::size_t ahead_{0}; // Poses cut so far.
    Pose pose_{};
    Part held_{};
    bool moved_{false};
    float grab_x_{0.0F}, grab_y_{0.0F}, offset_{0.0F};
    double grab_norm_{0.0};
    int grab_step_{0};
    Part tagged_{};        // What the value plate describes.
    float tag_hold_{0.0F}; // Seconds it stays after a wheel notch.
    std::string tag_text_{};
    std::vector<std::uint8_t> light_{}; // Drawbar shadows, gathered before they fall on the panel.
};

} // namespace hammond::ui
