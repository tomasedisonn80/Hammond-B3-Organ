#pragma once

#include "Oversampler.h"

namespace hammond::dsp {

// ============================================================================
// M6 Leslie 122 / 147 Push-Pull 6550 Tube Power Amplifier + Output Transformer
// ============================================================================
struct Leslie6550Amp {
    struct RateCoeffs {
        double sag_att{0.0};
        double sag_rel{0.0};
        double dc_c{0.0};
        double ot_c{0.0};
    };

    PolyphaseOversampler oversampler{};
    std::array<RateCoeffs, 3> rate_table{};
    double sag_env{0.0};
    double pi_dc_state{0.0};
    double ot_flux_state{0.0};
    Biquad dc_block{};
    Biquad model147_hp{};
    Biquad model147_mid{};
    Biquad model147_air{};
    double fs_{48000.0};

    void prepare(double fs) noexcept {
        fs_ = fs;
        dc_block.set_highpass(fs, 26.0, 0.707);
        model147_hp.set_highpass(fs, 42.0, 0.707);
        model147_mid.set_peaking(fs, 2500.0, 0.95, 2.8);
        model147_air.set_peaking(fs, 4700.0, 1.1, 1.6);
        constexpr std::array<double, 3> kMults{1.0, 2.0, 4.0};
        for (std::size_t idx = 0; idx < 3U; ++idx) {
            const double os_fs = fs * kMults[idx];
            rate_table[idx] = {
                1.0 - std::exp(-1.0 / (os_fs * 0.0045)),
                1.0 - std::exp(-1.0 / (os_fs * 0.0850)),
                1.0 - std::exp(-kTwoPi * 20.0 / os_fs),
                1.0 - std::exp(-kTwoPi * 165.0 / os_fs),
            };
        }
        reset();
    }

    void reset() noexcept {
        oversampler.reset();
        sag_env = 0.0;
        pi_dc_state = 0.0;
        ot_flux_state = 0.0;
        dc_block.reset();
        model147_hp.reset();
        model147_mid.reset();
        model147_air.reset();
    }

    [[nodiscard]] double process(double x, double drive, double blend_147, OversamplingFactor os) noexcept {
        const double d = std::clamp(drive, 0.0, 1.0);
        const auto os_idx = (os == OversamplingFactor::X4) ? std::size_t{2}
                          : (os == OversamplingFactor::X2) ? std::size_t{1} : std::size_t{0};
        const auto& rc = rate_table[os_idx];

        const double pre_gain = (1.05 + 0.47 * blend_147) * (1.0 + d * 4.4);
        const double makeup = 1.0 / ((1.0 + 0.18 * blend_147) * (1.0 + d * 1.28));
        const double pi_gain = 1.0 + 0.55 * d;
        const double pi_bias = 0.05 * d;
        const double pi_bias_tanh = smooth_tanh(pi_bias);
        const double ot_gain = 1.0 + 0.75 * d;
        const double ot_mix = 0.16 + 0.18 * d;

        const double y = oversampler.process(x, os, [&](double s) noexcept -> double {
            const double pi_in = s * pi_gain;
            const double pi_raw = smooth_tanh(pi_in + pi_bias) - pi_bias_tanh;
            pi_dc_state = flush_denormal(pi_dc_state + rc.dc_c * (pi_raw - pi_dc_state));
            const double pi_out = pi_raw - pi_dc_state;

            const double v_in = pi_out * pre_gain;
            const double abs_v = std::fabs(v_in);
            const double sc = abs_v > sag_env ? rc.sag_att : rc.sag_rel;
            sag_env = flush_denormal(sag_env + sc * (abs_v - sag_env));
            const double rail = 1.0 / (1.0 + 0.24 * d * std::min(sag_env, 2.5));

            const double scaled = v_in * rail;
            const double push_pull = scaled / std::sqrt(1.0 + scaled * scaled * 0.92);

            ot_flux_state = flush_denormal(ot_flux_state + rc.ot_c * (push_pull - ot_flux_state));
            const double ot_warm = smooth_tanh(ot_flux_state * ot_gain) - ot_flux_state;
            return (push_pull + ot_warm * ot_mix) * makeup;
        });

        double out_s = dc_block.process(y);
        if (blend_147 > 0.0) {
            const double voiced =
                model147_air.process(model147_mid.process(model147_hp.process(out_s)));
            out_s += blend_147 * (voiced - out_s);
        }
        return out_s;
    }
};

} // namespace hammond::dsp
