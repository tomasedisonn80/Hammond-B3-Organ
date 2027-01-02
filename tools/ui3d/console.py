"""The organ console: geometry for the play screen and every pose of its moving parts.

    python console.py --preview out.png            quick look at the console being played

passes.py renders every pose from here and packs the result for the editor.

Dimensions are in millimetres, taken from photographs of B-3 and C-3 consoles and
from a 23 mm key pitch. The pedalboard sits closer to the keys than on the real
organ so that one window can show the whole instrument.
"""
import argparse
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402

import b3scene as b  # noqa: E402
from b3scene import M, bevel, box, extrude, fit_text, group, lathe, mat, screw, solid, text  # noqa: E402

PITCH = 23.0
KEY_LEN, SHARP_LEN = 142.0, 92.0
WHITES = 43                                    # seven preset naturals, then C2..C7
LEFT = -WHITES * PITCH / 2
UPPER = (152.0, 64.0)                          # front edge y, top z of the upper white keys
LOWER = (0.0, 0.0)
TRAVEL = math.radians(2.05)                    # key dip, about a pivot behind the keyboard
PIVOT = 262.0
BLACK = {1: -2.4, 3: 2.4, 6: -3.2, 8: 0.0, 10: 3.2}
NATURAL = [0, 2, 4, 5, 7, 9, 11]

PANEL_Y0, PANEL_Z0 = UPPER[0] + KEY_LEN + 5, UPPER[1] + 5
PANEL_TILT = math.radians(13)
PANEL_LEN = 112.0
BAR_PITCH, BAR_STEP = 16.4, 8.1
GROUP_GAP = 15.0
PEDAL_Z, PEDAL_Y = -292.0, -40.0


def camera():
    return b.camera((0.0, -1.000, 1.420), (0.0, 0.1370, -0.0200), lens=52.5)


# ----------------------------------------------------------------- key action
def key_layout():
    """(semitone from the lowest preset key, is_black, x of key centre) for 73 keys."""
    out = []
    for n in range(73):
        octave, pc = divmod(n, 12)
        if pc in BLACK:
            boundary = octave * 7 + {1: 1, 3: 2, 6: 4, 8: 5, 10: 6}[pc]
            out.append((n, True, LEFT + boundary * PITCH + BLACK[pc]))
        else:
            out.append((n, False, LEFT + (octave * 7 + NATURAL.index(pc) + 0.5) * PITCH))
    return out


def white_key(name, x_center, left_cut, right_cut, material, at, parent):
    w, r = (PITCH - 0.9) / 2, SHARP_LEN
    y1 = KEY_LEN - r
    pts = [(-w, 0), (w, 0), (w, y1), (w - right_cut, y1), (w - right_cut, KEY_LEN),
           (-w + left_cut, KEY_LEN), (-w + left_cut, y1), (-w, y1)]
    if right_cut == 0:
        pts.pop(3), pts.pop(2)
        pts.insert(2, (w, KEY_LEN))
    if left_cut == 0:
        pts = [p for p in pts if p != (-w, y1)]
    o = extrude(name, [(px, py - PIVOT) for px, py in pts], 21.0, material, "XY", 1.15, 4,
                (x_center, at[0] + PIVOT, at[1] - 21.0), parent)
    return o


def sharp_key(name, x_center, material, at, parent, tall=0.0, width=11.4):
    top, h0, y0, y1 = 11.5 + tall, -10.0, KEY_LEN - SHARP_LEN + 1.5, KEY_LEN + 4
    wb, wt = width / 2, width / 2 - 1.15
    y0, y1 = y0 - PIVOT, y1 - PIVOT
    v = [(-wb, y0, h0), (wb, y0, h0), (wb, y1, h0), (-wb, y1, h0),
         (-wb, y0 + 0.6, 0.5), (wb, y0 + 0.6, 0.5), (wb, y1, 0.5), (-wb, y1, 0.5),
         (-wt, y0 + 7.0, top), (wt, y0 + 7.0, top), (wt, y1, top - 0.6), (-wt, y1, top - 0.6)]
    f = [(3, 2, 1, 0), (8, 9, 10, 11), (0, 1, 5, 4), (4, 5, 9, 8), (1, 2, 6, 5), (5, 6, 10, 9),
         (2, 3, 7, 6), (6, 7, 11, 10), (3, 0, 4, 7), (7, 4, 8, 11)]
    return solid(name, v, f, material, 1.25, 4, (x_center, at[0] + PIVOT, at[1]), parent)


PRESETS = [
    ["CANCEL", "STOPPED\nFLUTE", "DULCIANA", "FRENCH\nHORN", "SALICIONAL", "FLUTES\n8' & 4'",
     "OBOE\nHORN", "DIAPASON", "TRUMPET", "FULL SWELL", "DRAWBARS", "DRAWBARS"],
    ["CANCEL", "CELLO", "FLUTE &\nSTRING", "CLARINET", "GAMBA &\nFLUTE", "GREAT\nNO REEDS",
     "OPEN\nDIAPASON", "FULL GREAT", "TIBIA\nCLAUSA", "GREAT\nWITH 16'", "DRAWBARS", "DRAWBARS"],
]


def manual(which, at, parts):
    """One keyboard with its preset octave. Keys register as key.<manual>.<n>."""
    parent = group(f"manual{which}")
    for n, black, x in key_layout():
        pc, preset = n % 12, n < 12
        name = f"key.{which}.{n}"
        if black:
            k = sharp_key(name, x, "ivory" if preset else "bakelite", at, parent,
                          tall=3.0 if preset else 0.0, width=13.2 if preset else 11.4)
            if preset:
                box("strip", (9.4, 58, 0.5), (0, KEY_LEN - 40 - PIVOT, 14.15), "bakelite", 0.2, parent=k)
                label = PRESETS[which][n].replace("\n", " ")
                fit_text(label, (0, KEY_LEN - 40 - PIVOT, 14.72), 52, 5.4, "whitefill",
                         font="routed-gothic-narrow", rot=(0, 0, math.pi / 2), parent=k, weight=0.14)
                text(str([0, 1, 0, 3, 0, 0, 6, 0, 8, 0, 10][n]), (0, KEY_LEN - 75.5 - PIVOT, 14.6), 5.0, "ink",
                     rot=(0, 0, math.pi / 2), parent=k, weight=0.16)
        else:
            left = right = 0.0
            edge = x - PITCH / 2
            for m, blk, bx in key_layout():
                if blk and abs(bx - x) < PITCH:
                    clear = 6.6 if m >= 12 else 7.5
                    if bx < x:
                        left = max(0.0, bx + clear - edge)
                    else:
                        right = max(0.0, edge + PITCH - (bx - clear))
            k = white_key(name, x, max(0.0, left - 0.45), max(0.0, right - 0.45),
                          "bakelite" if preset else "ivory", at, parent)
            if preset:
                label = PRESETS[which][n]
                fit_text(label, (0, 27.5 - PIVOT, 21.05), 37, 5.6 if "\n" not in label else 5.0, "whitefill",
                         font="routed-gothic-narrow", rot=(0, 0, math.pi / 2), parent=k, line=0.95, weight=0.14)
                text(str([0, 0, 2, 0, 4, 5, 0, 7, 0, 9, 0, 11][n]), (0, 4.6 - PIVOT, 21.05), 4.6, "whitefill",
                     rot=(0, 0, math.pi / 2), parent=k, weight=0.12)
        parts[name] = k
    # Key bed, and the walnut blocks that close the ends of the keyboard.
    y, z = at
    box("bed", (WHITES * PITCH + 4, KEY_LEN + 30, 4), (0, y + KEY_LEN / 2 + 22, z - 34), "void")
    box("backfelt", (WHITES * PITCH, 3, 15), (0, y + KEY_LEN + 2.5, z - 13), "felt")
    for s in (-1, 1):
        box("endblock", (47, KEY_LEN + 6, 34), (s * (WHITES * PITCH / 2 + 24.3), y + KEY_LEN / 2 + 3, z - 26),
            "walnut_y", 2.2, 4)


def press(parts, names, amount=1.0):
    for n in names:
        parts[n].rotation_euler[0] = TRAVEL * amount


# ------------------------------------------------------------------- drawbars
WHITE_BARS, BROWN_BARS = (2, 3, 5, 8), (0, 1)
FOOT = ["16'", "5\u2153'", "8'", "4'", "2\u2154'", "2'", "1\u2157'", "1\u2153'", "1'"]


def bar_layout():
    """(group, index, x) for upper A, upper B, pedals, lower A, lower B, left to right."""
    sizes = [9, 9, 2, 9, 9]
    total = (sum(sizes) - 1) * BAR_PITCH + GROUP_GAP * 4
    x = -total / 2 - 4.0
    out = []
    for g, n in enumerate(sizes):
        for i in range(n):
            out.append((g, i, x))
            x += BAR_PITCH
        x += GROUP_GAP
    return out


def drawbar(name, x, g, i, panel, parts):
    if g == 2:
        color, foot = "brown", ["16'", "8'"][i]
    else:
        color = "brown" if i in BROWN_BARS else "tablet" if i in WHITE_BARS else "bakelite"
        foot = FOOT[i]
    dark = color == "tablet"
    o = group(name, (x, 0, 0), panel)
    o["rest"] = (x, PANEL_LEN - 24.0, 0.0)
    box("stalk", (11.2, 76, 4.2), (0, 38 + 9, 3.0), color, 0.7, 2, parent=o)
    # Knob: a flat front carrying the footage and a raised thumb block behind it.
    box("lip", (14.8, 15.0, 6.0), (0, -0.25, 2.6), color, 1.2, 4, parent=o)
    box("thumb", (14.8, 8.4, 12.4), (0, 9.6, 2.6), color, 1.7, 5, taper=(0.35, 0.9), parent=o)
    split = len(foot) > 3
    fit_text(foot, (0, -1.0, 8.66), 13.9 if split else 12.9, 7.6 if split else 6.0, "ink" if dark else "whitefill",
             font="routed-gothic-narrow" if split else "routed-gothic", parent=o, weight=0.0 if split else 0.16)
    for k in range(1, 9):
        text(str(k), (0, 15.4 + (k - 0.5) * BAR_STEP, 7.25), 4.7, "ink" if dark else "whitefill", parent=o, weight=0.13)
    parts[name] = o


def pull(parts, name, position):
    o = parts[name]
    x, y, z = o["rest"]
    o.location = (x * M, (y - position * BAR_STEP) * M, z * M)


# ------------------------------------------------------------------- switches
def tablet(name, x, y, top, middle, bottom, panel, parts, size=(33.0, 55.0), cap=5.9):
    """Rocking tablet. `on` tips its near end down."""
    w, d = size
    box("well", (w + 3.4, d + 3.4, 0.8), (x, y, -0.35), "void", 0.3, parent=panel)
    o = group(name, (x, y, 1.0), panel)
    prof = [(-d / 2, 0.0), (d / 2, 0.0), (d / 2 - 0.3, 8.0), (d / 4, 8.9), (0, 9.2), (-d / 4, 8.9), (-d / 2 + 0.3, 8.0)]
    cap_o = extrude("cap", prof, w, "tablet", "YZ", 1.5, 4, (-w / 2, 0, 0), o)
    for body, yy, zz, tilt in ((top, d / 2 - 7.6, 8.78, -0.065), (middle, 0.0, 9.28, 0.0), (bottom, -d / 2 + 7.6, 8.78, 0.065)):
        fit_text(body, (0, yy, zz), w - 4.6, cap, "ink", font="routed-gothic" if yy else "routed-gothic-narrow",
                 parent=o, rot=(tilt, 0, 0), weight=0.17, line=0.98)
    parts[name] = o
    return cap_o


def rock(parts, name, on):
    parts[name].rotation_euler[0] = math.radians(6.5 if on else -6.5)


KNOB_ANGLES = {"V1": 120, "C1": 180, "V2": 240, "C2": 300, "V3": 0, "C3": 60}     # clockwise from 12


def scanner_knob(x, y, panel, parts):
    plate = box("knobplate", (55, 55, 1.6), (x, y, 0), mat("plum") if "plum" in bpy.data.materials else b.plastic(
        "plum", (0.030, 0.014, 0.012), 0.30, scratch=0.8), 0.5, parent=panel)
    for s in ((-1, -1), (1, -1), (-1, 1), (1, 1)):
        screw((s[0] * 24, s[1] * 24, 1.6), 1.7, s[0] + 0.4 * s[1], parent=plate)
    for label, a in KNOB_ANGLES.items():
        r, t = 22.3, math.radians(a)
        text(label[0] + "-" + label[1], (r * math.sin(t), r * math.cos(t) * 1.0, 1.66), 3.5, "whitefill",
             "routed-gothic-narrow", parent=plate)
    o = group("knob", (x, y, 1.6), panel)
    body = lathe("knobbody", [(0, 17.2), (9.0, 17.2), (11.4, 16.8), (12.3, 15.8), (12.7, 14.0), (13.3, 1.2), (14.2, 0.9), (14.6, 0)],
                 "bakelite", (0, 0, 0), 120, o)
    for i in range(30):
        a = 2 * math.pi * i / 30
        rib = box("rib", (1.15, 1.9, 13.5), (12.8 * math.cos(a), 12.8 * math.sin(a), 1.0), "bakelite", 0.45, 2, (0.1, 0.1), o)
        rib.rotation_euler[2] = a + math.pi / 2
    extrude("pointer", [(-1.1, 5.4), (1.1, 5.4), (0.35, 11.2), (-0.35, 11.2)], 0.12, "whitefill", "XY", at=(0, 0, 17.2), parent=o)
    for i, line in enumerate(("VIBRATO", "AND", "CHORUS")):
        text(line, (0, 2.6 - i * 3.9, 17.25), 2.5 if i != 1 else 1.9, "whitefill", parent=o)
    parts["knob"] = o
    del body


def set_knob(parts, mode):
    parts["knob"].rotation_euler[2] = -math.radians(KNOB_ANGLES[mode])


def toggle(name, at, parent, parts):
    """Bat-handle toggle with its dressed nut, as on the START and RUN plate."""
    nut = lathe("nut", [(0, 2.4), (3.9, 2.4), (4.4, 2.0), (6.3, 1.9), (6.6, 1.5), (6.6, 0)], "nickel", at, 6, parent, False)
    lathe("collar", [(0, 3.8), (3.3, 3.8), (3.7, 3.4), (3.7, 2.0)], "nickel", at, 40, parent)
    o = group(name, (at[0], at[1], at[2] + 1.5), parent)
    lathe("bat", [(1.3, 0), (1.5, 3), (2.2, 7), (2.9, 11), (2.95, 12.6), (2.4, 13.8), (1.3, 14.5), (0, 14.7)], "bakelite", (0, 0, 0), 32, o)
    parts[name] = o
    del nut


def throw(parts, name, on):
    parts[name].rotation_euler[0] = math.radians(-19 if on else 19)


# -------------------------------------------------------------------- cabinet
def spline(points, n=10):
    """Catmull-Rom through points, for the cheek profile."""
    out = []
    p = [points[0]] + points + [points[-1]]
    for i in range(1, len(p) - 2):
        for s in range(n):
            t = s / n
            out.append(tuple(0.5 * (2 * p[i][k] + (p[i + 1][k] - p[i - 1][k]) * t
                                    + (2 * p[i - 1][k] - 5 * p[i][k] + 4 * p[i + 1][k] - p[i + 2][k]) * t * t
                                    + (-p[i - 1][k] + 3 * p[i][k] - 3 * p[i + 1][k] + p[i + 2][k]) * t ** 3) for k in (0, 1)))
    out.append(points[-1])
    return out


def cabinet():
    inner = WHITES * PITCH / 2 + 49
    # Cheeks with the long S-curve from the top shelf down to the lower manual.
    curve = spline([(330, 118), (312, 117.5), (280, 111), (252, 93), (224, 69), (182, 53), (120, 47), (20, 45), (-30, 44), (-58, 36), (-70, 14)], 12)
    outline = [(-70, -70), (700, -70), (700, 118)] + [(430, 118)] + curve
    for s in (-1, 1):
        x0 = inner if s > 0 else -inner - 46
        extrude("cheek", outline, 46, "walnut_y", "YZ", 3.2, 5, (x0, 0, 0))
    full = 2 * inner
    # Front rail below the lower keys, with a black key slip let into it.
    box("slip", (full, 9, 20), (0, -7.5, -36), "enamel", 0.9, 3)
    extrude("rail", [(-50, -31), (-50, -58), (-14, -58), (-14, -25), (-42, -25), (-47, -27.0)], full, "walnut", "YZ", 2.4, 5, (-inner, 0, 0))
    # Steel strip that fills the step between the two keyboards.
    y0, z0 = LOWER[0] + KEY_LEN + 5, LOWER[1] - 8
    y1, z1 = UPPER[0] + 4, UPPER[1] - 24
    extrude("strip", [(y0, z0), (y1, z1), (y1 + 8, z1), (y0 + 8, z0)], full, "enamel", "YZ", 0.6, 2, (-inner, 0, 0))
    box("upperslip", (full, 14, 5.0), (0, UPPER[0] + 2, UPPER[1] - 27), "enamel", 1.2, 4)
    tilt = math.atan2(z1 - z0, y1 - y0)
    nrm = (0, -math.sin(tilt), math.cos(tilt))
    def on_strip(t, lift=0.1):
        return (y0 + (y1 - y0) * t + nrm[1] * lift, z0 + (z1 - z0) * t + nrm[2] * lift)
    for x in (-495, -322, -120, 120, 322, 495):
        y, z = on_strip(0.52)
        screw((x, y, z), 2.9, x * 0.37, normal=nrm)
    y, z = on_strip(0.52, 0.05)
    text("HAMMOND  B-3", (0, y, z), 8.4, "brassfill", "routed-gothic-wide", rot=(tilt, 0, 0), spacing=1.25, weight=0.22)
    return inner


TABS = ["CONSOLE", "LESLIE", "SETUP", "PRESETS"]
CARD = (-650.0, -262.0)                        # x extent of the preset card holder


def header(y, z, parts):
    """Preset card, its two buttons and the interlocked screen keys, set into the lid."""
    yc = y + 24.5
    cx, cw = (CARD[0] + CARD[1]) / 2, CARD[1] - CARD[0]
    box("cardbed", (cw - 4, 31, 0.6), (cx, yc, z), "void")
    box("card", (cw - 7, 28.5, 0.5), (cx, yc, z + 0.5), "paper")
    for yy, d in ((yc - 16.4, 5.0), (yc + 16.4, 5.0)):
        box("frame", (cw + 5, d, 2.6), (cx, yy, z), "brass", 1.0, 4)
    for xx in (CARD[0], CARD[1]):
        box("frame", (5.0, 37.8, 2.6), (xx, yc, z), "brass", 1.0, 4)
        box("ear", (15, 15, 1.1), (xx + (-7 if xx == CARD[0] else 7), yc, z), "brass", 0.5)
        screw((xx + (-9 if xx == CARD[0] else 9), yc, z + 1.1), 2.4, xx, "brass")
    for k, n in enumerate(("nav.prev", "nav.next")):
        x = CARD[1] + 42 + k * 36
        lathe("bezel", [(10.9, 0.5), (11.1, 2.2), (12.6, 2.4), (13.4, 1.6), (13.6, 0)], "nickel", (x, yc, z), 64)
        lathe("buttonwell", [(0, 0.3), (10.9, 0.3)], "void", (x, yc, z), 64)
        o = group(n, (x, yc, z))
        lathe("button", [(0, 6.6), (6, 6.5), (9.0, 6.1), (10.1, 5.2), (10.3, 4.0), (10.3, 0)], "bakelite", (0, 0, 0), 64, o)
        d = -1 if k == 0 else 1
        pts = [(d * 4.3, 0), (-d * 2.9, 4.3), (-d * 2.9, -4.3)]
        extrude("arrow", pts if d < 0 else pts[::-1], 0.15, "whitefill", "XY", at=(0, 0, 6.64), parent=o)
        parts[n] = o
    for k, label in enumerate(TABS):
        x = 322 + k * 92
        box("tabwell", (90.5, 36, 0.5), (x, yc, z - 0.1), "void", 0.2)
        o = group(f"screen.{k}", (x, yc, z), None)
        box("tabkey", (87, 32.5, 14), (0, 0, -3), "tablet", 1.9, 5, (0.8, 0.8), o)
        text(label, (0, -0.4, 11.05), 8.0, "ink", parent=o, weight=0.28, spacing=1.06)
        parts[f"screen.{k}"] = o


def select_screen(parts, k):
    for n in range(4):
        o = parts[f"screen.{n}"]
        o.location[2] = o.get("z0", o.location[2])
        o["z0"] = o.location[2]
        if n == k:
            o.location[2] -= 8.5 * M


def top(inner, parts):
    """Switch panel, wood surround, reeded ledge and the shelf that carries the header."""
    panel = group("panel", (0, PANEL_Y0, PANEL_Z0))
    panel.rotation_euler[0] = PANEL_TILT
    box("plate", (2 * inner, PANEL_LEN + 40, 3.0), (0, PANEL_LEN / 2 + 20, -3.0), "enamel", 0.8, 3, parent=panel)
    box("lip", (2 * inner, 3.0, 11), (0, 0.5, -11), "enamel", 1.0, 3, parent=panel)
    bars = bar_layout()
    for g, i, x in bars:
        drawbar(f"bar.{g}.{i}", x, g, i, panel, parts)
        for edge in (-0.5, 0.5):
            if edge < 0 or (g, i) in ((0, 8), (1, 8), (2, 1), (3, 8), (4, 8)):
                box("rib", (1.5, PANEL_LEN - 10, 2.6), (x + edge * BAR_PITCH, PANEL_LEN / 2 + 1, 0), "bakelite", 0.5, 3, parent=panel)
    yb = 43.0
    lx = bars[0][2] - 8.2
    scanner_knob(lx - 35, yb + 2, panel, parts)
    tablet("tab.vib_upper", lx - 124, yb, "OFF", "VIBRATO\nSWELL", "ON", panel, parts)
    tablet("tab.vib_lower", lx - 85, yb, "OFF", "VIBRATO\nGREAT", "ON", panel, parts)
    rx = bars[-1][2] + 8.2
    names = [("perc_on", "OFF", "PERCUSSION", "ON"), ("perc_volume", "NORMAL", "VOLUME", "SOFT"),
             ("perc_decay", "SLOW", "DECAY", "FAST"), ("perc_harmonic", "SECOND", "HARMONIC\nSELECTOR", "THIRD")]
    for k, (n, a, m, c) in enumerate(names):
        tablet("tab." + n, rx + 25 + k * 39, yb, a, m, c, panel, parts)
    for x in (lx - 150, rx + 25 + 146):
        screw((x, yb, 0.0), 2.7, x, parent=panel)

    c, s = math.cos(PANEL_TILT), math.sin(PANEL_TILT)
    yr, zr = PANEL_Y0 + PANEL_LEN * c, PANEL_Z0 + PANEL_LEN * s
    shelf_z = zr + 21
    # Wood around the panel; its front edge sweeps forward at the cheeks.
    half = (bars[-1][2] - bars[0][2]) / 2 + 26
    for sgn in (-1, 1):
        cx = -4
        inner_x, outer_x, r = cx + sgn * half, sgn * inner, 46
        arc = [(outer_x - sgn * r * (1 - math.sin(a)) - sgn * 0, yr - 6 - r + r * (1 - 0) - r * (1 - math.cos(a)) * 1.25)
               for a in [math.pi / 2 * i / 14 for i in range(15)]]
        pts = [(inner_x, yr - 6)] + arc + [(outer_x, yr + 52), (inner_x, yr + 52)]
        if sgn < 0:
            pts = list(reversed(pts))
        extrude("surround", pts, 24, "walnut", "XY", 1.8, 4, (0, 0, shelf_z - 24))
    # Reeded music ledge over the drawbars.
    prof = [(yr - 8, shelf_z - 13), (yr - 8, shelf_z - 3), (yr - 5, shelf_z + 1.2), (yr - 1, shelf_z + 2.0)]
    for k in range(9):
        y = yr + 1 + k * 4.4
        prof += [(y, shelf_z + 0.4), (y + 1.1, shelf_z + 2.3), (y + 2.4, shelf_z + 2.7), (y + 3.6, shelf_z + 2.2)]
    prof += [(yr + 47, shelf_z + 2), (yr + 47, shelf_z - 13)]
    extrude("ledge", prof, 2 * half - 3, "walnut", "YZ", 0.5, 2, (-4 - half + 1.5, 0, 0))
    # START / RUN plate on the right.
    px, py = inner - 70, yr + 20
    plate = box("motorplate", (84, 43, 1.6), (px, py, shelf_z), "enamel", 0.6, 3)
    for sx in (-1, 1):
        for sy in (-1, 1):
            screw((sx * 37, sy * 17, 1.6), 2.0, sx + sy * 0.6, parent=plate)
    for label, x, n in (("START", -14.5, "toggle.start"), ("RUN", 14.5, "toggle.run")):
        text(label, (x, 14.8, 1.66), 5.6, "brassfill", parent=plate, weight=0.12)
        toggle(n, (x, -7.5, 1.6), plate, parts)
    # The closed lid overhangs the cheeks. Its front board carries the header on every screen;
    # the piano hinge is the line the other screens hang from.
    yl, zl, half_w = yr + 51, shelf_z + 5.0, 760
    nose = [(yl, zl), (yl - 5, zl + 3), (yl - 7, zl + 9), (yl - 5.5, zl + 15), (yl - 1, zl + 18), (yl + 12, zl + 18), (yl + 12, zl)]
    extrude("lidfront", nose, 2 * half_w, "walnut", "YZ", 1.6, 4, (-half_w, 0, 0))
    box("riser", (2 * inner, 4, 60), (0, yr + 49.5, shelf_z - 40), "walnut")
    yh, zh = yl + 21.0, zl + 18
    box("hingeleaf", (2 * half_w, 17, 1.2), (0, yh, zh - 0.5), "brass", 0.3)
    box("hingebed", (2 * half_w, 20, 17), (0, yh, zl), "walnut")
    box("lid", (2 * half_w, 300, 18), (0, yh + 159, zl), "walnut", 0.8, 3)
    header(yh + 9, zl + 18, parts)
    n_k = 76
    for k in range(n_k):
        w = 2 * half_w / n_k
        kn = lathe("knuckle", [(0, 0), (2.3, 0.05), (2.55, 0.4), (2.55, w - 0.8), (2.3, w - 0.45), (0, w - 0.4)], "brass",
                   (-half_w + k * w, yh, zh + 1.0), 20)
        kn.rotation_euler[1] = math.pi / 2
        screw((-half_w + (k + 0.5) * w, yh + (-5.2 if k % 2 else 5.2), zh + 0.7), 1.5, k * 1.7, "brass")
    return {"yh": yh, "lid_z": zl + 18, "panel": panel}


# --------------------------------------------------------------- under the keys
def pedal_layout():
    """(semitone, is_sharp, x) for the 25 pedals C2..C4."""
    pitch, x0 = 63.0, -7 * 63.0
    out = []
    for n in range(25):
        octave, pc = divmod(n, 12)
        if pc in BLACK:
            out.append((n, True, x0 + (octave * 7 + {1: 0.5, 3: 1.5, 6: 3.5, 8: 4.5, 10: 5.5}[pc]) * pitch))
        else:
            out.append((n, False, x0 + (octave * 7 + NATURAL.index(pc)) * pitch))
    return out


def pedals(parts):
    parent = group("pedals", (0, PEDAL_Y, PEDAL_Z))
    hinge = 120.0
    for n, sharp, x in pedal_layout():
        name = f"pedal.{n}"
        if sharp:
            pro = [(-118, -14), (0, -14), (0, 22), (-92, 24), (-108, 21), (-117, 9)]
            o = extrude(name, [(y - hinge, z) for y, z in pro], 24, "bakelite", "YZ", 3.0, 5, (x - 12, hinge, 0), parent)
        else:
            pro = [(-330, -26), (0, -26), (0, 0), (-318, 0), (-327, -4)]
            o = extrude(name, [(y - hinge, z) for y, z in pro], 23, "maple", "YZ", 2.6, 5, (x - 11.5, hinge, 0), parent)
        parts[name] = o
    box("pedalfloor", (1040, 420, 6), (0, -160, -52), b.plastic("floorcloth", (0.016, 0.0085, 0.0065), 0.85, scratch=0.3), parent=parent)
    extrude("kickrail", [(-4, -40), (-4, 34), (2, 38), (34, 38), (34, -40)], 1000, "walnut", "YZ", 2.5, 4, (-500, 0, 0), parent)
    for s in (-1, 1):
        box("pedalside", (26, 400, 52), (s * 500, -170, -44), "walnut_y", 3.0, 4, parent=parent)
    # Expression pedal on its bracket behind the board.
    hub = group("swellhub", (58, 30, 62), parent)
    box("bracket", (70, 40, 40), (58, 52, 20), "enamel", 2, parent=parent)
    o = group("swell", (0, 0, 0), hub)
    shoe = extrude("shoe", [(-58, -3), (62, -3), (64, 0), (62, 5), (-56, 5), (-61, 2)], 86, "enamel", "YZ", 1.5, 3, (-43, 0, 0), o)
    for k in range(13):
        box("tread", (76, 5.0, 2.6), (0, -50 + k * 8.6, 4.6), "rubber", 0.8, 2, (0.6, 0.9), parent=o)
    for sx in (-1, 1):
        box("trim", (3.2, 122, 3.4), (sx * 41.4, 1.5, 4.0), "nickel", 1.0, 3, parent=o)
    for sy in (-1, 1):
        box("trim", (86, 3.2, 3.4), (0, 1.5 + sy * 59.4, 4.0), "nickel", 1.0, 3, parent=o)
    box("treadpad", (80, 112, 1.2), (0, 1.5, 4.2), "rubber", 0.5, parent=o)
    parts["swell"] = o
    del shoe
    # Floor and the dark of the knee space.
    boards = b.wood("floorboards", "Y", (0.010, 0.0055, 0.0035), (0.026, 0.0145, 0.0085), (0.050, 0.029, 0.017), 0.5, 0.25, 0.3)
    for k in range(-16, 17):
        box("board", (84.0, 2600, 10), (k * 85.0, 300, PEDAL_Z - 75), boards, 1.2, 2)
    box("kneeback", (1170, 10, 460), (0, 330, -520), "void")


def tread(parts, amount):
    """0 heel down (quiet) to 1 toe down (full)."""
    parts["swell"].rotation_euler[0] = math.radians(52 - 30 * amount)


def halfmoon(parts):
    """The Leslie speed switch, screwed under the left end of the front rail."""
    hub = group("halfmoon", (-470, -62, -40))
    hub.rotation_euler[0] = math.radians(24)
    r, pts = 50.0, []
    pts = [(-r, 9)] + [(-r * math.cos(t), -r * math.sin(t) * 0.94) for t in [math.pi * i / 40 for i in range(41)]] + [(r, 9)]
    extrude("moon", pts, 15, "bakelite", "XY", 2.2, 5, (0, 0, -15), hub)
    extrude("moonplate", [(x * 0.90, y * 0.90 + 0.6) for x, y in pts], 0.7, "enamel", "XY", 0.25, 2, (0, 0, 0), hub)
    for label, a, w in (("CHORALE", 52, 5.0), ("STOP", 0, 5.0), ("TREMOLO", -52, 5.0)):
        t = math.radians(a)
        text(label, (-math.sin(t) * 38.5, -math.cos(t) * 36.5 + 1, 0.76), w, "whitefill", "routed-gothic", rot=(0, 0, -t), parent=hub, weight=0.06)
    for sx in (-1, 1):
        screw((sx * 34, 3.0, 0.7), 2.5, sx, parent=hub)
    lathe("moonnut", [(0, 3), (6, 3), (7, 2.2), (7.4, 0)], "nickel", (0, -2, 0.7), 40, hub)
    o = group("lever", (0, -2, 3.0), hub)
    extrude("arm", [(-3.0, 4), (-4.8, -4), (-4.2, -14), (-5.4, -20), (-3.4, -25), (3.4, -25), (5.4, -20), (4.2, -14), (4.8, -4), (3.0, 4)],
            6.5, "bakelite", "XY", 1.7, 5, (0, 0, 0.5), o)
    extrude("armline", [(-0.5, -23.5), (0.5, -23.5), (0.5, -14), (-0.5, -14)], 0.15, "whitefill", "XY", at=(0, 0, 7.0), parent=o)
    parts["lever"] = o


def set_lever(parts, speed):
    parts["lever"].rotation_euler[2] = -math.radians({"slow": 50, "stop": 0, "fast": -50}[speed])


def side_box(parts):
    """Two-knob control box under the right end of the rail: preamp drive and spring reverb."""
    hub = group("sidebox", (456, -70, -52))
    hub.rotation_euler[0] = math.radians(24)
    box("case", (128, 58, 26), (0, 0, -26), "enamel", 2.4, 4, parent=hub)
    for sx in (-1, 1):
        for sy in (-1, 1):
            screw((sx * 58.5, sy * 23.5, 0), 2.1, sx * 0.8 + sy, parent=hub)
    for label, x, n in (("DRIVE", -29, "pot.drive"), ("REVERB", 29, "pot.reverb")):
        text(label, (x, -23.4, 0.06), 4.2, "whitefill", parent=hub)
        for k in range(11):
            a = math.radians(-135 + 27 * k)
            t = box("tick", (0.55, 3.2 if k % 5 else 4.6, 0.06), (x + 19.4 * math.sin(a), 3.5 + 19.4 * math.cos(a), 0), "whitefill", parent=hub)
            t.rotation_euler[2] = -a
        o = group(n, (x, 3.5, 0.2), hub)
        lathe("skirt", [(0, 3.2), (12.2, 3.2), (13.8, 2.0), (14.2, 0)], "bakelite", (0, 0, 0), 80, o)
        extrude("beak", [(-4.6, -9.5), (-2.0, -12.0), (2.0, -12.0), (4.6, -9.5), (5.0, 0), (2.4, 9), (0.9, 14.6), (-0.9, 14.6), (-2.4, 9), (-5.0, 0)],
                10.5, "bakelite", "XY", 1.5, 4, (0, 0, 3.0), o)
        extrude("beakline", [(-0.55, 5), (0.55, 5), (0.4, 13.6), (-0.4, 13.6)], 0.12, "whitefill", "XY", at=(0, 0, 13.5), parent=o)
        parts[n] = o


def set_pot(parts, name, value):
    parts[name].rotation_euler[2] = -math.radians(-135 + 270 * value)


# ----------------------------------------------------------------------- build
def build(samples=256, scale=1.0):
    b.reset(samples, scale)
    b._cache.clear()
    b._fonts.clear()
    b.lights()
    # Light that reaches the floor past the player's knees.
    b.area("knees", (0.25, -1.45, 0.25), (0.02, -0.05, -0.27), (1.2, 0.25), 5, (1.0, 0.91, 0.79))
    parts = {}
    inner = cabinet()
    manual(1, LOWER, parts)
    manual(0, UPPER, parts)
    info = top(inner, parts)
    pedals(parts)
    halfmoon(parts)
    side_box(parts)
    camera()
    rest(parts)
    return parts, info


def rest(parts):
    for n in parts:
        if n.startswith("bar."):
            pull(parts, n, 0)
        elif n.startswith("tab."):
            rock(parts, n, False)
        elif n.startswith(("key.", "pedal.")):
            parts[n].rotation_euler[0] = 0.0
    set_knob(parts, "C3")
    throw(parts, "toggle.start", False)
    throw(parts, "toggle.run", True)
    set_lever(parts, "slow")
    set_pot(parts, "pot.drive", 0.25)
    set_pot(parts, "pot.reverb", 0.2)
    tread(parts, 0.7)
    select_screen(parts, 0)


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--preview")
    ap.add_argument("--samples", type=int, default=48)
    ap.add_argument("--scale", type=float, default=0.5)
    ap.add_argument("--region", type=lambda s: tuple(int(v) for v in s.split(",")))
    a = ap.parse_args()
    parts, info = build(a.samples, a.scale)
    for i, p in enumerate((8, 8, 8, 0, 0, 0, 0, 0, 0)):
        pull(parts, f"bar.1.{i}", p)
    for i, p in enumerate((0, 0, 8, 7, 4, 0, 0, 0, 2)):
        pull(parts, f"bar.3.{i}", p)
    pull(parts, "bar.2.0", 6)
    pull(parts, "bar.2.1", 4)
    rock(parts, "tab.perc_on", True)
    rock(parts, "tab.perc_harmonic", True)
    press(parts, ["key.0.48", "key.0.52", "key.0.55", "key.1.11", "key.0.10"])
    if a.preview:
        b.render(a.preview, a.region)
