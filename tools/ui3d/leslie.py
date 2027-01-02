"""Leslie 122 seen from behind with its back panels off.

Cabinet space: X right, Y into the cabinet, Z up from the floor, metres. The
outer size (41 x 29 x 20.5 in) is the 1971 manual's; everything inside is
proportioned from the photographs in the research atlas, not measured.
"""
import math

import bpy

import geo

W, D, H = 0.737, 0.521, 1.041
WALL = 0.019
BASE = 0.048                 # top of the plinth board
LOWER_SHELF = 0.352          # top face of the woofer shelf
UPPER_SHELF = 0.778          # top face of the horn shelf
HORN = (0.040, 0.262)        # rotor axes, x and y
DRUM = (0.105, 0.262)
DRUM_R, DRUM_H = 0.222, 0.246


def _panel_with_slots(name, width, z0, z1, slots, slot_h, margin, mat, parent, place):
    """Solid wood between the slots; each slot has routed round ends."""
    holes = []
    for z in slots:
        w = width - 2 * margin
        holes.append(geo.rounded(w, slot_h, slot_h * 0.499, 8, 0.0, z))
    outline = [(-width / 2, z0), (width / 2, z0), (width / 2, z1), (-width / 2, z1)]
    obj = geo.plate(name, outline, WALL, mat, parent, holes, 0.0012)
    place(obj)
    # Slanted slats hang behind the slots and hide the works from the front.
    return obj


def cabinet(m, root):
    half = W / 2
    lower = [0.098 + 0.052 * i for i in range(5)]
    upper = [0.826, 0.868, 0.910, 0.952]
    slots = lower + upper

    def side(sign):
        def place(obj):
            obj.rotation_euler = (math.radians(90), 0, math.radians(90))
            obj.location = (sign * half - (WALL if sign > 0 else 0), D / 2, 0)
        return place

    def front(obj):
        obj.rotation_euler = (math.radians(90), 0, 0)
        obj.location = (0, D, 0)

    top = H - WALL
    for sign in (-1, 1):
        _panel_with_slots("side", D, BASE, top, slots, 0.014, 0.052, m["walnut_v"], root, side(sign))
    _panel_with_slots("front", W - 2 * WALL, BASE, top, slots, 0.014, 0.06, m["inside_v"], root, front)
    # Inner faces are unfinished veneer, a hair inside the walnut shell.
    for sign in (-1, 1):
        def place(obj, s=sign):
            obj.rotation_euler = (math.radians(90), 0, math.radians(90))
            obj.location = (s * (half - WALL) - (0.0012 if s > 0 else 0), D / 2, 0)
        holes = [geo.rounded(D - 0.108, 0.013, 0.0064, 8, 0.0, z) for z in slots]
        skin = geo.plate("side.in", [(-D / 2 + .004, BASE), (D / 2 - .004, BASE),
                                     (D / 2 - .004, top), (-D / 2 + .004, top)],
                         0.0012, m["inside_v"], root, holes)
        place(skin)
    # Louvre slats.
    for z in slots:
        geo.box("slat", (W - 0.14, 0.003, 0.030), (0, D - WALL - 0.011, z + 0.004),
                m["black_paint"], root, 0.0004, (math.radians(-38), 0, 0))
        for sign in (-1, 1):
            geo.box("slat", (0.003, D - 0.13, 0.030), (sign * (half - WALL - 0.011), D / 2, z + 0.004),
                    m["black_paint"], root, 0.0004, (0, math.radians(38 * -sign), 0))

    # Lid with the moulded overhang, and the plinth it stands on.
    geo.box("lid", (W + 0.036, D + 0.030, WALL), (0, D / 2, H - WALL / 2), m["walnut_h"], root, 0.006)
    geo.box("lid.lip", (W + 0.014, D + 0.010, 0.012), (0, D / 2, H - WALL - 0.006), m["walnut_h"], root, 0.003)
    geo.box("plinth", (W + 0.046, D + 0.046, 0.030), (0, D / 2, BASE - 0.015), m["walnut_h"], root, 0.008)
    for sx in (-1, 1):
        for sy in (0.05, D - 0.05):
            geo.cylinder("glide", 0.014, 0.018, (sx * (half - 0.05), sy, 0), m["steel_dark"], root)

    # Shelves: the horn shelf and the woofer shelf with its throat.
    inner = W - 2 * WALL
    y0, y1 = 0.014, D - WALL - 0.001
    geo.plate("shelf.up", [(-inner / 2, y0), (inner / 2, y0), (inner / 2, y1), (-inner / 2, y1)],
              WALL, m["shelf"], root, [(HORN[0], HORN[1], 0.026)], 0.0008).location = (0, 0, UPPER_SHELF - WALL)
    geo.plate("shelf.low", [(-inner / 2, y0), (inner / 2, y0), (inner / 2, y1), (-inner / 2, y1)],
              WALL, m["shelf"], root, [(DRUM[0], DRUM[1], 0.165), (-0.235, 0.20, 0.011)],
              0.0008).location = (0, 0, LOWER_SHELF - WALL)
    geo.box("floor", (inner, D - WALL, 0.006), (0, (D - WALL) / 2, BASE + 0.003), m["shelf"], root, 0.0005)

    # Cleats the back panels screw to, painted black on their faces.
    c = 0.030
    for sign in (-1, 1):
        x = sign * (inner / 2 - c / 2)
        for lo, hi in ((BASE + 0.006, LOWER_SHELF - WALL), (LOWER_SHELF, UPPER_SHELF - WALL),
                       (UPPER_SHELF, H - WALL)):
            geo.box("cleat", (c, 0.022, hi - lo), (x, 0.016, (lo + hi) / 2), m["pale_wood"], root, 0.0012)
    for z in (LOWER_SHELF - WALL / 2, UPPER_SHELF - WALL / 2):
        geo.box("rail", (inner, 0.024, 0.034), (0, 0.013, z), m["black_paint"], root, 0.0014)
    geo.box("rail.top", (inner, 0.020, 0.018), (0, 0.014, H - WALL - 0.009), m["pale_wood"], root, 0.0012)
    geo.box("rail.base", (inner, 0.020, 0.020), (0, 0.012, BASE + 0.010), m["black_paint"], root, 0.0012)
    # Wing-nut studs left where the panels were.
    for z in (LOWER_SHELF - WALL / 2, UPPER_SHELF - WALL / 2):
        for x in (-0.31, -0.105, 0.105, 0.31):
            geo.cylinder("panel.stud", 0.0032, 0.011, (x, 0.001, z), m["zinc"], root, 0.0004,
                         (math.radians(90), 0, 0), 24)
    # Pale blocks glued into the top corners.
    for sign in (-1, 1):
        geo.box("glue", (0.026, D - 0.07, 0.026), (sign * (inner / 2 - 0.013), D / 2, H - WALL - 0.013),
                m["pale_wood"], root, 0.001)


def horn_rotor(m, root):
    """Two-bell treble rotor; spin the returned empty about Z."""
    z0 = UPPER_SHELF
    pivot = geo.empty("horn.pivot", (HORN[0], HORN[1], 0), parent=root)
    b = m["bakelite"]
    # Three-step pulley and hub.
    geo.lathe("horn.pulley", [(0.010, 0.012), (0.066, 0.012), (0.0675, 0.0135), (0.0615, 0.0175),
                              (0.0675, 0.0215), (0.069, 0.023), (0.0695, 0.0245), (0.0640, 0.0285),
                              (0.0695, 0.0325), (0.0715, 0.034), (0.072, 0.0355), (0.0665, 0.0395),
                              (0.072, 0.0435), (0.071, 0.0455), (0.040, 0.0480), (0.030, 0.052),
                              (0.0265, 0.060), (0.0, 0.060)], b, pivot, (0, 0, z0), segments=96)
    geo.cylinder("horn.neck", 0.0135, 0.014, (0, 0, z0 - 0.002), m["zinc"], root)

    def centre(t):
        # Leaves the hub steeply, then lies back towards level.
        r = 0.006 + 0.229 * t
        z = 0.052 + 0.082 * (1 - (1 - t) ** 1.7)
        return r, z

    n = 40
    for side in (0, 1):
        path, radii = [], []
        for i in range(n + 1):
            t = i / n
            r, z = centre(t)
            path.append((r, 0, z0 + z))
            radii.append(0.0165 + 0.016 * t + 0.0385 * t ** 4.2)
        bell = geo.sweep("horn.bell", path, radii, b, pivot, 72, 60, 0.0028)
        bell.rotation_euler = (0, 0, math.pi * side)
        a, c = path[-2], path[-1]
        tilt = math.atan2(c[2] - a[2], c[0] - a[0])
        mouth = geo.empty("mouth", c, (0, math.pi / 2 - tilt, math.pi * side), pivot)
        mouth.location = (c[0] * (-1 if side else 1), 0, c[2])
        R = radii[-1]
        # Rolled lip, clamp ring and the deflector cone held in the mouth.
        geo.lathe("horn.lip", [(R - 0.0030, -0.003), (R + 0.0010, -0.0035), (R + 0.0032, -0.001),
                               (R + 0.0032, 0.002), (R + 0.0008, 0.0042), (R - 0.0030, 0.0036),
                               (R - 0.0030, -0.003)], b, mouth, segments=96)
        geo.lathe("horn.ring", [(R + 0.0005, -0.013), (R + 0.0022, -0.013), (R + 0.0022, -0.006),
                                (R + 0.0005, -0.006)], m["bakelite_worn"], mouth, segments=96)
        geo.lathe("horn.deflector", [(0.0, -0.030), (0.004, -0.0285), (R * 0.44, -0.0035),
                                     (R * 0.50, 0.0005), (R * 0.50, 0.0025), (R * 0.43, -0.0012),
                                     (0.004, -0.0262), (0.0, -0.0275)], b, mouth, segments=72)
        for k in range(3):
            a = math.radians(90 + 120 * k)
            geo.box("horn.strut", (R * 0.56, 0.0052, 0.0022),
                    (math.cos(a) * R * 0.74, math.sin(a) * R * 0.74, 0.0012), b, mouth, 0.0006, (0, 0, a))
        # Moulding seam along the top, as the two halves were bonded.
        seam = [(p[0], 0, p[2] + r * 1.002) for p, r in zip(path, radii)]
        wire = geo.wire("horn.seam", seam[2:-1:4] + [seam[-2]], 0.0005, b, pivot, 6)
        wire.rotation_euler = (0, 0, math.pi * side)
    # Balance weights. The rotor is the same after half a turn, so half a turn is drawn.
    for side in (-1, 1):
        geo.box("horn.weight", (0.020, 0.010, 0.006), (0.0, side * 0.052, z0 + 0.0495), m["zinc"], pivot, 0.001)
        geo.screw("horn.weight.screw", (0.0, side * 0.052, z0 + 0.0525), m["brass"], pivot, 0.0034)
    return pivot


def horn_fixed(m, root):
    """Driver below the shelf, upper motors, belt and tension arm."""
    z0 = UPPER_SHELF
    x, y = HORN
    geo.lathe("driver", [(0, -0.142), (0.040, -0.142), (0.0445, -0.139), (0.0455, -0.135),
                         (0.0455, -0.112), (0.0440, -0.109), (0.0500, -0.107), (0.0505, -0.096),
                         (0.0480, -0.093), (0.0300, -0.088), (0.0215, -0.066), (0.0195, -0.040),
                         (0.0260, -0.034), (0.0260, -0.019), (0.0, -0.019)], m["cast_grey"], root,
              (x, y, z0), segments=72)
    geo.lathe("driver.ring", [(0.0463, -0.136), (0.0472, -0.136), (0.0472, -0.111), (0.0463, -0.111)],
              m["black_paint"], root, (x, y, z0), segments=72)
    for k in range(4):
        a = math.radians(45 + 90 * k)
        geo.cylinder("driver.bolt", 0.0038, 0.005,
                     (x + 0.0455 * math.cos(a), y + 0.0455 * math.sin(a), z0 - 0.0935), m["zinc"], root,
                     segments=6)
    _motors(m, root, (-0.205, 0.165), z0 - WALL - 0.002, -1)
    # Drive pulley comes up through the shelf on a sprung plate.
    px, py = -0.205, 0.165
    geo.box("motor.plate", (0.118, 0.082, 0.003), (px + 0.005, py, z0 + 0.0025), m["steel_dark"], root, 0.0008)
    geo.lathe("motor.pulley", [(0, 0.020), (0.0065, 0.020), (0.0055, 0.0235), (0.0070, 0.027),
                               (0.0095, 0.0275), (0.0080, 0.031), (0.0098, 0.0345), (0.0125, 0.035),
                               (0.0108, 0.0385), (0.0125, 0.042), (0.0120, 0.044), (0, 0.044)],
              m["zinc"], root, (px, py, z0), segments=48)
    for dx, dy in ((-0.045, -0.03), (0.055, -0.03), (-0.045, 0.03), (0.055, 0.03)):
        wing_nut(m, root, (px + dx, py + dy, z0 + 0.004))
    belt(m, root, (px, py, 0.0088), (x, y, 0.0645), z0 + 0.0305, "belt.horn")


def wing_nut(m, root, loc):
    geo.cylinder("wing.boss", 0.0048, 0.008, loc, m["zinc"], root, 0.0008, segments=24)
    geo.cylinder("wing.stud", 0.0026, 0.016, loc, m["zinc"], root, 0.0004, segments=20)
    turn = math.radians((hash((round(loc[0], 3), round(loc[1], 3))) % 180))
    for side in (0, 1):
        ear = geo.box("wing.ear", (0.011, 0.0022, 0.0085), (0, 0, 0), m["zinc"], root, 0.0009)
        a = turn + math.pi * side
        ear.location = (loc[0] + 0.0085 * math.cos(a), loc[1] + 0.0085 * math.sin(a), loc[2] + 0.0075)
        ear.rotation_euler = (0, math.radians(-24), a)


def belt(m, root, small, large, z, name):
    """Round belt around two pulleys given as (x, y, radius)."""
    x1, y1, r1 = small
    x2, y2, r2 = large
    dx, dy = x2 - x1, y2 - y1
    dist = math.hypot(dx, dy)
    base = math.atan2(dy, dx)
    off = math.acos((r1 - r2) / dist)
    pts = []
    for i in range(33):
        a = base + off + (2 * math.pi - 2 * off) * i / 32
        pts.append((x1 + r1 * math.cos(a), y1 + r1 * math.sin(a), z))
    for i in range(49):
        a = base - off + 2 * off * i / 48
        pts.append((x2 + r2 * math.cos(a), y2 + r2 * math.sin(a), z))
    curve = bpy.data.curves.new(name, "CURVE")
    curve.dimensions = "3D"
    curve.bevel_depth = 0.0022
    curve.bevel_resolution = 3
    spline = curve.splines.new("POLY")
    spline.points.add(len(pts) - 1)
    for sp, p in zip(spline.points, pts):
        sp.co = (*p, 1)
    spline.use_cyclic_u = True
    obj = bpy.data.objects.new(name, curve)
    bpy.context.scene.collection.objects.link(obj)
    curve.materials.append(m["belt"])
    obj.parent = root
    return obj


def _motors(m, root, at, z, up):
    """Two-speed stack: the big fast motor against the shelf, the small slow one beyond it."""
    x, y = at

    def slab(size, z0, z1, mat, edge=0.0012, dx=0.0):
        a, b = sorted((z + up * z0, z + up * z1))
        return geo.box("motor", (size[0], size[1], b - a), (x + dx, y, (a + b) / 2), mat, root, edge)

    for sx in (-1, 1):
        for sy in (-1, 1):
            a, b = sorted((z, z + up * 0.150))
            geo.cylinder("motor.post", 0.0024, b - a, (x + sx * 0.030, y + sy * 0.030, a), m["zinc"], root,
                         0.0004, segments=16)
    slab((0.088, 0.078), 0.008, 0.016, m["steel_dark"])
    slab((0.084, 0.072), 0.016, 0.030, m["black_paint"], 0.003)
    for i in range(9):   # laminations
        slab((0.080, 0.070), 0.031 + 0.0036 * i, 0.0342 + 0.0036 * i, m["lamination"], 0.0002)
    slab((0.084, 0.072), 0.064, 0.080, m["black_paint"], 0.003)
    for sy in (-1, 1):   # coils
        geo.box("motor.coil", (0.040, 0.014, 0.030), (x, y + sy * 0.041, z + up * 0.047), m["coil_tape"], root, 0.005)
    slab((0.062, 0.056), 0.090, 0.094, m["zinc"], 0.0006)
    for i in range(6):
        slab((0.052, 0.046), 0.096 + 0.0036 * i, 0.0992 + 0.0036 * i, m["lamination"], 0.0002)
    geo.box("motor.coil2", (0.026, 0.060, 0.016), (x, y, z + up * 0.107), m["copper"], root, 0.004)
    slab((0.056, 0.050), 0.120, 0.132, m["black_paint"], 0.002)
    a, b = sorted((z + up * 0.132, z + up * 0.145))
    geo.cylinder("motor.bearing", 0.011, b - a, (x, y, a), m["cast_grey"], root)
    label = geo.box("motor.label", (0.046, 0.0004, 0.012), (x, y - 0.0364, z + up * 0.072), m["paper_old"], root, 0.0)
    return label


def makers_slip(m, pivot, angle, radius, z, font):
    """A printed slip glued round the drum, brown with age."""
    def lay(mesh, lift):
        # Flat x runs round the drum, flat y up it.
        for v in mesh.vertices:
            r, t = radius + lift + v.co.z, angle + v.co.x / radius
            v.co = (r * math.cos(t), r * math.sin(t), z + v.co.y)

    w, h, n = 0.074, 0.047, 24
    edge = lambda i, k: 0.00014 * math.sin(i * 2.3 + k * 1.7) * math.sin(i * 0.9 + k)  # Not quite true.
    verts = [(w * (i / n - 0.5), h * (k - 0.5) + edge(i, k), 0.0) for i in range(n + 1) for k in (0, 1)]
    faces = [(2 * i, 2 * i + 2, 2 * i + 3, 2 * i + 1) for i in range(n)]
    paper = bpy.data.meshes.new("drum.slip")
    paper.from_pydata(verts, [], faces)
    lay(paper, 0.0006)
    geo.link(paper, "drum.slip", m["paper_brown"], pivot, 60)
    if font is None:
        return
    for body, size, y in (("ELECTRO MUSIC", 0.0092, 0.0130), ("PASADENA, CALIFORNIA", 0.0050, 0.0042),
                          ("BASS ROTOR", 0.0062, -0.0085), ("INSPECTED 14", 0.0046, -0.0162)):
        flat = geo.text("print", body, size, (0, y, 0), mat=None, font=font, spacing=1.08)
        bpy.context.view_layer.update()
        mesh = bpy.data.meshes.new_from_object(flat.evaluated_get(bpy.context.evaluated_depsgraph_get()))
        for v in mesh.vertices:
            v.co.y += y
        bpy.data.objects.remove(flat)
        lay(mesh, 0.0008)
        geo.link(mesh, "drum.print", m["ink_faded"], pivot)
    rule = bpy.data.meshes.new("drum.rule")
    rule.from_pydata([(w * 0.8 * (i / n - 0.5), -0.0022 + k * 0.0004, 0.0) for i in range(n + 1) for k in (0, 1)], [], faces)
    lay(rule, 0.0008)
    geo.link(rule, "drum.rule", m["ink_faded"], pivot)


def drum_rotor(m, root, font=None):
    """Wooden bass rotor: a closed half and a curved scoop that throws sound out."""
    pivot = geo.empty("drum.pivot", (DRUM[0], DRUM[1], 0), parent=root)
    z0 = BASE + 0.022
    R, h = DRUM_R, DRUM_H
    skin = m["drum_cloth"]
    disc = lambda name, z, t, r: geo.lathe(name, [(0.008, z), (r - 0.001, z), (r, z + 0.001),
                                                  (r, z + t - 0.001), (r - 0.001, z + t), (0.008, z + t)],
                                           m["drum_board"], pivot, segments=128)
    disc("drum.base", z0, 0.010, R + 0.004)
    # Rim at the top carries the belt; spokes leave the throat open to the woofer.
    geo.lathe("drum.rim", [(R - 0.045, z0 + h - 0.010), (R + 0.003, z0 + h - 0.010), (R + 0.004, z0 + h - 0.008),
                           (R - 0.001, z0 + h - 0.005), (R + 0.004, z0 + h - 0.002), (R + 0.003, z0 + h),
                           (R - 0.045, z0 + h), (R - 0.045, z0 + h - 0.010)], m["drum_board"], pivot, segments=128)
    for k in range(3):
        a = math.radians(30 + 120 * k)
        geo.box("drum.spoke", (R - 0.03, 0.020, 0.008),
                (math.cos(a) * R * 0.45, math.sin(a) * R * 0.45, z0 + h - 0.005), m["black_paint"], pivot, 0.001, (0, 0, a))
    geo.cylinder("drum.shaft", 0.0064, h + 0.030, (0, 0, z0 - 0.012), m["steel"], pivot, segments=32)
    geo.cylinder("drum.collar", 0.014, 0.016, (0, 0, z0 + h - 0.028), m["zinc"], pivot, segments=32)

    # Wrapped skin over the closed side, opening centred on -Y at angle zero.
    gap = math.radians(122)
    first = -math.pi / 2 + gap / 2
    total = 2 * math.pi - gap
    n = 96
    verts, faces = [], []
    for i in range(n + 1):
        a = first + total * i / n
        for r in (R, R - 0.004):
            for z in (z0 + 0.010, z0 + h - 0.009):
                verts.append((r * math.cos(a), r * math.sin(a), z))
    for i in range(n):
        a, b = i * 4, (i + 1) * 4
        faces += [[a, b, b + 1, a + 1], [a + 3, b + 3, b + 2, a + 2]]
    for i in (0, n):
        a = i * 4
        faces.append([a, a + 1, a + 3, a + 2])
    mesh = bpy.data.meshes.new("drum.skin")
    mesh.from_pydata(verts, [], faces)
    geo.link(mesh, "drum.skin", skin, pivot, 40)

    # The cloth is lapped and stapled where its ends meet, with the maker's slip beside it.
    for i, a in enumerate((math.radians(78), math.radians(104))):
        strip = geo.box("drum.lap", (0.030, 0.0012, h - 0.022), (R * math.cos(a), R * math.sin(a), z0 + h / 2),
                        m["drum_board"] if i else skin, pivot, 0.0004, (0, 0, a - math.pi / 2))
        for k in range(7):
            z = z0 + 0.026 + k * (h - 0.050) / 6
            for off in (-0.010, 0.010):
                geo.box("drum.staple", (0.0012, 0.0010, 0.010), (off, 0.0010, z - (z0 + h / 2)), m["zinc"], strip, 0.0)
    makers_slip(m, pivot, math.radians(41), R, z0 + h * 0.62, font)

    # Cheeks run back from each edge of the opening; the scoop curves between them.
    ex = R * math.cos(first)
    ey = R * math.sin(first)
    back = R * 0.80
    bx = R * 0.52                    # the throat narrows to clear the drum wall
    run = math.hypot(ex - bx, back - ey)
    lean = math.atan2(ex - bx, back - ey)
    for sign in (-1, 1):
        geo.box("drum.cheek", (0.009, run, h - 0.020),
                (sign * ((ex + bx) / 2 - 0.0045), (ey + back) / 2, z0 + h / 2), m["drum_scoop"], pivot, 0.0008,
                (0, 0, sign * lean))
        geo.box("drum.edge", (0.013, 0.006, h - 0.020), (sign * (ex - 0.005), ey + 0.001, z0 + h / 2),
                m["drum_board"], pivot, 0.001)
    # Scoop profile: vertical under the throat at the back, level at the opening.
    steps = 24
    verts, faces = [], []
    for i in range(steps + 1):
        a = math.pi / 2 * i / steps
        y = ey - 0.006 + (back - ey) * (math.sin(a) ** 0.92)
        z = z0 + 0.012 + (h - 0.030) * (1 - math.cos(a)) ** 1.05
        half = ex + (bx - ex) * (y - ey) / (back - ey) - 0.006
        for x in (-half, half):
            verts.append((x, y, z))
    for i in range(steps):
        a = i * 2
        faces.append([a, a + 1, a + 3, a + 2])
    mesh = bpy.data.meshes.new("drum.scoop")
    mesh.from_pydata(verts, [], faces)
    geo.link(mesh, "drum.scoop", m["drum_scoop"], pivot, 60)
    # Dowel brace across the mouth, and one balance washer.
    geo.cylinder("drum.dowel", 0.0062, 2 * ex - 0.016, (-ex + 0.008, ey + 0.030, z0 + h * 0.60), m["dowel"], pivot,
                 0.0004, (0, math.radians(90), 0), 24)
    geo.cylinder("drum.washer", 0.011, 0.003, (0.5 * R, 0.868 * R, z0 + h * 0.72), m["zinc"], pivot, 0.0004,
                 (math.radians(-90), 0, math.radians(-30)), 32)
    return pivot


def bass_fixed(m, root):
    """15-inch woofer firing down, lower motors, belt and crossover."""
    x, y = DRUM
    z = LOWER_SHELF
    R = 0.194
    # Frame ring, sloping arms with the cone showing between them, magnet on top.
    geo.lathe("woofer.flange", [(0.158, 0.0), (R, 0.0), (R + 0.0015, 0.002), (R, 0.0065), (0.184, 0.0085),
                                (0.176, 0.020), (0.168, 0.024), (0.158, 0.024)], m["cast_black"], root,
              (x, y, z), segments=128)
    geo.lathe("woofer.cone", [(0.166, 0.006), (0.130, 0.040), (0.062, 0.094), (0.050, 0.100)],
              m["cone"], root, (x, y, z), segments=96)
    geo.lathe("woofer.neck", [(0.050, 0.092), (0.078, 0.094), (0.084, 0.100), (0.084, 0.108), (0.0, 0.108)],
              m["cast_black"], root, (x, y, z), segments=96)
    arms = 8
    for k in range(arms):
        a = 2 * math.pi * (k + 0.5) / arms
        verts, faces = [], []
        prof = [(0.184, 0.008, 0.029), (0.172, 0.026, 0.021), (0.148, 0.048, 0.015), (0.118, 0.072, 0.0125),
                (0.094, 0.090, 0.0145), (0.080, 0.100, 0.021)]
        for r, h, half in prof:
            for off in (0.0, -0.007):
                for s in (-1, 1):
                    verts.append((r + off * 0.5, s * half * (1.0 if off == 0 else 0.86), h + off))
        for i in range(len(prof) - 1):
            p, q = i * 4, (i + 1) * 4
            faces += [[p, q, q + 1, p + 1], [p + 2, p + 3, q + 3, q + 2],
                      [p, p + 2, q + 2, q], [p + 1, q + 1, q + 3, p + 3]]
        mesh = bpy.data.meshes.new("woofer.arm")
        mesh.from_pydata(verts, [], faces)
        arm = geo.link(mesh, "woofer.arm", m["cast_black"], root, 50)
        arm.location = (x, y, z)
        arm.rotation_euler = (0, 0, a)
        geo.bevel(arm, 0.002, 2, 50)
    geo.lathe("woofer.magnet", [(0.0, 0.106), (0.082, 0.106), (0.084, 0.108), (0.084, 0.136), (0.082, 0.138),
                                (0.0, 0.138)], m["black_paint"], root, (x, y, z), segments=96)
    geo.lathe("woofer.cap", [(0.0, 0.138), (0.0775, 0.138), (0.0785, 0.139), (0.0785, 0.1455), (0.077, 0.147),
                             (0.0, 0.147)], m["steel"], root, (x, y, z), segments=96)
    for k in range(4):
        a = math.radians(20 + 90 * k)
        geo.cylinder("woofer.bolt", 0.0055, 0.006, (x + 0.187 * math.cos(a), y + 0.187 * math.sin(a), z + 0.0075),
                     m["zinc"], root, segments=6)

    _motors(m, root, (-0.235, 0.20), z + 0.006, 1)
    geo.box("motor.base", (0.150, 0.120, 0.005), (-0.235, 0.20, z + 0.0035), m["steel_dark"], root, 0.0008)
    for dx, dy in ((-0.062, -0.046), (0.062, -0.046), (-0.062, 0.046), (0.062, 0.046)):
        wing_nut(m, root, (-0.235 + dx, 0.20 + dy, z + 0.006))
    # Drum belt runs under the shelf.
    rim = BASE + 0.022 + DRUM_H - 0.005
    geo.lathe("drum.drive", [(0, -0.010), (0.010, -0.010), (0.0115, -0.008), (0.0095, 0.0), (0.0115, 0.008),
                             (0.010, 0.010), (0, 0.010)], m["zinc"], root, (-0.235, 0.20, rim), segments=40)
    geo.cylinder("drum.drive.shaft", 0.004, 0.060, (-0.235, 0.20, rim), m["steel"], root, segments=20)
    belt(m, root, (-0.235, 0.20, 0.0108), (x, y, DRUM_R + 0.0005), rim, "belt.drum")
    geo.cylinder("drum.bearing", 0.020, 0.010, (x, y, BASE + 0.006), m["zinc"], root, segments=40)

    # Crossover: coil, two paper capacitors and a tag strip on a board.
    bx, by = 0.285, 0.39
    geo.box("xover.board", (0.012, 0.16, 0.14), (0.343, 0.36, 0.60), m["pale_wood"], root, 0.001)
    geo.lathe("xover.coil", [(0.012, 0), (0.040, 0), (0.042, 0.004), (0.042, 0.026), (0.040, 0.030), (0.012, 0.030),
                             (0.012, 0)], m["copper"], root, (0.336, 0.34, 0.63), (0, math.radians(-90), 0), 64)
    geo.cylinder("xover.cap", 0.017, 0.070, (0.318, 0.325, 0.555), m["cap_wax"], root, 0.002,
                 (math.radians(-90), 0, 0), 40)


def _tube(m, root, loc, radius, height, base_mat, base_h, plates=0.5, name="tube", getter=True):
    x, y, z = loc
    geo.lathe(name + ".base", [(0, 0), (radius * 0.94, 0), (radius * 0.97, 0.002), (radius * 0.97, base_h - 0.002),
                               (radius * 0.9, base_h), (0, base_h)], base_mat, root, loc, segments=48)
    top = height
    r = radius
    envelope = [(r * 0.86, base_h - 0.002), (r * 0.93, base_h + 0.005), (r * 1.0, base_h + 0.016),
                (r, top - r * 0.95), (r * 0.94, top - r * 0.60), (r * 0.74, top - r * 0.26),
                (r * 0.42, top - r * 0.07), (r * 0.10, top), (0, top + 0.0012)]
    geo.lathe(name + ".glass", envelope, m["glass"], root, loc, segments=64, angle=70)
    inner = [(p[0] * 0.965, p[1] - 0.0008) for p in envelope[:-1]] + [(0, top - 0.0004)]
    if getter:
        cap = [p for p in inner if p[1] > top - r * 1.05]
        geo.lathe(name + ".getter", [(c[0] * 0.995, c[1]) for c in cap], m["getter"], root, loc, segments=64, angle=70)
    lo, hi = base_h + 0.012, top - r * 1.25
    half = r * plates
    geo.lathe(name + ".plate", [(half, lo), (half, hi), (half * 0.96, hi), (half * 0.96, lo)], m["plate_grey"], root,
              loc, segments=12, angle=20)
    for s in (-1, 1):
        geo.box(name + ".fin", (half * 0.9, 0.0008, hi - lo - 0.002), (x + s * half * 1.25, y, z + (lo + hi) / 2),
                m["plate_grey"], root, 0.0)
    for zz in (lo - 0.002, hi + 0.001):
        geo.cylinder(name + ".mica", r * 0.86, 0.0006, (x, y, z + zz), m["mica"], root, 0.0, segments=40)
    geo.cylinder(name + ".heater", half * 0.22, hi - lo + 0.010, (x, y, z + lo - 0.005), m["heater"], root, 0.0004,
                 segments=16)


def amplifier(m, root, font=None):
    """Type 122 chassis standing on the cabinet floor, knob end towards us."""
    amp = geo.empty("amp", (-0.236, 0.030, BASE + 0.016), (0, 0, math.radians(-3.5)), root)
    w, d, h = 0.150, 0.390, 0.064
    alu = m["chassis"]
    geo.span("amp.chassis", (-w / 2, 0, 0), (w / 2, d, h), alu, amp, 0.0016)
    for x in (-w / 2 + 0.014, w / 2 - 0.014):
        for y in (0.012, d - 0.012):
            geo.cylinder("amp.foot", 0.009, 0.014, (x, y, -0.012), m["rubber"], amp)
    # Two 6550s, two 12AU7s, the 0C3 and the can capacitor.
    octal = m["bakelite_brown"]
    _tube(m, amp, (-0.030, 0.150, h), 0.0235, 0.112, m["tube_metal"], 0.030, 0.48, "6550a")
    _tube(m, amp, (0.034, 0.168, h), 0.0235, 0.112, m["tube_metal"], 0.030, 0.48, "6550b")
    _tube(m, amp, (0.046, 0.066, h), 0.0105, 0.052, m["tube_shield"], 0.010, 0.44, "12au7a")
    _tube(m, amp, (-0.004, 0.074, h), 0.0105, 0.052, m["tube_shield"], 0.010, 0.44, "12au7b")
    _tube(m, amp, (-0.052, 0.092, h), 0.0150, 0.074, octal, 0.020, 0.40, "0c3", False)
    geo.lathe("amp.can", [(0, 0), (0.0172, 0), (0.0172, 0.003), (0.0160, 0.004), (0.0160, 0.072), (0.0150, 0.074),
                          (0, 0.074)], m["tube_shield"], amp, (-0.048, 0.212, h), segments=48)
    # Power and output transformers at the far end.
    for y, hgt in ((0.262, 0.074), (0.340, 0.084)):
        geo.box("amp.core", (0.100, 0.052, hgt - 0.018), (0.008, y, h + 0.009 + (hgt - 0.018) / 2), m["lamination"], amp, 0.001)
        for s in (-1, 1):
            geo.box("amp.bell", (0.078, 0.016, hgt - 0.022), (0.008, y + s * 0.030, h + 0.010 + (hgt - 0.022) / 2),
                    m["transformer"], amp, 0.008)
        for sx in (-1, 1):
            geo.box("amp.tab", (0.016, 0.040, 0.002), (0.008 + sx * 0.055, y, h + 0.001), m["zinc"], amp, 0.0004)
    # Front apron: six-pin connector, fuse, motor outlets.
    f = (math.radians(90), 0, 0)
    geo.cylinder("amp.six.ring", 0.0215, 0.004, (0.040, 0.0005, 0.034), m["zinc"], amp, rot=f)
    geo.cylinder("amp.six.face", 0.0180, 0.0052, (0.040, 0.0005, 0.034), m["bakelite"], amp, rot=f)
    for k in range(6):
        a = math.radians(60 * k + 20)
        geo.cylinder("amp.pin", 0.0020, 0.016, (0.040 + 0.0105 * math.cos(a), 0, 0.034 + 0.0105 * math.sin(a)),
                     m["brass"], amp, 0.0005, f, 16)
    geo.cylinder("amp.fuse", 0.0075, 0.014, (0.003, 0.0005, 0.038), m["bakelite"], amp, 0.001, f, 32)
    for x in (-0.036, -0.058):
        geo.box("amp.outlet", (0.018, 0.004, 0.028), (x, -0.001, 0.034), m["bakelite_brown"], amp, 0.002)
    # Silk-screened label and the volume knob on top.
    geo.box("amp.label", (0.094, 0.046, 0.0004), (0.012, 0.026, h + 0.0004), m["label_black"], amp, 0.0)
    ink = m["ink_white"]
    zt = h + 0.00075
    if font is not None:
        geo.text("amp.t1", "LESLIE", 0.0088, (0.000, 0.0185, zt), (0, 0, 0), ink, amp, font)
        geo.text("amp.t2", "TYPE 122", 0.0060, (0.000, 0.0105, zt), (0, 0, 0), ink, amp, font)
    knob = geo.lathe("amp.knob", [(0, 0), (0.0095, 0), (0.0090, 0.010), (0.0070, 0.0125), (0, 0.0125)],
                     m["bakelite"], amp, (0.044, 0.030, h + 0.001), segments=40)
    geo.box("amp.pointer", (0.0050, 0.026, 0.0085), (0.044, 0.031, h + 0.0088), m["bakelite"], amp, 0.0022,
            (0, 0, math.radians(38)))
    return amp


def wiring(m, root):
    """Cloth-covered leads, laced by hand rather than run straight."""
    z2 = UPPER_SHELF - WALL
    hx, hy = HORN
    geo.wire("lead.driver", [(hx + 0.03, hy - 0.03, z2 - 0.088), (hx + 0.055, hy - 0.05, z2 - 0.150),
                             (0.20, 0.24, 0.60), (0.285, 0.30, 0.575), (0.325, 0.31, 0.60)], 0.0019, m["wire_green"], root)
    geo.wire("lead.driver2", [(hx + 0.034, hy - 0.028, z2 - 0.088), (hx + 0.060, hy - 0.046, z2 - 0.155),
                              (0.205, 0.245, 0.592), (0.288, 0.305, 0.569), (0.325, 0.318, 0.60)], 0.0019, m["wire_black"], root)
    geo.wire("lead.woofer", [(0.20, 0.20, LOWER_SHELF + 0.09), (0.268, 0.19, LOWER_SHELF + 0.055),
                             (0.322, 0.27, 0.45), (0.332, 0.33, 0.53)], 0.0022, m["wire_red"], root)
    left = -W / 2 + WALL
    geo.wire("loom", [(-0.262, 0.030, BASE + 0.050), (-0.300, 0.010, BASE + 0.030), (left + 0.020, 0.040, 0.18),
                      (left + 0.012, 0.050, 0.30), (left + 0.014, 0.046, LOWER_SHELF + 0.05),
                      (left + 0.010, 0.060, 0.55), (left + 0.022, 0.070, 0.70), (-0.262, 0.120, z2 - 0.060),
                      (-0.225, 0.150, z2 - 0.075)], 0.0034, m["wire_cloth"], root)
    geo.wire("loom2", [(-0.286, 0.030, BASE + 0.050), (-0.318, 0.018, BASE + 0.060), (left + 0.026, 0.046, 0.20),
                       (left + 0.018, 0.056, LOWER_SHELF + 0.02), (left + 0.030, 0.090, LOWER_SHELF + 0.07),
                       (-0.280, 0.160, LOWER_SHELF + 0.075)], 0.0030, m["wire_cloth"], root)
    geo.wire("loom3", [(-0.25, 0.20, BASE + 0.085), (-0.16, 0.10, BASE + 0.16), (-0.130, 0.044, 0.25),
                       (-0.118, 0.040, LOWER_SHELF + 0.01), (-0.10, 0.07, 0.43), (0.02, 0.14, 0.455)], 0.0021,
             m["wire_red"], root)
    for z in (0.24, 0.50, 0.64):
        geo.box("loom.clip", (0.020, 0.007, 0.007), (left + 0.012, 0.052, z), m["zinc"], root, 0.001)


def build(m, font=None, parent=None):
    root = geo.empty("leslie", parent=parent)
    cabinet(m, root)
    horn = horn_rotor(m, root)
    horn_fixed(m, root)
    drum = drum_rotor(m, root, font)
    bass_fixed(m, root)
    amplifier(m, root, font)
    wiring(m, root)
    return root, horn, drum
