#pragma once

#include "RegistrationBrowserModel.h"

#include <cstddef>

namespace hammond::standalone {

class Drawing;

// Main-thread paint of one copied browser view. The model's layout is the
// complete paint/hit geometry; this function performs no storage or sound work.
void paint_registration_browser(Drawing& drawing,
                                const RegistrationBrowserLayout& layout,
                                const RegistrationBrowserViewState& view,
                                UiPresentation presentation);

// Uses exactly the Name field's painted font, inset and caret-following scroll.
// Pass the returned byte offset to RegistrationBrowserModel::pointer. The
// admitted draft alphabet is ASCII, so every byte is one editable character.
[[nodiscard]] std::size_t browser_name_byte_at(
    Drawing& drawing, const RegistrationBrowserLayout& layout,
    const RegistrationBrowserViewState& view, float x);

} // namespace hammond::standalone
