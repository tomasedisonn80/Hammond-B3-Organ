#!/usr/bin/env python3
"""Measure the production scanner stage on steady sines (no Leslie in the path).

Usage: measure_scanner.py PROBE [RATE]
Level is RMS relative to the input sine (dB); AM is the peak-to-peak envelope
(dB); FM is the peak instantaneous frequency deviation in cents.
"""
import math
import subprocess
import sys

import numpy as np

probe, rate = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 48000
for hz in (110, 220, 440, 1000, 2000, 4000, 5500):
    for mode, name in enumerate(("V1", "V2", "V3", "C1", "C2", "C3")):
        n = rate * 2
        x = np.array(subprocess.run([probe, str(rate), str(mode), str(hz), str(n)],
                     check=True, capture_output=True, text=True).stdout.split(), float)
        x = x[rate // 5:]
        spectrum = np.fft.fft(x)
        f = np.fft.fftfreq(x.size, 1 / rate)
        # Analytic signal around the carrier only.
        z = np.fft.ifft(np.where((f > 0) & (f < 2 * hz), 2 * spectrum, 0))[2000:-2000]
        env = np.abs(z)
        inst = np.diff(np.unwrap(np.angle(z))) * rate / (2 * math.pi)
        inst = np.convolve(inst, np.ones(241) / 241, "valid")
        level = 20 * math.log10(np.sqrt(np.mean(x ** 2)) * math.sqrt(2))
        am = 20 * math.log10(np.percentile(env, 99) / max(np.percentile(env, 1), 1e-9))
        fm = 1200 * math.log2(max(np.percentile(np.abs(inst - hz), 99) + hz, 1) / hz)
        print(f"{hz:5d} {name} level {level:6.2f} dB  AM {am:5.1f} dB  FM {fm:6.1f} ct")
