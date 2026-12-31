#pragma once

#include "Oversampler.h"

namespace hammond::dsp {

// ============================================================================
// M5 Multi-Stage Circuit-Modeled AO-28 Tube Preamp & Swell Network
// ============================================================================
struct Ao28Preamp {
    struct RateCoeffs {
        double att_c{0.0};
        double rel_c{0.0};
        double miller_c{0.0};
        double dc1_c{0.0};
        double flux_c{0.0};
    };

    Biquad swell_low_shelf{};
    Biquad swell_mid_dip{};
    Biquad swell_high_shelf{};

    PolyphaseOversampler oversampler{};
    std::array<RateCoeffs, 3> rate_table{}; // X1, X2, X4
    double cathode_bias_env{0.0};
    double miller_lp_state{0.0};
    double stage1_dc_state{0.0};
    double xfmr_flux_state{0.0};
    Biquad out_dc_block{};
    Biquad xfmr_body{};

    double fs_{48000.0};

    void prepare(double fs) noexcept {
        fs_ = fs;
        swell_low_shelf.set_low_shelf(fs, 190.0, 5.2);
        swell_mid_dip.set_peaking(fs, 680.0, 0.9, -1.6);
        swell_high_shelf.set_high_shelf(fs, 2950.0, 3.2);
        out_dc_block.set_highpass(fs, 20.0, 0.707);
        xfmr_body.set_peaking(fs, 155.0, 0.85, 1.4);
        constexpr std::array<double, 3> kMults{1.0, 2.0, 4.0};
        for (std::size_t idx = 0; idx < 3U; ++idx) {
            const double os_fs = fs * kMults[idx];
            rate_table[idx] = {
                1.0 - std::exp(-1.0 / (os_fs * 0.0030)),
                1.0 - std::exp(-1.0 / (os_fs * 0.0650)),
                1.0 - std::exp(-kTwoPi * 11500.0 / os_fs),
                1.0 - std::exp(-kTwoPi * 18.0 / os_fs),
                1.0 - std::exp(-kTwoPi * 210.0 / os_fs),
            };
        }
        reset();
    }

    void reset() noexcept {
        swell_low_shelf.reset();
        swell_mid_dip.reset();
        swell_high_shelf.reset();
        oversampler.reset();
        cathode_bias_env = 0.0;
        miller_lp_state = 0.0;
        stage1_dc_state = 0.0;
        xfmr_flux_state = 0.0;
        out_dc_block.reset();
        xfmr_body.reset();
    }

    // contour: 0 = plain volume pedal, 1 = AO-28 loudness contour.
    [[nodiscard]] double process_swell(double x, double expr, double contour) noexcept {
        const double e = std::clamp(expr, 0.0, 1.0);
        const double plain = x * e;
        if (contour <= 0.0) return plain;
        const double contoured = swell_high_shelf.process(
            swell_mid_dip.process(swell_low_shelf.process(x)));
        const double blend = 0.68 * (1.0 - e);
        const double shaped = x * (1.0 - blend) + contoured * blend;
        // Fade the pedal floor out over the last 1% of travel.
        const double swell_gain = (0.035 + 0.965 * (0.62 * e * e + 0.38 * e)) *
                                  std::min(e * 100.0, 1.0);
        return plain + contour * (shaped * swell_gain - plain);
    }

    [[nodiscard]] double process_preamp(double x, double drive, OversamplingFactor os) noexcept {
        const double d = std::clamp(drive, 0.0, 1.0);
        const auto os_idx = (os == OversamplingFactor::X4) ? std::size_t{2}
                          : (os == OversamplingFactor::X2) ? std::size_t{1} : std::size_t{0};
        const auto& rc = rate_table[os_idx];

        const double g1 = 1.05 + d * 3.10;
        const double g2 = 1.00 + d * 2.40;
        const double makeup = 1.0 / (1.0 + d * 1.55);
        const double b2 = 0.06 * d;
        const double b2_tanh = smooth_tanh(b2);
        const double flux_gain = 1.0 + 0.85 * d;
        const double flux_mix = 0.18 + 0.22 * d;

        const double y = oversampler.process(x, os, [&](double s) noexcept -> double {
            const double v1 = s * g1;
            const double abs_v1 = std::fabs(v1);
            const double env_c = abs_v1 > cathode_bias_env ? rc.att_c : rc.rel_c;
            cathode_bias_env = flush_denormal(cathode_bias_env + env_c * (abs_v1 - cathode_bias_env));

            const double bias_shift = (0.10 + 0.14 * d) + 0.16 * std::min(cathode_bias_env, 1.5);
            const double shifted1 = v1 + bias_shift;
            const double t1 = (shifted1 >= 0.0)
                ? smooth_tanh(shifted1 * 1.12)
                : (smooth_tanh(shifted1 * 0.88) / 0.88) * 0.92;
            const double t1_zero = smooth_tanh(bias_shift * 1.12);
            const double stage1_raw = t1 - t1_zero;

            stage1_dc_state = flush_denormal(stage1_dc_state + rc.dc1_c * (stage1_raw - stage1_dc_state));
            const double ac1 = stage1_raw - stage1_dc_state;
            miller_lp_state = flush_denormal(miller_lp_state + rc.miller_c * (ac1 - miller_lp_state));

            const double v2 = miller_lp_state * g2;
            const double stage2 = smooth_tanh(v2 + b2) - b2_tanh;

            xfmr_flux_state = flush_denormal(xfmr_flux_state + rc.flux_c * (stage2 - xfmr_flux_state));
            const double flux_sat = smooth_tanh(xfmr_flux_state * flux_gain) - xfmr_flux_state;
            return (stage2 + flux_sat * flux_mix) * makeup;
        });

        return xfmr_body.process(out_dc_block.process(y));
    }
};

} // namespace hammond::dsp
