#!/usr/bin/env python3
"""The 50-case reference render suite.

Renders original diagnostic performances with hammond_reference_render, keeps
the unnormalized audio, writes loudness-matched listening copies and a numeric
report. Output belongs outside source control (out/ is ignored).
"""

import argparse
import json
import pathlib
import shutil
import subprocess
import sys

from calibration import audio, compare

ROOT = pathlib.Path(__file__).resolve().parents[1]
LISTENING_LUFS = -23.0
PEAK_CEILING = 0.98

# Deterministic starting point: one 888000000 dry-of-effects organ with a clean
# Leslie 122 at chorale. Cases override what they study.
BASE = {
    "tonewheel.model": 0, "scanner.upper": 0, "scanner.lower": 0,
    "reverb.spring.enabled": 0, "reverb.room.enabled": 0, "eq.enabled": 0,
    "leslie.enabled": 1, "leslie.model": 0, "leslie.speed": 0, "leslie.amp_drive": 0.3,
    "organ.serial": 0, "output.limiter": 0, "dsp.oversampling": 1,
}
# Variants rendered per case; "full" is the complete instrument.
VARIANTS = {
    "full": {},
    "preamp": {"leslie.enabled": 0, "reverb.spring.enabled": 0},
    "dry": {"dsp.dry_bypass": 1},
}


def hz(note):
    return 440.0 * 2.0 ** ((note - 69) / 12.0)


def held(notes, start=0.1, end=3.0, manual="upper"):
    return ([(start, f"note_on {manual} {n}") for n in notes]
            + [(end, f"note_off {manual} {n}") for n in notes])


def sequence(notes, start, step, length, manual="upper"):
    events = []
    for i, note in enumerate(notes):
        events += held([note], start + i * step, start + i * step + length, manual)
    return events


def chords(groups, step=0.9, length=0.8):
    events = []
    for i, group in enumerate(groups):
        events += held(group, 0.1 + i * step, 0.1 + i * step + length)
    return events


def sweep(start, end, t0, t1, steps):
    return [(t0 + (t1 - t0) * i / steps, f"expression {start + (end - start) * i / steps:.4f}")
            for i in range(steps + 1)]


def case(name, events, length=3.5, drawbars="888000000", params=None, analyses=(),
         carrier=None, variants=("full", "preamp", "dry"), window=(0.5, 2.9)):
    first = [(0.0, f"drawbars upper {drawbars}"), (0.0, f"drawbars lower {drawbars}")]
    return {"name": name, "events": first + events, "length": length,
            "params": dict(params or {}), "analyses": list(analyses), "carrier": carrier,
            "variants": list(variants), "window": window}


def percussion_setup(harmonic=0, volume=0, decay=0):
    return [(0.0, "percussion on 1"), (0.0, f"percussion harmonic {harmonic}"),
            (0.0, f"percussion volume {volume}"), (0.0, f"percussion decay {decay}")]


def build_cases():
    c = []
    single = {"analyses": ("harmonics",)}
    for name, bars, note, ratio in (
            ("8ft-low", "008000000", 36, 1), ("8ft-mid", "008000000", 60, 1),
            ("8ft-high", "008000000", 96, 1), ("16ft", "800000000", 60, 0.5),
            ("4ft", "000800000", 60, 2), ("upper-harmonics", "000008888", 48, 4)):
        c.append(case(name, held([note]), drawbars=bars, carrier=hz(note) * ratio, **single))
    for bars in ("888000000", "888800000", "888888888"):
        c.append(case(f"registration-{bars}", held([60]), drawbars=bars, carrier=hz(60),
                      **single))
    c.append(case("jazz-chords", chords([[50, 57, 60, 65], [55, 59, 65, 69], [48, 55, 59, 64]])))
    c.append(case("gospel-chords", chords([[48, 60, 64, 67, 72], [53, 60, 65, 69, 74],
                                           [55, 62, 67, 71, 77]]), drawbars="888888888"))
    c.append(case("blues-chords", chords([[48, 58, 64, 70], [53, 63, 69, 75], [48, 58, 64, 70]]),
                  drawbars="888600000"))
    c.append(case("rock-driven", chords([[55, 62], [58, 65], [60, 67, 72]]),
                  drawbars="888888000", params={"leslie.amp_drive": 0.9, "ao28.drive": 0.7,
                                                "leslie.speed": 2}))
    for name, harmonic, volume in (("percussion-soft", 0, 1), ("percussion-normal", 0, 0),
                                   ("percussion-second", 0, 0), ("percussion-third", 1, 0)):
        decay = 1 if name.endswith(("soft", "normal")) else 0
        c.append(case(name, percussion_setup(harmonic, volume, decay) + held([60]),
                      analyses=("percussion",), window=(0.1, 2.9),
                      carrier=hz(60) * (3 if harmonic else 2)))
    repeats, at = [], 0.1
    for gap in (0.0, 0.01, 0.03, 0.06, 0.12, 0.3):
        repeats += held([60], at, at + 0.2)
        at += 0.2 + gap + 1e-3
    c.append(case("percussion-retrigger", percussion_setup(0, 0, 1) + repeats))
    c.append(case("staccato", sequence([60, 64, 67, 72] * 4, 0.1, 0.15, 0.05)))
    c.append(case("legato", sequence([60, 62, 64, 65, 67, 69, 71, 72], 0.1, 0.3, 0.34)))
    c.append(case("glissando-up", sequence(list(range(36, 97)), 0.1, 0.03, 0.04)))
    c.append(case("glissando-down", sequence(list(range(96, 35, -1)), 0.1, 0.03, 0.04)))
    smear = [(0.2 + 0.003 * i, f"note_on upper {60 + i}") for i in range(12)]
    smear += [(0.5 + 0.005 * i, f"note_off upper {60 + i}") for i in range(12)]
    c.append(case("palm-smear", smear, 2.0))
    triad = held([60, 64, 67])
    c.append(case("expression-heel-to-toe", triad + sweep(0.0, 1.0, 0.2, 2.8, 100)))
    c.append(case("expression-toe-to-heel", triad + sweep(1.0, 0.0, 0.2, 2.8, 100)))
    rapid = []
    for i in range(8):
        rapid += sweep(1.0 if i % 2 == 0 else 0.1, 0.1 if i % 2 == 0 else 1.0,
                       0.3 + 0.25 * i, 0.3 + 0.25 * i + 0.24, 20)
    c.append(case("expression-rapid", triad + rapid))
    for mode, name in enumerate(("v1", "v2", "v3", "c1", "c2", "c3")):
        # ScannerMode order is V1, V2, V3, C1, C2, C3.
        c.append(case(f"scanner-{name}", held([81]), drawbars="008000000", carrier=hz(81),
                      analyses=("modulation",),
                      params={"scanner.mode": mode, "scanner.upper": 1, "leslie.enabled": 0},
                      variants=("full",)))
    # 8' on the top C: 2093 Hz, well above the crossover, so the horn carries it.
    horn = {"drawbars": "008000000", "carrier": hz(96), "variants": ("full",),
            "window": (1.0, 7.7)}
    long_note = held([60], 0.1, 7.8)
    horn_note = held([96], 0.1, 7.8)
    c.append(case("leslie-slow", horn_note, 8.0, analyses=("modulation",), **horn))
    c.append(case("leslie-fast", horn_note, 8.0, analyses=("modulation",),
                  params={"leslie.speed": 2}, **horn))
    c.append(case("leslie-slow-to-fast", held([96], 0.1, 11.8) + [(5.0, "param leslie.speed 2")],
                  12.0, analyses=("rotor",), **{**horn, "window": (0.5, 11.7)}))
    c.append(case("leslie-fast-to-slow", held([96], 0.1, 11.8) + [(5.0, "param leslie.speed 0")],
                  12.0, analyses=("rotor",), params={"leslie.speed": 2}, **{**horn, "window": (0.5, 11.7)}))
    changes = [(1.0 + i, f"param leslie.speed {(2, 0, 2, 1, 2, 0)[i]}") for i in range(6)]
    c.append(case("leslie-speed-changes", long_note + changes, 8.0, variants=("full",)))
    for name, extra in (("leslie-122-clean", {"leslie.amp_drive": 0.1}),
                        ("leslie-122-driven", {"leslie.amp_drive": 0.9}),
                        ("leslie-147", {"leslie.model": 1})):
        c.append(case(name, held([48, 60, 64, 67]), params=extra, variants=("full",)))
    c.append(case("two-manuals", held([72, 76, 79]) + held([48, 55], manual="lower")))
    feet = [(0.0, "pedal_drawbars 80"), (0.1, "pedal_on 1"), (1.5, "pedal_off 1"),
            (1.6, "pedal_on 8"), (3.0, "pedal_off 8")]
    c.append(case("manuals-and-pedals",
                  feet + held([72, 76, 79]) + held([48, 55], manual="lower")))
    c.append(case("motor-startup", [(0.0, "param organ.generator_run 0"), *held([60], 0.1, 5.8),
                                    (1.0, "param organ.generator_run 1")], 6.0))
    c.append(case("motor-shutdown", [*held([60], 0.1, 5.8),
                                     (1.0, "param organ.generator_run 0")], 6.0))
    c.append(case("release-and-cabinet-decay", held([60, 64, 67], 0.1, 1.0), 3.0,
                  analyses=("transient",), window=(0.0, 3.0), params={"reverb.spring.enabled": 1},
                  variants=("full", "dry")))
    # A note first wakes the chain; the window then measures what is left idling.
    c.append(case("idle-noise", held([60], 0.1, 0.3), 6.0, window=(3.0, 6.0),
                  params={"organ.noise": 1.0, "organ.ageing": 0.25}, variants=("full", "preamp")))
    everything = (held(list(range(36, 97))) + held(list(range(36, 97)), manual="lower")
                  + [(0.0, "pedal_drawbars 88")]
                  + [(0.1, f"pedal_on {n}") for n in range(1, 26)]
                  + [(3.0, f"pedal_off {n}") for n in range(1, 26)])
    c.append(case("max-polyphony", everything, drawbars="888888888"))
    c.append(case("preset-switching", held([60, 64, 67], 0.1, 4.8)
                  + [(1.0 + i, f"preset {p}") for i, p in enumerate((8, 15, 34, 0))], 5.0,
                  variants=("full",)))
    c.append(case("mono-compatibility", held([48, 60, 64, 67, 72]),
                  params={"leslie.speed": 2, "leslie.mic_spread": 1.0}, variants=("full",)))
    c.append(case("sustained-chord", held([48, 55, 60, 64, 67], 0.1, 11.5), 12.0,
                  params={"reverb.spring.enabled": 1}))
    return c


def script_text(item, variant):
    lines = ["rate 48000", "block 256", "seed 42", f"length {item['length']}", "preset 0"]
    params = {**BASE, **item["params"], **VARIANTS[variant]}
    lines += [f"param {k} {v}" for k, v in params.items()]
    lines += [f"at {t:.6f} {event}" for t, event in item["events"]]
    return "\n".join(lines) + "\n"


def run_engine(renderer, profile, item, variant, directory):
    directory.mkdir(parents=True, exist_ok=True)
    script = directory / f"{variant}.score"
    script.write_text(script_text(item, variant), encoding="utf-8")
    output = directory / f"{variant}.wav"
    subprocess.run([str(renderer), str(profile), str(script), str(output)], check=True)
    return output


def matched_copies(outputs):
    """Write listening copies at one common loudness; never changes originals."""
    loaded = {label: audio.read_wav(path) for label, path in outputs.items()}
    loud = {label: audio.loudness(*value) for label, value in loaded.items()}
    target = LISTENING_LUFS
    for label, (_, channels) in loaded.items():
        top = max(map(audio.peak, channels))
        if loud[label] is not None and top > 0:
            headroom = audio.db(PEAK_CEILING) - audio.db(top)
            target = min(target, loud[label] + headroom)
    result = {}
    for label, (rate, channels) in loaded.items():
        scaled, gain = compare.level_match(rate, channels, target)
        if gain is None:
            continue
        path = outputs[label].with_name(outputs[label].stem + ".matched.wav")
        audio.write_wav(path, rate, scaled)
        result[label] = {"file": str(path), "gain_db": gain, "target_lufs": target}
    return result


def build_baseline(ref, work):
    """Build this renderer against an older engine commit in a detached worktree."""
    tree, build = work / "baseline-src", work / "baseline-build"
    if not tree.exists():
        subprocess.run(["git", "-C", str(ROOT), "worktree", "add", "--detach", str(tree), ref],
                       check=True)
    shutil.copy(ROOT / "tools/reference_render.cpp", tree / "tools/reference_render.cpp")
    lists = tree / "CMakeLists.txt"
    text = lists.read_text(encoding="utf-8")
    if "hammond_reference_render" not in text:
        lists.write_text(text + "\nadd_executable(hammond_reference_render "
                         "tools/reference_render.cpp)\n"
                         "target_link_libraries(hammond_reference_render PRIVATE hammond_core)\n"
                         "hammond_configure_target(hammond_reference_render)\n"
                         "add_dependencies(hammond_reference_render hammond_profile)\n",
                         encoding="utf-8")
    subprocess.run(["cmake", "-S", str(tree), "-B", str(build), "-DCMAKE_BUILD_TYPE=Release",
                    "-DBUILD_TESTING=OFF"], check=True)
    subprocess.run(["cmake", "--build", str(build), "--parallel", "--config", "Release",
                    "--target", "hammond_reference_render", "hammond_profile"], check=True)
    return build / "hammond_reference_render", build / "nominal.b3p"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", default=str(ROOT / "build-release"),
                        help="build directory of the improved engine")
    parser.add_argument("--baseline-ref", help="git commit to render as the original engine")
    parser.add_argument("--output", default=str(ROOT / "out/render-suite"))
    parser.add_argument("--only", action="append", help="case name (repeatable)")
    parser.add_argument("--no-measure", action="store_true")
    args = parser.parse_args(argv)

    out = pathlib.Path(args.output).resolve()
    build = pathlib.Path(args.build).resolve()
    engines = {"improved": (build / "hammond_reference_render", build / "nominal.b3p")}
    if args.baseline_ref:
        out.mkdir(parents=True, exist_ok=True)
        engines["baseline"] = build_baseline(args.baseline_ref, out)
    cases = build_cases()
    if args.only:
        unknown = set(args.only) - {item["name"] for item in cases}
        if unknown:
            parser.error(f"unknown case: {sorted(unknown)}")
    report = []
    for number, item in enumerate(cases, 1):
        if args.only and item["name"] not in args.only:
            continue
        folder = out / f"{number:02d}-{item['name']}"
        entry = {"number": number, "name": item["name"], "variants": {}}
        for variant in item["variants"]:
            outputs = {label: run_engine(renderer, profile, item, variant, folder / label)
                       for label, (renderer, profile) in engines.items()}
            row = {"level_matched": matched_copies(outputs)}
            if not args.no_measure:
                for label, path in outputs.items():
                    rate, channels = audio.read_wav(path)
                    # Tone analyses assume one partial; the dry engine has no rotors.
                    kinds = [k for k in item["analyses"] if k != "rotor" or variant == "full"]
                    # Levels cover the whole render; analyses only their window.
                    first, last = (int(t * rate) for t in item["window"])
                    row[label] = compare.measure(rate, channels)
                    segment = compare.measure(rate, [c[first:last] for c in channels],
                                              kinds, item["carrier"])
                    row[label]["window_s"] = list(item["window"])
                    row[label]["window_levels"] = segment["levels"]
                    row[label].update({k: segment[k] for k in (*kinds, "sidebands_db")
                                       if k in segment})
                if "baseline" in row:
                    row["improved_minus_baseline"] = compare.difference(row["baseline"],
                                                                        row["improved"])
            entry["variants"][variant] = row
        report.append(entry)
        print(f"{number:02d} {item['name']}", flush=True)
    out.mkdir(parents=True, exist_ok=True)
    (out / "report.json").write_text(json.dumps(report, indent=1) + "\n", encoding="utf-8")
    summary = ["| case | variant | engine | LUFS | true peak dBFS | crest dB | correlation |",
               "|---|---|---|---|---|---|---|"]
    for entry in report:
        for variant, row in entry["variants"].items():
            for label in engines:
                if label not in row:
                    continue
                v = row[label]["levels"]
                cells = [v["loudness_lufs"], v["true_peak_dbfs"], v["crest_db"],
                         v.get("stereo_correlation")]
                summary.append(f"| {entry['number']:02d} {entry['name']} | {variant} | {label} | "
                               + " | ".join("-" if x is None else f"{x:.2f}" for x in cells) + " |")
    (out / "report.md").write_text("\n".join(summary) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
