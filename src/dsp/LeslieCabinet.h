#pragma once

#include "Common.h"
#include "LeslieDrive.h"
#include "LeslieHorn.h"
#include "LeslieSpeaker.h"
#include "WoodResonance.h"
#include "hammond/ProductionParams.h"

namespace hammond::dsp {

// ============================================================================
// M7 Physical Leslie 122/147 Drivers, 3D Dual-Rotor & Plywood Cabinet Acoustics
// ============================================================================
struct LeslieCabinetAcoustics {
    LeslieHornDriver horn_driver{};
    LeslieWoofer woofer{};
    ModalBank<6> panels{};

    double horn_angle{0.08};
    double drum_angle{0.31};
    LeslieRotorDrive horn_drive{kHornDrive};
    LeslieRotorDrive drum_drive{kDrumDrive};
    double horn_hz{0.80};
    double drum_hz{0.67};
    double horn_ripple{0.0};
    double drum_ripple{0.0};
    unsigned drive_tick{0};

    OnePole horn_band_split{};

    FractionalDelay<8192> horn_delay{};
    FractionalDelay<8192> horn_wall_delay{};
    FractionalDelay<8192> drum_delay{};
    OnePole drum_band_split{};

    LeslieHornBeam horn_beam_l{};
    LeslieHornBeam horn_beam_r{};
    OnePole drum_baffle_l{};
    OnePole drum_baffle_r{};
    OnePole cab_refl_l{};
    OnePole cab_refl_r{};
    // The room as each mic hears it, and each cardioid's proximity effect.
    OnePole room_l{};
    OnePole room_r{};
    OnePole prox_l{};
    OnePole prox_r{};
    double room_alpha_{0.45};
    double prox_alpha_{0.0078};

    double fs_{48000.0};
    double dt_{1.0 / 48000.0};
    double inv_c_fs_{48000.0 / 343.0};
    double split_alpha_{0.27};
    double wood_alpha_{0.29};
    double drum_split_alpha_{0.026};
    double beam_low_alpha_{0.21};
    double beam_high_alpha_{0.41};

    void prepare(double fs, bool is_147) noexcept {
        fs_ = fs;
        dt_ = 1.0 / fs;
        inv_c_fs_ = fs / 343.0;
        split_alpha_ = 1.0 - std::exp(-kTwoPi * 2400.0 / fs);
        wood_alpha_ = 1.0 - std::exp(-kTwoPi * 2650.0 / fs);
        drum_split_alpha_ = 1.0 - std::exp(-kTwoPi * 200.0 / fs);
        room_alpha_ = 1.0 - std::exp(-kTwoPi * 4500.0 / fs);
        prox_alpha_ = 1.0 - std::exp(-kTwoPi * kProximityCornerHz / fs);
        beam_low_alpha_ = 1.0 - std::exp(-kTwoPi * 1800.0 / fs);
        beam_high_alpha_ = 1.0 - std::exp(-kTwoPi * 4000.0 / fs);
        horn_driver.prepare(fs, is_147 ? 6900.0 : 6100.0);
        woofer.prepare(fs);
        panels.prepare(fs, kLeslieCabinetModes);
        reset();
    }

    // Horn driver rolloff, continuously between the 122 and the 147.
    void update_model(double blend_147) noexcept {
        horn_driver.set_rolloff(6100.0 + 800.0 * blend_147);
    }

    void reset() noexcept {
        horn_driver.reset();
        woofer.reset();
        panels.reset();
        horn_angle = 0.08;
        drum_angle = 0.31;
        snap_speed(LeslieSpeed::Slow);
        horn_band_split.reset();
        horn_delay.reset();
        horn_wall_delay.reset();
        drum_delay.reset();
        drum_band_split.reset();
        horn_beam_l.reset();
        horn_beam_r.reset();
        drum_baffle_l.reset();
        drum_baffle_r.reset();
        cab_refl_l.reset();
        cab_refl_r.reset();
        room_l.reset();
        room_r.reset();
        prox_l.reset();
        prox_r.reset();
    }

    // Linear interpolation is enough for the diffuse, low-passed reflections.
    template <std::size_t N>
    [[nodiscard]] static double tap(const FractionalDelay<N>& line, double delay) noexcept {
        const double d = std::clamp(delay, 1.0, static_cast<double>(N - 4U));
        const auto whole = static_cast<std::size_t>(d);
        const double frac = d - static_cast<double>(whole);
        const std::size_t i = (line.write_pos - 1U - whole) & FractionalDelay<N>::kMask;
        const double a = line.buffer[i];
        const double b = line.buffer[(i - 1U) & FractionalDelay<N>::kMask];
        return a + frac * (b - a);
    }

    // Pressure-gradient half of a cardioid near a point source, relative to the
    // default placement: close mics gain bass and distant ones lose it.
    static constexpr double kProximityCornerHz = 60.0;
    [[nodiscard]] static double proximity_gain(double dist_m) noexcept {
        constexpr double kDefaultDistance = 0.28 + 0.35 * 1.22;
        return 343.0 / (2.0 * kTwoPi * kProximityCornerHz)
             * (1.0 / dist_m - 1.0 / kDefaultDistance);
    }

    // Puts the rotors at speed at once, for a session that starts already set.
    void snap_speed(LeslieSpeed speed) noexcept {
        horn_drive.snap(speed);
        drum_drive.snap(speed);
        horn_hz = horn_drive.hz();
        drum_hz = drum_drive.hz();
        horn_ripple = drum_ripple = 0.0;
        drive_tick = 0;
    }

    void process(double treble_volts,
                 double bass_volts,
                 LeslieSpeed speed,
                 double rise_time,
                 double fall_time,
                 double mic_distance,
                 double mic_spread,
                 double horn_drum_balance,
                 double& out_l,
                 double& out_r) noexcept {
        const double horn_drv = horn_driver.process(treble_volts);

        const double drum_drv = woofer.process(bass_volts);

        // The mechanics are far slower than the audio, so they step in small blocks.
        constexpr unsigned kDriveInterval = 16;
        if (drive_tick++ % kDriveInterval == 0) {
            const double rise_scale = 0.5 + std::clamp(rise_time, 0.0, 1.0) * 1.5;
            const double fall_scale = 0.5 + std::clamp(fall_time, 0.0, 1.0) * 1.5;
            const double step = kDriveInterval * dt_;
            horn_drive.advance(speed, rise_scale, fall_scale, step);
            drum_drive.advance(speed, rise_scale, fall_scale, step);
            horn_hz = horn_drive.hz();
            drum_hz = drum_drive.hz();
            horn_ripple = horn_drive.ripple();
            drum_ripple = drum_drive.ripple();
        }

        // A stock 122 has no brake: a stopped rotor rests wherever it lands.
        horn_angle += horn_hz * (1.0 + horn_ripple) * dt_;
        if (horn_angle >= 1.0) horn_angle -= 1.0;
        // The drum turns against the horn.
        drum_angle -= drum_hz * (1.0 + drum_ripple) * dt_;
        if (drum_angle < 0.0) drum_angle += 1.0;

        const double horn_lo = horn_band_split.process(horn_drv, split_alpha_);
        const double horn_hi = horn_drv - horn_lo;

        horn_delay.push(horn_drv);
        horn_wall_delay.push(horn_lo + 0.55 * horn_hi);
        drum_delay.push(drum_drv);

        const double dist_m = 0.28 + std::clamp(mic_distance, 0.0, 1.0) * 1.22;
        const double spread = std::clamp(mic_spread, 0.0, 1.0);
        const double half_ang_h = 0.5 * spread * kPi;
        const double half_ang_d = 0.5 * (spread * 0.45) * kPi;

        const double ha = horn_angle * kTwoPi;
        const double da = drum_angle * kTwoPi;
        const double cos_ha = std::cos(ha), sin_ha = std::sin(ha);
        const double cos_da = std::cos(da), sin_da = std::sin(da);
        const double cos_mh = std::cos(half_ang_h), sin_mh = std::sin(half_ang_h);
        const double cos_md = std::cos(half_ang_d), sin_md = std::sin(half_ang_d);

        // Angle-addition identities save 4 trig calls per sample!
        const double cos_hl = cos_ha * cos_mh + sin_ha * sin_mh;
        const double cos_hr = cos_ha * cos_mh - sin_ha * sin_mh;
        const double cos_dl = cos_da * cos_md + sin_da * sin_md;
        const double cos_dr = cos_da * cos_md - sin_da * sin_md;

        constexpr double kHornR = 0.19;
        // The woofer is fixed; only the drum's scoop turns, so its Doppler is small.
        constexpr double kDrumR = 0.07;
        const double d2h = dist_m * dist_m + kHornR * kHornR;
        const double d2d = dist_m * dist_m + kDrumR * kDrumR;
        const double dist_hl = std::sqrt(d2h - 2.0 * dist_m * kHornR * cos_hl);
        const double dist_hr = std::sqrt(d2h - 2.0 * dist_m * kHornR * cos_hr);
        const double dist_dl = std::sqrt(d2d - 2.0 * dist_m * kDrumR * cos_dl);
        const double dist_dr = std::sqrt(d2d - 2.0 * dist_m * kDrumR * cos_dr);

        const double del_hl = dist_hl * inv_c_fs_;
        const double del_hr = dist_hr * inv_c_fs_;
        // The moving cone is nearer or farther: a little Doppler from the lows.
        const double cone = woofer.travel_m();
        const double del_dl = (dist_dl - cone) * inv_c_fs_;
        const double del_dr = (dist_dr - cone) * inv_c_fs_;

        const double att_hl = dist_m / std::max(0.12, dist_hl);
        const double att_hr = dist_m / std::max(0.12, dist_hr);
        const double att_dl = dist_m / std::max(0.12, dist_dl);
        const double att_dr = dist_m / std::max(0.12, dist_dr);

        // Chebyshev T4(cos x) = 8*c^4 - 8*c^2 + 1 gives exact cos(4x) with ZERO trig calls!
        const double c_hl2 = cos_hl * cos_hl;
        const double c_hr2 = cos_hr * cos_hr;
        const double cos4_l = 8.0 * c_hl2 * c_hl2 - 8.0 * c_hl2 + 1.0;
        const double cos4_r = 8.0 * c_hr2 * c_hr2 - 8.0 * c_hr2 + 1.0;
        const double louver_l = 1.0 - 0.11 * (0.5 - 0.5 * cos4_l);
        const double louver_r = 1.0 - 0.11 * (0.5 - 0.5 * cos4_r);

        // The louvres chop the beam as the mouth sweeps past them.
        const double hl_dir = horn_beam_l.process(horn_delay.read(del_hl), cos_hl,
                                                  beam_low_alpha_, beam_high_alpha_)
                              * louver_l * att_hl;
        const double hr_dir = horn_beam_r.process(horn_delay.read(del_hr), cos_hr,
                                                  beam_low_alpha_, beam_high_alpha_)
                              * louver_r * att_hr;

        // Cabinet walls as image sources: each mirrored horn mouth moves against
        // the real one, so every reflection carries its own Doppler shift.
        constexpr double kHalfWidth = 0.37;
        constexpr double kBackDepth = 0.28;
        constexpr double kWallGain = 0.55;
        const double px = kHornR * sin_ha;
        const double py = kHornR * cos_ha;
        const std::array<std::array<double, 4>, 3> images{{
            {2.0 * kHalfWidth - px, py, -sin_ha, cos_ha},
            {-2.0 * kHalfWidth - px, py, -sin_ha, cos_ha},
            {px, -2.0 * kBackDepth - py, sin_ha, -cos_ha},
        }};
        const auto walls = [&](double mic_x, double mic_y) noexcept {
            double sum = 0.0;
            for (const auto& [x, y, ux, uy] : images) {
                const double dx = mic_x - x;
                const double dy = mic_y - y;
                const double r = std::sqrt(dx * dx + dy * dy);
                const double fwd = 0.5 + 0.5 * (ux * dx + uy * dy) / std::max(0.05, r);
                sum += horn_wall_delay.read(r * inv_c_fs_) * (0.25 + 0.75 * fwd * fwd)
                     * (dist_m / std::max(dist_m, r));
            }
            return sum * kWallGain;
        };

        // Inside the treble compartment. Sound that bounces twice still leaves
        // through the louvres: back wall then a side wall (the two rear
        // corners), and off the front louvre frame then the back wall. The two
        // reflections turn the corner images back into mirrored, receding
        // sources, so each sweeps its own comb as the horn turns.
        constexpr double kFrontDepth = 0.30;
        constexpr double kCornerGain = kWallGain * kWallGain;
        constexpr double kLouvreGain = 0.25 * kWallGain; // mostly open slats
        const std::array<std::array<double, 5>, 3> second{{
            {2.0 * kHalfWidth - px, -2.0 * kBackDepth - py, -sin_ha, -cos_ha, kCornerGain},
            {-2.0 * kHalfWidth - px, -2.0 * kBackDepth - py, -sin_ha, -cos_ha, kCornerGain},
            {px, py - 2.0 * (kBackDepth + kFrontDepth), sin_ha, cos_ha, kLouvreGain},
        }};
        const auto bounces = [&](double mic_x, double mic_y) noexcept {
            double sum = 0.0;
            for (const auto& [x, y, ux, uy, gain] : second) {
                const double dx = mic_x - x;
                const double dy = mic_y - y;
                const double r = std::sqrt(dx * dx + dy * dy);
                const double fwd = 0.5 + 0.5 * (ux * dx + uy * dy) / r;
                sum += tap(horn_wall_delay, r * inv_c_fs_) * gain
                     * (0.25 + 0.75 * fwd * fwd) * (dist_m / r);
            }
            return sum;
        };
        // The compartment's floor and roof sit unevenly about the mouth, giving
        // two short paths whose comb moves as the mouth nears and leaves a mic.
        const auto shelves = [&](double direct_m, double cos_off) noexcept {
            constexpr double kFloorDetour = 2.0 * 0.12;
            constexpr double kRoofDetour = 2.0 * 0.19;
            const double lo = std::sqrt(direct_m * direct_m + kFloorDetour * kFloorDetour);
            const double hi = std::sqrt(direct_m * direct_m + kRoofDetour * kRoofDetour);
            const double fwd = 0.5 + 0.5 * cos_off;
            return (tap(horn_wall_delay, lo * inv_c_fs_) * (dist_m / lo)
                    + tap(horn_wall_delay, hi * inv_c_fs_) * (dist_m / hi))
                 * 0.18 * (0.25 + 0.75 * fwd * fwd);
        };
        const double cab_l = cab_refl_l.process(
            walls(dist_m * sin_mh, dist_m * cos_mh) + bounces(dist_m * sin_mh, dist_m * cos_mh)
                + shelves(dist_hl, cos_hl),
            wood_alpha_);
        const double cab_r = cab_refl_r.process(
            walls(-dist_m * sin_mh, dist_m * cos_mh) + bounces(-dist_m * sin_mh, dist_m * cos_mh)
                + shelves(dist_hr, cos_hr),
            wood_alpha_);
        const double refl_mix = 0.35 + 0.20 * std::clamp(mic_distance, 0.0, 1.0);

        // Floor and room, also as image sources. Geometry in metres about the
        // rotor axis: a 122 standing on a wood floor, 0.65 m off the back wall,
        // in a room 4.4 m wide with a 2.7 m ceiling. Each path keeps its own
        // level against the direct sound, so backing the mics off lets the
        // room in, and each horn image turns, so the room swirls too.
        constexpr double kHornZ = 0.86;
        constexpr double kDrumZ = 0.30;
        // {x, y, z, horn axis x, horn axis y, wall reflectance}
        const std::array<std::array<double, 6>, 5> room_images{{
            {px, py, -kHornZ, sin_ha, cos_ha, 0.60},                   // floor
            {px, -1.82 - py, kHornZ, sin_ha, -cos_ha, 0.60},           // back wall
            {4.4 - px, py, kHornZ, -sin_ha, cos_ha, 0.50},             // right wall
            {-4.4 - px, py, kHornZ, -sin_ha, cos_ha, 0.50},            // left wall
            {px, py, 5.4 - kHornZ, sin_ha, cos_ha, 0.45},              // ceiling
        }};
        const auto room = [&](double mic_x, double mic_y) noexcept {
            double sum = 0.0;
            for (const auto& [x, y, z, ux, uy, reflectance] : room_images) {
                const double dx = mic_x - x;
                const double dy = mic_y - y;
                const double dz = kHornZ - z;
                const double r = std::sqrt(dx * dx + dy * dy + dz * dz);
                const double inv_r = 1.0 / r;
                const double fwd = 0.5 + 0.5 * (ux * dx + uy * dy) * inv_r;
                // Cardioids aim at the cabinet.
                const double aim = (mic_x * dx + mic_y * dy) / dist_m * inv_r;
                sum += tap(horn_wall_delay, r * inv_c_fs_) * reflectance
                     * (0.25 + 0.75 * fwd * fwd) * (0.5 + 0.5 * aim)
                     * std::min(1.0, dist_m * inv_r);
            }
            return sum;
        };
        // The drum pair sits low, so the floor is its main reflection.
        const double drum_floor_r = std::sqrt(dist_m * dist_m + 4.0 * kDrumZ * kDrumZ);
        const double drum_floor = tap(drum_delay, drum_floor_r * inv_c_fs_) * 0.60
            * (0.5 + 0.5 * dist_m / drum_floor_r) * (dist_m / drum_floor_r);
        // The back and side walls return the bass too. The mics stand at
        // different distances from the side walls, which widens the low end.
        // {x, y, wall reflectance}
        constexpr std::array<std::array<double, 3>, 3> kDrumImages{{
            {0.0, -1.82, 0.60}, {4.4, 0.0, 0.50}, {-4.4, 0.0, 0.50}}};
        const auto room_bass = [&](double mic_x, double mic_y) noexcept {
            double sum = 0.0;
            for (const auto& [x, y, reflectance] : kDrumImages) {
                const double dx = mic_x - x;
                const double dy = mic_y - y;
                const double r = std::sqrt(dx * dx + dy * dy);
                const double aim = (mic_x * dx + mic_y * dy) / (dist_m * r);
                sum += tap(drum_delay, r * inv_c_fs_) * reflectance * (0.5 + 0.5 * aim)
                     * std::min(1.0, dist_m / r);
            }
            return sum;
        };

        const double hl = hl_dir + cab_l * refl_mix
            + room_l.process(room(dist_m * sin_mh, dist_m * cos_mh), room_alpha_);
        const double hr = hr_dir + cab_r * refl_mix
            + room_r.process(room(-dist_m * sin_mh, dist_m * cos_mh), room_alpha_);

        // The scoop barely shadows the lowest bass, so it pulses far less there.
        const double drum_dl = drum_delay.read(del_dl);
        const double drum_dr = drum_delay.read(del_dr);
        const double drum_low = drum_band_split.process(0.5 * (drum_dl + drum_dr), drum_split_alpha_);
        const double dl_raw = (drum_low * (0.90 + 0.10 * cos_dl)
                               + (drum_dl - drum_low) * (0.62 + 0.38 * cos_dl)) * att_dl;
        const double dr_raw = (drum_low * (0.90 + 0.10 * cos_dr)
                               + (drum_dr - drum_low) * (0.62 + 0.38 * cos_dr)) * att_dr;
        const double dl_alpha = std::clamp(0.32 + 0.50 * (0.5 + 0.5 * cos_dl), 0.18, 0.90);
        const double dr_alpha = std::clamp(0.32 + 0.50 * (0.5 + 0.5 * cos_dr), 0.18, 0.90);
        const double dl = drum_baffle_l.process(dl_raw, dl_alpha);
        const double dr = drum_baffle_r.process(dr_raw, dr_alpha);

        // The bass compartment: the drum's scoop mirrored in its side and back
        // walls. The images circle the opposite way to the scoop.
        constexpr double kDrumHalfWidth = 0.37;
        constexpr double kDrumBackDepth = 0.28;
        constexpr double kDrumWallGain = 0.12;
        const double qx = kDrumR * sin_da;
        const double qy = kDrumR * cos_da;
        const std::array<std::array<double, 4>, 3> drum_images{{
            {2.0 * kDrumHalfWidth - qx, qy, -sin_da, cos_da},
            {-2.0 * kDrumHalfWidth - qx, qy, -sin_da, cos_da},
            {qx, -2.0 * kDrumBackDepth - qy, sin_da, -cos_da},
        }};
        const auto drum_walls = [&](double mic_x, double mic_y) noexcept {
            double sum = 0.0;
            for (const auto& [x, y, ux, uy] : drum_images) {
                const double dx = mic_x - x;
                const double dy = mic_y - y;
                const double r = std::sqrt(dx * dx + dy * dy);
                const double fwd = 0.5 + 0.5 * (ux * dx + uy * dy) / r;
                sum += tap(drum_delay, r * inv_c_fs_) * (0.62 + 0.38 * fwd) * (dist_m / r);
            }
            return sum * kDrumWallGain;
        };
        const double drum_cab_l = drum_walls(dist_m * sin_md, dist_m * cos_md);
        const double drum_cab_r = drum_walls(-dist_m * sin_md, dist_m * cos_md);

        const double h_gain = std::clamp(horn_drum_balance * 2.0, 0.0, 1.6);
        const double d_gain = std::clamp((1.0 - horn_drum_balance) * 2.0, 0.0, 1.6);
        double mix_l = hl * h_gain + (dl + drum_floor + drum_cab_l
            + room_bass(dist_m * sin_mh, dist_m * cos_mh)) * d_gain;
        double mix_r = hr * h_gain + (dr + drum_floor + drum_cab_r
            + room_bass(-dist_m * sin_mh, dist_m * cos_mh)) * d_gain;
        // The plywood rings with the woofer and the low end of the horn. It does
        // not turn, so it stays still while the rotors sweep past.
        double wood_l = 0.0;
        double wood_r = 0.0;
        panels.process(drum_drv + 0.25 * horn_lo, wood_l, wood_r);
        // Coincident mics (no spread) hear the same panels.
        const double wood_mid = 0.5 * (wood_l + wood_r);
        const double wood_side = 0.5 * spread * (wood_l - wood_r);
        mix_l += wood_mid + wood_side;
        mix_r += wood_mid - wood_side;
        const double prox = proximity_gain(dist_m);
        // The added reflections carry energy; trim so the default placement
        // keeps the level the presets were matched at.
        constexpr double kReflectionTrim = 0.710;
        out_l = kReflectionTrim * (mix_l + prox * prox_l.process(mix_l, prox_alpha_));
        out_r = kReflectionTrim * (mix_r + prox * prox_r.process(mix_r, prox_alpha_));
    }
};

} // namespace hammond::dsp
