#pragma once

#include "hammond/LiveTelemetry.h"
#include "hammond/ui/EditorModel.h"
#include "hammond/ui/SoftwareSurface.h"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace hammond::ui {

// The instrument's interface, drawn on a SoftwareSurface for the plugin and the
// standalone alike. The picture is 1280 x 800 logical pixels at any scale; a
// surface of another shape shows it centred on black.
//
// A host with a timer calls render() once per size and then only animate().
// Without one, render() after each change shows every part already in place.
class ConsoleEditor {
public:
    ConsoleEditor();
    ~ConsoleEditor();
    ConsoleEditor(const ConsoleEditor&) = delete;
    ConsoleEditor& operator=(const ConsoleEditor&) = delete;

    void set_callbacks(EditorCallbacks callbacks);
    void set_state(const ProductionControls& controls, const RotorTelemetry& telemetry) noexcept;
    void set_live(const LiveTelemetry& live) noexcept;
    void set_active_preset(std::size_t index) noexcept;
    void set_tab(EditorTab tab) noexcept;
    // Names shown in the "User" preset category; `active` titles the header.
    void set_user_presets(std::vector<std::string> names, std::string active = {});
    [[nodiscard]] EditorTab tab() const noexcept;

    // Paints everything.
    void render(SoftwareSurface& surface) noexcept;
    // Advances moving parts by `seconds`, repaints what moved and returns that
    // area; empty when the surface is unchanged.
    Rect animate(SoftwareSurface& surface, double seconds) noexcept;

    // Pointer positions are in pixels of a surface of this size. Moves count
    // without a button too, and a wheel turns what the pointer was last over.
    void mouse_down(float x, float y, int width, int height);
    void mouse_move(float x, float y, int width, int height);
    void mouse_up(float x, float y, int width, int height);
    void mouse_leave();
    void mouse_wheel(float delta_y);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hammond::ui
