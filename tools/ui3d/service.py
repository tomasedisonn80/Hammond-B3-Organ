"""The setup screen: the back of the organ with its covers off.

The tone generator is swung up on the left with its wheels turning, the AO-28
preamplifier stands on the right, and the service panel below carries the
controls for each under the part it belongs to.

    python service.py preview out.png x0 y0 x1 y1 density samples
    python service.py final rawdir jobs...
"""
import json
import math
import os
import random
import sys

import bpy

import b3scene as b
import leslie
import leslie_materials as lm
import rack
import stage
from b3scene import M, box, extrude, group, lathe, screw, text
from finishes import mat
from rack import _tube as tube

FOCAL, VX, VY = 2176.0, 640.0, -41.0
SCALE = 1.6                      # logical pixels per millimetre on the panel
DEPTH = FOCAL / SCALE            # camera to panel, millimetres
PANEL_TOP = 378.0

KNOBS = {                        # logical centre, style
    "leakage": (482, 494, "skirt"),
    "ageing": (606, 494, "skirt"),
    "noise": (730, 494, "skirt"),
    "ao28_drive": (1016, 494, "skirt"),
    "keyclick": (92, 690, "skirt"),
    "loading": (216, 690, "skirt"),
    "pedal": (340, 690, "skirt"),
}
SELECTORS = {
    "tonewheels": (212, 494, ("1958", "RECAPPED", "AGED")),
    "oversampling": (1062, 690, ("1X", "2X", "4X")),
}
TOGGLES = {
    "run": (78, 490, "RUN", "STOP", "GENERATOR"),
    "ao28": (888, 490, "IN", "OUT", "PREAMP"),
    "contour": (1146, 490, "IN", "OUT", "SWELL TONE"),
    "split": (462, 686, "IN", "OUT", "SPLIT"),
    "bypass": (1196, 686, "IN", "OUT", "BYPASS"),
}
SERIAL = (350, 490)              # centre of three number wheels
WHEEL_W, WHEEL_H = 15.0, 25.0    # one wheel's window, millimetres
STRIP = (540.0, 940.0, 690.0)    # key scale: left, right, y
LABEL = 7.0                      # cap height of the names under the controls


def at(x, y, z=0.0):
    """Board millimetres that project to logical (x, y) when lifted z towards the viewer."""
    d = DEPTH - z
    return ((x - VX) * d / FOCAL, -(y - VY) * d / FOCAL, z)


# ------------------------------------------------------------------ generator
def toothed(name, radius, teeth, depth, thick, material, parent, loc, duty=0.5):
    """Disc on the X axis with square-cut teeth."""
    pts = []
    for i in range(teeth):
        a0 = 2 * math.pi * i / teeth
        w = 2 * math.pi / teeth
        for f, r in ((0.0, radius - depth), (0.5 - duty / 2, radius - depth), (0.5 - duty / 2 + 0.06, radius),
                     (0.5 + duty / 2 - 0.06, radius), (0.5 + duty / 2, radius - depth)):
            a = a0 + w * f
            pts.append((r * math.cos(a), r * math.sin(a)))
    g = group(name, loc, parent)
    extrude(name, pts, thick, material, "YZ", at=(-thick / 2, 0, 0), parent=g)
    return g


def generator(parent, parts):
    """Top of the tone generator: partitions, wheels, pickups and the filter deck."""
    rnd = random.Random(17)
    spin = []                    # (object, radians per loop)
    gen = group("generator", at(486, 244, -235), parent)
    gen.rotation_euler[0] = math.radians(-23)
    lms = parts["lm"]
    grey, steel = mat("gengrey"), "steel"
    bays, pitch = 11, 42.0
    L = bays * pitch
    left = -L / 2 + 62
    back, front = 44.0, -96.0    # across the tray; the filter deck lies behind `back`
    # Tray floor and walls.
    box("tray", (L + 8, back - front + 78, 3), (left + L / 2, (back + front) / 2 + 36, -72), grey, 0.5, parent=gen)
    box("wall.front", (L + 8, 3.0, 74), (left + L / 2, front, -70), grey, 0.7, parent=gen)
    box("wall.back", (L + 8, 3.0, 70), (left + L / 2, back, -70), grey, 0.7, parent=gen)
    for s in (front + 9, back - 9):
        r = lathe("tie", [(0, 0), (3.4, 0), (3.4, L + 20), (0, L + 20)], "nickel", (left - 10, s, 0.5), 32, gen)
        r.rotation_euler = (0, math.radians(90), 0)
    shaft = lathe("drive", [(0, 0), (4.2, 0), (4.2, L + 44), (0, L + 44)], steel, (left - 40, -26, -18), 40, gen)
    shaft.rotation_euler = (0, math.radians(90), 0)
    plate = mat("partition")
    teeth_of = (12, 16, 24, 32, 48, 64, 96)
    for i in range(bays + 1):
        x = left + i * pitch
        box("partition", (1.3, back - front - 3, 66), (x, (back + front) / 2, -68), plate, 0.25, parent=gen)
        for y in (-58, 6):
            lathe("bush", [(3.2, -3.0), (5.4, -3.0), (5.6, 0), (5.4, 3.0), (3.2, 3.0)], "brass", (x, y, -16), 32, gen).rotation_euler = (0, math.radians(90), 0)
    for i in range(bays):
        x = left + (i + 0.5) * pitch
        g = toothed("driver", 17.5 if i % 2 else 21.0, 36 if i % 2 else 44, 1.7, 7.5, "brown", gen, (x, -26, -18))
        spin.append((g, 2 * math.pi / (36 if i % 2 else 44)))
        for row, y in enumerate((-58, 6)):
            g = toothed("gear", 12.6, 28, 1.5, 5.5, "brown", gen, (x, y, -16))
            spin.append((g, -2 * math.pi / 28))
            s = lathe("spindle", [(0, 0), (2.5, 0), (2.5, pitch - 3), (0, pitch - 3)], steel, (x - pitch / 2 + 1.5, y, -16), 24, gen)
            s.rotation_euler = (0, math.radians(90), 0)
            for side in (-1, 1):
                n = teeth_of[(i * 2 + row * 3 + (side > 0)) % len(teeth_of)]
                xx = x + side * 12.5
                # Steel wheels under red-brown lacquer that has worn off the crowns.
                g = toothed("wheel", 23.6, n, 1.5 if n > 20 else 3.0, 2.3, mat("lacquered"), gen, (xx, y, -16), 0.52)
                spin.append((g, -2 * math.pi / n * (2 if n > 60 else 1)))
                # Magnet, coil and set screw, through the nearer wall.
                d = -1 if row == 0 else 1
                wall = front if row == 0 else back
                tip = y + d * 24.6
                length = abs(wall - tip) + 17
                rod = lathe("magnet", [(0.5, 0), (3.1, 2.6), (3.1, length), (2.4, length + 0.7), (0, length + 0.7)], "nickel", (xx, tip, -8 + 3 * side), 28, gen)
                rod.rotation_euler = (math.radians(-90 * d), 0, 0)
                coil = lathe("coil", [(3.2, 0), (7.6, 0), (7.6, 1.2), (6.7, 1.5), (6.9, 5.5), (6.7, 9.0), (7.6, 9.2), (7.6, 10.4), (3.2, 10.4)],
                             mat("enamelwire"), (xx, tip + d * 2.6, -8 + 3 * side), 36, gen)
                coil.rotation_euler = (math.radians(-90 * d), 0, 0)
                if row == 0:
                    collar = lathe("collar", [(3.2, 0), (6.0, 0), (6.0, 6.5), (3.2, 6.5)], "brass", (xx, wall - 1.5, -8 + 3 * side), 6, gen, False)
                    collar.rotation_euler = (math.radians(90), 0, 0)
        # Oil threads from the trough to every bearing.
        for y0, y1 in ((-26, -58), (-26, 6)):
            for s in (-1, 1):
                x0 = x + s * (pitch / 2 - 2.2)
                tube("thread", [(x0 - s * 2, y0 + rnd.uniform(-3, 3), 0.8), (x0 + rnd.uniform(-1, 1), (y0 + y1) / 2, -1.2 + rnd.uniform(-1.5, 1.0)),
                                (x0 + s * 0.6, y1, -10.2)], 0.42, mat("cotton"), gen)
    box("trough", (L - 6, 8.0, 1.0), (left + L / 2, -26, 0.4), plate, 0.3, parent=gen)
    for i in range(0, bays * 2):
        lathe("oilhole", [(0, 0.04), (1.1, 0.04)], "void", (left + (i + 0.5) * pitch / 2, -26, 1.4), 20, gen)

    # Filter deck: a brassy cover with transformers and wax capacitors.
    deck_y = back + 41
    box("deck", (L + 6, 74, 1.6), (left + L / 2, deck_y, -3.4), mat("cadmium"), 0.4, parent=gen)
    for i in range(bays):
        x = left + (i + 0.5) * pitch
        for s, yy in ((-1, deck_y - 17), (1, deck_y + 17)):
            xx = x + rnd.uniform(-0.8, 0.8) + s * 1.5
            tf = group("filter", (xx - 7, yy, -1.6), gen)
            tf.rotation_euler[2] = math.radians(rnd.uniform(-3, 3))
            box("lam", (16, 24, 11), (0, 0, 0), lms["lamination"], 0.3, parent=tf)
            lathe("bobbin", [(0, 0), (6.0, 0), (6.0, 13), (0, 13)], mat("redpaper"), (0, 6.5, 7.5), 32, tf).rotation_euler = (math.radians(90), 0, 0)
            box("slip", (7.5, 6.5, 0.15), (0, 0, 13.5), "paper", parent=tf)
            num = 1 + (i * 2 + (s > 0)) * 3 % 91
            text(str(num + 36), (0, 0, 13.68), 3.3, "ink", parent=tf, weight=0.04)
            for q in (-1, 1):
                lathe("lug", [(0, 3), (1.1, 3), (1.3, 0)], "nickel", (q * 5.5, 10.2, 11), 12, tf)
            cap = lathe("wax", [(0, 0), (5.4, 0), (5.9, 0.8), (5.9, 23.2), (5.4, 24), (0, 24)], mat("wax"), (xx + 13, yy - 12 + rnd.uniform(-1, 1), 4.4), 40, gen)
            cap.rotation_euler = (math.radians(-90), 0, math.radians(rnd.uniform(-5, 5)))
            band = lathe("band", [(5.95, 3), (6.0, 3), (6.0, 6.2), (5.95, 6.2)], mat("red"), (xx + 13, yy - 12, 4.4), 40, gen)
            band.rotation_euler = cap.rotation_euler
            colour = ("wire_cloth", "wire_red", "wire_cloth", "wire_green")[rnd.randrange(4)]
            tube("lead", [(xx - 1.5, yy + 10, 12), (xx + 4, yy + 15 * 1, 15 + rnd.uniform(0, 5)), (xx + 12, yy + 14, 6)], 0.75, lms[colour], gen)
            tube("lead", [(xx - 12.5, yy - 9, 9), (xx - 14, yy - 22, 16 + rnd.uniform(0, 6)), (xx - 4 + rnd.uniform(-8, 8), deck_y - 36, 8), (xx - 6, back - 2, -6)], 0.75,
                 lms[("wire_cloth", "wire_red")[rnd.randrange(2)]], gen)
    for i in (0, 4, 7, 11):
        screw((left + min(max(i * pitch, 6), L - 6), deck_y, -1.8), 3.0, i, parent=gen)
    # Laced harness across the top edge.
    for k in range(7):
        pts = [(left + L * t, deck_y + 33 + 2.2 * math.sin(k * 1.7 + 9 * t) + (k % 3) * 1.6, 2 + (k // 3) * 2.2 + math.sin(k + 14 * t)) for t in [j / 16 for j in range(17)]]
        tube("loom", pts, 1.1, lms[("wire_cloth", "wire_red", "wire_green", "wire_cloth", "wire_black", "wire_red", "wire_cloth")[k]], gen)
    for j in range(11):
        r = lathe("lace", [(5.2, 0), (6.2, 0), (6.2, 1.4), (5.2, 1.4)], mat("cotton"), (left + 30 + j * (L - 50) / 10, deck_y + 34.5, 4), 20, gen)
        r.rotation_euler = (0, math.radians(90), 0)

    # Run motor at the left end, with its flywheel and the spring coupling.
    mx = left - 62
    body = lathe("motor", [(0, 0), (33, 0), (37, 2.5), (38, 6), (38, 46), (37, 49.5), (33, 52), (0, 52)], mat("gengrey"), (mx - 46, -26, -18), 96, gen)
    body.rotation_euler = (0, math.radians(90), 0)
    for k in range(4):
        a = math.radians(45 + 90 * k)
        lathe("bolt", [(0, 2.8), (3.2, 2.8), (3.6, 2.2), (3.6, 0)], "nickel", (mx + 6, -26 + 31 * math.cos(a), -18 + 31 * math.sin(a)), 6, gen, False).rotation_euler = (0, math.radians(90), 0)
    fly = group("flywheel", (mx + 20, -26, -18), gen)
    extrude("fly", [(30 * math.cos(2 * math.pi * k / 96), 30 * math.sin(2 * math.pi * k / 96)) for k in range(96)], 5, "nickel", "YZ", 0.6, 3, (-2.5, 0, 0), fly)
    for k in range(6):
        a = math.radians(60 * k)
        box("notch", (5.6, 3.2, 3.2), (0, 29.2 * math.cos(a), 29.2 * math.sin(a) - 1.6), "void", parent=fly)
    spin.append((fly, math.radians(60)))
    hub = group("coupling", (mx + 32, -26, -18), gen)
    for k in range(6):
        a = math.radians(60 * k)
        box("finger", (17, 2.6, 2.6), (0, 8.5 * math.cos(a), 8.5 * math.sin(a) - 1.3), "brass", 0.5, parent=hub)
    spin.append((hub, math.radians(60)))
    parts["spin"] = spin
    parts["generator"] = gen


def turn(parts, t):
    """t runs 0 to 1 for one seamless loop."""
    for o, span in parts["spin"]:
        o.rotation_euler[0] = span * t


# ---------------------------------------------------------------------- AO-28
def preamp(parent, parts):
    lms = parts["lm"]
    # Stands upright: local X right, Y away from the viewer, Z up, in metres like the Leslie parts.
    hold = group("preamp", at(1043, 352, -190), parent)
    hold.rotation_euler = (math.radians(-90), 0, 0)
    w, d, h = 272.0, 118.0, 62.0
    grey = mat("amp_grey")
    box("chassis", (w, d, h), (0, d / 2, 0), grey, 1.6, 4, parent=hold)
    for x in (-88, 92):
        box("cover", (74, 7, 42), (x, -3.5, 6), grey, 1.2, 3, parent=hold)
        for s in (-1, 1):
            screw((x + s * 31, -7.1, 34), 3.0, x * s, parent=hold, normal=(0, -1, 0))
    # Terminal strips between the covers.
    for x0 in (-42, 8):
        box("strip", (46, 5, 17), (x0 + 20, -2.5, 16), "brown", 0.8, parent=hold)
        for k in range(5):
            screw((x0 + 2 + k * 9, -5.1, 24.5), 2.7, k * 1.3 + x0, parent=hold, normal=(0, -1, 0))
            if k % 2 == 0:
                tube("lead", [(x0 + 2 + k * 9, -6, 21), (x0 + 3 + k * 9, -11, 8), (x0 + 8 + k * 6, -14, -8), (x0 + 30 - k * 9, -6, -30)], 1.2,
                     lms[("wire_cloth", "wire_red", "wire_green", "wire_black", "wire_cloth")[k]], hold)
    text("HAMMOND INSTRUMENT COMPANY", (-88, -7.12, 26), 2.5, "ink", "routed-gothic-narrow", rot=(math.radians(90), 0, 0), parent=hold, weight=0.02)
    text("TYPE AO-28", (-88, -7.12, 18), 3.8, "ink", rot=(math.radians(90), 0, 0), parent=hold, weight=0.03)
    # Power transformer, filter cans, valves.
    tx, ty = -97, 58
    box("core", (62, 46, 52), (tx, ty, h + 10), lms["lamination"], 0.4, parent=hold)
    for s in (-1, 1):
        box("bell", (58, 15, 50), (tx, ty + s * 28, h + 11), lms["transformer"], 5.5, 5, parent=hold)
    box("foot", (72, 58, 3), (tx, ty, h), lms["transformer"], 0.8, parent=hold)
    for sx in (-1, 1):
        for sy in (-1, 1):
            lathe("stud", [(0, 4), (3.6, 4), (4.0, 3.2), (4.0, 0)], "nickel", (tx + sx * 31, ty + sy * 22, h + 3), 6, hold, False)
    for x, y, r, hh in ((-42, 76, 12.5, 62), (-12, 84, 12.5, 62)):
        lathe("can", [(0, 0), (r + 1.4, 0), (r + 1.4, 3), (r, 4), (r, hh - 2), (r - 1.5, hh), (0, hh)], lms["tube_shield"], (x, y, h), 56, hold)
        lathe("sleeve", [(r + 0.15, 14), (r + 0.35, 14), (r + 0.35, 44), (r + 0.15, 44)], "paper", (x, y, h), 56, hold)
    parts["heaters"] = lms["heater"]
    valves = [(-36, 34, 10.8, 66, "6x4"), (6, 40, 11.0, 74, "12bh7"), (38, 62, 10.5, 54, "12ax7"), (40, 26, 10.5, 54, "12au7"),
              (74, 48, 10.5, 54, "12ax7b"), (106, 66, 9.6, 48, "6au6"), (110, 28, 9.6, 48, "6au6b")]
    for x, y, r, hh, n in valves:
        lathe("socket", [(r * 0.9, 0), (r + 3.2, 0), (r + 3.2, 1.6), (r + 1.2, 3.4), (r * 0.9, 3.4)], lms["tube_shield"], (x, y, h), 48, hold)
        leslie._tube(lms, hold, (x * M, y * M, (h + 1.5) * M), r * M, hh * M, lms["bakelite"], 6 * M, 0.46, n)
    # One valve keeps its shield, as most of them have lost theirs.
    tube("loom", [(118, 90, h - 10), (132, 96, h + 30), (150, 80, h + 44), (190, 60, h + 20), (240, 40, h - 30)], 3.2, lms["wire_cloth"], hold)
    tube("loom", [(112, 92, h - 10), (124, 104, h + 40), (150, 96, h + 56), (196, 70, h + 30), (250, 50, h - 30)], 2.4, lms["wire_black"], hold)
    parts["preamp"] = hold


# ---------------------------------------------------------------------- panel
def panel(parent, parts):
    grey = mat("service_grey")
    x0, y0, _ = at(20, PANEL_TOP)
    x1, y1, _ = at(1260, 812)
    box("panel", (x1 - x0, y0 - y1, 3.2), ((x0 + x1) / 2, (y0 + y1) / 2, -3.2), grey, 0.8, 3, parent=parent)
    for sx, x in ((-1, 9), (1, 1271)):
        cx = at(x, 600)[0]
        box("cheek", (14.5, 560, 210), (cx, at(0, 560)[1], -196), "walnut_y", 2.2, 4, parent=parent)
    box("sill", (x1 - x0, 3.0, 16), ((x0 + x1) / 2, y0 + 1.4, -19), "brass", 0.5, 3, parent=parent)
    ink = "whitefill"
    for x, y in ((38, 394), (436, 394), (826, 394), (1242, 394), (38, 784), (436, 784), (826, 784), (1242, 784)):
        p = at(x, y)
        lathe("cup", [(0, 1.0), (3.6, 1.0), (5.9, 1.4), (6.6, 0.8), (6.8, 0)], "nickel", p, 48, parent)
        screw((p[0], p[1], 0.8), 3.9, (x * 0.7 + y) % 3.1, parent=parent)

    def name(body, x, y, cap=LABEL):
        px, py, _ = at(x, y)
        text(body, (px, py, 0.04), cap, ink, parent=parent, spacing=1.05, weight=0.08)

    def rule(xa, ya, xb, yb):
        a, c = at(xa, ya), at(xb, yb)
        box("rule", (max(abs(c[0] - a[0]), 0.5), max(abs(c[1] - a[1]), 0.5), 0.05), ((a[0] + c[0]) / 2, (a[1] + c[1]) / 2, 0), ink, parent=parent)

    names = {"leakage": "LEAKAGE", "ageing": "AGE", "noise": "NOISE", "ao28_drive": "DRIVE", "keyclick": "KEY CLICK",
             "loading": "TAP LOADING", "pedal": "PEDAL SUSTAIN"}
    for n, (x, y, style) in KNOBS.items():
        p = at(x, y)
        rack.ring(parent, p[0], p[1], rack.DIAL[style], rack.tens(2), ink)
        rack.knob(n, parent, parts, (p[0], p[1], 0.3), style)
        name(names[n], x, y + 66)
    for n, (x, y, stops) in SELECTORS.items():
        p = at(x, y)
        marks = [(-50, None), (0, None), (50, None)]
        rack.ring(parent, p[0], p[1], rack.DIAL["beak"], marks, ink, tick=5.0)
        r = 31.0
        for (deg, _), body in zip(marks, stops):
            a = math.radians(deg)
            wide = len(body) > 5
            align = "RIGHT" if deg < 0 else ("LEFT" if deg > 0 else "CENTER")
            off = 0.0 if wide or deg == 0 else 0.0
            text(body, (p[0] + (r - 2.5) * math.sin(a) + off, p[1] + (r + (3 if deg == 0 else -3)) * math.cos(a), 0.05), 5.6, ink,
                 "routed-gothic", align=align, parent=parent, weight=0.06)
        rack.knob(n, parent, parts, (p[0], p[1], 0.3), "beak")
        name({"tonewheels": "TONEWHEELS", "oversampling": "OVERSAMPLING"}[n], x, y + 66)
    for n, (x, y, up, down, body) in TOGGLES.items():
        rack.toggle(n, parent, parts, at(x, y))
        name(up, x, y - 41, 5.8)
        name(down, x, y + 40, 5.8)
        name(body, x, y + 70)
    rule(812, 418, 812, 574)
    rule(398, 606, 398, 770)
    rule(974, 606, 974, 770)
    rule(40, 592, 1240, 592)

    # Number wheels for the organ's serial.
    sx, sy = SERIAL
    p = at(sx, sy)
    W = 3 * WHEEL_W + 2 * 2.0
    hole = [(px / M, py / M) for px, py in rack._rounded((W + 1) * M, (WHEEL_H + 1) * M, 1.5 * M)]
    rim = [(px / M, py / M) for px, py in rack._rounded((W + 11) * M, (WHEEL_H + 11) * M, 3.0 * M)]
    g = group("serial", p, parent)
    rack._frame("bezel", rim, hole, 2.6, "bakelite", g, 0.7)
    box("serialvoid", (W + 2, WHEEL_H + 2, 0.5), (0, 0, 0.02), "void", parent=g)
    for s in (-1, 1):
        box("web", (2.0, WHEEL_H + 1, 2.4), (s * (WHEEL_W / 2 + 1.0), 0, 0), "bakelite", 0.3, parent=g)
    for k in range(3):
        parts[f"digit.{k}"] = _number_wheel(g, (k - 1) * (WHEEL_W + 2.0))
    name("SERIAL", sx, sy + 70)

    _key_scale(parent, parts, "ink")
    name("LOWER", STRIP[0] + 24, 756, 5.8)
    name("UPPER", STRIP[1] - 24, 756, 5.8)


WHEEL_R = 21.0


def _number_wheel(parent, x):
    """Drum with ten digits; only a slice shows through the window."""
    g = group("digits", (x, 0, 2.2 - WHEEL_R), parent)
    lathe("drum", [(0, -WHEEL_W / 2 + 0.3), (WHEEL_R - 0.5, -WHEEL_W / 2 + 0.3), (WHEEL_R, -WHEEL_W / 2 + 0.8), (WHEEL_R, WHEEL_W / 2 - 0.8),
                   (WHEEL_R - 0.5, WHEEL_W / 2 - 0.3), (0, WHEEL_W / 2 - 0.3)], "ivory", (0, 0, 0), 120, g).rotation_euler = (0, math.radians(90), 0)
    for n in range(10):
        a = 2 * math.pi * n / 10
        # Digits climb as the front of the wheel is pushed up.
        t = text(str(n), (-0.9, -math.sin(a) * (WHEEL_R + 0.05), math.cos(a) * (WHEEL_R + 0.05)), 10.6, "ink", rot=(a, 0, 0), parent=g, weight=0.12)
        del t
    for n in range(20):
        a = 2 * math.pi * (n + 0.5) / 20
        notch = box("grip", (2.2, 1.3, 0.8), (WHEEL_W / 2 - 1.6, -math.sin(a) * WHEEL_R, math.cos(a) * WHEEL_R), "void", 0.2, 2, parent=g)
        notch.rotation_euler[0] = a
    return g


def set_digit(parts, k, value):
    parts[f"digit.{k}"].rotation_euler[0] = -2 * math.pi * value / 10


def _key_scale(parent, parts, ink):
    """Five octaves printed on celluloid, with a brass cursor riding in a slot above."""
    xa, xb, y = STRIP
    a, c, mid = at(xa, y), at(xb, y), at((xa + xb) / 2, y)
    w = c[0] - a[0]
    white = [n for n in range(36, 97) if n % 12 in (0, 2, 4, 5, 7, 9, 11)]
    step = w / len(white)
    box("scale", (w + 7, 33, 1.0), (mid[0], mid[1], 0), mat("celluloid"), 0.4, parent=parent)
    for s in (-1, 1):
        for t in (-1, 1):
            screw((mid[0] + s * (w / 2 + 1.5), mid[1] + t * 13.5, 1.0), 1.5, s + t, "brass", parent)
    top, bottom = mid[1] + 12.5, mid[1] - 7.0
    for i in range(len(white) + 1):
        x = a[0] + step * i
        box("line", (0.35, top - bottom, 0.04), (x, (top + bottom) / 2, 1.0), ink, parent=parent)
    for yy in (top, bottom):
        box("line", (w, 0.35, 0.04), (mid[0], yy, 1.0), ink, parent=parent)
    index = {n: i for i, n in enumerate(white)}
    for n in range(36, 97):
        if n % 12 in (1, 3, 6, 8, 10):
            x = a[0] + step * index[n + 1]
            box("sharp", (step * 0.56, 12.2, 0.05), (x, top - 6.1, 1.0), ink, parent=parent)
        if n % 12 == 0:
            text(f"C{n // 12 - 1}", (a[0] + step * (index[n] + 0.5), bottom - 4.6, 1.05), 4.6, ink, parent=parent, weight=0.05)
    # Slot and cursor.
    sy = mid[1] + 25.0
    extrude("slot", [(px / M, py / M) for px, py in rack._rounded((w + 6) * M, 3.4 * M, 1.69 * M)], 0.06, "void", "XY", at=(mid[0], sy, 0), parent=parent)
    cur = group("cursor", (a[0], sy, 0), parent)
    extrude("frame", [(-5.5, -6.5), (-1.1, -11.2), (1.1, -11.2), (5.5, -6.5), (5.5, 5.5), (-5.5, 5.5)], 2.6, "brass", "XY", 0.6, 3, (0, 0, 0.8), cur)
    lathe("thumb", [(0, 9), (3.4, 9), (4.2, 8.2), (4.2, 3.4), (0, 3.4)], "brass", (0, -0.2, 0), 28, cur, False)
    extrude("tip", [(-0.28, -18.0), (0.28, -18.0), (0.28, -11), (-0.28, -11)], 0.6, mat("red"), "XY", at=(0, 0, 1.9), parent=cur)
    parts["cursor"] = cur
    parts["white"] = white
    parts["scale"] = (a[0], step, index)


def note_x(parts, note):
    """Board X of a note's key centre on the scale."""
    x0, step, index = parts["scale"]
    if note in index:
        return x0 + step * (index[note] + 0.5)
    return x0 + step * index[note + 1]


def materials(parts):
    import finishes as f
    f.TABLE.update({
        "gengrey": lambda: f._enamel("gen.grey", (0.150, 0.156, 0.150), 0.42),
        "partition": lambda: b.metal("partition", (0.33, 0.33, 0.32), 0.38, 0.5),
        "lacquered": lambda: b.metal("lacquered", (0.52, 0.235, 0.105), 0.32, 0.5, (0.20, 0.075, 0.035)),
        "enamelwire": lambda: b.plastic("enamel.wire", (0.105, 0.018, 0.012), 0.26, scratch=0.5),
        "cotton": lambda: b.felt("cotton", (0.50, 0.42, 0.28)),
        "cadmium": lambda: b.metal("cadmium", (0.44, 0.345, 0.175), 0.36, 0.55, (0.20, 0.14, 0.06)),
        "redpaper": lambda: b.plastic("red.paper", (0.085, 0.017, 0.012), 0.5, scratch=0.3),
        "wax": lambda: b.paper("wax", (0.40, 0.235, 0.115)),
        "amp_grey": lambda: f._enamel("amp.grey", (0.165, 0.174, 0.170), 0.36),
        "service_grey": lambda: f._hammertone("service.grey", (0.072, 0.079, 0.076), 0.35),
        "celluloid": lambda: b.plastic("celluloid", (0.62, 0.545, 0.385), 0.28, grime=0.10, scratch=0.9),
    })
    parts["lm"] = lm.leslie_set()


def build():
    stage.reset()
    b._cache.clear()
    b._fonts.clear()
    parts = {}
    materials(parts)
    board = group("board")
    board.rotation_euler = (math.radians(90), 0, 0)
    # Shelf and the dark inside of the case.
    shelf = at(640, 372, -120)
    box("shelf", (1100, 12, 395), (0, shelf[1] - 8, -420), parts["lm"]["shelf"], 1.0, parent=board)
    box("caseback", (1300, 620, 10), (0, at(0, 210, -430)[1], -430), b.mat("walnut"), 0.5, parent=board)
    generator(board, parts)
    preamp(board, parts)
    panel(board, parts)
    parts["board"] = board
    cam = stage.Camera((0.0, -DEPTH * M, 0.0), FOCAL, VX, VY)

    def light(x, y, z, tx, ty, tz, size, power, colour, name, spread=180):
        p, t = at(x, y), at(tx, ty)
        return stage.area((p[0] * M, -z * M, p[1] * M), (t[0] * M, -tz * M, t[1] * M), size, power, colour, name, spread=spread)

    light(260, -760, 760, 560, 420, -60, (0.62, 0.46), 15, (1.0, 0.89, 0.75), "key")
    light(1500, 120, 900, 760, 420, -100, (0.7, 0.7), 3.6, stage.COOL, "fill")
    light(900, -330, -60, 880, 230, -240, (0.9, 0.12), 3.0, stage.WARM, "rim")
    stage.world(strength=0.02)
    rest(parts)
    return cam, parts


DEFAULTS = {"leakage": .30, "ageing": .25, "noise": .25, "ao28_drive": .25, "keyclick": .45, "loading": .35, "pedal": .25}


def set_selector(parts, name, t):
    """t runs 0 to 2 over the three stops."""
    parts["knob." + name].rotation_euler[2] = math.radians(50 - 50 * t)


def rest(parts):
    for n, v in DEFAULTS.items():
        rack.set_knob(parts, n, v)
    set_selector(parts, "tonewheels", 0)
    set_selector(parts, "oversampling", 1)
    for n in TOGGLES:
        rack.set_toggle(parts, n, 0.0 if n in ("split", "bypass") else 1.0)
    for k in range(3):
        set_digit(parts, k, 0)
    parts["cursor"].location[0] = note_x(parts, 60) * M
    turn(parts, 0)


# ---------------------------------------------------------------- final frames
SPIN_BOX = (96, 184, 858, 356)
VALVE_BOX = (852, 140, 1190, 330)
SPIN_FRAMES, KNOB_FRAMES, STOP_FRAMES, TOGGLE_FRAMES, DIGIT_FRAMES = 8, 64, 9, 5, 40


def boxes(cam, parts):
    from rotary import turning_box
    out = {"spin": SPIN_BOX, "valves": VALVE_BOX}
    sweep = (0, .125, .25, .375, .5, .625, .75, .875, 1)
    for n in KNOBS:
        out["knob." + n] = turning_box(cam, parts["knob." + n], [lambda v=v: rack.set_knob(parts, n, v) for v in sweep], 7)
    for n in SELECTORS:
        out["knob." + n] = turning_box(cam, parts["knob." + n], [lambda v=v: set_selector(parts, n, 2 * v) for v in sweep], 7)
    for n in TOGGLES:
        out["toggle." + n] = turning_box(cam, parts["toggle." + n], [lambda v=v: rack.set_toggle(parts, n, v) for v in (0, .5, 1)], 9)
    for k in range(3):
        x, y = SERIAL
        cx = x + (k - 1) * (WHEEL_W + 2.0) * SCALE
        out[f"digit.{k}"] = (round(cx - WHEEL_W * SCALE / 2), y - 20, round(cx + WHEEL_W * SCALE / 2), y + 20)
    rest(parts)
    return out


def final(raw, jobs):
    cam, parts = build()
    area_of = boxes(cam, parts)
    os.makedirs(raw, exist_ok=True)
    notes = [round(VX + note_x(parts, n) * FOCAL / DEPTH, 2) for n in range(36, 97)]
    with open(os.path.join(raw, "boxes.json"), "w") as f:
        json.dump({"boxes": area_of, "notes": notes}, f, indent=1)

    def strip(name, count, pose, samples, folder=None):
        folder = os.path.join(raw, folder or name)
        os.makedirs(folder, exist_ok=True)
        cam.frame(*area_of[name], 2.0)
        stage.quality(samples, 0.0)
        for i in range(count):
            path = os.path.join(folder, f"{i:03d}.png")
            if not os.path.exists(path):
                pose(i)
                stage.render(path)
        rest(parts)

    for job in jobs:
        if job == "plate":
            path = os.path.join(raw, "plate.png")
            if not os.path.exists(path):
                cam.frame(0, stage.RAIL, stage.WIDTH, stage.HEIGHT, 2.0)
                stage.quality(128, 0.0, threshold=0.014)
                stage.render(path)
        elif job == "spin":
            strip("spin", SPIN_FRAMES, lambda i: turn(parts, i / SPIN_FRAMES), 40)
        elif job == "valves":
            glow = next(n for n in parts["heaters"].node_tree.nodes if n.type == "BSDF_PRINCIPLED").inputs["Emission Strength"]
            lit = glow.default_value
            glow.default_value = 0.0
            strip("valves", 1, lambda i: None, 128)
            glow.default_value = lit
        elif job == "knobs":
            for n in KNOBS:
                strip("knob." + n, KNOB_FRAMES, lambda i: rack.set_knob(parts, n, i / (KNOB_FRAMES - 1)), 32)
        elif job == "switches":
            for n in SELECTORS:
                strip("knob." + n, STOP_FRAMES, lambda i: set_selector(parts, n, 2 * i / (STOP_FRAMES - 1)), 64)
            for n in TOGGLES:
                strip("toggle." + n, TOGGLE_FRAMES, lambda i: rack.set_toggle(parts, n, i / (TOGGLE_FRAMES - 1)), 64)
            for k in range(3):
                strip(f"digit.{k}", DIGIT_FRAMES, lambda i: set_digit(parts, k, 10 * i / DIGIT_FRAMES), 48)
        elif job == "cursor":
            # The cursor alone, with the shadow it throws, so it can sit on any key.
            everything = [o for o in bpy.data.objects if o.type in ("MESH", "CURVE", "FONT")]
            mine = set(parts["cursor"].children_recursive)
            ground = [o for o in everything if o.name.split(".")[0] in ("panel", "scale")]
            for o in everything:
                o.visible_camera = o in mine or o in ground
            for o in ground:
                o.is_shadow_catcher = True
            # Print lying on the ground would count as shade over all of it.
            printed = [o for o in everything if o.name.split(".")[0] in ("line", "sharp", "slot", "text")]
            for o in printed:
                o.hide_render = True
            x = VX + note_x(parts, 66) * FOCAL / DEPTH
            parts["cursor"].location[0] = note_x(parts, 66) * M
            cam.frame(round(x) - 18, 622, round(x) + 30, 686, 2.0)
            stage.quality(160, 0.0)
            stage.render(os.path.join(raw, "cursor.png"), alpha=True)
            with open(os.path.join(raw, "cursor.json"), "w") as f:
                json.dump({"x": x - (round(x) - 18), "y": 622}, f)
            for o in everything:
                o.visible_camera = True
            for o in printed:
                o.hide_render = False
            for o in ground:
                o.is_shadow_catcher = False
            rest(parts)
        elif job == "rest":
            pass


def main():
    if sys.argv[1] == "final":
        final(sys.argv[2], sys.argv[3:])
        return
    x0, y0, x1, y1, density, spp = map(float, sys.argv[3:9])
    cam, parts = build()
    cam.frame(x0, y0, x1, y1, density)
    stage.quality(int(spp), 0.0)
    stage.render(sys.argv[2])


if __name__ == "__main__":
    main()
