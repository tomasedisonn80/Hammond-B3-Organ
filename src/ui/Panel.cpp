#include "Panel.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hammond::ui {

void Panel::paint(SoftwareSurface* s) {
    hits_.clear();
    const float k = canvas_.scale;
    const float top = static_cast<float>(canvas_.y) + kHeaderHeight * k;
    const float left = static_cast<float>(canvas_.x);
    const float w = static_cast<float>(kCanvasWidth) * k;
    const float h = (static_cast<float>(kCanvasHeight) - kHeaderHeight) * k;
    if (s) s->fill_rect({left, top, w, h}, kBgDark);
    layout(s, {left + 10.0F, top + 8.0F, w - 20.0F, h - 18.0F});
}

void Panel::render(SoftwareSurface& surface, const Canvas& canvas, bool) {
    canvas_ = canvas;
    paint(&surface);
}

Box Panel::animate(SoftwareSurface& surface, const Canvas& canvas, double) {
    if (!moving()) return {};
    render(surface, canvas, false);
    return canvas.box({0.0F, kHeaderHeight, static_cast<float>(kCanvasWidth),
                       static_cast<float>(kCanvasHeight) - kHeaderHeight});
}

void Panel::draw_knob(SoftwareSurface* s, Rect bounds, std::string_view label,
                              std::uint32_t param_id, double norm, std::string_view val_text) {
    const float cx = bounds.x + bounds.w * 0.5F;
    const float cy = bounds.y + bounds.h * 0.51F;
    const float r = std::min(std::min(bounds.w, bounds.h) * 0.27F, 44.0F);
    if (s) {
        s->fill_circle(cx, cy, r, {32, 31, 29, 255});
        s->outline_circle(cx, cy, r, kPanelBorder, 1.5F);
        const float start_a = static_cast<float>(std::numbers::pi * 0.75);
        const float sweep = static_cast<float>(std::numbers::pi * 1.5);
        const float cur_a = start_a + sweep * static_cast<float>(std::clamp(norm, 0.0, 1.0));
        s->arc(cx, cy, r + 3.0F, start_a, start_a + sweep, {52, 50, 46, 255}, 2.5F);
        s->arc(cx, cy, r + 3.0F, start_a, cur_a, kAmber, 2.8F);
        s->line(cx, cy, cx + std::cos(cur_a) * (r * 0.78F),
                cy + std::sin(cur_a) * (r * 0.78F), kIvory, 2.0F);
        s->draw_text_centered(label, {bounds.x, bounds.y, bounds.w, 16.0F}, 11.0F, kMuted);
        s->draw_text_centered(val_text, {bounds.x, bounds.y + bounds.h - 18.0F, bounds.w, 16.0F}, 11.0F, kIvory);
    }
    hits_.push_back({bounds, param_id, false, false, true, 0, -1.0, 0, 0, 0});
}

void Panel::draw_toggle(SoftwareSurface* s, Rect bounds, std::string_view label,
                                std::uint32_t param_id, bool active) {
    if (s) {
        s->fill_rounded_rect(bounds, 5.0F, active ? Color{78, 58, 32, 255} : Color{28, 28, 27, 255});
        s->outline_rounded_rect(bounds, 5.0F, active ? kAmber : kPanelBorder);
        s->draw_text_centered(label, bounds, 12.0F, active ? kIvory : kMuted);
    }
    hits_.push_back({bounds, param_id, true, false, false, 1, -1.0, 0, 0, 0});
}

void Panel::draw_selector(SoftwareSurface* s, Rect bounds, std::string_view label,
                                  std::uint32_t param_id, std::uint32_t steps, double norm,
                                  std::string_view val_text) {
    if (s) {
        s->fill_rounded_rect(bounds, 5.0F, {30, 29, 27, 255});
        s->outline_rounded_rect(bounds, 5.0F, kPanelBorder);
        s->draw_text_centered(label, {bounds.x, bounds.y + 3.0F, bounds.w, bounds.h * 0.42F}, 10.5F, kMuted);
        s->draw_text_centered(val_text, {bounds.x, bounds.y + bounds.h * 0.46F, bounds.w, bounds.h * 0.48F}, 13.0F, kBrass);
    }
    (void)norm;
    hits_.push_back({bounds, param_id, false, true, false, steps, -1.0, 0, 0, 0});
}

void Panel::pointer_down(float lx, float ly) {
    paint(nullptr);
    const float x = static_cast<float>(canvas_.x) + lx * canvas_.scale;
    const float y = static_cast<float>(canvas_.y) + ly * canvas_.scale;
    // Later entries lie on top.
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        if (!it->bounds.contains(x, y)) continue;
        const ControlHit hit = *it;
        if (hit.action_kind != 0) {
            action(hit);
            return;
        }
        const double cur = model_.norm(hit.param_id);
        if (hit.fixed_value >= 0.0) {
            model_.set(hit.param_id, hit.fixed_value);
        } else if (hit.is_toggle) {
            model_.set(hit.param_id, cur >= 0.5 ? 0.0 : 1.0);
        } else if (hit.is_stepped && hit.steps > 0) {
            const auto step = static_cast<std::uint32_t>(std::floor(cur * static_cast<double>(hit.steps) + 0.5));
            model_.set(hit.param_id, static_cast<double>((step + 1U) % (hit.steps + 1U)) / static_cast<double>(hit.steps));
        } else {
            dragging_ = true;
            drag_hit_ = hit;
            drag_start_y_ = ly;
            drag_start_norm_ = cur;
            model_.begin(hit.param_id);
        }
        return;
    }
}

void Panel::pointer_move(float, float y) {
    if (!dragging_) return;
    model_.change(drag_hit_.param_id, drag_start_norm_ + static_cast<double>(drag_start_y_ - y) / 140.0);
}

void Panel::pointer_up() {
    if (!dragging_) return;
    dragging_ = false;
    model_.end(drag_hit_.param_id);
}

void Panel::wheel(float, float, float notches) {
    scroll(notches < 0.0F ? 1 : -1);
}

} // namespace hammond::ui
