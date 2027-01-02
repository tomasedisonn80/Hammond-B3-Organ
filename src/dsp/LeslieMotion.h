#pragma once

// Where a Leslie rotor was when the sound now reaching a microphone left it.
//
// A microphone hearing sound at time t hears the mouth as it was at t - tau,
// where tau = |mic - source(t - tau)| / c. Delay, beam direction and louvre
// position all belong to that earlier angle. Using the angle at reception time
// is wrong by omega * tau: about 7 degrees over one metre at 6.67 Hz, and over
// 40 degrees for a six metre room path.
//
// Derived from geometry and the acoustics of moving sources; the rotor radii
// and image positions the caller supplies keep their own provenance. The rotor
// speed is taken as constant over tau, which is wrong by under half a degree
// during the hardest ramp of LeslieDrive.h with tau up to 17 ms.

#include <cmath>

namespace hammond::dsp {

inline constexpr double kSoundSpeed = 343.0;

// The rotor at reception time. omega is in rad/s, negative for the drum.
struct RotorPhase {
    double sin_a;
    double cos_a;
    double omega;
};

// A mirrored copy of the source: (ox + mx * px, oy + my * py), mx and my = +-1.
// The default is the source itself.
struct SourceImage {
    double ox{0.0};
    double oy{0.0};
    double mx{1.0};
    double my{1.0};
};

struct Emission {
    double sin_a;    // rotor angle when the sound left
    double cos_a;
    double dx;       // from the (image) source, then, to the microphone
    double dy;
    double distance; // metres
    double delay_s;
    // Pressure gain of a moving source, 1 / (1 - M_r)^2, where M_r is its Mach
    // number toward the microphone. About +-0.4 dB for the horn on tremolo.
    // A time-varying delay line does not produce this by itself.
    double gain;
};

// The source moves on a circle of radius_m as (r sin a, r cos a). dz is the
// height difference to the microphone. Fixed cost: two square roots for the
// delay and no trigonometry. omega * tau must stay under about 1 radian.
[[nodiscard]] inline Emission emission(const RotorPhase& rotor, double radius_m,
                                       const SourceImage& image, double mic_x,
                                       double mic_y, double dz = 0.0) noexcept {
    const auto at = [&](double back) noexcept {
        // sin and cos of a small angle; error below 2e-4 rad at 0.73 rad.
        const double b2 = back * back;
        const double s = back * (1.0 - b2 * (1.0 / 6.0 - b2 * (1.0 / 120.0)));
        const double c = 1.0 - b2 * (0.5 - b2 * (1.0 / 24.0));
        Emission e{};
        e.sin_a = rotor.sin_a * c - rotor.cos_a * s;
        e.cos_a = rotor.cos_a * c + rotor.sin_a * s;
        e.dx = mic_x - (image.ox + image.mx * radius_m * e.sin_a);
        e.dy = mic_y - (image.oy + image.my * radius_m * e.cos_a);
        e.distance = std::sqrt(e.dx * e.dx + e.dy * e.dy + dz * dz);
        e.delay_s = e.distance / kSoundSpeed;
        return e;
    };
    // One Newton step from the reception-time distance.
    const double first = at(0.0).delay_s;
    Emission e = at(rotor.omega * first);
    const double vx = image.mx * radius_m * e.cos_a * rotor.omega;
    const double vy = -image.my * radius_m * e.sin_a * rotor.omega;
    const double mach = (vx * e.dx + vy * e.dy)
                        / (kSoundSpeed * std::fmax(e.distance, 0.05));
    const double stretch = 1.0 / (1.0 - mach);
    e.gain = stretch * stretch;
    const double delay = first + (e.delay_s - first) * stretch;
    // Turn the angle on to the corrected time; first order is enough.
    const double turn = rotor.omega * (delay - first);
    const double sin_a = e.sin_a;
    e.sin_a -= e.cos_a * turn;
    e.cos_a += sin_a * turn;
    e.delay_s = delay;
    e.distance = delay * kSoundSpeed;
    return e;
}

} // namespace hammond::dsp
