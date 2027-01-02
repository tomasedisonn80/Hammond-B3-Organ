#pragma once

#include "PartsScreen.h"
#include "Spinner.h"

#include <array>
#include <cstddef>
#include <future>
#include <memory>

namespace hammond::ui {

// The open Leslie with its microphones, beside the rack of outboard gear. Its
// rotors turn at the speed and angle the sound has.
class RotaryView final : public PartsScreen {
public:
    RotaryView(EditorModel& model, Lettering& lettering);

private:
    enum Extra : int { LeftMic = 0, RightMic = 1 };

    // Every position of both rotors, resampled for one window size.
    struct Reels {
        Canvas canvas{};
        std::array<Spinner, 2> rotors{}; // Horn, drum.
    };
    // One rotor as it is drawn.
    struct Rotor {
        double turns{0.0};  // Where it stands.
        double hz{0.0};     // How fast it is seen to turn.
        double from{0.0};   // The arc on screen, in frames.
        double to{0.0};
        bool fresh{false};  // New pictures of it have arrived.
    };
    // A moving-coil needle: it overshoots a little and takes a third of a second.
    struct Needle {
        float at{0.0F};
        float speed{0.0F};
    };
    struct Mic {
        Sprite body{};
        Sprite pole{};
        float x{0.0F}; // The swivel, in logical pixels.
        float y{0.0F};
    };

    void prepare() override;
    void rest() override { mic_art_.reset(); }
    void settle() override;
    void advance(float seconds, Patches& dirty) override;
    void draw_under(SoftwareSurface& surface, Box clip) override;
    void draw_over(SoftwareSurface& surface, Box clip) override;
    [[nodiscard]] int find_extra(float x, float y) override;
    void grab_extra(int extra, float x, float y) override;
    void drag_extra(int extra, float x, float y) override;
    void drop_extra(int extra) override;
    void roll_extra(int extra, int by) override;
    void hover(float x, float y) override;
    void unhover() override { pointed_ = kNone; }

    [[nodiscard]] static std::unique_ptr<Reels> read_reels(Canvas canvas);
    // True when the picture of it changes.
    [[nodiscard]] static bool turn(Rotor& rotor, double target_hz, double heard_turns, bool heard, double frames_per_turn, double seconds);
    void fetch_reels();
    void stand(std::size_t rotor, double turns);
    void place_mics();
    void tag_mic(std::size_t side, std::uint32_t parameter);
    [[nodiscard]] Box mic_box(std::size_t side) const noexcept;

    std::array<Rotor, 2> rotors_{};
    std::unique_ptr<Reels> reels_{};
    std::future<std::unique_ptr<Reels>> coming_{};
    std::array<Sheet, 2> meters_{Sheet("rotary.needle.vu_left"), Sheet("rotary.needle.vu_right")};
    std::array<Needle, 2> needles_{};
    std::array<int, 2> needle_frames_{};
    std::array<Mic, 2> mics_{};
    std::shared_ptr<const Pixmap> mic_art_{};
    float spread_{0.0F};   // As drawn.
    float distance_{0.0F};
    float placed_spread_{-1.0F};
    float placed_distance_{-1.0F};
    Canvas placed_canvas_{};

    std::uint32_t last_blocks_{0};
    double last_angle_{0.0};
    float silence_{0.0F}; // Seconds since the engine last said anything new.

    std::uint32_t dragged_{0}; // Parameter the grabbed microphone is changing.
    float grab_x_{0.0F};
    float grab_y_{0.0F};
    float grab_dx_{0.0F};
    float grab_dy_{0.0F};
    int pointed_{kNone}; // Rotor under the pointer.
    float pointed_for_{0.0F};
};

} // namespace hammond::ui
