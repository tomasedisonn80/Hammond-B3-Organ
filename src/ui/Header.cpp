#include "Header.h"

#include <array>

namespace hammond::ui {
namespace {

#include "HeaderArt.inc"

constexpr Layer kLid{{0, 0, 2560, 112}, 1};

[[nodiscard]] constexpr bool holds(const Box& b, float x, float y) noexcept {
    return x * kArtScale >= static_cast<float>(b.x0) && x * kArtScale < static_cast<float>(b.x1) &&
           y * kArtScale >= static_cast<float>(b.y0) && y * kArtScale < static_cast<float>(b.y1);
}

} // namespace

Header::Header(EditorModel& model, Lettering& lettering)
    : model_(model), lettering_(lettering), lid_("header"), screens_("header.screens"), nav_("header.nav") {}

void Header::paint(SoftwareSurface& surface, const Canvas& canvas) {
    for (Sheet* sheet : {&lid_, &screens_, &nav_}) sheet->fit(canvas);
    painted_tab_ = model_.tab;
    painted_pressed_ = pressed_;
    painted_name_ = model_.preset_name();

    const Box clip = canvas.box({0.0F, 0.0F, static_cast<float>(kCanvasWidth), kHeaderHeight});
    draw_sprite(surface, lid_.get(0, kLid, 0, kLid.region), clip);
    const int tab = static_cast<int>(painted_tab_);
    draw_sprite(surface, screens_.get(static_cast<std::size_t>(tab), kScreens, tab, kScreens.region), clip);
    if (pressed_ >= 0) {
        const auto side = static_cast<std::size_t>(pressed_);
        draw_sprite(surface, nav_.get(side, kNav, 1, kNavCuts[side]), clip);
    }
    const float k = canvas.scale / kArtScale;
    const Box& card = kCard[0];
    const auto x = [&](int v) { return static_cast<float>(canvas.x) + static_cast<float>(v) * k; };
    const float baseline = static_cast<float>(canvas.y) + (static_cast<float>(card.y0 + card.y1) * 0.5F + 10.0F) * k;
    constexpr Color kInk{38, 31, 25, 235};
    const float room = static_cast<float>(card.width() - 120) * k;
    Lettering::Style style{20.0F * k, Lettering::Cut::Regular, 0.08F};
    if (const float w = lettering_.width(painted_name_, style); w > room) style.cap *= room / w;
    lettering_.draw(surface, painted_name_, x(card.x0 + 18), baseline, style, kInk, clip);
    if (model_.active_user.empty()) { // Its place in the book.
        const std::string number = std::to_string(model_.active_preset + 1);
        const Lettering::Style small{20.0F * k, Lettering::Cut::Regular, 0.08F};
        lettering_.draw(surface, number, x(card.x1 - 18) - lettering_.width(number, small), baseline, small,
                        {132, 44, 30, 235}, clip);
    }
}

Box Header::animate(SoftwareSurface& surface, const Canvas& canvas) {
    if (painted_tab_ == model_.tab && painted_pressed_ == pressed_ && painted_name_ == model_.preset_name()) return {};
    paint(surface, canvas);
    return canvas.box({0.0F, 0.0F, static_cast<float>(kCanvasWidth), kHeaderHeight});
}

void Header::pointer_down(float x, float y) {
    for (std::size_t side = 0; side < kNavCuts.size(); ++side) {
        if (!holds(kNavCuts[side], x, y)) continue;
        pressed_ = static_cast<int>(side);
        model_.step_factory(side == 0 ? -1 : 1);
        return;
    }
    for (std::size_t tab = 0; tab < kScreenCuts.size(); ++tab) {
        if (holds(kScreenCuts[tab], x, y)) model_.tab = static_cast<EditorTab>(tab);
    }
    if (holds(kCard[0], x, y)) model_.tab = EditorTab::Presets;
}

void Header::wheel(float x, float y, float notches) {
    if (holds(kCard[0], x, y) && notches != 0.0F) model_.step_factory(notches > 0.0F ? -1 : 1);
}

} // namespace hammond::ui
