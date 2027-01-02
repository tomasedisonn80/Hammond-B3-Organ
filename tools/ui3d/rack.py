"""A 12U rack of outboard: line amplifier, equalizer, reverberation, microphones, Leslie.

Panel space is millimetres: X right from the panel's centre, Y up from the top
of the rack (so panels sit at negative Y), Z out towards the viewer.
"""
import math

import bpy

import b3scene as b
from b3scene import M, box, extrude, group, lathe, screw, text
from finishes import mat

U = 44.45
W = 482.6

# Control centres, in panel millimetres. The screen code gets its hit areas and
# frame positions from the same table through export().
UNITS = {"line": (0, 3), "eq": (3, 2), "reverb": (5, 2), "mics": (7, 2), "leslie": (9, 3)}


def centre(unit):
    start, n = UNITS[unit]
    return -(start + n / 2) * U


KNOBS = {   # name: (unit, x, y within the unit, style)
    "gain": ("line", 99.0, 7.0, "large"),
    "eq_low": ("eq", -86.0, 6.5, "skirt"),
    "eq_mid": ("eq", 40.0, 6.5, "skirt"),
    "eq_high": ("eq", 166.0, 6.5, "skirt"),
    "spring_mix": ("reverb", -139.0, 6.5, "cap"),
    "spring_decay": ("reverb", -62.0, 6.5, "cap"),
    "room_mix": ("reverb", 104.0, 6.5, "cap"),
    "room_size": ("reverb", 181.0, 6.5, "cap"),
    "mic_distance": ("mics", 40.0, 6.5, "round"),
    "mic_spread": ("mics", 166.0, 6.5, "round"),
    "drive": ("leslie", -17.0, -7.0, "beak"),
    "balance": ("leslie", 53.0, -7.0, "beak"),
    "rise": ("leslie", 123.0, -7.0, "beak"),
    "fall": ("leslie", 193.0, -7.0, "beak"),
}
GROW = {"large": 1.0, "skirt": 1.16, "cap": 1.22, "round": 1.24, "beak": 1.14}
DIAL = {"large": 28.0, "skirt": 23.6, "cap": 19.6, "round": 23.2, "beak": 21.0}
TOGGLES = {
    "limiter": ("line", 171.0, 9.0),
    "eq": ("eq", -188.0, 4.0),
    "spring": ("reverb", -205.0, 4.0),
    "room": ("reverb", 38.0, 4.0),
    "cabinet": ("leslie", -79.0, 28.0),
    "model": ("leslie", -79.0, -32.0),
}
LEVER = ("leslie", -157.0, 26.0)
METERS = {"vu_left": ("line", -133.0, 5.0), "vu_right": ("line", -11.0, 5.0)}
METER_SCALE = 1.16


def at(unit, x, y, z=0.0):
    return (x, centre(unit) + y, z)


def ring(parent, x, y, r, marks, ink, cap=5.8, tick=3.4, out=8.4, font="routed-gothic"):
    """Dial marks: (degrees clockwise from 12, label or None)."""
    for deg, label in marks:
        a = math.radians(deg)
        long = tick if label is not None else tick * 0.62
        t = box("tick", (0.62 if label is not None else 0.45, long, 0.05),
                (x + (r + long / 2) * math.sin(a), y + (r + long / 2) * math.cos(a), 0.0), mat(ink), parent=parent)
        t.rotation_euler[2] = -a
        if label:
            text(label, (x + (r + out) * math.sin(a), y + (r + out) * math.cos(a), 0.05), cap, mat(ink), font,
                 parent=parent, weight=0.05)


def tens(step=1):
    return [(-135 + 27 * i, str(i) if i % step == 0 else None) for i in range(11)]


def decibels():
    marks = []
    for i in range(-6, 7):
        db = i * 2
        label = None
        if db % 4 == 0:
            label = "0" if db == 0 else f"{abs(db)}"
        marks.append((db / 12 * 135, label))
    return marks


def knob(name, parent, parts, where=None, style=None):
    """`where` places a knob outside the rack, in the parent's own millimetres."""
    if where is None:
        unit, x, y, style = KNOBS[name]
        where = at(unit, x, y, 0.3)
    o = group("knob." + name, where, parent)
    if style == "beak":      # Chicken-head pointer
        lathe("skirt", [(0, 3.4), (13.4, 3.4), (15.0, 2.2), (15.4, 0)], "bakelite", (0, 0, 0), 80, o)
        extrude("beak", [(-5.2, -10.5), (-2.2, -13.4), (2.2, -13.4), (5.2, -10.5), (5.6, 0), (2.8, 10), (1.1, 17.4),
                         (-1.1, 17.4), (-2.8, 10), (-5.6, 0)], 12.0, "bakelite", "XY", 1.7, 5, (0, 0, 3.2), o)
        extrude("line", [(-0.65, 4), (0.65, 4), (0.5, 16.2), (-0.5, 16.2)], 0.12, "whitefill", "XY", at=(0, 0, 15.2), parent=o)
    else:
        r, h, flutes, body, skirt = {
            "large": (18.5, 21.0, 40, "bakelite", 25.0),
            "skirt": (12.2, 17.0, 24, "bakelite", 18.6),
            "cap": (14.0, 16.5, 36, "bakelite", 0.0),
            "round": (13.2, 15.5, 18, "brown", 16.8),
        }[style]
        z = 0.0
        if skirt:
            z = 5.0 if style == "large" else 4.2
            lathe("skirt", [(0, z), (r + 1.0, z), (skirt - 1.6, 1.9), (skirt - 0.3, 1.5), (skirt, 0.9), (skirt, 0)],
                  body, (0, 0, 0), 120, o)
        # Fluted barrel, drawn as one closed outline so the grip catches light evenly.
        pts = []
        per = 8
        for i in range(flutes * per):
            a = 2 * math.pi * i / (flutes * per)
            p = (i % per) / per
            dip = 0.85 * max(0.0, math.sin(math.pi * p)) ** 1.5 * (r / 13)
            pts.append(((r - dip) * math.cos(a), (r - dip) * math.sin(a)))
        extrude("barrel", pts, h - z, body, "XY", 0.9, 3, (0, 0, z), o)
        if style == "cap":
            lathe("inlay", [(0, 0.55), (r - 2.9, 0.55), (r - 2.5, 0.35), (r - 2.5, 0.0)], mat("spun"), (0, 0, h), 96, o)
            extrude("line", [(-0.7, r * 0.34), (0.7, r * 0.34), (0.7, r - 2.8), (-0.7, r - 2.8)], 0.08, "ink", "XY",
                    at=(0, 0, h + 0.55), parent=o)
        else:
            lathe("dish", [(0, 0.02), (r * 0.60, 0.05), (r * 0.72, 0.30), (r * 0.78, 0.30)], body, (0, 0, h), 96, o)
            extrude("line", [(-0.75, r * 0.18), (0.75, r * 0.18), (0.75, r - 1.6), (-0.75, r - 1.6)], 0.10, "whitefill", "XY",
                    at=(0, 0, h + 0.28), parent=o)
        if skirt:   # Index on the skirt as well, where the eye reads the dial.
            mark = extrude("index", [(-0.7, 0), (0.7, 0), (0.7, skirt - r - 2.2), (-0.7, skirt - r - 2.2)], 0.10,
                           "whitefill", "XY", at=(0, r + 0.7, z + 0.02), parent=o)
            mark.rotation_euler[0] = -math.atan2(z - 1.9, skirt - 1.6 - r - 1.0)
    o.scale = (GROW[style],) * 3
    parts["knob." + name] = o
    return o


def set_knob(parts, name, value):
    parts["knob." + name].rotation_euler[2] = -math.radians(-135 + 270 * value)


def toggle(name, parent, parts, where=None):
    base = at(*TOGGLES[name]) if where is None else where
    lathe("washer", [(0, 0.8), (8.6, 0.8), (9.0, 0.4), (9.0, 0)], "nickel", base, 64, parent)
    lathe("nut", [(0, 3.6), (4.6, 3.6), (5.2, 3.2), (7.4, 3.0), (7.8, 2.5), (7.8, 0.8)], "nickel", base, 6, parent, False)
    lathe("collar", [(0, 5.6), (3.9, 5.6), (4.4, 5.1), (4.4, 3.0)], "nickel", base, 48, parent)
    o = group("toggle." + name, (base[0], base[1], base[2] + 2.6), parent)
    lathe("bat", [(1.6, 0), (1.8, 5), (2.9, 13), (3.9, 19), (4.0, 22), (3.3, 24.4), (1.7, 25.5), (0, 25.8)], "nickel",
          (0, 0, 0), 40, o)
    parts["toggle." + name] = o


def set_toggle(parts, name, value):
    """0 down, 1 up."""
    parts["toggle." + name].rotation_euler[0] = math.radians(24 - 48 * value)


def panel(name, finish, parent, handles=False):
    start, n = UNITS[name]
    y = centre(name)
    h = n * U - 0.9
    box("panel." + name, (W - 0.6, h, 3.2), (0, y, -3.2), mat(finish), 0.55, 3, parent=parent)
    for sx in (-1, 1):
        for k in range(n):
            if n > 2 and k == 1:
                continue
            sy = -(start + k + (0.25 if k == 0 else 0.75)) * U if n > 1 else y
            lathe("cup", [(0, 1.0), (4.0, 1.0), (6.6, 1.5), (7.3, 0.9), (7.5, 0)], "nickel", (sx * 233.0, sy, 0), 48, parent)
            screw((sx * 233.0, sy, 0.9), 4.3, (sy * 1.7 + sx) % 3.1, parent=parent)
    if handles:
        for sx in (-1, 1):
            pts = [(0, -44, 0), (0, -44, 24), (0, -38, 30.5), (0, 0, 31), (0, 38, 30.5), (0, 44, 24), (0, 44, 0)]
            _tube("handle", [(sx * 211.5, y + p[1], p[2]) for p in pts], 3.9, "nickel", parent)
            for s in (-1, 1):
                lathe("ferrule", [(0, 2.6), (5.6, 2.6), (6.6, 1.6), (7.0, 0)], "nickel", (sx * 211.5, y + s * 44, 0), 40, parent)


def _tube(name, pts, radius, material, parent, tension=0.5):
    c = bpy.data.curves.new(name, "CURVE")
    c.dimensions = "3D"
    c.bevel_depth = radius * M
    c.bevel_resolution = 6
    c.resolution_u = 16
    s = c.splines.new("BEZIER")
    s.bezier_points.add(len(pts) - 1)
    for bp, p in zip(s.bezier_points, pts):
        bp.co = tuple(v * M for v in p)
        bp.handle_left_type = bp.handle_right_type = "AUTO"
    return b.add(c, name, mat(material), parent)


def label(body, unit, x, y, cap, ink, parent, font="routed-gothic", spacing=1.06, weight=0.07, **kw):
    return text(body, at(unit, x, y, 0.04), cap, mat(ink), font, parent=parent, spacing=spacing, weight=weight, **kw)


def vu_fraction(vu):
    """Needle travel, 0 at rest to 1 at +3, as an average-reading movement gives it."""
    return 10 ** ((vu - 3) / 20)


VU_SWEEP = 80.0


def meter(name, parent, parts):
    unit, x, y = METERS[name]
    o = group("meter." + name, at(unit, x, y), parent)
    o.scale = (METER_SCALE,) * 3
    w, h = 100.0, 88.0
    # Moulded case: a frame around the window, with the deep lower lip over the movement.
    outline = [(px / M, py / M) for px, py in _rounded(w * M, h * M, 7 * M)]
    window = [(px / M, py / M) for px, py in _rounded(86 * M, 52 * M, 4 * M, 0, 11.5 * M)]
    _frame("case", outline, window, 15.0, "bakelite", o, 1.6)
    box("lip", (86, 19, 4.0), (0, -29.5, 13.2), "bakelite", 1.5, 4, parent=o)
    lathe("zero", [(0, 1.3), (3.0, 1.3), (3.9, 0.5), (3.9, 0)], "bakelite", (0, -29.5, 17.2), 40, o)
    box("zeroslot", (6.0, 0.9, 0.5), (0, -29.5, 18.15), "void", parent=o)
    for sx in (-1, 1):
        screw((sx * 43, -36.6, 15.0), 2.0, sx * 0.6, parent=o)
    # Printed card.
    box("card", (88, 58, 0.6), (0, 10, 0.6), mat("card"), parent=o)
    pivot = (0.0, -31.0)
    R = 52.5
    zc = 1.25

    def polar(f, r):
        a = math.radians((f - 0.5) * VU_SWEEP)
        return pivot[0] + r * math.sin(a), pivot[1] + r * math.cos(a), a

    def arc(f0, f1, r0, r1, ink):
        n = 48
        pts = [polar(f0 + (f1 - f0) * i / n, r1)[:2] for i in range(n + 1)]
        pts += [polar(f1 + (f0 - f1) * i / n, r0)[:2] for i in range(n + 1)]
        extrude("arc", pts[::-1], 0.03, mat(ink), "XY", at=(0, 0, zc), parent=o)

    zero = vu_fraction(0)
    arc(vu_fraction(-20), zero, R, R + 0.7, "ink")
    arc(zero, 1.0, R, R + 2.2, "red")
    for vu in (-20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3):
        f = vu_fraction(vu)
        ink = "red" if vu > 0 else "ink"
        px, py, a = polar(f, R + 3.0)
        t = box("mark", (0.7, 5.2, 0.03), (px, py, zc), mat(ink), parent=o)
        t.rotation_euler[2] = -a
        px, py, a = polar(f, R + 9.4)
        body = str(abs(vu))
        text(body, (px, py, zc + 0.03), 4.9 if vu in (-20, -10, 0, 3) else 4.4, mat(ink), "routed-gothic", rot=(0, 0, -a), parent=o, weight=0.06)
    for pct in range(0, 101, 10):   # Lower percentage scale, unlabelled ticks
        px, py, a = polar(pct / 100 * zero, R - 2.0)
        t = box("pct", (0.35, 2.6 if pct % 50 else 3.6, 0.03), (px, py, zc), mat("ink"), parent=o)
        t.rotation_euler[2] = -a
    text("VU", (0, 1.0, zc + 0.03), 7.6, mat("ink"), "routed-gothic-wide", parent=o, weight=0.1)
    # Needle: a flattened tube with a blade tip.
    n = group("needle." + name, (pivot[0], pivot[1], 4.6), o)
    extrude("blade", [(-0.75, 0), (0.75, 0), (0.42, 34), (0.28, R + 4), (-0.28, R + 4), (-0.42, 34)], 0.35, mat("ink"), "XY", parent=n)
    parts["needle." + name] = n
    box("pane", (87, 53, 1.2), (0, 11.5, 11.2), mat("glass"), 0.0, parent=o)
    # Two grain-of-wheat lamps above the card, out of sight behind the bezel.
    for sx in (-1, 1):
        d = bpy.data.lights.new("lamp", "AREA")
        d.shape, d.size, d.size_y = "RECTANGLE", 30 * M, 4 * M
        d.energy = 0.050
        d.color = (1.0, 0.74, 0.43)
        lo = bpy.data.objects.new("lamp", d)
        bpy.context.scene.collection.objects.link(lo)
        lo.parent = o
        lo.location = (sx * 22 * M, 36.2 * M, 9.0 * M)
        lo.rotation_euler = (math.radians(-62), 0, 0)
        lo.visible_camera = False
    return o


def set_needle(parts, name, fraction):
    parts["needle." + name].rotation_euler[2] = -math.radians((fraction - 0.5) * VU_SWEEP)


def _rounded(w, h, r, cx=0.0, cy=0.0, n=8):
    pts = []
    for sx, sy, start in ((1, 1, 0), (-1, 1, 90), (-1, -1, 180), (1, -1, 270)):
        for i in range(n + 1):
            a = math.radians(start + 90 * i / n)
            pts.append((cx + sx * (w / 2 - r) + r * math.cos(a), cy + sy * (h / 2 - r) + r * math.sin(a)))
    return pts


def _frame(name, outline, hole, depth, material, parent, edge):
    import geo
    obj = geo.plate(name, [(x * M, y * M) for x, y in outline], depth * M, mat(material), parent,
                    [[(x * M, y * M) for x, y in hole]], edge * M)
    return obj


def lever(parent, parts):
    """The organ's own half-moon speed switch, let into the panel."""
    unit, x, y = LEVER
    hub = group("moon", at(unit, x, y), parent)
    r = 57.0
    pts = [(-r, 10)] + [(-r * math.cos(t), -r * math.sin(t) * 0.96) for t in [math.pi * i / 48 for i in range(49)]] + [(r, 10)]
    extrude("moonbody", pts, 9.0, "bakelite", "XY", 2.0, 5, (0, 0, 0), hub)
    extrude("moonplate", [(px * 0.91, py * 0.91 + 0.5) for px, py in pts], 0.7, "enamel", "XY", 0.25, 2, (0, 0, 9.0), hub)
    for body, a in (("CHORALE", 52), ("STOP", 0), ("TREMOLO", -52)):
        t = math.radians(a)
        text(body, (-math.sin(t) * 42, -math.cos(t) * 42 + 1, 9.76), 6.3, "whitefill", rot=(0, 0, -t), parent=hub, weight=0.07)
    for sx in (-1, 1):
        screw((sx * 42, 3.2, 9.7), 2.6, sx, parent=hub)
    lathe("moonnut", [(0, 3), (6, 3), (7, 2.2), (7.4, 0)], "nickel", (0, -2, 9.7), 40, hub)
    o = group("lever", (0, -2, 12.0), hub)
    extrude("arm", [(-3.2, 4), (-4.8, -6), (-4.4, -20), (-5.6, -27), (-3.4, -32), (3.4, -32), (5.6, -27), (4.4, -20), (4.8, -6), (3.2, 4)],
            7.0, "bakelite", "XY", 1.8, 5, (0, 0, 0.5), o)
    extrude("armline", [(-0.6, -29.5), (0.6, -29.5), (0.6, -17), (-0.6, -17)], 0.15, "whitefill", "XY", at=(0, 0, 7.5), parent=o)
    parts["lever"] = o


def set_lever(parts, position):
    """0 chorale, 1 stop, 2 tremolo; fractions in between."""
    parts["lever"].rotation_euler[2] = -math.radians(52 * (1 - position))


def cannon(x, y, unit, parent):
    """Panel socket with a plug and cable in it."""
    p = at(unit, x, y)
    extrude("flange", [(px / M, py / M) for px, py in _rounded(27 * M, 33 * M, 4 * M)], 2.2, "nickel", "XY", 0.5, 3, p, parent)
    lathe("shell", [(9.0, 24), (9.4, 24.4), (9.8, 24), (10.2, 10), (11.2, 9), (11.2, 2)], "nickel", p, 64, parent)
    lathe("grip", [(9.6, 24), (9.6, 44), (8.2, 50), (5.0, 54), (4.4, 66), (0, 66)], "nickel", p, 64, parent)
    lathe("boot", [(5.2, 52), (4.7, 74), (0, 74)], "rubber", p, 40, parent)
    for s in (-1, 1):
        screw((p[0] + s * 10.0, p[1] - s * 12.8, 2.2), 1.9, 0.4 * s, parent=parent)
    return p


def build(parent=None):
    parts = {}
    rack = group("rack", parent=parent)
    rack.rotation_euler = (math.radians(90), 0, 0)
    H = 12 * U
    # Walnut cheeks, top and bottom, and the steel rails behind the panel edges.
    t, depth = 18.0, 330.0
    for sx in (-1, 1):
        box("cheek", (t, H + 2 * t, depth), (sx * (W / 2 + t / 2), -H / 2, 6 - depth), "walnut_y", 2.2, 4, parent=rack)
    for y in (t / 2 + 0.2, -H - t / 2 - 0.2):
        box("board", (W, t, depth - 6), (0, y, 3 - depth), "walnut", 1.6, 3, parent=rack)
    box("dark", (W, H, 4), (0, -H / 2, -30), "void", parent=rack)

    def dial(name, marks, ink="whitefill", **kw):
        unit, kx, ky, style = KNOBS[name]
        u = at(unit, kx, ky)
        ring(rack, u[0], u[1], DIAL[style], marks, ink, **kw)

    # ---- Line amplifier
    panel("line", "hammer_green", rack, True)
    for n in METERS:
        meter(n, rack, parts)
    label("LEFT", "line", -133, -55.5, 5.8, "whitefill", rack)
    label("RIGHT", "line", -11, -55.5, 5.8, "whitefill", rack)
    dial("gain", [((db + 24) / 36 * 270 - 135, None if db % 6 else ("0" if db == 0 else f"{abs(db)}")) for db in range(-24, 13, 2)],
         tick=3.8, out=9.8)
    gx = KNOBS["gain"][1]
    label("OUTPUT", "line", gx, -52, 6.8, "whitefill", rack)
    label("-", "line", gx - 38, -31, 7.0, "whitefill", rack)
    label("+", "line", gx + 38, -31, 7.0, "whitefill", rack)
    label("IN", "line", 171, 38, 5.8, "whitefill", rack)
    label("OUT", "line", 171, -20, 5.8, "whitefill", rack)
    label("LIMITER", "line", 171, -52, 6.8, "whitefill", rack)

    # ---- Equalizer
    panel("eq", "slate", rack)
    for n, top in (("eq_low", "115 CPS"), ("eq_mid", "1 KC"), ("eq_high", "4.5 KC")):
        kx = KNOBS[n][1]
        dial(n, decibels())
        label(top, "eq", kx, -35.5, 6.6, "whitefill", rack)
        label("-", "eq", kx - 36, -19, 6.4, "whitefill", rack)
        label("+", "eq", kx + 36, -19, 6.4, "whitefill", rack)
    label("IN", "eq", -188, 30.5, 5.8, "whitefill", rack)
    label("OUT", "eq", -188, -21.5, 5.8, "whitefill", rack)
    label("EQUALIZER", "eq", -188, -35.5, 6.6, "whitefill", rack)

    # ---- Reverberation
    panel("reverb", "brushed", rack)
    for n, body in (("spring_mix", "MIX"), ("spring_decay", "DECAY"), ("room_mix", "MIX"), ("room_size", "SIZE")):
        dial(n, tens(2), "ink")
        label(body, "reverb", KNOBS[n][1], -35.5, 6.6, "ink", rack)
    for n, body in (("spring", "SPRING"), ("room", "ROOM")):
        kx = TOGGLES[n][1]
        label("IN", "reverb", kx, 30.5, 5.8, "ink", rack)
        label("OUT", "reverb", kx, -21.5, 5.8, "ink", rack)
        label(body, "reverb", kx, -35.5, 6.6, "ink", rack)
    u = at("reverb", -6, 0)
    box("rule", (0.6, 70, 0.05), (u[0], u[1], 0), "ink", parent=rack)

    # ---- Microphones
    panel("mics", "wrinkle", rack)
    plugs = [cannon(-188, -6, "mics", rack), cannon(-118, -6, "mics", rack)]
    label("LEFT", "mics", -188, 31, 6.6, "whitefill", rack)
    label("RIGHT", "mics", -118, 31, 6.6, "whitefill", rack)
    dial("mic_distance", [((ft * 0.3048 - 0.28) / 1.22 * 270 - 135, str(int(ft)) if ft == int(ft) else None)
                          for ft in (1, 1.5, 2, 2.5, 3, 3.5, 4, 4.5, 5)])
    label("DISTANCE, FEET", "mics", 40, -35.5, 6.6, "whitefill", rack)
    dial("mic_spread", [(d / 180 * 270 - 135, str(d) if d % 45 == 0 else None) for d in range(0, 181, 15)], out=9.4)
    label("SPREAD, DEGREES", "mics", 166, -35.5, 6.6, "whitefill", rack)
    for i, p in enumerate(plugs):
        end = (-330 - 22 * i, p[1] - 38 - 10 * i, 52 + 16 * i)
        _tube("lead", [(p[0], p[1], 68), (p[0] - 3, p[1] - 3, 88), (p[0] - 34, p[1] - 13, 106 + 6 * i),
                       (p[0] - 96, p[1] - 22 - 4 * i, 92), (-262, p[1] - 26 - 7 * i, 50 + 8 * i), end,
                       (-400 - 20 * i, p[1] - 170, 40), (-430, p[1] - 420, 10)], 3.1, "cord", rack)

    # ---- Leslie
    panel("leslie", "leather", rack)
    lever(rack, parts)
    for n, body in (("drive", "DRIVE"), ("balance", "BALANCE"), ("rise", "RISE"), ("fall", "FALL")):
        kx, ky = KNOBS[n][1:3]
        if n == "balance":
            dial(n, [(-135 + 27 * i, None) for i in range(11)])
            label("DRUM", "leslie", kx - 21, ky - 27, 5.2, "whitefill", rack, "routed-gothic-narrow")
            label("HORN", "leslie", kx + 21, ky - 27, 5.2, "whitefill", rack, "routed-gothic-narrow")
        else:
            dial(n, tens(2))
        label(body, "leslie", kx, -50.5, 6.8, "whitefill", rack)
    label("LESLIE", "leslie", 88, 46.5, 9.0, "whitefill", rack, "routed-gothic-wide", 1.45, 0.12)
    label("IN", "leslie", -79, 54.5, 5.8, "whitefill", rack)
    label("OUT", "leslie", -79, 3.5, 5.8, "whitefill", rack)
    label("147", "leslie", -79, -7.5, 5.8, "whitefill", rack)
    label("122", "leslie", -79, -57.5, 5.8, "whitefill", rack)
    for n in KNOBS:
        knob(n, rack, parts)
    for n in TOGGLES:
        toggle(n, rack, parts)
    rest(parts)
    return rack, parts


DEFAULTS = {"gain": 24 / 36, "eq_low": .5, "eq_mid": .5, "eq_high": .5, "spring_mix": .2, "spring_decay": .45,
            "room_mix": .18, "room_size": .5, "mic_distance": .35, "mic_spread": .75, "drive": .3, "balance": .5,
            "rise": .5, "fall": .5}


def rest(parts):
    for n, v in DEFAULTS.items():
        set_knob(parts, n, v)
    for n in TOGGLES:
        set_toggle(parts, n, 0.0 if n in ("model", "room", "eq") else 1.0)
    for n in METERS:
        set_needle(parts, n, 0.0)
    set_lever(parts, 0)
