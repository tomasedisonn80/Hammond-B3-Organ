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
// the wave back. Both springs hang from the same end plates, so a little of each
// returning wave crosses into the other, and the echoes thicken into a wash. The
// highs lose more on every trip than the body, and the travel time drifts
// irregularly as the springs move. The values are design figures, not
// measurements of a unit.
struct SpringTank {
    static constexpr std::size_t kSections = 60;   // per spring, per direction
    static constexpr std::size_t kStretchCap = 64; // K at 384 kHz is about 45
    static constexpr std::size_t kDelayCap = 32768;
    static constexpr double kTransitionHz = 4300.0;
    static constexpr double kDispersion = 0.6;
    static constexpr std::array<double, 2> kTravelSeconds{0.0330, 0.0411};
    static constexpr double kCoupling = 0.16;      // radians of rotation
    static constexpr double kShelfHz = 1600.0;     // damping of the highs
    static constexpr double kShelfGain = 0.84;     // per round trip
    static constexpr double kSwaySeconds = 0.000035;
    static constexpr std::size_t kLanes = 4;       // two springs, two directions
    // Keeps the body's reverberation time on the decay control despite the shelf.
    static constexpr double kDampingMakeup = 1.12;

    // All four chains step together, so the compiler can run them as vectors.
    // Every section is (a + z^-K) / (1 + a z^-K). The fraction of K is a
    // first-order allpass, so the whole chain stays lossless.
    struct Dispersion {
        using Lanes = std::array<double, kLanes>;
        std::array<std::array<Lanes, kSections>, kStretchCap> line{};
        std::array<Lanes, kSections> x1{};
        std::array<Lanes, kSections> y1{};
        std::size_t pos{0};

        void reset() noexcept {
            for (auto& row : line) row.fill(Lanes{});
            x1.fill(Lanes{});
            y1.fill(Lanes{});
            pos = 0;
        }

        void process(Lanes& x, std::size_t length, double coeff) noexcept {
            auto& row = line[pos];
            for (std::size_t s = 0; s < kSections; ++s) {
                for (std::size_t l = 0; l < kLanes; ++l) {
                    const double whole = row[s][l];
                    const double delayed =
                        flush_denormal(coeff * (whole - y1[s][l]) + x1[s][l]);
                    x1[s][l] = whole;
                    y1[s][l] = delayed;
                    const double w = flush_denormal(x[l] - kDispersion * delayed);
                    row[s][l] = w;
                    x[l] = kDispersion * w + delayed;
                }
            }
            pos = (pos + 1U < length) ? pos + 1U : 0U;
        }
    };

    struct Spring {
        std::array<FractionalDelay<kDelayCap>, 2> line{};
        std::array<Biquad, 2> loss{};
        Biquad dc{};
        double delay{1000.0};
        double returned{0.0};
        double shelf_state{0.0};
        double sway_slow{0.0};
        double sway{0.0};
        FastRng rng{};
    };

    Dispersion chains{};
    std::array<Spring, 2> springs{};
    Biquad drive_hp{};    // coupling capacitor and output transformer
    Biquad pickup_lp{};   // pickup coil against its cable
    Biquad recovery_hp{}; // recovery amp coupling
    double coil_c{1.0};
    double coil_state{0.0};
    double pickup_state{0.0};
    double pickup_c{1.0};
    double pickup_gain{1.0};
    double shelf_c{1.0};
    double sway_c{1.0};
    double sway_depth{0.0};
    double couple_cos{1.0};
    double couple_sin{0.0};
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
        pickup_gain = 0.47;
        shelf_c = 1.0 - std::exp(-kTwoPi * kShelfHz / fs);
        // Twice-filtered noise, scaled so its deviation is kSwaySeconds.
        sway_c = 1.0 - std::exp(-kTwoPi * 1.2 / fs);
        sway_depth = kSwaySeconds * fs * std::sqrt(12.0 / sway_c);
        couple_cos = std::cos(kCoupling);
        couple_sin = std::sin(kCoupling);

        // The allpasses already delay low frequencies by this much.
        const double chain = static_cast<double>(kSections) * k *
                             (1.0 - kDispersion) / (1.0 + kDispersion);
        for (std::size_t i = 0; i < springs.size(); ++i) {
            auto& s = springs[i];
            s.delay = std::max(8.0, kTravelSeconds[i] * fs - chain);
            for (auto& f : s.loss) f.set_lowpass(fs, kTransitionHz * 1.05, 0.707);
            s.dc.set_highpass(fs, 60.0, 0.6);
        }
        cached_decay = -1.0;
        reset();
    }

    void reset() noexcept {
        chains.reset();
        for (std::size_t i = 0; i < springs.size(); ++i) {
            auto& s = springs[i];
            for (auto& l : s.line) l.reset();
            for (auto& f : s.loss) f.reset();
            s.dc.reset();
            s.returned = 0.0;
            s.shelf_state = 0.0;
            s.sway_slow = 0.0;
            s.sway = 0.0;
            s.rng.state = i == 0 ? 0x6D2B79F5U : 0x1B873593U;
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
                    10.0, -3.0 * 2.0 * kTravelSeconds[i] /
                              (kDampingMakeup * decay_seconds(decay)));
            }
        }

        // Drive: the valve saturates, then the coil's inductance takes the top
        // off the current that moves the magnet.
        const double amp = smooth_tanh(drive_hp.process(x) * 1.3) / 1.3;
        coil_state = flush_denormal(coil_state + coil_c * (amp - coil_state));

        // Lanes 0 and 1 travel towards the pickup, 2 and 3 travel back.
        Dispersion::Lanes wave{};
        double motion = 0.0;
        for (std::size_t i = 0; i < springs.size(); ++i) {
            auto& s = springs[i];
            s.sway_slow = flush_denormal(
                s.sway_slow + sway_c * (s.rng.next_bipolar() - s.sway_slow));
            s.sway = flush_denormal(s.sway + sway_c * (s.sway_slow - s.sway));
            // The wave reaches the pickup after the line, read before this
            // sample is written to it.
            const double far = s.loss[0].process(
                s.line[0].read(s.delay - 2.0 + sway_depth * s.sway));
            motion += (i == 0) ? far : -far;
            wave[i] = coil_state + s.returned;
            wave[i + 2U] = far;
        }
        chains.process(wave, stretch, frac_c);

        std::array<double, 2> back{};
        for (std::size_t i = 0; i < springs.size(); ++i) {
            auto& s = springs[i];
            s.line[0].push(wave[i]);
            s.line[1].push(wave[i + 2U]);
            const double y = s.dc.process(s.loss[1].process(
                s.line[1].read(s.delay - 1.0 - sway_depth * s.sway)));
            // High shelf: the body passes, the top is damped a little more.
            s.shelf_state = flush_denormal(s.shelf_state + shelf_c * (y - s.shelf_state));
            back[i] = loop_gain[i] *
                      (s.shelf_state + kShelfGain * (y - s.shelf_state));
        }
        // The shared end plates pass energy between the springs without adding any.
        springs[0].returned = flush_denormal(couple_cos * back[0] + couple_sin * back[1]);
        springs[1].returned = flush_denormal(couple_cos * back[1] - couple_sin * back[0]);

        // Pickup and recovery amp.
        pickup_state = flush_denormal(pickup_state + pickup_c * (motion - pickup_state));
        const double picked = motion - 0.6 * pickup_state;
        const double wet = recovery_hp.process(pickup_lp.process(picked)) * pickup_gain;

        const double m = std::clamp(mix, 0.0, 1.0);
        return x * (1.0 - 0.32 * m) + wet * m;
    }
};

} // namespace hammond::dsp
