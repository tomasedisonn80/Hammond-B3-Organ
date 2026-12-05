#include "hammond/ProductionEngine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

namespace hammond {
namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kTwoPi = 2.0 * kPi;

// Simple deterministic PRNG for subtle keyclick micro-jitter (allocation-free).
struct FastRng {
    std::uint32_t state{0x6D2B79F5U};
    [[nodiscard]] double next_bipolar() noexcept {
        std::uint32_t x = state;
        x ^= x << 13U;
        x ^= x >> 17U;
        x ^= x << 5U;
        state = x;
        return (static_cast<double>(x) * (2.0 / 4294967295.0)) - 1.0;
    }
};

struct Biquad {
    double b0{1.0}, b1{0.0}, b2{0.0}, a1{0.0}, a2{0.0};
    double z1{0.0}, z2{0.0};

    void reset() noexcept { z1 = 0.0; z2 = 0.0; }

    void set_lowpass(double fs, double fc, double q) noexcept {
        const double clamped = std::clamp(fc, 20.0, fs * 0.45);
        const double w0 = kTwoPi * clamped / fs;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = ((1.0 - cw) * 0.5) / a0;
        b1 = (1.0 - cw) / a0;
        b2 = b0;
        a1 = (-2.0 * cw) / a0;
        a2 = (1.0 - alpha) / a0;
    }

    void set_bandpass(double fs, double fc, double q) noexcept {
        const double clamped = std::clamp(fc, 20.0, fs * 0.45);
        const double w0 = kTwoPi * clamped / fs;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = alpha / a0;
        b1 = 0.0;
        b2 = -alpha / a0;
        a1 = (-2.0 * cw) / a0;
        a2 = (1.0 - alpha) / a0;
    }

    void set_highpass(double fs, double fc, double q) noexcept {
        const double clamped = std::clamp(fc, 10.0, fs * 0.45);
        const double w0 = kTwoPi * clamped / fs;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = ((1.0 + cw) * 0.5) / a0;
        b1 = -(1.0 + cw) / a0;
        b2 = b0;
        a1 = (-2.0 * cw) / a0;
        a2 = (1.0 - alpha) / a0;
    }

    void set_low_shelf(double fs, double fc, double gain_db) noexcept {
        const double A = std::pow(10.0, gain_db / 40.0);
        const double w0 = kTwoPi * std::clamp(fc, 20.0, fs * 0.45) / fs;
        const double cw = std::cos(w0);
        const double sw = std::sin(w0);
        const double alpha = sw * 0.5 * std::sqrt(2.0);
        const double two_sqrt_a_alpha = 2.0 * std::sqrt(A) * alpha;
        const double a0 = (A + 1.0) + (A - 1.0) * cw + two_sqrt_a_alpha;
        b0 = (A * ((A + 1.0) - (A - 1.0) * cw + two_sqrt_a_alpha)) / a0;
        b1 = (2.0 * A * ((A - 1.0) - (A + 1.0) * cw)) / a0;
        b2 = (A * ((A + 1.0) - (A - 1.0) * cw - two_sqrt_a_alpha)) / a0;
        a1 = (-2.0 * ((A - 1.0) + (A + 1.0) * cw)) / a0;
        a2 = ((A + 1.0) + (A - 1.0) * cw - two_sqrt_a_alpha) / a0;
    }

    void set_high_shelf(double fs, double fc, double gain_db) noexcept {
        const double A = std::pow(10.0, gain_db / 40.0);
        const double w0 = kTwoPi * std::clamp(fc, 20.0, fs * 0.45) / fs;
        const double cw = std::cos(w0);
        const double sw = std::sin(w0);
        const double alpha = sw * 0.5 * std::sqrt(2.0);
        const double two_sqrt_a_alpha = 2.0 * std::sqrt(A) * alpha;
        const double a0 = (A + 1.0) - (A - 1.0) * cw + two_sqrt_a_alpha;
        b0 = (A * ((A + 1.0) + (A - 1.0) * cw + two_sqrt_a_alpha)) / a0;
        b1 = (-2.0 * A * ((A - 1.0) + (A + 1.0) * cw)) / a0;
        b2 = (A * ((A + 1.0) + (A - 1.0) * cw - two_sqrt_a_alpha)) / a0;
        a1 = (2.0 * ((A - 1.0) - (A + 1.0) * cw)) / a0;
        a2 = ((A + 1.0) - (A - 1.0) * cw - two_sqrt_a_alpha) / a0;
    }

    void set_peaking(double fs, double fc, double q, double gain_db) noexcept {
        const double A = std::pow(10.0, gain_db / 40.0);
        const double w0 = kTwoPi * std::clamp(fc, 20.0, fs * 0.45) / fs;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha / A;
        b0 = (1.0 + alpha * A) / a0;
        b1 = (-2.0 * cw) / a0;
        b2 = (1.0 - alpha * A) / a0;
        a1 = (-2.0 * cw) / a0;
        a2 = (1.0 - alpha / A) / a0;
    }

    [[nodiscard]] double process(double x) noexcept {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

// Fixed-capacity fractional delay line with cubic Hermite interpolation (Doppler-safe).
template <std::size_t CapacityPow2>
struct FractionalDelay {
    static_assert((CapacityPow2 & (CapacityPow2 - 1)) == 0, "Capacity must be power of 2");
    static constexpr std::size_t kMask = CapacityPow2 - 1;

    std::array<double, CapacityPow2> buffer{};
    std::size_t write_pos{0};

    void reset() noexcept {
        buffer.fill(0.0);
        write_pos = 0;
    }

    void push(double x) noexcept {
        buffer[write_pos] = x;
        write_pos = (write_pos + 1) & kMask;
    }

    [[nodiscard]] double read(double delay_samples) const noexcept {
        const double clamped = std::clamp(delay_samples, 1.0, static_cast<double>(CapacityPow2 - 4));
        const auto int_delay = static_cast<std::size_t>(clamped);
        const double frac = clamped - static_cast<double>(int_delay);
        const std::size_t idx0 = (write_pos - 1 - int_delay) & kMask;
        const std::size_t idxm1 = (idx0 + 1) & kMask;
        const std::size_t idx1 = (idx0 - 1) & kMask;
        const std::size_t idx2 = (idx0 - 2) & kMask;
        const double ym1 = buffer[idxm1];
        const double y0 = buffer[idx0];
        const double y1 = buffer[idx1];
        const double y2 = buffer[idx2];
        const double c0 = y0;
        const double c1 = 0.5 * (y1 - ym1);
        const double c2 = ym1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
        const double c3 = 0.5 * (y2 - ym1) + 1.5 * (y0 - y1);
        return ((c3 * frac + c2) * frac + c1) * frac + c0;
    }
};

[[nodiscard]] inline double fast_tanh(double x) noexcept {
    if (x > 3.0) return 1.0;
    if (x < -3.0) return -1.0;
    const double x2 = x * x;
    return x * (27.0 + x2) / (27.0 + 9.0 * x2);
}

// Asymmetric 12AU7/12BH7 triode waveshaper for AO-28 preamp.
[[nodiscard]] inline double ao28_triode(double x, double drive) noexcept {
    const double pre = 1.0 + drive * 5.5;
    const double v = x * pre;
    // Asymmetric grid conduction / plate saturation produces rich 2nd + 3rd harmonics.
    const double bias = 0.08 * drive;
    const double s = fast_tanh(v + bias) - fast_tanh(bias);
    const double makeup = 1.0 / (1.0 + drive * 1.4);
    return s * makeup;
}

// Push-pull 6550 power tube saturation for Leslie 122 / 147.
[[nodiscard]] inline double leslie_6550(double x, double drive, bool is_147) noexcept {
    const double pre = (is_147 ? 1.35 : 1.0) * (1.0 + drive * 4.8);
    const double v = x * pre;
    // Symmetric push-pull odd-harmonic warmth with gentle crossover bias.
    const double y = v / std::sqrt(1.0 + v * v * 0.85);
    const double makeup = 1.0 / (1.0 + drive * 1.15);
    return y * makeup;
}

// 1-pole lowpass helper for smooth parameter/envelope/baffle filtering.
struct OnePole {
    double y{0.0};
    void reset() noexcept { y = 0.0; }
    [[nodiscard]] double process(double x, double alpha) noexcept {
        y += alpha * (x - y);
        return y;
    }
};

} // namespace

struct ProductionEngine::DspStorage {
    // Per-block scratch (zero heap allocation in callback).
    std::array<float, kHardMaxBlockFrames> mono_scratch{};
    std::array<double, kHardMaxBlockFrames> upper_scratch{};
    std::array<double, kHardMaxBlockFrames> lower_scratch{};
    std::array<double, kHardMaxBlockFrames> pedal_scratch{};
    std::array<double, kHardMaxBlockFrames> keyclick_scratch{};
    std::array<double, kHardMaxBlockFrames> load_scratch{};

    // Verified M4 ScannerRotor & M6 Leslie Crossover modules + fast 9-section LC allpass scanner line.
    ScannerRotor scanner_rotor{};
    LeslieCrossover leslie_crossover{};
    std::array<double, 9> scanner_ap_z{};
    double scanner_ap_coeff{0.5};

    // M3 Keyclick & Tonewheel Character filters.
    FastRng rng{};
    Biquad keyclick_bp1{};
    Biquad keyclick_bp2{};
    Biquad tonewheel_lp{};
    double hum_phase{0.0};
    double smooth_load{0.0};
    double pedal_env{0.0};
    double pedal_hold_sample{0.0};

    // M5 AO-28 Swell contour, oversampling anti-alias filters & DC block.
    Biquad swell_low_shelf{};
    Biquad swell_high_shelf{};
    Biquad ao28_dc_block{};
    OnePole ao28_os_lp{};
    double ao28_prev_in{0.0};

    // Pre-Leslie Hammond 3-Spring Reverb (fixed-size buffers for up to 192 kHz).
    static constexpr std::size_t kSpringAllpassCap = 2048;
    static constexpr std::size_t kSpringDelayCap = 16384;
    std::array<std::array<double, kSpringAllpassCap>, 4> sp_ap_buf{};
    std::array<std::size_t, 4> sp_ap_pos{};
    std::array<std::array<double, kSpringDelayCap>, 3> sp_dl_buf{};
    std::array<std::size_t, 3> sp_dl_pos{};
    std::array<double, 3> sp_dl_lp{};
    Biquad spring_mid_voicing{};

    // M6 Leslie 6550 oversampling filter + 147 presence shelf.
    OnePole leslie_os_lp{};
    double leslie_prev_in{0.0};
    Biquad leslie_147_presence{};
    Biquad leslie_dc_block{};

    // M7 Dual-Rotor Stereo Acoustics (Horn & Drum).
    double horn_angle{0.0};
    double drum_angle{0.25};
    double horn_hz{0.80};
    double drum_hz{0.67};
    FractionalDelay<2048> horn_delay_l{};
    FractionalDelay<2048> horn_delay_r{};
    FractionalDelay<2048> drum_delay_l{};
    FractionalDelay<2048> drum_delay_r{};
    OnePole horn_baffle_l{};
    OnePole horn_baffle_r{};
    OnePole drum_baffle_l{};
    OnePole drum_baffle_r{};
    Biquad cabinet_body_res{};

    // Post-Leslie Studio Room 4-channel Hadamard FDN.
    static constexpr std::size_t kRoomDelayCap = 32768;
    std::array<std::array<double, kRoomDelayCap>, 4> room_buf{};
    std::array<std::size_t, 4> room_pos{};
    std::array<double, 4> room_lp{};

    // 3-Band Stereo Mastering EQ.
    std::array<Biquad, 2> eq_low{};
    std::array<Biquad, 2> eq_mid{};
    std::array<Biquad, 2> eq_high{};

    // Transparent Stereo Peak Limiter.
    double limiter_gain{1.0};

    // Cached values for lazy coefficient rebuilds.
    TonewheelModel cached_tw_model{TonewheelModel::Vintage1958};
    double cached_eq_low{0.0};
    double cached_eq_mid{0.0};
    double cached_eq_high{0.0};
    bool coeffs_initialized{false};
};

ProductionEngine::ProductionEngine() : dsp_(std::make_unique<DspStorage>()) {}
ProductionEngine::~ProductionEngine() = default;

Status ProductionEngine::prepare(const RuntimeProfile& profile,
                                 const ProcessSpec& spec) noexcept {
    if (!dsp_) return Status::InvalidSpec;
    const Status eng_status = engine_.prepare(profile, spec);
    if (eng_status != Status::Ok) return eng_status;

    const Status scan_rotor_status = dsp_->scanner_rotor.prepare(spec.sample_rate);
    if (scan_rotor_status != Status::Ok) return scan_rotor_status;

    const Status xo_status = dsp_->leslie_crossover.prepare(spec.sample_rate);
    if (xo_status != Status::Ok) return xo_status;

    sample_rate_ = spec.sample_rate;
    max_block_frames_ = spec.max_block_frames;
    prepared_ = true;
    reset_dsp_state();
    update_filter_coefficients();
    return Status::Ok;
}

Status ProductionEngine::prepare_post_chain(double sample_rate,
                                            std::uint32_t max_block_frames) noexcept {
    if (!dsp_ || !is_supported_sample_rate(sample_rate) ||
        max_block_frames == 0 || max_block_frames > kHardMaxBlockFrames) {
        return Status::InvalidSpec;
    }
    const Status scan_rotor_status = dsp_->scanner_rotor.prepare(sample_rate);
    if (scan_rotor_status != Status::Ok) return scan_rotor_status;

    const Status xo_status = dsp_->leslie_crossover.prepare(sample_rate);
    if (xo_status != Status::Ok) return xo_status;

    sample_rate_ = sample_rate;
    max_block_frames_ = max_block_frames;
    prepared_ = true;
    reset_dsp_state();
    update_filter_coefficients();
    return Status::Ok;
}

Status ProductionEngine::reconfigure_sample_rate(double sample_rate) noexcept {
    if (!prepared_ || !dsp_) return Status::NotPrepared;
    if (sample_rate == sample_rate_) return Status::Ok;

    const Status eng_status = engine_.reconfigure_sample_rate(sample_rate);
    if (eng_status != Status::Ok) return eng_status;

    const Status sr_status = dsp_->scanner_rotor.reconfigure_sample_rate(sample_rate);
    if (sr_status != Status::Ok) return sr_status;

    const Status xo_status = dsp_->leslie_crossover.reconfigure_sample_rate(sample_rate);
    if (xo_status != Status::Ok) return xo_status;

    sample_rate_ = sample_rate;
    dsp_->coeffs_initialized = false;
    update_filter_coefficients();
    return Status::Ok;
}

void ProductionEngine::reset_dsp_state() noexcept {
    if (!dsp_) return;
    dsp_->scanner_ap_z.fill(0.0);
    dsp_->keyclick_bp1.reset();
    dsp_->keyclick_bp2.reset();
    dsp_->tonewheel_lp.reset();
    dsp_->hum_phase = 0.0;
    dsp_->smooth_load = 0.0;
    dsp_->pedal_env = 0.0;
    dsp_->pedal_hold_sample = 0.0;
    dsp_->swell_low_shelf.reset();
    dsp_->swell_high_shelf.reset();
    dsp_->ao28_dc_block.reset();
    dsp_->ao28_os_lp.reset();
    dsp_->ao28_prev_in = 0.0;
    for (auto& b : dsp_->sp_ap_buf) b.fill(0.0);
    dsp_->sp_ap_pos.fill(0);
    for (auto& b : dsp_->sp_dl_buf) b.fill(0.0);
    dsp_->sp_dl_pos.fill(0);
    dsp_->sp_dl_lp.fill(0.0);
    dsp_->spring_mid_voicing.reset();
    dsp_->leslie_os_lp.reset();
    dsp_->leslie_prev_in = 0.0;
    dsp_->leslie_147_presence.reset();
    dsp_->leslie_dc_block.reset();
    dsp_->horn_angle = 0.0;
    dsp_->drum_angle = 0.25;
    dsp_->horn_hz = 0.80;
    dsp_->drum_hz = 0.67;
    dsp_->horn_delay_l.reset();
    dsp_->horn_delay_r.reset();
    dsp_->drum_delay_l.reset();
    dsp_->drum_delay_r.reset();
    dsp_->horn_baffle_l.reset();
    dsp_->horn_baffle_r.reset();
    dsp_->drum_baffle_l.reset();
    dsp_->drum_baffle_r.reset();
    dsp_->cabinet_body_res.reset();
    for (auto& b : dsp_->room_buf) b.fill(0.0);
    dsp_->room_pos.fill(0);
    dsp_->room_lp.fill(0.0);
    for (auto& eq : dsp_->eq_low) eq.reset();
    for (auto& eq : dsp_->eq_mid) eq.reset();
    for (auto& eq : dsp_->eq_high) eq.reset();
    dsp_->limiter_gain = 1.0;
    dsp_->coeffs_initialized = false;
    telemetry_ = {};
}

void ProductionEngine::update_filter_coefficients() noexcept {
    if (!prepared_ || !dsp_ || sample_rate_ <= 0.0) return;
    const double fs = sample_rate_;
    if (!dsp_->coeffs_initialized) {
        // 9-section Hammond B-3 LC delay line (~1.2 ms total group delay -> ~1200 Hz per-section phase corner).
        const double t_scan = std::tan(kPi * 1250.0 / fs);
        dsp_->scanner_ap_coeff = (t_scan - 1.0) / (t_scan + 1.0);
        dsp_->keyclick_bp1.set_bandpass(fs, 2400.0, 1.4);
        dsp_->keyclick_bp2.set_bandpass(fs, 4800.0, 1.8);
        dsp_->ao28_dc_block.set_highpass(fs, 22.0, 0.707);
        dsp_->leslie_dc_block.set_highpass(fs, 28.0, 0.707);
        dsp_->spring_mid_voicing.set_bandpass(fs, 1650.0, 0.65);
        dsp_->leslie_147_presence.set_peaking(fs, 2600.0, 0.9, 3.2);
        dsp_->cabinet_body_res.set_peaking(fs, 220.0, 1.4, 2.5);
        dsp_->swell_low_shelf.set_low_shelf(fs, 220.0, 5.5);
        dsp_->swell_high_shelf.set_high_shelf(fs, 3200.0, 3.0);
    }
    if (!dsp_->coeffs_initialized || dsp_->cached_tw_model != extended_.tonewheel_model) {
        const double fc = extended_.tonewheel_model == TonewheelModel::RecappedClean ? 8500.0
                        : extended_.tonewheel_model == TonewheelModel::AgedGritty ? 4800.0
                        : 5900.0;
        dsp_->tonewheel_lp.set_lowpass(fs, fc, 0.707);
        dsp_->cached_tw_model = extended_.tonewheel_model;
    }
    if (!dsp_->coeffs_initialized ||
        dsp_->cached_eq_low != extended_.eq_low_db ||
        dsp_->cached_eq_mid != extended_.eq_mid_db ||
        dsp_->cached_eq_high != extended_.eq_high_db) {
        for (std::size_t ch = 0; ch < 2; ++ch) {
            dsp_->eq_low[ch].set_low_shelf(fs, 120.0, extended_.eq_low_db);
            dsp_->eq_mid[ch].set_peaking(fs, 1000.0, 0.8, extended_.eq_mid_db);
            dsp_->eq_high[ch].set_high_shelf(fs, 4500.0, extended_.eq_high_db);
        }
        dsp_->cached_eq_low = extended_.eq_low_db;
        dsp_->cached_eq_mid = extended_.eq_mid_db;
        dsp_->cached_eq_high = extended_.eq_high_db;
    }
    dsp_->coeffs_initialized = true;
}

bool ProductionEngine::set_extended_settings(const ExtendedSettings& settings) noexcept {
    if (!is_valid_extended_settings(settings)) return false;
    extended_ = settings;
    if (prepared_) {
        update_filter_coefficients();
    }
    return true;
}

bool ProductionEngine::restore_production_controls(const ProductionControls& controls) noexcept {
    if (!is_valid_production_controls(controls)) return false;
    if (prepared_ && !engine_.restore_controls(controls.console)) return false;
    extended_ = controls.extended;
    if (prepared_) {
        update_filter_coefficients();
    }
    return true;
}

ProductionControls ProductionEngine::production_controls() const noexcept {
    return {engine_.controls_snapshot(), extended_};
}

bool ProductionEngine::restore_controls(const ControlSnapshot& snapshot) noexcept {
    return engine_.restore_controls(snapshot);
}

ControlSnapshot ProductionEngine::controls_snapshot() const noexcept {
    return engine_.controls_snapshot();
}

ProcessResult ProductionEngine::process_stereo(
    std::uint32_t frames,
    std::span<float> left_output,
    std::span<float> right_output,
    std::span<const Event> events) noexcept {
    if (!prepared_ || !dsp_) return {Status::NotPrepared, 0};
    if (frames > max_block_frames_) return {Status::BlockTooLarge, 0};
    if ((!left_output.empty() && left_output.size() < frames) ||
        (!right_output.empty() && right_output.size() < frames)) {
        return {Status::InvalidBuffer, 0};
    }

    // Exact legacy nominal dry-bypass path.
    if (extended_.dry_bypass_mode) {
        const auto mono = std::span<float>(dsp_->mono_scratch.data(), frames);
        const ProcessResult res = engine_.process(frames, mono, events);
        if (res.status != Status::Ok) return res;
        float peak = 0.0F;
        for (std::uint32_t i = 0; i < frames; ++i) {
            const float s = mono[i];
            if (!left_output.empty()) left_output[i] = s;
            if (!right_output.empty()) right_output[i] = s;
            peak = std::max(peak, std::fabs(s));
        }
        telemetry_.peak_left = peak;
        telemetry_.peak_right = peak;
        telemetry_.leslie_active = false;
        return res;
    }

    const auto upper = std::span<double>(dsp_->upper_scratch.data(), frames);
    const auto lower = std::span<double>(dsp_->lower_scratch.data(), frames);
    const auto pedal = std::span<double>(dsp_->pedal_scratch.data(), frames);
    const auto keyclick = std::span<double>(dsp_->keyclick_scratch.data(), frames);
    const auto busbar_load = std::span<double>(dsp_->load_scratch.data(), frames);

    const ProcessResult split_res = engine_.process_split(
        frames, upper, lower, pedal, keyclick, busbar_load, events);
    if (split_res.status != Status::Ok) return split_res;
    if (frames == 0) return split_res;

    const double fs = sample_rate_;
    const double dt = 1.0 / fs;
    const double expr = engine_.expression();
    const int os_factor = extended_.oversampling == OversamplingFactor::X4 ? 4
                        : extended_.oversampling == OversamplingFactor::X2 ? 2 : 1;

    // Precompute sample-rate-scaled constants outside the inner loop.
    const double load_alpha = 1.0 - std::exp(-dt / 0.008);
    const double pedal_release = 0.02 + extended_.pedal_sustain * 0.65;
    const double pedal_rel_coeff = std::exp(-dt / pedal_release);
    const double hum_inc = 60.0 * dt;
    const double hum_gain = (extended_.tonewheel_model == TonewheelModel::AgedGritty ? 0.0045
                           : extended_.tonewheel_model == TonewheelModel::RecappedClean ? 0.0008
                           : 0.0020) * extended_.leakage_level;

    // Spring reverb scaled delay lengths.
    const double rate_scale = fs / 48000.0;
    const std::array<std::size_t, 4> sp_ap_len{
        std::clamp(static_cast<std::size_t>(142.0 * rate_scale), std::size_t{8}, DspStorage::kSpringAllpassCap - 2),
        std::clamp(static_cast<std::size_t>(211.0 * rate_scale), std::size_t{8}, DspStorage::kSpringAllpassCap - 2),
        std::clamp(static_cast<std::size_t>(337.0 * rate_scale), std::size_t{8}, DspStorage::kSpringAllpassCap - 2),
        std::clamp(static_cast<std::size_t>(487.0 * rate_scale), std::size_t{8}, DspStorage::kSpringAllpassCap - 2),
    };
    const std::array<std::size_t, 3> sp_dl_len{
        std::clamp(static_cast<std::size_t>(1783.0 * rate_scale), std::size_t{32}, DspStorage::kSpringDelayCap - 2),
        std::clamp(static_cast<std::size_t>(2351.0 * rate_scale), std::size_t{32}, DspStorage::kSpringDelayCap - 2),
        std::clamp(static_cast<std::size_t>(2969.0 * rate_scale), std::size_t{32}, DspStorage::kSpringDelayCap - 2),
    };
    const double sp_fb = 0.35 + extended_.spring_reverb_decay * 0.48;

    // Leslie target speeds & inertia rates.
    const double horn_target_hz = extended_.leslie_speed == LeslieSpeed::Fast ? 6.67
                                : extended_.leslie_speed == LeslieSpeed::Slow ? 0.80 : 0.0;
    const double drum_target_hz = extended_.leslie_speed == LeslieSpeed::Fast ? 5.70
                                : extended_.leslie_speed == LeslieSpeed::Slow ? 0.67 : 0.0;
    const double rise_scale = 0.5 + extended_.leslie_rise_time * 1.5;
    const double fall_scale = 0.5 + extended_.leslie_fall_time * 1.5;
    const double horn_tau = (horn_target_hz >= dsp_->horn_hz ? 0.85 * rise_scale : 1.15 * fall_scale);
    const double drum_tau = (drum_target_hz >= dsp_->drum_hz ? 5.20 * rise_scale : 6.00 * fall_scale);
    const double horn_speed_alpha = 1.0 - std::exp(-dt / std::max(0.05, horn_tau));
    const double drum_speed_alpha = 1.0 - std::exp(-dt / std::max(0.05, drum_tau));

    // Leslie mic geometry (distance 0.3..1.5m, stereo mic angle 0..pi).
    const double mic_dist_m = 0.30 + extended_.leslie_mic_distance * 1.20;
    const double mic_half_angle = 0.5 * extended_.leslie_mic_spread * kPi;
    const double cos_mic = std::cos(mic_half_angle);
    const double sin_mic = std::sin(mic_half_angle);
    const double base_delay_samples = (mic_dist_m / 343.0) * fs;
    const double horn_radius_samples = (0.19 / 343.0) * fs;
    const double drum_radius_samples = (0.16 / 343.0) * fs;
    const double horn_gain = std::clamp(extended_.leslie_horn_drum_balance * 2.0, 0.0, 1.6);
    const double drum_gain = std::clamp((1.0 - extended_.leslie_horn_drum_balance) * 2.0, 0.0, 1.6);

    // Room FDN lengths.
    const double room_size_scale = (0.65 + extended_.room_reverb_size * 0.85) * rate_scale;
    const std::array<std::size_t, 4> room_len{
        std::clamp(static_cast<std::size_t>(1481.0 * room_size_scale), std::size_t{64}, DspStorage::kRoomDelayCap - 2),
        std::clamp(static_cast<std::size_t>(2131.0 * room_size_scale), std::size_t{64}, DspStorage::kRoomDelayCap - 2),
        std::clamp(static_cast<std::size_t>(2819.0 * room_size_scale), std::size_t{64}, DspStorage::kRoomDelayCap - 2),
        std::clamp(static_cast<std::size_t>(3527.0 * room_size_scale), std::size_t{64}, DspStorage::kRoomDelayCap - 2),
    };
    const double room_fb = 0.42 + extended_.room_reverb_size * 0.44;

    const double out_gain = std::pow(10.0, extended_.output_gain_db / 20.0);
    const double lim_att = 1.0 - std::exp(-dt / 0.00025);
    const double lim_rel = 1.0 - std::exp(-dt / 0.060);

    ScannerReturnMode scan_ret = ScannerReturnMode::Chorus;
    (void)scanner_mode_return(extended_.scanner_mode, scan_ret);
    const bool scanner_is_chorus = (scan_ret == ScannerReturnMode::Chorus);
    const bool any_vibrato = extended_.vibrato_upper || extended_.vibrato_lower;
    const bool is_147 = (extended_.leslie_model == LeslieModel::Model147);
    const double ap_a = dsp_->scanner_ap_coeff;

    float peak_l = 0.0F;
    float peak_r = 0.0F;

    for (std::uint32_t i = 0; i < frames; ++i) {
        // 1. M3 Console: Keyclick, Tap-Loading, Leakage/Hum, Pedal Sustain.
        double u = upper[i];
        double l = lower[i];
        double p = pedal[i];

        if (extended_.pedal_sustain > 0.001) {
            const double abs_p = std::fabs(p);
            if (abs_p > dsp_->pedal_env) {
                dsp_->pedal_env = abs_p;
                dsp_->pedal_hold_sample = p;
            } else {
                dsp_->pedal_env *= pedal_rel_coeff;
                p = p + dsp_->pedal_hold_sample * dsp_->pedal_env * 0.55;
            }
        }

        // 9-contact keyclick excitation shaped through dual busbar contact resonances.
        double click = 0.0;
        if (extended_.keyclick_level > 0.001) {
            const double trig = keyclick[i];
            const double burst = trig > 0.0
                ? std::min(trig, 6.0) * (0.65 + 0.35 * dsp_->rng.next_bipolar())
                : 0.0;
            const double c1 = dsp_->keyclick_bp1.process(burst);
            const double c2 = dsp_->keyclick_bp2.process(burst);
            const double age_boost = extended_.tonewheel_model == TonewheelModel::AgedGritty ? 1.25 : 1.0;
            click = (c1 * 0.65 + c2 * 0.35) * extended_.keyclick_level * 0.22 * age_boost;
        }

        // Transformer tap-loading (busbar rob).
        dsp_->smooth_load += load_alpha * (busbar_load[i] - dsp_->smooth_load);
        const double load_comp = 1.0 / (1.0 + 0.075 * extended_.tap_loading * dsp_->smooth_load);
        u = (u + click) * load_comp;
        l = l * load_comp;

        // Subtle generator hum & tonewheel character filter.
        dsp_->hum_phase += hum_inc;
        if (dsp_->hum_phase >= 1.0) dsp_->hum_phase -= 1.0;
        const double hum = hum_gain * (std::sin(kTwoPi * dsp_->hum_phase) +
                                       0.35 * std::sin(2.0 * kTwoPi * dsp_->hum_phase));

        // 2. M4 Scanner Vibrato/Chorus (per-manual routing; pedals always bypass).
        double organ_mono = 0.0;
        if (any_vibrato) {
            const double scan_in = std::clamp(
                (extended_.vibrato_upper ? u : 0.0) + (extended_.vibrato_lower ? l : 0.0),
                -10.0, 10.0);
            // 9-section LC allpass delay line populating all 19 scanner taps.
            std::array<double, kScannerTapCount> taps{};
            double stage = scan_in;
            taps[0] = stage;
            for (std::size_t s = 0; s < 9; ++s) {
                const double y = ap_a * stage + dsp_->scanner_ap_z[s];
                dsp_->scanner_ap_z[s] = stage - ap_a * y;
                taps[s * 2 + 1] = 0.5 * (stage + y);
                taps[s * 2 + 2] = y;
                stage = y;
            }
            ScannerRotorFrame rotor_frame{};
            if (dsp_->scanner_rotor.process_frame(taps, extended_.scanner_mode, rotor_frame) == Status::Ok) {
                const double wet = rotor_frame.output_volts;
                const double scanned = scanner_is_chorus ? (0.55 * scan_in + 0.65 * wet) : (1.05 * wet);
                const double dry_bypass = (!extended_.vibrato_upper ? u : 0.0) +
                                          (!extended_.vibrato_lower ? l : 0.0);
                organ_mono = scanned + dry_bypass + p;
            } else {
                organ_mono = u + l + p;
            }
        } else {
            organ_mono = u + l + p;
        }

        organ_mono = dsp_->tonewheel_lp.process(organ_mono + hum);

        // 3. M5 AO-28 Tube Preamp & Frequency-Dependent Swell Contour.
        if (extended_.ao28_swell_contour) {
            const double contour_amt = 1.0 - expr;
            const double contoured = dsp_->swell_high_shelf.process(
                dsp_->swell_low_shelf.process(organ_mono));
            const double shaped = organ_mono * (1.0 - 0.65 * contour_amt) +
                                  contoured * (0.65 * contour_amt);
            const double swell_gain = 0.04 + 0.96 * (expr * expr * 0.65 + expr * 0.35);
            organ_mono = shaped * swell_gain;
        } else {
            organ_mono *= expr;
        }

        if (extended_.ao28_enabled) {
            double out_s = 0.0;
            const double prev = dsp_->ao28_prev_in;
            for (int k = 1; k <= os_factor; ++k) {
                const double t = static_cast<double>(k) / static_cast<double>(os_factor);
                const double interp = prev + (organ_mono - prev) * t;
                const double shaped = ao28_triode(interp, extended_.ao28_drive);
                out_s = os_factor > 1 ? dsp_->ao28_os_lp.process(shaped, 0.55) : shaped;
            }
            dsp_->ao28_prev_in = organ_mono;
            organ_mono = dsp_->ao28_dc_block.process(out_s);
        }

        // 4. Hammond Spring Reverb (Pre-Leslie).
        if (extended_.spring_reverb_enabled && extended_.spring_reverb_mix > 0.001) {
            double ap = dsp_->spring_mid_voicing.process(organ_mono);
            for (std::size_t a = 0; a < 4; ++a) {
                const std::size_t len = sp_ap_len[a];
                const std::size_t pos = dsp_->sp_ap_pos[a];
                const double delayed = dsp_->sp_ap_buf[a][pos];
                const double g = 0.58;
                const double out_ap = -g * ap + delayed;
                dsp_->sp_ap_buf[a][pos] = ap + g * out_ap;
                dsp_->sp_ap_pos[a] = (pos + 1 < len) ? (pos + 1) : 0;
                ap = out_ap;
            }
            double tank_sum = 0.0;
            for (std::size_t t = 0; t < 3; ++t) {
                const std::size_t len = sp_dl_len[t];
                const std::size_t pos = dsp_->sp_dl_pos[t];
                const double d = dsp_->sp_dl_buf[t][pos];
                dsp_->sp_dl_lp[t] += 0.32 * (d - dsp_->sp_dl_lp[t]);
                dsp_->sp_dl_buf[t][pos] = ap + dsp_->sp_dl_lp[t] * sp_fb;
                dsp_->sp_dl_pos[t] = (pos + 1 < len) ? (pos + 1) : 0;
                tank_sum += dsp_->sp_dl_lp[t];
            }
            const double wet = tank_sum * 0.42;
            organ_mono = organ_mono * (1.0 - 0.35 * extended_.spring_reverb_mix) +
                         wet * extended_.spring_reverb_mix;
        }

        // 5 & 6. M6 Leslie 122/147 6550 Power Amp + 800 Hz Passive Crossover + M7 Dual-Rotor.
        double left_s = organ_mono;
        double right_s = organ_mono;
        if (extended_.leslie_enabled) {
            double amp_out = 0.0;
            const double prev = dsp_->leslie_prev_in;
            for (int k = 1; k <= os_factor; ++k) {
                const double t = static_cast<double>(k) / static_cast<double>(os_factor);
                const double interp = prev + (organ_mono - prev) * t;
                const double shaped = leslie_6550(interp, extended_.leslie_amp_drive, is_147);
                amp_out = os_factor > 1 ? dsp_->leslie_os_lp.process(shaped, 0.55) : shaped;
            }
            dsp_->leslie_prev_in = organ_mono;
            amp_out = dsp_->leslie_dc_block.process(amp_out);
            if (is_147) {
                amp_out = dsp_->leslie_147_presence.process(amp_out);
            }

            // Verified M6 800 Hz passive crossover.
            LeslieCrossoverFrame xo_frame{};
            double horn_in = amp_out * 0.5;
            double drum_in = amp_out * 0.5;
            if (dsp_->leslie_crossover.process_frame(std::clamp(amp_out, -32.0, 32.0), xo_frame) == Status::Ok) {
                horn_in = xo_frame.treble_volts;
                drum_in = xo_frame.bass_volts;
            }
            drum_in = dsp_->cabinet_body_res.process(drum_in);

            // M7 Independent Horn & Drum rotational inertia.
            dsp_->horn_hz += horn_speed_alpha * (horn_target_hz - dsp_->horn_hz);
            dsp_->drum_hz += drum_speed_alpha * (drum_target_hz - dsp_->drum_hz);
            dsp_->horn_angle += dsp_->horn_hz * dt;
            if (dsp_->horn_angle >= 1.0) dsp_->horn_angle -= 1.0;
            dsp_->drum_angle += dsp_->drum_hz * dt;
            if (dsp_->drum_angle >= 1.0) dsp_->drum_angle -= 1.0;

            const double ha = dsp_->horn_angle * kTwoPi;
            const double da = dsp_->drum_angle * kTwoPi;
            const double cos_ha = std::cos(ha);
            const double sin_ha = std::sin(ha);
            const double cos_da = std::cos(da);
            const double sin_da = std::sin(da);

            // Push into Doppler fractional delay lines.
            dsp_->horn_delay_l.push(horn_in);
            dsp_->horn_delay_r.push(horn_in);
            dsp_->drum_delay_l.push(drum_in);
            dsp_->drum_delay_r.push(drum_in);

            const double cos_hl = cos_ha * cos_mic + sin_ha * sin_mic;
            const double cos_hr = cos_ha * cos_mic - sin_ha * sin_mic;
            const double cos_dl = cos_da * cos_mic + sin_da * sin_mic;
            const double cos_dr = cos_da * cos_mic - sin_da * sin_mic;

            const double h_del_l = base_delay_samples - horn_radius_samples * cos_hl;
            const double h_del_r = base_delay_samples - horn_radius_samples * cos_hr;
            const double d_del_l = base_delay_samples - drum_radius_samples * cos_dl;
            const double d_del_r = base_delay_samples - drum_radius_samples * cos_dr;

            // Directional polar pattern + acoustic baffle lowpass when pointing away.
            const double hl_raw = dsp_->horn_delay_l.read(h_del_l) * (0.62 + 0.38 * cos_hl);
            const double hr_raw = dsp_->horn_delay_r.read(h_del_r) * (0.62 + 0.38 * cos_hr);
            const double dl_raw = dsp_->drum_delay_l.read(d_del_l) * (0.76 + 0.24 * cos_dl);
            const double dr_raw = dsp_->drum_delay_r.read(d_del_r) * (0.76 + 0.24 * cos_dr);

            const double hl_alpha = std::clamp(0.28 + 0.62 * (0.5 + 0.5 * cos_hl), 0.15, 0.95);
            const double hr_alpha = std::clamp(0.28 + 0.62 * (0.5 + 0.5 * cos_hr), 0.15, 0.95);
            const double dl_alpha = std::clamp(0.35 + 0.45 * (0.5 + 0.5 * cos_dl), 0.20, 0.90);
            const double dr_alpha = std::clamp(0.35 + 0.45 * (0.5 + 0.5 * cos_dr), 0.20, 0.90);

            const double hl = dsp_->horn_baffle_l.process(hl_raw, hl_alpha);
            const double hr = dsp_->horn_baffle_r.process(hr_raw, hr_alpha);
            const double dl = dsp_->drum_baffle_l.process(dl_raw, dl_alpha);
            const double dr = dsp_->drum_baffle_r.process(dr_raw, dr_alpha);

            left_s = hl * horn_gain + dl * drum_gain;
            right_s = hr * horn_gain + dr * drum_gain;
        }

        // 7a. Post-Leslie Studio Room Ambience (4-ch Hadamard FDN).
        if (extended_.room_reverb_enabled && extended_.room_reverb_mix > 0.001) {
            std::array<double, 4> d{};
            for (std::size_t c = 0; c < 4; ++c) {
                const std::size_t pos = dsp_->room_pos[c];
                d[c] = dsp_->room_buf[c][pos];
                dsp_->room_lp[c] += 0.38 * (d[c] - dsp_->room_lp[c]);
                d[c] = dsp_->room_lp[c];
            }
            // Orthogonal 4x4 Hadamard mixing matrix (scaled by 0.5).
            const double h0 = 0.5 * (d[0] + d[1] + d[2] + d[3]);
            const double h1 = 0.5 * (d[0] - d[1] + d[2] - d[3]);
            const double h2 = 0.5 * (d[0] + d[1] - d[2] - d[3]);
            const double h3 = 0.5 * (d[0] - d[1] - d[2] + d[3]);
            const std::array<double, 4> in_fdn{
                h0 * room_fb + left_s * 0.5,
                h1 * room_fb + right_s * 0.5,
                h2 * room_fb + left_s * 0.35,
                h3 * room_fb + right_s * 0.35,
            };
            for (std::size_t c = 0; c < 4; ++c) {
                const std::size_t pos = dsp_->room_pos[c];
                dsp_->room_buf[c][pos] = in_fdn[c];
                dsp_->room_pos[c] = (pos + 1 < room_len[c]) ? (pos + 1) : 0;
            }
            const double wet_l = (d[0] + d[2]) * 0.5;
            const double wet_r = (d[1] + d[3]) * 0.5;
            const double m = extended_.room_reverb_mix;
            left_s = left_s * (1.0 - 0.3 * m) + wet_l * m;
            right_s = right_s * (1.0 - 0.3 * m) + wet_r * m;
        }

        // 7b. 3-Band Mastering EQ.
        if (extended_.eq_enabled) {
            left_s = dsp_->eq_high[0].process(dsp_->eq_mid[0].process(dsp_->eq_low[0].process(left_s)));
            right_s = dsp_->eq_high[1].process(dsp_->eq_mid[1].process(dsp_->eq_low[1].process(right_s)));
        }

        // 7c. Output Gain & Transparent Soft-Limiter.
        left_s *= out_gain;
        right_s *= out_gain;

        if (extended_.limiter_enabled) {
            const double peak = std::max(std::fabs(left_s), std::fabs(right_s));
            constexpr double kCeiling = 0.966; // -0.3 dBFS
            const double target_gain = peak > kCeiling ? (kCeiling / peak) : 1.0;
            const double coeff = target_gain < dsp_->limiter_gain ? lim_att : lim_rel;
            dsp_->limiter_gain += coeff * (target_gain - dsp_->limiter_gain);
            left_s = std::clamp(left_s * dsp_->limiter_gain, -0.99, 0.99);
            right_s = std::clamp(right_s * dsp_->limiter_gain, -0.99, 0.99);
        }

        const auto fl = static_cast<float>(left_s);
        const auto fr = static_cast<float>(right_s);
        if (!left_output.empty()) left_output[i] = fl;
        if (!right_output.empty()) right_output[i] = fr;
        peak_l = std::max(peak_l, std::fabs(fl));
        peak_r = std::max(peak_r, std::fabs(fr));
    }

    telemetry_.horn_angle_turns = dsp_->horn_angle;
    telemetry_.drum_angle_turns = dsp_->drum_angle;
    telemetry_.horn_hz = dsp_->horn_hz;
    telemetry_.drum_hz = dsp_->drum_hz;
    telemetry_.peak_left = peak_l;
    telemetry_.peak_right = peak_r;
    telemetry_.leslie_active = extended_.leslie_enabled;
    return split_res;
}

Status ProductionEngine::process_post_chain(
    std::uint32_t frames,
    std::span<const float> mono_dry,
    double expression,
    std::span<float> left_output,
    std::span<float> right_output) noexcept {
    if (!prepared_ || !dsp_) return Status::NotPrepared;
    if (frames > max_block_frames_) return Status::BlockTooLarge;
    if (mono_dry.size() < frames ||
        (!left_output.empty() && left_output.size() < frames) ||
        (!right_output.empty() && right_output.size() < frames)) {
        return Status::InvalidBuffer;
    }
    if (frames == 0) return Status::Ok;

    if (extended_.dry_bypass_mode) {
        float peak = 0.0F;
        for (std::uint32_t i = 0; i < frames; ++i) {
            const float s = mono_dry[i];
            if (!left_output.empty()) left_output[i] = s;
            if (!right_output.empty()) right_output[i] = s;
            peak = std::max(peak, std::fabs(s));
        }
        telemetry_.peak_left = peak;
        telemetry_.peak_right = peak;
        telemetry_.leslie_active = false;
        return Status::Ok;
    }

    const double fs = sample_rate_;
    const double dt = 1.0 / fs;
    const double expr = std::clamp(expression, 0.0, 1.0);
    const int os_factor = extended_.oversampling == OversamplingFactor::X4 ? 4
                        : extended_.oversampling == OversamplingFactor::X2 ? 2 : 1;

    const double hum_inc = 60.0 * dt;
    const double hum_gain = (extended_.tonewheel_model == TonewheelModel::AgedGritty ? 0.0045
                           : extended_.tonewheel_model == TonewheelModel::RecappedClean ? 0.0008
                           : 0.0020) * extended_.leakage_level;

    const double rate_scale = fs / 48000.0;
    const std::array<std::size_t, 4> sp_ap_len{
        std::clamp(static_cast<std::size_t>(142.0 * rate_scale), std::size_t{8}, DspStorage::kSpringAllpassCap - 2),
        std::clamp(static_cast<std::size_t>(211.0 * rate_scale), std::size_t{8}, DspStorage::kSpringAllpassCap - 2),
        std::clamp(static_cast<std::size_t>(337.0 * rate_scale), std::size_t{8}, DspStorage::kSpringAllpassCap - 2),
        std::clamp(static_cast<std::size_t>(487.0 * rate_scale), std::size_t{8}, DspStorage::kSpringAllpassCap - 2),
    };
    const std::array<std::size_t, 3> sp_dl_len{
        std::clamp(static_cast<std::size_t>(1783.0 * rate_scale), std::size_t{32}, DspStorage::kSpringDelayCap - 2),
        std::clamp(static_cast<std::size_t>(2351.0 * rate_scale), std::size_t{32}, DspStorage::kSpringDelayCap - 2),
        std::clamp(static_cast<std::size_t>(2969.0 * rate_scale), std::size_t{32}, DspStorage::kSpringDelayCap - 2),
    };
    const double sp_fb = 0.35 + extended_.spring_reverb_decay * 0.48;

    const double horn_target_hz = extended_.leslie_speed == LeslieSpeed::Fast ? 6.67
                                : extended_.leslie_speed == LeslieSpeed::Slow ? 0.80 : 0.0;
    const double drum_target_hz = extended_.leslie_speed == LeslieSpeed::Fast ? 5.70
                                : extended_.leslie_speed == LeslieSpeed::Slow ? 0.67 : 0.0;
    const double rise_scale = 0.5 + extended_.leslie_rise_time * 1.5;
    const double fall_scale = 0.5 + extended_.leslie_fall_time * 1.5;
    const double horn_tau = (horn_target_hz >= dsp_->horn_hz ? 0.85 * rise_scale : 1.15 * fall_scale);
    const double drum_tau = (drum_target_hz >= dsp_->drum_hz ? 5.20 * rise_scale : 6.00 * fall_scale);
    const double horn_speed_alpha = 1.0 - std::exp(-dt / std::max(0.05, horn_tau));
    const double drum_speed_alpha = 1.0 - std::exp(-dt / std::max(0.05, drum_tau));

    const double mic_dist_m = 0.30 + extended_.leslie_mic_distance * 1.20;
    const double mic_half_angle = 0.5 * extended_.leslie_mic_spread * kPi;
    const double cos_mic = std::cos(mic_half_angle);
    const double sin_mic = std::sin(mic_half_angle);
    const double base_delay_samples = (mic_dist_m / 343.0) * fs;
    const double horn_radius_samples = (0.19 / 343.0) * fs;
    const double drum_radius_samples = (0.16 / 343.0) * fs;
    const double horn_gain = std::clamp(extended_.leslie_horn_drum_balance * 2.0, 0.0, 1.6);
    const double drum_gain = std::clamp((1.0 - extended_.leslie_horn_drum_balance) * 2.0, 0.0, 1.6);

    const double room_size_scale = (0.65 + extended_.room_reverb_size * 0.85) * rate_scale;
    const std::array<std::size_t, 4> room_len{
        std::clamp(static_cast<std::size_t>(1481.0 * room_size_scale), std::size_t{64}, DspStorage::kRoomDelayCap - 2),
        std::clamp(static_cast<std::size_t>(2131.0 * room_size_scale), std::size_t{64}, DspStorage::kRoomDelayCap - 2),
        std::clamp(static_cast<std::size_t>(2819.0 * room_size_scale), std::size_t{64}, DspStorage::kRoomDelayCap - 2),
        std::clamp(static_cast<std::size_t>(3527.0 * room_size_scale), std::size_t{64}, DspStorage::kRoomDelayCap - 2),
    };
    const double room_fb = 0.42 + extended_.room_reverb_size * 0.44;

    const double out_gain = std::pow(10.0, extended_.output_gain_db / 20.0);
    const double lim_att = 1.0 - std::exp(-dt / 0.00025);
    const double lim_rel = 1.0 - std::exp(-dt / 0.060);

    ScannerReturnMode scan_ret = ScannerReturnMode::Chorus;
    (void)scanner_mode_return(extended_.scanner_mode, scan_ret);
    const bool scanner_is_chorus = (scan_ret == ScannerReturnMode::Chorus);
    const bool any_vibrato = extended_.vibrato_upper || extended_.vibrato_lower;
    const bool is_147 = (extended_.leslie_model == LeslieModel::Model147);
    const double ap_a = dsp_->scanner_ap_coeff;

    float peak_l = 0.0F;
    float peak_r = 0.0F;

    for (std::uint32_t i = 0; i < frames; ++i) {
        double organ_mono = static_cast<double>(mono_dry[i]);
        dsp_->hum_phase += hum_inc;
        if (dsp_->hum_phase >= 1.0) dsp_->hum_phase -= 1.0;
        const double hum = hum_gain * (std::sin(kTwoPi * dsp_->hum_phase) +
                                       0.35 * std::sin(2.0 * kTwoPi * dsp_->hum_phase));

        if (any_vibrato) {
            const double scan_in = std::clamp(organ_mono, -10.0, 10.0);
            std::array<double, kScannerTapCount> taps{};
            double stage = scan_in;
            taps[0] = stage;
            for (std::size_t s = 0; s < 9; ++s) {
                const double y = ap_a * stage + dsp_->scanner_ap_z[s];
                dsp_->scanner_ap_z[s] = stage - ap_a * y;
                taps[s * 2 + 1] = 0.5 * (stage + y);
                taps[s * 2 + 2] = y;
                stage = y;
            }
            ScannerRotorFrame rotor_frame{};
            if (dsp_->scanner_rotor.process_frame(taps, extended_.scanner_mode, rotor_frame) == Status::Ok) {
                const double wet = rotor_frame.output_volts;
                organ_mono = scanner_is_chorus ? (0.55 * scan_in + 0.65 * wet) : (1.05 * wet);
            }
        }

        organ_mono = dsp_->tonewheel_lp.process(organ_mono + hum);

        if (extended_.ao28_swell_contour) {
            const double contour_amt = 1.0 - expr;
            const double contoured = dsp_->swell_high_shelf.process(
                dsp_->swell_low_shelf.process(organ_mono));
            organ_mono = organ_mono * (1.0 - 0.55 * contour_amt) + contoured * (0.55 * contour_amt);
        }

        if (extended_.ao28_enabled) {
            double out_s = 0.0;
            const double prev = dsp_->ao28_prev_in;
            for (int k = 1; k <= os_factor; ++k) {
                const double t = static_cast<double>(k) / static_cast<double>(os_factor);
                const double interp = prev + (organ_mono - prev) * t;
                const double shaped = ao28_triode(interp, extended_.ao28_drive);
                out_s = os_factor > 1 ? dsp_->ao28_os_lp.process(shaped, 0.55) : shaped;
            }
            dsp_->ao28_prev_in = organ_mono;
            organ_mono = dsp_->ao28_dc_block.process(out_s);
        }

        if (extended_.spring_reverb_enabled && extended_.spring_reverb_mix > 0.001) {
            double ap = dsp_->spring_mid_voicing.process(organ_mono);
            for (std::size_t a = 0; a < 4; ++a) {
                const std::size_t len = sp_ap_len[a];
                const std::size_t pos = dsp_->sp_ap_pos[a];
                const double delayed = dsp_->sp_ap_buf[a][pos];
                const double out_ap = -0.58 * ap + delayed;
                dsp_->sp_ap_buf[a][pos] = ap + 0.58 * out_ap;
                dsp_->sp_ap_pos[a] = (pos + 1 < len) ? (pos + 1) : 0;
                ap = out_ap;
            }
            double tank_sum = 0.0;
            for (std::size_t t = 0; t < 3; ++t) {
                const std::size_t len = sp_dl_len[t];
                const std::size_t pos = dsp_->sp_dl_pos[t];
                const double d = dsp_->sp_dl_buf[t][pos];
                dsp_->sp_dl_lp[t] += 0.32 * (d - dsp_->sp_dl_lp[t]);
                dsp_->sp_dl_buf[t][pos] = ap + dsp_->sp_dl_lp[t] * sp_fb;
                dsp_->sp_dl_pos[t] = (pos + 1 < len) ? (pos + 1) : 0;
                tank_sum += dsp_->sp_dl_lp[t];
            }
            organ_mono = organ_mono * (1.0 - 0.35 * extended_.spring_reverb_mix) +
                         (tank_sum * 0.42) * extended_.spring_reverb_mix;
        }

        double left_s = organ_mono;
        double right_s = organ_mono;
        if (extended_.leslie_enabled) {
            double amp_out = 0.0;
            const double prev = dsp_->leslie_prev_in;
            for (int k = 1; k <= os_factor; ++k) {
                const double t = static_cast<double>(k) / static_cast<double>(os_factor);
                const double interp = prev + (organ_mono - prev) * t;
                const double shaped = leslie_6550(interp, extended_.leslie_amp_drive, is_147);
                amp_out = os_factor > 1 ? dsp_->leslie_os_lp.process(shaped, 0.55) : shaped;
            }
            dsp_->leslie_prev_in = organ_mono;
            amp_out = dsp_->leslie_dc_block.process(amp_out);
            if (is_147) amp_out = dsp_->leslie_147_presence.process(amp_out);

            LeslieCrossoverFrame xo_frame{};
            double horn_in = amp_out * 0.5;
            double drum_in = amp_out * 0.5;
            if (dsp_->leslie_crossover.process_frame(std::clamp(amp_out, -32.0, 32.0), xo_frame) == Status::Ok) {
                horn_in = xo_frame.treble_volts;
                drum_in = xo_frame.bass_volts;
            }
            drum_in = dsp_->cabinet_body_res.process(drum_in);

            dsp_->horn_hz += horn_speed_alpha * (horn_target_hz - dsp_->horn_hz);
            dsp_->drum_hz += drum_speed_alpha * (drum_target_hz - dsp_->drum_hz);
            dsp_->horn_angle += dsp_->horn_hz * dt;
            if (dsp_->horn_angle >= 1.0) dsp_->horn_angle -= 1.0;
            dsp_->drum_angle += dsp_->drum_hz * dt;
            if (dsp_->drum_angle >= 1.0) dsp_->drum_angle -= 1.0;

            const double ha = dsp_->horn_angle * kTwoPi;
            const double da = dsp_->drum_angle * kTwoPi;
            const double cos_ha = std::cos(ha);
            const double sin_ha = std::sin(ha);
            const double cos_da = std::cos(da);
            const double sin_da = std::sin(da);

            dsp_->horn_delay_l.push(horn_in);
            dsp_->horn_delay_r.push(horn_in);
            dsp_->drum_delay_l.push(drum_in);
            dsp_->drum_delay_r.push(drum_in);

            const double cos_hl = cos_ha * cos_mic + sin_ha * sin_mic;
            const double cos_hr = cos_ha * cos_mic - sin_ha * sin_mic;
            const double cos_dl = cos_da * cos_mic + sin_da * sin_mic;
            const double cos_dr = cos_da * cos_mic - sin_da * sin_mic;

            const double hl = dsp_->horn_baffle_l.process(
                dsp_->horn_delay_l.read(base_delay_samples - horn_radius_samples * cos_hl) * (0.62 + 0.38 * cos_hl),
                std::clamp(0.28 + 0.62 * (0.5 + 0.5 * cos_hl), 0.15, 0.95));
            const double hr = dsp_->horn_baffle_r.process(
                dsp_->horn_delay_r.read(base_delay_samples - horn_radius_samples * cos_hr) * (0.62 + 0.38 * cos_hr),
                std::clamp(0.28 + 0.62 * (0.5 + 0.5 * cos_hr), 0.15, 0.95));
            const double dl = dsp_->drum_baffle_l.process(
                dsp_->drum_delay_l.read(base_delay_samples - drum_radius_samples * cos_dl) * (0.76 + 0.24 * cos_dl),
                std::clamp(0.35 + 0.45 * (0.5 + 0.5 * cos_dl), 0.20, 0.90));
            const double dr = dsp_->drum_baffle_r.process(
                dsp_->drum_delay_r.read(base_delay_samples - drum_radius_samples * cos_dr) * (0.76 + 0.24 * cos_dr),
                std::clamp(0.35 + 0.45 * (0.5 + 0.5 * cos_dr), 0.20, 0.90));

            left_s = hl * horn_gain + dl * drum_gain;
            right_s = hr * horn_gain + dr * drum_gain;
        }

        if (extended_.room_reverb_enabled && extended_.room_reverb_mix > 0.001) {
            std::array<double, 4> d{};
            for (std::size_t c = 0; c < 4; ++c) {
                const std::size_t pos = dsp_->room_pos[c];
                d[c] = dsp_->room_buf[c][pos];
                dsp_->room_lp[c] += 0.38 * (d[c] - dsp_->room_lp[c]);
                d[c] = dsp_->room_lp[c];
            }
            const double h0 = 0.5 * (d[0] + d[1] + d[2] + d[3]);
            const double h1 = 0.5 * (d[0] - d[1] + d[2] - d[3]);
            const double h2 = 0.5 * (d[0] + d[1] - d[2] - d[3]);
            const double h3 = 0.5 * (d[0] - d[1] - d[2] + d[3]);
            const std::array<double, 4> in_fdn{
                h0 * room_fb + left_s * 0.5,
                h1 * room_fb + right_s * 0.5,
                h2 * room_fb + left_s * 0.35,
                h3 * room_fb + right_s * 0.35,
            };
            for (std::size_t c = 0; c < 4; ++c) {
                const std::size_t pos = dsp_->room_pos[c];
                dsp_->room_buf[c][pos] = in_fdn[c];
                dsp_->room_pos[c] = (pos + 1 < room_len[c]) ? (pos + 1) : 0;
            }
            const double m = extended_.room_reverb_mix;
            left_s = left_s * (1.0 - 0.3 * m) + ((d[0] + d[2]) * 0.5) * m;
            right_s = right_s * (1.0 - 0.3 * m) + ((d[1] + d[3]) * 0.5) * m;
        }

        if (extended_.eq_enabled) {
            left_s = dsp_->eq_high[0].process(dsp_->eq_mid[0].process(dsp_->eq_low[0].process(left_s)));
            right_s = dsp_->eq_high[1].process(dsp_->eq_mid[1].process(dsp_->eq_low[1].process(right_s)));
        }

        left_s *= out_gain;
        right_s *= out_gain;

        if (extended_.limiter_enabled) {
            const double peak = std::max(std::fabs(left_s), std::fabs(right_s));
            constexpr double kCeiling = 0.966;
            const double target_gain = peak > kCeiling ? (kCeiling / peak) : 1.0;
            const double coeff = target_gain < dsp_->limiter_gain ? lim_att : lim_rel;
            dsp_->limiter_gain += coeff * (target_gain - dsp_->limiter_gain);
            left_s = std::clamp(left_s * dsp_->limiter_gain, -0.99, 0.99);
            right_s = std::clamp(right_s * dsp_->limiter_gain, -0.99, 0.99);
        }

        const auto fl = static_cast<float>(left_s);
        const auto fr = static_cast<float>(right_s);
        if (!left_output.empty()) left_output[i] = fl;
        if (!right_output.empty()) right_output[i] = fr;
        peak_l = std::max(peak_l, std::fabs(fl));
        peak_r = std::max(peak_r, std::fabs(fr));
    }

    telemetry_.horn_angle_turns = dsp_->horn_angle;
    telemetry_.drum_angle_turns = dsp_->drum_angle;
    telemetry_.horn_hz = dsp_->horn_hz;
    telemetry_.drum_hz = dsp_->drum_hz;
    telemetry_.peak_left = peak_l;
    telemetry_.peak_right = peak_r;
    telemetry_.leslie_active = extended_.leslie_enabled;
    return Status::Ok;
}

} // namespace hammond
