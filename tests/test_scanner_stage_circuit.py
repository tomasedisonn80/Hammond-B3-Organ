"""The production scanner stage against the independent circuit simulation.

The reference solves the passive line by nodal analysis and applies the rotor's
terminal maps to the steady-state tap voltages, sharing no code with the runtime.
"""

import math
import os
from pathlib import Path
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from compile_scanner_line import load_profile  # noqa: E402
from scanner_ac_reference import prepare_network, solve_ac  # noqa: E402

PROBE = os.environ.get("HAMMOND_SCANNER_STAGE_PROBE_EXECUTABLE")
MODES = ("V1", "V2", "V3", "C1", "C2", "C3")
DEPTHS = ((1, 2, 3, 4, 5, 6, 7, 8, 9),
          (1, 2, 3, 5, 7, 9, 11, 12, 13),
          (1, 2, 4, 7, 10, 13, 16, 18, 19))
TRAVERSAL = (0, 1, 2, 3, 4, 5, 6, 7, 8, 7, 6, 5, 4, 3, 2, 1)
RECOVERY_GAIN = 95.0 / 68.0
SCAN_HZ = 412.0 / 60.0


def reference(taps, mode, hz, rate, frame):
    position = (frame * SCAN_HZ / rate % 1.0) * 16.0
    index = int(position)
    blend = position - index
    depth = DEPTHS[mode % 3]
    first = taps[depth[TRAVERSAL[index]] - 1]
    second = taps[depth[TRAVERSAL[(index + 1) % 16]] - 1]
    angle = 2.0 * math.pi * hz * frame / rate
    transfer = (1.0 - blend) * first + blend * second
    return RECOVERY_GAIN * (transfer * complex(math.cos(angle), math.sin(angle))).imag


@unittest.skipUnless(PROBE, "scanner stage probe not built")
class ScannerStageCircuit(unittest.TestCase):
    def test_all_six_settings_match_the_circuit(self):
        network = prepare_network(load_profile(ROOT / "data/scanner/atlas-late-b3-nominal-v1.json"))
        cases = [(48000, hz) for hz in (65.4, 440.0, 1000.0, 2500.0, 5000.0)]
        cases += [(44100, 1000.0), (96000, 5000.0)]
        for rate, hz in cases:
            # The line takes its input as linear between samples.
            droop = 1.0 - (math.sin(math.pi * hz / rate) / (math.pi * hz / rate)) ** 2
            for mode, name in enumerate(MODES):
                with self.subTest(rate=rate, hz=hz, mode=name):
                    response = solve_ac(network, "vibrato" if name[0] == "V" else "chorus", hz)
                    taps = response["taps"]
                    settle = rate // 20
                    frames = settle + rate // 4  # more than one scanner revolution
                    output = subprocess.run(
                        [PROBE, str(rate), str(mode), str(hz), str(frames)],
                        check=True, capture_output=True, text=True).stdout.split()
                    self.assertEqual(len(output), frames)
                    error = math.sqrt(sum(
                        (float(output[n]) - reference(taps, mode, hz, rate, n)) ** 2
                        for n in range(settle, frames)) / (frames - settle))
                    limit = 0.003 + 1.5 * droop
                    if os.environ.get("HAMMOND_SCANNER_STAGE_REPORT"):
                        print(rate, hz, name, f"{error:.5f}", f"limit {limit:.5f}")
                    self.assertLess(error, limit)


if __name__ == "__main__":
    unittest.main()
