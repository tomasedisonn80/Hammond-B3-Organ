#!/usr/bin/env python3
"""Blind listening trials: ABX discrimination and paired preference.

    make   trials.json out/     build a randomized, loudness-matched session
    score  out/key.json answers.json...

trials.json lists items: {"excerpt": name, "a": wav, "b": wav, "domain": "dry"|"leslie",
"systems": ["original", "improved"]}. Use "systems": ["hardware", "hardware"] with two
takes of the real instrument for a control. Keep key.json away from listeners.
"""

import argparse
import json
import math
import pathlib
import random
import sys

from calibration import audio, compare

TOLERANCE_LU = compare.MATCH_TOLERANCE_LU
QUALITIES = ("overall realism", "generator character", "attack", "release", "percussion",
             "scanner chorus", "leslie movement", "stereo image", "amplifier", "expression",
             "playing response")


def binomial_p(correct, total):
    """One-sided probability of at least this many correct by guessing."""
    return sum(math.comb(total, k) for k in range(correct, total + 1)) / 2.0 ** total


def wilson(correct, total, z=1.959963984540054):
    p = correct / total
    centre = p + z * z / (2 * total)
    half = z * math.sqrt(p * (1 - p) / total + z * z / (4 * total * total))
    scale = 1 + z * z / total
    return (centre - half) / scale, (centre + half) / scale


def matched_pair(path_a, path_b):
    """Both files at the quieter one's loudness, so neither can clip."""
    loaded = [audio.read_wav(path_a), audio.read_wav(path_b)]
    if loaded[0][0] != loaded[1][0]:
        raise ValueError("trial files must share a sample rate")
    loud = [audio.loudness(*value) for value in loaded]
    if None in loud:
        raise ValueError(f"silent trial material: {path_a} or {path_b}")
    result = []
    for (rate, channels), _ in zip(loaded, loud):
        matched, _gain = compare.level_match(rate, channels, min(loud))
        if abs(audio.loudness(rate, matched) - min(loud)) > TOLERANCE_LU:
            raise ValueError("loudness match outside tolerance")
        result.append((rate, matched))
    return result


def make(items, output, repeats=2, seed=None):
    rng = random.Random(seed) if seed is not None else random.SystemRandom()
    output = pathlib.Path(output)
    output.mkdir(parents=True, exist_ok=True)
    plan = [(item, kind) for item in items for _ in range(repeats)
            for kind in ("abx", "preference")]
    rng.shuffle(plan)
    public, key = [], []
    for number, (item, kind) in enumerate(plan, 1):
        pair = matched_pair(item["a"], item["b"])
        order = [0, 1] if rng.random() < 0.5 else [1, 0]
        names = [f"trial{number:03d}_{letter}.wav" for letter in "AB"]
        for name, source in zip(names, order):
            audio.write_wav(output / name, *pair[source])
        record = {"trial": number, "kind": kind, "domain": item["domain"],
                  "excerpt": item["excerpt"],
                  "systems": [item["systems"][i] for i in order]}
        shown = {"trial": number, "kind": kind, "domain": item["domain"], "files": names}
        if kind == "abx":
            x = rng.randrange(2)
            shown["x"] = f"trial{number:03d}_X.wav"
            audio.write_wav(output / shown["x"], *pair[order[x]])
            record["x"] = "AB"[x]
        public.append(shown)
        key.append(record)
    (output / "session.json").write_text(json.dumps(public, indent=1), encoding="utf-8")
    (output / "key.json").write_text(json.dumps(key, indent=1), encoding="utf-8")
    (output / "index.html").write_text(page(public), encoding="utf-8")


def page(trials):
    """A self-contained player. It holds no information about which file is which."""
    rows = []
    for t in trials:
        players = "".join(
            f"<p>{label} <audio controls preload='none' src='{name}'></audio></p>"
            for label, name in zip("ABX", t["files"] + ([t["x"]] if "x" in t else [])))
        question = "X is" if t["kind"] == "abx" else "Closer to a real organ"
        rows.append(f"<h3>{t['trial']}. {t['domain']}</h3>{players}<p>{question} "
                    f"<select data-t='{t['trial']}'><option></option><option>A</option>"
                    "<option>B</option></select></p>")
    return ("<!DOCTYPE html><meta charset='utf-8'><title>Blind listening</title>"
            "<p>Name: <input id='who'></p>"
            f"<p>For preference trials judge: {', '.join(QUALITIES)}.</p>"
            + "".join(rows) +
            "<p><button onclick=\"const a={};document.querySelectorAll('select')"
            ".forEach(s=>{if(s.value)a[s.dataset.t]=s.value});"
            "const l=document.createElement('a');l.download='answers.json';"
            "l.href=URL.createObjectURL(new Blob([JSON.stringify("
            "{listener:document.getElementById('who').value,answers:a})]));l.click()\">"
            "Save answers</button></p>")


def score(key, responses):
    groups = {}
    for response in responses:
        listener = response.get("listener") or "unnamed"
        for trial in key:
            answer = response["answers"].get(str(trial["trial"]))
            if answer not in ("A", "B"):
                continue
            comparison = " vs ".join(sorted(trial["systems"]))
            base = (trial["kind"], trial["domain"], comparison)
            if trial["kind"] == "abx":
                hit = answer == trial["x"]
            else:
                chosen = trial["systems"]["AB".index(answer)]
                # Count choices of the alphabetically first system.
                hit = chosen == sorted(trial["systems"])[0]
            for scope in ("all", f"listener {listener}", f"excerpt {trial['excerpt']}"):
                cell = groups.setdefault((*base, scope), [0, 0])
                cell[0] += hit
                cell[1] += 1
    rows = []
    for (kind, domain, comparison, scope), (hits, total) in sorted(groups.items()):
        low, high = wilson(hits, total)
        p = binomial_p(hits, total)
        if kind == "preference":
            p = min(1.0, 2 * min(p, binomial_p(total - hits, total)))
        rows.append({"kind": kind, "domain": domain, "comparison": comparison, "scope": scope,
                     "counted": hits, "trials": total, "proportion": hits / total,
                     "interval_95": [low, high], "p_value": p})
    return {
        "rows": rows,
        "notes": ["Repeated trials from one listener are not independent; read the "
                  "per-listener and per-excerpt rows with the pooled one.",
                  "Not detecting a difference is not evidence of equivalence.",
                  "Physical equivalence is unverified without hardware comparisons."],
    }


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    build = sub.add_parser("make")
    build.add_argument("items")
    build.add_argument("output")
    build.add_argument("--repeats", type=int, default=2)
    build.add_argument("--seed", type=int, help="for reproducible sessions only")
    marks = sub.add_parser("score")
    marks.add_argument("key")
    marks.add_argument("answers", nargs="+")
    args = parser.parse_args(argv)

    def load(path):
        return json.loads(pathlib.Path(path).read_text(encoding="utf-8"))

    if args.command == "make":
        make(load(args.items), args.output, args.repeats, args.seed)
    else:
        print(json.dumps(score(load(args.key), [load(p) for p in args.answers]), indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
