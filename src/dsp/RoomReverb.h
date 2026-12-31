#pragma once

#include "Common.h"

namespace hammond::dsp {

// ============================================================================
// Post-Leslie 8-Channel Modulated Studio Room FDN + Stereo Early Reflections
// ============================================================================
struct StudioRoomFdn {
    static constexpr std::size_t kEarlyCap = 16384;
    static constexpr std::size_t kFdnCap = 65536;

    FractionalDelay<kEarlyCap> early_l{};
    FractionalDelay<kEarlyCap> early_r{};
    std::array<FractionalDelay<kFdnCap>, 8> fdn{};
    std::array<double, 8> lp{};
    std::array<double, 8> hp{};
    double lfo1{0.0};
    double lfo2{0.31};
    double lfo1_inc{0.0};
    double lfo2_inc{0.0};
    double damp_hp_{0.01};
    double cached_size_{-1.0};
    double damp_lp_{0.45};
    double rate_scale_{1.0};
    double fs_{48000.0};

    void prepare(double fs) noexcept {
        fs_ = fs;
        rate_scale_ = fs / 48000.0;
        lfo1_inc = 0.53 / fs;
        lfo2_inc = 0.71 / fs;
        damp_hp_ = 1.0 - std::exp(-kTwoPi * 75.0 / fs);
        cached_size_ = -1.0;
        reset();
    }

    void reset() noexcept {
        early_l.reset();
        early_r.reset();
        for (auto& d : fdn) d.reset();
        lp.fill(0.0);
        hp.fill(0.0);
        lfo1 = 0.0;
        lfo2 = 0.31;
    }

    void process(double in_l, double in_r, double mix, double size,
                 double& out_l, double& out_r) noexcept {
        const double clamped_size = std::clamp(size, 0.0, 1.0);
        if (clamped_size != cached_size_) {
            cached_size_ = clamped_size;
            damp_lp_ = 1.0 - std::exp(-kTwoPi * (5800.0 - 2000.0 * clamped_size) / fs_);
        }
        const double size_scale = (0.58 + clamped_size * 0.92) * rate_scale_;

        early_l.push(in_l);
        early_r.push(in_r);
        const double er_l = early_l.read(341.0 * size_scale) * 0.34
                          + early_r.read(547.0 * size_scale) * 0.28
                          + early_l.read(919.0 * size_scale) * 0.22;
        const double er_r = early_r.read(389.0 * size_scale) * 0.34
                          + early_l.read(613.0 * size_scale) * 0.28
                          + early_r.read(997.0 * size_scale) * 0.22;

        lfo1 += lfo1_inc;
        if (lfo1 >= 1.0) lfo1 -= 1.0;
        lfo2 += lfo2_inc;
        if (lfo2 >= 1.0) lfo2 -= 1.0;
        const double mod_a = std::sin(kTwoPi * lfo1) * 0.65 * rate_scale_;
        const double mod_b = std::cos(kTwoPi * lfo2) * 0.65 * rate_scale_;

        static constexpr std::array<double, 8> kBaseLen{
            1117.0, 1399.0, 1667.0, 2011.0, 2311.0, 2677.0, 3023.0, 3413.0};
        const std::array<double, 8> mods{
            mod_a, -mod_a, mod_b, -mod_b, mod_a * 0.7, -mod_b * 0.7, mod_b * 0.5, -mod_a * 0.5};

        const double fb = 0.46 + clamped_size * 0.42;

        std::array<double, 8> d{};
        for (std::size_t c = 0; c < 8U; ++c) {
            const double raw = fdn[c].read(kBaseLen[c] * size_scale + mods[c]);
            lp[c] = flush_denormal(lp[c] + damp_lp_ * (raw - lp[c]));
            hp[c] = flush_denormal(hp[c] + damp_hp_ * (lp[c] - hp[c]));
            d[c] = lp[c] - hp[c];
        }

        const double a0 = d[0] + d[1], a1 = d[0] - d[1];
        const double a2 = d[2] + d[3], a3 = d[2] - d[3];
        const double a4 = d[4] + d[5], a5 = d[4] - d[5];
        const double a6 = d[6] + d[7], a7 = d[6] - d[7];

        const double b0 = a0 + a2, b1 = a1 + a3, b2 = a0 - a2, b3 = a1 - a3;
        const double b4 = a4 + a6, b5 = a5 + a7, b6 = a4 - a6, b7 = a5 - a7;

        constexpr double kInvSqrt8 = 0.35355339059327376;
        const std::array<double, 8> h{
            (b0 + b4) * kInvSqrt8, (b1 + b5) * kInvSqrt8,
            (b2 + b6) * kInvSqrt8, (b3 + b7) * kInvSqrt8,
            (b0 - b4) * kInvSqrt8, (b1 - b5) * kInvSqrt8,
            (b2 - b6) * kInvSqrt8, (b3 - b7) * kInvSqrt8,
        };

        const double feed_l = (in_l + er_l * 0.45) * 0.35;
        const double feed_r = (in_r + er_r * 0.45) * 0.35;
        fdn[0].push(h[0] * fb + feed_l);
        fdn[1].push(h[1] * fb + feed_r);
        fdn[2].push(h[2] * fb + feed_l * 0.85);
        fdn[3].push(h[3] * fb + feed_r * 0.85);
        fdn[4].push(h[4] * fb - feed_l * 0.70);
        fdn[5].push(h[5] * fb - feed_r * 0.70);
        fdn[6].push(h[6] * fb + feed_l * 0.55);
        fdn[7].push(h[7] * fb + feed_r * 0.55);

        const double tail_l = (d[0] + d[2] - d[4] + d[6]) * 0.35;
        const double tail_r = (d[1] + d[3] - d[5] + d[7]) * 0.35;
        const double wet_l = er_l * 0.42 + tail_l * 0.78;
        const double wet_r = er_r * 0.42 + tail_r * 0.78;

        const double m = std::clamp(mix, 0.0, 1.0);
        out_l = in_l * (1.0 - 0.25 * m) + wet_l * m;
        out_r = in_r * (1.0 - 0.25 * m) + wet_r * m;
    }
};

} // namespace hammond::dsp
