#!/usr/bin/env python3
"""Simulate the Leslie 122 and 147 netlists in ngspice and write the reference
for the C++ model.

The netlists are written out here independently of src/dsp/LeslieCircuit.h;
keep the two in step. Needs ngspice and numpy:

    python3 tools/leslie_spice.py data/leslie/spice-reference.txt
"""
import math
import pathlib
import subprocess
import sys
import tempfile

import numpy as np

# model, frequency (Hz), console signal peak (V; differential on the 122).
# The last cases of each model drive the 6550s far into clipping.
CASES = [
    (model, freq, volts)
    for model in (122, 147)
    for freq, volts in [(100, 0.2), (800, 0.2), (3000, 0.2), (100, 3.0), (1000, 3.0),
                        (100, 10.0), (440, 10.0), (2000, 10.0), (440, 25.0)]
]
HARMONICS = 7
PERIOD_POINTS = 1024


def triode(n, grid, plate, cathode):
    vgk = f"(v({grid})-v({cathode}))"
    vpk = f"max(v({plate})-v({cathode}),1e-3)"
    e1 = f"{vpk}/84*ln(1+exp(84*(1/21.5+{vgk}/sqrt(300+{vpk}*{vpk}))))"
    gp = f"(ln(1+exp(10*{vgk}))/10)"
    return (f"Bp{n} {plate} {cathode} I=2*pwr(max({e1},1e-20),1.3)/1180\n"
            f"Bg{n} {grid} {cathode} I=6e-4*{gp}*sqrt({gp})\n")


def tetrode(n, grid, plate, screen, cathode):
    vgk = f"(v({grid})-v({cathode}))"
    vpk = f"(v({plate})-v({cathode}))"
    vsk = f"max(v({screen})-v({cathode}),1)"
    e1 = f"{vsk}/60*ln(1+exp(60*(1/7.9+{vgk}/{vsk})))"
    gp = f"(ln(1+exp(10*{vgk}))/10)"
    s = f"max({vgk}+{vsk}/7.9,0)"
    return (f"Bp{n} {plate} {cathode} I=2*pwr(max({e1},1e-20),1.35)/890*atan({vpk}/24)\n"
            f"Bg{n} {grid} {cathode} I=2e-3*{gp}*sqrt({gp})\n"
            f"Bs{n} {screen} {cathode} I=pwr({s},1.35)/4800\n")


def transformer(model):
    half, turns, ratio = 15.0, 10.155, 0.1
    windings = [("Lp1", "p1", "b", half), ("Lp2", "b", "p2", half),
                ("Lsec", "sec", "0", half / turns ** 2)]
    if model == 147:
        windings += [("Lk1", "ko", "k1", half * ratio ** 2),
                     ("Lk2", "k2", "ko", half * ratio ** 2)]
    text = "".join(f"{n} {a} {c} {h}\n" for n, a, c, h in windings)
    for i, first in enumerate(windings):
        for second in windings[i + 1:]:
            text += f"K{first[0]}{second[0]} {first[0]} {second[0]} 0.998\n"
    return text


def netlist(model, freq, volts, out):
    if model == 122:
        front = f"""Vp ep 0 SIN(0 {volts / 2} {freq})
Vn en 0 SIN(0 {-volts / 2} {freq})
Rsp ep in1 10k
Rsn en in2 10k
Rvol in1 in2 100k
C6 in1 g1 0.015u
C8 in2 g2 0.015u
C7 g1 g2 0.001u
Rg1 g1 0 1meg
Rg2 g2 0 1meg
Rf1 p1 f1 220k
Rf2 p2 f2 220k
Cf1 f1 o1 0.01u
Cf2 f2 o2 0.01u
"""
        k1 = k2 = "ko"
    else:
        front = f"""Vp ep 0 SIN(0 {volts} {freq})
Rsp ep in1 10k
C6 in1 g1 0.02u
Rg1 g1 0 1meg
Cpi d1 fb 0.05u
Rpa fb g2 470k
Rpb g2 0 33k
"""
        k1, k2 = "k1", "k2"
    period = 1 / freq
    stop = math.ceil(0.5 / period) * period + 4 * period
    step = min(period / 1024, 2e-6)
    return f"""Leslie {model} reconstruction
{front}Vb supply 0 455
Rsupply supply b 200
Cb b 0 80u
Rreg b reg 100
Vreg reg sc 105
Cs sc 0 10u
Rkd kd 0 1k
Rd1 b d1 47k
Rd2 b d2 47k
Cc1 d1 o1 0.1u
Cc2 d2 o2 0.1u
Ro1 o1 0 270k
Ro2 o2 0 270k
Rk ko 0 150
Ck ko 0 200u
C16a h 0 7.8u
C16b w 0 12.5u
Rt sec h 16
Rw w 0 16
L2 sec h 3.2m
L3 sec w 5.2m
{transformer(model)}{triode(1, 'g1', 'd1', 'kd')}{triode(2, 'g2', 'd2', 'kd')}{tetrode(3, 'o1', 'p1', 'sc', k1)}{tetrode(4, 'o2', 'p2', 'sc', k2)}
.options reltol=1e-4 method=trap
.control
tran {period / 512} {stop} {stop - 2 * period} {step}
linearize v(sec) v(h) v(w)
wrdata {out} v(sec) v(h) v(w)
.endc
.end
"""


def harmonics(t, y, freq):
    start = t[-1] - 1 / freq
    grid = start + np.arange(PERIOD_POINTS) / (PERIOD_POINTS * freq)
    v = np.interp(grid, t, y)
    # Phase is referred to the source, which starts at t = 0.
    return [2 / PERIOD_POINTS * np.sum(v * np.exp(-2j * math.pi * freq * h * grid))
            for h in range(1, HARMONICS + 1)]


def main():
    lines = ["# model Hz peak_V, then re/im of harmonics 1..7 of the treble load,",
             "# then of the bass load"]
    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        for model, freq, volts in CASES:
            out = tmp / "out.txt"
            out.unlink(missing_ok=True)
            (tmp / "amp.cir").write_text(netlist(model, freq, volts, out))
            run = subprocess.run(["ngspice", "-b", str(tmp / "amp.cir")],
                                 capture_output=True, text=True)
            if not out.exists():
                sys.exit(run.stdout + run.stderr)
            data = np.loadtxt(out)
            t, sec, h, w = data[:, 0], data[:, 1], data[:, 3], data[:, 5]
            values = harmonics(t, sec - h, freq) + harmonics(t, w, freq)
            lines.append(f"{model} {freq} {volts} " +
                         " ".join(f"{z.real:.8g} {z.imag:.8g}" for z in values))
            print(model, freq, volts, "treble", abs(values[0]), "bass", abs(values[HARMONICS]),
                  flush=True)
    pathlib.Path(sys.argv[1]).write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
