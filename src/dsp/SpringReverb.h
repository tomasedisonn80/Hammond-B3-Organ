#pragma once

#include "Common.h"

namespace hammond::dsp {

// ============================================================================
// Two-spring tank with its drive and recovery circuit
// ============================================================================
// Modelled on the long two-spring pan (Accutronics type 4, Hammond's design).
// A helical spring is a dispersive waveguide: below a transition frequency the
// higher partials travel more slowly, so a click comes back as a rising chirp,
// and each further round trip smears it more. Each direction of travel is a
// delay line plus a chain of stretched allpasses (the structure of Valimaki,
// Parker and Abel, JAES 2010). The far end is the pickup; the near end reflects
// the wave back. The values are design figures, not measurements of a unit.
struct SpringTank {
    static constexpr std::size_t kSections = 60;   // per spring, per direction
    static constexpr std::size_t kStretchCap = 64; // K at 384 kHz is about 45
    static constexpr std::size_t kDelayCap = 32768;
    static constexpr double kTransitionHz = 4300.0;
    static constexpr double kDispersion = 0.6;
    static constexpr std::array<double, 2> kTravelSeconds{0.0330, 0.0411};

    struct Dispersion {
        using Row = std::array<double, kSections>;
        // line[step][section]: one sample walks a single contiguous row.
        std::array<Row, kStretchCap> line{};
        Row x1{};
        Row y1{};
        std::size_t pos{0};

        void reset() noexcept {
            line = {};
            x1 = {};
            y1 = {};
            pos = 0;
        }

        // Every section is (a + z^-K) / (1 + a z^-K). The fraction of K is a
        // first-order allpass, so the whole chain stays lossless.
        double process(double x, std::size_t length, double coeff) noexcept {
            Row& row = line[pos];
            // The fractional allpasses only read the old row, so they run together.
            Row delayed{};
            for (std::size_t s = 0; s < kSections; ++s) {
                delayed[s] = flush_denormal(coeff * (row[s] - y1[s]) + x1[s]);
                x1[s] = row[s];
                y1[s] = delayed[s];
            }
            for (std::size_t s = 0; s < kSections; ++s) {
                const double w = flush_denormal(x - kDispersion * delayed[s]);
                row[s] = w;
                x = kDispersion * w + delayed[s];
            }
            pos = (pos + 1U < length) ? pos + 1U : 0U;
            return x;
        }
    };

    struct Spring {
        std::array<Dispersion, 2> travel{}; // towards the pickup, and back
        std::array<FractionalDelay<kDelayCap>, 2> line{};
        std::array<Biquad, 2> loss{};
        Biquad dc{};
        double delay{1000.0};
        double returned{0.0};
        double wander_phase{0.0};
        double wander_inc{0.0};
    };

    std::array<Spring, 2> springs{};
    Biquad drive_hp{};    // coupling capacitor and output transformer
    Biquad pickup_lp{};   // pickup coil against its cable
    Biquad recovery_hp{}; // recovery amp coupling
    double coil_c{1.0};
    double coil_state{0.0};
    double pickup_state{0.0};
    double pickup_c{1.0};
    double pickup_gain{1.0};
    std::size_t stretch{5};
    double frac_c{0.0};
    double fs_{48000.0};
    double cached_decay{-1.0};
    std::array<double, 2> loop_gain{};

    void prepare(double fs) noexcept {
        fs_ = fs;
        const double k = fs / (2.0 * kTransitionHz);
        stretch = std::clamp(static_cast<std::size_t>(k - 0.5), std::size_t{1},
                             kStretchCap);
        const double frac = k - static_cast<double>(stretch);
        frac_c = (1.0 - frac) / (1.0 + frac);

        drive_hp.set_highpass(fs, 120.0, 0.7);
        pickup_lp.set_lowpass(fs, 5200.0, 0.9);
        recovery_hp.set_highpass(fs, 100.0, 0.7);
        coil_c = 1.0 - std::exp(-kTwoPi * 2400.0 / fs);
        // The pickup answers to velocity; above this corner its own mass wins.
        pickup_c = 1.0 - std::exp(-kTwoPi * 900.0 / fs);
        pickup_gain = 0.45;

        // The allpasses already delay low frequencies by this much.
        const double chain = static_cast<double>(kSections) * k *
                             (1.0 - kDispersion) / (1.0 + kDispersion);
        for (std::size_t i = 0; i < springs.size(); ++i) {
            auto& s = springs[i];
            s.delay = std::max(8.0, kTravelSeconds[i] * fs - chain);
            for (auto& f : s.loss) f.set_lowpass(fs, kTransitionHz * 1.05, 0.707);
            s.dc.set_highpass(fs, 60.0, 0.6);
            s.wander_inc = (i == 0 ? 0.37 : 0.53) / fs;
        }
        cached_decay = -1.0;
        reset();
    }

    void reset() noexcept {
        for (auto& s : springs) {
            for (auto& t : s.travel) t.reset();
            for (auto& l : s.line) l.reset();
            for (auto& f : s.loss) f.reset();
            s.dc.reset();
            s.returned = 0.0;
            s.wander_phase = 0.0;
        }
        drive_hp.reset();
        pickup_lp.reset();
        recovery_hp.reset();
        coil_state = 0.0;
        pickup_state = 0.0;
    }

    // Reverberation time for the decay control, from a short to a long pan.
    [[nodiscard]] static double decay_seconds(double decay) noexcept {
        return 1.2 + 2.8 * std::clamp(decay, 0.0, 1.0);
    }

    [[nodiscard]] double process(double x, double mix, double decay) noexcept {
        if (decay != cached_decay) {
            cached_decay = decay;
            for (std::size_t i = 0; i < springs.size(); ++i) {
                loop_gain[i] = std::pow(
                    10.0, -3.0 * 2.0 * kTravelSeconds[i] / decay_seconds(decay));
            }
        }

        // Drive: the valve saturates, then the coil's inductance takes the top
        // off the current that moves the magnet.
        const double amp = smooth_tanh(drive_hp.process(x) * 1.3) / 1.3;
        coil_state = flush_denormal(coil_state + coil_c * (amp - coil_state));

        double motion = 0.0;
        for (std::size_t i = 0; i < springs.size(); ++i) {
            auto& s = springs[i];
            s.wander_phase += s.wander_inc;
            if (s.wander_phase >= 1.0) s.wander_phase -= 1.0;
            // The springs sway a little, which keeps the echoes from ringing.
            const double sway = std::sin(kTwoPi * s.wander_phase) * 0.00002 * fs_;

            const double in = coil_state + s.returned;
            s.line[0].push(s.travel[0].process(in, stretch, frac_c));
            double far = s.line[0].read(s.delay - 1.0 + sway);
            far = s.loss[0].process(far);
            motion += (i == 0) ? far : -far;

            s.line[1].push(s.travel[1].process(far, stretch, frac_c));
            double back = s.line[1].read(s.delay - 1.0 - sway);
            back = s.dc.process(s.loss[1].process(back));
            s.returned = flush_denormal(back * loop_gain[i]);
        }

        // Pickup and recovery amp.
        pickup_state = flush_denormal(pickup_state + pickup_c * (motion - pickup_state));
        const double picked = motion - 0.6 * pickup_state;
        const double wet = recovery_hp.process(pickup_lp.process(picked)) * pickup_gain;

        const double m = std::clamp(mix, 0.0, 1.0);
        return x * (1.0 - 0.32 * m) + wet * m;
    }
};

} // namespace hammond::dsp
