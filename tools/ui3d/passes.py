"""Render the play screen's layers and pack them as the editor's artwork.

    python passes.py WORK render [--samples 96] [--only keys0,bars]
    python passes.py WORK pack

`render` leaves one PNG per layer and frame in WORK and can be stopped and resumed;
`pack` writes assets/ui/art/console.*.jpg and src/ui/ConsoleArt.inc.

The plate is the console with its moving parts taken out of the picture, though
still casting their shadows. Every moving part is then a cut-out in each of its
poses. Neighbours are split between two renders so that they never touch, then
trimmed apart and laid out on one sheet per family.
"""
import argparse
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402

import artfile  # noqa: E402

KNOB_FRAMES, LEVER_FRAMES, POT_FRAMES, SWELL_FRAMES = 12, 11, 91, 25
TABLETS = ["tab.vib_upper", "tab.vib_lower", "tab.perc_on", "tab.perc_volume", "tab.perc_decay", "tab.perc_harmonic"]


class Shoot:
    def __init__(self, work, samples, only):
        import bpy
        import console
        import b3scene
        self.bpy, self.c, self.b = bpy, console, b3scene
        self.work, self.samples, self.only = work, samples, only
        self.parts, self.info = console.build(samples, 1.0)
        self.owner = {}
        for name, o in self.parts.items():
            for x in [o] + list(o.children_recursive):
                self.owner[x.name] = name
        self.things = [o for o in bpy.context.scene.objects if o.type in ("MESH", "FONT", "CURVE")]

    # ---- geometry of the picture
    def points(self, name):
        self.bpy.context.view_layer.update()
        pts = []
        for o in [self.parts[name]] + list(self.parts[name].children_recursive):
            if o.type == "EMPTY":
                continue
            verts = [v.co for v in o.data.vertices] if o.type == "MESH" else [self.b.mathutils.Vector(c) for c in o.bound_box]
            pts += [self.b.project(o.matrix_world @ v) for v in verts]
        return pts

    def axis(self, name):
        """The line x = a + b y the part lies along in the picture."""
        pts = np.array(self.points(name))
        b, a = np.polyfit(pts[:, 1], pts[:, 0], 1)
        return float(a), float(b)

    def box(self, name, pad=3):
        """Picture bounds of a part as posed now."""
        pts = self.points(name)
        xs, ys = [p[0] for p in pts], [p[1] for p in pts]
        return (max(0, math.floor(min(xs)) - pad), max(0, math.floor(min(ys)) - pad),
                min(2560, math.ceil(max(xs)) + pad), min(1600, math.ceil(max(ys)) + pad))

    def card(self):
        c, yh, z = self.c, self.info["yh"], self.info["lid_z"] + 1
        y = yh + 9 + 24.5
        a = self.b.project([v * c.M for v in (c.CARD[0] + 4, y + 13, z)])
        b = self.b.project([v * c.M for v in (c.CARD[1] - 4, y - 13, z)])
        return [(round(a[0]), round(a[1]), round(b[0]), round(b[1]))]

    # ---- what the camera sees
    def stage(self, shown=None, absent=(), cutout=True):
        """Show only the parts in `shown` (None: no change to the rest pose picture)."""
        s = self.bpy.context.scene
        s.render.film_transparent = cutout
        for o in self.things:
            part = self.owner.get(o.name)
            o.hide_render = part is not None and part in absent
            if part is None:
                o.is_holdout = cutout
                o.visible_camera = True
            else:
                o.is_holdout = False
                o.visible_camera = shown is not None and part in shown

    def shot(self, layer, frame, region, samples=None, scale=100):
        path = os.path.join(self.work, f"{layer}.{frame:03d}.png")
        if os.path.exists(path) or (self.only and layer not in self.only):
            return
        s = self.bpy.context.scene
        s.cycles.samples = samples or self.samples
        s.render.resolution_percentage = scale
        self.b.render(path + ".part.png", region)
        os.replace(path + ".part.png", path)
        print("shot", layer, frame, flush=True)


def union(boxes):
    b = list(zip(*boxes))
    return (min(b[0]), min(b[1]), max(b[2]), max(b[3]))


def grow(b, m, align=8):
    """Pad and make both sides whole JPEG blocks."""
    x0, y0, x1, y1 = max(0, b[0] - m), max(0, b[1] - m), min(2560, b[2] + m), min(1600, b[3] + m)
    x0, y0 = x0 // 2 * 2, y0 // 2 * 2
    w, h = math.ceil((x1 - x0) / align) * align, math.ceil((y1 - y0) / align) * align
    x0, y0 = min(x0, 2560 - w), min(y0, 1600 - h)
    return (x0, y0, x0 + w, y0 + h)


def part_ways(boxes):
    """Meet overlapping neighbours half way."""
    boxes = [list(b) for b in boxes]
    for a, b in zip(boxes, boxes[1:]):
        if b[0] < a[2] and b[2] > a[2]:
            a[2] = b[0] = (a[2] + b[0]) // 2
    return [tuple(b) for b in boxes]


def shoot(s, table):
    p, c = s.parts, s.c
    layout = c.key_layout()
    whites = [n for n, black, _ in layout if not black]
    sharps = [n for n, black, _ in layout if black]
    bars = [f"bar.{g}.{i}" for g, i, _ in c.bar_layout()]
    movers = [n for n in p if n.startswith(("key.", "bar.", "pedal.")) or n == "swell"]
    opaque = [n for n in p if n not in movers]

    # Plate. The bars are out entirely: their shadows are a layer of their own.
    s.stage(opaque, absent=bars, cutout=False)
    s.shot("plate", 0, (0, 0, 2560, 1600), s.samples * 3 // 2)

    # Opaque patches: switches and knobs with the panel round them.
    tabs_l = grow(union([s.box(n) for n in TABLETS[:2]]), 9)
    tabs_r = grow(union([s.box(n) for n in TABLETS[2:]]), 9)
    for f, tilt in enumerate((-1, 0, 1)):
        for n in TABLETS:
            p[n].rotation_euler[0] = math.radians(6.5 * tilt)
        s.shot("tabs_l", f, tabs_l)
        s.shot("tabs_r", f, tabs_r)
    for n in TABLETS:
        c.rock(p, n, False)
    table["tabs_l"], table["tabs_r"] = (tabs_l, 3), (tabs_r, 3)
    table["tablet_cuts"] = part_ways([grow(s.box(n), 2, 2) for n in TABLETS])

    knob = grow(s.box("knob"), 14)
    table["knob"] = (knob, KNOB_FRAMES)
    for f in range(KNOB_FRAMES):
        p["knob"].rotation_euler[2] = -math.radians(f * 360 / KNOB_FRAMES)
        s.shot("knob", f, knob)
    c.set_knob(p, "C3")

    reach = []
    for a in (-19, 0, 19):
        for n in ("toggle.start", "toggle.run"):
            p[n].rotation_euler[0] = math.radians(a)
        reach += [s.box("toggle.start"), s.box("toggle.run")]
    toggles = grow(union(reach), 10)
    table["toggles"] = (toggles, 3)
    table["toggle_cuts"] = [grow(union(reach[k::2]), 3, 2) for k in (0, 1)]
    for f, a in enumerate((19, 0, -19)):
        for n in ("toggle.start", "toggle.run"):
            p[n].rotation_euler[0] = math.radians(a)
        s.shot("toggles", f, toggles)
    c.throw(p, "toggle.start", False), c.throw(p, "toggle.run", True)

    def lever(f):
        p["lever"].rotation_euler[2] = -math.radians(50 - 100 * f / (LEVER_FRAMES - 1))
    reach = []
    for f in range(0, LEVER_FRAMES, 5):
        lever(f)
        reach.append(s.box("lever"))
    region = grow(union(reach), 8)
    table["lever"] = (region, LEVER_FRAMES)
    for f in range(LEVER_FRAMES):
        lever(f)
        s.shot("lever", f, region)
    c.set_lever(p, "slow")

    pots = grow(union([s.box("pot.drive"), s.box("pot.reverb")]), 6)
    table["pots"] = (pots, POT_FRAMES)
    table["pot_cuts"] = [grow(s.box(n), 5, 2) for n in ("pot.drive", "pot.reverb")]
    for f in range(POT_FRAMES):
        for n in ("pot.drive", "pot.reverb"):
            c.set_pot(p, n, f / (POT_FRAMES - 1))
        s.shot("pots", f, pots, s.samples // 2)
    c.set_pot(p, "pot.drive", 0.25), c.set_pot(p, "pot.reverb", 0.2)

    # Header: which screen key is in, and the two buttons up and in.
    tabs = grow(union([s.box(f"screen.{k}") for k in range(4)]), 6)
    tabs = (tabs[0], 0, tabs[2], tabs[3] // 8 * 8)
    table["screens"] = (tabs, 4)
    table["screen_cuts"] = part_ways([s.box(f"screen.{k}", 1) for k in range(4)])
    for k in range(4):
        c.select_screen(p, k)
        s.shot("screens", k, tabs)
    c.select_screen(p, 0)
    nav = grow(union([s.box("nav.prev"), s.box("nav.next")]), 12)
    table["nav"] = (nav, 2)
    table["nav_cuts"] = [grow(s.box(n), 6, 2) for n in ("nav.prev", "nav.next")]
    for f in range(2):
        for n in ("nav.prev", "nav.next"):
            p[n].location[2] -= 3.2 * c.M * f
        s.shot("nav", f, nav)
    for n in ("nav.prev", "nav.next"):
        p[n].location[2] += 3.2 * c.M

    # A blank engraved plate for values that have no scale of their own.
    o = s.b.box("valueplate", (84, 17, 1.6), (0, -60, 120), "enamel", 0.7, 3)
    screws = [s.b.screw((x, -60, 121.6), 1.7, x) for x in (-37.5, 37.5)]
    face = [o] + [x for x in screws if x is not None]
    here = s.bpy.context.scene.objects
    extra = [x for x in here if x.type == "MESH" and x not in s.things]
    hidden = list(s.things)
    for x in hidden:
        x.hide_render = True
    s.bpy.context.view_layer.update()
    pts = [s.b.project(o.matrix_world @ v.co) for v in o.data.vertices]
    tag = grow((int(min(q[0] for q in pts)), int(min(q[1] for q in pts)), int(max(q[0] for q in pts)) + 1, int(max(q[1] for q in pts)) + 1), 2)
    table["tag"] = (tag, 1)
    s.bpy.context.scene.render.film_transparent = True
    s.shot("tag", 0, tag)
    for x in extra:
        x.hide_render = True
    del face

    # Header card: the paper between its brass rails.
    table["card"] = s.card()

    # Keys: whites in two interleaved sets, each up, half way, down, and up beside a
    # neighbour that is down; then the sharps, drawn over them.
    for m in (0, 1):
        names = {n: f"key.{m}.{n}" for n in range(73)}
        boxes = {n: [s.box(names[n])] for n in names}
        c.press(p, names.values())
        for n in names:
            boxes[n].append(s.box(names[n]))
        c.press(p, names.values(), 0.0)
        cuts = {n: union(v) for n, v in boxes.items()}
        region = grow(union(list(cuts.values())), 2)
        sets = [whites[0::2], whites[1::2]]
        table[f"keys{m}"] = (region, 11)
        table[f"keys{m}_axes"] = [s.axis(names[n]) for n in range(73)]
        table[f"keys{m}_sets"] = [[sets[0], 0, 4], [sets[1], 4, 4], [sharps, 8, 3]]
        for k, mine in enumerate(sets):
            other = sets[1 - k]
            s.stage([names[n] for n in mine])
            for f, (a, others) in enumerate(((0, 0), (0.5, 0), (1, 0), (0, 1))):
                c.press(p, [names[n] for n in mine], a)
                c.press(p, [names[n] for n in other], others)
                s.shot(f"keys{m}", k * 4 + f, region)
            c.press(p, names.values(), 0.0)
        s.stage([names[n] for n in sharps])
        for o in s.things:  # White keys hide the feet of the sharps.
            if s.owner.get(o.name) in {names[n] for n in whites}:
                o.visible_camera, o.is_holdout = True, True
        for f, a in enumerate((0, 0.5, 1)):
            c.press(p, [names[n] for n in sharps], a)
            s.shot(f"keys{m}", 8 + f, region)
        c.press(p, names.values(), 0.0)

    # Drawbars at every half step, in two sets; and the shadow each throws, in four.
    reach = {n: [s.box(n)] for n in bars}
    for n in bars:
        c.pull(p, n, 8)
        reach[n].append(s.box(n))
        c.pull(p, n, 0)
    cuts = [union(reach[n]) for n in bars]
    region = grow(union(cuts), 2)
    table["bars"], table["bar_reach"] = (region, 34), cuts
    table["bars_axes"] = [s.axis(n) for n in bars]
    table["bars_sets"] = [[list(range(k, len(bars), 2)), k * 17, 17] for k in (0, 1)]
    for k in (0, 1):
        s.stage(bars[k::2])
        for f in range(17):
            for n in bars[k::2]:
                c.pull(p, n, f / 2)
            s.shot("bars", k * 17 + f, region, s.samples * 2 // 3)
        for n in bars:
            c.pull(p, n, 0)
    shade = (region[0] - 16, region[1], region[0] - 16 + (region[2] - region[0] + 64) // 16 * 16, region[1] + (region[3] - region[1] + 31) // 16 * 16)
    table["shade"] = (shade, 68)
    for k in range(4):
        s.stage(opaque, absent=[n for i, n in enumerate(bars) if i % 4 != k], cutout=False)
        for f in range(9):
            for n in bars[k::4]:
                c.pull(p, n, f)
            s.shot("shade", k * 9 + f, shade, 64, 50)
    for n in bars:
        c.pull(p, n, 0)
    s.stage(opaque, absent=bars, cutout=False)
    s.shot("shadebase", 0, shade, 256, 50)

    # Pedals: naturals in two sets, sharps, each up, half way and down.
    naturals = [n for n, sharp, _ in c.pedal_layout() if not sharp]
    black = [n for n, sharp, _ in c.pedal_layout() if sharp]
    def dip(ns, a):
        for n in ns:
            p[f"pedal.{n}"].rotation_euler[0] = math.radians(3.4) * a
    cuts = []
    for n in range(25):
        up = s.box(f"pedal.{n}")
        dip([n], 1)
        cuts.append(union([up, s.box(f"pedal.{n}")]))
        dip([n], 0)
    region = grow(union(cuts), 2)
    table["pedals"] = (region, 9)
    table["pedals_axes"] = [s.axis(f"pedal.{n}") for n in range(25)]
    table["pedals_sets"] = [[naturals[0::2], 0, 3], [naturals[1::2], 3, 3], [black, 6, 3]]
    for k, mine in enumerate((naturals[0::2], naturals[1::2], black)):
        s.stage([f"pedal.{n}" for n in mine])
        for f, a in enumerate((0, 0.5, 1)):
            dip(mine, a)
            s.shot("pedals", k * 3 + f, region)
        dip(mine, 0)
    reach = []
    for f in (0, 12, 24):
        c.tread(p, f / 24)
        reach.append(s.box("swell"))
    region = grow(union(reach), 4)
    table["swell"] = (region, SWELL_FRAMES)
    table["swell_axes"], table["swell_sets"] = [(0.0, 0.0)], [[[0], 0, SWELL_FRAMES]]
    s.stage(["swell"])
    for f in range(SWELL_FRAMES):
        c.tread(p, f / (SWELL_FRAMES - 1))
        s.shot("swell", f, region, s.samples * 2 // 3)


def sheet(frame, region, axes, sets, count):
    """Trim every part in every pose and lay them out on one sheet.

    Returns the sheet and, per part, per pose: u, v, w, h on it and x, y on the artwork."""
    pieces = {}
    h, w = region[3] - region[1], region[2] - region[0]
    yy = np.arange(h)[:, None] + region[1]
    xx = np.arange(w)[None, :] + region[0]
    for members, first, poses in sets:
        middle = np.stack([axes[n][0] + axes[n][1] * yy for n in members], -1)
        owner = np.abs(xx[..., None] - middle).argmin(-1)
        for f in range(poses):
            img = frame(first + f)
            assert img.shape[:2] == (h, w), (img.shape, region)
            for k, n in enumerate(members):
                mask = (owner == k) & (img[..., 3] > 2)
                ys, xs = np.flatnonzero(mask.any(1)), np.flatnonzero(mask.any(0))
                cut = np.zeros((1, 1, 4), np.uint8) if not len(ys) else np.where(mask[..., None], img, 0)[ys[0]:ys[-1] + 1, xs[0]:xs[-1] + 1]
                pieces[n, f] = (cut, region[0] + (xs[0] if len(xs) else 0), region[1] + (ys[0] if len(ys) else 0))
    width, x, y, tall, places = 2048, 0, 0, 0, {}
    for key in sorted(pieces, key=lambda k: -pieces[k][0].shape[0]):
        ph, pw = pieces[key][0].shape[:2]
        pw8 = (pw + 2 + 7) // 8 * 8  # Whole JPEG blocks, so that no part tints another.
        if x + pw8 > width:
            x, y, tall = 0, y + tall, 0
        places[key] = (x, y)
        x, tall = x + pw8, max(tall, (ph + 2 + 7) // 8 * 8)
    out = np.zeros((y + tall, width, 4), np.uint8)
    rows = [[(0,) * 6] * max(p for _, _, p in sets) for _ in range(count)]
    for (n, f), (u, v) in places.items():
        cut, px, py = pieces[n, f]
        out[v:v + cut.shape[0], u:u + cut.shape[1]] = cut
        rows[n][f] = (u, v, cut.shape[1], cut.shape[0], int(px), int(py))
    return out, rows


def pack(work, table):
    def frame(layer, f):
        return np.asarray(Image.open(os.path.join(work, f"{layer}.{f:03d}.png")).convert("RGBA"))
    out = ["// Generated by tools/ui3d/passes.py: where each layer and part lies on the 2560 x 1600 artwork.\n"]
    total = 0
    plate = frame("plate", 0)[..., :3]
    total += artfile.save("header", plate[:112], 94)
    total += artfile.save("console.plate", plate[112:], 92)
    for name, quality in (("tabs_l", 92), ("tabs_r", 92), ("knob", 92), ("toggles", 92), ("lever", 90), ("pots", 86),
                          ("screens", 92), ("nav", 92)):
        region, count = table[name]
        frames = [frame(name, f)[..., :3] for f in range(count)]
        assert frames[0].shape[:2] == (region[3] - region[1], region[2] - region[0]), (name, frames[0].shape, region)
        total += artfile.save(("header." if name in ("screens", "nav") else "console.") + name, np.concatenate(frames), quality)
    total += artfile.save("console.tag", frame("tag", 0), 92)
    for name in ("keys0", "keys1", "bars", "pedals", "swell"):
        axes, sets = table[name + "_axes"], table[name + "_sets"]
        image, rows = sheet(lambda f, n=name: frame(n, f), table[name][0], axes, sets, len(axes))
        total += artfile.save("console." + name, image, 88)
        body = ",\n".join("    {{" + ", ".join("{" + ", ".join(map(str, c)) + "}" for c in row) + "}}" for row in rows)
        out.append(f"constexpr std::array<std::array<Cut, {len(rows[0])}>, {len(rows)}> k{name.capitalize()}Cuts{{{{\n{body}}}}};\n")
    base = frame("shadebase", 0)[..., :3].astype(np.float32) + 3
    shades = []
    for f in range(table["shade"][1]):  # Rendered at whole steps; the half steps lie between.
        k, half = divmod(f, 17)
        two = [(frame("shade", k * 9 + n)[..., :3].astype(np.float32) + 3).mean(-1) for n in (half // 2, (half + 1) // 2)]
        ratio = (two[0] + two[1]) / 2 / base.mean(-1)
        shades.append(np.clip(ratio * 255 + 2, 0, 255).astype(np.uint8))
    total += artfile.save("console.shade", np.concatenate(shades), 85)
    lid = ["// Generated by tools/ui3d/passes.py: the header's parts on the 2560 x 1600 artwork.\n"]
    for k, v in table.items():
        name = "k" + "".join(w.capitalize() for w in k.split("_"))
        if k.endswith(("_axes", "_sets")) or k in ("keys0", "keys1", "bars", "pedals", "swell"):
            continue
        to = lid if k.startswith(("screen", "nav", "card")) else out
        if isinstance(v, tuple):
            to.append(f"constexpr Layer {name}{{{{{', '.join(map(str, v[0]))}}}, {v[1]}}};\n")
        else:
            rows = ",\n".join("    {" + ", ".join(map(str, b)) + "}" for b in v)
            to.append(f"constexpr std::array<Box, {len(v)}> {name}{{{{\n{rows}}}}};\n")
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "src", "ui")
    for name, lines in (("ConsoleArt.inc", out), ("HeaderArt.inc", lid)):
        with open(os.path.join(src, name), "w", encoding="ascii", newline="\n") as f:
            f.writelines(lines)
    print("packed", total / 1e6, "MB")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("work")
    ap.add_argument("step", choices=("render", "pack", "table"))
    ap.add_argument("--samples", type=int, default=96)
    ap.add_argument("--only", type=lambda v: set(v.split(",")))
    a = ap.parse_args()
    os.makedirs(a.work, exist_ok=True)
    import json
    tablefile = os.path.join(a.work, "table.json")
    if a.step == "pack":
        with open(tablefile) as f:
            pack(a.work, {k: (tuple(v[0]), v[1]) if len(v) == 2 and isinstance(v[1], int) else v for k, v in json.load(f).items()})
    else:
        table = {}
        shoot(Shoot(a.work, a.samples, {"none"} if a.step == "table" else a.only), table)
        with open(tablefile, "w") as f:
            json.dump(table, f)
