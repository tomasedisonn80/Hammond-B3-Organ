// Electrical gain structure of the AO-28 stage and the console connector:
// levels through the production chain, and the preamp's gain, pedal law,
// distortion and recovery. Prints the figures in docs/AO28_GAIN_STRUCTURE.md.

#include "../src/dsp/LeslieAmp.h"
#include "../src/dsp/Preamp.h"

#include "hammond/ProductionEngine.h"
#include "hammond/Profile.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace hammond;
namespace levels = hammond::dsp::levels;
using dsp::Ao28Preamp;
using dsp::kTwoPi;

int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL: %s\n", what);
    }
}
double db(double x) { return 20.0 * std::log10(std::max(x, 1.0e-15)); }

// The service check through the whole chain, Leslie off so the output is the
// preamp's behind the fixed output trim.
void service_check() {
    std::ifstream in(HAMMOND_TEST_PROFILE);
    RuntimeProfile profile{};
    std::string error;
    check(in && load_runtime_profile(in, profile, error), "load profile");

    constexpr double kRate = 48000.0;
    constexpr std::uint32_t kBlock = 480;
    auto engine = std::make_unique<ProductionEngine>();
    ProcessSpec spec{};
    spec.sample_rate = kRate;
    spec.max_block_frames = kBlock;
    check(engine->prepare(profile, spec) == Status::Ok, "prepare");
    auto controls = engine->production_controls();
    controls.console.drawbars[0][1] = {8, 8, 8, 8, 0, 0, 0, 0, 0};
    controls.console.percussion.enabled = false;
    controls.console.expression = 1.0;
    auto& x = controls.extended;
    x.vibrato_upper = false;
    x.vibrato_lower = false;
    x.leslie_enabled = false;
    x.spring_reverb_enabled = false;
    x.room_reverb_enabled = false;
    x.eq_enabled = false;
    x.limiter_enabled = false;
    x.noise_floor = 0.0;
    x.leakage_level = 0.0;
    x.ageing = 0.0;
    x.output_gain_db = 0.0;
    check(engine->restore_production_controls(controls), "restore controls");

    std::vector<float> left(kBlock), right(kBlock);
    const Event on[] = {{0, EventType::NoteOn, Manual::Upper, 60, 100}};
    double sum = 0.0;
    std::size_t count = 0;
    for (int b = 0; b < 300; ++b) { // 3 s, measured over the last 2 s
        const auto events = b == 0 ? std::span<const Event>(on) : std::span<const Event>{};
        check(engine->process_stereo(kBlock, left, right, events).status == Status::Ok, "process");
        if (b < 100) continue;
        for (float s : left) sum += static_cast<double>(s) * s;
        count += kBlock;
    }
    const double units = std::sqrt(sum / static_cast<double>(count)) / std::pow(10.0, -7.0 / 20.0);
    const double drive = engine->extended_settings().leslie_amp_drive;
    const double volts = units * levels::console_volts_per_unit(drive);

    // The same level inside the AO-28: input grid and T3 primary.
    auto preamp = std::make_unique<Ao28Preamp>();
    preamp->prepare(kRate);
    const double in_units = units / levels::kPreampStageGain;
    const double grid = in_units * levels::preamp_input_volts_per_unit(
                                       engine->extended_settings().ao28_drive);
    const double primary = grid * preamp->gain_;
    std::printf("service check: %.4f units, grid %.3f mV, T3 primary %.3f V, G-G %.3f V RMS "
                "(%.2f dB below %.1f V), implied T3 ratio %.1f:1\n",
                units, 1000.0 * grid, primary, volts,
                db(levels::kServiceCheckVoltsRms / volts), levels::kServiceCheckVoltsRms,
                primary / volts);
    check(volts > 0.95 && volts < 1.25, "service check connector level moved");
}

struct Tone {
    double fundamental{0.0}, thd{0.0};
};

// Steady-state harmonics of a sine through the full-contour preamp.
Tone tone(double fs, double freq, double amplitude, double expression, double drive) {
    auto p = std::make_unique<Ao28Preamp>();
    p->prepare(fs);
    const int settle = static_cast<int>(fs * 0.5);
    const int count = static_cast<int>(fs * 0.1); // whole cycles at multiples of 10 Hz
    double re[5]{}, im[5]{};
    for (int n = 0; n < settle + count; ++n) {
        const double ph = kTwoPi * freq * n / fs;
        const double y = p->process_preamp(amplitude * std::sin(ph), expression, 1.0, drive,
                                           OversamplingFactor::X2);
        if (n < settle) continue;
        for (int h = 0; h < 5; ++h) {
            re[h] += y * std::sin((h + 1) * ph);
            im[h] += y * std::cos((h + 1) * ph);
        }
    }
    Tone t;
    double rest = 0.0;
    for (int h = 0; h < 5; ++h) {
        const double m = 2.0 * std::hypot(re[h], im[h]) / count;
        if (h == 0) t.fundamental = m;
        else if ((h + 1) * freq < 0.45 * fs) rest += m * m;
    }
    t.thd = std::sqrt(rest) / t.fundamental;
    return t;
}

// The small-signal gain is the same at every drive and rate.
void gain_normalisation() {
    for (const double fs : {44100.0, 48000.0, 88200.0, 96000.0, 192000.0}) {
        for (const double drive : {0.0, 0.25, 0.5, 1.0}) {
            const double gain = tone(fs, 1000.0, 1.0e-4, 1.0, drive).fundamental / 1.0e-4;
            const double error = db(gain / levels::kPreampStageGain);
            if (std::fabs(error) > 0.1) {
                std::printf("  %g Hz drive %g: %+.3f dB\n", fs, drive, error);
                check(false, "small-signal gain normalisation");
            }
        }
    }
}

void pedal_law() {
    for (const double freq : {100.0, 1000.0, 5000.0}) {
        double previous = 0.0;
        const double open = tone(48000.0, freq, 0.01, 1.0, 0.25).fundamental;
        std::printf("pedal at %5g Hz:", freq);
        for (const double e : {0.0, 0.25, 0.5, 0.75, 1.0}) {
            const double level = tone(48000.0, freq, 0.01, e, 0.25).fundamental;
            std::printf(" %6.1f", db(level / open));
            check(level > previous, "pedal must raise the level steadily");
            previous = level;
        }
        std::printf(" dB at 0/25/50/75/100%%\n");
    }
}

void saturation_onset() {
    double previous_thd = 0.0, small_gain = 0.0;
    for (const double a : {0.01, 0.04, 0.1, 0.3, 1.0}) {
        const Tone t = tone(48000.0, 220.0, a, 1.0, 0.25);
        if (small_gain == 0.0) small_gain = t.fundamental / a;
        std::printf("220 Hz %5g units: gain %+.2f dB, THD %.3f%%\n", a,
                    db(t.fundamental / a / small_gain), 100.0 * t.thd);
        check(t.thd >= previous_thd, "distortion must grow with level");
        previous_thd = t.thd;
    }
    // One note is about 0.04 units, a full chord about 0.3.
    check(tone(48000.0, 220.0, 0.04, 1.0, 0.25).thd < 0.02, "one note stays clean");
}

// Two-tone intermodulation, difference tone and third order, against one tone.
void intermodulation() {
    constexpr double fs = 48000.0;
    for (const double a : {0.02, 0.15}) {
        auto p = std::make_unique<Ao28Preamp>();
        p->prepare(fs);
        const double freqs[] = {700.0, 900.0, 200.0, 500.0, 1100.0};
        double re[5]{}, im[5]{};
        for (int n = 0; n < 28800; ++n) {
            const double x = a * (std::sin(kTwoPi * 700.0 * n / fs) +
                                  std::sin(kTwoPi * 900.0 * n / fs));
            const double y = p->process_preamp(x, 1.0, 1.0, 0.25, OversamplingFactor::X2);
            if (n < 24000) continue;
            for (int k = 0; k < 5; ++k) {
                re[k] += y * std::sin(kTwoPi * freqs[k] * n / fs);
                im[k] += y * std::cos(kTwoPi * freqs[k] * n / fs);
            }
        }
        const auto mag = [&](int k) { return std::hypot(re[k], im[k]); };
        std::printf("700+900 Hz at %g units each: 200 Hz %.1f dB, 500 Hz %.1f dB, "
                    "1100 Hz %.1f dB\n", a, db(mag(2) / mag(0)), db(mag(3) / mag(0)),
                    db(mag(4) / mag(0)));
        check(mag(2) < 0.1 * mag(0) && mag(4) < 0.1 * mag(0), "intermodulation bounded");
    }
}

// A dense burst sags the supply and charges the coupling capacitors; the stage
// comes back to its small-signal gain.
void recovery() {
    constexpr double fs = 48000.0;
    auto p = std::make_unique<Ao28Preamp>();
    p->prepare(fs);
    int n = 0;
    const auto gain = [&](double seconds, double amplitude, bool chord) {
        const int count = static_cast<int>(seconds * fs);
        double re = 0.0, im = 0.0;
        for (int i = 0; i < count; ++i, ++n) {
            const double ph = kTwoPi * 1000.0 * n / fs;
            double x = amplitude * std::sin(ph);
            if (chord) {
                for (const double f : {65.4, 261.6, 329.6, 392.0, 523.3}) {
                    x += amplitude * std::sin(kTwoPi * f * n / fs);
                }
            }
            const double y = p->process_preamp(x, 1.0, 1.0, 0.25, OversamplingFactor::X2);
            check(std::isfinite(y), "finite");
            re += y * std::sin(ph);
            im += y * std::cos(ph);
        }
        return 2.0 * std::hypot(re, im) / (count * amplitude);
    };
    (void)gain(0.5, 1.0e-3, false);
    const double before = gain(0.1, 1.0e-3, false);
    (void)gain(1.0, 0.4, true);
    (void)gain(0.5, 1.0e-3, false);
    const double after = gain(0.1, 1.0e-3, false);
    std::printf("gain 0.5 s after a dense burst: %+.3f dB\n", db(after / before));
    check(std::fabs(db(after / before)) < 0.2, "gain recovers after overload");
}

} // namespace

int main() {
    service_check();
    gain_normalisation();
    pedal_law();
    saturation_onset();
    intermodulation();
    recovery();
    std::printf("test_ao28_gain: failures=%d\n", failures);
    return failures == 0 ? 0 : 1;
}
