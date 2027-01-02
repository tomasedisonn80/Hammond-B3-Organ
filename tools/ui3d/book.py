"""The preset screen: a typed registration ledger open on the organ's music rest.

Every factory preset is a line in the book; your own are typed on the pad beside
it. A brass line guide lies over the one that is playing.

    python book.py preview out.png x0 y0 x1 y1 density samples
    python book.py final rawdir
"""
import json
import math
import os
import random
import sys

import bpy
import numpy as np
from PIL import Image, ImageDraw, ImageFont

import b3scene as b
import stage
from b3scene import M, Nodes, box, extrude, group, lathe, text
from finishes import mat

HERE = os.path.dirname(os.path.abspath(__file__))
FONTS = os.path.join(HERE, "..", "..", "assets", "ui", "fonts")

PX = 3.11                       # logical pixels per millimetre on the page
GUTTER, TOP = 517.0, 86.0       # logical position of the spine and of the pages' top
PAGE_W, PAGE_H = 486.0, 688.0
ROW = 23.0
PITCH = 8.15                    # one typed character
PAD = (1036.0, 92.0, 224.0, 512.0)   # x, y, width, height of the memo pad
PAD_FIRST, PAD_ROWS = 148.0, 19
SAVE = (1148.0, 668.0, 116.0, 46.0)  # centre and size of the key
VX, VY = 600.0, 210.0
FOCAL = 2176.0
DEPTH = FOCAL / (PX * 1000)      # camera to page, metres


def presets():
    with open(os.path.join(HERE, "presets.tsv"), encoding="utf-8") as f:
        next(f)
        return [line.rstrip("\n").split("\t") for line in f]


def lay_out():
    """Typed lines for the two pages: (page, y, kind, index, columns)."""
    rows = presets()
    lines = []
    page, y = 0, 0.0
    last = None
    for i, (category, name, upper, lower) in enumerate(rows):
        if category == "Blues & Soul" and last == "Rock":
            page, y = 1, 0.0
        if y == 0.0:
            lines.append((page, 34.0, "head", -1, ("NO", "REGISTRATION", "UPPER", "LOWER")))
            y = 34.0 + ROW * 1.15
        if category != last:
            y += ROW * (0.0 if y < 64 else 0.55)
            lines.append((page, y, "group", -1, (category.upper().replace(" & ", " AND ") if "R&B" not in category else category.upper(),)))
            y += ROW
            last = category
        lines.append((page, y, "row", i, (str(i + 1), name, upper, lower)))
        y += ROW
    return lines


COLUMNS = (2, 4, 28, 41)         # character columns; the number is right-aligned


def text_left(page):
    return 30.0 if page == 0 else 32.0


# ------------------------------------------------------------- typed textures
class Typewriter:
    """Strikes one character at a time: uneven ink, slightly wandering baseline."""

    def __init__(self, w, h, density, seed):
        self.d = density
        self.ink = np.zeros((round(h * density), round(w * density)), np.float32)
        self.red = np.zeros_like(self.ink)
        self.rnd = random.Random(seed)
        self.font = ImageFont.truetype(os.path.join(FONTS, "CourierPrime-Regular.ttf"), round(PITCH / 0.6 * density * 2))
        self.bold = ImageFont.truetype(os.path.join(FONTS, "CourierPrime-Bold.ttf"), round(PITCH / 0.6 * density * 2))
        self.grain = np.random.default_rng(seed)
        self.habit = {}          # each type slug sits off true in its own way

    def strike(self, ch, x, y, red=False):
        if ch == " ":
            return
        r = self.rnd
        if ch not in self.habit:
            self.habit[ch] = (r.gauss(0, 0.16), r.gauss(0, 0.22), r.gauss(0, 0.7), r.uniform(0.86, 1.0))
        hx, hy, tilt, press = self.habit[ch]
        d = self.d
        size = round(PITCH * 2.4 * d * 2)
        glyph = Image.new("L", (size, size), 0)
        ImageDraw.Draw(glyph).text((size / 2, size / 2), ch, 255, self.font, anchor="ms")
        heavy = Image.new("L", (size, size), 0)     # a cloth ribbon spreads the stroke
        ImageDraw.Draw(heavy).text((size / 2, size / 2), ch, 255, self.bold, anchor="ms")
        glyph = Image.blend(glyph, heavy, 0.85)
        glyph = glyph.rotate(tilt + r.gauss(0, 0.25), Image.BICUBIC, center=(size / 2, size / 2))
        glyph = glyph.resize((size // 2, size // 2), Image.LANCZOS)
        a = np.asarray(glyph, np.float32) / 255.0
        blot = self.grain.normal(0, 1, (a.shape[0] // 3 + 2, a.shape[1] // 3 + 2)).astype(np.float32)
        blot = np.asarray(Image.fromarray(blot).resize((a.shape[1], a.shape[0]), Image.BICUBIC))
        gx, gy = np.meshgrid(np.linspace(-1, 1, a.shape[1]), np.linspace(-1, 1, a.shape[0]))
        lean = 1.0 + 0.16 * (gx * r.gauss(0, 1) + gy * r.gauss(0, 1))
        a = np.clip(1.25 * a * press * r.uniform(0.84, 1.0) * lean * (1.0 + 0.16 * blot), 0, 1)
        px = round((x + hx + r.gauss(0, 0.05)) * d) - a.shape[1] // 2
        py = round((y + hy + r.gauss(0, 0.05)) * d) - a.shape[0] // 2
        target = self.red if red else self.ink
        h, w = a.shape
        part = target[py:py + h, px:px + w]
        np.maximum(part, a[:part.shape[0], :part.shape[1]], out=part)

    def type(self, body, x, y, red=False, right=False):
        """Baseline at y; x is the left of the first character, or the right of the last."""
        if right:
            x -= PITCH * len(body)
        for i, ch in enumerate(body):
            self.strike(ch, x + PITCH * (i + 0.5), y, red)

    def rule(self, x0, x1, y, weight, strength, channel):
        d = self.d
        r = round(y * d)
        t = max(1, round(weight * d))
        channel[r:r + t, round(x0 * d):round(x1 * d)] = np.maximum(channel[r:r + t, round(x0 * d):round(x1 * d)], strength)


def page_texture(page, path, density=6.0):
    t = Typewriter(PAGE_W, PAGE_H, density, 11 + page)
    left = text_left(page)
    for p, y, kind, _, cols in lay_out():
        if p != page:
            continue
        base = y + 4.4
        if kind == "head":
            t.type(cols[0], left, base)
            t.type(cols[1], left + COLUMNS[1] * PITCH, base)
            t.type(cols[2], left + COLUMNS[2] * PITCH, base)
            t.type(cols[3], left + COLUMNS[3] * PITCH, base)
            t.type("_" * 52, left, base + 3.0)
        elif kind == "group":
            t.type(cols[0], left + COLUMNS[1] * PITCH, base, red=True)
        else:
            t.type(cols[0], left + COLUMNS[0] * PITCH, base, right=True)
            t.type(cols[1], left + COLUMNS[1] * PITCH, base)
            t.type(cols[2], left + COLUMNS[2] * PITCH, base)
            t.type(cols[3], left + COLUMNS[3] * PITCH, base)
    save_masks(path, t.ink, t.red, np.zeros_like(t.ink))


def pad_texture(path, density=6.0):
    _, _, w, h = PAD
    t = Typewriter(w, h, density, 31)
    blue = np.zeros_like(t.ink)
    t.type("SAVED", 16, 30 + 4.4, red=True)
    for i in range(PAD_ROWS + 1):
        t.rule(0, w, PAD_FIRST - PAD[1] + ROW * (i - 0.5), 0.8, 0.62, blue)
    save_masks(path, t.ink, t.red, blue)


def save_masks(path, *channels):
    rgb = np.stack([np.clip(c, 0, 1) for c in channels], -1)
    Image.fromarray((rgb * 255 + 0.5).astype(np.uint8)).save(path)


# --------------------------------------------------------------------- scene
def at(x, y, z=0.0):
    """Logical position on the page plane to board millimetres (X right, Y up, Z to the viewer)."""
    return ((x - VX) / PX, -(y - VY) / PX, z)


def printed(name, path, tint=(0.735, 0.655, 0.495)):
    k = Nodes(name)
    img = k.n("ShaderNodeTexImage", image=bpy.data.images.load(path), extension="CLIP", interpolation="Cubic")
    img.image.colorspace_settings.name = "Non-Color"
    k.put(img.inputs[0], k.n("ShaderNodeTexCoord").outputs["UV"])
    sep = k.n("ShaderNodeSeparateColor", {0: img.outputs[0]})
    fib = k.noise(k.coords((900, 900, 900)), 1.0, 4.0, 0.7)
    age = k.noise(k.coords((14, 14, 14)), 1.0, 6.0, 0.62)
    fox = k.ramp(k.noise(k.coords((95, 95, 95)), 1.0, 2.0, 0.5), [(0.70, 0.0), (0.80, 1.0)])
    col = k.mix(k.ramp(age, [(0.38, 0.0), (0.82, 0.38)]), tint, (0.60, 0.475, 0.30))
    col = k.mix(k.math("MULTIPLY", fox, 0.16), col, (0.40, 0.24, 0.10))
    # Thumbed, browner margins.
    uv = k.n("ShaderNodeSeparateXYZ", {0: k.n("ShaderNodeTexCoord").outputs["UV"]})
    rim = None
    for axis in "XY":
        u = uv.outputs[axis]
        e = k.math("MINIMUM", u, k.math("SUBTRACT", 1.0, u))
        rim = e if rim is None else k.math("MINIMUM", rim, e)
    col = k.mix(k.math("MULTIPLY", k.ramp(rim, [(0.0, 1.0), (0.085, 0.0)]), 0.42), col, (0.47, 0.34, 0.19))
    col = k.mix(k.math("MULTIPLY", sep.outputs[2], 0.75), col, (0.20, 0.34, 0.44))
    col = k.mix(k.math("MULTIPLY", sep.outputs[1], 0.90), col, (0.40, 0.040, 0.026))
    col = k.mix(k.math("MULTIPLY", sep.outputs[0], 0.93), col, (0.020, 0.018, 0.020))
    press = k.math("ADD", sep.outputs[0], sep.outputs[1])
    k.set(base_color=col, roughness=0.84, specular_ior_level=0.22,
          normal=k.bump(k.math("SUBTRACT", k.math("MULTIPLY", fib, 0.35), press), 0.35, 0.05 * M))
    return k.mat


def page_height(u):
    """Height of an open page above the board; u runs 0 at the spine to 1 at the edge."""
    return 2.0 + 11.5 * (1 - math.exp(-u * 15.0)) - 2.6 * u * u


def sheet(side, lift, grow, material, parent, name="sheet"):
    """One curved leaf. Lower leaves stick out a little further."""
    nx, ny = 96, 6
    w, h = PAGE_W / PX + grow, PAGE_H / PX
    gx, gy, _ = at(GUTTER, TOP)
    verts, faces, uvs = [], [], []
    for j in range(ny + 1):
        for i in range(nx + 1):
            u = (i / nx) ** 1.5 if i < nx else 1.0
            z = page_height(u) + lift + 0.10 * math.sin(3.1 * u + 2.2 * j / ny)
            verts.append(((gx + side * u * w) * M, (gy - h * j / ny) * M, z * M))
            x01 = u if side > 0 else 1 - u
            uvs.append((x01, 1 - j / ny))
    n = nx + 1
    for j in range(ny):
        for i in range(nx):
            f = (j * n + i, (j + 1) * n + i, (j + 1) * n + i + 1, j * n + i + 1)
            faces.append(f if side > 0 else f[::-1])
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    layer = me.uv_layers.new(name="UVMap")
    for poly in me.polygons:
        poly.use_smooth = True
        for li in poly.loop_indices:
            layer.data[li].uv = uvs[me.loops[li].vertex_index]
    o = b.add(me, name, material, parent)
    s = o.modifiers.new("solid", "SOLIDIFY")
    s.thickness = 0.09 * M
    return o


def bookcloth(name, color):
    k = Nodes(name)
    co = k.coords((1, 1, 1))
    wx = k.n("ShaderNodeTexWave", {"Vector": co, "Scale": 620.0, "Distortion": 1.2, "Detail": 2.0}, bands_direction="X").outputs["Fac"]
    wy = k.n("ShaderNodeTexWave", {"Vector": co, "Scale": 620.0, "Distortion": 1.2, "Detail": 2.0}, bands_direction="Y").outputs["Fac"]
    weave = k.math("MULTIPLY", wx, wy)
    rub = k.noise(k.coords((30, 30, 30)), 1.0, 7.0, 0.7)
    edge = k.math("MULTIPLY", k.edges(1.5 * M, 3.0), k.ramp(rub, [(0.40, 0.0), (0.60, 1.0)]))
    col = k.mix(weave, tuple(c * 0.55 for c in color), tuple(c * 1.25 for c in color))
    col = k.mix(k.math("MULTIPLY", edge, 0.7), col, (0.30, 0.25, 0.18))
    k.set(base_color=col, roughness=0.78, specular_ior_level=0.25, normal=k.bump(weave, 0.5, 0.12 * M))
    return k.mat


def guide(x0, x1, outer, parent, name):
    """Brass line guide: two rails, a thumb clip over the outer edge, a bridge at the other end."""
    o = group("guide." + name, (0, 0, 0), parent)
    a, _, _ = at(x0, 0)
    c, _, _ = at(x1, 0)
    gap = 10.6 / PX
    z = 14.6
    for s in (-1, 1):
        rail = box("rail", (c - a, 1.15, 0.9), ((a + c) / 2, s * gap, z), "brass", 0.35, 3, parent=o)
        del rail
    inner = a if outer > 0 else c
    edge = c if outer > 0 else a
    box("bridge", (1.5, 2 * gap + 1.15, 1.0), (inner, 0, z), "brass", 0.35, 3, parent=o)
    box("clip", (6.4, 2 * gap + 3.6, 1.3), (edge + outer * 1.6, 0, z), "brass", 0.5, 4, parent=o)
    box("lip", (1.4, 2 * gap + 3.6, 8.0), (edge + outer * 5.0, 0, z - 6.8), "brass", 0.5, 4, parent=o)
    for i in range(5):
        box("knurl", (0.42, 2 * gap + 1.6, 0.34), (edge + outer * (-0.4 + i * 1.0), 0, z + 1.22), "brass", 0.14, 2, parent=o)
    return o


def pencil(x, y, deg, parent, length=128.0):
    o = group("pencil", at(x, y, 3.9), parent)
    o.rotation_euler = (0, 0, math.radians(deg))
    r = 3.6
    paintm = b.plastic("pencil.paint", (0.030, 0.052, 0.036), 0.24, scratch=0.7, edge_light=0.35)
    hexa = [(r * math.cos(math.radians(60 * i + 30)), r * math.sin(math.radians(60 * i + 30))) for i in range(6)]
    extrude("barrel", hexa, length, paintm, "YZ", 0.45, 3, (0, 0, 0), o)
    tip = lathe("tip", [(3.35, 0), (0.95, 15.5), (0, 15.5)], b.wood("cedar", "Z", (0.30, 0.17, 0.085), (0.42, 0.25, 0.13), (0.52, 0.34, 0.19), 0.6, 0.0, 0.0), (0, 0, 0), 48, o)
    tip.rotation_euler = (0, math.radians(-90), 0)
    lead = lathe("lead", [(0.97, 15.4), (0.28, 19.6), (0, 19.8)], b.plastic("graphite", (0.02, 0.02, 0.022), 0.30), (0, 0, 0), 32, o)
    lead.rotation_euler = (0, math.radians(-90), 0)
    f = lathe("ferrule", [(0, -1), (3.7, -1), (3.7, 3), (3.5, 3.4), (3.7, 3.8), (3.7, 8), (3.5, 8.4), (3.7, 8.8), (3.7, 13), (0, 13)], "brass", (length, 0, 0), 48, o)
    f.rotation_euler = (0, math.radians(90), 0)
    e = lathe("eraser", [(3.4, 12), (3.4, 18.5), (2.9, 20.2), (0, 20.8)], b.plastic("eraser", (0.34, 0.105, 0.085), 0.7, scratch=0.3), (length, 0, 0), 48, o)
    e.rotation_euler = (0, math.radians(90), 0)
    return o


def build(work):
    stage.reset()
    b._cache.clear()
    b._fonts.clear()
    os.makedirs(work, exist_ok=True)
    tex = [os.path.join(work, n) for n in ("page0.png", "page1.png", "pad.png")]
    for i in (0, 1):
        page_texture(i, tex[i])
    pad_texture(tex[2])
    parts = {}
    board = group("board")
    board.rotation_euler = (math.radians(90), 0, 0)
    # Music rest: a lacquered walnut panel with a raised frame and the ledge along the bottom.
    x0, y0, _ = at(-60, 20)
    x1, y1, _ = at(1340, 860)
    box("rest", (x1 - x0, y0 - y1, 14), ((x0 + x1) / 2, (y0 + y1) / 2, -18.0), "walnut", 0.5, parent=board)
    ledge = at(640, 806)[1]
    box("ledge", (x1 - x0, 16, 26), ((x0 + x1) / 2, ledge - 4.0, -4), "walnut", 2.6, 5, parent=board)

    # Ledger.
    cx, cy, _ = at(GUTTER, TOP + PAGE_H / 2)
    cloth = bookcloth("cloth", (0.030, 0.047, 0.036))
    for side in (-1, 1):
        box("cover", (PAGE_W / PX + 5.0, PAGE_H / PX + 6.4, 2.6), (cx + side * (PAGE_W / PX + 5.0) / 2, cy, -4.0), cloth, 1.1, 4, parent=board)
        rnd = random.Random(5 + side)
        for i in range(15, 0, -1):
            sheet(side, -0.34 * i, 0.17 * i + rnd.uniform(-0.25, 0.25), "paper", board)
        parts[f"page{(side + 1) // 2}"] = sheet(side, 0.0, 0.0, printed(f"page{side}", tex[(side + 1) // 2]), board, "page")

    # Memo pad, gummed along the top.
    px, py, pw, ph = PAD
    mx, my, _ = at(px + pw / 2, py + ph / 2)
    w, h = pw / PX, ph / PX
    for i in range(7):
        r = random.Random(i)
        box("leaf", (w, h, 0.5), (mx + r.uniform(-0.25, 0.25), my + r.uniform(-0.1, 0.25), -3.9 + 0.56 * i), "paper", 0.05, parent=board)
    me = bpy.data.meshes.new("padtop")
    z = 0.10
    me.from_pydata([((mx - w / 2) * M, (my - h / 2) * M, z * M), ((mx + w / 2) * M, (my - h / 2) * M, z * M),
                    ((mx + w / 2) * M, (my + h / 2) * M, z * M), ((mx - w / 2) * M, (my + h / 2) * M, z * M)], [], [(0, 1, 2, 3)])
    lay = me.uv_layers.new(name="UVMap")
    for li, uv in enumerate(((0, 0), (1, 0), (1, 1), (0, 1))):
        lay.data[li].uv = uv
    parts["pad"] = b.add(me, "padtop", printed("padpaper", tex[2], (0.70, 0.60, 0.34)), board)
    binding = bookcloth("binding", (0.060, 0.016, 0.014))
    box("binding", (w + 0.7, 7.0, 4.8), (mx, my + h / 2 - 2.6, -4.2), binding, 0.5, 3, parent=board)

    # The key that writes a new line, in the same ivory as the organ's tablets.
    sx, sy, sw, sh = SAVE
    kx, ky, _ = at(sx, sy)
    box("well", (sw / PX + 1.9, sh / PX + 1.9, 0.6), (kx, ky, -4.15), "void", 0.3, parent=board)
    key = group("save", (kx, ky, -4.0), board)
    box("savekey", (sw / PX, sh / PX, 6.4), (0, 0, -1.0), "tablet", 0.9, 5, (0.45, 0.45), key)
    text("SAVE", (0, -0.1, 5.44), 4.1, "ink", parent=key, weight=0.10, spacing=1.08, depth=0.02)
    parts["save"] = key

    pencil(1052, 742, 3.5, board, 50.0)

    parts["guide.left"] = guide(GUTTER - PAGE_W - 2, GUTTER - 24, -1, board, "left")
    parts["guide.right"] = guide(GUTTER + 24, GUTTER + PAGE_W + 2, 1, board, "right")
    parts["guide.pad"] = guide(PAD[0] + 8, PAD[0] + PAD[2] + 2, 1, board, "pad")
    for s, dz in (("left", 0.0), ("right", 0.0), ("pad", -12.6)):
        parts["guide." + s].location[2] = dz * M

    cam = stage.Camera((0.0, -DEPTH, 0.0), FOCAL, VX, VY)
    # Same room: warm light from the upper left, weak cool fill from the right.
    stage.area((-0.46, -0.56, 0.36), (0.01, 0.0, -0.07), (0.34, 0.26), 6.3, (1.0, 0.89, 0.75), "key")
    stage.area((0.55, -0.60, 0.05), (0.05, 0.0, -0.08), (0.45, 0.40), 1.7, stage.COOL, "fill")
    stage.area((0.05, -0.10, 0.52), (0.0, 0.0, -0.05), (0.9, 0.08), 1.2, stage.WARM, "rim")
    stage.world(strength=0.02)
    return cam, parts, board


def place_guide(parts, name, y):
    parts["guide." + name].location[1] = at(0, y)[1] * M


def show_guides(parts, which):
    for n in ("left", "right", "pad"):
        for o in parts["guide." + n].children_recursive:
            o.hide_render = n not in which


SAVE_FRAMES = 5


def press(parts, t):
    parts["save"].location[2] = (-4.0 - 2.6 * t) * M


GUIDE_BOX = {"left": (GUTTER - PAGE_W - 26, GUTTER - 14), "right": (GUTTER + 14, GUTTER + PAGE_W + 26),
             "pad": (PAD[0], PAD[0] + PAD[2] + 22)}
GUIDE_Y = {"left": 430.0, "right": 430.0, "pad": 350.0}
GUIDE_UP, GUIDE_DOWN = 20, 30
SAVE_BOX = (1080, 636, 1216, 704)


def final(raw):
    cam, parts, board = build(os.path.join(raw, "textures"))
    show_guides(parts, ())
    lines = [dict(page=p, y=TOP + y, kind=k, index=i) for p, y, k, i, _ in lay_out()]
    with open(os.path.join(raw, "layout.json"), "w") as f:
        json.dump({"lines": lines, "guide": GUIDE_BOX, "save": SAVE_BOX}, f, indent=1)
    path = os.path.join(raw, "plate.png")
    if not os.path.exists(path):
        cam.frame(0, stage.RAIL, stage.WIDTH, stage.HEIGHT, 2.0)
        stage.quality(128, 0.0)
        stage.render(path)
    os.makedirs(os.path.join(raw, "save"), exist_ok=True)
    cam.frame(*SAVE_BOX, 2.0)
    stage.quality(96, 0.0)
    for i in range(SAVE_FRAMES):
        path = os.path.join(raw, "save", f"{i:03d}.png")
        press(parts, i / (SAVE_FRAMES - 1))
        if not os.path.exists(path):
            stage.render(path)
    press(parts, 0)
    # Line guides over a shadow catcher, so they can slide to any line.
    everything = [o for o in bpy.data.objects if o.type in ("MESH", "CURVE", "FONT")]
    for n in ("left", "right", "pad"):
        show_guides(parts, (n,))
        mine = set(parts["guide." + n].children_recursive)
        catch = parts[{"left": "page0", "right": "page1", "pad": "pad"}[n]]
        for o in everything:  # Left in, the rest of the desk would add its own shade to the guide's.
            o.hide_render = not (o in mine or o is catch)
        catch.is_shadow_catcher = True
        place_guide(parts, n, GUIDE_Y[n])
        x0, x1 = GUIDE_BOX[n]
        cam.frame(x0, GUIDE_Y[n] - GUIDE_UP, x1, GUIDE_Y[n] + GUIDE_DOWN, 2.0)
        stage.quality(160, 0.0)
        path = os.path.join(raw, f"guide.{n}.png")
        if not os.path.exists(path):
            stage.render(path, alpha=True)
        catch.is_shadow_catcher = False


def main():
    if sys.argv[1] == "final":
        final(sys.argv[2])
        return
    out = sys.argv[2]
    x0, y0, x1, y1, density, spp = map(float, sys.argv[3:9])
    cam, parts, _ = build(os.path.join(os.path.dirname(os.path.abspath(out)), "booktex"))
    place_guide(parts, "left", TOP + 34 + ROW * 1.15 + ROW * 3)
    place_guide(parts, "pad", PAD_FIRST + ROW * 2)
    show_guides(parts, ("left",))
    cam.frame(x0, y0, x1, y1, density)
    stage.quality(int(spp), 0.0)
    stage.render(out)


if __name__ == "__main__":
    main()
