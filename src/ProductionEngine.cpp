#include "hammond/ProductionEngine.h"

#include "dsp/WoodResonance.h"
#include "stages/ConsoleStage.h"
#include "stages/LeslieStage.h"
#include "stages/OutputStage.h"
#include "stages/PreampStage.h"
#include "stages/ScannerStage.h"
#include "stages/SpringStage.h"
#include "hammond/ConsoleModel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace hammond {
namespace {

inline constexpr double kThumpGain = 0.2;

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
    std::array<double, kHardMaxBlockFrames> percussion_scratch{};
    std::array<double, kHardMaxBlockFrames> percussion_click_scratch{};
    std::array<double, kHardMaxBlockFrames> shaft_speed_scratch{};
    std::array<double, kHardMaxBlockFrames> click_upper_scratch{};
    std::array<double, kHardMaxBlockFrames> click_lower_scratch{};
    std::array<double, kHardMaxBlockFrames> load_scratch{};
    std::array<double, kHardMaxBlockFrames> key_thump_scratch{};
    std::array<double, kHardMaxBlockFrames> pedal_thump_scratch{};
    std::array<double, kHardMaxBlockFrames> expression_scratch{};

    // One object per stage, in signal order. Each lives in src/stages/.
    stages::ConsoleStage console{};
    stages::ScannerStage scanner{};
    stages::PreampStage preamp{};
    stages::SpringStage spring{};
    stages::LeslieStage leslie{};
    dsp::ConsoleThumps thumps{};
    stages::OutputStage output{};

    // The first block after preparation starts on the settings, without ramps.
    bool snap_pending{true};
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

    const Status scan_status = dsp_->scanner.prepare(spec.sample_rate);
    if (scan_status != Status::Ok) return scan_status;

    const Status leslie_status = dsp_->leslie.prepare(spec.sample_rate);
    if (leslie_status != Status::Ok) return leslie_status;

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
    const Status scan_status = dsp_->scanner.prepare(sample_rate);
    if (scan_status != Status::Ok) return scan_status;

    const Status leslie_status = dsp_->leslie.prepare(sample_rate);
    if (leslie_status != Status::Ok) return leslie_status;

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

    const Status scan_status = dsp_->scanner.reconfigure(sample_rate);
    if (scan_status != Status::Ok) return scan_status;

    const Status leslie_status = dsp_->leslie.reconfigure(sample_rate);
    if (leslie_status != Status::Ok) return leslie_status;

    sample_rate_ = sample_rate;
    reset_dsp_state();
    update_filter_coefficients();
    return Status::Ok;
}

// Scanner and Leslie crossover are prepared by their callers.
void ProductionEngine::reset_dsp_state() noexcept {
    if (!dsp_ || sample_rate_ <= 0.0) return;
    const double fs = sample_rate_;
    dsp_->console.prepare(fs);
    dsp_->preamp.prepare(fs);
    dsp_->spring.prepare(fs);
    dsp_->output.prepare(fs);
    dsp_->thumps.prepare(fs);
    dsp_->snap_pending = true;
    telemetry_ = {};
    mode_known_ = false;
    mode_fade_ = 1.0;
    last_out_ = {};
}

void ProductionEngine::enter_mode(bool dry) noexcept {
    const bool changed = mode_known_ && dry != dry_active_;
    mode_known_ = true;
    dry_active_ = dry;
    if (!changed) return;
    held_out_ = last_out_;
    mode_fade_ = 0.0;
    if (dry) return;
    // The chain stood still while bypassed; what it holds is old. The rotors
    // stay where they were. Nothing here allocates.
    auto& d = *dsp_;
    const double fs = sample_rate_;
    const double horn = d.leslie.cabinet.horn_angle;
    const double drum = d.leslie.cabinet.drum_angle;
    d.console.prepare(fs);
    d.scanner.clear_history();
    d.preamp.prepare(fs);
    d.spring.prepare(fs);
    d.leslie.reset_voicing(fs);
    d.leslie.cabinet.horn_angle = horn;
    d.leslie.cabinet.drum_angle = drum;
    d.output.prepare(fs);
    d.thumps.prepare(fs);
    update_filter_coefficients();
    d.snap_pending = true;
}

void ProductionEngine::declick(std::span<float> left, std::span<float> right,
                               std::uint32_t frames) noexcept {
    const double step = 1.0 / (0.010 * sample_rate_);
    const std::array<std::span<float>, 2> out{left, right};
    for (std::uint32_t i = 0; i < frames; ++i) {
        const bool fading = mode_fade_ < 1.0;
        if (fading) mode_fade_ = std::min(1.0, mode_fade_ + step);
        for (std::size_t ch = 0; ch < 2U; ++ch) {
            if (out[ch].empty()) continue;
            if (fading) {
                out[ch][i] = static_cast<float>(
                    held_out_[ch] + mode_fade_ * (out[ch][i] - held_out_[ch]));
            }
            last_out_[ch] = out[ch][i];
        }
    }
}

// Hands the settings to every stage as smoothing targets.
void ProductionEngine::update_filter_coefficients() noexcept {
    if (!prepared_ || !dsp_) return;
    dsp_->console.set(extended_);
    dsp_->scanner.set(extended_);
    dsp_->preamp.set(extended_);
    dsp_->spring.set(extended_);
    dsp_->leslie.set(extended_);
    dsp_->output.set(extended_);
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

const std::array<double, kToneSourceCount>* ProductionEngine::wheel_gains() const noexcept {
    return dsp_ ? &dsp_->console.wheel_gains : nullptr;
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
        // The idle production generator follows the same keys and controls.
        if (dsp_->vintage_engine_prepared) {
            dsp_->vintage_engine.track(frames, events, true, extended_.generator_run);
        }
        if (frames > 0) enter_mode(true);
        float peak = 0.0F;
        for (std::uint32_t i = 0; i < frames; ++i) {
            const float s = mono[i];
            if (!left_output.empty()) left_output[i] = s;
            if (!right_output.empty()) right_output[i] = s;
            peak = std::max(peak, std::fabs(s));
        }
        declick(left_output, right_output, frames);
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

    const auto percussion = std::span<double>(dsp_->percussion_scratch.data(), frames);
    const auto key_thumps = std::span<double>(dsp_->key_thump_scratch.data(), frames);
    const auto pedal_thumps = std::span<double>(dsp_->pedal_thump_scratch.data(), frames);
    const auto expression = std::span<double>(dsp_->expression_scratch.data(), frames);
    const auto percussion_click =
        std::span<double>(dsp_->percussion_click_scratch.data(), frames);
    const auto shaft_speed = std::span<double>(dsp_->shaft_speed_scratch.data(), frames);
    const PhysicalSplitOptions split_opts{
        to_tonewheel_voicing(extended_.tonewheel_model),
        extended_.leakage_level,
        extended_.pedal_sustain,
        true,
        extended_.tap_loading,
        percussion,
        &dsp_->console.wheel_gains,
        extended_.generator_run,
        key_thumps,
        pedal_thumps,
        expression,
        percussion_click,
        shaft_speed,
    };

    Engine& active_gen = dsp_->vintage_engine_prepared ? dsp_->vintage_engine : engine_;
    const ProcessResult split_res = active_gen.process_split(
        frames, upper, lower, pedal, click_u, click_l, busbar_load, events, split_opts);
    if (split_res.status != Status::Ok) return split_res;
    // The idle dry engine follows, so a switch finds the same notes held.
    if (dsp_->vintage_engine_prepared) engine_.track(frames, events, false);
    if (frames == 0) return split_res;

    const Status chain_status = process_split_chain(
        frames, upper, lower, pedal, click_u, click_l, busbar_load,
        active_gen.expression(), left_output, right_output, percussion,
        key_thumps, pedal_thumps, expression, percussion_click, shaft_speed);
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
    std::span<float> right_output,
    std::span<const double> percussion_in,
    std::span<const double> key_thumps,
    std::span<const double> pedal_thumps,
    std::span<const double> expression_in,
    std::span<const double> percussion_click,
    std::span<const double> shaft_speed) noexcept {
    if (!prepared_ || !dsp_) return Status::NotPrepared;
    if (frames > max_block_frames_) return Status::BlockTooLarge;
    if ((!percussion_in.empty() && percussion_in.size() < frames) ||
        (!percussion_click.empty() && percussion_click.size() < frames) ||
        (!key_thumps.empty() && key_thumps.size() < frames) ||
        (!pedal_thumps.empty() && pedal_thumps.size() < frames) ||
        (!expression_in.empty() && expression_in.size() < frames) ||
        (!shaft_speed.empty() && shaft_speed.size() < frames) ||
        (!upper_in.empty() && upper_in.size() < frames) ||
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
    enter_mode(extended_.dry_bypass_mode);

    const auto expression_at = [&](std::uint32_t i) noexcept {
        return std::clamp(expression_in.empty() ? expression : expression_in[i], 0.0, 1.0);
    };

    if (extended_.dry_bypass_mode) {
        float peak = 0.0F;
        for (std::uint32_t i = 0; i < frames; ++i) {
            const double u = upper_in.empty() ? 0.0 : upper_in[i];
            const double l = lower_in.empty() ? 0.0 : lower_in[i];
            const double p = pedal_in.empty() ? 0.0 : pedal_in[i];
            const double perc = percussion_in.empty() ? 0.0 : percussion_in[i];
            const auto s = static_cast<float>((u + l + p + perc) * expression_at(i));
            if (!left_output.empty()) left_output[i] = s;
            if (!right_output.empty()) right_output[i] = s;
            peak = std::max(peak, std::fabs(s));
        }
        declick(left_output, right_output, frames);
        telemetry_.peak_left = peak;
        telemetry_.peak_right = peak;
        telemetry_.leslie_active = false;
        return Status::Ok;
    }

    auto& d = *dsp_;
    d.preamp.expression.target = expression_at(0);
    if (d.snap_pending) {
        d.console.snap();
        d.scanner.snap();
        d.preamp.snap();
        d.spring.snap();
        d.leslie.snap();
        d.output.snap();
        d.snap_pending = false;
    }

    float peak_l = 0.0F;
    float peak_r = 0.0F;

    for (std::uint32_t i = 0; i < frames; ++i) {
        double perc = percussion_in.empty() ? 0.0 : percussion_in[i];
        const auto v = d.console.voices(
            {upper_in.empty() ? 0.0 : upper_in[i],
             lower_in.empty() ? 0.0 : lower_in[i],
             pedal_in.empty() ? 0.0 : pedal_in[i]},
            keyclick_upper.empty() ? 0.0 : keyclick_upper[i],
            keyclick_lower.empty() ? 0.0 : keyclick_lower[i],
            percussion_click.empty() ? 0.0 : percussion_click[i], perc);
        // The preamp stage smooths the pedal; this only moves its target in time.
        d.preamp.expression.target = expression_at(i);
        auto present = v;
        present.upper += perc;
        const double hum = d.console.hum(present);
        // The AO-28 takes percussion in after the scanner: it never has vibrato.
        double mono = d.scanner.process(v.upper, v.lower, v.pedal,
            shaft_speed.empty() ? 1.0 : shaft_speed[i]) + perc;
        mono = d.console.rolloff(mono + hum);
        mono = d.preamp.process(mono) + d.console.hiss(present);
        mono = d.spring.process(mono);

        double left_s = mono;
        double right_s = mono;
        d.leslie.process(mono, left_s, right_s);
        // Keys and pedals knock in the room, so the Leslie mics hear them; the
        // swell pedal and amplifier do not. Noise floor 0.25 is nominal.
        d.thumps.process(key_thumps.empty() ? 0.0 : key_thumps[i] / d.thumps.key_alpha,
                         pedal_thumps.empty() ? 0.0 : pedal_thumps[i] / d.thumps.pedal_alpha,
                         kThumpGain * 4.0 * extended_.noise_floor * d.leslie.enabled.value,
                         left_s, right_s);
        d.output.process(left_s, right_s);

        const auto fl = static_cast<float>(left_s);
        const auto fr = static_cast<float>(right_s);
        if (!left_output.empty()) left_output[i] = fl;
        if (!right_output.empty()) right_output[i] = fr;
        peak_l = std::max(peak_l, std::fabs(fl));
        peak_r = std::max(peak_r, std::fabs(fr));
    }

    declick(left_output, right_output, frames);

    telemetry_.horn_angle_turns = dsp_->leslie.cabinet.horn_angle;
    telemetry_.drum_angle_turns = dsp_->leslie.cabinet.drum_angle;
    telemetry_.horn_hz = dsp_->leslie.cabinet.horn_hz;
    telemetry_.drum_hz = dsp_->leslie.cabinet.drum_hz;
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
        enter_mode(true);
        float peak = 0.0F;
        for (std::uint32_t i = 0; i < frames; ++i) {
            const float s = mono_dry[i];
            if (!left_output.empty()) left_output[i] = s;
            if (!right_output.empty()) right_output[i] = s;
            peak = std::max(peak, std::fabs(s));
        }
        declick(left_output, right_output, frames);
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
