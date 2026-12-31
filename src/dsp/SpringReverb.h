#pragma once

#include "Common.h"

namespace hammond::dsp {

// ============================================================================
// Physically Dispersive Accutronics/Gibbs 3-Spring Hammond Reverb Tank
// ============================================================================
struct AccutronicsSpringTank {
    static constexpr std::size_t kChirpCount = 12;
    static constexpr std::size_t kChirpCap = 256;
    static constexpr std::size_t kSpringDelayCap = 32768;

    Biquad in_hp{};
    Biquad in_lp{};
    Biquad out_voicing{};
    std::array<std::array<double, kChirpCap>, kChirpCount> chirp_buf{};
    std::array<std::size_t, kChirpCount> chirp_pos{};
    std::array<std::size_t, kChirpCount> chirp_len{};
    std::array<FractionalDelay<kSpringDelayCap>, 3> springs{};
    std::array<double, 3> spring_lp{};
    double damp_c{0.3};
    double rate_scale{1.0};
    double d0{1427.0}, d1{1789.0}, d2{2213.0};
    double lfo_phase{0.0};
    double lfo_inc{0.0};
    double fs_{48000.0};

    void prepare(double fs) noexcept {
        fs_ = fs;
        rate_scale = fs / 48000.0;
        in_hp.set_highpass(fs, 155.0, 0.75);
        in_lp.set_lowpass(fs, 3900.0, 0.72);
        out_voicing.set_peaking(fs, 1850.0, 0.85, 2.2);
        damp_c = 1.0 - std::exp(-kTwoPi * 3150.0 / fs);
        d0 = 1427.0 * rate_scale;
        d1 = 1789.0 * rate_scale;
        d2 = 2213.0 * rate_scale;
        lfo_inc = 0.41 / fs;
        static constexpr std::array<double, kChirpCount> kBaseChirpLen{
            7.0, 9.0, 11.0, 13.0, 14.0, 16.0, 17.0, 19.0, 20.0, 22.0, 23.0, 25.0};
        for (std::size_t a = 0; a < kChirpCount; ++a) {
            chirp_len[a] = std::clamp(
                static_cast<std::size_t>(std::llround(kBaseChirpLen[a] * rate_scale)),
                std::size_t{4}, kChirpCap - 2U);
        }
        reset();
    }

    void reset() noexcept {
        in_hp.reset();
        in_lp.reset();
        out_voicing.reset();
        for (auto& b : chirp_buf) b.fill(0.0);
        chirp_pos.fill(0);
        for (auto& s : springs) s.reset();
        spring_lp.fill(0.0);
        lfo_phase = 0.0;
    }

    [[nodiscard]] double process(double x, double mix, double decay) noexcept {
        const double fb = 0.36 + std::clamp(decay, 0.0, 1.0) * 0.49;

        double s = smooth_tanh(in_lp.process(in_hp.process(x)) * 1.15) * 0.87;

        for (std::size_t a = 0; a < kChirpCount; ++a) {
            const std::size_t len = chirp_len[a];
            const std::size_t pos = chirp_pos[a];
            const double delayed = chirp_buf[a][pos];
            constexpr double g = 0.62;
            const double out_ap = -g * s + delayed;
            chirp_buf[a][pos] = flush_denormal(s + g * out_ap);
            chirp_pos[a] = (pos + 1U < len) ? (pos + 1U) : 0U;
            s = out_ap;
        }

        lfo_phase += lfo_inc;
        if (lfo_phase >= 1.0) lfo_phase -= 1.0;
        const double mod = std::sin(kTwoPi * lfo_phase) * 0.38 * rate_scale;

        const double r0 = springs[0].read(d0 + mod);
        const double r1 = springs[1].read(d1 - mod * 0.8);
        const double r2 = springs[2].read(d2 + mod * 0.5);

        spring_lp[0] = flush_denormal(spring_lp[0] + damp_c * (r0 - spring_lp[0]));
        spring_lp[1] = flush_denormal(spring_lp[1] + damp_c * (r1 - spring_lp[1]));
        spring_lp[2] = flush_denormal(spring_lp[2] + damp_c * (r2 - spring_lp[2]));

        const double avg = (spring_lp[0] + spring_lp[1] + spring_lp[2]) * (2.0 / 3.0);
        const double m0 = avg - spring_lp[0];
        const double m1 = avg - spring_lp[1];
        const double m2 = avg - spring_lp[2];

        springs[0].push(s + m0 * fb);
        springs[1].push(s * 0.85 + m1 * fb);
        springs[2].push(s * 0.75 + m2 * fb);

        const double wet = out_voicing.process((spring_lp[0] + spring_lp[1] * 0.9 - spring_lp[2] * 0.8) * 0.42);
        const double clamped_mix = std::clamp(mix, 0.0, 1.0);
        return x * (1.0 - 0.32 * clamped_mix) + wet * clamped_mix;
    }
};

} // namespace hammond::dsp
