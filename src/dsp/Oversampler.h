#pragma once

#include "Common.h"
#include "hammond/ProductionParams.h"

namespace hammond::dsp {

// ============================================================================
// Zero-Latency Steep Polyphase IIR Halfband Oversampler (HIIR Allpass Pairs)
// ============================================================================
// Uses classic elliptic polyphase allpass branches:
//   H(z) = 0.5 * (A0(z^2) + z^-1 * A1(z^2))
// 12th-order stage (6+6 allpass poles) yields >100 dB stopband rejection with
// <0.0005 dB passband ripple and zero added latency.
template <std::size_t HalfOrder>
struct PolyphaseBranch {
    std::array<double, HalfOrder> coeff{};
    std::array<double, HalfOrder> x1{};
    std::array<double, HalfOrder> y1{};

    void reset() noexcept {
        x1.fill(0.0);
        y1.fill(0.0);
    }

    [[nodiscard]] double process(double x) noexcept {
        double v = x;
        for (std::size_t i = 0; i < HalfOrder; ++i) {
            const double y = flush_denormal(coeff[i] * (v - y1[i]) + x1[i]);
            x1[i] = v;
            y1[i] = y;
            v = y;
        }
        return v;
    }
};

struct PolyphaseStage12 {
    // 12-coefficient HIIR elliptic halfband (transition ~0.04 fs, >100 dB rejection).
    static constexpr std::array<double, 6> kEvenCoeffs{
        0.036681502163648017,
        0.27463175937945444,
        0.56109869787919531,
        0.76974183386322703,
        0.89226081800387902,
        0.96209454837808417,
    };
    static constexpr std::array<double, 6> kOddCoeffs{
        0.13654762463195794,
        0.42313861743656711,
        0.67754004997416164,
        0.83988962484963892,
        0.9315419599631839,
        0.98781637073289585,
    };

    PolyphaseBranch<6> up_even{kEvenCoeffs, {}, {}};
    PolyphaseBranch<6> up_odd{kOddCoeffs, {}, {}};
    PolyphaseBranch<6> dn_even{kEvenCoeffs, {}, {}};
    PolyphaseBranch<6> dn_odd{kOddCoeffs, {}, {}};

    void reset() noexcept {
        up_even.reset();
        up_odd.reset();
        dn_even.reset();
        dn_odd.reset();
    }

    void upsample(double x, double& out0, double& out1) noexcept {
        out0 = up_even.process(x);
        out1 = up_odd.process(x);
    }

    [[nodiscard]] double downsample(double in0, double in1) noexcept {
        // Exact H(z) = 0.5 * (A0(z^2) * x[2n+1] + A1(z^2) * x[2n]).
        return 0.5 * (dn_even.process(in1) + dn_odd.process(in0));
    }
};

struct PolyphaseStage4 {
    // Outer 2x -> 4x stage. By now the signal only reaches 1/8 of the 4x rate, so
    // 4 coefficients suffice: flat to 0.125, over 110 dB down above 0.375
    // (HIIR design, transition 0.25 of the 4x rate).
    static constexpr std::array<double, 2> kEvenCoeffs{
        0.042454709865267570,
        0.393319890326231930,
    };
    static constexpr std::array<double, 2> kOddCoeffs{
        0.170739850497490620,
        0.745713588720213900,
    };

    PolyphaseBranch<2> up_even{kEvenCoeffs, {}, {}};
    PolyphaseBranch<2> up_odd{kOddCoeffs, {}, {}};
    PolyphaseBranch<2> dn_even{kEvenCoeffs, {}, {}};
    PolyphaseBranch<2> dn_odd{kOddCoeffs, {}, {}};

    void reset() noexcept {
        up_even.reset();
        up_odd.reset();
        dn_even.reset();
        dn_odd.reset();
    }

    void upsample(double x, double& out0, double& out1) noexcept {
        out0 = up_even.process(x);
        out1 = up_odd.process(x);
    }

    [[nodiscard]] double downsample(double in0, double in1) noexcept {
        return 0.5 * (dn_even.process(in1) + dn_odd.process(in0));
    }
};

// The valve circuits have nothing to gain from running faster than the chosen
// factor gives them at ordinary rates, so faster hosts oversample less.
[[nodiscard]] inline OversamplingFactor circuit_oversampling(double fs,
                                                            OversamplingFactor os) noexcept {
    const double wanted = 44100.0 * (os == OversamplingFactor::X4 ? 4.0 : 2.0);
    while (os != OversamplingFactor::X1 &&
           fs * (os == OversamplingFactor::X4 ? 2.0 : 1.0) >= wanted) {
        os = os == OversamplingFactor::X4 ? OversamplingFactor::X2 : OversamplingFactor::X1;
    }
    return os;
}

struct PolyphaseOversampler {
    PolyphaseStage12 stage2x{};
    PolyphaseStage4 stage4x{};
    OversamplingFactor last_factor{OversamplingFactor::X1};

    void reset() noexcept {
        stage2x.reset();
        stage4x.reset();
        last_factor = OversamplingFactor::X1;
    }

    template <typename Fn>
    [[nodiscard]] double process(double x, OversamplingFactor factor, Fn&& nonlinear) noexcept {
        if (factor != last_factor) {
            // A stage that has been idle holds old audio; do not replay it.
            if (last_factor == OversamplingFactor::X1) stage2x.reset();
            if (factor == OversamplingFactor::X4) stage4x.reset();
            last_factor = factor;
        }
        if (factor == OversamplingFactor::X1) {
            return nonlinear(x);
        }
        double u0 = 0.0, u1 = 0.0;
        stage2x.upsample(x, u0, u1);
        if (factor == OversamplingFactor::X2) {
            const double y0 = nonlinear(u0);
            const double y1 = nonlinear(u1);
            return stage2x.downsample(y0, y1);
        }
        // X4: cascade outer 2x stage on each 2x sample.
        double a0 = 0.0, a1 = 0.0, b0 = 0.0, b1 = 0.0;
        stage4x.upsample(u0, a0, a1);
        const double ya0 = nonlinear(a0);
        const double ya1 = nonlinear(a1);
        const double y0 = stage4x.downsample(ya0, ya1);

        stage4x.upsample(u1, b0, b1);
        const double yb0 = nonlinear(b0);
        const double yb1 = nonlinear(b1);
        const double y1 = stage4x.downsample(yb0, yb1);
        return stage2x.downsample(y0, y1);
    }
};

} // namespace hammond::dsp
