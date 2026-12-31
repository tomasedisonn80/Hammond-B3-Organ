#pragma once

#include "Common.h"
#include "hammond/ProductionParams.h"

namespace hammond::dsp {

// ============================================================================
// M7 Physical Leslie 122/147 Drivers, 3D Dual-Rotor & Plywood Cabinet Acoustics
// ============================================================================
struct LeslieCabinetAcoustics {
    Biquad v21_throat{};
    Biquad v21_rolloff{};
    Biquad woofer_hp{};
    Biquad woofer_port{};
    Biquad woofer_body{};
    Biquad woofer_cone_lp{};

    double horn_angle{0.08};
    double drum_angle{0.31};
    double horn_hz{0.80};
    double drum_hz{0.67};
    double flutter_phase{0.0};

    OnePole horn_band_split{};

    FractionalDelay<8192> horn_delay_lo{};
    FractionalDelay<8192> horn_delay_hi{};
    FractionalDelay<8192> horn_wall_delay{};
    FractionalDelay<8192> drum_delay{};
    OnePole drum_band_split{};

    OnePole horn_baffle_l{};
    OnePole horn_baffle_r{};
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

    void prepare(double fs, bool is_147) noexcept {
        fs_ = fs;
        dt_ = 1.0 / fs;
        inv_c_fs_ = fs / 343.0;
        split_alpha_ = 1.0 - std::exp(-kTwoPi * 2400.0 / fs);
        wood_alpha_ = 1.0 - std::exp(-kTwoPi * 2650.0 / fs);
        drum_split_alpha_ = 1.0 - std::exp(-kTwoPi * 200.0 / fs);
        room_alpha_ = 1.0 - std::exp(-kTwoPi * 4500.0 / fs);
        prox_alpha_ = 1.0 - std::exp(-kTwoPi * kProximityCornerHz / fs);
        v21_throat.set_peaking(fs, 2150.0, 1.15, 2.5);
        v21_rolloff.set_matched_lowpass(fs, is_147 ? 6900.0 : 6100.0, 0.68);
        woofer_hp.set_highpass(fs, 32.0, 0.707);
        woofer_port.set_peaking(fs, 85.0, 1.25, 2.3);
        woofer_body.set_peaking(fs, 215.0, 1.35, 1.9);
        woofer_cone_lp.set_lowpass(fs, 960.0, 0.707);
        reset();
    }

    // Horn driver rolloff, continuously between the 122 and the 147.
    void update_model(double blend_147) noexcept {
        v21_rolloff.set_matched_lowpass(fs_, 6100.0 + 800.0 * blend_147, 0.68);
    }

    void reset() noexcept {
        v21_throat.reset();
        v21_rolloff.reset();
        woofer_hp.reset();
        woofer_port.reset();
        woofer_body.reset();
        woofer_cone_lp.reset();
        horn_angle = 0.08;
        drum_angle = 0.31;
        horn_hz = 0.80;
        drum_hz = 0.67;
        flutter_phase = 0.0;
        horn_band_split.reset();
        horn_delay_lo.reset();
        horn_delay_hi.reset();
        horn_wall_delay.reset();
        drum_delay.reset();
        drum_band_split.reset();
        horn_baffle_l.reset();
        horn_baffle_r.reset();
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

    [[nodiscard]] static double horn_target_hz(LeslieSpeed speed) noexcept {
        return speed == LeslieSpeed::Fast ? 6.67 : speed == LeslieSpeed::Slow ? 0.80 : 0.0;
    }
    [[nodiscard]] static double drum_target_hz(LeslieSpeed speed) noexcept {
        return speed == LeslieSpeed::Fast ? 5.70 : speed == LeslieSpeed::Slow ? 0.67 : 0.0;
    }

    // Puts the rotors at speed at once, for a session that starts already set.
    void snap_speed(LeslieSpeed speed) noexcept {
        horn_hz = horn_target_hz(speed);
        drum_hz = drum_target_hz(speed);
    }

    // Spin-up is motor driven: the belt limits the acceleration, then the speed
    // settles. Spin-down is coasting and friction, so it is a longer exponential.
    void ramp(double& hz, double target, double max_accel, double tau_up,
              double tau_down) const noexcept {
        const double diff = target - hz;
        const double rate = diff > 0.0 ? std::min(max_accel, diff / tau_up) : diff / tau_down;
        hz += rate * dt_;
        if (target == 0.0 && hz < 0.02) hz = 0.0;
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
        double horn_drv = v21_rolloff.process(v21_throat.process(treble_volts));
        horn_drv = smooth_tanh(horn_drv * 0.72) * 1.38;

        double drum_drv = woofer_cone_lp.process(
            woofer_body.process(woofer_port.process(woofer_hp.process(bass_volts))));
        drum_drv = smooth_tanh(drum_drv * 0.68) * 1.46;

        const double rise_scale = 0.5 + std::clamp(rise_time, 0.0, 1.0) * 1.5;
        const double fall_scale = 0.5 + std::clamp(fall_time, 0.0, 1.0) * 1.5;
        ramp(horn_hz, horn_target_hz(speed), 9.0 / rise_scale, 0.22 * rise_scale, 0.55 * fall_scale);
        ramp(drum_hz, drum_target_hz(speed), 1.6 / rise_scale, 1.00 * rise_scale, 1.70 * fall_scale);

        flutter_phase += 0.37 * dt_;
        if (flutter_phase >= 1.0) flutter_phase -= 1.0;
        const double flutter = 1.0 + 0.003 * std::sin(kTwoPi * flutter_phase);

        // A stock 122 has no brake: a stopped rotor rests wherever it lands.
        horn_angle += horn_hz * flutter * dt_;
        if (horn_angle >= 1.0) horn_angle -= 1.0;
        // The drum turns against the horn.
        drum_angle -= drum_hz * (2.0 - flutter) * dt_;
        if (drum_angle < 0.0) drum_angle += 1.0;

        const double horn_lo = horn_band_split.process(horn_drv, split_alpha_);
        const double horn_hi = horn_drv - horn_lo;

        horn_delay_lo.push(horn_lo);
        horn_delay_hi.push(horn_hi);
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
        const double del_dl = dist_dl * inv_c_fs_;
        const double del_dr = dist_dr * inv_c_fs_;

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

        const double fwd_hl = 0.5 + 0.5 * cos_hl;
        const double fwd_hr = 0.5 + 0.5 * cos_hr;
        const double rear_hl = 0.5 - 0.5 * cos_hl;
        const double rear_hr = 0.5 - 0.5 * cos_hr;

        const double dir_lo_l = (0.68 + 0.32 * cos_hl) * louver_l;
        const double dir_lo_r = (0.68 + 0.32 * cos_hr) * louver_r;
        const double dir_hi_l = (0.20 + 0.80 * fwd_hl * fwd_hl + 0.11 * rear_hl * rear_hl) * louver_l;
        const double dir_hi_r = (0.20 + 0.80 * fwd_hr * fwd_hr + 0.11 * rear_hr * rear_hr) * louver_r;

        const double direct_hl = (horn_delay_lo.read(del_hl) * dir_lo_l
                                + horn_delay_hi.read(del_hl) * dir_hi_l) * att_hl;
        const double direct_hr = (horn_delay_lo.read(del_hr) * dir_lo_r
                                + horn_delay_hi.read(del_hr) * dir_hi_r) * att_hr;

        const double baffle_c_l = std::clamp(0.24 + 0.72 * fwd_hl, 0.14, 0.96);
        const double baffle_c_r = std::clamp(0.24 + 0.72 * fwd_hr, 0.14, 0.96);
        const double hl_dir = horn_baffle_l.process(direct_hl, baffle_c_l);
        const double hr_dir = horn_baffle_r.process(direct_hr, baffle_c_r);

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
        const double cab_l = cab_refl_l.process(walls(dist_m * sin_mh, dist_m * cos_mh), wood_alpha_);
        const double cab_r = cab_refl_r.process(walls(-dist_m * sin_mh, dist_m * cos_mh), wood_alpha_);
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

        const double h_gain = std::clamp(horn_drum_balance * 2.0, 0.0, 1.6);
        const double d_gain = std::clamp((1.0 - horn_drum_balance) * 2.0, 0.0, 1.6);
        const double mix_l = hl * h_gain + (dl + drum_floor) * d_gain;
        const double mix_r = hr * h_gain + (dr + drum_floor) * d_gain;
        const double prox = proximity_gain(dist_m);
        // The added reflections carry energy; trim so the default placement
        // keeps the level the presets were matched at.
        constexpr double kReflectionTrim = 0.776;
        out_l = kReflectionTrim * (mix_l + prox * prox_l.process(mix_l, prox_alpha_));
        out_r = kReflectionTrim * (mix_r + prox * prox_r.process(mix_r, prox_alpha_));
    }
};

} // namespace hammond::dsp
