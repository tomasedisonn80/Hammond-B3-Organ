"""The rotary and effects screen: an open Leslie 122 beside a rack of outboard.

    python rotary.py preview out.png x0 y0 x1 y1 density samples
"""
import math
import sys

import bpy

import geo
import leslie
import leslie_materials as lm
import stage

YAW = -15.0
CABINET = (-0.385, 0.0)          # back edge centre, x and y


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


def boards(mat, x0, x1, y0, y1, width=0.083):
    """Old strip flooring, a little uneven."""
    import random
    rnd = random.Random(9)
    y = y0
    while y < y1:
        x = x0 - rnd.uniform(0, 1.2)
        while x < x1:
            length = rnd.uniform(0.9, 2.1)
            geo.box("board", (length - 0.0012, width - 0.0014, 0.02),
                    (x + length / 2, y + width / 2, -0.010 + rnd.uniform(-0.0006, 0.0)), mat, None, 0.0011,
                    (rnd.uniform(-0.003, 0.003), 0, 0))
            x += length
        y += width


def room(m):
    boards(lm.wood("oak.floor", (0.050, 0.026, 0.013), (0.105, 0.058, 0.029), (0.155, 0.092, 0.048), "X",
                   (0.34, 0.60), 0.15, 1.3, 0.35), -2.2, 2.4, -1.6, 1.5)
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


def cabinet_lights(root):
    """Small strips tucked behind the rails, out of sight."""
    def strip(x, y, z, tx, ty, tz, size, power):
        o = stage.area((x, y, z), (tx, ty, tz), size, power, (1.0, 0.86, 0.70), "strip")
        o.parent = root
        return o
    strip(0.0, 0.030, 0.998, 0.06, 0.30, 0.86, (0.60, 0.02), 1.5)
    strip(0.05, 0.030, 0.300, 0.08, 0.25, 0.12, (0.50, 0.02), 0.9)
    strip(-0.05, 0.030, 0.775, 0.0, 0.30, 0.50, (0.55, 0.02), 1.0)


def camera():
    return stage.Camera((0.0, -3.2, 1.2), 2176.0, 560.0, -41.0)


def build(with_rack=True):
    stage.reset()
    m = lm.leslie_set()
    root, horn, drum = leslie.build(m, stage.font())
    root.location = (*CABINET, 0)
    root.rotation_euler = (0, 0, math.radians(YAW))
    room(m)
    lights()
    cabinet_lights(root)
    return camera(), horn, drum, m


def main():
    mode = sys.argv[1]
    cam, horn, drum, _ = build()
    if mode == "preview":
        out = sys.argv[2]
        x0, y0, x1, y1, density, spp = map(float, sys.argv[3:9])
        h = float(sys.argv[9]) if len(sys.argv) > 9 else 35
        d = float(sys.argv[10]) if len(sys.argv) > 10 else 20
        horn.rotation_euler[2] = math.radians(h)
        drum.rotation_euler[2] = math.radians(d)
        cam.frame(x0, y0, x1, y1, density)
        stage.quality(int(spp), 0.5)
        stage.render(out)


if __name__ == "__main__":
    main()
