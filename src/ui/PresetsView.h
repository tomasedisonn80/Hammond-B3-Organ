#pragma once

#include "Sheet.h"
#include "hammond/ui/Screen.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hammond::ui {

// The registration ledger on the music rest. Every factory preset is a typed
// line in the book, the player's own are typed on the pad beside it, and a
// brass line guide lies over the one in use.
class PresetsView final : public Screen {
public:
    PresetsView(EditorModel& model, Lettering& lettering);

    void render(SoftwareSurface& surface, const Canvas& canvas, bool settle) override;
    Box animate(SoftwareSurface& surface, const Canvas& canvas, double seconds) override;
    void pointer_down(float x, float y) override;
    void pointer_move(float x, float y) override;
    void pointer_up() override;
    void wheel(float x, float y, float notches) override;

private:
    enum Leaf : int { Nowhere = -1, Left = 0, Right = 1, Pad = 2 };
    struct Place {
        int leaf{Nowhere};
        float y{0.0F}; // Middle of the line, logical.
    };

    void fit(const Canvas& canvas);
    void paint(SoftwareSurface& surface, Box clip);
    [[nodiscard]] Place in_use() const noexcept;
    [[nodiscard]] Box guide_box();
    [[nodiscard]] Sprite guide_sprite();
    void scroll(int lines);
    void type_pad();
    [[nodiscard]] Sprite type(std::string_view text, float x, float y);

    Canvas canvas_{};
    Sheet plate_{"book.plate"};
    Sheet save_{"book.save"};
    Sheet guide_{"book.guide"};

    int letters_width_{0};
    int letters_height_{0};
    std::vector<std::uint8_t> letters_{};
    std::vector<std::string> typed_names_{}; // What typed_ shows.
    int typed_from_{-1};
    std::vector<Sprite> typed_{};

    std::size_t seen_users_{0};
    std::string seen_active_{};
    int first_{0}; // Saved preset on the pad's top line.
    Place guide_at_{};
    float guide_shown_{0.0F};
    float key_{0.0F}; // SAVE, 0 up to 1 down.
    bool pressing_{false};
    bool on_key_{false};
};

} // namespace hammond::ui
