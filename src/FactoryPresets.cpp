#include "hammond/FactoryPresets.h"

#include <array>

namespace hammond {
namespace {

[[nodiscard]] ProductionControls make_patch(
    DrawbarPositions upper_b,
    DrawbarPositions lower_b,
    PedalDrawbarPositions pedals,
    bool perc_on, bool perc_third, bool perc_soft, bool perc_fast,
    ScannerMode scan_mode, bool vib_u, bool vib_l,
    TonewheelModel tw_model, double keyclick, double leakage,
    bool ao28_on, double ao28_drive,
    bool spring_on, double spring_mix,
    bool leslie_on, LeslieModel leslie_model, LeslieSpeed leslie_speed, double leslie_drive,
    bool room_on = false, double room_mix = 0.18,
    bool eq_on = false, double eq_lo = 0.0, double eq_mid = 0.0, double eq_hi = 0.0,
    bool dry_bypass = false) noexcept {
    ProductionControls pc{};
    pc.console.drawbars[0][0] = {8, 8, 8, 0, 0, 0, 0, 0, 0};
    pc.console.drawbars[0][1] = upper_b;
    pc.console.drawbars[1][0] = {8, 4, 8, 0, 0, 0, 0, 0, 0};
    pc.console.drawbars[1][1] = lower_b;
    pc.console.selected_banks = {DrawbarBank::B, DrawbarBank::B};
    pc.console.route_enabled = {true, true};
    pc.console.expression = 0.88;
    pc.console.pedal_drawbars = pedals;
    pc.console.percussion.enabled = perc_on;
    pc.console.percussion.harmonic = perc_third ? PercussionHarmonic::Third : PercussionHarmonic::Second;
    pc.console.percussion.volume = perc_soft ? PercussionVolume::Soft : PercussionVolume::Normal;
    pc.console.percussion.decay = perc_fast ? PercussionDecay::Fast : PercussionDecay::Slow;

    auto& e = pc.extended;
    e.tonewheel_model = tw_model;
    e.keyclick_level = keyclick;
    e.leakage_level = leakage;
    e.scanner_mode = scan_mode;
    e.vibrato_upper = vib_u;
    e.vibrato_lower = vib_l;
    e.ao28_enabled = ao28_on;
    e.ao28_drive = ao28_drive;
    e.spring_reverb_enabled = spring_on;
    e.spring_reverb_mix = spring_mix;
    e.leslie_enabled = leslie_on;
    e.leslie_model = leslie_model;
    e.leslie_speed = leslie_speed;
    e.leslie_amp_drive = leslie_drive;
    e.room_reverb_enabled = room_on;
    e.room_reverb_mix = room_mix;
    e.eq_enabled = eq_on;
    e.eq_low_db = eq_lo;
    e.eq_mid_db = eq_mid;
    e.eq_high_db = eq_hi;
    e.dry_bypass_mode = dry_bypass;
    return pc;
}

const std::array<FactoryPreset, kFactoryPresetCount> kPresets{{
    // --- JAZZ (8) ---
    {"Jimmy's 888000000", "Jazz", "Iconic 888 jazz organ with 3rd soft fast percussion and C3",
     make_patch({8,8,8,0,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {6,4}, true, true, true, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.50, 0.30,
                true, 0.28, true, 0.18, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.25)},
    {"Green Onions Groove", "Jazz", "Punchy soulful 8888 groove with warm AO-28 grit",
     make_patch({8,8,8,8,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {7,4}, false, false, false, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.55, 0.35,
                true, 0.38, true, 0.16, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.35)},
    {"Jazz Ballad Warmth", "Jazz", "Intimate late-night 838 registration with soft C2 chorus",
     make_patch({8,3,8,0,0,0,0,0,0}, {6,2,6,0,0,0,0,0,0}, {5,2}, false, false, true, false,
                ScannerMode::C2, true, true, TonewheelModel::Vintage1958, 0.30, 0.25,
                true, 0.18, true, 0.24, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.18, true, 0.20)},
    {"Bebop Comping", "Jazz", "Crisp 808000008 with 2nd normal fast percussion",
     make_patch({8,0,8,0,0,0,0,0,8}, {8,0,8,0,0,0,0,0,0}, {5,3}, true, false, false, true,
                ScannerMode::V3, true, false, TonewheelModel::Vintage1958, 0.60, 0.25,
                true, 0.25, true, 0.14, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.28)},
    {"Blue Note Trio", "Jazz", "Classic 888 trio lead with 2nd soft fast percussion",
     make_patch({8,8,8,0,0,0,0,0,0}, {8,3,8,0,0,0,0,0,0}, {6,4}, true, false, true, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.48, 0.30,
                true, 0.30, true, 0.18, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.28)},
    {"Cocktail Lounge", "Jazz", "Mellow 008400000 with gentle 3rd slow percussion",
     make_patch({0,0,8,4,0,0,0,0,0}, {0,0,6,2,0,0,0,0,0}, {4,2}, true, true, true, false,
                ScannerMode::C1, true, true, TonewheelModel::RecappedClean, 0.25, 0.15,
                true, 0.15, true, 0.25, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.15)},
    {"Hard Bop Shout", "Jazz", "Full brassy 888642000 for big band shout choruses",
     make_patch({8,8,8,6,4,2,0,0,0}, {8,6,8,4,0,0,0,0,0}, {7,5}, false, false, false, true,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.55, 0.35,
                true, 0.45, true, 0.18, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.42)},
    {"Midnight Velvet", "Jazz", "Pure 8' flute tone with subtle V1 vibrato and studio room",
     make_patch({0,0,8,0,0,0,0,0,0}, {0,0,6,0,0,0,0,0,0}, {4,0}, true, false, true, false,
                ScannerMode::V1, true, false, TonewheelModel::RecappedClean, 0.20, 0.12,
                true, 0.12, false, 0.0, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.14, true, 0.28)},

    // --- GOSPEL (7) ---
    {"Sunday Morning Full", "Gospel", "All drawbars out, lush C3 chorus, Leslie 122 Fast",
     make_patch({8,8,8,8,8,8,8,8,8}, {8,8,8,6,4,2,0,0,0}, {8,6}, false, false, false, true,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.45, 0.30,
                true, 0.36, true, 0.26, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.35, true, 0.22)},
    {"Gospel Shout Choir", "Gospel", "Cutting 888866448 choir backing with Leslie 122 Fast",
     make_patch({8,8,8,8,6,6,4,4,8}, {8,6,8,4,2,0,0,0,0}, {8,5}, false, false, false, true,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.50, 0.32,
                true, 0.42, true, 0.22, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.40)},
    {"Sanctuary Prayer", "Gospel", "Warm 848420000 devotional bed with hall ambience",
     make_patch({8,4,8,4,2,0,0,0,0}, {8,4,6,2,0,0,0,0,0}, {7,4}, false, false, true, false,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.28, 0.22,
                true, 0.20, true, 0.25, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.20, true, 0.34)},
    {"Preacher Chords", "Gospel", "Expressive 888444000 with 3rd soft fast percussion",
     make_patch({8,8,8,4,4,4,0,0,0}, {8,4,8,2,0,0,0,0,0}, {7,5}, true, true, true, true,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.42, 0.28,
                true, 0.32, true, 0.22, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.30)},
    {"Hammond Cathedral", "Gospel", "Majestic full console registration in large acoustic hall",
     make_patch({8,8,8,6,6,6,6,6,8}, {8,6,8,6,4,4,2,2,4}, {8,7}, false, false, false, false,
                ScannerMode::C3, true, true, TonewheelModel::RecappedClean, 0.30, 0.18,
                true, 0.22, true, 0.20, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.22, true, 0.42)},
    {"Altar Call Warm", "Gospel", "Lush 868400000 with gentle C2 chorus",
     make_patch({8,6,8,4,0,0,0,0,0}, {6,4,6,0,0,0,0,0,0}, {6,3}, false, false, true, false,
                ScannerMode::C2, true, true, TonewheelModel::Vintage1958, 0.25, 0.20,
                true, 0.18, true, 0.28, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.18)},
    {"Revival Screamer", "Gospel", "Fiery full-drawbar Leslie 147 shout",
     make_patch({8,8,8,8,8,8,8,8,8}, {8,8,8,8,0,0,0,0,0}, {8,6}, false, false, false, true,
                ScannerMode::C3, true, true, TonewheelModel::AgedGritty, 0.60, 0.45,
                true, 0.62, true, 0.20, true, LeslieModel::Model147, LeslieSpeed::Fast, 0.60)},

    // --- ROCK & PROG (7) ---
    {"Deep Purple Roar", "Rock", "Searing 888800000 through hot AO-28 and Leslie 147 Fast",
     make_patch({8,8,8,8,0,0,0,0,0}, {8,8,8,0,0,0,0,0,0}, {8,5}, false, false, false, true,
                ScannerMode::C3, false, false, TonewheelModel::AgedGritty, 0.70, 0.45,
                true, 0.85, true, 0.12, true, LeslieModel::Model147, LeslieSpeed::Fast, 0.80,
                false, 0.0, true, 1.5, 2.5, 1.0)},
    {"Classic Arena Rock", "Rock", "Driving 888864224 with C3 and overdriven 147",
     make_patch({8,8,8,8,6,4,2,2,4}, {8,6,8,4,0,0,0,0,0}, {7,4}, false, false, false, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.62, 0.38,
                true, 0.65, true, 0.16, true, LeslieModel::Model147, LeslieSpeed::Fast, 0.62)},
    {"Prog Lead Screamer", "Rock", "Full 888888888 with 3rd normal fast percussion and 147",
     make_patch({8,8,8,8,8,8,8,8,8}, {8,4,8,4,0,0,0,0,0}, {6,4}, true, true, false, true,
                ScannerMode::C3, false, false, TonewheelModel::AgedGritty, 0.75, 0.40,
                true, 0.75, true, 0.15, true, LeslieModel::Model147, LeslieSpeed::Fast, 0.70)},
    {"Psychedelic 1968", "Rock", "Hollow 808808008 with V3 vibrato and spring tank",
     make_patch({8,0,8,8,0,8,0,0,8}, {8,0,8,0,0,0,0,0,0}, {5,3}, false, false, false, true,
                ScannerMode::V3, true, true, TonewheelModel::AgedGritty, 0.65, 0.48,
                true, 0.60, true, 0.38, true, LeslieModel::Model147, LeslieSpeed::Fast, 0.55)},
    {"Southern Rock Swell", "Rock", "Warm gritty 888640000 with C3 and Leslie 122 Fast",
     make_patch({8,8,8,6,4,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {6,4}, false, false, false, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.58, 0.35,
                true, 0.52, true, 0.18, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.48)},
    {"Hard Rock Crunch", "Rock", "Heavy riffing 888844000 on slow Leslie 147",
     make_patch({8,8,8,8,4,4,0,0,0}, {8,8,6,0,0,0,0,0,0}, {7,4}, false, false, false, true,
                ScannerMode::C1, false, false, TonewheelModel::AgedGritty, 0.72, 0.50,
                true, 0.88, true, 0.10, true, LeslieModel::Model147, LeslieSpeed::Slow, 0.82)},
    {"Direct Overdrive Stack", "Rock", "Bypassed Leslie for raw Jon Lord tube-stack growl",
     make_patch({8,8,8,8,8,8,8,8,8}, {8,8,8,0,0,0,0,0,0}, {7,5}, false, false, false, true,
                ScannerMode::C3, false, false, TonewheelModel::AgedGritty, 0.68, 0.45,
                true, 0.95, true, 0.14, false, LeslieModel::Model147, LeslieSpeed::Stop, 0.50,
                true, 0.16, true, 2.0, 3.0, -1.5)},

    // --- BLUES & SOUL (7) ---
    {"Memphis Soul", "Blues & Soul", "Classic 888 with 3rd normal fast percussion and 122 Slow",
     make_patch({8,8,8,0,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {6,4}, true, true, false, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.55, 0.32,
                true, 0.35, true, 0.22, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.32)},
    {"Chicago Blues Shuffle", "Blues & Soul", "Gritty 888600000 shuffle with warm tube bite",
     make_patch({8,8,8,6,0,0,0,0,0}, {8,6,6,0,0,0,0,0,0}, {6,3}, false, false, false, true,
                ScannerMode::C3, true, false, TonewheelModel::AgedGritty, 0.62, 0.42,
                true, 0.55, true, 0.20, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.50)},
    {"Stax Pocket", "Blues & Soul", "Tight 886400000 rhythm organ with 2nd percussion",
     make_patch({8,8,6,4,0,0,0,0,0}, {8,4,6,0,0,0,0,0,0}, {5,3}, true, false, false, true,
                ScannerMode::C2, true, false, TonewheelModel::Vintage1958, 0.58, 0.30,
                true, 0.38, true, 0.16, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.34)},
    {"Slow Blues Cry", "Blues & Soul", "Weeping 848800000 with expressive AO-28 saturation",
     make_patch({8,4,8,8,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {6,3}, false, false, true, false,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.48, 0.35,
                true, 0.50, true, 0.26, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.44)},
    {"Motown Sweet", "Blues & Soul", "Bright shimmering 088642000 on recapped B-3",
     make_patch({0,8,8,6,4,2,0,0,0}, {0,6,8,4,0,0,0,0,0}, {5,2}, false, false, false, true,
                ScannerMode::C3, true, true, TonewheelModel::RecappedClean, 0.40, 0.18,
                true, 0.24, true, 0.24, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.26)},
    {"Delta Grit", "Blues & Soul", "Raw 888400008 on aged generator and Leslie 147",
     make_patch({8,8,8,4,0,0,0,0,8}, {8,4,6,0,0,0,0,0,0}, {6,3}, false, false, false, true,
                ScannerMode::C2, true, false, TonewheelModel::AgedGritty, 0.68, 0.52,
                true, 0.70, true, 0.22, true, LeslieModel::Model147, LeslieSpeed::Slow, 0.62)},
    {"Soulful Swell Pad", "Blues & Soul", "Warm 868642000 vocal backing pad",
     make_patch({8,6,8,6,4,2,0,0,0}, {8,4,6,4,0,0,0,0,0}, {6,4}, false, false, true, false,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.32, 0.24,
                true, 0.26, true, 0.22, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.24, true, 0.24)},

    // --- FUNK & R&B (5) ---
    {"Funky Perc Stabs", "Funk & R&B", "Ultra-percussive 888 with heavy keyclick and braked Leslie",
     make_patch({8,8,8,0,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {5,3}, true, true, false, true,
                ScannerMode::C3, false, false, TonewheelModel::Vintage1958, 0.80, 0.28,
                true, 0.40, true, 0.10, true, LeslieModel::Model122, LeslieSpeed::Stop, 0.36)},
    {"Clav-Style Chop", "Funk & R&B", "Snappy 008800008 rhythmic comping on stopped 147",
     make_patch({0,0,8,8,0,0,0,0,8}, {0,0,8,4,0,0,0,0,0}, {4,2}, true, false, false, true,
                ScannerMode::C1, false, false, TonewheelModel::RecappedClean, 0.85, 0.20,
                true, 0.45, false, 0.0, true, LeslieModel::Model147, LeslieSpeed::Stop, 0.42)},
    {"Neo-Soul Butter", "Funk & R&B", "Silky 848000000 chords with clean warmth and C2",
     make_patch({8,4,8,0,0,0,0,0,0}, {6,4,6,0,0,0,0,0,0}, {6,3}, false, false, true, false,
                ScannerMode::C2, true, true, TonewheelModel::RecappedClean, 0.32, 0.14,
                true, 0.20, true, 0.18, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.18, true, 0.20)},
    {"Tower Groove", "Funk & R&B", "Punchy East-Bay 888600004 funk lead",
     make_patch({8,8,8,6,0,0,0,0,4}, {8,4,8,0,0,0,0,0,0}, {6,4}, false, false, false, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.65, 0.30,
                true, 0.46, true, 0.14, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.42,
                false, 0.0, true, 1.0, 1.5, 2.0)},
    {"Acid Jazz Lead", "Funk & R&B", "Modern 888000008 with 3rd fast perc and V2",
     make_patch({8,8,8,0,0,0,0,0,8}, {8,4,8,0,0,0,0,0,0}, {6,4}, true, true, false, true,
                ScannerMode::V2, true, false, TonewheelModel::RecappedClean, 0.60, 0.20,
                true, 0.38, true, 0.16, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.35)},

    // --- BALLAD & POP (4) ---
    {"Whiter Shade Classic", "Ballad & Pop", "Timeless baroque 888600000 with C3 and 122 Slow",
     make_patch({8,8,8,6,0,0,0,0,0}, {8,4,8,4,0,0,0,0,0}, {7,4}, false, false, true, false,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.35, 0.25,
                true, 0.24, true, 0.24, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.22, true, 0.22)},
    {"Pop Ballad Pad", "Ballad & Pop", "Lush stereo 848422000 for pop and rock ballads",
     make_patch({8,4,8,4,2,2,0,0,0}, {6,4,6,2,0,0,0,0,0}, {6,3}, false, false, true, false,
                ScannerMode::C3, true, true, TonewheelModel::RecappedClean, 0.25, 0.16,
                true, 0.18, true, 0.20, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.18, true, 0.28)},
    {"Reggae Bubble", "Ballad & Pop", "Crisp 8' Kingston shuffle with stopped Leslie",
     make_patch({0,0,8,0,0,0,0,0,0}, {0,0,8,0,0,0,0,0,0}, {5,2}, true, false, true, true,
                ScannerMode::C1, false, false, TonewheelModel::Vintage1958, 0.60, 0.25,
                true, 0.22, true, 0.22, true, LeslieModel::Model122, LeslieSpeed::Stop, 0.20)},
    {"Ska Skank", "Ballad & Pop", "Tight offbeat 888 chops with spring reverb",
     make_patch({8,8,8,0,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {5,2}, false, false, false, true,
                ScannerMode::C1, false, false, TonewheelModel::Vintage1958, 0.75, 0.30,
                true, 0.32, true, 0.30, true, LeslieModel::Model147, LeslieSpeed::Stop, 0.30)},

    // --- SOLO, PEDAL & REFERENCE (4) ---
    {"Walking Bass & Solo", "Solo & Reference", "Balanced dual-manual + deep 8/6 pedal bass",
     make_patch({8,8,8,0,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {8,6}, true, true, true, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.45, 0.28,
                true, 0.28, true, 0.18, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.26)},
    {"Full Theatre Tibia", "Solo & Reference", "Rich 808008008 theatre organ with V3 and hall",
     make_patch({8,0,8,0,0,8,0,0,8}, {8,0,8,0,0,4,0,0,4}, {8,6}, false, false, false, false,
                ScannerMode::V3, true, true, TonewheelModel::RecappedClean, 0.22, 0.14,
                true, 0.16, true, 0.20, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.16, true, 0.45)},
    {"Recapped Studio Clean", "Solo & Reference", "Pristine freshly recapped B-3 + clean 122",
     make_patch({8,8,8,4,2,0,0,0,0}, {8,4,6,0,0,0,0,0,0}, {6,3}, false, false, true, false,
                ScannerMode::C3, true, false, TonewheelModel::RecappedClean, 0.30, 0.10,
                true, 0.15, true, 0.15, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.15)},
    {"Nominal Dry Reference", "Solo & Reference", "Bit-exact nominal dry engine bypass (888000000)",
     make_patch({8,8,8,0,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {0,0}, false, false, false, false,
                ScannerMode::C3, false, false, TonewheelModel::Vintage1958, 0.0, 0.0,
                false, 0.0, false, 0.0, false, LeslieModel::Model122, LeslieSpeed::Slow, 0.0,
                false, 0.0, false, 0.0, 0.0, 0.0, true)},
}};

} // namespace

std::span<const FactoryPreset, kFactoryPresetCount> factory_presets() noexcept {
    return kPresets;
}

bool factory_preset_by_index(std::size_t index, FactoryPreset& destination) noexcept {
    if (index >= kPresets.size()) return false;
    destination = kPresets[index];
    return true;
}

} // namespace hammond
