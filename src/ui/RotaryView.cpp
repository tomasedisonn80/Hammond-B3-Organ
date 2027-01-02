#include "RotaryView.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <utility>

namespace hammond::ui {

void RotaryView::layout(SoftwareSurface* s, Rect area) {
    const float gap = 10.0F;
    const float left_w = area.w * 0.56F;
    const float right_w = area.w - left_w - gap;
    const Rect leslie_panel{area.x, area.y, left_w, area.h};
    const Rect fx_panel{area.x + left_w + gap, area.y, right_w, area.h};

    if (s) {
        s->gradient_v(leslie_panel, kPanelTop, kPanelBot);
        s->outline_rounded_rect(leslie_panel, 6.0F, kPanelBorder);
        s->draw_text("LESLIE 122 / 147 ROTARY CABINET", leslie_panel.x + 14.0F, leslie_panel.y + 10.0F, 15.0F, kBrass, FontFace::Serif);
    }

    // Live animated Horn & Drum rotor dials!
    const float dial_y = leslie_panel.y + 42.0F;
    const float dial_h = leslie_panel.h * 0.34F;
    const float dial_r = std::min(leslie_panel.w * 0.16F, dial_h * 0.42F);
    const float horn_cx = leslie_panel.x + leslie_panel.w * 0.28F;
    const float drum_cx = leslie_panel.x + leslie_panel.w * 0.72F;
    const float dial_cy = dial_y + dial_h * 0.46F;

    if (s) {
        auto draw_rotor_dial = [&](float cx, float cy, float r, double turns, double hz, std::string_view title, Color accent) {
            s->fill_circle(cx, cy, r, {18, 19, 18, 255});
            s->outline_circle(cx, cy, r, kBrass, 2.0F);
            const float ang = static_cast<float>(turns * 2.0 * std::numbers::pi);
            const float dx = std::cos(ang) * (r * 0.82F);
            const float dy = std::sin(ang) * (r * 0.82F);
            s->line(cx - dx, cy - dy, cx + dx, cy + dy, accent, 5.0F);
            s->fill_circle(cx + dx, cy + dy, 5.5F, kIvory);
            s->fill_circle(cx, cy, 6.0F, kBrass);
            char hz_buf[32];
            std::snprintf(hz_buf, sizeof(hz_buf), "%.2f Hz (%.0f RPM)", hz, hz * 60.0);
            s->draw_text_centered(title, {cx - r - 20.0F, cy - r - 22.0F, (r + 20.0F) * 2.0F, 18.0F}, 12.0F, kBrass);
            s->draw_text_centered(hz_buf, {cx - r - 30.0F, cy + r + 6.0F, (r + 30.0F) * 2.0F, 18.0F}, 11.5F, kIvory);
        };
        draw_rotor_dial(horn_cx, dial_cy, dial_r, model_.live.rotor.horn_angle_turns, model_.live.rotor.horn_hz, "TREBLE HORN ROTOR", kAmber);
        draw_rotor_dial(drum_cx, dial_cy, dial_r, model_.live.rotor.drum_angle_turns, model_.live.rotor.drum_hz, "BASS DRUM ROTOR", kCyan);
    }

    // Leslie toggles & speed selector
    const float ctrl_y = dial_y + dial_h + 18.0F;
    const float pad = 14.0F;
    const float col3 = (leslie_panel.w - pad * 2.0F - 16.0F) / 3.0F;
    draw_toggle(s, {leslie_panel.x + pad, ctrl_y, col3, 36.0F},
                model_.controls.extended.leslie_enabled ? "CABINET: ON" : "CABINET: BYPASS",
                static_cast<std::uint32_t>(ExtendedParamId::LeslieEnabled), model_.controls.extended.leslie_enabled);
    draw_selector(s, {leslie_panel.x + pad + col3 + 8.0F, ctrl_y, col3, 36.0F}, "MODEL",
                  static_cast<std::uint32_t>(ExtendedParamId::LeslieModel), 1,
                  model_.norm(static_cast<std::uint32_t>(ExtendedParamId::LeslieModel)),
                  model_.controls.extended.leslie_model == LeslieModel::Model122 ? "Leslie 122" : "Leslie 147");
    draw_selector(s, {leslie_panel.x + pad + (col3 + 8.0F) * 2.0F, ctrl_y, col3, 36.0F}, "SPEED",
                  static_cast<std::uint32_t>(ExtendedParamId::LeslieSpeed), 2,
                  model_.norm(static_cast<std::uint32_t>(ExtendedParamId::LeslieSpeed)),
                  format_extended_parameter(static_cast<std::uint32_t>(ExtendedParamId::LeslieSpeed),
                                            model_.norm(static_cast<std::uint32_t>(ExtendedParamId::LeslieSpeed))));

    // 6 Leslie Knobs in 2x3 grid
    const std::array<std::pair<std::string_view, ExtendedParamId>, 6> kLeslieKnobs{{
        {"6550 DRIVE", ExtendedParamId::LeslieAmpDrive},
        {"HORN / DRUM", ExtendedParamId::LeslieHornDrumBalance},
        {"RISE INERTIA", ExtendedParamId::LeslieRiseTime},
        {"FALL INERTIA", ExtendedParamId::LeslieFallTime},
        {"MIC DISTANCE", ExtendedParamId::LeslieMicDistance},
        {"MIC SPREAD", ExtendedParamId::LeslieMicSpread},
    }};
    const float grid_y = ctrl_y + 48.0F;
    const float row_h = (leslie_panel.y + leslie_panel.h - grid_y - 14.0F) * 0.5F;
    for (std::size_t i = 0; i < 6; ++i) {
        const float col = static_cast<float>(i % 3);
        const float row = static_cast<float>(i / 3);
        const auto pid = static_cast<std::uint32_t>(kLeslieKnobs[i].second);
        const double norm = model_.norm(pid);
        draw_knob(s, {leslie_panel.x + pad + col * (col3 + 8.0F), grid_y + row * row_h, col3, row_h - 6.0F},
                  kLeslieKnobs[i].first, pid, norm, format_extended_parameter(pid, norm));
    }

    // Right panel: Spring Reverb + Studio Room + 3-Band EQ + Output & Limiter
    if (s) {
        s->gradient_v(fx_panel, kPanelTop, kPanelBot);
        s->outline_rounded_rect(fx_panel, 6.0F, kPanelBorder);
        s->draw_text("REVERB, MASTER EQ & OUTPUT", fx_panel.x + 14.0F, fx_panel.y + 10.0F, 15.0F, kBrass, FontFace::Serif);
    }

    float fy = fx_panel.y + 40.0F;
    const float fw = fx_panel.w - 28.0F;
    const float fcol3 = (fw - 16.0F) / 3.0F;
    const float frow_h = (fx_panel.h - 64.0F) / 4.0F;

    auto draw_fx_row = [&](std::string_view tog_lbl, ExtendedParamId tog_id, bool tog_val,
                           std::string_view k1_lbl, ExtendedParamId k1_id,
                           std::string_view k2_lbl, ExtendedParamId k2_id) {
        draw_toggle(s, {fx_panel.x + 14.0F, fy + frow_h * 0.25F, fcol3, 36.0F},
                    tog_lbl, static_cast<std::uint32_t>(tog_id), tog_val);
        const auto id1 = static_cast<std::uint32_t>(k1_id);
        const auto id2 = static_cast<std::uint32_t>(k2_id);
        draw_knob(s, {fx_panel.x + 14.0F + fcol3 + 8.0F, fy, fcol3, frow_h - 6.0F},
                  k1_lbl, id1, model_.norm(id1), format_extended_parameter(id1, model_.norm(id1)));
        draw_knob(s, {fx_panel.x + 14.0F + (fcol3 + 8.0F) * 2.0F, fy, fcol3, frow_h - 6.0F},
                  k2_lbl, id2, model_.norm(id2), format_extended_parameter(id2, model_.norm(id2)));
        fy += frow_h;
    };

    draw_fx_row(model_.controls.extended.spring_reverb_enabled ? "SPRING: ON" : "SPRING: OFF",
                ExtendedParamId::SpringReverbEnabled, model_.controls.extended.spring_reverb_enabled,
                "SPRING MIX", ExtendedParamId::SpringReverbMix,
                "SPRING DECAY", ExtendedParamId::SpringReverbDecay);
    draw_fx_row(model_.controls.extended.room_reverb_enabled ? "ROOM: ON" : "ROOM: OFF",
                ExtendedParamId::RoomReverbEnabled, model_.controls.extended.room_reverb_enabled,
                "ROOM MIX", ExtendedParamId::RoomReverbMix,
                "ROOM SIZE", ExtendedParamId::RoomReverbSize);

    // EQ row (4 cols: EQ On, Low, Mid, High)
    const float fcol4 = (fw - 18.0F) / 4.0F;
    draw_toggle(s, {fx_panel.x + 14.0F, fy + frow_h * 0.25F, fcol4, 36.0F},
                model_.controls.extended.eq_enabled ? "EQ: ON" : "EQ: OFF",
                static_cast<std::uint32_t>(ExtendedParamId::EqEnabled), model_.controls.extended.eq_enabled);
    for (int b = 0; b < 3; ++b) {
        const auto pid = static_cast<std::uint32_t>(ExtendedParamId::EqLowDb) + static_cast<std::uint32_t>(b);
        const std::array<std::string_view, 3> lbls{"EQ LOW", "EQ MID", "EQ HIGH"};
        draw_knob(s, {fx_panel.x + 14.0F + static_cast<float>(b + 1) * (fcol4 + 6.0F), fy, fcol4, frow_h - 6.0F},
                  lbls[static_cast<std::size_t>(b)], pid, model_.norm(pid), format_extended_parameter(pid, model_.norm(pid)));
    }
    fy += frow_h;

    // Output row: Limiter, Output Gain, L/R Stereo Meters
    draw_toggle(s, {fx_panel.x + 14.0F, fy + frow_h * 0.25F, fcol3, 36.0F},
                model_.controls.extended.limiter_enabled ? "LIMITER: ON" : "LIMITER: OFF",
                static_cast<std::uint32_t>(ExtendedParamId::LimiterEnabled), model_.controls.extended.limiter_enabled);
    const auto out_id = static_cast<std::uint32_t>(ExtendedParamId::OutputGainDb);
    draw_knob(s, {fx_panel.x + 14.0F + fcol3 + 8.0F, fy, fcol3, frow_h - 6.0F},
              "OUTPUT GAIN", out_id, model_.norm(out_id), format_extended_parameter(out_id, model_.norm(out_id)));
    if (s) {
        const Rect mr{fx_panel.x + 14.0F + (fcol3 + 8.0F) * 2.0F, fy + 16.0F, fcol3, frow_h - 32.0F};
        s->fill_rounded_rect(mr, 4.0F, {16, 16, 15, 255});
        s->outline_rounded_rect(mr, 4.0F, kPanelBorder);
        const float bh = (mr.h - 14.0F) * 0.5F;
        const float lw = std::clamp(model_.live.rotor.peak_left, 0.0F, 1.0F) * (mr.w - 12.0F);
        const float rw = std::clamp(model_.live.rotor.peak_right, 0.0F, 1.0F) * (mr.w - 12.0F);
        s->fill_rect({mr.x + 6.0F, mr.y + 5.0F, lw, bh}, model_.live.rotor.peak_left > 0.92F ? kRed : kGreen);
        s->fill_rect({mr.x + 6.0F, mr.y + 9.0F + bh, rw, bh}, model_.live.rotor.peak_right > 0.92F ? kRed : kGreen);
        s->draw_text_centered("STEREO PEAK", {mr.x, fy, mr.w, 16.0F}, 10.5F, kMuted);
    }
}

} // namespace hammond::ui
