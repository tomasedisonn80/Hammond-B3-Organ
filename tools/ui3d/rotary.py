"""The rotary and effects screen: an open Leslie 122 beside a rack of outboard.

    python rotary.py preview out.png x0 y0 x1 y1 density samples
"""
import math
import sys

import bpy

import b3scene as b
import geo
import leslie
import leslie_materials as lm
import mics
import rack
import stage

YAW = -15.0
CABINET = (-0.385, 0.0)          # back edge centre, x and y
RACK = (0.2839, -1.5262, 1.1008)  # top centre of the rack's front panels


def drape(m, x0, x1, y, z1, folds=26):
    """Heavy serge curtain behind the cabinet."""
    import random
    rnd = random.Random(4)
    nx, nz = 420, 14
    phase = [0.0]
    for _ in range(nx):
        phase.append(phase[-1] + (x1 - x0) / nx * (2 * math.pi * folds / (x1 - x0)) * rnd.uniform(0.55, 1.45))
    verts, faces = [], []
    for j in range(nz + 1):
        t = j / nz
        for i in range(nx + 1):
            x = x0 + (x1 - x0) * i / nx
            a = 0.055 * (0.62 + 0.38 * t)
            p = phase[i]
            dy = a * (math.sin(p) + 0.28 * math.sin(2.1 * p + 1.3 * t) + 0.18 * math.sin(0.37 * p + 2 * t))
            verts.append((x + 0.018 * math.cos(p) * t, y + dy, z1 * (1 - t)))
    w = nx + 1
    for j in range(nz):
        for i in range(nx):
            a = j * w + i
            faces.append((a, a + 1, a + w + 1, a + w))
    mesh = bpy.data.meshes.new("drape")
    mesh.from_pydata(verts, [], faces)
    return geo.link(mesh, "drape", m, None, 180)


def boards(mat, x0, x1, y0, y1, width=0.085):
    """The studio floor the organ stands on."""
    import random
    rnd = random.Random(9)
    x = x0
    while x < x1:
        y = y0 - rnd.uniform(0, 1.6)
        while y < y1:
            length = rnd.uniform(1.3, 2.6)
            geo.box("board", (width - 0.0014, length - 0.0012, 0.02),
                    (x + width / 2, y + length / 2, -0.010 + rnd.uniform(-0.0006, 0.0)), mat, None, 0.0011,
                    (0, rnd.uniform(-0.003, 0.003), 0))
            y += length
        x += width


def room(m):
    boards(b.wood("floorboards", "Y", (0.016, 0.0088, 0.0055), (0.042, 0.0235, 0.0138), (0.078, 0.046, 0.027), 0.5, 0.25, 0.3),
           -2.2, 2.4, -1.6, 1.5)
    drape(lm.cloth("serge", (0.020, 0.024, 0.022), 1100), -2.6, 2.8, 1.25, 2.6)


def lights():
    # Key: large, warm, above and a little left. Fill: weak, cool, front right.
    stage.area((-1.15, -2.1, 2.45), (-0.35, 0.1, 0.55), (1.5, 1.1), 62, stage.WARM, "key")
    stage.area((1.9, -2.6, 1.3), (-0.1, 0.2, 0.5), (1.2, 1.6), 12, stage.COOL, "fill")
    # A low card in front lifts the insides without flattening them.
    stage.area((-0.55, -2.3, 0.75), (-0.38, 0.2, 0.55), (0.9, 0.9), 11, (1.0, 0.92, 0.82), "card")
    # Behind the cabinet, so the louvres and the curtain read.
    stage.area((-0.9, 0.95, 2.2), (-0.5, 1.2, 0.3), (1.2, 0.3), 13, stage.WARM, "back")
    stage.area((-1.35, 0.55, 0.9), (-0.5, 0.3, 0.9), (0.5, 0.9), 9, stage.WARM, "louvre")
    stage.world()


# How the microphone stands move. Spread slides them apart and turns them in;
# distance brings them towards the camera.
MIC_X = 302.0                     # logical x midway between the stands
MIC_Z = 0.775                     # height of the swivel
MIC_REF = 2.5                     # camera distance the sprites are rendered at


def mic_offset(spread):
    return 46.0 + 164.0 * spread


def mic_depth(distance):
    return 2.95 - 0.80 * distance


def mic_yaw(spread):
    return 8.0 + 44.0 * spread


def place_mic(cam, stand, swivel, side, spread, depth):
    x = MIC_X + side * mic_offset(spread)
    stand.location = (cam.loc.x + (x - cam.vx) * depth / cam.focal, cam.loc.y + depth, MIC_Z)
    swivel.rotation_euler[2] = math.radians(side * mic_yaw(spread))


def cabinet_lights(root):
    """Small strips tucked behind the rails, out of sight."""
    def strip(x, y, z, tx, ty, tz, size, power, spread=130):
        o = stage.area((x, y, z), (tx, ty, tz), size, power, (1.0, 0.86, 0.70), "strip", spread=spread)
        o.parent = root
        return o
    strip(0.03, 0.060, 1.012, 0.06, 0.30, 0.80, (0.50, 0.03), 2.0)
    strip(0.05, -0.050, 0.340, 0.06, 0.16, 0.10, (0.55, 0.03), 0.9, 76)
    strip(-0.05, 0.034, 0.750, 0.0, 0.30, 0.50, (0.55, 0.02), 1.0)


def camera():
    return stage.Camera((0.0, -3.2, 1.2), 2176.0, 560.0, -41.0)


def build():
    stage.reset()
    b._cache.clear()
    b._fonts.clear()
    m = lm.leslie_set()
    root, horn, drum = leslie.build(m, stage.font())
    root.location = (*CABINET, 0)
    root.rotation_euler = (0, 0, math.radians(YAW))
    room(m)
    lights()
    cabinet_lights(root)
    outboard, parts = rack.build()
    outboard.location = RACK
    parts["horn"], parts["drum"] = horn, drum
    parts["mics"] = [mics.microphone(side) for side in (-1, 1)]
    cam = camera()
    for side, (stand, swivel) in zip((-1, 1), parts["mics"]):
        place_mic(cam, stand, swivel, side, 0.75, mic_depth(0.35))
    return cam, parts


# ---------------------------------------------------------------- final frames
# Logical rectangles that are redrawn while the screen is live.
HORN_BOX = (220, 84, 512, 236)
DRUM_BOX = (248, 532, 512, 740)
HORN_FRAMES, DRUM_FRAMES = 120, 120      # half a turn, a whole turn
KNOB_FRAMES, NEEDLE_FRAMES, TOGGLE_FRAMES, LEVER_FRAMES, MIC_FRAMES = 64, 64, 5, 13, 14
NEEDLE_MAX = 1.06
MIC_BOX = (-136, -96, 136, 176)          # around the swivel, at the reference distance
POLE_BOX = (-20, 176, 20, 720)
MIC_DENSITY = 2.4


def turning_box(cam, pivot, poses, margin):
    """Window rectangle a moving part covers in any of its poses, on even pixels."""
    from mathutils import Vector
    import numpy as np
    xs, ys = [], []
    for pose in poses:
        pose()
        bpy.context.view_layer.update()
        for o in pivot.children_recursive:
            if o.type != "MESH":
                continue
            co = np.empty(len(o.data.vertices) * 3)
            o.data.vertices.foreach_get("co", co)
            for v in co.reshape(-1, 3)[::3]:
                x, y = cam.project(o.matrix_world @ Vector(v))
                xs.append(x)
                ys.append(y)
    lo = lambda v: int(math.floor((v - margin) / 2) * 2)
    hi = lambda v: int(math.ceil((v + margin) / 2) * 2)
    return lo(min(xs)), lo(min(ys)), hi(max(xs)), hi(max(ys))


def boxes(cam, parts):
    out = {"horn": HORN_BOX, "drum": DRUM_BOX}
    for n, (_, _, _, style) in rack.KNOBS.items():
        poses = [lambda v=v, n=n: rack.set_knob(parts, n, v) for v in (0, .125, .25, .375, .5, .625, .75, .875, 1)]
        out["knob." + n] = turning_box(cam, parts["knob." + n], poses, 7)
    for n in rack.TOGGLES:
        out["toggle." + n] = turning_box(cam, parts["toggle." + n], [lambda v=v, n=n: rack.set_toggle(parts, n, v) for v in (0, .5, 1)], 9)
    out["lever"] = turning_box(cam, parts["lever"], [lambda v=v: rack.set_lever(parts, v) for v in (0, .5, 1, 1.5, 2)], 7)
    for n in rack.METERS:
        unit, x, y = rack.METERS[n]
        cx, cy, _ = rack.at(unit, x, y + 11.5 * rack.METER_SCALE)
        k = rack.METER_SCALE
        p0 = cam.project((RACK[0] + (cx - 42.5 * k) / 1000, RACK[1] - 0.012, RACK[2] + (cy + 25.5 * k) / 1000))
        p1 = cam.project((RACK[0] + (cx + 42.5 * k) / 1000, RACK[1] - 0.012, RACK[2] + (cy - 25.5 * k) / 1000))
        out["needle." + n] = (round(p0[0] / 2) * 2, round(p0[1] / 2) * 2, round(p1[0] / 2) * 2, round(p1[1] / 2) * 2)
    rack.rest(parts)
    return out


def show_mics(parts, which):
    for i, (stand, _) in enumerate(parts["mics"]):
        for o in [stand, *stand.children_recursive]:
            o.hide_render = i not in which


def final(raw, jobs):
    import json
    import os
    cam, parts = build()
    area_of = boxes(cam, parts)
    os.makedirs(raw, exist_ok=True)
    with open(os.path.join(raw, "boxes.json"), "w") as f:
        json.dump(area_of, f, indent=1)
    show_mics(parts, ())
    rest = {"horn": 35.0, "drum": 20.0}

    def turn(n, deg):
        parts[n].rotation_euler[2] = math.radians(deg)

    for n, d in rest.items():
        turn(n, d)

    def strip(name, count, pose, samples, density=2.0):
        folder = os.path.join(raw, name)
        os.makedirs(folder, exist_ok=True)
        cam.frame(*area_of[name], density)
        stage.quality(samples, 0.5)
        for i in range(count):
            path = os.path.join(folder, f"{i:03d}.png")
            if os.path.exists(path):
                continue
            pose(i)
            stage.render(path)

    for job in jobs:
        if job == "plate":
            path = os.path.join(raw, "plate.png")
            if not os.path.exists(path):
                cam.frame(0, stage.RAIL, stage.WIDTH, stage.HEIGHT, 2.0)
                stage.quality(160, 0.5, threshold=0.012)
                stage.render(path)
        elif job == "horn":
            strip("horn", HORN_FRAMES, lambda i: turn("horn", 180.0 * i / HORN_FRAMES), 32)
            turn("horn", rest["horn"])
        elif job == "drum":
            strip("drum", DRUM_FRAMES, lambda i: turn("drum", 360.0 * i / DRUM_FRAMES), 32)
            turn("drum", rest["drum"])
        elif job == "knobs" or job.startswith("knob."):  # One by name lets two machines share them.
            for n in [job[5:]] if job.startswith("knob.") else rack.KNOBS:
                strip("knob." + n, KNOB_FRAMES, lambda i: rack.set_knob(parts, n, i / (KNOB_FRAMES - 1)), 32)
                rack.rest(parts)
        elif job == "switches":
            for n in rack.TOGGLES:
                strip("toggle." + n, TOGGLE_FRAMES, lambda i: rack.set_toggle(parts, n, i / (TOGGLE_FRAMES - 1)), 64)
                rack.rest(parts)
            strip("lever", LEVER_FRAMES, lambda i: rack.set_lever(parts, 2 * i / (LEVER_FRAMES - 1)), 64)
            rack.rest(parts)
        elif job == "needles":
            for n in rack.METERS:
                strip("needle." + n, NEEDLE_FRAMES,
                      lambda i: rack.set_needle(parts, n, NEEDLE_MAX * i / (NEEDLE_FRAMES - 1)), 32)
                rack.rest(parts)
        elif job == "mics":
            # Only the microphones are seen; the room still lights and mirrors in them.
            hidden = [o for o in bpy.data.objects if o.type in ("MESH", "CURVE", "FONT")]
            for o in hidden:
                o.visible_camera = False
            for k, (side, (stand, swivel)) in enumerate(zip((-1, 1), parts["mics"])):
                show_mics(parts, (k,))
                for o in stand.children_recursive:
                    o.visible_camera = True
                name = ("left", "right")[k]
                for kind, count, crop in (("mic", MIC_FRAMES, MIC_BOX), ("pole", 1, POLE_BOX)):
                    folder = os.path.join(raw, f"{kind}.{name}")
                    os.makedirs(folder, exist_ok=True)
                    for i in range(count):
                        path = os.path.join(folder, f"{i:03d}.png")
                        if os.path.exists(path):
                            continue
                        spread = i / (MIC_FRAMES - 1) if kind == "mic" else 0.75
                        place_mic(cam, stand, swivel, side, spread, MIC_REF)
                        bpy.context.view_layer.update()
                        ax, ay = cam.project(stand.matrix_world.translation)
                        cam.frame(ax + crop[0], ay + crop[1], ax + crop[2], ay + crop[3], MIC_DENSITY)
                        stage.quality(64, 0.5)
                        stage.render(path, alpha=True)
            for o in hidden:
                o.visible_camera = True
            show_mics(parts, ())


def main():
    mode = sys.argv[1]
    if mode == "final":
        final(sys.argv[2], sys.argv[3:])
        return
    cam, parts = build()
    if mode == "preview":
        out = sys.argv[2]
        x0, y0, x1, y1, density, spp = map(float, sys.argv[3:9])
        h = float(sys.argv[9]) if len(sys.argv) > 9 else 35
        d = float(sys.argv[10]) if len(sys.argv) > 10 else 20
        parts["horn"].rotation_euler[2] = math.radians(h)
        parts["drum"].rotation_euler[2] = math.radians(d)
        cam.frame(x0, y0, x1, y1, density)
        stage.quality(int(spp), 0.5)
        stage.render(out)


if __name__ == "__main__":
    main()
