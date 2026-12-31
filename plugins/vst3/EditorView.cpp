#include "EditorView.h"
#include "Controller.h"
#include "hammond/Playability.h"

#include <algorithm>
#include <cstring>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#elif defined(__linux__) && defined(HAMMOND_VST3_HAS_X11)
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#endif

namespace hammond::vst3 {

#if defined(__APPLE__)
// Implemented in EditorViewMac.mm for Cocoa NSView.
void* mac_attach_editor_view(void* parent_nsview, EditorView* owner, int width, int height);
void mac_detach_editor_view(void* handle);
void mac_resize_editor_view(void* handle, int width, int height);
void mac_present_editor_view(void* handle);
#endif

struct EditorView::PlatformState {
#if defined(_WIN32)
    HWND hwnd{nullptr};
    std::vector<std::uint8_t> bgra{};
#elif defined(__APPLE__)
    void* mac_view{nullptr};
#elif defined(__linux__) && defined(HAMMOND_VST3_HAS_X11)
    Display* display{nullptr};
    Window window{0};
    GC gc{nullptr};
    std::vector<std::uint8_t> bgra{};
    Steinberg::Linux::IRunLoop* run_loop{nullptr};
#endif
};

EditorView::EditorView(Controller* controller)
    : Steinberg::CPluginView(&rect),
      controller_(controller),
      platform_(std::make_unique<PlatformState>()) {
    rect = Steinberg::ViewRect(0, 0, width_, height_);
    surface_.resize(width_, height_);

    hammond::ui::EditorCallbacks cb{};
    cb.on_param_begin = [this](std::uint32_t id, double) {
        if (controller_) controller_->beginEdit(id);
    };
    cb.on_param_change = [this](std::uint32_t id, double norm) {
        if (controller_) {
            controller_->setParamNormalized(id, norm);
            controller_->performEdit(id, norm);
        }
    };
    cb.on_param_end = [this](std::uint32_t id) {
        if (controller_) controller_->endEdit(id);
    };
    cb.on_preset_load = [this](std::size_t idx) {
        if (controller_) controller_->apply_factory_preset(idx);
    };
    cb.on_note = [this](Manual manual, std::uint8_t note, bool pressed) {
        if (controller_) controller_->send_editor_note(manual, note, pressed);
    };
    cb.on_pedal = [this](std::uint8_t note, bool pressed) {
        if (controller_) controller_->send_editor_pedal(note, pressed);
    };
    cb.on_user_save = [this]() {
        std::string name;
        if (controller_ && save_new_user_preset(user_data_directory(),
                                                controller_->current_production_controls(), name)) {
            refresh_user_presets(name);
        }
    };
    cb.on_user_load = [this](const std::string& name) {
        ProductionControls controls{};
        if (controller_ && load_user_preset(user_data_directory(), name, controls)) {
            controller_->apply_controls(controls);
        }
    };
    editor_.set_callbacks(std::move(cb));
    refresh_user_presets({});
    sync_from_controller();
}

void EditorView::refresh_user_presets(const std::string& active) {
    editor_.set_user_presets(list_user_presets(user_data_directory()), active);
}

EditorView::~EditorView() {
    if (controller_) controller_->remove_view(this);
    if (attached_) {
        platform_detach();
        attached_ = false;
    }
}

Steinberg::tresult PLUGIN_API EditorView::isPlatformTypeSupported(Steinberg::FIDString type) {
    if (type == nullptr) return Steinberg::kInvalidArgument;
#if defined(_WIN32)
    if (std::strcmp(type, Steinberg::kPlatformTypeHWND) == 0) return Steinberg::kResultTrue;
#elif defined(__APPLE__)
    if (std::strcmp(type, Steinberg::kPlatformTypeNSView) == 0) return Steinberg::kResultTrue;
#elif defined(__linux__)
    if (std::strcmp(type, Steinberg::kPlatformTypeX11EmbedWindowID) == 0) return Steinberg::kResultTrue;
#endif
    return Steinberg::kResultFalse;
}

Steinberg::tresult PLUGIN_API EditorView::attached(void* parent, Steinberg::FIDString type) {
    if (isPlatformTypeSupported(type) != Steinberg::kResultTrue) {
        return Steinberg::kResultFalse;
    }
    if (CPluginView::attached(parent, type) != Steinberg::kResultOk) {
        return Steinberg::kResultFalse;
    }
    attached_ = true;
    if (controller_) controller_->add_view(this);
    sync_from_controller();
    render_now();
    platform_attach(parent);
    platform_present();
    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API EditorView::removed() {
    if (controller_) controller_->remove_view(this);
    // Release a key still held by the mouse.
    interact([this] { editor_.mouse_up(0.0F, 0.0F, width_, height_); });
    if (attached_) {
        platform_detach();
        attached_ = false;
    }
    return CPluginView::removed();
}

Steinberg::tresult PLUGIN_API EditorView::onWheel(float distance) {
    handle_mouse_wheel(distance);
    return Steinberg::kResultTrue;
}

Steinberg::tresult PLUGIN_API EditorView::onSize(Steinberg::ViewRect* newSize) {
    if (newSize == nullptr) return Steinberg::kInvalidArgument;
    const int nw = std::clamp(static_cast<int>(newSize->getWidth()), 960, 2560);
    const int nh = std::clamp(static_cast<int>(newSize->getHeight()), 640, 1600);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        width_ = nw;
        height_ = nh;
        rect = Steinberg::ViewRect(0, 0, width_, height_);
        surface_.resize(width_, height_);
        editor_.render(surface_);
    }
    if (attached_) {
        platform_resize(width_, height_);
        platform_present();
    }
    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API EditorView::canResize() {
    return Steinberg::kResultTrue;
}

Steinberg::tresult PLUGIN_API EditorView::checkSizeConstraint(Steinberg::ViewRect* r) {
    if (r == nullptr) return Steinberg::kInvalidArgument;
    const int w = std::clamp(static_cast<int>(r->getWidth()), 960, 2560);
    const int h = std::clamp(static_cast<int>(r->getHeight()), 640, 1600);
    r->right = r->left + w;
    r->bottom = r->top + h;
    return Steinberg::kResultTrue;
}

void EditorView::sync_from_controller() {
    if (!controller_) return;
    std::lock_guard<std::mutex> lock(mutex_);
    editor_.set_state(controller_->current_production_controls(), RotorTelemetry{});
    editor_.set_active_preset(controller_->current_program());
}

void EditorView::notify_state_changed() {
    // Our own edits come back through the controller; interact() resyncs after.
    if (interacting_) return;
    sync_from_controller();
    render_now();
    if (attached_) platform_present();
}

void EditorView::render_now() {
    std::lock_guard<std::mutex> lock(mutex_);
    editor_.render(surface_);
}

template <typename Action> void EditorView::interact(Action&& action) {
    if (interacting_) return;
    interacting_ = true;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        action();
    }
    interacting_ = false;
    sync_from_controller();
    render_now();
    if (attached_) platform_present();
}

void EditorView::handle_mouse_down(float x, float y) {
    interact([&] { editor_.mouse_down(x, y, width_, height_); });
}

void EditorView::handle_mouse_move(float x, float y) {
    interact([&] { editor_.mouse_move(x, y, width_, height_); });
}

void EditorView::handle_mouse_up(float x, float y) {
    interact([&] { editor_.mouse_up(x, y, width_, height_); });
}

void EditorView::handle_mouse_wheel(float delta) {
    interact([&] { editor_.mouse_wheel(delta); });
}

#if defined(_WIN32)
namespace {
LRESULT CALLBACK hammond_win32_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* view = reinterpret_cast<EditorView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (view == nullptr) return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
    case WM_LBUTTONDOWN:
        SetCapture(hwnd);
        view->handle_mouse_down(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
        return 0;
    case WM_MOUSEMOVE:
        if (wp & MK_LBUTTON) {
            view->handle_mouse_move(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
        }
        return 0;
    case WM_LBUTTONUP:
        ReleaseCapture();
        view->handle_mouse_up(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
        return 0;
    case WM_MOUSEWHEEL:
        view->handle_mouse_wheel(static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) / 120.0F);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        std::lock_guard<std::mutex> lock(view->render_mutex());
        const auto& surf = view->surface();
        std::vector<std::uint8_t> bgra;
        surf.copy_bgra(bgra);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = surf.width();
        bmi.bmiHeader.biHeight = -surf.height();
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        StretchDIBits(hdc, 0, 0, surf.width(), surf.height(),
                      0, 0, surf.width(), surf.height(),
                      bgra.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);
        EndPaint(hwnd, &ps);
        return 0;
    }
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}
} // namespace

void EditorView::platform_attach(void* parent) {
    static const wchar_t* kClassName = L"HammondB3Vst3EditorViewClass";
    WNDCLASSW wc{};
    wc.lpfnWndProc = hammond_win32_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClassName;
    RegisterClassW(&wc);
    platform_->hwnd = CreateWindowExW(
        0, kClassName, L"Hammond B-3", WS_CHILD | WS_VISIBLE,
        0, 0, width_, height_, static_cast<HWND>(parent), nullptr, wc.hInstance, nullptr);
    if (platform_->hwnd) {
        SetWindowLongPtrW(platform_->hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    }
}

void EditorView::platform_detach() {
    if (platform_->hwnd) {
        DestroyWindow(platform_->hwnd);
        platform_->hwnd = nullptr;
    }
}

void EditorView::platform_resize(int width, int height) {
    if (platform_->hwnd) {
        MoveWindow(platform_->hwnd, 0, 0, width, height, TRUE);
    }
}

void EditorView::platform_present() {
    if (platform_->hwnd) {
        InvalidateRect(platform_->hwnd, nullptr, FALSE);
    }
}

#elif defined(__APPLE__)

void EditorView::platform_attach(void* parent) {
    platform_->mac_view = mac_attach_editor_view(parent, this, width_, height_);
}
void EditorView::platform_detach() {
    if (platform_->mac_view) {
        mac_detach_editor_view(platform_->mac_view);
        platform_->mac_view = nullptr;
    }
}
void EditorView::platform_resize(int width, int height) {
    if (platform_->mac_view) mac_resize_editor_view(platform_->mac_view, width, height);
}
void EditorView::platform_present() {
    if (platform_->mac_view) mac_present_editor_view(platform_->mac_view);
}

#elif defined(__linux__) && defined(HAMMOND_VST3_HAS_X11)

void EditorView::platform_attach(void* parent) {
    platform_->display = XOpenDisplay(nullptr);
    if (!platform_->display) return;
    const auto parent_win = static_cast<Window>(reinterpret_cast<std::uintptr_t>(parent));
    platform_->window = XCreateSimpleWindow(
        platform_->display, parent_win, 0, 0,
        static_cast<unsigned int>(width_), static_cast<unsigned int>(height_), 0, 0, 0);
    XSelectInput(platform_->display, platform_->window,
                 ExposureMask | ButtonPressMask | ButtonReleaseMask | Button1MotionMask);
    platform_->gc = XCreateGC(platform_->display, platform_->window, 0, nullptr);
    XMapWindow(platform_->display, platform_->window);
    XFlush(platform_->display);

    Steinberg::Linux::IRunLoop* loop = nullptr;
    if (plugFrame && plugFrame->queryInterface(Steinberg::Linux::IRunLoop::iid,
                                               reinterpret_cast<void**>(&loop)) == Steinberg::kResultOk &&
        loop != nullptr) {
        if (loop->registerTimer(this, 16) == Steinberg::kResultOk) {
            platform_->run_loop = loop;
        } else {
            loop->release();
        }
    }
}

void EditorView::onTimer() {
    while (platform_->display && XPending(platform_->display) > 0) {
        XEvent ev{};
        XNextEvent(platform_->display, &ev);
        if (ev.type == Expose) {
            platform_present();
        } else if (ev.type == ButtonPress) {
            if (ev.xbutton.button == Button1) {
                handle_mouse_down(static_cast<float>(ev.xbutton.x), static_cast<float>(ev.xbutton.y));
            } else if (ev.xbutton.button == Button4) {
                handle_mouse_wheel(1.0F);
            } else if (ev.xbutton.button == Button5) {
                handle_mouse_wheel(-1.0F);
            }
        } else if (ev.type == MotionNotify) {
            handle_mouse_move(static_cast<float>(ev.xmotion.x), static_cast<float>(ev.xmotion.y));
        } else if (ev.type == ButtonRelease && ev.xbutton.button == Button1) {
            handle_mouse_up(static_cast<float>(ev.xbutton.x), static_cast<float>(ev.xbutton.y));
        }
    }
}

void EditorView::platform_detach() {
    if (platform_->run_loop) {
        platform_->run_loop->unregisterTimer(this);
        platform_->run_loop->release();
        platform_->run_loop = nullptr;
    }
    if (platform_->display) {
        if (platform_->gc) { XFreeGC(platform_->display, platform_->gc); platform_->gc = nullptr; }
        if (platform_->window) { XDestroyWindow(platform_->display, platform_->window); platform_->window = 0; }
        XCloseDisplay(platform_->display);
        platform_->display = nullptr;
    }
}

void EditorView::platform_resize(int width, int height) {
    if (platform_->display && platform_->window) {
        XResizeWindow(platform_->display, platform_->window,
                      static_cast<unsigned int>(width), static_cast<unsigned int>(height));
        XFlush(platform_->display);
    }
}

void EditorView::platform_present() {
    if (!platform_->display || !platform_->window || !platform_->gc) return;
    std::lock_guard<std::mutex> lock(mutex_);
    surface_.copy_bgra(platform_->bgra);
    const int screen = DefaultScreen(platform_->display);
    XImage* img = XCreateImage(
        platform_->display, DefaultVisual(platform_->display, screen),
        static_cast<unsigned int>(DefaultDepth(platform_->display, screen)),
        ZPixmap, 0, reinterpret_cast<char*>(platform_->bgra.data()),
        static_cast<unsigned int>(surface_.width()), static_cast<unsigned int>(surface_.height()),
        32, 0);
    if (img) {
        XPutImage(platform_->display, platform_->window, platform_->gc, img,
                  0, 0, 0, 0,
                  static_cast<unsigned int>(surface_.width()), static_cast<unsigned int>(surface_.height()));
        img->data = nullptr; // Owned by platform_->bgra vector.
        XDestroyImage(img);
        XFlush(platform_->display);
    }
}

#else
#if defined(__linux__)
void EditorView::onTimer() {}
#endif
void EditorView::platform_attach(void*) {}
void EditorView::platform_detach() {}
void EditorView::platform_resize(int, int) {}
void EditorView::platform_present() {}
#endif

} // namespace hammond::vst3
