#pragma once

#include "hammond/Types.h"

#include <cmath>
#include <cstdint>
#include <string_view>

namespace hammond {

inline constexpr std::string_view kPercussionModelId = "shared-readiness-v1";

enum class PercussionHarmonic : std::uint8_t { Second = 0, Third = 1 };
enum class PercussionVolume : std::uint8_t { Normal = 0, Soft = 1 };
enum class PercussionDecay : std::uint8_t { Slow = 0, Fast = 1 };

// Retained controls only. Eligibility, physical contacts and the evolving
// readiness state are separate; changing these controls never initializes q.
struct PercussionSettings {
    bool enabled{false};
    PercussionHarmonic harmonic{PercussionHarmonic::Second};
    PercussionVolume volume{PercussionVolume::Normal};
    PercussionDecay decay{PercussionDecay::Slow};

    [[nodiscard]] bool operator==(const PercussionSettings&) const noexcept = default;
};

[[nodiscard]] constexpr bool is_valid_percussion_settings(
    const PercussionSettings& settings) noexcept {
    return (settings.harmonic == PercussionHarmonic::Second ||
            settings.harmonic == PercussionHarmonic::Third) &&
           (settings.volume == PercussionVolume::Normal ||
            settings.volume == PercussionVolume::Soft) &&
           (settings.decay == PercussionDecay::Slow ||
            settings.decay == PercussionDecay::Fast);
}

// All times are seconds; all gains are dimensionless normalized amplitudes.
// Zero initialization is deliberately invalid. Bounds are engineering support
// limits, not manufacturer specifications: taus [1e-4, 60], percussion gains and
// fast multiplier [0, 4], upper-sustain gain [0, 1].
struct PercussionProfile {
    double slow_decay_seconds{0.0};
    double fast_decay_seconds{0.0};
    double recovery_seconds{0.0};
    double normal_gain{0.0};
    double soft_gain{0.0};
    double fast_gain_multiplier{0.0};
    double normal_sustain_gain{0.0};

    [[nodiscard]] bool operator==(const PercussionProfile&) const noexcept = default;
};

// Unmeasured readiness surrogate. Atlas p.135 gives the isolated RC hypotheses:
// C31=0.33 uF, R57=1.5 Mohm, R58=4.7 Mohm, R55+R56=104 kohm. They are NOT
// measured audible decay lengths or a complete AO-28 transfer. The gain choices
// and F(q)=q are proposed normalized engineering values; see assignment 08.
[[nodiscard]] constexpr PercussionProfile make_nominal_percussion_profile() noexcept {
    // Audible taus: the service guidance is inaudibility (-60 dB) after about
    // 4 s slow and 1 s fast. The bare RC products (1.55 s, 0.375 s) ring far
    // longer than that because the control tube cuts off before C31 is empty.
    constexpr double kLn1000 = 6.907755278982137;
    return {4.0 / kLn1000, 1.0 / kLn1000,
            0.03432, 1.0, 0.5, 1.5, 0.70710678118654752440};
}

// Control-tube stage of the physical split path (PercussionState stays the
// plain C31 charge). Both curves are unmeasured engineering estimates.
//
// A remote-cutoff tube's gain does not follow the capacitor voltage linearly:
// it falls faster at the strike and reaches cutoff before C31 is empty.
// Returns the factor applied on top of gain(); 1 when fully charged, 0 empty.
[[nodiscard]] constexpr double percussion_tube_law(double readiness) noexcept {
    constexpr double kKnee = 0.7;      // lower: sharper "ping"
    constexpr double kCutoff = 0.001;  // charge where the tail starts to choke
    return (kKnee + (1.0 - kKnee) * readiness) *
           (readiness * (1.0 + kCutoff) / (readiness + kCutoff));
}

// Gentle odd-order compression of the push-pull pair (even terms cancel), so a
// percussive chord thickens instead of adding up perfectly linearly. The input
// is the summed harmonic in source-amplitude units; one key is about 1% THD.
[[nodiscard]] inline double percussion_tube_saturation(double x) noexcept {
    constexpr double kHeadroom = 4.0;
    const double r = x / kHeadroom;
    return x / std::sqrt(1.0 + r * r);
}

[[nodiscard]] Status validate_percussion_profile(const PercussionProfile& profile,
                                                 double sample_rate) noexcept;

struct PercussionDiagnostics {
    bool prepared{false};
    double readiness{0.0};
    double sample_rate{0.0};

    [[nodiscard]] bool operator==(const PercussionDiagnostics&) const noexcept = default;
};

// One shared state per organ. This is not a per-note envelope, a voltage model,
// a complete percussion circuit, or a calibrated instrument. No source lookup,
// allocation, file access or host/UI state belongs here. All access is stopped
// or on the processing thread; there is no concurrent publication protocol.
class PercussionState {
public:
    // Validate and precompute coefficients before installation. Success starts
    // q=1; failure preserves all previous state. Only the project's three
    // supported rates are accepted. Rate migration is not this reset operation.
    [[nodiscard]] Status prepare(const PercussionProfile& profile,
                                 double sample_rate) noexcept;

    // Recompute rate-dependent coefficients from the owned profile without
    // advancing time or changing readiness/gains. Requires preparation; only
    // the three supported rates are accepted. Same-rate calls are exact no-ops.
    // Every failure preserves all state and future behavior. Like preparation,
    // this stopped/same-thread lifecycle action evaluates exponentials; it is
    // not part of advance_frame or a concurrent host/device change protocol.
    [[nodiscard]] Status reconfigure_sample_rate(double sample_rate) noexcept;

    [[nodiscard]] bool prepared() const noexcept { return prepared_; }
    [[nodiscard]] double readiness() const noexcept { return readiness_; }
    [[nodiscard]] PercussionDiagnostics diagnostics() const noexcept {
        return {prepared_, readiness_, sample_rate_};
    }

    // Read gain for sample n BEFORE advance_frame. The engine additionally gates
    // percussion on upper-B route eligibility and supplies the existing shared
    // second/third-harmonic contact audio independently of drawbar gain.
    // Disabled, invalid or unprepared settings produce zero percussion gain.
    [[nodiscard]] double gain(const PercussionSettings& settings) const noexcept;

    // Apply only to eligible upper-B sustained audio, never lower/manual-global
    // or percussion audio. Disabled, Soft, invalid or unprepared returns unity.
    // The engine separately masks the eligible sustained 1-foot branch while
    // retaining its physical contact and stored drawbar position.
    [[nodiscard]] double upper_sustain_gain(const PercussionSettings& settings) const noexcept;

    // Advance n -> n+1 AFTER rendering current q[n]. The detector is already
    // resolved by Engine: eligible && OR(upper physical contact index 8).
    // Active detector decays; an open detector recovers, including while routing
    // is ineligible. This held-key routing policy is nominal pending captures.
    // No event, route/tablet change, or newly joining note resets readiness.
    // A zero-frame host call must not call this method. Invalid settings,
    // unprepared use, or a connected detector with disabled percussion returns
    // false and changes nothing. Success advances exactly one sample.
    // Decay values below the smallest normal double are flushed to zero to
    // avoid persistent subnormal arithmetic; see the explicit numerical note.
    [[nodiscard]] bool advance_frame(bool routed_detector,
                                      const PercussionSettings& settings) noexcept;

private:
    PercussionProfile profile_{};
    double slow_decay_factor_{0.0};
    double fast_decay_factor_{0.0};
    double recovery_step_{0.0};
    double readiness_{0.0};
    double sample_rate_{0.0};
    bool prepared_{false};
};

} // namespace hammond
