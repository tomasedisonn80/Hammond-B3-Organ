#pragma once

#include "Common.h"

namespace hammond::dsp {

// ============================================================================
// Room after the Leslie: a rectangular room with two microphones
// ============================================================================
// Early reflections come from mirror images of the source in the walls, floor
// and ceiling, so their times and levels follow from the geometry. The tail is
// an 8-line feedback network fed through diffusers. Each line loses level in
// proportion to its length, so the whole tail has one reverberation time, and
// loses treble in the same proportion, as air and soft surfaces do.
// The size control scales the room and lengthens that time.
// ============================================================================
struct StudioRoomFdn {
    static constexpr std::size_t kEarlyCap = 65536;
    static constexpr std::size_t kFdnCap = 65536;

    struct Tap {
        double samples{1.0}; // after the direct sound, in the reference room
        double gain{0.0};
    };
    // Images up to second order: 6 first order and 18 second order.
    static constexpr std::size_t kTaps = 24;
    std::array<std::array<Tap, kTaps>, 4> taps{}; // [source * 2 + microphone]

    FractionalDelay<kEarlyCap> early_l{};
    FractionalDelay<kEarlyCap> early_r{};
    std::array<FractionalDelay<kFdnCap>, 8> fdn{};
    std::array<double, 8> lp{};
    std::array<double, 8> hp{};
    double lfo1{0.0};
    double lfo2{0.31};
    double lfo1_inc{0.0};
    double lfo2_inc{0.0};
    static constexpr std::array<double, 8> kBaseLen{
        1117.0, 1399.0, 1667.0, 2011.0, 2311.0, 2677.0, 3023.0, 3413.0};
    std::array<double, 8> fb_{};
    double damp_hp_{0.01};
    double cached_size_{-1.0};
    std::array<double, 8> damp_{}; // per-line treble absorption

    // Schroeder allpasses ahead of the network: a dense onset instead of eight
    // separate echoes. Different lengths per side keep the image wide.
    static constexpr std::size_t kDiffCap = 2048;
    static constexpr double kDiffGain = 0.6;
    static constexpr std::array<std::array<double, 2>, 2> kDiffLen{
        {{229.0, 83.0}, {257.0, 97.0}}};
    std::array<std::array<FractionalDelay<kDiffCap>, 2>, 2> diffusers{};
    std::array<std::array<std::size_t, 2>, 2> diff_len_{};
    double rate_scale_{1.0};
    double fs_{48000.0};

    void prepare(double fs) noexcept {
        fs_ = fs;
        rate_scale_ = fs / 48000.0;
        lfo1_inc = 0.53 / fs;
        lfo2_inc = 0.71 / fs;
        damp_hp_ = 1.0 - std::exp(-kTwoPi * 75.0 / fs);
        cached_size_ = -1.0;
        tap_scale_ = -1.0;
        for (std::size_t ch = 0; ch < 2U; ++ch) {
            for (std::size_t s = 0; s < 2U; ++s) {
                diff_len_[ch][s] = std::min<std::size_t>(
                    static_cast<std::size_t>(kDiffLen[ch][s] * rate_scale_), kDiffCap - 1U);
            }
        }
        place_images();
        reset();
    }

    // Mirror-image positions in a 7 x 5 x 3 m room.
    void place_images() noexcept {
        static constexpr std::array<double, 3> kRoom{7.0, 5.0, 3.0};
        static constexpr std::array<std::array<double, 3>, 2> kSource{
            {{1.9, 1.6, 0.9}, {2.1, 2.3, 0.9}}};
        static constexpr std::array<std::array<double, 3>, 2> kMic{
            {{4.6, 1.8, 1.4}, {4.6, 3.4, 1.4}}};
        constexpr double kReflect = 0.82; // plaster and wood
        for (std::size_t src = 0; src < 2U; ++src) {
            for (std::size_t mic = 0; mic < 2U; ++mic) {
                const auto distance = [&](int nx, int ny, int nz) {
                    const std::array<int, 3> n{nx, ny, nz};
                    double sum = 0.0;
                    for (std::size_t a = 0; a < 3U; ++a) {
                        const double p = kSource[src][a];
                        const double image = (n[a] % 2 == 0)
                            ? n[a] * kRoom[a] + p
                            : (n[a] + 1) * kRoom[a] - p;
                        sum += (image - kMic[mic][a]) * (image - kMic[mic][a]);
                    }
                    return std::sqrt(sum);
                };
                const double direct = distance(0, 0, 0);
                std::size_t t = 0;
                for (int x = -2; x <= 2; ++x) {
                    for (int y = -2; y <= 2; ++y) {
                        for (int z = -2; z <= 2; ++z) {
                            const int order = std::abs(x) + std::abs(y) + std::abs(z);
                            if (order < 1 || order > 2) continue;
                            const double d = distance(x, y, z);
                            taps[src * 2U + mic][t++] = {
                                (d - direct) / 343.0 * fs_,
                                std::pow(kReflect, order) * direct / d};
                        }
                    }
                }
            }
        }
    }

    // A tap at the current size: whole delay and the cubic weights, with the
    // tap gain folded in.
    struct ReadTap {
        std::size_t delay{1};
        std::array<double, 4> weight{};
    };
    std::array<std::array<ReadTap, kTaps>, 4> taps_{};
    double tap_scale_{-1.0};

    void place_taps(double scale) noexcept {
        for (std::size_t i = 0; i < taps.size(); ++i) {
            for (std::size_t t = 0; t < kTaps; ++t) {
                const double samples = std::clamp(taps[i][t].samples * scale, 1.0,
                                                  static_cast<double>(kEarlyCap - 4U));
                const auto whole = static_cast<std::size_t>(samples);
                const double f = samples - static_cast<double>(whole);
                const double g = taps[i][t].gain;
                // Catmull-Rom, as in FractionalDelay::read.
                taps_[i][t] = {whole, {g * f * (-0.5 + f * (1.0 - 0.5 * f)),
                                       g * (1.0 + f * f * (-2.5 + 1.5 * f)),
                                       g * f * (0.5 + f * (2.0 - 1.5 * f)),
                                       g * f * f * (-0.5 + 0.5 * f)}};
            }
        }
        tap_scale_ = scale;
    }

    [[nodiscard]] static double read_tap(const FractionalDelay<kEarlyCap>& line,
                                         const ReadTap& tap) noexcept {
        constexpr std::size_t kMask = kEarlyCap - 1;
        const std::size_t at = (line.write_pos - 1U - tap.delay) & kMask;
        return tap.weight[0] * line.buffer[(at + 1U) & kMask] +
               tap.weight[1] * line.buffer[at] +
               tap.weight[2] * line.buffer[(at - 1U) & kMask] +
               tap.weight[3] * line.buffer[(at - 2U) & kMask];
    }

    [[nodiscard]] double diffuse(std::size_t ch, double x) noexcept {
        for (std::size_t s = 0; s < 2U; ++s) {
            auto& line = diffusers[ch][s];
            const double delayed =
                line.buffer[(line.write_pos - diff_len_[ch][s]) & (kDiffCap - 1U)];
            const double v = flush_denormal(x + kDiffGain * delayed);
            line.push(v);
            x = delayed - kDiffGain * v;
        }
        return x;
    }

    [[nodiscard]] static double decay_seconds(double size) noexcept {
        return 0.35 + 1.45 * size * size;
    }

    void reset() noexcept {
        early_l.reset();
        early_r.reset();
        for (auto& d : fdn) d.reset();
        for (auto& side : diffusers) {
            for (auto& d : side) d.reset();
        }
        lp.fill(0.0);
        hp.fill(0.0);
        lfo1 = 0.0;
        lfo2 = 0.31;
    }

    void process(double in_l, double in_r, double mix, double size,
                 double& out_l, double& out_r, double wet_gain = 1.0) noexcept {
        const double clamped_size = std::clamp(size, 0.0, 1.0);
        if (clamped_size != cached_size_) {
            cached_size_ = clamped_size;
            // Treble at 5 kHz dies in half the time of the midrange.
            const double cos_ref = std::cos(kTwoPi * 5000.0 / fs_);
            const double scale = (0.58 + clamped_size * 0.92) * rate_scale_;
            for (std::size_t c = 0; c < 8U; ++c) {
                fb_[c] = std::pow(10.0, -3.0 * kBaseLen[c] * scale /
                                            (fs_ * decay_seconds(clamped_size)));
                // One-pole whose gain at 5 kHz equals the line's broadband
                // gain, which doubles the loss there.
                const double r2 = fb_[c] * fb_[c];
                const double m = (1.0 - r2 * cos_ref) / (1.0 - r2);
                damp_[c] = 1.0 - (m - std::sqrt(m * m - 1.0));
            }
        }
        const double room_scale = 0.6 + clamped_size * 0.9;
        const double size_scale = (0.58 + clamped_size * 0.92) * rate_scale_;

        early_l.push(in_l);
        early_r.push(in_r);
        double er_l = 0.0;
        double er_r = 0.0;
        if (room_scale != tap_scale_) place_taps(room_scale);
        for (std::size_t t = 0; t < kTaps; ++t) {
            er_l += read_tap(early_l, taps_[0][t]) + read_tap(early_r, taps_[2][t]);
            er_r += read_tap(early_l, taps_[1][t]) + read_tap(early_r, taps_[3][t]);
        }
        er_l *= 0.17;
        er_r *= 0.17;

        lfo1 += lfo1_inc;
        if (lfo1 >= 1.0) lfo1 -= 1.0;
        lfo2 += lfo2_inc;
        if (lfo2 >= 1.0) lfo2 -= 1.0;
        const double mod_a = std::sin(kTwoPi * lfo1) * 0.65 * rate_scale_;
        const double mod_b = std::cos(kTwoPi * lfo2) * 0.65 * rate_scale_;

        const std::array<double, 8> mods{
            mod_a, -mod_a, mod_b, -mod_b, mod_a * 0.7, -mod_b * 0.7, mod_b * 0.5, -mod_a * 0.5};

        std::array<double, 8> d{};
        for (std::size_t c = 0; c < 8U; ++c) {
            const double raw = fdn[c].read(kBaseLen[c] * size_scale + mods[c]);
            lp[c] = flush_denormal(lp[c] + damp_[c] * (raw - lp[c]));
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

        const double feed_l = diffuse(0, (in_l + er_l * 0.45) * 0.35);
        const double feed_r = diffuse(1, (in_r + er_r * 0.45) * 0.35);
        fdn[0].push(h[0] * fb_[0] + feed_l);
        fdn[1].push(h[1] * fb_[1] + feed_r);
        fdn[2].push(h[2] * fb_[2] + feed_l * 0.85);
        fdn[3].push(h[3] * fb_[3] + feed_r * 0.85);
        fdn[4].push(h[4] * fb_[4] - feed_l * 0.70);
        fdn[5].push(h[5] * fb_[5] - feed_r * 0.70);
        fdn[6].push(h[6] * fb_[6] + feed_l * 0.55);
        fdn[7].push(h[7] * fb_[7] + feed_r * 0.55);

        const double tail_l = (d[0] + d[2] - d[4] + d[6]) * 0.35;
        const double tail_r = (d[1] + d[3] - d[5] + d[7]) * 0.35;
        const double wet_l = er_l * 0.42 + tail_l * 0.78;
        const double wet_r = er_r * 0.42 + tail_r * 0.78;

        const double m = std::clamp(mix, 0.0, 1.0);
        out_l = in_l * (1.0 - 0.25 * m) + wet_l * m * wet_gain;
        out_r = in_r * (1.0 - 0.25 * m) + wet_r * m * wet_gain;
    }
};

} // namespace hammond::dsp
