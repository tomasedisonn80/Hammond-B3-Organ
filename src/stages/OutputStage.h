#pragma once

// Room reverb, EQ, output gain and peak limiter.

#include "Smoothing.h"
#include "../dsp/Limiter.h"
#include "../dsp/RoomReverb.h"
#include "hammond/ProductionParams.h"

#include <array>

namespace hammond::stages {

// Fixed gain staging ahead of the limiter: at 0 dB output gain a held chord
// sits well below full scale and the limiter only catches the loudest playing.
inline constexpr double kOutputTrimDb = -7.0;

struct OutputStage {
    dsp::StudioRoomFdn room{};
    std::array<dsp::Biquad, 2> eq_low{};
    std::array<dsp::Biquad, 2> eq_mid{};
    std::array<dsp::Biquad, 2> eq_high{};
    dsp::SmoothStereoLimiter limiter{};
    Smoothed room_mix{}, room_size{}, low_db{}, mid_db{}, high_db{}, gain{}, limit{};
    // The room stays as loud while the direct sound falls with mic distance.
    Smoothed room_reach{};
    double fs_{48000.0};
    bool eq_on{false};
    bool ringing{false};
    bool limiting{false};

    void prepare(double fs) noexcept {
        fs_ = fs;
        room.prepare(fs);
        for (auto* bank : {&eq_low, &eq_mid, &eq_high}) {
            for (auto& eq : *bank) eq.reset();
        }
        limiter.prepare(fs);
        ringing = limiting = false;
        for (Smoothed* s : {&low_db, &mid_db, &high_db, &gain, &limit}) s->prepare(fs);
        // The room's reflections start from silence, so it fades in gently.
        room_mix.prepare(fs, 0.150);
        room_size.prepare(fs, 0.050);
        room_reach.prepare(fs, 0.050);
    }

    void set(const ExtendedSettings& s) noexcept {
        room_mix.target = (s.room_reverb_enabled && s.room_reverb_mix > 0.001)
                              ? s.room_reverb_mix : 0.0;
        room_size.target = s.room_reverb_size;
        // Relative to the default mic placement (0.35), in the same metres as
        // the Leslie mics. Without the Leslie there are no mics to move.
        const double metres = 0.28 + std::clamp(s.leslie_mic_distance, 0.0, 1.0) * 1.22;
        room_reach.target = s.leslie_enabled
                                ? std::clamp(metres / (0.28 + 0.35 * 1.22), 0.5, 2.0)
                                : 1.0;
        eq_on = s.eq_enabled;
        low_db.target = eq_on ? s.eq_low_db : 0.0;
        mid_db.target = eq_on ? s.eq_mid_db : 0.0;
        high_db.target = eq_on ? s.eq_high_db : 0.0;
        gain.target = std::pow(10.0, (s.output_gain_db + kOutputTrimDb) / 20.0);
        limit.target = s.limiter_enabled ? 1.0 : 0.0;
    }

    void snap() noexcept {
        for (Smoothed* s : {&room_mix, &room_size, &room_reach, &low_db, &mid_db, &high_db, &gain,
                            &limit}) {
            s->snap();
        }
        update_eq();
    }

    void update_eq() noexcept {
        for (std::size_t ch = 0; ch < 2U; ++ch) {
            eq_low[ch].set_low_shelf(fs_, 115.0, low_db.value);
            eq_mid[ch].set_peaking(fs_, 1000.0, 0.8, mid_db.value);
            eq_high[ch].set_high_shelf(fs_, 4500.0, high_db.value);
        }
    }

    void process(double& left, double& right) noexcept {
        const double mix = room_mix.next();
        const double size = room_size.next();
        const double reach = room_reach.next();
        if (mix > 0.0) {
            ringing = true;
            room.process(left, right, mix, size, left, right, reach);
        } else if (ringing) {
            // Switched off: empty the room so no old tail comes back later.
            room.prepare(fs_);
            ringing = false;
        }

        if (low_db.moving() || mid_db.moving() || high_db.moving()) {
            low_db.next();
            mid_db.next();
            high_db.next();
            // Every sample: coarser gain steps are audible on a held tone.
            update_eq();
        }
        // A flat EQ is the identity, so it can be skipped once it gets there.
        if (eq_on || low_db.value != 0.0 || mid_db.value != 0.0 || high_db.value != 0.0) {
            left = eq_high[0].process(eq_mid[0].process(eq_low[0].process(left)));
            right = eq_high[1].process(eq_mid[1].process(eq_low[1].process(right)));
        }

        const double g = gain.next();
        left *= g;
        right *= g;

        const double amount = limit.next();
        if (amount > 0.0) {
            double l = left;
            double r = right;
            limiter.process(l, r);
            left += amount * (l - left);
            right += amount * (r - right);
            limiting = true;
        } else if (limiting) {
            limiter.prepare(fs_);
            limiting = false;
        }
    }
};

} // namespace hammond::stages
