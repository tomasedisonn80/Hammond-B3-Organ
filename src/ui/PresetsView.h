#pragma once

#include "Panel.h"

namespace hammond::ui {

class PresetsView final : public Panel {
public:
    using Panel::Panel;

private:
    void layout(SoftwareSurface* s, Rect area) override;
    void action(const ControlHit& hit) override;
    void scroll(int rows) override { preset_scroll_ = std::max(0, preset_scroll_ + rows); }

    int selected_category_{0}; // 0 = All
    int preset_scroll_{0};
};

} // namespace hammond::ui
