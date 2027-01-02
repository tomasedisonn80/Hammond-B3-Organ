#include "hammond/FactoryPresets.h"

#include <array>

namespace hammond {
namespace {

struct RealismCalibration {
    double tap_loading{0.38};
    double pedal_sustain{0.30};
    double spring_decay{0.44};
    double horn_drum_balance{0.52};
    double rise_time{0.48};
    double fall_time{0.50};
    double mic_distance{0.32};
    double mic_spread{0.78};
    double room_size{0.50};
    OversamplingFactor oversampling{OversamplingFactor::X2};
    double output_gain_db{0.0};
};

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
    bool dry_bypass = false,
    RealismCalibration cal = {}) noexcept {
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
    e.tap_loading = cal.tap_loading;
    e.pedal_sustain = cal.pedal_sustain;
    e.scanner_mode = scan_mode;
    e.vibrato_upper = vib_u;
    e.vibrato_lower = vib_l;
    e.ao28_enabled = ao28_on;
    e.ao28_drive = ao28_drive;
    e.ao28_swell_contour = !dry_bypass;
    e.spring_reverb_enabled = spring_on;
    e.spring_reverb_mix = spring_mix;
    e.spring_reverb_decay = cal.spring_decay;
    e.leslie_enabled = leslie_on;
    e.leslie_model = leslie_model;
    e.leslie_speed = leslie_speed;
    e.leslie_amp_drive = leslie_drive;
    e.leslie_horn_drum_balance = cal.horn_drum_balance;
    e.leslie_rise_time = cal.rise_time;
    e.leslie_fall_time = cal.fall_time;
    e.leslie_mic_distance = cal.mic_distance;
    e.leslie_mic_spread = cal.mic_spread;
    e.room_reverb_enabled = room_on;
    e.room_reverb_mix = room_mix;
    e.room_reverb_size = cal.room_size;
    e.eq_enabled = eq_on;
    e.eq_low_db = eq_lo;
    e.eq_mid_db = eq_mid;
    e.eq_high_db = eq_hi;
    e.output_gain_db = cal.output_gain_db;
    e.oversampling = cal.oversampling;
    e.dry_bypass_mode = dry_bypass;
    return pc;
}

const std::array<FactoryPreset, kFactoryPresetCount> kPresets{{
    // --- JAZZ (8) ---
    {"Jimmy's 888000000", "Jazz", "Iconic 888 jazz organ with 3rd soft fast percussion, C3, close-mic 122",
     make_patch({8,8,8,0,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {6,4}, true, true, true, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.52, 0.30,
                true, 0.26, true, 0.16, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.24,
                true, 0.12, false, 0.0, 0.0, 0.0, false,
                {0.40, 0.36, 0.38, 0.52, 0.46, 0.48, 0.28, 0.78, 0.36, OversamplingFactor::X2, 3.86})},
    {"Green Onions Groove", "Jazz", "Punchy soulful 8888 groove with warm AO-28 bite and tight 122",
     make_patch({8,8,8,8,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {7,4}, false, false, false, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.58, 0.36,
                true, 0.38, true, 0.14, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.36,
                false, 0.0, false, 0.0, 0.0, 0.0, false,
                {0.46, 0.28, 0.34, 0.54, 0.44, 0.46, 0.22, 0.72, 0.32, OversamplingFactor::X2, 3.51})},
    {"Jazz Ballad Warmth", "Jazz", "Intimate late-night 838 registration with soft C2 chorus & studio room",
     make_patch({8,3,8,0,0,0,0,0,0}, {6,2,6,0,0,0,0,0,0}, {5,2}, false, false, true, false,
                ScannerMode::C2, true, true, TonewheelModel::Vintage1958, 0.32, 0.24,
                true, 0.18, true, 0.22, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.18,
                true, 0.22, false, 0.0, 0.0, 0.0, false,
                {0.34, 0.44, 0.52, 0.49, 0.54, 0.58, 0.46, 0.84, 0.56, OversamplingFactor::X2, 3.44})},
    {"Bebop Comping", "Jazz", "Crisp 808000008 with 2nd normal fast percussion and fast 122 horn",
     make_patch({8,0,8,0,0,0,0,0,8}, {8,0,8,0,0,0,0,0,0}, {5,3}, true, false, false, true,
                ScannerMode::V3, true, false, TonewheelModel::Vintage1958, 0.62, 0.26,
                true, 0.26, true, 0.12, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.28,
                true, 0.10, false, 0.0, 0.0, 0.0, false,
                {0.38, 0.24, 0.32, 0.56, 0.42, 0.44, 0.24, 0.80, 0.34, OversamplingFactor::X2, 6.34})},
    {"Blue Note Trio", "Jazz", "Classic Rudy Van Gelder 888 trio lead with 2nd soft fast percussion",
     make_patch({8,8,8,0,0,0,0,0,0}, {8,3,8,0,0,0,0,0,0}, {6,4}, true, false, true, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.50, 0.32,
                true, 0.30, true, 0.15, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.28,
                true, 0.16, false, 0.0, 0.0, 0.0, false,
                {0.42, 0.38, 0.40, 0.51, 0.48, 0.50, 0.34, 0.76, 0.44, OversamplingFactor::X2, 3.35})},
    {"Cocktail Lounge", "Jazz", "Mellow 008400000 with gentle 3rd slow percussion on recapped B-3",
     make_patch({0,0,8,4,0,0,0,0,0}, {0,0,6,2,0,0,0,0,0}, {4,2}, true, true, true, false,
                ScannerMode::C1, true, true, TonewheelModel::RecappedClean, 0.26, 0.14,
                true, 0.14, true, 0.24, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.15,
                true, 0.18, false, 0.0, 0.0, 0.0, false,
                {0.28, 0.36, 0.50, 0.50, 0.54, 0.56, 0.44, 0.82, 0.48, OversamplingFactor::X2, 8.00})},
    {"Hard Bop Shout", "Jazz", "Full brassy 888642000 for big band shout choruses on fast 122",
     make_patch({8,8,8,6,4,2,0,0,0}, {8,6,8,4,0,0,0,0,0}, {7,5}, false, false, false, true,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.56, 0.36,
                true, 0.44, true, 0.16, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.42,
                true, 0.14, false, 0.0, 0.0, 0.0, false,
                {0.50, 0.30, 0.38, 0.54, 0.44, 0.48, 0.28, 0.84, 0.42, OversamplingFactor::X2, 2.90})},
    {"Midnight Velvet", "Jazz", "Pure 8' flute tone with subtle V1 vibrato and silky studio room",
     make_patch({0,0,8,0,0,0,0,0,0}, {0,0,6,0,0,0,0,0,0}, {4,0}, true, false, true, false,
                ScannerMode::V1, true, false, TonewheelModel::RecappedClean, 0.22, 0.12,
                true, 0.12, false, 0.0, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.14,
                true, 0.28, false, 0.0, 0.0, 0.0, false,
                {0.25, 0.45, 0.45, 0.50, 0.56, 0.60, 0.52, 0.86, 0.62, OversamplingFactor::X2, 8.63})},

    // --- GOSPEL (7) ---
    {"Sunday Morning Full", "Gospel", "All drawbars out, lush C3 chorus, wide sanctuary Leslie 122 Fast",
     make_patch({8,8,8,8,8,8,8,8,8}, {8,8,8,6,4,2,0,0,0}, {8,6}, false, false, false, true,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.48, 0.32,
                true, 0.36, true, 0.22, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.36,
                true, 0.24, false, 0.0, 0.0, 0.0, false,
                {0.56, 0.48, 0.52, 0.52, 0.46, 0.52, 0.48, 0.90, 0.66, OversamplingFactor::X2, 5.15})},
    {"Gospel Shout Choir", "Gospel", "Cutting 888866448 choir backing with energetic Leslie 122 Fast",
     make_patch({8,8,8,8,6,6,4,4,8}, {8,6,8,4,2,0,0,0,0}, {8,5}, false, false, false, true,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.54, 0.34,
                true, 0.42, true, 0.20, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.42,
                true, 0.20, false, 0.0, 0.0, 0.0, false,
                {0.54, 0.42, 0.46, 0.55, 0.42, 0.46, 0.38, 0.88, 0.58, OversamplingFactor::X2, 4.21})},
    {"Sanctuary Prayer", "Gospel", "Warm 848420000 devotional bed with rich sanctuary room ambience",
     make_patch({8,4,8,4,2,0,0,0,0}, {8,4,6,2,0,0,0,0,0}, {7,4}, false, false, true, false,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.28, 0.22,
                true, 0.20, true, 0.24, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.20,
                true, 0.34, false, 0.0, 0.0, 0.0, false,
                {0.38, 0.58, 0.56, 0.48, 0.56, 0.62, 0.58, 0.90, 0.74, OversamplingFactor::X2, 4.05})},
    {"Preacher Chords", "Gospel", "Expressive 888444000 with 3rd soft fast percussion and warm swell",
     make_patch({8,8,8,4,4,4,0,0,0}, {8,4,8,2,0,0,0,0,0}, {7,5}, true, true, true, true,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.44, 0.28,
                true, 0.32, true, 0.20, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.30,
                true, 0.22, false, 0.0, 0.0, 0.0, false,
                {0.46, 0.52, 0.48, 0.51, 0.48, 0.52, 0.42, 0.86, 0.60, OversamplingFactor::X2, 3.48})},
    {"Hammond Cathedral", "Gospel", "Majestic full console registration in large acoustic cathedral",
     make_patch({8,8,8,6,6,6,6,6,8}, {8,6,8,6,4,4,2,2,4}, {8,7}, false, false, false, false,
                ScannerMode::C3, true, true, TonewheelModel::RecappedClean, 0.30, 0.18,
                true, 0.22, true, 0.18, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.22,
                true, 0.44, false, 0.0, 0.0, 0.0, false,
                {0.48, 0.65, 0.54, 0.49, 0.60, 0.66, 0.72, 0.94, 0.88, OversamplingFactor::X2, 5.66})},
    {"Altar Call Warm", "Gospel", "Lush 868400000 with gentle C2 chorus and warm spring tank",
     make_patch({8,6,8,4,0,0,0,0,0}, {6,4,6,0,0,0,0,0,0}, {6,3}, false, false, true, false,
                ScannerMode::C2, true, true, TonewheelModel::Vintage1958, 0.26, 0.20,
                true, 0.18, true, 0.26, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.18,
                true, 0.24, false, 0.0, 0.0, 0.0, false,
                {0.36, 0.54, 0.56, 0.48, 0.54, 0.58, 0.50, 0.86, 0.62, OversamplingFactor::X2, 3.59})},
    {"Revival Screamer", "Gospel", "Fiery full-drawbar Leslie 147 shout with gritty 6550 bloom",
     make_patch({8,8,8,8,8,8,8,8,8}, {8,8,8,8,0,0,0,0,0}, {8,6}, false, false, false, true,
                ScannerMode::C3, true, true, TonewheelModel::AgedGritty, 0.64, 0.44,
                true, 0.62, true, 0.18, true, LeslieModel::Model147, LeslieSpeed::Fast, 0.62,
                true, 0.16, false, 0.0, 0.0, 0.0, false,
                {0.60, 0.40, 0.42, 0.56, 0.40, 0.44, 0.28, 0.86, 0.52, OversamplingFactor::X2, -0.19})},

    // --- ROCK & PROG (7) ---
    {"Deep Purple Roar", "Rock", "Searing 888800000 through hot AO-28, close-mic 147 Fast",
     make_patch({8,8,8,8,0,0,0,0,0}, {8,8,8,0,0,0,0,0,0}, {8,5}, false, false, false, true,
                ScannerMode::C3, false, false, TonewheelModel::AgedGritty, 0.74, 0.46,
                true, 0.86, true, 0.10, true, LeslieModel::Model147, LeslieSpeed::Fast, 0.84,
                true, 0.10, true, 1.5, 2.2, 0.8, false,
                {0.58, 0.22, 0.30, 0.58, 0.38, 0.42, 0.16, 0.72, 0.36, OversamplingFactor::X2, -1.23})},
    {"Classic Arena Rock", "Rock", "Driving 888864224 with C3 and overdriven close-mic 147",
     make_patch({8,8,8,8,6,4,2,2,4}, {8,6,8,4,0,0,0,0,0}, {7,4}, false, false, false, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.64, 0.38,
                true, 0.66, true, 0.14, true, LeslieModel::Model147, LeslieSpeed::Fast, 0.64,
                true, 0.14, false, 0.0, 0.0, 0.0, false,
                {0.52, 0.26, 0.36, 0.56, 0.42, 0.46, 0.22, 0.82, 0.48, OversamplingFactor::X2, -1.43})},
    {"Prog Lead Screamer", "Rock", "Full 888888888 with 3rd normal fast percussion and aggressive 147",
     make_patch({8,8,8,8,8,8,8,8,8}, {8,4,8,4,0,0,0,0,0}, {6,4}, true, true, false, true,
                ScannerMode::C3, false, false, TonewheelModel::AgedGritty, 0.78, 0.42,
                true, 0.76, true, 0.12, true, LeslieModel::Model147, LeslieSpeed::Fast, 0.74,
                false, 0.0, false, 0.0, 0.0, 0.0, false,
                {0.56, 0.24, 0.34, 0.59, 0.38, 0.42, 0.18, 0.78, 0.40, OversamplingFactor::X2, 0.37})},
    {"Psychedelic 1968", "Rock", "Hollow 808808008 with deep V3 vibrato and dripping Accutronics spring",
     make_patch({8,0,8,8,0,8,0,0,8}, {8,0,8,0,0,0,0,0,0}, {5,3}, false, false, false, true,
                ScannerMode::V3, true, true, TonewheelModel::AgedGritty, 0.68, 0.48,
                true, 0.60, true, 0.36, true, LeslieModel::Model147, LeslieSpeed::Fast, 0.56,
                true, 0.18, false, 0.0, 0.0, 0.0, false,
                {0.48, 0.32, 0.68, 0.55, 0.48, 0.52, 0.30, 0.88, 0.54, OversamplingFactor::X2, -0.42})},
    {"Southern Rock Swell", "Rock", "Warm gritty 888640000 with C3 and Leslie 122 Fast",
     make_patch({8,8,8,6,4,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {6,4}, false, false, false, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.58, 0.36,
                true, 0.52, true, 0.16, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.50,
                true, 0.14, false, 0.0, 0.0, 0.0, false,
                {0.48, 0.30, 0.42, 0.53, 0.44, 0.48, 0.26, 0.80, 0.44, OversamplingFactor::X2, 2.07})},
    {"Hard Rock Crunch", "Rock", "Heavy riffing 888844000 on close-mic slow Leslie 147",
     make_patch({8,8,8,8,4,4,0,0,0}, {8,8,6,0,0,0,0,0,0}, {7,4}, false, false, false, true,
                ScannerMode::C1, false, false, TonewheelModel::AgedGritty, 0.76, 0.50,
                true, 0.88, true, 0.08, true, LeslieModel::Model147, LeslieSpeed::Slow, 0.84,
                false, 0.0, false, 0.0, 0.0, 0.0, false,
                {0.62, 0.20, 0.28, 0.58, 0.40, 0.44, 0.14, 0.66, 0.32, OversamplingFactor::X2, -1.06})},
    {"Direct Overdrive Stack", "Rock", "Bypassed Leslie for raw Jon Lord AO-28 tube-stack roar",
     make_patch({8,8,8,8,8,8,8,8,8}, {8,8,8,0,0,0,0,0,0}, {7,5}, false, false, false, true,
                ScannerMode::C3, false, false, TonewheelModel::AgedGritty, 0.72, 0.46,
                true, 0.96, true, 0.12, false, LeslieModel::Model147, LeslieSpeed::Stop, 0.50,
                true, 0.16, true, 2.0, 2.8, -1.8, false,
                {0.64, 0.22, 0.36, 0.50, 0.50, 0.50, 0.25, 0.70, 0.42, OversamplingFactor::X2, 7.08})},

    // --- BLUES & SOUL (7) ---
    {"Memphis Soul", "Blues & Soul", "Classic 888 with 3rd normal fast percussion and warm 122 Slow",
     make_patch({8,8,8,0,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {6,4}, true, true, false, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.56, 0.34,
                true, 0.36, true, 0.20, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.34,
                true, 0.14, false, 0.0, 0.0, 0.0, false,
                {0.44, 0.32, 0.44, 0.52, 0.48, 0.50, 0.30, 0.76, 0.42, OversamplingFactor::X2, 5.92})},
    {"Chicago Blues Shuffle", "Blues & Soul", "Gritty 888600000 shuffle with warm tube bite and fast 122",
     make_patch({8,8,8,6,0,0,0,0,0}, {8,6,6,0,0,0,0,0,0}, {6,3}, false, false, false, true,
                ScannerMode::C3, true, false, TonewheelModel::AgedGritty, 0.64, 0.44,
                true, 0.56, true, 0.18, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.52,
                false, 0.0, false, 0.0, 0.0, 0.0, false,
                {0.52, 0.28, 0.40, 0.54, 0.44, 0.48, 0.24, 0.74, 0.38, OversamplingFactor::X2, 2.05})},
    {"Stax Pocket", "Blues & Soul", "Tight 886400000 rhythm organ with 2nd percussion & close-mic 122",
     make_patch({8,8,6,4,0,0,0,0,0}, {8,4,6,0,0,0,0,0,0}, {5,3}, true, false, false, true,
                ScannerMode::C2, true, false, TonewheelModel::Vintage1958, 0.60, 0.30,
                true, 0.38, true, 0.14, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.36,
                false, 0.0, false, 0.0, 0.0, 0.0, false,
                {0.44, 0.24, 0.34, 0.53, 0.46, 0.48, 0.22, 0.70, 0.34, OversamplingFactor::X2, 6.08})},
    {"Slow Blues Cry", "Blues & Soul", "Weeping 848800000 with expressive AO-28 saturation & room air",
     make_patch({8,4,8,8,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {6,3}, false, false, true, false,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.48, 0.36,
                true, 0.52, true, 0.24, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.46,
                true, 0.18, false, 0.0, 0.0, 0.0, false,
                {0.48, 0.42, 0.52, 0.51, 0.52, 0.56, 0.38, 0.82, 0.52, OversamplingFactor::X2, 2.15})},
    {"Motown Sweet", "Blues & Soul", "Bright shimmering 088642000 on freshly recapped B-3 & 122 Fast",
     make_patch({0,8,8,6,4,2,0,0,0}, {0,6,8,4,0,0,0,0,0}, {5,2}, false, false, false, true,
                ScannerMode::C3, true, true, TonewheelModel::RecappedClean, 0.42, 0.18,
                true, 0.24, true, 0.22, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.26,
                true, 0.16, false, 0.0, 0.0, 0.0, false,
                {0.34, 0.28, 0.48, 0.55, 0.46, 0.48, 0.34, 0.84, 0.44, OversamplingFactor::X2, 6.88})},
    {"Delta Grit", "Blues & Soul", "Raw 888400008 on aged generator and hot Leslie 147 Slow",
     make_patch({8,8,8,4,0,0,0,0,8}, {8,4,6,0,0,0,0,0,0}, {6,3}, false, false, false, true,
                ScannerMode::C2, true, false, TonewheelModel::AgedGritty, 0.70, 0.52,
                true, 0.72, true, 0.20, true, LeslieModel::Model147, LeslieSpeed::Slow, 0.64,
                false, 0.0, false, 0.0, 0.0, 0.0, false,
                {0.58, 0.30, 0.46, 0.56, 0.44, 0.48, 0.20, 0.72, 0.36, OversamplingFactor::X2, -1.23})},
    {"Soulful Swell Pad", "Blues & Soul", "Warm 868642000 vocal backing pad with wide 122 & room",
     make_patch({8,6,8,6,4,2,0,0,0}, {8,4,6,4,0,0,0,0,0}, {6,4}, false, false, true, false,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.32, 0.24,
                true, 0.26, true, 0.20, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.24,
                true, 0.26, false, 0.0, 0.0, 0.0, false,
                {0.42, 0.48, 0.50, 0.49, 0.54, 0.58, 0.48, 0.88, 0.62, OversamplingFactor::X2, 3.58})},

    // --- FUNK & R&B (5) ---
    {"Funky Perc Stabs", "Funk & R&B", "Ultra-percussive 888 with heavy 9-contact keyclick & braked 122",
     make_patch({8,8,8,0,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {5,3}, true, true, false, true,
                ScannerMode::C3, false, false, TonewheelModel::Vintage1958, 0.82, 0.28,
                true, 0.42, true, 0.08, true, LeslieModel::Model122, LeslieSpeed::Stop, 0.38,
                false, 0.0, false, 0.0, 0.0, 0.0, false,
                {0.44, 0.16, 0.28, 0.56, 0.40, 0.40, 0.18, 0.64, 0.30, OversamplingFactor::X2, 5.78})},
    {"Clav-Style Chop", "Funk & R&B", "Snappy 008800008 rhythmic comping on close-mic braked 147",
     make_patch({0,0,8,8,0,0,0,0,8}, {0,0,8,4,0,0,0,0,0}, {4,2}, true, false, false, true,
                ScannerMode::C1, false, false, TonewheelModel::RecappedClean, 0.88, 0.20,
                true, 0.46, false, 0.0, true, LeslieModel::Model147, LeslieSpeed::Stop, 0.44,
                false, 0.0, false, 0.0, 0.0, 0.0, false,
                {0.36, 0.12, 0.25, 0.60, 0.40, 0.40, 0.16, 0.30, 0.28, OversamplingFactor::X2, 4.12})},
    {"Neo-Soul Butter", "Funk & R&B", "Silky 848000000 chords with clean warmth, C2 chorus & studio air",
     make_patch({8,4,8,0,0,0,0,0,0}, {6,4,6,0,0,0,0,0,0}, {6,3}, false, false, true, false,
                ScannerMode::C2, true, true, TonewheelModel::RecappedClean, 0.34, 0.14,
                true, 0.20, true, 0.16, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.18,
                true, 0.22, false, 0.0, 0.0, 0.0, false,
                {0.34, 0.40, 0.46, 0.50, 0.52, 0.56, 0.42, 0.84, 0.54, OversamplingFactor::X2, 3.57})},
    {"Tower Groove", "Funk & R&B", "Punchy East-Bay 888600004 funk lead on crisp fast 122",
     make_patch({8,8,8,6,0,0,0,0,4}, {8,4,8,0,0,0,0,0,0}, {6,4}, false, false, false, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.68, 0.30,
                true, 0.48, true, 0.12, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.44,
                false, 0.0, true, 1.0, 1.4, 1.8, false,
                {0.48, 0.22, 0.32, 0.56, 0.42, 0.44, 0.22, 0.78, 0.34, OversamplingFactor::X2, 2.50})},
    {"Acid Jazz Lead", "Funk & R&B", "Modern 888000008 with 3rd fast percussion and V2 scanner",
     make_patch({8,8,8,0,0,0,0,0,8}, {8,4,8,0,0,0,0,0,0}, {6,4}, true, true, false, true,
                ScannerMode::V2, true, false, TonewheelModel::RecappedClean, 0.62, 0.20,
                true, 0.38, true, 0.14, true, LeslieModel::Model122, LeslieSpeed::Fast, 0.36,
                true, 0.12, false, 0.0, 0.0, 0.0, false,
                {0.40, 0.28, 0.36, 0.55, 0.44, 0.46, 0.26, 0.82, 0.40, OversamplingFactor::X2, 5.88})},

    // --- BALLAD & POP (4) ---
    {"Whiter Shade Classic", "Ballad & Pop", "Timeless baroque 888600000 with C3, 122 Slow & studio hall",
     make_patch({8,8,8,6,0,0,0,0,0}, {8,4,8,4,0,0,0,0,0}, {7,4}, false, false, true, false,
                ScannerMode::C3, true, true, TonewheelModel::Vintage1958, 0.36, 0.26,
                true, 0.24, true, 0.22, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.22,
                true, 0.24, false, 0.0, 0.0, 0.0, false,
                {0.42, 0.44, 0.50, 0.51, 0.52, 0.56, 0.44, 0.86, 0.62, OversamplingFactor::X2, 4.27})},
    {"Pop Ballad Pad", "Ballad & Pop", "Lush stereo 848422000 for pop and rock ballads",
     make_patch({8,4,8,4,2,2,0,0,0}, {6,4,6,2,0,0,0,0,0}, {6,3}, false, false, true, false,
                ScannerMode::C3, true, true, TonewheelModel::RecappedClean, 0.26, 0.16,
                true, 0.18, true, 0.18, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.18,
                true, 0.28, false, 0.0, 0.0, 0.0, false,
                {0.34, 0.46, 0.48, 0.50, 0.54, 0.58, 0.48, 0.90, 0.66, OversamplingFactor::X2, 3.78})},
    {"Reggae Bubble", "Ballad & Pop", "Crisp 8' Kingston shuffle with stopped close-mic Leslie 122",
     make_patch({0,0,8,0,0,0,0,0,0}, {0,0,8,0,0,0,0,0,0}, {5,2}, true, false, true, true,
                ScannerMode::C1, false, false, TonewheelModel::Vintage1958, 0.62, 0.26,
                true, 0.22, true, 0.22, true, LeslieModel::Model122, LeslieSpeed::Stop, 0.22,
                false, 0.0, false, 0.0, 0.0, 0.0, false,
                {0.36, 0.20, 0.48, 0.52, 0.46, 0.46, 0.24, 0.68, 0.34, OversamplingFactor::X2, 10.60})},
    {"Ska Skank", "Ballad & Pop", "Tight offbeat 888 chops with dripping spring tank & braked 147",
     make_patch({8,8,8,0,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {5,2}, false, false, false, true,
                ScannerMode::C1, false, false, TonewheelModel::Vintage1958, 0.78, 0.32,
                true, 0.34, true, 0.30, true, LeslieModel::Model147, LeslieSpeed::Stop, 0.32,
                false, 0.0, false, 0.0, 0.0, 0.0, false,
                {0.44, 0.18, 0.58, 0.56, 0.44, 0.44, 0.20, 0.66, 0.32, OversamplingFactor::X2, 3.92})},

    // --- SOLO, PEDAL & REFERENCE (4) ---
    {"Walking Bass & Solo", "Solo & Reference", "Balanced dual-manual + deep sustaining 8/6 pedal bass",
     make_patch({8,8,8,0,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {8,6}, true, true, true, true,
                ScannerMode::C3, true, false, TonewheelModel::Vintage1958, 0.48, 0.28,
                true, 0.28, true, 0.16, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.26,
                true, 0.14, false, 0.0, 0.0, 0.0, false,
                {0.42, 0.48, 0.40, 0.46, 0.48, 0.50, 0.32, 0.78, 0.42, OversamplingFactor::X2, 2.69})},
    {"Full Theatre Tibia", "Solo & Reference", "Rich 808008008 theatre organ with deep V3 and concert hall",
     make_patch({8,0,8,0,0,8,0,0,8}, {8,0,8,0,0,4,0,0,4}, {8,6}, false, false, false, false,
                ScannerMode::V3, true, true, TonewheelModel::RecappedClean, 0.22, 0.14,
                true, 0.16, true, 0.18, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.16,
                true, 0.46, false, 0.0, 0.0, 0.0, false,
                {0.34, 0.62, 0.52, 0.50, 0.58, 0.62, 0.66, 0.92, 0.86, OversamplingFactor::X2, 5.41})},
    {"Recapped Studio Clean", "Solo & Reference", "Pristine freshly recapped B-3 + clean studio-mic 122",
     make_patch({8,8,8,4,2,0,0,0,0}, {8,4,6,0,0,0,0,0,0}, {6,3}, false, false, true, false,
                ScannerMode::C3, true, false, TonewheelModel::RecappedClean, 0.30, 0.10,
                true, 0.14, true, 0.14, true, LeslieModel::Model122, LeslieSpeed::Slow, 0.14,
                true, 0.14, false, 0.0, 0.0, 0.0, false,
                {0.28, 0.32, 0.40, 0.51, 0.50, 0.50, 0.36, 0.80, 0.44, OversamplingFactor::X2, 3.84})},
    {"Nominal Dry Reference", "Solo & Reference", "Bit-exact nominal dry engine bypass (888000000)",
     make_patch({8,8,8,0,0,0,0,0,0}, {8,4,8,0,0,0,0,0,0}, {0,0}, false, false, false, false,
                ScannerMode::C3, false, false, TonewheelModel::Vintage1958, 0.0, 0.0,
                false, 0.0, false, 0.0, false, LeslieModel::Model122, LeslieSpeed::Slow, 0.0,
                false, 0.0, false, 0.0, 0.0, 0.0, true,
                {0.0, 0.0, 0.45, 0.50, 0.50, 0.50, 0.35, 0.75, 0.50, OversamplingFactor::X1, 0.0})},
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
