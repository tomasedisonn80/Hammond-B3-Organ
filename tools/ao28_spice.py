#!/usr/bin/env python3
"""Simulate the AO-28 netlist in ngspice and write the reference for the C++ model.

The netlist is written out here independently of src/dsp/Ao28Circuit.h; keep the
two in step. Needs ngspice and numpy:

    python3 tools/ao28_spice.py data/ao28/spice-reference.txt
"""
import math
import pathlib
import subprocess
import sys
import tempfile

import numpy as np

# frequency (Hz), input peak (V), expression
CASES = [
    (100, 0.02, 1.0), (1000, 0.02, 1.0), (5000, 0.02, 1.0),
    (100, 0.02, 0.0), (1000, 0.02, 0.0), (5000, 0.02, 0.0),
    (1000, 0.02, 0.5), (220, 0.15, 1.0), (1000, 0.2, 1.0),
    (440, 0.15, 0.6), (80, 0.1, 0.3),
]
HARMONICS = 5


def valve(name, grid, plate, cathode, mu, ex, kg1, kp, kvb):
    vgk = f"(v({grid})-v({cathode}))"
    vpk = f"max(v({plate})-v({cathode}),1e-3)"
    e1 = (f"{vpk}/{kp}*ln(1+exp({kp}*(1/{mu}+{vgk}/sqrt({kvb}+{vpk}*{vpk}))))")
    gp = f"(ln(1+exp(10*{vgk}))/10)"
    return (f"Bp{name} {plate} {cathode} I=2*pwr(max({e1},1e-20),{ex})/{kg1}\n"
            f"Bg{name} {grid} {cathode} I=6e-4*{gp}*sqrt({gp})\n")


def supply(idle):
    """The B+ network, in volts of change from idle (nodes d*).

    idle holds the standing current of each rail in amps, or None for the ideal
    rails used to find it.
    """
    if idle is None:
        return "Vb bp 0 280\nVbo bo 0 290\n"
    return f"""Bb bp 0 V=280+v(d3)
Bbo bo 0 V=290+v(d2)
Brect d0 0 I=v(d0)/1200
C40a d0 0 40u
R91 d0 d1 900
C40b d1 0 40u
R94 d1 d2 2350
C30 d2 0 30u
R96 d2 d3 4700
C10 d3 0 10u
R97 d1 d4 4500
C50 d4 0 50u
Rbleed d4 0 9030
Bd3 d3 0 I=(2*v(bp)-v(p1)-v(p2))/330k-({idle[0]:.12e})
Bd2 d2 0 I=-(i(Lpri)+(v(w)-v(bo))/15k+(pwr(v(flux)+0.35,7)-pow(0.35,7)-7*pow(0.35,6)*v(flux))/20)-({idle[1]:.12e})
"""


def netlist(freq, volts, u, out, idle):
    share = u * u  # rotor share on the LOUD stator
    loud = 0.5e-12 + 180e-12 * share
    soft = 0.5e-12 + 180e-12 * (1 - share)
    stop = 0.4 + 10 / freq
    if idle is None:
        control = f"op\nlet a = -i(Vb)\nlet b = -i(Vbo)\nwrdata {out} a b"
    else:
        control = (f"tran {1 / (freq * 512)} {stop} {0.4 - 2 / freq} "
                   f"{min(1 / (freq * 512), 2e-6)}\n"
                   f"let primary = v(p3)-v(d2)\nlinearize primary\n"
                   f"wrdata {out} primary")
    return f"""AO-28 reconstruction
Vin in 0 SIN(0 {volts} {freq})
{supply(idle)}Vbias kb 0 1.7
R6 in g1 47k
R27 g1 0 1.8meg
R29 bp p1 330k
C16 p1 a 0.033u
Cloud a g2 {loud}
C18 a n1 220p
R30 a n1 1.8meg
R31 n1 b1 68k
C19 b1 0 2.2n
C20 n1 n2 220p
R32 n1 n2 1.8meg
R33 n2 b2 68k
C21 b2 0 1n
R34 n2 0 15meg
Csoft n2 g2 {soft}
R35 g2 0 3.3meg
C22 g3 g2 50p
R36 bp p2 330k
C23 p2 g3 0.033u
R37 g3 0 538.5k
Rtone g3 t 400k
C25 t 0 1n
R42 k3 0 1.2k
C26 k3 0 30u
Rpri p3 w 500
Lpri w bo 20
Rload w bo 15k
Cw p3 0 500p
* T3 core saturation: flux is the integral of the primary voltage.
Bflux 0 flux I=v(w)-v(bo)
Cflux flux 0 1
Rflux flux 0 1g
Bsat w bo I=(pwr(v(flux)/1.0+0.35,7)-pow(0.35,7)-7*pow(0.35,6)*v(flux))*1.0/20
{valve(1, 'g1', 'p1', 'kb', 100, 1.4, 1060, 600, 300)}
{valve(2, 'g2', 'p2', 'kb', 100, 1.4, 1060, 600, 300)}
{valve(3, 'g3', 'p3', 'k3', 16.8, 1.36, 1300, 300, 300)}
.options reltol=1e-5 method=trap
.control
{control}
.endc
.end
"""


def simulate(freq, volts, u, work):
    deck, out = work / "deck.cir", work / "out.txt"
    deck.write_text(netlist(freq, volts, u, out, None))
    subprocess.run(["ngspice", "-b", str(deck)], check=True, capture_output=True)
    idle = np.atleast_1d(np.loadtxt(out).ravel())[[1, 3]]
    deck.write_text(netlist(freq, volts, u, out, idle))
    subprocess.run(["ngspice", "-b", str(deck)], check=True, capture_output=True)
    t, v = np.loadtxt(out, unpack=True)[:2]
    # Ten whole cycles starting at 0.4 s.
    grid = 0.4 + np.arange(5120) / (freq * 512)
    y = np.interp(grid, t, v)
    return [2 * np.mean(y * np.exp(-2j * math.pi * freq * h * grid))
            for h in range(1, HARMONICS + 1)]


def main():
    lines = ["# AO-28 ngspice reference from tools/ao28_spice.py",
             "# freq volts expression then re,im of harmonics 1-5 (V, cosine phase, t=0)"]
    with tempfile.TemporaryDirectory() as tmp:
        for case in CASES:
            values = simulate(*case, pathlib.Path(tmp))
            lines.append(" ".join([f"{x:g}" for x in case] +
                                  [f"{p:.8e}" for z in values for p in (z.real, z.imag)]))
            print(lines[-1][:60], flush=True)
    pathlib.Path(sys.argv[1]).write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
