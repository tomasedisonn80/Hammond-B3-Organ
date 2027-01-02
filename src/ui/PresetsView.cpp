#include "PresetsView.h"

#include <algorithm>
#include <array>
#include <string_view>
#include <vector>

namespace hammond::ui {
namespace {

constexpr std::array<std::string_view, 9> kCategories{
    "All", "Jazz", "Gospel", "Rock", "Blues & Soul", "Funk & R&B", "Ballad & Pop", "Solo & Reference", "User"};
constexpr int kUserCategory = 8;

} // namespace

void PresetsView::layout(SoftwareSurface* s, Rect area) {
    if (s) {
        s->gradient_v(area, kPanelTop, kPanelBot);
        s->outline_rounded_rect(area, 6.0F, kPanelBorder);
        s->draw_text("FACTORY REGISTRATION & PERFORMANCE BANK (42 PRESETS)",
                     area.x + 14.0F, area.y + 10.0F, 15.0F, kBrass, FontFace::Serif);
    }

    const Rect save_r{area.x + area.w - 154.0F, area.y + 6.0F, 140.0F, 26.0F};
    if (s) {
        s->fill_rounded_rect(save_r, 4.0F, {76, 58, 34, 255});
        s->outline_rounded_rect(save_r, 4.0F, kAmber);
        s->draw_text_centered("SAVE CURRENT", save_r, 11.0F, kIvory);
    }
    hits_.push_back({save_r, 0, false, false, false, 0, -1.0, 7, 0, 0});

    // Category filter pills
    float cx = area.x + 14.0F;
    const float cy = area.y + 38.0F;
    for (int i = 0; i < static_cast<int>(kCategories.size()); ++i) {
        const float pw = std::max(68.0F, (area.w - 28.0F - 48.0F) / 9.0F);
        const Rect pr{cx, cy, pw, 28.0F};
        const bool sel = selected_category_ == i;
        if (s) {
            s->fill_rounded_rect(pr, 4.0F, sel ? Color{76, 58, 34, 255} : Color{26, 26, 25, 255});
            s->outline_rounded_rect(pr, 4.0F, sel ? kAmber : kPanelBorder);
            s->draw_text_centered(kCategories[static_cast<std::size_t>(i)], pr, 11.0F, sel ? kIvory : kMuted);
        }
        hits_.push_back({pr, 0, false, false, false, 0, -1.0, 5, i, 0});
        cx += pw + 6.0F;
    }

    // Filtered list in 2 columns
    std::vector<std::size_t> filtered;
    const auto all = factory_presets();
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (selected_category_ == 0 ||
            all[i].category == kCategories[static_cast<std::size_t>(selected_category_)]) {
            filtered.push_back(i);
        }
    }

    const float list_y = cy + 38.0F;
    const float list_h = area.h - (list_y - area.y) - 14.0F;
    const float row_h = 44.0F;
    const int visible_rows = std::max(1, static_cast<int>(list_h / row_h));
    const bool user = selected_category_ == kUserCategory;
    const std::size_t entries = user ? model_.user_presets.size() : filtered.size();
    const int total_rows = static_cast<int>((entries + 1) / 2);
    preset_scroll_ = std::clamp(preset_scroll_, 0, std::max(0, total_rows - visible_rows));

    const float col_w = (area.w - 36.0F) * 0.5F;
    for (int r = 0; r < visible_rows; ++r) {
        for (int c = 0; c < 2; ++c) {
            const std::size_t idx = static_cast<std::size_t>((preset_scroll_ + r) * 2 + c);
            if (idx >= entries) continue;
            if (user) {
                const Rect ur{area.x + 14.0F + static_cast<float>(c) * (col_w + 8.0F),
                              list_y + static_cast<float>(r) * row_h, col_w, row_h - 4.0F};
                const bool current = model_.user_presets[idx] == model_.active_user;
                if (s) {
                    s->fill_rounded_rect(ur, 4.0F, current ? Color{62, 52, 34, 255} : Color{25, 25, 24, 255});
                    s->outline_rounded_rect(ur, 4.0F, current ? kAmber : kPanelBorder);
                    s->draw_text(model_.user_presets[idx], ur.x + 10.0F, ur.y + 12.0F, 12.5F, current ? kBrass : kIvory);
                }
                hits_.push_back({ur, 0, false, false, false, 0, -1.0, 8, static_cast<int>(idx), 0});
                continue;
            }
            const std::size_t pi = filtered[idx];
            const auto& p = all[pi];
            const Rect rr{area.x + 14.0F + static_cast<float>(c) * (col_w + 8.0F),
                          list_y + static_cast<float>(r) * row_h, col_w, row_h - 4.0F};
            const bool active = pi == model_.active_preset;
            if (s) {
                s->fill_rounded_rect(rr, 4.0F, active ? Color{62, 52, 34, 255} : Color{25, 25, 24, 255});
                s->outline_rounded_rect(rr, 4.0F, active ? kAmber : kPanelBorder);
                s->draw_text(p.name, rr.x + 10.0F, rr.y + 5.0F, 12.5F, active ? kBrass : kIvory);
                s->draw_text(p.category, rr.x + rr.w - 92.0F, rr.y + 6.0F, 10.5F, kCyan);
                s->draw_text(p.description, rr.x + 10.0F, rr.y + 22.0F, 10.0F, kMuted);
            }
            hits_.push_back({rr, 0, false, false, false, 0, -1.0, 4, static_cast<int>(pi), 0});
        }
    }
}

void PresetsView::action(const ControlHit& hit) {
    if (hit.action_kind == 4) {
        model_.load_factory(static_cast<std::size_t>(hit.action_arg));
    } else if (hit.action_kind == 5) {
        selected_category_ = hit.action_arg;
        preset_scroll_ = 0;
    } else if (hit.action_kind == 7) {
        selected_category_ = kUserCategory;
        preset_scroll_ = 0;
        model_.save_user();
    } else if (hit.action_kind == 8) {
        model_.load_user(static_cast<std::size_t>(hit.action_arg));
    }
}

} // namespace hammond::ui
