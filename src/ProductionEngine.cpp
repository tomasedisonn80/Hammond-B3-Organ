#include "hammond/ProductionEngine.h"

#include "ProductionDsp.h"
#include "hammond/ConsoleModel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace hammond {
namespace {

using namespace hammond::dsp;

[[nodiscard]] TonewheelVoicing to_tonewheel_voicing(TonewheelModel model) noexcept {
    switch (model) {
    case TonewheelModel::RecappedClean: return TonewheelVoicing::RecappedClean;
    case TonewheelModel::AgedGritty: return TonewheelVoicing::AgedGritty;
    case TonewheelModel::Vintage1958:
    default: return TonewheelVoicing::Vintage1958;
    }
}

} // namespace

struct ProductionEngine::DspStorage {
    // Vintage staggered 9-contact comb engine (used when dry_bypass_mode == false).
    // Preserves legacy Ideal-contact engine_ bit-exact for dry_bypass_mode == true.
    Engine vintage_engine{};
    bool vintage_engine_prepared{false};

    // Per-block scratch (zero heap allocation in callback).
    std::array<float, kHardMaxBlockFrames> mono_scratch{};
    std::array<double, kHardMaxBlockFrames> upper_scratch{};
    std::array<double, kHardMaxBlockFrames> lower_scratch{};
    std::array<double, kHardMaxBlockFrames> pedal_scratch{};
    std::array<double, kHardMaxBlockFrames> click_upper_scratch{};
    std::array<double, kHardMaxBlockFrames> click_lower_scratch{};
    std::array<double, kHardMaxBlockFrames> load_scratch{};

    // Verified M4 physical 36-state LC ScannerLineFoh + 16-plate ScannerRotor + 6BA6 preamp voicing.
    ScannerLineFoh scanner_line{};
    ScannerRotor scanner_rotor{};
    Biquad scanner_preamp_voice{};

    // Verified M6 800 Hz passive LC Leslie crossover.
    LeslieCrossover leslie_crossover{};

    // M3 Per-manual Keyclick shapers (with mechanical micro-bounce), tap-loading, pedal & tonewheel voicing.
    KeyclickShaper click_upper{};
    KeyclickShaper click_lower{};
    Biquad pedal_voicing_peak{};
    Biquad pedal_voicing_lp{};
    Biquad tonewheel_lp{};
    double hum_phase{0.0};
    double hum_gate_env{0.0};
    double smooth_load{0.0};

    // M5 Multi-stage AO-28 Tube Preamp, Matching Transformer & RC Swell Network.
    Ao28Preamp ao28{};

    // Pre-Leslie Physically Dispersive Accutronics/Gibbs 3-Spring Reverb Tank.
    AccutronicsSpringTank spring_tank{};

    // M6 Leslie 122 / 147 Push-Pull 6550 Tube Amplifier + Output Transformer.
    Leslie6550Amp leslie_amp{};

    // M7 Physical Leslie 122/147 Drivers, 3D Dual-Rotor & Plywood Cabinet Acoustics.
    LeslieCabinetAcoustics leslie_cab{};

    // Post-Leslie 8-Channel Modulated Studio Room FDN + Early Reflections.
    StudioRoomFdn room_fdn{};

    // 3-Band Stereo Mastering EQ & Transparent Soft-Knee Limiter.
    std::array<Biquad, 2> eq_low{};
    std::array<Biquad, 2> eq_mid{};
    std::array<Biquad, 2> eq_high{};
    SmoothStereoLimiter limiter{};

    // Cached parameters for lazy coefficient updates.
    TonewheelModel cached_tw_model{TonewheelModel::Vintage1958};
    LeslieModel cached_leslie_model{LeslieModel::Model122};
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

    const Status vintage_status =
        dsp_->vintage_engine.prepare(profile, spec, make_vintage_console_model());
    if (vintage_status != Status::Ok) return vintage_status;
    dsp_->vintage_engine_prepared = true;

    const Status scan_line_status = dsp_->scanner_line.prepare(spec.sample_rate);
    if (scan_line_status != Status::Ok) return scan_line_status;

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
    const Status scan_line_status = dsp_->scanner_line.prepare(sample_rate);
    if (scan_line_status != Status::Ok) return scan_line_status;

    const Status scan_rotor_status = dsp_->scanner_rotor.prepare(sample_rate);
    if (scan_rotor_status != Status::Ok) return scan_rotor_status;

    const Status xo_status = dsp_->leslie_crossover.prepare(sample_rate);
    if (xo_status != Status::Ok) return xo_status;

    dsp_->vintage_engine_prepared = false;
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

    if (engine_.prepared()) {
        const Status eng_status = engine_.reconfigure_sample_rate(sample_rate);
        if (eng_status != Status::Ok) return eng_status;
    }
    if (dsp_->vintage_engine_prepared) {
        const Status vint_status = dsp_->vintage_engine.reconfigure_sample_rate(sample_rate);
        if (vint_status != Status::Ok) return vint_status;
    }

    const Status sl_status = dsp_->scanner_line.reconfigure_sample_rate(sample_rate);
    if (sl_status != Status::Ok) return sl_status;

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
    if (!dsp_ || sample_rate_ <= 0.0) return;
    const double fs = sample_rate_;
    const bool is_147 = (extended_.leslie_model == LeslieModel::Model147);

    dsp_->scanner_preamp_voice.set_peaking(fs, 1280.0, 0.85, 1.6);
    dsp_->scanner_preamp_voice.reset();
    dsp_->click_upper.prepare(fs);
    dsp_->click_lower.prepare(fs);
    dsp_->pedal_voicing_peak.set_peaking(fs, 115.0, 1.1, 2.2);
    dsp_->pedal_voicing_peak.reset();
    dsp_->pedal_voicing_lp.set_lowpass(fs, 880.0, 0.72);
    dsp_->pedal_voicing_lp.reset();
    dsp_->tonewheel_lp.reset();
    dsp_->hum_phase = 0.0;
    dsp_->hum_gate_env = 0.0;
    dsp_->smooth_load = 0.0;

    dsp_->ao28.prepare(fs);
    dsp_->spring_tank.prepare(fs);
    dsp_->leslie_amp.prepare(fs);
    dsp_->leslie_cab.prepare(fs, is_147);
    dsp_->room_fdn.prepare(fs);
    for (auto& eq : dsp_->eq_low) eq.reset();
    for (auto& eq : dsp_->eq_mid) eq.reset();
    for (auto& eq : dsp_->eq_high) eq.reset();
    dsp_->limiter.prepare(fs);

    dsp_->coeffs_initialized = false;
    telemetry_ = {};
}

void ProductionEngine::update_filter_coefficients() noexcept {
    if (!prepared_ || !dsp_ || sample_rate_ <= 0.0) return;
    const double fs = sample_rate_;

    if (!dsp_->coeffs_initialized) {
        dsp_->scanner_preamp_voice.set_peaking(fs, 1280.0, 0.85, 1.6);
        dsp_->pedal_voicing_peak.set_peaking(fs, 115.0, 1.1, 2.2);
        dsp_->pedal_voicing_lp.set_lowpass(fs, 880.0, 0.72);
        dsp_->ao28.prepare(fs);
        dsp_->spring_tank.prepare(fs);
        dsp_->leslie_amp.prepare(fs);
        dsp_->leslie_cab.prepare(fs, extended_.leslie_model == LeslieModel::Model147);
        dsp_->room_fdn.prepare(fs);
        dsp_->limiter.prepare(fs);
    }

    if (!dsp_->coeffs_initialized || dsp_->cached_tw_model != extended_.tonewheel_model) {
        // Authentic B-3 matching-transformer / pickup-bus rolloff per generator era.
        const double fc = (extended_.tonewheel_model == TonewheelModel::RecappedClean) ? 8400.0
                        : (extended_.tonewheel_model == TonewheelModel::AgedGritty) ? 5100.0
                        : 6300.0;
        dsp_->tonewheel_lp.set_lowpass(fs, fc, 0.707);
        dsp_->cached_tw_model = extended_.tonewheel_model;
    }

    if (!dsp_->coeffs_initialized || dsp_->cached_leslie_model != extended_.leslie_model) {
        dsp_->leslie_cab.update_model(extended_.leslie_model == LeslieModel::Model147);
        dsp_->cached_leslie_model = extended_.leslie_model;
    }

    if (!dsp_->coeffs_initialized ||
        dsp_->cached_eq_low != extended_.eq_low_db ||
        dsp_->cached_eq_mid != extended_.eq_mid_db ||
        dsp_->cached_eq_high != extended_.eq_high_db) {
        for (std::size_t ch = 0; ch < 2U; ++ch) {
            dsp_->eq_low[ch].set_low_shelf(fs, 115.0, extended_.eq_low_db);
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
    if (prepared_) {
        if (engine_.prepared() && !engine_.restore_controls(controls.console)) return false;
        if (dsp_ && dsp_->vintage_engine_prepared &&
            !dsp_->vintage_engine.restore_controls(controls.console)) {
            return false;
        }
    }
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
    if (engine_.prepared() && !engine_.restore_controls(snapshot)) return false;
    if (dsp_ && dsp_->vintage_engine_prepared &&
        !dsp_->vintage_engine.restore_controls(snapshot)) {
        return false;
    }
    return true;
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

    // Exact legacy nominal dry-bypass path (bit-exact with Engine::process()).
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
    const auto click_u = std::span<double>(dsp_->click_upper_scratch.data(), frames);
    const auto click_l = std::span<double>(dsp_->click_lower_scratch.data(), frames);
    const auto busbar_load = std::span<double>(dsp_->load_scratch.data(), frames);

    const PhysicalSplitOptions split_opts{
        to_tonewheel_voicing(extended_.tonewheel_model),
        extended_.leakage_level,
        extended_.pedal_sustain,
        true,
    };

    Engine& active_gen = dsp_->vintage_engine_prepared ? dsp_->vintage_engine : engine_;
    const ProcessResult split_res = active_gen.process_split(
        frames, upper, lower, pedal, click_u, click_l, busbar_load, events, split_opts);
    if (split_res.status != Status::Ok) return split_res;
    if (frames == 0) return split_res;

    // Keep legacy engine_ controls synchronized if caller inspects controls_snapshot().
    if (dsp_->vintage_engine_prepared && engine_.prepared()) {
        (void)engine_.restore_controls(dsp_->vintage_engine.controls_snapshot());
    }

    const Status chain_status = process_split_chain(
        frames, upper, lower, pedal, click_u, click_l, busbar_load,
        active_gen.expression(), left_output, right_output);
    if (chain_status != Status::Ok) return {chain_status, 0};
    return split_res;
}

Status ProductionEngine::process_split_chain(
    std::uint32_t frames,
    std::span<const double> upper_in,
    std::span<const double> lower_in,
    std::span<const double> pedal_in,
    std::span<const double> keyclick_upper,
    std::span<const double> keyclick_lower,
    std::span<const double> busbar_load,
    double expression,
    std::span<float> left_output,
    std::span<float> right_output) noexcept {
    if (!prepared_ || !dsp_) return Status::NotPrepared;
    if (frames > max_block_frames_) return Status::BlockTooLarge;
    if ((!upper_in.empty() && upper_in.size() < frames) ||
        (!lower_in.empty() && lower_in.size() < frames) ||
        (!pedal_in.empty() && pedal_in.size() < frames) ||
        (!keyclick_upper.empty() && keyclick_upper.size() < frames) ||
        (!keyclick_lower.empty() && keyclick_lower.size() < frames) ||
        (!busbar_load.empty() && busbar_load.size() < frames) ||
        (!left_output.empty() && left_output.size() < frames) ||
        (!right_output.empty() && right_output.size() < frames)) {
        return Status::InvalidBuffer;
    }
    if (frames == 0) return Status::Ok;

    if (extended_.dry_bypass_mode) {
        const double expr = std::clamp(expression, 0.0, 1.0);
        float peak = 0.0F;
        for (std::uint32_t i = 0; i < frames; ++i) {
            const double u = upper_in.empty() ? 0.0 : upper_in[i];
            const double l = lower_in.empty() ? 0.0 : lower_in[i];
            const double p = pedal_in.empty() ? 0.0 : pedal_in[i];
            const auto s = static_cast<float>((u + l + p) * expr);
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
    const OversamplingFactor os = extended_.oversampling;

    const double load_alpha = 1.0 - std::exp(-dt / 0.0075);
    const double hum_att = 1.0 - std::exp(-dt / 0.005);
    const double hum_rel = 1.0 - std::exp(-dt / 1.50);
    const double hum_inc = 60.0 * dt;
    const double hum_gain = ((extended_.tonewheel_model == TonewheelModel::AgedGritty) ? 0.0028
                           : (extended_.tonewheel_model == TonewheelModel::RecappedClean) ? 0.00045
                           : 0.00125) * extended_.leakage_level;
    const double age_click_mult = (extended_.tonewheel_model == TonewheelModel::AgedGritty) ? 1.24
                                : (extended_.tonewheel_model == TonewheelModel::RecappedClean) ? 0.88
                                : 1.04;

    ScannerReturnMode scan_ret = ScannerReturnMode::Chorus;
    (void)scanner_mode_return(extended_.scanner_mode, scan_ret);
    const bool scanner_is_chorus = (scan_ret == ScannerReturnMode::Chorus);
    const bool any_vibrato = extended_.vibrato_upper || extended_.vibrato_lower;
    const bool is_147 = (extended_.leslie_model == LeslieModel::Model147);
    const double out_gain = std::pow(10.0, extended_.output_gain_db / 20.0);

    float peak_l = 0.0F;
    float peak_r = 0.0F;

    for (std::uint32_t i = 0; i < frames; ++i) {
        // 1. M3 Console: Per-manual phase-accurate 9-contact keyclick + transformer tap-loading + pedal voicing.
        double u = upper_in.empty() ? 0.0 : upper_in[i];
        double l = lower_in.empty() ? 0.0 : lower_in[i];
        double p = pedal_in.empty() ? 0.0 : pedal_in[i];

        if (extended_.keyclick_level > 0.001) {
            const double imp_u = keyclick_upper.empty() ? 0.0 : keyclick_upper[i];
            const double imp_l = keyclick_lower.empty() ? 0.0 : keyclick_lower[i];
            u += dsp_->click_upper.process(imp_u, extended_.keyclick_level, age_click_mult, fs);
            l += dsp_->click_lower.process(imp_l, extended_.keyclick_level, age_click_mult, fs);
        }

        // Authentic pedalboard LC voicing (punchy low-end warmth, smooth upper rolloff).
        if (p != 0.0 || dsp_->pedal_voicing_lp.z1 != 0.0) {
            p = dsp_->pedal_voicing_lp.process(dsp_->pedal_voicing_peak.process(p));
        }

        // Authentic matching-transformer busbar tap-loading (drawbar rob / organic compression).
        const double load_sample = busbar_load.empty() ? 0.0 : busbar_load[i];
        dsp_->smooth_load = flush_denormal(dsp_->smooth_load + load_alpha * (load_sample - dsp_->smooth_load));
        const double load_comp = 1.0 / (1.0 + 0.082 * extended_.tap_loading * dsp_->smooth_load);
        u *= load_comp;
        l *= load_comp;

        // Subtle synchronous-motor & power-transformer mains hum (60 + 120 + 180 Hz),
        // smoothly gated by active organ presence so idle DAW tracks drop to pure digital silence.
        const double sig_present = (std::fabs(u) + std::fabs(l) + std::fabs(p) > 1.0e-7) ? 1.0 : 0.0;
        const double hc = sig_present > dsp_->hum_gate_env ? hum_att : hum_rel;
        dsp_->hum_gate_env = flush_denormal(dsp_->hum_gate_env + hc * (sig_present - dsp_->hum_gate_env));
        if (dsp_->hum_gate_env < 1.0e-6) dsp_->hum_gate_env = 0.0;

        dsp_->hum_phase += hum_inc;
        if (dsp_->hum_phase >= 1.0) dsp_->hum_phase -= 1.0;
        const double hp = kTwoPi * dsp_->hum_phase;
        const double hum = (dsp_->hum_gate_env > 0.0)
            ? (hum_gain * dsp_->hum_gate_env * (std::sin(hp) + 0.38 * std::sin(2.0 * hp) + 0.14 * std::sin(3.0 * hp)))
            : 0.0;

        // 2. M4 Exact 36-State Physical LC ScannerLineFoh + 16-Plate ScannerRotor.
        // Per-manual routing (Upper/Lower independent; pedals ALWAYS bypass scanner).
        double organ_mono = 0.0;
        if (any_vibrato) {
            const double scan_in = std::clamp(
                (extended_.vibrato_upper ? u : 0.0) + (extended_.vibrato_lower ? l : 0.0),
                -8.0, 8.0);
            ScannerLineFrame line_frame{};
            ScannerRotorFrame rotor_frame{};
            if (dsp_->scanner_line.process_frame(scan_in, scan_ret, line_frame) == Status::Ok &&
                dsp_->scanner_rotor.process_frame(line_frame.taps_volts, extended_.scanner_mode, rotor_frame) == Status::Ok) {
                const double wet = dsp_->scanner_preamp_voice.process(rotor_frame.output_volts);
                // Level-calibrated physical LC ladder output:
                // - Chorus mixes dry + phase-swept LC return for iconic lush C1-C3 shimmer.
                // - Vibrato uses pure LC scanner return matched to dry bus gain.
                const double scanned = scanner_is_chorus
                    ? (0.44 * scan_in + 0.92 * wet)
                    : (1.75 * wet);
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

        // 3. M5 AO-28 Swell Pedal Loudness Network -> Multi-Stage 12AX7/12AU7/12BH7 Tube Preamp.
        organ_mono = dsp_->ao28.process_swell(organ_mono, expr, extended_.ao28_swell_contour);
        if (extended_.ao28_enabled) {
            organ_mono = dsp_->ao28.process_preamp(organ_mono, extended_.ao28_drive, os);
        }

        // 4. Pre-Leslie Physically Dispersive Accutronics/Gibbs 3-Spring Reverb Tank.
        if (extended_.spring_reverb_enabled && extended_.spring_reverb_mix > 0.001) {
            organ_mono = dsp_->spring_tank.process(
                organ_mono, extended_.spring_reverb_mix, extended_.spring_reverb_decay);
        }

        // 5 & 6. M6 Leslie 122/147 6550 Power Amp + Verified 800 Hz LC Crossover + M7 3D Cabinet Acoustics.
        double left_s = organ_mono;
        double right_s = organ_mono;
        if (extended_.leslie_enabled) {
            const double amp_out = dsp_->leslie_amp.process(
                organ_mono, extended_.leslie_amp_drive, is_147, os);

            LeslieCrossoverFrame xo_frame{};
            double treble_v = amp_out * 0.5;
            double bass_v = amp_out * 0.5;
            if (dsp_->leslie_crossover.process_frame(std::clamp(amp_out, -32.0, 32.0), xo_frame) == Status::Ok) {
                treble_v = xo_frame.treble_volts;
                bass_v = xo_frame.bass_volts;
            }

            dsp_->leslie_cab.process(
                treble_v, bass_v,
                extended_.leslie_speed,
                extended_.leslie_rise_time,
                extended_.leslie_fall_time,
                extended_.leslie_mic_distance,
                extended_.leslie_mic_spread,
                extended_.leslie_horn_drum_balance,
                left_s, right_s);
        }

        // 7a. Post-Leslie 8-Channel Modulated Studio Room FDN + Early Reflections.
        if (extended_.room_reverb_enabled && extended_.room_reverb_mix > 0.001) {
            dsp_->room_fdn.process(
                left_s, right_s, extended_.room_reverb_mix, extended_.room_reverb_size,
                left_s, right_s);
        }

        // 7b. 3-Band Stereo Mastering EQ.
        if (extended_.eq_enabled) {
            left_s = dsp_->eq_high[0].process(dsp_->eq_mid[0].process(dsp_->eq_low[0].process(left_s)));
            right_s = dsp_->eq_high[1].process(dsp_->eq_mid[1].process(dsp_->eq_low[1].process(right_s)));
        }

        // 7c. Output Gain & Transparent Soft-Knee Peak Limiter.
        left_s *= out_gain;
        right_s *= out_gain;

        if (extended_.limiter_enabled) {
            dsp_->limiter.process(left_s, right_s);
        }

        const auto fl = static_cast<float>(left_s);
        const auto fr = static_cast<float>(right_s);
        if (!left_output.empty()) left_output[i] = fl;
        if (!right_output.empty()) right_output[i] = fr;
        peak_l = std::max(peak_l, std::fabs(fl));
        peak_r = std::max(peak_r, std::fabs(fr));
    }

    telemetry_.horn_angle_turns = dsp_->leslie_cab.horn_angle;
    telemetry_.drum_angle_turns = dsp_->leslie_cab.drum_angle;
    telemetry_.horn_hz = dsp_->leslie_cab.horn_hz;
    telemetry_.drum_hz = dsp_->leslie_cab.drum_hz;
    telemetry_.peak_left = peak_l;
    telemetry_.peak_right = peak_r;
    telemetry_.leslie_active = extended_.leslie_enabled;
    return Status::Ok;
}

Status ProductionEngine::process_post_chain(
    std::uint32_t frames,
    std::span<const float> mono_dry,
    double expression,
    std::span<float> left_output,
    std::span<float> right_output) noexcept {
    if (!prepared_ || !dsp_) return Status::NotPrepared;
    if (frames > max_block_frames_) return Status::BlockTooLarge;
    if (mono_dry.size() < frames) return Status::InvalidBuffer;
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

    // Mono callers already applied linear expression inside mono_dry; undo it cleanly
    // before passing into the shared split chain so AO-28 swell contour runs once.
    const double expr = std::clamp(expression, 0.0, 1.0);
    const double inv_expr = (expr > 1.0e-5) ? (1.0 / expr) : 0.0;
    for (std::uint32_t i = 0; i < frames; ++i) {
        dsp_->upper_scratch[i] = static_cast<double>(mono_dry[i]) * inv_expr;
    }
    return process_split_chain(
        frames,
        std::span<const double>(dsp_->upper_scratch.data(), frames),
        {}, {}, {}, {}, {},
        expr, left_output, right_output);
}

} // namespace hammond
