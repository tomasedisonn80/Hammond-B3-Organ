#pragma once

#include "Panel.h"

namespace hammond::ui {

class RotaryView final : public Panel {
public:
    using Panel::Panel;

private:
    void layout(SoftwareSurface* s, Rect area) override;
    [[nodiscard]] bool moving() const override { return true; }
};

} // namespace hammond::ui
