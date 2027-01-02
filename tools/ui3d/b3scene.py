"""Shared Cycles set-up for the plugin's screens: materials, lights, colour and helpers.

Every screen of the interface is photographed in the same room, so the organ
(console.py) and the Leslie half import this module and change nothing in it
locally. Needs Python 3.13 with `pip install bpy==5.3.1 numpy pillow`.

Conventions
  units      metres in Blender; helpers below take millimetres (suffix _mm or the M factor)
  axes       X right, Y away from the player, Z up; the organ is centred on X = 0
  canvas     1280 x 800 logical pixels, rendered at 2560 x 1600
  grain      wood materials run along local X unless `axis` says otherwise
"""
import math
import os

import bpy
import mathutils

M = 0.001  # one millimetre
CANVAS = (1280, 800)
MASTER = (2560, 1600)
HERE = os.path.dirname(os.path.abspath(__file__))
FONT_DIR = os.path.join(HERE, "..", "..", "assets", "ui", "fonts")


# --------------------------------------------------------------------- scene
def reset(samples=256, scale=1.0, size=MASTER):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.render.engine = "CYCLES"
    s.cycles.device = "CPU"
    s.cycles.samples = samples
    s.cycles.use_adaptive_sampling = True
    s.cycles.adaptive_threshold = 0.015
    s.cycles.use_denoising = True
    s.cycles.denoiser = "OPENIMAGEDENOISE"
    s.cycles.denoising_input_passes = "RGB_ALBEDO_NORMAL"
    s.cycles.denoising_prefilter = "ACCURATE"
    s.cycles.max_bounces = 8
    s.cycles.diffuse_bounces = 4
    s.cycles.glossy_bounces = 5
    s.cycles.transmission_bounces = 6
    s.cycles.caustics_reflective = False
    s.cycles.caustics_refractive = False
    s.cycles.sample_clamp_indirect = 6.0
    s.cycles.pixel_filter_type = "BLACKMAN_HARRIS"
    s.cycles.filter_width = 1.35
    s.render.use_persistent_data = True
    s.render.resolution_x, s.render.resolution_y = size
    s.render.resolution_percentage = round(100 * scale)
    s.view_settings.view_transform = "AgX"
    s.view_settings.look = "AgX - Medium High Contrast"
    s.view_settings.exposure = 0.10
    s.render.image_settings.file_format = "PNG"
    s.render.image_settings.color_mode = "RGBA"
    s.render.image_settings.compression = 20
    s.unit_settings.length_unit = "MILLIMETERS"
    return s


def area(name, loc, target, size, power, kelvin_rgb, spread=180):
    d = bpy.data.lights.new(name, "AREA")
    d.shape = "RECTANGLE"
    d.size, d.size_y = size
    d.energy = power
    d.color = kelvin_rgb
    d.spread = math.radians(spread)
    o = bpy.data.objects.new(name, d)
    bpy.context.scene.collection.objects.link(o)
    o.location = loc
    o.rotation_euler = (mathutils.Vector(target) - mathutils.Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    o.visible_camera = False
    return o


def lights(strength=1.0):
    """The room: a large warm soft source above and behind, a dim cool fill."""
    warm, neutral, cool = (1.0, 0.80, 0.58), (1.0, 0.91, 0.79), (0.72, 0.84, 1.0)
    # Low and behind, just under the angle that flat lacquer mirrors to the player:
    # edges and curves catch it, black parts stay black.
    area("key", (-0.45, 1.75, 0.88), (0.0, 0.10, 0.0), (1.7, 0.40), 30 * strength, warm)
    # Shape: raking light from the upper left that draws the shadows of keys and drawbars.
    area("rake", (-1.5, 0.10, 1.45), (0.05, 0.1, 0.0), (0.45, 0.45), 34 * strength, neutral, 120)
    # Fill from the player's right shoulder.
    area("fill", (1.3, -1.6, 1.5), (0.0, -0.1, -0.1), (1.4, 1.0), 13 * strength, cool)
    w = bpy.data.worlds.new("room")
    bpy.context.scene.world = w
    w.use_nodes = True
    bg = w.node_tree.nodes["Background"]
    bg.inputs[0].default_value = (0.020, 0.018, 0.017, 1)
    bg.inputs[1].default_value = 1.0 * strength


def camera(loc, target, lens=50.0, shift=(0.0, 0.0)):
    c = bpy.data.cameras.new("cam")
    c.lens = lens
    c.sensor_width = 36
    c.shift_x, c.shift_y = shift
    c.clip_start = 0.05
    o = bpy.data.objects.new("cam", c)
    bpy.context.scene.collection.objects.link(o)
    o.location = loc
    o.rotation_euler = (mathutils.Vector(target) - mathutils.Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    bpy.context.scene.camera = o
    bpy.context.view_layer.update()
    return o


def project(point, size=MASTER):
    """World position to pixel position (x right, y down) on a plate of `size`."""
    from bpy_extras.object_utils import world_to_camera_view
    s = bpy.context.scene
    v = world_to_camera_view(s, s.camera, mathutils.Vector(point))
    return v.x * size[0], (1.0 - v.y) * size[1], v.z


def render(path, region=None):
    """Render to `path`. `region` is (x0, y0, x1, y1) in master pixels, cropped."""
    s = bpy.context.scene
    r = s.render
    r.use_border = region is not None
    r.use_crop_to_border = region is not None
    if region:
        x0, y0, x1, y1 = region
        # Blender truncates to whole pixels, so aim inside the pixel, not at its edge.
        r.border_min_x, r.border_max_x = (x0 + 0.25) / r.resolution_x, (x1 + 0.25) / r.resolution_x
        r.border_min_y, r.border_max_y = 1 - (y1 - 0.25) / r.resolution_y, 1 - (y0 - 0.25) / r.resolution_y
    r.filepath = path
    bpy.ops.render.render(write_still=True)


# ------------------------------------------------------------------ materials
class Nodes:
    """Small builder so a material reads top to bottom."""

    def __init__(self, name):
        self.mat = bpy.data.materials.new(name)
        self.mat.use_nodes = True
        self.t = self.mat.node_tree
        self.bsdf = next(n for n in self.t.nodes if n.type == "BSDF_PRINCIPLED")

    def n(self, kind, _in=None, **props):
        node = self.t.nodes.new(kind)
        for k, v in props.items():
            setattr(node, k, v)
        for k, v in (_in or {}).items():
            self.put(node.inputs[k], v)
        return node

    def put(self, socket, v):
        if isinstance(v, bpy.types.NodeSocket):
            self.t.links.new(v, socket)
        elif isinstance(v, (tuple, list)) and socket.type == "RGBA" and len(v) == 3:
            socket.default_value = (*v, 1.0)
        else:
            socket.default_value = v

    def set(self, **inputs):
        for k, v in inputs.items():
            self.put(self.bsdf.inputs[k.replace("_", " ").title().replace("Ior", "IOR")], v)
        return self

    def coords(self, scale=(1, 1, 1), space="Object", offset=(0, 0, 0)):
        c = self.n("ShaderNodeTexCoord")
        rnd = self.n("ShaderNodeObjectInfo").outputs["Random"]
        shift = self.n("ShaderNodeVectorMath", {0: (37.0, 11.0, 23.0)}, operation="SCALE")
        self.put(shift.inputs["Scale"], rnd)
        add = self.n("ShaderNodeVectorMath", {0: c.outputs[space], 1: shift.outputs[0]}, operation="ADD")
        return self.n("ShaderNodeMapping", {"Vector": add.outputs[0], "Scale": scale, "Location": offset}).outputs[0]

    def noise(self, vec, scale, detail=4.0, rough=0.55, distort=0.0):
        return self.n("ShaderNodeTexNoise", {"Vector": vec, "Scale": scale, "Detail": detail,
                                             "Roughness": rough, "Distortion": distort}).outputs["Fac"]

    def ramp(self, fac, stops, interpolation="LINEAR"):
        r = self.n("ShaderNodeValToRGB", {"Fac": fac})
        e = r.color_ramp.elements
        r.color_ramp.interpolation = interpolation
        while len(e) < len(stops):
            e.new(0.5)
        for el, (p, c) in zip(e, stops):
            el.position = p
            el.color = (*c, 1.0) if isinstance(c, tuple) else (c, c, c, 1.0)
        return r.outputs["Color"]

    def math(self, op, a, b=0.0, clamp=False):
        return self.n("ShaderNodeMath", {0: a, 1: b}, operation=op, use_clamp=clamp).outputs[0]

    def mix(self, fac, a, b, mode="MIX"):
        m = self.n("ShaderNodeMix", data_type="RGBA", blend_type=mode)
        self.put(m.inputs[0], fac)
        self.put(m.inputs[6], a)
        self.put(m.inputs[7], b)
        return m.outputs[2]

    def bump(self, height, strength=0.2, distance=0.1 * M, normal=None):
        b = self.n("ShaderNodeBump", {"Height": height, "Strength": strength, "Distance": distance})
        if normal is not None:
            self.put(b.inputs["Normal"], normal)
        return b.outputs[0]

    def edges(self, radius=1.5 * M, gain=3.0):
        """0 on flats, rising to 1 where fingers and cleaning cloths wear an edge."""
        b = self.n("ShaderNodeBevel", {"Radius": radius}, samples=6)
        g = self.n("ShaderNodeNewGeometry")
        d = self.n("ShaderNodeVectorMath", {0: b.outputs[0], 1: g.outputs["Normal"]}, operation="DOT_PRODUCT")
        return self.math("MULTIPLY", self.math("SUBTRACT", 1.0, d.outputs["Value"]), gain, True)


def _axis(axis, along, across):
    return {"X": (along, across, across), "Y": (across, along, across), "Z": (across, across, along)}[axis]


def wood(name, axis="X", dark=(0.020, 0.0075, 0.0040), mid=(0.082, 0.030, 0.0135),
         light=(0.178, 0.073, 0.030), gloss=0.16, coat=1.0, wear=0.5, pore=0.75):
    """Lacquered cabinet wood. Defaults are the console's reddish walnut."""
    k = Nodes(name)
    broad = k.noise(k.coords(_axis(axis, 1.1, 9.0)), 1.0, 3.0, 0.5, 0.35)
    grain = k.noise(k.coords(_axis(axis, 2.6, 62.0)), 1.0, 7.0, 0.62, 0.55)
    fibre = k.noise(k.coords(_axis(axis, 26.0, 900.0)), 1.0, 3.0, 0.6)
    fig = k.math("ADD", k.math("MULTIPLY", broad, 0.55), k.math("MULTIPLY", grain, 0.45))
    col = k.ramp(fig, [(0.33, dark), (0.50, mid), (0.68, light)])
    streak = k.ramp(k.noise(k.coords(_axis(axis, 4.0, 210.0)), 1.0, 5.0, 0.7), [(0.34, 0.35), (0.50, 1.0)])
    col = k.mix(0.7, col, streak, "MULTIPLY")
    pores = k.ramp(fibre, [(0.34, 0.18), (0.47, 1.0)])
    col = k.mix(pore, col, pores, "MULTIPLY")
    edge = k.math("MULTIPLY", k.edges(2.2 * M, 2.6),
                  k.ramp(k.noise(k.coords((38, 38, 38)), 1.0, 5.0, 0.65), [(0.42, 0.0), (0.66, 1.0)]))
    col = k.mix(k.math("MULTIPLY", edge, wear), col, k.mix(0.5, light, (0.36, 0.19, 0.09)))
    # Old lacquer: faint orange peel, hazed by hands, never a mirror.
    haze = k.noise(k.coords((7, 7, 7)), 1.0, 6.0, 0.62)
    peel = k.noise(k.coords((260, 260, 260)), 1.0, 2.0)
    normal = k.bump(fibre, 0.10, 0.05 * M)
    k.set(base_color=col, roughness=0.42, normal=normal, specular_ior_level=0.35)
    k.put(k.bsdf.inputs["Coat Weight"], coat)
    k.put(k.bsdf.inputs["Coat Roughness"],
          k.math("ADD", gloss, k.math("MULTIPLY", k.math("SUBTRACT", haze, 0.45), 0.34)))
    k.put(k.bsdf.inputs["Coat Normal"], k.bump(peel, 0.045, 0.05 * M))
    return k.mat


def plastic(name, color, roughness=0.22, grime=0.0, grime_color=(0.20, 0.12, 0.05), sss=0.0,
            scratch=0.5, mottling=0.06, edge_light=0.0, vary=0.0):
    """Moulded phenolic, urea and acrylic parts: keys, tablets, drawbar knobs."""
    k = Nodes(name)
    tone = k.noise(k.coords((22, 22, 22)), 1.0, 4.0)
    col = k.mix(k.math("MULTIPLY", tone, mottling * 2), color, tuple(c * 0.62 for c in color))
    if vary:  # No two keys were moulded or have yellowed quite alike.
        rnd = k.n("ShaderNodeObjectInfo").outputs["Random"]
        col = k.mix(k.math("MULTIPLY", rnd, vary * 2), col, (color[0] * 0.80, color[1] * 0.70, color[2] * 0.52))
    if grime:
        patch = k.ramp(k.noise(k.coords((60, 60, 60)), 1.0, 6.0, 0.7), [(0.48, 0.0), (0.74, 1.0)])
        ao = k.n("ShaderNodeAmbientOcclusion", {"Distance": 5 * M}, samples=6).outputs["AO"]
        creases = k.math("SUBTRACT", 1.0, k.ramp(ao, [(0.35, 0.0), (0.85, 1.0)]))
        col = k.mix(k.math("MULTIPLY", k.math("ADD", patch, creases, True), grime), col, grime_color)
    if edge_light:
        col = k.mix(k.math("MULTIPLY", k.edges(0.8 * M, 3.0), edge_light), col, tuple(min(1, c * 2.2 + 0.03) for c in color))
    # Two directions of fine rubbing, far below the resolution of a label.
    sa = k.noise(k.coords((1400, 46, 300)), 1.0, 2.0)
    sb = k.noise(k.coords((60, 1100, 300)), 1.0, 2.0)
    rub = k.math("MULTIPLY", k.math("ADD", sa, sb), 0.5)
    smear = k.noise(k.coords((48, 30, 40)), 1.0, 5.0, 0.6)
    k.set(base_color=col, normal=k.bump(rub, 0.05 * scratch, 0.02 * M))
    k.put(k.bsdf.inputs["Roughness"],
          k.math("ADD", roughness, k.math("MULTIPLY", k.math("SUBTRACT", smear, 0.5), 0.26 * scratch)))
    if sss:
        k.put(k.bsdf.inputs["Subsurface Weight"], sss)
        k.put(k.bsdf.inputs["Subsurface Radius"], (1.0, 0.62, 0.36))
        k.put(k.bsdf.inputs["Subsurface Scale"], 1.6 * M)
    return k.mat


def enamel(name, color=(0.0125, 0.0130, 0.0135), roughness=0.40, chips=0.5):
    """Satin baked enamel on steel: switch plates, the strip between the manuals."""
    k = Nodes(name)
    tex = k.noise(k.coords((900, 900, 900)), 1.0, 2.0)
    smear = k.noise(k.coords((9, 14, 14)), 1.0, 6.0, 0.62)
    edge = k.math("MULTIPLY", k.edges(0.9 * M, 3.5),
                  k.ramp(k.noise(k.coords((130, 130, 130)), 1.0, 5.0, 0.7), [(0.50, 0.0), (0.60, 1.0)]))
    col = k.mix(k.math("MULTIPLY", edge, chips), color, (0.20, 0.19, 0.17))
    k.set(base_color=col, metallic=k.math("MULTIPLY", edge, chips * 0.8), normal=k.bump(tex, 0.07, 0.02 * M))
    k.put(k.bsdf.inputs["Roughness"],
          k.math("ADD", roughness, k.math("MULTIPLY", k.math("SUBTRACT", smear, 0.5), 0.30)))
    return k.mat


def metal(name, color, roughness=0.28, tarnish=0.4, tarnish_color=None, brushed=None):
    k = Nodes(name)
    t = k.ramp(k.noise(k.coords((55, 55, 55)), 1.0, 7.0, 0.7), [(0.36, 0.0), (0.70, 1.0)])
    tc = tarnish_color or tuple(c * 0.35 for c in color)
    col = k.mix(k.math("MULTIPLY", t, tarnish), color, tc)
    k.set(base_color=col, metallic=1.0)
    k.put(k.bsdf.inputs["Roughness"], k.math("ADD", roughness, k.math("MULTIPLY", t, 0.30 * tarnish)))
    if brushed:
        k.set(normal=k.bump(k.noise(k.coords(_axis(brushed, 12, 2600)), 1.0, 2.0), 0.18, 0.02 * M))
    return k.mat


def paint(name, color, roughness=0.5, worn=0.25):
    """Ink and engraving fill. Worn slightly thin, so letters are not uniform."""
    k = Nodes(name)
    thin = k.ramp(k.noise(k.coords((420, 420, 420), "Generated"), 1.0, 5.0, 0.7), [(0.38, 1.0), (0.66, 0.0)])
    k.set(base_color=k.mix(k.math("MULTIPLY", thin, worn), color, tuple(0.45 * c + 0.01 for c in color)),
          roughness=roughness)
    return k.mat


def paper(name, color=(0.50, 0.42, 0.285)):
    k = Nodes(name)
    fib = k.noise(k.coords((700, 700, 700)), 1.0, 4.0, 0.7)
    age = k.noise(k.coords((24, 24, 24)), 1.0, 5.0, 0.6)
    k.set(base_color=k.mix(k.ramp(age, [(0.4, 0.0), (0.75, 0.55)]), color, (0.42, 0.30, 0.16)),
          roughness=0.86, normal=k.bump(fib, 0.25, 0.04 * M), specular_ior_level=0.2)
    return k.mat


def felt(name, color=(0.16, 0.012, 0.010)):
    k = Nodes(name)
    f = k.noise(k.coords((1500, 1500, 1500)), 1.0, 5.0, 0.8)
    k.set(base_color=k.mix(f, tuple(c * 0.4 for c in color), color), roughness=1.0,
          normal=k.bump(f, 0.9, 0.35 * M), specular_ior_level=0.05)
    k.put(k.bsdf.inputs["Sheen Weight"], 0.5)
    return k.mat


_cache = {}


def mat(name):
    """The shared palette. Ask for a part by what it is, not by colour."""
    if name in _cache and _cache[name].name in bpy.data.materials:
        return _cache[name]
    table = {
        "walnut": lambda: wood("walnut"),
        "walnut_y": lambda: wood("walnut_y", axis="Y"),
        "walnut_z": lambda: wood("walnut_z", axis="Z"),
        "maple": lambda: wood("maple", axis="Y", dark=(0.19, 0.090, 0.034), mid=(0.36, 0.20, 0.085),
                              light=(0.50, 0.31, 0.15), gloss=0.30, coat=0.55, wear=0.0, pore=0.35),
        "ivory": lambda: plastic("ivory", (0.760, 0.675, 0.500), 0.17, grime=0.20, sss=0.18, mottling=0.03, vary=0.10),
        "tablet": lambda: plastic("tablet", (0.775, 0.700, 0.535), 0.21, grime=0.14, sss=0.15, mottling=0.03, vary=0.06),
        "bakelite": lambda: plastic("bakelite", (0.0060, 0.0056, 0.0054), 0.13, scratch=0.9, edge_light=0.10),
        "brown": lambda: plastic("brown", (0.034, 0.0115, 0.0065), 0.19, scratch=0.8, edge_light=0.12),
        "enamel": lambda: enamel("enamel"),
        "brass": lambda: metal("brass", (0.50, 0.325, 0.135), 0.30, 0.7, (0.15, 0.085, 0.032)),
        "nickel": lambda: metal("nickel", (0.58, 0.55, 0.50), 0.22, 0.45),
        "steel": lambda: metal("steel", (0.50, 0.49, 0.47), 0.36, 0.18, brushed="X"),
        "rubber": lambda: plastic("rubber", (0.012, 0.0115, 0.011), 0.62, scratch=0.6),
        "ink": lambda: paint("ink", (0.010, 0.009, 0.008), 0.38),
        "whitefill": lambda: paint("whitefill", (0.62, 0.59, 0.50), 0.5),
        "brassfill": lambda: paint("brassfill", (0.60, 0.44, 0.20), 0.45),
        "paper": lambda: paper("paper"),
        "felt": lambda: felt("felt"),
        "void": lambda: plastic("void", (0.003, 0.003, 0.003), 0.8, scratch=0.0),
    }
    _cache[name] = table[name]()
    return _cache[name]


# ------------------------------------------------------------------- geometry
def add(mesh_or_curve, name, material, parent=None):
    o = bpy.data.objects.new(name, mesh_or_curve)
    bpy.context.scene.collection.objects.link(o)
    if material is not None:
        mesh_or_curve.materials.append(mat(material) if isinstance(material, str) else material)
    if parent is not None:
        o.parent = parent
    return o


def bevel(o, width_mm, segments=3, angle=30):
    b = o.modifiers.new("bevel", "BEVEL")
    b.width = width_mm * M
    b.segments = segments
    b.limit_method = "ANGLE"
    b.angle_limit = math.radians(angle)
    b.harden_normals = False
    for p in o.data.polygons:
        p.use_smooth = True
    w = o.modifiers.new("wn", "WEIGHTED_NORMAL")
    w.keep_sharp = True
    return o


def solid(name, verts_mm, faces, material, bevel_mm=0.0, segments=3, at=(0, 0, 0), parent=None):
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(c * M for c in v) for v in verts_mm], [], faces)
    me.validate()
    me.update()
    o = add(me, name, material, parent)
    o.location = tuple(c * M for c in at)
    if bevel_mm:
        bevel(o, bevel_mm, segments)
    return o


def box(name, size_mm, at_mm, material, bevel_mm=0.0, segments=3, taper=(0.0, 0.0), parent=None):
    """A box standing on `at_mm` (centre of its base). `taper` insets the top in x and y."""
    w, d, h = (c / 2 for c in size_mm)
    tx, ty = taper
    v = [(-w, -d, 0), (w, -d, 0), (w, d, 0), (-w, d, 0),
         (-w + tx, -d + ty, 2 * h), (w - tx, -d + ty, 2 * h), (w - tx, d - ty, 2 * h), (-w + tx, d - ty, 2 * h)]
    f = [(3, 2, 1, 0), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
    return solid(name, v, f, material, bevel_mm, segments, at_mm, parent)


def extrude(name, outline_mm, depth_mm, material, plane="YZ", bevel_mm=0.0, segments=3, at=(0, 0, 0), parent=None):
    """Extrude a closed 2D outline (counter-clockwise). plane is where the outline lies:
    YZ extrudes along X (mouldings, side profiles), XY along Z, XZ along Y."""
    n = len(outline_mm)
    lift = {"YZ": lambda a, b, t: (t, a, b), "XY": lambda a, b, t: (a, b, t), "XZ": lambda a, b, t: (a, t, b)}[plane]
    v = [lift(a, b, 0) for a, b in outline_mm] + [lift(a, b, depth_mm) for a, b in outline_mm]
    f = [tuple(range(n)), tuple(reversed(range(n, 2 * n)))]
    f += [(i, n + i, n + (i + 1) % n, (i + 1) % n) for i in range(n)]
    o = solid(name, v, f, material, 0, 0, at, parent)
    o.data.update()
    import bmesh
    bm = bmesh.new()
    bm.from_mesh(o.data)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(o.data)
    bm.free()
    if bevel_mm:
        bevel(o, bevel_mm, segments)
    return o


def lathe(name, profile_mm, material, at=(0, 0, 0), steps=96, parent=None, smooth=True):
    """Spin a (radius, height) profile about Z."""
    v, f, n = [], [], len(profile_mm)
    for i in range(steps):
        a = 2 * math.pi * i / steps
        v += [(r * math.cos(a), r * math.sin(a), z) for r, z in profile_mm]
    for i in range(steps):
        j = (i + 1) % steps
        f += [(i * n + k, j * n + k, j * n + k + 1, i * n + k + 1) for k in range(n - 1)]
    o = solid(name, v, f, material, 0, 0, at, parent)
    for p in o.data.polygons:
        p.use_smooth = smooth
    es = o.modifiers.new("es", "EDGE_SPLIT")
    es.split_angle = math.radians(40)
    return o


def screw(at_mm, radius=3.2, angle=0.5, material="nickel", parent=None, normal=None):
    """Slotted round-head screw, as used throughout the console."""
    o = lathe("screw", [(0.0, 1.15), (radius * 0.45, 1.05), (radius * 0.8, 0.7), (radius, 0.0)], material, at_mm, 32, parent)
    s = box("slot", (radius * 1.75, radius * 0.24, 1.2), (0, 0, 0.35), "void", parent=o)
    s.rotation_euler[2] = angle
    if normal is not None:
        o.rotation_euler = mathutils.Vector(normal).to_track_quat("Z", "Y").to_euler()
    return o


_fonts = {}


def text(body, at_mm, size_mm, material, font="routed-gothic", align="CENTER", rot=(0, 0, 0),
         parent=None, depth=0.03, spacing=1.0, weight=0.0, line=1.0):
    """Lettering lying on a surface. `size_mm` is the cap height."""
    path = os.path.join(FONT_DIR, font + ".ttf")
    if path not in _fonts or _fonts[path].name not in bpy.data.fonts:
        _fonts[path] = bpy.data.fonts.load(path)
    c = bpy.data.curves.new("text", "FONT")
    c.body = body
    c.font = _fonts[path]
    c.size = size_mm * M / 0.70
    c.align_x, c.align_y = align, "CENTER"
    c.extrude = depth * M
    c.offset = weight * M
    c.space_character = spacing
    c.space_line = line
    c.resolution_u = 6
    o = add(c, "text " + body[:12], material, parent)
    o.location = tuple(v * M for v in at_mm)
    o.rotation_euler = rot
    return o


def fit_text(body, at_mm, width_mm, cap_mm, material, **kw):
    """Lettering as large as `cap_mm`, reduced only if it would overrun `width_mm`."""
    o = text(body, at_mm, cap_mm, material, **kw)
    bpy.context.view_layer.update()
    w = o.dimensions.x / M
    if w > width_mm:
        o.data.size *= width_mm / w
    return o


def group(name, at_mm=(0, 0, 0), parent=None):
    o = bpy.data.objects.new(name, None)
    bpy.context.scene.collection.objects.link(o)
    o.location = tuple(c * M for c in at_mm)
    if parent is not None:
        o.parent = parent
    return o


def tree(o):
    yield o
    for c in o.children:
        yield from tree(c)
