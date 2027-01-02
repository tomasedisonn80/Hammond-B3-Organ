"""Calibration analyses against synthetic signals with known answers."""

import copy
import json
import math
import pathlib
import random
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import listening_test  # noqa: E402
import render_suite  # noqa: E402
import validate_measurement_profile as profiles  # noqa: E402
from calibration import analysis, audio, compare  # noqa: E402

RATE = 8000


def sine(frequency, seconds=1.0, amplitude=0.5):
    return [amplitude * math.sin(2 * math.pi * frequency * i / RATE)
            for i in range(int(seconds * RATE))]


class Audio(unittest.TestCase):
    def test_wav_round_trip_and_levels(self):
        with tempfile.TemporaryDirectory() as folder:
            path = pathlib.Path(folder) / "a.wav"
            audio.write_wav(path, RATE, [sine(440), sine(440)])
            rate, channels = audio.read_wav(path)
        result = audio.levels(rate, channels)
        self.assertEqual((rate, len(channels)), (RATE, 2))
        self.assertAlmostEqual(result["sample_peak_dbfs"], -6.02, delta=0.05)
        self.assertAlmostEqual(result["rms_dbfs"], -9.03, delta=0.02)
        self.assertAlmostEqual(result["stereo_correlation"], 1.0, places=6)

    def test_loudness_reference_and_matching(self):
        # BS.1770: a full-scale 997 Hz sine in one channel reads -3.01 LUFS.
        rate = 48000
        tone = [math.sin(2 * math.pi * 997 * i / rate) for i in range(rate)]
        self.assertAlmostEqual(audio.loudness(rate, [tone]), -3.01, delta=0.05)
        scaled, _ = compare.level_match(rate, [tone], -23.0)
        self.assertAlmostEqual(audio.loudness(rate, scaled), -23.0, delta=0.1)
        self.assertIsNone(audio.loudness(rate, [[0.0] * rate]))

    def test_true_peak_sees_between_samples(self):
        samples = [math.sin(math.pi / 2 * i + math.pi / 4) for i in range(256)]
        self.assertAlmostEqual(audio.peak(samples), math.sqrt(0.5), places=6)
        self.assertAlmostEqual(audio.true_peak(samples), 1.0, delta=0.02)


class Analyses(unittest.TestCase):
    def test_harmonics_and_peaks(self):
        signal = [a + b for a, b in zip(sine(200), sine(600, amplitude=0.05))]
        result = analysis.harmonics(signal, RATE, 200)
        self.assertAlmostEqual(result["thd_percent"], 10.0, delta=0.1)
        self.assertAlmostEqual(analysis.peaks(signal, RATE)[0][0], 200, delta=0.1)

    def test_intermodulation(self):
        signal = [a + b + c for a, b, c in
                  zip(sine(1000), sine(1100), sine(100, amplitude=0.005))]
        self.assertAlmostEqual(analysis.intermodulation(signal, RATE, 1000, 1100)["f2-f1"],
                               -40.0, delta=0.1)

    def test_percussion_decay(self):
        signal = [v * 10 ** (-i / RATE) for i, v in enumerate(sine(800, 1.5))]
        result = analysis.percussion_decay(signal, RATE, 800)
        self.assertAlmostEqual(result["seconds_per_20db"], 1.0, delta=0.03)

    def test_modulation(self):
        phase, signal = 0.0, []
        for i in range(3 * RATE):
            wobble = math.sin(2 * math.pi * 6.0 * i / RATE)
            phase += 2 * math.pi * (1000 + 10 * wobble) / RATE
            signal.append(0.4 * (1 + 0.2 * wobble) * math.sin(phase))
        result = analysis.modulation(signal, RATE, 1000)
        self.assertAlmostEqual(result["rate_hz"], 6.0, delta=0.06)
        self.assertAlmostEqual(result["am_depth"], 0.2, delta=0.01)
        self.assertAlmostEqual(result["fm_peak_to_peak_cents"], 34.6, delta=1.5)

    def test_rotor_transition(self):
        phase, signal = 0.0, []
        for i in range(8 * RATE):
            rate = 1.0 if i < 3 * RATE else min(6.0, 1.0 + 2.5 * (i / RATE - 3.0))
            phase += 2 * math.pi * rate / RATE
            signal.append((0.4 + 0.2 * math.sin(phase)) * math.sin(2 * math.pi * i / 8))
        result = analysis.rotor_transition(signal, RATE, 1000)
        self.assertAlmostEqual(result["initial_rate_hz"], 1.0, delta=0.15)
        self.assertAlmostEqual(result["final_rate_hz"], 6.0, delta=0.15)
        self.assertTrue(2.5 < result["t10_s"] <= result["t90_s"] < 6.0)

    def test_impulse_alignment_and_gain(self):
        ir = [0.0] * RATE
        ir[100], ir[140] = 1.0, 0.25
        result = analysis.impulse_response(ir, RATE)
        self.assertEqual([a["after_direct_ms"] for a in result["arrivals"]], [0.0, 5.0])
        noise = random.Random(1)
        reference = [noise.uniform(-0.5, 0.5) for _ in range(4000)]
        delayed = [0.0] * 7 + reference[:-7]
        lag, correlation = analysis.best_alignment(reference, delayed, 50)
        self.assertEqual(lag, 7)
        self.assertGreater(correlation, 0.999)
        row = analysis.gain_phase(sine(300), sine(300, amplitude=0.25), RATE, [300])[0]
        self.assertAlmostEqual(row["gain_db"], -6.02, delta=0.01)


class Profiles(unittest.TestCase):
    def setUp(self):
        path = ROOT / "data/profiles/calibration/synthetic-example-v1.json"
        self.profile = json.loads(path.read_text(encoding="utf-8"))

    def rejected(self, change):
        profile = copy.deepcopy(self.profile)
        change(profile)
        with self.assertRaises(profiles.DataError):
            profiles.validate(profile)

    def test_admission_rules(self):
        profiles.validate(self.profile)
        self.rejected(lambda p: p["quantities"][0].update(evidence="hardware_measurement"))
        self.rejected(lambda p: p["quantities"][0].update(datasets=["check"]))
        self.rejected(lambda p: p["datasets"][1].update(session_id="synthetic-session-1"))
        self.rejected(lambda p: p["datasets"][1].update(files=p["datasets"][0]["files"]))
        self.rejected(lambda p: p["datasets"].pop())
        self.rejected(lambda p: p["instrument"].pop("mains"))


class Listening(unittest.TestCase):
    def test_statistics(self):
        self.assertAlmostEqual(listening_test.binomial_p(12, 16), 0.0384, places=4)
        low, high = listening_test.wilson(8, 16)
        self.assertTrue(0.27 < low < 0.29 and 0.71 < high < 0.73)

    def test_session_is_blind_matched_and_scorable(self):
        with tempfile.TemporaryDirectory() as folder:
            folder = pathlib.Path(folder)
            for name, level in (("a", 0.5), ("b", 0.2)):
                audio.write_wav(folder / f"{name}.wav", RATE, [sine(440, 0.5, level)])
            items = [{"excerpt": "one", "a": str(folder / "a.wav"), "b": str(folder / "b.wav"),
                      "domain": "dry", "systems": ["original", "improved"]}]
            listening_test.make(items, folder / "out", repeats=2, seed=3)
            key = json.loads((folder / "out/key.json").read_text())
            public = (folder / "out/session.json").read_text() + (folder / "out/index.html").read_text()
            self.assertNotIn("improved", public)
            loud = [audio.loudness(*audio.read_wav(folder / f"out/trial001_{s}.wav")) for s in "AB"]
            self.assertLess(abs(loud[0] - loud[1]), 0.1)
        answers = {str(t["trial"]): t.get("x", "A") for t in key}
        result = listening_test.score(key, [{"listener": "x", "answers": answers}])
        pooled = [r for r in result["rows"] if r["kind"] == "abx" and r["scope"] == "all"][0]
        self.assertEqual((pooled["counted"], pooled["trials"]), (2, 2))


class Suite(unittest.TestCase):
    def test_fifty_deterministic_cases(self):
        cases = render_suite.build_cases()
        self.assertEqual(len(cases), 50)
        self.assertEqual(len({c["name"] for c in cases}), 50)
        for case in cases:
            for variant in case["variants"]:
                self.assertEqual(render_suite.script_text(case, variant),
                                 render_suite.script_text(case, variant))
            self.assertTrue(all(0 <= t < case["length"] for t, _ in case["events"]), case["name"])
            self.assertTrue(0 <= case["window"][0] < case["window"][1], case["name"])


if __name__ == "__main__":
    unittest.main()
