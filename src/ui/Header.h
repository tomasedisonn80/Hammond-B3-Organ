#pragma once

#include "Sheet.h"
#include "hammond/ui/Screen.h"

#include <string>

namespace hammond::ui {

// The organ's lid across the top of every screen: the preset card, its two
// buttons and the four interlocked screen keys.
class Header {
public:
    Header(EditorModel& model, Lettering& lettering);

    void paint(SoftwareSurface& surface, const Canvas& canvas);
    // Repaints if anything on it changed since the last paint.
    Box animate(SoftwareSurface& surface, const Canvas& canvas);
    void pointer_down(float x, float y);
    void pointer_up() noexcept { pressed_ = -1; }
    void wheel(float x, float y, float notches);

private:
    EditorModel& model_;
    Lettering& lettering_;
    Sheet lid_, screens_, nav_;
    int pressed_{-1}; // 0 previous, 1 next.
    int painted_pressed_{-1};
    EditorTab painted_tab_{EditorTab::Play};
    std::string painted_name_{};
};

} // namespace hammond::ui
