"""Measure one recording, or compare a model render with a reference recording."""

import argparse
import json
import math
import sys

from . import analysis, audio

BANDS = (31.5, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000)
MATCH_TOLERANCE_LU = 0.1


def octave_levels(samples, rate):
    magnitudes, spacing = analysis.spectrum(samples, rate)
    result = {}
    for centre in BANDS:
        low, high = int(centre / math.sqrt(2) / spacing), int(centre * math.sqrt(2) / spacing)
        if high >= len(magnitudes):
            break
        result[str(centre)] = audio.db(math.sqrt(sum(m * m for m in magnitudes[low:high + 1])))
    return result


def measure(rate, channels, kinds=(), carrier=None, f2=None):
    """Level measures plus the named analyses of the first channel."""
    mono = channels[0]
    result = {"levels": audio.levels(rate, channels),
              "octave_dbfs": octave_levels(mono, rate),
              "peaks": analysis.peaks(mono, rate)}
    for kind in kinds:
        if kind == "transient":
            result[kind] = analysis.transient(mono, rate, 0.008)
        elif kind == "harmonics":
            result[kind] = analysis.harmonics(mono, rate, carrier)
        elif kind == "intermodulation":
            result[kind] = analysis.intermodulation(mono, rate, carrier, f2)
        elif kind == "percussion":
            result[kind] = analysis.percussion_decay(mono, rate, carrier)
        elif kind == "modulation":
            result[kind] = analysis.modulation(mono, rate, carrier)
            if result[kind] and result[kind]["rate_hz"] > 0:
                result["sidebands_db"] = analysis.sidebands(mono, rate, carrier,
                                                            result[kind]["rate_hz"])
        elif kind == "rotor":
            result[kind] = analysis.rotor_transition(mono, rate, carrier)
        elif kind == "impulse":
            result[kind] = analysis.impulse_response(mono, rate)
        else:
            raise ValueError(f"unknown analysis: {kind}")
    return result


def level_match(rate, channels, target_lufs):
    """Scale to the target integrated loudness; returns channels and gain in dB."""
    current = audio.loudness(rate, channels)
    if current is None:
        return channels, None
    gain = target_lufs - current
    factor = 10.0 ** (gain / 20.0)
    return [[v * factor for v in c] for c in channels], gain


def difference(reference, test):
    """Numeric test-minus-reference for every matching leaf of two reports."""
    if isinstance(reference, dict) and isinstance(test, dict):
        return {k: difference(reference[k], test[k]) for k in reference
                if k in test and k not in ("track", "peaks", "arrivals")}
    numbers = (int, float)
    if isinstance(reference, numbers) and isinstance(test, numbers):
        return test - reference
    return None


def compare(reference_path, test_path, kinds=(), carrier=None, f2=None):
    rate, reference = audio.read_wav(reference_path)
    test_rate, test = audio.read_wav(test_path)
    if rate != test_rate:
        raise ValueError("sample rates differ; resample with a documented tool first")
    a = measure(rate, reference, kinds, carrier, f2)
    b = measure(rate, test, kinds, carrier, f2)
    lag, correlation = analysis.best_alignment(reference[0], test[0], int(0.05 * rate))
    frames = min(len(reference[0]), len(test[0]))
    residual = None
    target = a["levels"]["loudness_lufs"]
    if target is not None:
        matched, _ = level_match(rate, test, target)
        x = reference[0][max(0, -lag):]
        y = matched[0][max(0, lag):]
        size = min(len(x), len(y))
        level = audio.rms(x[:size])
        if level:
            residual = audio.db(audio.rms([p - q for p, q in zip(x[:size], y[:size])]) / level)
    frequencies = [hz for hz, _ in a["peaks"]]
    return {
        "metric_version": 1,
        "sample_rate": rate,
        "frames": frames,
        "reference": a,
        "test": b,
        "test_minus_reference": difference(a, b),
        "alignment": {"lag_samples": lag, "correlation": correlation,
                      "level_matched_residual_db": residual},
        "gain_phase_at_reference_peaks": analysis.gain_phase(
            reference[0], test[0][max(0, lag):], rate, frequencies),
    }


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", nargs="+", help="one WAV to measure, or reference then test")
    parser.add_argument("--analysis", action="append", default=[],
                        choices=["transient", "harmonics", "intermodulation", "percussion",
                                 "modulation", "rotor", "impulse"])
    parser.add_argument("--carrier", type=float, help="fundamental or tracked partial, Hz")
    parser.add_argument("--f2", type=float, help="second tone for intermodulation, Hz")
    parser.add_argument("--output", help="write the JSON report here instead of stdout")
    args = parser.parse_args(argv)
    needs_carrier = set(args.analysis) - {"transient", "impulse"}
    if len(args.files) > 2 or (needs_carrier and args.carrier is None):
        parser.error("give one or two files; tone analyses need --carrier")
    if "intermodulation" in args.analysis and args.f2 is None:
        parser.error("intermodulation needs --f2")
    if len(args.files) == 1:
        rate, channels = audio.read_wav(args.files[0])
        report = measure(rate, channels, args.analysis, args.carrier, args.f2)
    else:
        report = compare(*args.files, args.analysis, args.carrier, args.f2)
    text = json.dumps(report, indent=1, allow_nan=False) + "\n"
    if args.output:
        with open(args.output, "w", encoding="utf-8") as stream:
            stream.write(text)
    else:
        sys.stdout.write(text)
    return 0
