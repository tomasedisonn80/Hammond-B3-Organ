#include "EditorView.h"
#include "Controller.h"
#include "hammond/Playability.h"

#include <algorithm>
#include <cmath>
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
namespace {

using hammond::ui::Rect;

// The picture at scale 1, and the pixel size its artwork was rendered at.
constexpr float kPictureWidth = 1280.0F;
constexpr float kPictureHeight = 800.0F;
constexpr int kArtworkWidth = 2560;
constexpr int kArtworkHeight = 1600;
constexpr int kMinimumWidth = 960;
constexpr int kMaximumWidth = 5120;
// Rotors and keys stop this long after the host stops asking for audio.
constexpr double kStaleSeconds = 0.25;

[[nodiscard]] constexpr int height_for(int width) noexcept { return width * 10 / 16; }

#if defined(_WIN32) || (defined(__linux__) && defined(HAMMOND_VST3_HAS_X11))
// Copies one part of the surface as BGRA rows with no padding.
struct PixelBlock {
    int x{0};
    int y{0};
    int w{0};
    int h{0};
    std::vector<std::uint8_t> bgra{};

    void copy(const hammond::ui::SoftwareSurface& surface, const Rect& area) {
        x = std::clamp(static_cast<int>(std::floor(area.x)), 0, surface.width());
        y = std::clamp(static_cast<int>(std::floor(area.y)), 0, surface.height());
        w = std::clamp(static_cast<int>(std::ceil(area.x + area.w)), x, surface.width()) - x;
        h = std::clamp(static_cast<int>(std::ceil(area.y + area.h)), y, surface.height()) - y;
        bgra.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4U);
        const std::uint8_t* pixels = surface.rgba_data();
        std::uint8_t* out = bgra.data();
        for (int row = 0; row < h; ++row) {
            const std::uint8_t* in = pixels +
                (static_cast<std::size_t>(y + row) * static_cast<std::size_t>(surface.width()) +
                 static_cast<std::size_t>(x)) * 4U;
            for (int column = 0; column < w; ++column, in += 4, out += 4) {
                out[0] = in[2];
                out[1] = in[1];
                out[2] = in[0];
                out[3] = 255;
            }
        }
    }
};
#endif

} // namespace

#if defined(__APPLE__)
// Implemented in EditorViewMac.mm for Cocoa NSView.
void* mac_attach_editor_view(void* parent_nsview, EditorView* owner, int width, int height);
void mac_detach_editor_view(void* handle);
void mac_resize_editor_view(void* handle, int width, int height);
void mac_present_editor_view(void* handle, float x, float y, float width, float height);
#endif

struct EditorView::PlatformState {
#if defined(_WIN32)
    HWND hwnd{nullptr};
#elif defined(__APPLE__)
    void* mac_view{nullptr};
#elif defined(__linux__) && defined(HAMMOND_VST3_HAS_X11)
    Display* display{nullptr};
    Window window{0};
    GC gc{nullptr};
    PixelBlock block{};
    Steinberg::Linux::IRunLoop* run_loop{nullptr};
#endif
};

EditorView::EditorView(Controller* controller)
    : controller_(controller),
      platform_(std::make_unique<PlatformState>()) {
    rect = Steinberg::ViewRect(0, 0, width_, height_);
    (void)fit_picture();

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
    if (controller_) controller_->add_view(this);
    last_tick_ = std::chrono::steady_clock::now();
    platform_attach(parent);
    attached_ = true;
    sync_from_controller();
    render_now();
    present_all();
    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API EditorView::removed() {
    if (controller_) controller_->remove_view(this);
    // Release a key still held by the mouse.
    interact([this] {
        editor_.mouse_up(0.0F, 0.0F, surface_.width(), surface_.height());
    });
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

bool EditorView::fit_picture() {
    float scale = std::min(static_cast<float>(width_) / kPictureWidth,
                           static_cast<float>(height_) / kPictureHeight);
#if defined(__linux__)
    // X11 cannot stretch an image, so the picture never outgrows the artwork.
    scale = std::min(scale, static_cast<float>(kArtworkWidth) / kPictureWidth);
#endif
    const float w = std::max(1.0F, std::round(kPictureWidth * scale));
    const float h = std::max(1.0F, std::round(kPictureHeight * scale));
    picture_ = {std::floor((static_cast<float>(width_) - w) * 0.5F),
                std::floor((static_cast<float>(height_) - h) * 0.5F), w, h};
    const int pixels_w = std::clamp(static_cast<int>(std::lround(w * backing_scale_)), 1, kArtworkWidth);
    const int pixels_h = std::clamp(static_cast<int>(std::lround(h * backing_scale_)), 1, kArtworkHeight);
    if (pixels_w == surface_.width() && pixels_h == surface_.height()) return false;
    surface_.resize(pixels_w, pixels_h);
    return true;
}

Steinberg::tresult PLUGIN_API EditorView::onSize(Steinberg::ViewRect* newSize) {
    if (newSize == nullptr) return Steinberg::kInvalidArgument;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        width_ = std::clamp(static_cast<int>(newSize->getWidth()), 1, 8192);
        height_ = std::clamp(static_cast<int>(newSize->getHeight()), 1, 8192);
        rect = *newSize;
        if (fit_picture()) editor_.render(surface_);
    }
    if (attached_) {
        platform_resize(width_, height_);
        present_all();
    }
    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API EditorView::canResize() {
    return Steinberg::kResultTrue;
}

Steinberg::tresult PLUGIN_API EditorView::checkSizeConstraint(Steinberg::ViewRect* r) {
    if (r == nullptr) return Steinberg::kInvalidArgument;
    // Follow whichever edge the user is dragging further.
    const int wide = static_cast<int>(r->getWidth());
    const int tall = static_cast<int>(r->getHeight()) * 16 / 10;
    const int wanted = std::abs(wide - width_) >= std::abs(tall - width_) ? wide : tall;
    const int w = std::clamp(wanted, static_cast<int>(kMinimumWidth * content_scale_), kMaximumWidth);
    r->right = r->left + w;
    r->bottom = r->top + height_for(w);
    return Steinberg::kResultTrue;
}

Steinberg::tresult PLUGIN_API EditorView::setContentScaleFactor(ScaleFactor factor) {
#if defined(__APPLE__)
    (void)factor; // Cocoa sizes are in points; the backing scale covers this.
    return Steinberg::kResultFalse;
#else
    if (!(factor >= 0.5F && factor <= 4.0F)) return Steinberg::kResultFalse;
    if (factor == content_scale_) return Steinberg::kResultTrue;
    const float change = factor / content_scale_;
    content_scale_ = factor;
    const int w = std::clamp(static_cast<int>(std::lround(static_cast<float>(width_) * change)),
                             1, kMaximumWidth);
    Steinberg::ViewRect wanted(rect.left, rect.top, rect.left + w, rect.top + height_for(w));
    if (plugFrame != nullptr && attached_) {
        (void)plugFrame->resizeView(this, &wanted); // The host answers with onSize().
    } else {
        (void)onSize(&wanted);
    }
    return Steinberg::kResultTrue;
#endif
}

void EditorView::handle_backing_scale(float scale) {
    if (!(scale >= 0.5F && scale <= 4.0F)) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        backing_scale_ = scale;
        if (!fit_picture()) return;
        editor_.render(surface_);
    }
    if (attached_) present_all();
}

void EditorView::sync_from_controller() {
    if (!controller_) return;
    std::lock_guard<std::mutex> lock(mutex_);
    editor_.set_state(controller_->current_production_controls(),
                      controller_->live_telemetry().rotor);
    editor_.set_active_preset(controller_->current_program());
}

void EditorView::notify_state_changed() {
    // Our own edits come back through the controller; interact() resyncs after.
    if (interacting_) return;
    sync_from_controller();
    repaint();
}

// With a timer running the next frame shows the change; a drag may hold timers
// back, so it brings that frame itself once one is due.
void EditorView::repaint() {
    if (ticking_) {
        if (std::chrono::steady_clock::now() - last_tick_ > std::chrono::milliseconds(15)) handle_tick();
        return;
    }
    render_now();
    present_all();
}

void EditorView::render_now() {
    std::lock_guard<std::mutex> lock(mutex_);
    editor_.render(surface_);
}

void EditorView::present_all() {
    if (attached_) {
        platform_present({0.0F, 0.0F, static_cast<float>(width_), static_cast<float>(height_)});
    }
}

void EditorView::present(const Rect& area) {
    if (!attached_ || area.w <= 0.0F || area.h <= 0.0F) return;
    const float sx = picture_.w / static_cast<float>(surface_.width());
    const float sy = picture_.h / static_cast<float>(surface_.height());
    platform_present({picture_.x + area.x * sx, picture_.y + area.y * sy, area.w * sx, area.h * sy});
}

// The held values go stale when the host stops processing: say so by stopping.
LiveTelemetry EditorView::fresh_telemetry(double seconds) {
    if (!controller_) return {};
    controller_->request_live_telemetry();
    LiveTelemetry live = controller_->live_telemetry();
    if (live.blocks != last_blocks_) {
        last_blocks_ = live.blocks;
        stale_seconds_ = 0.0;
    } else {
        stale_seconds_ += seconds;
    }
    if (stale_seconds_ > kStaleSeconds) {
        live.rotor.horn_hz = 0.0;
        live.rotor.drum_hz = 0.0;
        live.rotor.peak_left = 0.0F;
        live.rotor.peak_right = 0.0F;
        live.keys = {};
    }
    return live;
}

void EditorView::handle_tick() {
    if (!attached_ || interacting_) return;
    const auto now = std::chrono::steady_clock::now();
    const double seconds = std::clamp(
        std::chrono::duration<double>(now - last_tick_).count(), 0.0, 0.1);
    last_tick_ = now;
    const LiveTelemetry live = fresh_telemetry(seconds);
    Rect moved{};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        editor_.set_live(live);
        moved = editor_.animate(surface_, seconds);
    }
    present(moved);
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
    repaint();
}

void EditorView::handle_mouse_down(float x, float y) {
    const float scale = static_cast<float>(surface_.width()) / picture_.w;
    interact([&] {
        editor_.mouse_down((x - picture_.x) * scale, (y - picture_.y) * scale,
                           surface_.width(), surface_.height());
    });
}

void EditorView::handle_mouse_move(float x, float y) {
    const float scale = static_cast<float>(surface_.width()) / picture_.w;
    interact([&] {
        editor_.mouse_move((x - picture_.x) * scale, (y - picture_.y) * scale,
                           surface_.width(), surface_.height());
    });
}

void EditorView::handle_mouse_up(float x, float y) {
    const float scale = static_cast<float>(surface_.width()) / picture_.w;
    interact([&] {
        editor_.mouse_up((x - picture_.x) * scale, (y - picture_.y) * scale,
                         surface_.width(), surface_.height());
    });
}

void EditorView::handle_mouse_leave() {
    interact([&] { editor_.mouse_leave(); });
}

void EditorView::handle_mouse_wheel(float delta) {
    // Smooth wheels and trackpads send parts of a notch.
    wheel_ += delta;
    const float notches = std::trunc(wheel_);
    if (notches == 0.0F) return;
    wheel_ -= notches;
    interact([&] { editor_.mouse_wheel(notches); });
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
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT leave{sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0}; // Good for one WM_MOUSELEAVE.
        TrackMouseEvent(&leave);
        view->handle_mouse_move(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
        return 0;
    }
    case WM_MOUSELEAVE:
        view->handle_mouse_leave();
        return 0;
    case WM_LBUTTONUP:
        ReleaseCapture();
        view->handle_mouse_up(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
        return 0;
    case WM_MOUSEWHEEL:
        view->handle_mouse_wheel(static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) / 120.0F);
        return 0;
    case WM_TIMER:
        view->handle_tick();
        return 0;
    case WM_ERASEBKGND:
        return 1; // WM_PAINT covers every pixel.
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        std::lock_guard<std::mutex> lock(view->render_mutex());
        const auto& surf = view->surface();
        const Rect at = view->picture();
        const float sx = static_cast<float>(surf.width()) / at.w;
        const float sy = static_cast<float>(surf.height()) / at.h;
        static thread_local PixelBlock block;
        block.copy(surf, {(static_cast<float>(ps.rcPaint.left) - at.x) * sx,
                          (static_cast<float>(ps.rcPaint.top) - at.y) * sy,
                          static_cast<float>(ps.rcPaint.right - ps.rcPaint.left) * sx,
                          static_cast<float>(ps.rcPaint.bottom - ps.rcPaint.top) * sy});
        const RECT inside{static_cast<LONG>(std::floor(at.x)), static_cast<LONG>(std::floor(at.y)),
                          static_cast<LONG>(std::ceil(at.x + at.w)),
                          static_cast<LONG>(std::ceil(at.y + at.h))};
        if (block.w > 0 && block.h > 0) {
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = block.w;
            bmi.bmiHeader.biHeight = -block.h;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            const int left = static_cast<int>(std::lround(at.x + static_cast<float>(block.x) / sx));
            const int top = static_cast<int>(std::lround(at.y + static_cast<float>(block.y) / sy));
            const int right = static_cast<int>(std::lround(at.x + static_cast<float>(block.x + block.w) / sx));
            const int bottom = static_cast<int>(std::lround(at.y + static_cast<float>(block.y + block.h) / sy));
            SetStretchBltMode(hdc, HALFTONE);
            StretchDIBits(hdc, left, top, right - left, bottom - top, 0, 0, block.w, block.h,
                          block.bgra.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);
        }
        // Dark borders where the window is not 16:10.
        ExcludeClipRect(hdc, inside.left, inside.top, inside.right, inside.bottom);
        FillRect(hdc, &ps.rcPaint, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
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
        ticking_ = SetTimer(platform_->hwnd, 1, USER_TIMER_MINIMUM, nullptr) != 0;
    }
}

void EditorView::platform_detach() {
    ticking_ = false;
    if (platform_->hwnd) {
        KillTimer(platform_->hwnd, 1);
        SetWindowLongPtrW(platform_->hwnd, GWLP_USERDATA, 0);
        DestroyWindow(platform_->hwnd);
        platform_->hwnd = nullptr;
    }
}

void EditorView::platform_resize(int width, int height) {
    if (platform_->hwnd) {
        MoveWindow(platform_->hwnd, 0, 0, width, height, TRUE);
    }
}

void EditorView::platform_present(const Rect& area) {
    if (platform_->hwnd) {
        const RECT r{static_cast<LONG>(std::floor(area.x)), static_cast<LONG>(std::floor(area.y)),
                     static_cast<LONG>(std::ceil(area.x + area.w)),
                     static_cast<LONG>(std::ceil(area.y + area.h))};
        InvalidateRect(platform_->hwnd, &r, FALSE);
    }
}

#elif defined(__APPLE__)

void EditorView::platform_attach(void* parent) {
    platform_->mac_view = mac_attach_editor_view(parent, this, width_, height_);
    ticking_ = platform_->mac_view != nullptr;
}
void EditorView::platform_detach() {
    ticking_ = false;
    if (platform_->mac_view) {
        mac_detach_editor_view(platform_->mac_view);
        platform_->mac_view = nullptr;
    }
}
void EditorView::platform_resize(int width, int height) {
    if (platform_->mac_view) mac_resize_editor_view(platform_->mac_view, width, height);
}
void EditorView::platform_present(const Rect& area) {
    if (platform_->mac_view) {
        mac_present_editor_view(platform_->mac_view, area.x, area.y, area.w, area.h);
    }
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
                 ExposureMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | LeaveWindowMask);
    platform_->gc = XCreateGC(platform_->display, platform_->window, 0, nullptr);
    XMapWindow(platform_->display, platform_->window);
    XFlush(platform_->display);

    Steinberg::Linux::IRunLoop* loop = nullptr;
    if (plugFrame && plugFrame->queryInterface(Steinberg::Linux::IRunLoop::iid,
                                               reinterpret_cast<void**>(&loop)) == Steinberg::kResultOk &&
        loop != nullptr) {
        if (loop->registerTimer(this, 16) == Steinberg::kResultOk) {
            platform_->run_loop = loop;
            ticking_ = true;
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
            if (ev.xexpose.count == 0) present_all();
        } else if (ev.type == ButtonPress) {
            if (ev.xbutton.button == Button1) {
                handle_mouse_down(static_cast<float>(ev.xbutton.x), static_cast<float>(ev.xbutton.y));
            } else if (ev.xbutton.button == Button4) {
                handle_mouse_wheel(1.0F);
            } else if (ev.xbutton.button == Button5) {
                handle_mouse_wheel(-1.0F);
            }
        } else if (ev.type == LeaveNotify) {
            if (ev.xcrossing.mode == NotifyNormal && (ev.xcrossing.state & Button1Mask) == 0U) handle_mouse_leave();
        } else if (ev.type == MotionNotify) {
            handle_mouse_move(static_cast<float>(ev.xmotion.x), static_cast<float>(ev.xmotion.y));
        } else if (ev.type == ButtonRelease && ev.xbutton.button == Button1) {
            handle_mouse_up(static_cast<float>(ev.xbutton.x), static_cast<float>(ev.xbutton.y));
        }
    }
    handle_tick();
}

void EditorView::platform_detach() {
    ticking_ = false;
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

void EditorView::platform_present(const Rect& area) {
    if (!platform_->display || !platform_->window || !platform_->gc) return;
    std::lock_guard<std::mutex> lock(mutex_);
    auto& block = platform_->block;
    block.copy(surface_, {area.x - picture_.x, area.y - picture_.y, area.w, area.h});
    if (block.w <= 0 || block.h <= 0) return;
    const int screen = DefaultScreen(platform_->display);
    XImage* img = XCreateImage(
        platform_->display, DefaultVisual(platform_->display, screen),
        static_cast<unsigned int>(DefaultDepth(platform_->display, screen)),
        ZPixmap, 0, reinterpret_cast<char*>(block.bgra.data()),
        static_cast<unsigned int>(block.w), static_cast<unsigned int>(block.h), 32, 0);
    if (img) {
        XPutImage(platform_->display, platform_->window, platform_->gc, img, 0, 0,
                  static_cast<int>(picture_.x) + block.x, static_cast<int>(picture_.y) + block.y,
                  static_cast<unsigned int>(block.w), static_cast<unsigned int>(block.h));
        img->data = nullptr; // Owned by the block.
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
void EditorView::platform_present(const Rect&) {}
#endif

} // namespace hammond::vst3
