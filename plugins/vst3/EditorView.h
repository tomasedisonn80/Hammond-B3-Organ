#pragma once

#include "hammond/ui/ConsoleEditor.h"
#include "hammond/ui/SoftwareSurface.h"
#include "pluginterfaces/gui/iplugview.h"
#include "public.sdk/source/common/pluginview.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace hammond::vst3 {

class Controller;

// Native cross-platform VST3 IPlugView wrapping the shared hammond_ui ConsoleEditor
// and SoftwareSurface framebuffer (X11 on Linux, Win32 GDI on Windows, Cocoa NSView on macOS).
class EditorView final : public Steinberg::CPluginView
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

#if defined(__linux__)
    // X11 events are handled on the host's UI thread through its run loop.
    void PLUGIN_API onTimer() override;
    DEFINE_INTERFACES
        DEF_INTERFACE(Steinberg::Linux::ITimerHandler)
    END_DEFINE_INTERFACES(Steinberg::CPluginView)
    REFCOUNT_METHODS(Steinberg::CPluginView)
#endif

    void notify_state_changed();
    void render_now();

    // Platform hooks invoked by native OS window callbacks (Win32/Cocoa/X11).
    void handle_mouse_down(float x, float y);
    void handle_mouse_move(float x, float y);
    void handle_mouse_up(float x, float y);
    void handle_mouse_wheel(float delta);
    [[nodiscard]] const hammond::ui::SoftwareSurface& surface() const noexcept { return surface_; }
    [[nodiscard]] std::mutex& render_mutex() noexcept { return mutex_; }

private:
    void sync_from_controller();
    template <typename Action> void interact(Action&& action);
    void refresh_user_presets(const std::string& active);
    void platform_attach(void* parent);
    void platform_detach();
    void platform_resize(int width, int height);
    void platform_present();

    Controller* controller_{nullptr};
    hammond::ui::ConsoleEditor editor_{};
    hammond::ui::SoftwareSurface surface_{};
    std::mutex mutex_{};
    struct PlatformState;
    std::unique_ptr<PlatformState> platform_;
    int width_{1280};
    int height_{820};
    bool attached_{false};
    bool interacting_{false};
};

} // namespace hammond::vst3
