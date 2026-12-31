#pragma once

// The mechanics that turn the two Leslie rotors. Each rotor has its own motor
// stack and belt: a shaded-pole fast motor, a geared slow motor whose shaft is
// pulled against a rubber tyre on the fast motor, a belt that can slip, and a
// rotor with inertia, bearing friction and windage. Speed ramps, the brake
// into chorale and the long coast to rest all come out of those parts.
//
// Speeds are in revolutions per second, referred to the rotor; torques are
// expressed as the rotor acceleration they would cause. The constants are tuned
// to published rise and fall times, not measured from a cabinet.

#include "hammond/ProductionParams.h"

#include <algorithm>
#include <cmath>

namespace hammond::dsp {

struct LeslieDriveSpec {
    double fast_hz;
    double slow_hz;
    double motor_inertia;   // motor shaft and pulley, relative to the rotor
    double belt_grip;       // belt drag per rev/s of creep, 1/s
    double pull_limit;      // most the belt's tight side can accelerate the rotor
    double brake_limit;     // and decelerate it, with the tensioner giving way
    double fast_peak;       // shaded-pole breakdown torque
    double slow_grip;       // tyre drag per rev/s of slip on the motor shaft, 1/s
    double slow_drive;      // most the slow motor can push
    double slow_brake;      // most the tyre can hold back
    double coulomb;         // bearing friction
    double viscous;         // per rev/s
    double windage;         // per (rev/s)^2
    double splice_per_rev;  // belt splice passes per rotor revolution
};

// The horn is light and its motor comparatively heavy; the drum is the reverse.
inline constexpr LeslieDriveSpec kHornDrive{
    6.67, 0.80, 0.22, 40.0, 7.6, 2.2, 10.5, 30.0, 6.0, 14.0, 0.15, 0.08, 0.022, 0.61};
inline constexpr LeslieDriveSpec kDrumDrive{
    5.70, 0.67, 0.08, 14.0, 1.55, 0.78, 2.3, 30.0, 3.0, 6.0, 0.05, 0.03, 0.007, 0.43};

class LeslieRotorDrive {
public:
    explicit constexpr LeslieRotorDrive(const LeslieDriveSpec& spec) noexcept : spec_(&spec) {}

    [[nodiscard]] double target_hz(LeslieSpeed speed) const noexcept {
        return speed == LeslieSpeed::Fast ? spec_->fast_hz
             : speed == LeslieSpeed::Slow ? spec_->slow_hz : 0.0;
    }
    [[nodiscard]] double hz() const noexcept { return rotor_; }

    // Puts motor and rotor at their running speeds at once.
    void snap(LeslieSpeed speed) noexcept {
        speed_ = speed;
        rotor_ = target_hz(speed);
        motor_ = motor_running_hz(rotor_);
        engage_ = 0.0;
        splice_ = 0.0;
        rising_ = false;
    }

    // Advances by dt seconds. rise and fall stretch time while speeding up and
    // slowing down, which scales the ramp without changing its shape.
    void advance(LeslieSpeed speed, double rise, double fall, double dt) noexcept {
        const auto& s = *spec_;
        if (speed != speed_) {
            speed_ = speed;
            rising_ = target_hz(speed) > rotor_;
            // The slow motor's field takes a moment to pull its shaft home.
            engage_ = speed == LeslieSpeed::Slow ? 0.12 : 0.0;
        }
        const double step = dt / (rising_ ? rise : fall);
        const double target = target_hz(speed_);
        const double running = motor_running_hz(target);
        const double load = drag(target);

        double motor_torque = -0.3 * s.coulomb; // unpowered bearings
        if (speed_ == LeslieSpeed::Fast) {
            // Induction torque against slip (Kloss): weak from rest, strongest
            // part way up, falling away as the motor nears its running speed.
            constexpr double kPeakSlip = 0.35;
            const double slip = std::clamp((running - motor_) / running, -1.0, 1.0);
            motor_torque = load + s.fast_peak * 2.0 * slip * kPeakSlip
                                      / (slip * slip + kPeakSlip * kPeakSlip);
        } else if (speed_ == LeslieSpeed::Slow) {
            if (engage_ > 0.0) {
                engage_ -= step;
            } else {
                motor_torque = load + std::clamp(s.slow_grip * s.motor_inertia
                                                     * (running - motor_),
                                                 -s.slow_brake, s.slow_drive);
            }
        }

        const double belt = std::clamp(s.belt_grip * (motor_ - rotor_),
                                       -s.brake_limit, s.pull_limit);
        motor_ = std::max(0.0, motor_ + step * (motor_torque - belt) / s.motor_inertia);
        rotor_ = std::max(0.0, rotor_ + step * (belt - drag(rotor_)));
        if (speed_ == LeslieSpeed::Stop && rotor_ < 0.03 && motor_ < 0.06) {
            rotor_ = motor_ = 0.0;
        }

        splice_ += s.splice_per_rev * rotor_ * dt;
        splice_ -= std::floor(splice_);
    }

    // Small speed ripple as the belt's splice goes round the pulleys.
    [[nodiscard]] double ripple() const noexcept {
        return 0.0025 * std::sin(6.283185307179586 * splice_);
    }

private:
    [[nodiscard]] double drag(double hz) const noexcept {
        if (hz <= 0.0) return 0.0;
        return spec_->coulomb + hz * (spec_->viscous + spec_->windage * hz);
    }
    // The belt creeps under load, so the motor runs a little ahead of the rotor.
    [[nodiscard]] double motor_running_hz(double rotor_hz) const noexcept {
        return rotor_hz + drag(rotor_hz) / spec_->belt_grip;
    }

    const LeslieDriveSpec* spec_;
    LeslieSpeed speed_{LeslieSpeed::Slow};
    double rotor_{0.0};
    double motor_{0.0};
    double engage_{0.0};
    double splice_{0.0};
    bool rising_{false};
};

} // namespace hammond::dsp
