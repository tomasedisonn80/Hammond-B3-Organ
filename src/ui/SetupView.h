#pragma once

#include "Panel.h"

namespace hammond::ui {

class SetupView final : public Panel {
public:
    using Panel::Panel;

private:
    void layout(SoftwareSurface* s, Rect area) override;
};

} // namespace hammond::ui
