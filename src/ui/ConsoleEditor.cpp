#include "hammond/ui/ConsoleEditor.h"
#include "hammond/ParameterBridge.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>

namespace hammond::ui {
namespace {

constexpr Color kBgDark{20, 21, 20, 255};
constexpr Color kWalnutTop{88, 52, 30, 255};
constexpr Color kWalnutBot{46, 26, 15, 255};
constexpr Color kPanelTop{40, 39, 36, 255};
constexpr Color kPanelBot{24, 24, 23, 255};
constexpr Color kPanelBorder{84, 72, 54, 255};
constexpr Color kBrass{218, 184, 118, 255};
constexpr Color kIvory{242, 232, 209, 255};
constexpr Color kMuted{162, 154, 138, 255};
constexpr Color kAmber{235, 169, 73, 255};
constexpr Color kCyan{130, 214, 208, 255};
constexpr Color kGreen{128, 198, 134, 255};
constexpr Color kRed{218, 102, 86, 255};
constexpr Color kBrownCap{129, 77, 43, 255};
constexpr Color kBlackCap{34, 33, 30, 255};

constexpr std::array<std::string_view, 9> kFootageLabels{
    "16'", "5 1/3'", "8'", "4'", "2 2/3'", "2'", "1 3/5'", "1 1/3'", "1'"};

constexpr std::array<std::string_view, 9> kCategories{
    "All", "Jazz", "Gospel", "Rock", "Blues & Soul", "Funk & R&B", "Ballad & Pop", "Solo & Reference", "User"};
constexpr int kUserCategory = 8;

[[nodiscard]] std::uint32_t pedal_drawbar_id(std::uint8_t index) noexcept {
    for (const auto& d : parameter_descriptors()) {
        if (d.event_type == EventType::PedalDrawbar && d.index == index) return d.id;
    }
    return 0;
}

// Lookup exact compiled parameter IDs from ParameterBridge (preserving all 47 frozen IDs).
[[nodiscard]] std::uint32_t console_param_id(EventType type, Manual manual, std::uint8_t index) noexcept {
    for (const auto& d : parameter_descriptors()) {
        if (d.event_type == type && d.manual == manual && d.index == index) {
            return d.id;
        }
    }
    return 0;
}

[[nodiscard]] bool is_black_key(int midi) noexcept {
    const int pc = midi % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

} // namespace

ConsoleEditor::ConsoleEditor() {
    FactoryPreset first{};
    if (factory_preset_by_index(0, first)) {
        controls_ = first.controls;
    }
}

void ConsoleEditor::set_state(const ProductionControls& controls,
                              const RotorTelemetry& telemetry) noexcept {
    controls_ = controls;
    telemetry_ = telemetry;
}

void ConsoleEditor::set_active_preset(std::size_t index) noexcept {
    if (index < kFactoryPresetCount) {
        active_preset_ = index;
    }
}

double ConsoleEditor::read_param_norm(std::uint32_t id) const noexcept {
    if (is_extended_parameter_id(id)) {
        double norm = 0.0;
        if (read_extended_parameter(controls_.extended, id, norm)) return norm;
        return 0.0;
    }
    ParameterDescriptor desc{};
    if (!parameter_descriptor(id, desc)) return 0.0;
    double plain = 0.0;
    const auto m = static_cast<std::size_t>(desc.manual);
    switch (desc.event_type) {
    case EventType::BankDrawbar:
        plain = controls_.console.drawbars[m][desc.index / kDrawbarCount][desc.index % kDrawbarCount];
        break;
    case EventType::SelectBank:
        plain = static_cast<double>(controls_.console.selected_banks[m]);
        break;
    case EventType::Expression:
        plain = controls_.console.expression;
        break;
    case EventType::Percussion:
        if (desc.index == 0) plain = controls_.console.percussion.enabled ? 1.0 : 0.0;
        else if (desc.index == 1) plain = static_cast<double>(controls_.console.percussion.harmonic);
        else if (desc.index == 2) plain = static_cast<double>(controls_.console.percussion.volume);
        else if (desc.index == 3) plain = static_cast<double>(controls_.console.percussion.decay);
        break;
    case EventType::PedalDrawbar:
        plain = controls_.console.pedal_drawbars[desc.index];
        break;
    default:
        break;
    }
    double norm = 0.0;
    (void)plain_to_normalized(id, plain, norm);
    return norm;
}

void ConsoleEditor::emit_param_begin(std::uint32_t id, double norm) {
    if (callbacks_.on_param_begin) callbacks_.on_param_begin(id, norm);
}

void ConsoleEditor::emit_param_change(std::uint32_t id, double norm) {
    const double clamped = std::clamp(norm, 0.0, 1.0);
    if (is_extended_parameter_id(id)) {
        (void)apply_extended_parameter(controls_.extended, id, clamped);
    } else {
        Event ev{};
        if (normalized_to_event(id, clamped, 0, ev)) {
            ControlState st{};
            (void)st.restore(controls_.console);
            if (ev.type == EventType::BankDrawbar) {
                (void)st.set_bank_drawbar(ev.manual, static_cast<DrawbarBank>(ev.index / kDrawbarCount),
                                          ev.index % kDrawbarCount, static_cast<std::uint8_t>(ev.value));
            } else if (ev.type == EventType::SelectBank) {
                (void)st.select_bank(ev.manual, static_cast<DrawbarBank>(static_cast<std::uint8_t>(ev.value)));
            } else if (ev.type == EventType::Expression) {
                (void)st.set_expression(ev.value);
            } else if (ev.type == EventType::Percussion) {
                auto p = st.percussion_settings();
                if (ev.index == 0) p.enabled = ev.value >= 0.5;
                else if (ev.index == 1) p.harmonic = static_cast<PercussionHarmonic>(static_cast<std::uint8_t>(ev.value));
                else if (ev.index == 2) p.volume = static_cast<PercussionVolume>(static_cast<std::uint8_t>(ev.value));
                else if (ev.index == 3) p.decay = static_cast<PercussionDecay>(static_cast<std::uint8_t>(ev.value));
                (void)st.set_percussion_settings(p);
            } else if (ev.type == EventType::PedalDrawbar) {
                (void)st.set_pedal_drawbar(ev.index, static_cast<std::uint8_t>(ev.value));
            }
            controls_.console = st.snapshot();
        }
    }
    if (callbacks_.on_param_change) callbacks_.on_param_change(id, clamped);
}

void ConsoleEditor::emit_param_end(std::uint32_t id) {
    if (callbacks_.on_param_end) callbacks_.on_param_end(id);
}

void ConsoleEditor::render(SoftwareSurface& surface) noexcept {
    try {
        rebuild_layout_and_render(&surface, surface.width(), surface.height());
    } catch (...) {
    }
}

void ConsoleEditor::rebuild_layout_and_render(SoftwareSurface* s, int width, int height) {
    hits_.clear();
    const float w = static_cast<float>(width);
    const float h = static_cast<float>(height);
    if (s) s->clear(kBgDark);

    const float header_h = std::clamp(h * 0.095F, 58.0F, 88.0F);
    render_header(s, w, header_h);

    const Rect body{10.0F, header_h + 8.0F, w - 20.0F, h - header_h - 18.0F};
    switch (tab_) {
    case EditorTab::Play: render_play_view(s, body); break;
    case EditorTab::RotaryFx: render_rotary_view(s, body); break;
    case EditorTab::SetupMidi: render_setup_view(s, body); break;
    case EditorTab::Presets: render_presets_view(s, body); break;
    }
}

void ConsoleEditor::render_header(SoftwareSurface* s, float w, float h) {
    if (s) {
        s->gradient_v({0.0F, 0.0F, w, h}, kWalnutTop, kWalnutBot);
        s->fill_rect({0.0F, h - 2.0F, w, 2.0F}, kBrass);
        s->draw_text("HAMMOND B-3", 18.0F, h * 0.16F, h * 0.38F, kBrass, FontFace::Serif);
        s->draw_text("AO-28  |  LESLIE 122 / 147", 20.0F, h * 0.62F, h * 0.18F, kMuted, FontFace::Sans);
    }

    // Preset selector pill in center.
    const float preset_w = std::clamp(w * 0.28F, 220.0F, 360.0F);
    const float preset_x = w * 0.5F - preset_w * 0.5F;
    const float pill_h = h * 0.56F;
    const float pill_y = (h - pill_h) * 0.5F;
    const Rect prev_r{preset_x, pill_y, 28.0F, pill_h};
    const Rect name_r{preset_x + 30.0F, pill_y, preset_w - 60.0F, pill_h};
    const Rect next_r{preset_x + preset_w - 28.0F, pill_y, 28.0F, pill_h};

    if (s) {
        s->fill_rounded_rect(prev_r, 4.0F, {30, 28, 25, 255});
        s->outline_rounded_rect(prev_r, 4.0F, kPanelBorder);
        s->draw_text_centered("<", prev_r, 15.0F, kIvory);

        s->fill_rounded_rect(name_r, 4.0F, {22, 21, 19, 255});
        s->outline_rounded_rect(name_r, 4.0F, kBrass);
        FactoryPreset fp{};
        const std::string_view pname = !active_user_.empty() ? std::string_view(active_user_)
            : factory_preset_by_index(active_preset_, fp) ? fp.name : "Custom";
        s->draw_text_centered(pname, name_r, 14.0F, kIvory);

        s->fill_rounded_rect(next_r, 4.0F, {30, 28, 25, 255});
        s->outline_rounded_rect(next_r, 4.0F, kPanelBorder);
        s->draw_text_centered(">", next_r, 15.0F, kIvory);
    }
    hits_.push_back({prev_r, 0, false, false, false, 0, -1.0, 2, 0, 0});
    hits_.push_back({name_r, 0, false, false, false, 0, -1.0, 1, static_cast<int>(EditorTab::Presets), 0});
    hits_.push_back({next_r, 0, false, false, false, 0, -1.0, 3, 0, 0});

    // Right-side workspace tabs.
    constexpr std::array<std::string_view, 4> kTabLabels{"PLAY", "ROTARY & FX", "SETUP", "PRESETS"};
    const float tab_w = std::clamp(w * 0.075F, 72.0F, 108.0F);
    const float total_tabs_w = tab_w * 4.0F + 18.0F;
    float tx = w - total_tabs_w - 14.0F;
    for (int i = 0; i < 4; ++i) {
        const Rect tr{tx, pill_y, tab_w, pill_h};
        const bool active = static_cast<int>(tab_) == i;
        if (s) {
            s->fill_rounded_rect(tr, 5.0F, active ? Color{68, 55, 36, 255} : Color{28, 27, 25, 255});
            s->outline_rounded_rect(tr, 5.0F, active ? kBrass : kPanelBorder);
            s->draw_text_centered(kTabLabels[static_cast<std::size_t>(i)], tr, 12.0F, active ? kBrass : kIvory);
        }
        hits_.push_back({tr, 0, false, false, false, 0, -1.0, 1, i, 0});
        tx += tab_w + 6.0F;
    }
}

void ConsoleEditor::draw_knob(SoftwareSurface* s, Rect bounds, std::string_view label,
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

void ConsoleEditor::draw_toggle(SoftwareSurface* s, Rect bounds, std::string_view label,
                                std::uint32_t param_id, bool active) {
    if (s) {
        s->fill_rounded_rect(bounds, 5.0F, active ? Color{78, 58, 32, 255} : Color{28, 28, 27, 255});
        s->outline_rounded_rect(bounds, 5.0F, active ? kAmber : kPanelBorder);
        s->draw_text_centered(label, bounds, 12.0F, active ? kIvory : kMuted);
    }
    hits_.push_back({bounds, param_id, true, false, false, 1, -1.0, 0, 0, 0});
}

void ConsoleEditor::draw_selector(SoftwareSurface* s, Rect bounds, std::string_view label,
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

void ConsoleEditor::render_play_view(SoftwareSurface* s, Rect area) {
    // Top deck: Upper Drawbars | Percussion + Vibrato + Leslie Quick | Lower Drawbars
    const float deck_h = area.h * 0.42F;
    const float gap = 8.0F;
    const float side_w = (area.w - gap * 2.0F) * 0.36F;
    const float mid_w = area.w - side_w * 2.0F - gap * 2.0F;

    const Rect upper_rack{area.x, area.y, side_w, deck_h};
    const Rect center_plate{area.x + side_w + gap, area.y, mid_w, deck_h};
    const Rect lower_rack{center_plate.x + center_plate.w + gap, area.y, side_w, deck_h};

    auto draw_drawbar_rack = [&](Rect rack, Manual manual, std::string_view title) {
        const auto m_idx = static_cast<std::size_t>(manual);
        const DrawbarBank bank = controls_.console.selected_banks[m_idx];
        const auto b_idx = static_cast<std::size_t>(bank);
        if (s) {
            s->gradient_v(rack, kPanelTop, kPanelBot);
            s->outline_rounded_rect(rack, 6.0F, kPanelBorder);
            s->draw_text(title, rack.x + 12.0F, rack.y + 8.0F, 13.0F, kBrass);
        }
        // Bank A / B buttons
        const std::uint32_t bank_id = console_param_id(EventType::SelectBank, manual, 0);
        const Rect ba{rack.x + rack.w - 94.0F, rack.y + 6.0F, 40.0F, 22.0F};
        const Rect bb{rack.x + rack.w - 48.0F, rack.y + 6.0F, 40.0F, 22.0F};
        if (s) {
            s->fill_rounded_rect(ba, 3.0F, bank == DrawbarBank::A ? Color{82, 62, 34, 255} : Color{28, 28, 26, 255});
            s->outline_rounded_rect(ba, 3.0F, bank == DrawbarBank::A ? kAmber : kPanelBorder);
            s->draw_text_centered("A", ba, 11.0F, kIvory);
            s->fill_rounded_rect(bb, 3.0F, bank == DrawbarBank::B ? Color{82, 62, 34, 255} : Color{28, 28, 26, 255});
            s->outline_rounded_rect(bb, 3.0F, bank == DrawbarBank::B ? kAmber : kPanelBorder);
            s->draw_text_centered("B", bb, 11.0F, kIvory);
        }
        hits_.push_back({ba, bank_id, false, false, false, 1, 0.0, 0, 0, 0});
        hits_.push_back({bb, bank_id, false, false, false, 1, 1.0, 0, 0, 0});

        const float slot_w = (rack.w - 20.0F) / 9.0F;
        const float track_y = rack.y + 48.0F;
        const float track_h = rack.h - 74.0F;
        for (std::size_t d = 0; d < 9; ++d) {
            const float sx = rack.x + 10.0F + static_cast<float>(d) * slot_w;
            const std::uint8_t pos = controls_.console.drawbars[m_idx][b_idx][d];
            const double norm = static_cast<double>(pos) / 8.0;
            const std::uint32_t pid = console_param_id(
                EventType::BankDrawbar, manual, static_cast<std::uint8_t>(b_idx * kDrawbarCount + d));
            const Color cap = (d == 0 || d == 1) ? kBrownCap
                            : (d == 2 || d == 3 || d == 5 || d == 8) ? kIvory : kBlackCap;
            const Rect hit_r{sx + 2.0F, track_y - 14.0F, slot_w - 4.0F, track_h + 30.0F};
            if (s) {
                s->draw_text_centered(kFootageLabels[d], {sx, rack.y + 30.0F, slot_w, 16.0F}, 10.0F, kMuted);
                const float bar_x = sx + slot_w * 0.32F;
                const float bar_w = slot_w * 0.36F;
                s->fill_rect({bar_x, track_y, bar_w, track_h}, {14, 14, 14, 255});
                const float pull_h = std::max(10.0F, track_h * static_cast<float>(norm));
                s->fill_rect({bar_x + 1.0F, track_y, bar_w - 2.0F, pull_h}, {150, 145, 134, 255});
                const float cap_y = track_y + pull_h - 10.0F;
                s->fill_rounded_rect({sx + 4.0F, cap_y, slot_w - 8.0F, 18.0F}, 3.0F, cap);
                s->outline_rounded_rect({sx + 4.0F, cap_y, slot_w - 8.0F, 18.0F}, 3.0F, kPanelBorder);
                char num[4];
                std::snprintf(num, sizeof(num), "%u", static_cast<unsigned>(pos));
                s->draw_text_centered(num, {sx, track_y + track_h + 4.0F, slot_w, 16.0F}, 11.0F, kBrass);
            }
            hits_.push_back({hit_r, pid, false, false, true, 8, -1.0, 0, 0, 0});
        }
    };

    draw_drawbar_rack(upper_rack, Manual::Upper, "UPPER DRAWBARS");
    draw_drawbar_rack(lower_rack, Manual::Lower, "LOWER DRAWBARS");

    // Center Performance Plate: Vibrato/Chorus, Percussion, Leslie Speed, Pedals, Expression
    if (s) {
        s->gradient_v(center_plate, {32, 31, 29, 255}, {19, 19, 18, 255});
        s->outline_rounded_rect(center_plate, 6.0F, kPanelBorder);
        s->draw_text_centered("CONSOLE & LESLIE", {center_plate.x, center_plate.y + 6.0F, center_plate.w, 18.0F}, 12.0F, kBrass);
    }

    const float pad = 10.0F;
    const float cw = center_plate.w - pad * 2.0F;
    float cy = center_plate.y + 28.0F;

    // Row 1: Vibrato/Chorus (Mode + Upper + Lower)
    const float row_h = 34.0F;
    const float col3 = (cw - 12.0F) / 3.0F;
    draw_selector(s, {center_plate.x + pad, cy, col3, row_h}, "SCANNER",
                  static_cast<std::uint32_t>(ExtendedParamId::ScannerMode), 5,
                  read_param_norm(static_cast<std::uint32_t>(ExtendedParamId::ScannerMode)),
                  scanner_mode_name(controls_.extended.scanner_mode));
    draw_toggle(s, {center_plate.x + pad + col3 + 6.0F, cy, col3, row_h}, "VIB UPPER",
                static_cast<std::uint32_t>(ExtendedParamId::VibratoUpper), controls_.extended.vibrato_upper);
    draw_toggle(s, {center_plate.x + pad + (col3 + 6.0F) * 2.0F, cy, col3, row_h}, "VIB LOWER",
                static_cast<std::uint32_t>(ExtendedParamId::VibratoLower), controls_.extended.vibrato_lower);
    cy += row_h + 8.0F;

    // Row 2: Percussion tablets (On, 2nd/3rd, Soft/Norm, Fast/Slow)
    const float col4 = (cw - 18.0F) / 4.0F;
    const auto& perc = controls_.console.percussion;
    draw_toggle(s, {center_plate.x + pad, cy, col4, row_h}, "PERC",
                console_param_id(EventType::Percussion, Manual::Upper, 0), perc.enabled);
    draw_toggle(s, {center_plate.x + pad + (col4 + 6.0F), cy, col4, row_h},
                perc.harmonic == PercussionHarmonic::Third ? "3RD" : "2ND",
                console_param_id(EventType::Percussion, Manual::Upper, 1), perc.harmonic == PercussionHarmonic::Third);
    draw_toggle(s, {center_plate.x + pad + (col4 + 6.0F) * 2.0F, cy, col4, row_h},
                perc.volume == PercussionVolume::Soft ? "SOFT" : "NORM",
                console_param_id(EventType::Percussion, Manual::Upper, 2), perc.volume == PercussionVolume::Soft);
    draw_toggle(s, {center_plate.x + pad + (col4 + 6.0F) * 3.0F, cy, col4, row_h},
                perc.decay == PercussionDecay::Fast ? "FAST" : "SLOW",
                console_param_id(EventType::Percussion, Manual::Upper, 3), perc.decay == PercussionDecay::Fast);
    cy += row_h + 8.0F;

    // Row 3: Leslie Half-Moon Switch (SLOW / STOP / FAST)
    const std::uint32_t spd_id = static_cast<std::uint32_t>(ExtendedParamId::LeslieSpeed);
    const std::array<std::string_view, 3> spd_labels{"LESLIE SLOW", "STOP", "LESLIE FAST"};
    for (int sp = 0; sp < 3; ++sp) {
        const Rect sr{center_plate.x + pad + static_cast<float>(sp) * (col3 + 6.0F), cy, col3, row_h};
        const bool sel = static_cast<int>(controls_.extended.leslie_speed) == sp;
        if (s) {
            s->fill_rounded_rect(sr, 5.0F, sel ? Color{44, 88, 72, 255} : Color{28, 28, 27, 255});
            s->outline_rounded_rect(sr, 5.0F, sel ? kCyan : kPanelBorder);
            s->draw_text_centered(spd_labels[static_cast<std::size_t>(sp)], sr, 11.0F, sel ? kIvory : kMuted);
        }
        hits_.push_back({sr, spd_id, false, false, false, 2, static_cast<double>(sp) / 2.0, 0, 0, 0});
    }
    cy += row_h + 10.0F;

    // Row 4: Quick Knobs (AO-28 Drive, Spring Mix, Expression)
    const float rem_h = std::max(54.0F, center_plate.y + center_plate.h - cy - 6.0F);
    const std::uint32_t ao_id = static_cast<std::uint32_t>(ExtendedParamId::Ao28Drive);
    const std::uint32_t sp_id = static_cast<std::uint32_t>(ExtendedParamId::SpringReverbMix);
    const std::uint32_t ex_id = console_param_id(EventType::Expression, Manual::Upper, 0);
    draw_knob(s, {center_plate.x + pad, cy, col3, rem_h}, "AO-28 DRIVE", ao_id,
              controls_.extended.ao28_drive, format_extended_parameter(ao_id, controls_.extended.ao28_drive));
    draw_knob(s, {center_plate.x + pad + col3 + 6.0F, cy, col3, rem_h}, "SPRING REV", sp_id,
              controls_.extended.spring_reverb_mix, format_extended_parameter(sp_id, controls_.extended.spring_reverb_mix));
    char expr_buf[16];
    std::snprintf(expr_buf, sizeof(expr_buf), "%.0f%%", controls_.console.expression * 100.0);
    draw_knob(s, {center_plate.x + pad + (col3 + 6.0F) * 2.0F, cy, col3, rem_h}, "SWELL", ex_id,
              controls_.console.expression, expr_buf);

    // Bottom half: Upper & Lower 61-key playable manuals!
    const float manuals_y = area.y + deck_h + 10.0F;
    const float manuals_h = area.h - deck_h - 10.0F;
    const float each_h = (manuals_h - 16.0F) * 0.37F;
    const float pedals_h = manuals_h - 16.0F - each_h * 2.0F;

    auto draw_manual = [&](Rect r, Manual manual, std::string_view label) {
        if (s) {
            s->fill_rounded_rect(r, 5.0F, {30, 22, 16, 255});
            s->outline_rounded_rect(r, 5.0F, kPanelBorder);
            s->draw_text(label, r.x + 10.0F, r.y + 4.0F, 11.0F, kBrass);
        }
        const float kx = r.x + 10.0F;
        const float ky = r.y + 20.0F;
        const float kw = r.w - 20.0F;
        const float kh = r.h - 26.0F;
        // 36 white keys in 61-note C2..C7 manual.
        const float ww = kw / 36.0F;
        int white_idx = 0;
        // First pass: white keys
        for (int midi = 36; midi <= 96; ++midi) {
            if (is_black_key(midi)) continue;
            const Rect kr{kx + static_cast<float>(white_idx) * ww, ky, ww - 1.0F, kh};
            const bool held = key_held_ && held_manual_ == manual && held_note_ == static_cast<std::uint8_t>(midi);
            if (s) {
                s->gradient_v(kr, held ? kAmber : kIvory, held ? kBrass : Color{216, 203, 178, 255});
                s->outline_rect(kr, {92, 84, 70, 255});
            }
            hits_.push_back({kr, 0, false, false, false, 0, -1.0, 6, static_cast<int>(manual), midi});
            ++white_idx;
        }
        // Second pass: black keys (hit-tested first because we check hits_ in reverse!)
        white_idx = 0;
        for (int midi = 36; midi <= 96; ++midi) {
            if (!is_black_key(midi)) {
                ++white_idx;
                continue;
            }
            const float bw = ww * 0.62F;
            const Rect kr{kx + static_cast<float>(white_idx) * ww - bw * 0.5F, ky, bw, kh * 0.60F};
            const bool held = key_held_ && held_manual_ == manual && held_note_ == static_cast<std::uint8_t>(midi);
            if (s) {
                s->fill_rounded_rect(kr, 2.0F, held ? kAmber : Color{24, 24, 22, 255});
                s->outline_rounded_rect(kr, 2.0F, {62, 58, 50, 255});
            }
            hits_.push_back({kr, 0, false, false, false, 0, -1.0, 6, static_cast<int>(manual), midi});
        }
    };

    draw_manual({area.x, manuals_y, area.w, each_h}, Manual::Upper, "UPPER MANUAL (C2 - C7)");
    draw_manual({area.x, manuals_y + each_h + 8.0F, area.w, each_h}, Manual::Lower, "LOWER MANUAL (C2 - C7)");

    // Pedals: the two drawbars, then the 25-note pedalboard.
    const float pedals_y = manuals_y + (each_h + 8.0F) * 2.0F;
    const Rect bars{area.x, pedals_y, 130.0F, pedals_h};
    const Rect board{bars.x + bars.w + 8.0F, pedals_y, area.w - bars.w - 8.0F, pedals_h};
    if (s) {
        s->gradient_v(bars, kPanelTop, kPanelBot);
        s->outline_rounded_rect(bars, 5.0F, kPanelBorder);
        s->fill_rounded_rect(board, 5.0F, {30, 22, 16, 255});
        s->outline_rounded_rect(board, 5.0F, kPanelBorder);
        s->draw_text("PEDALS (C2 - C4)", board.x + 10.0F, board.y + 4.0F, 11.0F, kBrass);
    }
    constexpr std::array<std::string_view, 2> kPedalFootage{"16'", "8'"};
    for (std::uint8_t d = 0; d < 2; ++d) {
        const float slot_w = bars.w * 0.5F;
        const float sx = bars.x + static_cast<float>(d) * slot_w;
        const float track_y = bars.y + 24.0F;
        const float track_h = std::max(16.0F, bars.h - 44.0F);
        const std::uint8_t pos = controls_.console.pedal_drawbars[d];
        if (s) {
            s->draw_text_centered(kPedalFootage[d], {sx, bars.y + 4.0F, slot_w, 16.0F}, 10.0F, kMuted);
            s->fill_rect({sx + slot_w * 0.4F, track_y, slot_w * 0.2F, track_h}, {14, 14, 14, 255});
            const float cap_y = track_y + track_h * static_cast<float>(pos) / 8.0F - 7.0F;
            s->fill_rounded_rect({sx + 14.0F, cap_y, slot_w - 28.0F, 14.0F}, 3.0F, kBrownCap);
            s->outline_rounded_rect({sx + 14.0F, cap_y, slot_w - 28.0F, 14.0F}, 3.0F, kPanelBorder);
            char num[4];
            std::snprintf(num, sizeof(num), "%u", static_cast<unsigned>(pos));
            s->draw_text_centered(num, {sx, track_y + track_h + 4.0F, slot_w, 14.0F}, 11.0F, kBrass);
        }
        // The hit area equals the track, so a click lands on the position shown.
        hits_.push_back({{sx + 6.0F, track_y, slot_w - 12.0F, track_h}, pedal_drawbar_id(d),
                         false, false, true, 8, -1.0, 0, 0, 0});
    }
    const float pw = (board.w - 20.0F) / 15.0F; // 15 white keys in C2..C4.
    const float py = board.y + 20.0F;
    const float ph = board.h - 26.0F;
    for (const bool black : {false, true}) { // Black keys last, so they are hit first.
        int white_idx = 0;
        for (int midi = 36; midi <= 60; ++midi) {
            if (is_black_key(midi) != black) {
                if (!is_black_key(midi)) ++white_idx;
                continue;
            }
            const float x = board.x + 10.0F + static_cast<float>(white_idx) * pw;
            const Rect kr = black ? Rect{x - pw * 0.28F, py, pw * 0.56F, ph * 0.60F}
                                  : Rect{x, py, pw - 3.0F, ph};
            const bool held = pedal_held_ && held_pedal_ == static_cast<std::uint8_t>(midi);
            if (s) {
                const Color wood = black ? Color{52, 34, 22, 255} : Color{176, 132, 84, 255};
                s->fill_rounded_rect(kr, 3.0F, held ? kAmber : wood);
                s->outline_rounded_rect(kr, 3.0F, kPanelBorder);
            }
            hits_.push_back({kr, 0, false, false, false, 0, -1.0, 9, 0, midi});
            if (!black) ++white_idx;
        }
    }
}

void ConsoleEditor::render_rotary_view(SoftwareSurface* s, Rect area) {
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
        draw_rotor_dial(horn_cx, dial_cy, dial_r, telemetry_.horn_angle_turns, telemetry_.horn_hz, "TREBLE HORN ROTOR", kAmber);
        draw_rotor_dial(drum_cx, dial_cy, dial_r, telemetry_.drum_angle_turns, telemetry_.drum_hz, "BASS DRUM ROTOR", kCyan);
    }

    // Leslie toggles & speed selector
    const float ctrl_y = dial_y + dial_h + 18.0F;
    const float pad = 14.0F;
    const float col3 = (leslie_panel.w - pad * 2.0F - 16.0F) / 3.0F;
    draw_toggle(s, {leslie_panel.x + pad, ctrl_y, col3, 36.0F},
                controls_.extended.leslie_enabled ? "CABINET: ON" : "CABINET: BYPASS",
                static_cast<std::uint32_t>(ExtendedParamId::LeslieEnabled), controls_.extended.leslie_enabled);
    draw_selector(s, {leslie_panel.x + pad + col3 + 8.0F, ctrl_y, col3, 36.0F}, "MODEL",
                  static_cast<std::uint32_t>(ExtendedParamId::LeslieModel), 1,
                  read_param_norm(static_cast<std::uint32_t>(ExtendedParamId::LeslieModel)),
                  controls_.extended.leslie_model == LeslieModel::Model122 ? "Leslie 122" : "Leslie 147");
    draw_selector(s, {leslie_panel.x + pad + (col3 + 8.0F) * 2.0F, ctrl_y, col3, 36.0F}, "SPEED",
                  static_cast<std::uint32_t>(ExtendedParamId::LeslieSpeed), 2,
                  read_param_norm(static_cast<std::uint32_t>(ExtendedParamId::LeslieSpeed)),
                  format_extended_parameter(static_cast<std::uint32_t>(ExtendedParamId::LeslieSpeed),
                                            read_param_norm(static_cast<std::uint32_t>(ExtendedParamId::LeslieSpeed))));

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
        const double norm = read_param_norm(pid);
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
                  k1_lbl, id1, read_param_norm(id1), format_extended_parameter(id1, read_param_norm(id1)));
        draw_knob(s, {fx_panel.x + 14.0F + (fcol3 + 8.0F) * 2.0F, fy, fcol3, frow_h - 6.0F},
                  k2_lbl, id2, read_param_norm(id2), format_extended_parameter(id2, read_param_norm(id2)));
        fy += frow_h;
    };

    draw_fx_row(controls_.extended.spring_reverb_enabled ? "SPRING: ON" : "SPRING: OFF",
                ExtendedParamId::SpringReverbEnabled, controls_.extended.spring_reverb_enabled,
                "SPRING MIX", ExtendedParamId::SpringReverbMix,
                "SPRING DECAY", ExtendedParamId::SpringReverbDecay);
    draw_fx_row(controls_.extended.room_reverb_enabled ? "ROOM: ON" : "ROOM: OFF",
                ExtendedParamId::RoomReverbEnabled, controls_.extended.room_reverb_enabled,
                "ROOM MIX", ExtendedParamId::RoomReverbMix,
                "ROOM SIZE", ExtendedParamId::RoomReverbSize);

    // EQ row (4 cols: EQ On, Low, Mid, High)
    const float fcol4 = (fw - 18.0F) / 4.0F;
    draw_toggle(s, {fx_panel.x + 14.0F, fy + frow_h * 0.25F, fcol4, 36.0F},
                controls_.extended.eq_enabled ? "EQ: ON" : "EQ: OFF",
                static_cast<std::uint32_t>(ExtendedParamId::EqEnabled), controls_.extended.eq_enabled);
    for (int b = 0; b < 3; ++b) {
        const auto pid = static_cast<std::uint32_t>(ExtendedParamId::EqLowDb) + static_cast<std::uint32_t>(b);
        const std::array<std::string_view, 3> lbls{"EQ LOW", "EQ MID", "EQ HIGH"};
        draw_knob(s, {fx_panel.x + 14.0F + static_cast<float>(b + 1) * (fcol4 + 6.0F), fy, fcol4, frow_h - 6.0F},
                  lbls[static_cast<std::size_t>(b)], pid, read_param_norm(pid), format_extended_parameter(pid, read_param_norm(pid)));
    }
    fy += frow_h;

    // Output row: Limiter, Output Gain, L/R Stereo Meters
    draw_toggle(s, {fx_panel.x + 14.0F, fy + frow_h * 0.25F, fcol3, 36.0F},
                controls_.extended.limiter_enabled ? "LIMITER: ON" : "LIMITER: OFF",
                static_cast<std::uint32_t>(ExtendedParamId::LimiterEnabled), controls_.extended.limiter_enabled);
    const auto out_id = static_cast<std::uint32_t>(ExtendedParamId::OutputGainDb);
    draw_knob(s, {fx_panel.x + 14.0F + fcol3 + 8.0F, fy, fcol3, frow_h - 6.0F},
              "OUTPUT GAIN", out_id, read_param_norm(out_id), format_extended_parameter(out_id, read_param_norm(out_id)));
    if (s) {
        const Rect mr{fx_panel.x + 14.0F + (fcol3 + 8.0F) * 2.0F, fy + 16.0F, fcol3, frow_h - 32.0F};
        s->fill_rounded_rect(mr, 4.0F, {16, 16, 15, 255});
        s->outline_rounded_rect(mr, 4.0F, kPanelBorder);
        const float bh = (mr.h - 14.0F) * 0.5F;
        const float lw = std::clamp(telemetry_.peak_left, 0.0F, 1.0F) * (mr.w - 12.0F);
        const float rw = std::clamp(telemetry_.peak_right, 0.0F, 1.0F) * (mr.w - 12.0F);
        s->fill_rect({mr.x + 6.0F, mr.y + 5.0F, lw, bh}, telemetry_.peak_left > 0.92F ? kRed : kGreen);
        s->fill_rect({mr.x + 6.0F, mr.y + 9.0F + bh, rw, bh}, telemetry_.peak_right > 0.92F ? kRed : kGreen);
        s->draw_text_centered("STEREO PEAK", {mr.x, fy, mr.w, 16.0F}, 10.5F, kMuted);
    }
}

void ConsoleEditor::render_setup_view(SoftwareSurface* s, Rect area) {
    const float gap = 12.0F;
    const float col_w = (area.w - gap) * 0.5F;
    const Rect left_p{area.x, area.y, col_w, area.h};
    const Rect right_p{area.x + col_w + gap, area.y, col_w, area.h};

    if (s) {
        s->gradient_v(left_p, kPanelTop, kPanelBot);
        s->outline_rounded_rect(left_p, 6.0F, kPanelBorder);
        s->draw_text("TONEWHEEL GENERATOR & AO-28 PREAMP", left_p.x + 14.0F, left_p.y + 12.0F, 14.5F, kBrass, FontFace::Serif);

        s->gradient_v(right_p, kPanelTop, kPanelBot);
        s->outline_rounded_rect(right_p, 6.0F, kPanelBorder);
        s->draw_text("MIDI PLAYABILITY, QUALITY & PROVENANCE", right_p.x + 14.0F, right_p.y + 12.0F, 14.5F, kBrass, FontFace::Serif);
    }

    const float pad = 14.0F;
    const float lw = left_p.w - pad * 2.0F;
    const float c2 = (lw - 10.0F) * 0.5F;
    float ly = left_p.y + 44.0F;

    draw_selector(s, {left_p.x + pad, ly, lw, 40.0F}, "TONEWHEEL GENERATOR CONDITION",
                  static_cast<std::uint32_t>(ExtendedParamId::TonewheelModel), 2,
                  read_param_norm(static_cast<std::uint32_t>(ExtendedParamId::TonewheelModel)),
                  format_extended_parameter(static_cast<std::uint32_t>(ExtendedParamId::TonewheelModel),
                                            read_param_norm(static_cast<std::uint32_t>(ExtendedParamId::TonewheelModel))));
    ly += 52.0F;

    const float kh = 104.0F;
    const std::array<std::pair<std::string_view, ExtendedParamId>, 4> kGenKnobs{{
        {"KEYCLICK", ExtendedParamId::KeyclickLevel},
        {"LEAKAGE / HUM", ExtendedParamId::LeakageLevel},
        {"TAP LOADING", ExtendedParamId::TapLoading},
        {"PEDAL SUSTAIN", ExtendedParamId::PedalSustain},
    }};
    for (std::size_t i = 0; i < 4; ++i) {
        const auto pid = static_cast<std::uint32_t>(kGenKnobs[i].second);
        const double norm = read_param_norm(pid);
        draw_knob(s, {left_p.x + pad + static_cast<float>(i % 2) * (c2 + 10.0F),
                      ly + static_cast<float>(i / 2) * kh, c2, kh - 6.0F},
                  kGenKnobs[i].first, pid, norm, format_extended_parameter(pid, norm));
    }
    ly += kh * 2.0F + 10.0F;

    draw_toggle(s, {left_p.x + pad, ly, c2, 36.0F},
                controls_.extended.ao28_enabled ? "AO-28 PREAMP: ON" : "AO-28 PREAMP: BYPASS",
                static_cast<std::uint32_t>(ExtendedParamId::Ao28Enabled), controls_.extended.ao28_enabled);
    draw_toggle(s, {left_p.x + pad + c2 + 10.0F, ly, c2, 36.0F},
                controls_.extended.ao28_swell_contour ? "SWELL CONTOUR: ON" : "SWELL CONTOUR: LINEAR",
                static_cast<std::uint32_t>(ExtendedParamId::Ao28SwellContour), controls_.extended.ao28_swell_contour);
    ly += 44.0F;
    const auto aod = static_cast<std::uint32_t>(ExtendedParamId::Ao28Drive);
    draw_knob(s, {left_p.x + pad, ly, lw, std::max(72.0F, left_p.y + left_p.h - ly - 10.0F)},
              "AO-28 12AU7 / 12BH7 TUBE DRIVE", aod, read_param_norm(aod), format_extended_parameter(aod, read_param_norm(aod)));

    // Right panel: Oversampling, Dry Bypass, MIDI Split, Provenance
    float ry = right_p.y + 44.0F;
    const float rw = right_p.w - pad * 2.0F;
    const float rc2 = (rw - 10.0F) * 0.5F;
    draw_selector(s, {right_p.x + pad, ry, rc2, 42.0F}, "TUBE OVERSAMPLING",
                  static_cast<std::uint32_t>(ExtendedParamId::Oversampling), 2,
                  read_param_norm(static_cast<std::uint32_t>(ExtendedParamId::Oversampling)),
                  format_extended_parameter(static_cast<std::uint32_t>(ExtendedParamId::Oversampling),
                                            read_param_norm(static_cast<std::uint32_t>(ExtendedParamId::Oversampling))));
    draw_toggle(s, {right_p.x + pad + rc2 + 10.0F, ry, rc2, 42.0F},
                controls_.extended.dry_bypass_mode ? "DRY BYPASS: ACTIVE" : "FULL VINTAGE CHAIN",
                static_cast<std::uint32_t>(ExtendedParamId::DryBypassMode), controls_.extended.dry_bypass_mode);
    ry += 56.0F;

    draw_toggle(s, {right_p.x + pad, ry, rc2, 42.0F},
                controls_.extended.midi_split_enabled ? "KEYBOARD SPLIT: ON" : "KEYBOARD SPLIT: OFF",
                static_cast<std::uint32_t>(ExtendedParamId::MidiSplitEnabled), controls_.extended.midi_split_enabled);
    draw_selector(s, {right_p.x + pad + rc2 + 10.0F, ry, rc2, 42.0F}, "SPLIT POINT",
                  static_cast<std::uint32_t>(ExtendedParamId::MidiSplitNote), 60,
                  read_param_norm(static_cast<std::uint32_t>(ExtendedParamId::MidiSplitNote)),
                  format_extended_parameter(static_cast<std::uint32_t>(ExtendedParamId::MidiSplitNote),
                                            read_param_norm(static_cast<std::uint32_t>(ExtendedParamId::MidiSplitNote))));
    ry += 62.0F;

    // This organ: how old it is, how noisy, and which individual instrument.
    const std::array<std::pair<std::string_view, ExtendedParamId>, 3> kOrganKnobs{{
        {"AGEING", ExtendedParamId::Ageing},
        {"NOISE FLOOR", ExtendedParamId::NoiseFloor},
        {"ORGAN SERIAL", ExtendedParamId::OrganSerial},
    }};
    const float c3 = (rw - 20.0F) / 3.0F;
    for (std::size_t i = 0; i < 3; ++i) {
        const auto pid = static_cast<std::uint32_t>(kOrganKnobs[i].second);
        const double norm = read_param_norm(pid);
        draw_knob(s, {right_p.x + pad + static_cast<float>(i) * (c3 + 10.0F), ry, c3, 98.0F},
                  kOrganKnobs[i].first, pid, norm, format_extended_parameter(pid, norm));
    }
    ry += 104.0F;
    draw_toggle(s, {right_p.x + pad, ry, rw, 30.0F},
                controls_.extended.generator_run ? "GENERATOR MOTOR: RUNNING" : "GENERATOR MOTOR: OFF",
                static_cast<std::uint32_t>(ExtendedParamId::GeneratorRun), controls_.extended.generator_run);
    ry += 38.0F;

    if (s) {
        const Rect info_r{right_p.x + pad, ry, rw, std::max(120.0F, right_p.y + right_p.h - ry - 14.0F)};
        s->fill_rounded_rect(info_r, 5.0F, {20, 21, 20, 255});
        s->outline_rounded_rect(info_r, 5.0F, kPanelBorder);
        s->draw_text("ENGINEERING & PROVENANCE", info_r.x + 12.0F, info_r.y + 10.0F, 12.5F, kBrass);
        s->draw_text(
            "91 Shared Free-Running Tonewheels  |  4 Drawbar Banks  |  18 Fixed Presets\n"
            "M3: 9-Contact Keyclick + Tap-Loading + Percussion 9th-Drawbar Steal\n"
            "M4: 9-Section LC Scanner (V1-V3 / C1-C3, 412/60 Hz Capacitive Rotor)\n"
            "M5: Oversampled AO-28 Tube Preamp & Frequency-Dependent Swell Contour\n"
            "M6/M7: Leslie 122/147 6550 Push-Pull Amp + 800 Hz Passive Crossover\n"
            "       + Dual-Rotor Horn/Drum Doppler & Stereo Virtual Microphones\n"
            "MIDI: Ch 1 Upper / Ch 2 Lower / Ch 3 Pedals | CC11 Swell | CC1/64 Leslie | CC12-20 Bars | PC Preset\n"
            "Voicing: Analytical atlas-derived model (no fabricated hardware claims).",
            info_r.x + 12.0F, info_r.y + 34.0F, 11.5F, kMuted);
    }
}

void ConsoleEditor::render_presets_view(SoftwareSurface* s, Rect area) {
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
    const std::size_t entries = user ? user_presets_.size() : filtered.size();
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
                const bool current = user_presets_[idx] == active_user_;
                if (s) {
                    s->fill_rounded_rect(ur, 4.0F, current ? Color{62, 52, 34, 255} : Color{25, 25, 24, 255});
                    s->outline_rounded_rect(ur, 4.0F, current ? kAmber : kPanelBorder);
                    s->draw_text(user_presets_[idx], ur.x + 10.0F, ur.y + 12.0F, 12.5F, current ? kBrass : kIvory);
                }
                hits_.push_back({ur, 0, false, false, false, 0, -1.0, 8, static_cast<int>(idx), 0});
                continue;
            }
            const std::size_t pi = filtered[idx];
            const auto& p = all[pi];
            const Rect rr{area.x + 14.0F + static_cast<float>(c) * (col_w + 8.0F),
                          list_y + static_cast<float>(r) * row_h, col_w, row_h - 4.0F};
            const bool active = pi == active_preset_;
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

void ConsoleEditor::mouse_down(float x, float y, int width, int height) {
    rebuild_layout_and_render(nullptr, width, height);
    // Reverse order so overlapping elements (e.g. black keys over white keys) hit first.
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        if (!it->bounds.contains(x, y)) continue;
        const ControlHit hit = *it;
        if (hit.action_kind == 1) {
            tab_ = static_cast<EditorTab>(hit.action_arg);
            return;
        }
        if (hit.action_kind == 2 || hit.action_kind == 3) {
            const std::size_t next = (hit.action_kind == 2)
                ? (active_preset_ == 0 ? kFactoryPresetCount - 1 : active_preset_ - 1)
                : ((active_preset_ + 1) % kFactoryPresetCount);
            active_preset_ = next;
            active_user_.clear();
            FactoryPreset fp{};
            if (factory_preset_by_index(next, fp)) controls_ = fp.controls;
            if (callbacks_.on_preset_load) callbacks_.on_preset_load(next);
            return;
        }
        if (hit.action_kind == 4) {
            active_preset_ = static_cast<std::size_t>(hit.action_arg);
            active_user_.clear();
            FactoryPreset fp{};
            if (factory_preset_by_index(active_preset_, fp)) controls_ = fp.controls;
            if (callbacks_.on_preset_load) callbacks_.on_preset_load(active_preset_);
            return;
        }
        if (hit.action_kind == 5) {
            selected_category_ = hit.action_arg;
            preset_scroll_ = 0;
            return;
        }
        if (hit.action_kind == 7) {
            selected_category_ = kUserCategory;
            preset_scroll_ = 0;
            if (callbacks_.on_user_save) callbacks_.on_user_save();
            return;
        }
        if (hit.action_kind == 8) {
            const auto index = static_cast<std::size_t>(hit.action_arg);
            if (index < user_presets_.size()) {
                active_user_ = user_presets_[index];
                if (callbacks_.on_user_load) callbacks_.on_user_load(active_user_);
            }
            return;
        }
        if (hit.action_kind == 6) {
            key_held_ = true;
            held_manual_ = static_cast<Manual>(hit.action_arg);
            held_note_ = static_cast<std::uint8_t>(hit.action_arg2);
            if (callbacks_.on_note) callbacks_.on_note(held_manual_, held_note_, true);
            return;
        }

        if (hit.action_kind == 9) {
            pedal_held_ = true;
            held_pedal_ = static_cast<std::uint8_t>(hit.action_arg2);
            if (callbacks_.on_pedal) callbacks_.on_pedal(held_pedal_, true);
            return;
        }

        // Parameter control
        const double cur = read_param_norm(hit.param_id);
        if (hit.fixed_value >= 0.0) {
            emit_param_begin(hit.param_id, hit.fixed_value);
            emit_param_change(hit.param_id, hit.fixed_value);
            emit_param_end(hit.param_id);
            return;
        }
        if (hit.is_toggle) {
            const double next = cur >= 0.5 ? 0.0 : 1.0;
            emit_param_begin(hit.param_id, next);
            emit_param_change(hit.param_id, next);
            emit_param_end(hit.param_id);
            return;
        }
        if (hit.is_stepped && hit.steps > 0) {
            const auto step = static_cast<std::uint32_t>(std::floor(cur * static_cast<double>(hit.steps) + 0.5));
            const std::uint32_t next_step = (step + 1U) % (hit.steps + 1U);
            const double next = static_cast<double>(next_step) / static_cast<double>(hit.steps);
            emit_param_begin(hit.param_id, next);
            emit_param_change(hit.param_id, next);
            emit_param_end(hit.param_id);
            return;
        }

        dragging_ = true;
        drag_hit_ = hit;
        drag_start_y_ = y;
        drag_start_norm_ = cur;
        emit_param_begin(hit.param_id, cur);
        // For drawbars (8 steps, vertical pull-down), immediately jump to clicked position!
        if (hit.steps == 8 && hit.is_vertical) {
            const double frac = std::clamp(static_cast<double>(y - hit.bounds.y) /
                                           std::max(1.0, static_cast<double>(hit.bounds.h)), 0.0, 1.0);
            const double snapped = std::round(frac * 8.0) / 8.0;
            emit_param_change(hit.param_id, snapped);
        }
        return;
    }
}

void ConsoleEditor::mouse_move(float x, float y, int width, int height) {
    (void)x;
    (void)width;
    (void)height;
    if (!dragging_) return;
    if (drag_hit_.steps == 8 && drag_hit_.is_vertical) {
        const double frac = std::clamp(static_cast<double>(y - drag_hit_.bounds.y) /
                                       std::max(1.0, static_cast<double>(drag_hit_.bounds.h)), 0.0, 1.0);
        const double snapped = std::round(frac * 8.0) / 8.0;
        emit_param_change(drag_hit_.param_id, snapped);
    } else {
        const double delta = static_cast<double>(drag_start_y_ - y) / 140.0;
        emit_param_change(drag_hit_.param_id, std::clamp(drag_start_norm_ + delta, 0.0, 1.0));
    }
}

void ConsoleEditor::mouse_up(float x, float y, int width, int height) {
    (void)x;
    (void)y;
    (void)width;
    (void)height;
    if (dragging_) {
        dragging_ = false;
        emit_param_end(drag_hit_.param_id);
    }
    if (key_held_) {
        key_held_ = false;
        if (callbacks_.on_note) callbacks_.on_note(held_manual_, held_note_, false);
    }
    if (pedal_held_) {
        pedal_held_ = false;
        if (callbacks_.on_pedal) callbacks_.on_pedal(held_pedal_, false);
    }
}

void ConsoleEditor::mouse_wheel(float delta_y) {
    if (tab_ == EditorTab::Presets) {
        preset_scroll_ = std::max(0, preset_scroll_ + (delta_y < 0.0F ? 1 : -1));
    }
}

} // namespace hammond::ui
