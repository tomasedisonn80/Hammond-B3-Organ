#include "SetupView.h"

#include <algorithm>
#include <array>
#include <utility>

namespace hammond::ui {

void SetupView::layout(SoftwareSurface* s, Rect area) {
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
                  model_.norm(static_cast<std::uint32_t>(ExtendedParamId::TonewheelModel)),
                  format_extended_parameter(static_cast<std::uint32_t>(ExtendedParamId::TonewheelModel),
                                            model_.norm(static_cast<std::uint32_t>(ExtendedParamId::TonewheelModel))));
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
        const double norm = model_.norm(pid);
        draw_knob(s, {left_p.x + pad + static_cast<float>(i % 2) * (c2 + 10.0F),
                      ly + static_cast<float>(i / 2) * kh, c2, kh - 6.0F},
                  kGenKnobs[i].first, pid, norm, format_extended_parameter(pid, norm));
    }
    ly += kh * 2.0F + 10.0F;

    draw_toggle(s, {left_p.x + pad, ly, c2, 36.0F},
                model_.controls.extended.ao28_enabled ? "AO-28 PREAMP: ON" : "AO-28 PREAMP: BYPASS",
                static_cast<std::uint32_t>(ExtendedParamId::Ao28Enabled), model_.controls.extended.ao28_enabled);
    draw_toggle(s, {left_p.x + pad + c2 + 10.0F, ly, c2, 36.0F},
                model_.controls.extended.ao28_swell_contour ? "SWELL CONTOUR: ON" : "SWELL CONTOUR: LINEAR",
                static_cast<std::uint32_t>(ExtendedParamId::Ao28SwellContour), model_.controls.extended.ao28_swell_contour);
    ly += 44.0F;
    const auto aod = static_cast<std::uint32_t>(ExtendedParamId::Ao28Drive);
    draw_knob(s, {left_p.x + pad, ly, lw, std::max(72.0F, left_p.y + left_p.h - ly - 10.0F)},
              "AO-28 12AU7 / 12BH7 TUBE DRIVE", aod, model_.norm(aod), format_extended_parameter(aod, model_.norm(aod)));

    // Right panel: Oversampling, Dry Bypass, MIDI Split, Provenance
    float ry = right_p.y + 44.0F;
    const float rw = right_p.w - pad * 2.0F;
    const float rc2 = (rw - 10.0F) * 0.5F;
    draw_selector(s, {right_p.x + pad, ry, rc2, 42.0F}, "TUBE OVERSAMPLING",
                  static_cast<std::uint32_t>(ExtendedParamId::Oversampling), 2,
                  model_.norm(static_cast<std::uint32_t>(ExtendedParamId::Oversampling)),
                  format_extended_parameter(static_cast<std::uint32_t>(ExtendedParamId::Oversampling),
                                            model_.norm(static_cast<std::uint32_t>(ExtendedParamId::Oversampling))));
    draw_toggle(s, {right_p.x + pad + rc2 + 10.0F, ry, rc2, 42.0F},
                model_.controls.extended.dry_bypass_mode ? "DRY BYPASS: ACTIVE" : "FULL VINTAGE CHAIN",
                static_cast<std::uint32_t>(ExtendedParamId::DryBypassMode), model_.controls.extended.dry_bypass_mode);
    ry += 56.0F;

    draw_toggle(s, {right_p.x + pad, ry, rc2, 42.0F},
                model_.controls.extended.midi_split_enabled ? "KEYBOARD SPLIT: ON" : "KEYBOARD SPLIT: OFF",
                static_cast<std::uint32_t>(ExtendedParamId::MidiSplitEnabled), model_.controls.extended.midi_split_enabled);
    draw_selector(s, {right_p.x + pad + rc2 + 10.0F, ry, rc2, 42.0F}, "SPLIT POINT",
                  static_cast<std::uint32_t>(ExtendedParamId::MidiSplitNote), 60,
                  model_.norm(static_cast<std::uint32_t>(ExtendedParamId::MidiSplitNote)),
                  format_extended_parameter(static_cast<std::uint32_t>(ExtendedParamId::MidiSplitNote),
                                            model_.norm(static_cast<std::uint32_t>(ExtendedParamId::MidiSplitNote))));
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
        const double norm = model_.norm(pid);
        draw_knob(s, {right_p.x + pad + static_cast<float>(i) * (c3 + 10.0F), ry, c3, 98.0F},
                  kOrganKnobs[i].first, pid, norm, format_extended_parameter(pid, norm));
    }
    ry += 104.0F;
    draw_toggle(s, {right_p.x + pad, ry, rw, 30.0F},
                model_.controls.extended.generator_run ? "GENERATOR MOTOR: RUNNING" : "GENERATOR MOTOR: OFF",
                static_cast<std::uint32_t>(ExtendedParamId::GeneratorRun), model_.controls.extended.generator_run);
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

} // namespace hammond::ui
