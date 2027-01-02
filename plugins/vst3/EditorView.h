#pragma once

#include "hammond/ui/ConsoleEditor.h"
#include "hammond/ui/SoftwareSurface.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "public.sdk/source/common/pluginview.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace hammond::vst3 {

class Controller;

// Native cross-platform VST3 IPlugView wrapping the shared hammond_ui ConsoleEditor
// and SoftwareSurface framebuffer (X11 on Linux, Win32 GDI on Windows, Cocoa NSView on macOS).
//
// The interface is one 16:10 picture. The host may give the window any shape:
// the picture takes the largest 16:10 rectangle that fits and the rest stays dark.
// Window sizes are in host units (points on macOS, pixels elsewhere); the
// surface has as many pixels as the screen shows, up to the artwork's own size.
class EditorView final : public Steinberg::CPluginView,
                         public Steinberg::IPlugViewContentScaleSupport
#if defined(__linux__)
    , public Steinberg::Linux::ITimerHandler
#endif
{
public:
    explicit EditorView(Controller* controller);
    ~EditorView() override;

    Steinberg::tresult PLUGIN_API isPlatformTypeSupported(Steinberg::FIDString type) override;
    Steinberg::tresult PLUGIN_API attached(void* parent, Steinberg::FIDString type) override;
    Steinberg::tresult PLUGIN_API removed() override;
    Steinberg::tresult PLUGIN_API onWheel(float distance) override;
    Steinberg::tresult PLUGIN_API onSize(Steinberg::ViewRect* newSize) override;
    Steinberg::tresult PLUGIN_API canResize() override;
    Steinberg::tresult PLUGIN_API checkSizeConstraint(Steinberg::ViewRect* rect) override;
    Steinberg::tresult PLUGIN_API setContentScaleFactor(ScaleFactor factor) override;

#if defined(__linux__)
    // X11 events are handled on the host's UI thread through its run loop.
    void PLUGIN_API onTimer() override;
#endif
    DEFINE_INTERFACES
        DEF_INTERFACE(Steinberg::IPlugViewContentScaleSupport)
#if defined(__linux__)
        DEF_INTERFACE(Steinberg::Linux::ITimerHandler)
#endif
    END_DEFINE_INTERFACES(Steinberg::CPluginView)
    REFCOUNT_METHODS(Steinberg::CPluginView)

    void notify_state_changed();
    void render_now();

    // Platform hooks invoked by native OS window callbacks (Win32/Cocoa/X11).
    // Positions are in window units. Moves come with and without a button held.
    void handle_mouse_down(float x, float y);
    void handle_mouse_move(float x, float y);
    void handle_mouse_up(float x, float y);
    void handle_mouse_leave();
    void handle_mouse_wheel(float notches);
    // One animation frame: rotors, meters and keys. Runs about 60 times a second.
    void handle_tick();
    // Screen pixels per window unit (2 on a Retina display).
    void handle_backing_scale(float scale);

    [[nodiscard]] const hammond::ui::SoftwareSurface& surface() const noexcept { return surface_; }
    [[nodiscard]] std::mutex& render_mutex() noexcept { return mutex_; }
    // Where the picture sits in the window, in window units.
    [[nodiscard]] hammond::ui::Rect picture() const noexcept { return picture_; }

private:
    void sync_from_controller();
    [[nodiscard]] LiveTelemetry fresh_telemetry(double seconds);
    template <typename Action> void interact(Action&& action);
    void refresh_user_presets(const std::string& active);
    // Fits the picture to the window; true when the surface changed size.
    bool fit_picture();
    void repaint();
    void present_all();
    // `area` is in surface pixels.
    void present(const hammond::ui::Rect& area);
    void platform_attach(void* parent);
    void platform_detach();
    void platform_resize(int width, int height);
    // `area` is in window units.
    void platform_present(const hammond::ui::Rect& area);

    Controller* controller_{nullptr};
    hammond::ui::ConsoleEditor editor_{};
    hammond::ui::SoftwareSurface surface_{};
    std::mutex mutex_{};
    struct PlatformState;
    std::unique_ptr<PlatformState> platform_;
    int width_{1280};
    int height_{800};
    float content_scale_{1.0F};
    float backing_scale_{1.0F};
    hammond::ui::Rect picture_{0.0F, 0.0F, 1280.0F, 800.0F};
    std::chrono::steady_clock::time_point last_tick_{};
    std::uint32_t last_blocks_{0};
    double stale_seconds_{1.0};
    float wheel_{0.0F}; // Part of a notch still to be turned.
    bool attached_{false};
    bool ticking_{false}; // A timer calls handle_tick().
    bool interacting_{false};
};

} // namespace hammond::vst3
