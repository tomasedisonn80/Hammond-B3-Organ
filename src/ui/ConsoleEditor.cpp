#include "hammond/ui/ConsoleEditor.h"

#include "Header.h"
#include "PlayView.h"
#include "PresetsView.h"
#include "RotaryView.h"
#include "SetupView.h"

#include <algorithm>
#include <array>
#include <utility>

namespace hammond::ui {

struct ConsoleEditor::Impl {
    EditorModel model{};
    Lettering lettering{};
    Header header{model, lettering};
    // In the order of EditorTab.
    std::array<std::unique_ptr<Screen>, 4> screens{
        std::make_unique<PlayView>(model, lettering), std::make_unique<RotaryView>(model, lettering),
        std::make_unique<SetupView>(model, lettering), std::make_unique<PresetsView>(model, lettering)};
    Canvas canvas{};
    EditorTab painted{EditorTab::Play};
    int painted_width{0};
    int painted_height{0};
    bool animated{false};
    bool on_header{false}; // The button went down on the header.
    float x{0.0F};
    float y{0.0F};

    [[nodiscard]] Screen& screen() { return *screens[static_cast<std::size_t>(model.tab)]; }

    void paint(SoftwareSurface& surface, bool settle) {
        canvas = Canvas::fit(surface.width(), surface.height());
        painted = model.tab;
        painted_width = surface.width();
        painted_height = surface.height();
        if (canvas.x != 0 || canvas.y != 0) surface.clear({0, 0, 0, 255});
        header.paint(surface, canvas);
        screen().render(surface, canvas, settle);
    }

    void locate(float px, float py, int width, int height) {
        canvas = Canvas::fit(width, height);
        x = (px - static_cast<float>(canvas.x)) / canvas.scale;
        y = (py - static_cast<float>(canvas.y)) / canvas.scale;
    }
};

ConsoleEditor::ConsoleEditor() : impl_(std::make_unique<Impl>()) {}
ConsoleEditor::~ConsoleEditor() = default;

void ConsoleEditor::set_callbacks(EditorCallbacks callbacks) { impl_->model.callbacks = std::move(callbacks); }

void ConsoleEditor::set_state(const ProductionControls& controls, const RotorTelemetry& telemetry) noexcept {
    impl_->model.controls = controls;
    impl_->model.live.rotor = telemetry;
}

void ConsoleEditor::set_live(const LiveTelemetry& live) noexcept { impl_->model.live = live; }

void ConsoleEditor::set_active_preset(std::size_t index) noexcept {
    if (index < kFactoryPresetCount) impl_->model.active_preset = index;
}

void ConsoleEditor::set_tab(EditorTab tab) noexcept { impl_->model.tab = tab; }

void ConsoleEditor::set_user_presets(std::vector<std::string> names, std::string active) {
    impl_->model.user_presets = std::move(names);
    impl_->model.active_user = std::move(active);
}

EditorTab ConsoleEditor::tab() const noexcept { return impl_->model.tab; }

void ConsoleEditor::render(SoftwareSurface& surface) noexcept {
    try {
        impl_->paint(surface, !impl_->animated || impl_->painted != impl_->model.tab);
    } catch (...) { // Out of memory: keep the last picture.
    }
}

Rect ConsoleEditor::animate(SoftwareSurface& surface, double seconds) noexcept {
    try {
        Impl& m = *impl_;
        m.animated = true;
        if (m.painted != m.model.tab || m.painted_width != surface.width() || m.painted_height != surface.height()) {
            m.paint(surface, true);
            return whole(surface).rect();
        }
        const Box moved = m.screen().animate(surface, m.canvas, std::clamp(seconds, 0.0, 0.1));
        return moved.joined(m.header.animate(surface, m.canvas)).clipped(whole(surface)).rect();
    } catch (...) {
        return {};
    }
}

void ConsoleEditor::mouse_down(float x, float y, int width, int height) {
    Impl& m = *impl_;
    m.locate(x, y, width, height);
    m.on_header = m.y < kHeaderHeight;
    if (m.on_header) m.header.pointer_down(m.x, m.y);
    else m.screen().pointer_down(m.x, m.y);
}

void ConsoleEditor::mouse_move(float x, float y, int width, int height) {
    Impl& m = *impl_;
    m.locate(x, y, width, height);
    if (!m.on_header) m.screen().pointer_move(m.x, m.y);
}

void ConsoleEditor::mouse_up(float, float, int, int) {
    Impl& m = *impl_;
    m.on_header = false;
    m.header.pointer_up();
    // Whichever screen took the press gets the release, even if the page has changed.
    for (const auto& screen : m.screens) screen->pointer_up();
}

void ConsoleEditor::mouse_leave() {
    if (!impl_->on_header) impl_->screen().pointer_leave();
}

void ConsoleEditor::mouse_wheel(float delta_y) {
    Impl& m = *impl_;
    if (m.y < kHeaderHeight) m.header.wheel(m.x, m.y, delta_y);
    else m.screen().wheel(m.x, m.y, delta_y);
}

} // namespace hammond::ui
