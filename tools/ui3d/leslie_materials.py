"""Materials for the Leslie, rack and room. Everything carries some age."""
import bpy

import b3scene as shared


class Graph:
    """Terse node building."""

    def __init__(self, name):
        self.mat = bpy.data.materials.new(name)
        self.mat.use_nodes = True
        self.tree = self.mat.node_tree
        self.tree.nodes.clear()
        self.out = self.add("ShaderNodeOutputMaterial")
        self.bsdf = self.add("ShaderNodeBsdfPrincipled")
        self.wire(self.bsdf, "BSDF", self.out, "Surface")

    def add(self, kind, **props):
        node = self.tree.nodes.new(kind)
        for key, value in props.items():
            if key.startswith("_"):
                setattr(node, key[1:], value)
            else:
                node.inputs[key.replace("__", " ")].default_value = value
        return node

    def wire(self, a, out, b, inp):
        self.tree.links.new(a.outputs[out], b.inputs[inp])

    def set(self, **values):
        for key, value in values.items():
            self.bsdf.inputs[key.replace("__", " ")].default_value = value
        return self

    def coords(self, scale=(1, 1, 1), space="Object", jitter=True):
        tc = self.add("ShaderNodeTexCoord")
        mp = self.add("ShaderNodeMapping")
        mp.inputs["Scale"].default_value = scale
        self.wire(tc, space, mp, "Vector")
        if jitter:
            # Each part gets its own piece of the pattern.
            info = self.add("ShaderNodeObjectInfo")
            shift = self.add("ShaderNodeVectorMath", _operation="SCALE")
            shift.inputs[0].default_value = (37.0, 19.0, 53.0)
            self.wire(info, "Random", shift, "Scale")
            self.wire(shift, "Vector", mp, "Location")
        return mp

    def noise(self, vec, scale, detail=6.0, rough=0.55, distort=0.0):
        n = self.add("ShaderNodeTexNoise", Scale=scale, Detail=detail, Roughness=rough, Distortion=distort)
        self.wire(vec, "Vector", n, "Vector")
        return n

    def ramp(self, src, stops, out="Fac"):
        r = self.add("ShaderNodeValToRGB")
        cr = r.color_ramp
        while len(cr.elements) < len(stops):
            cr.elements.new(0.5)
        for el, (pos, col) in zip(cr.elements, stops):
            el.position = pos
            el.color = (*col, 1.0) if len(col) == 3 else col
        self.wire(src, out, r, "Fac")
        return r

    def grey(self, src, a, b, lo, hi, out="Fac"):
        """Map src from a..b to lo..hi."""
        m = self.add("ShaderNodeMapRange")
        for key, value in (("From Min", a), ("From Max", b), ("To Min", lo), ("To Max", hi)):
            m.inputs[key].default_value = value
        self.wire(src, out, m, "Value")
        return m

    def mix(self, fac, a, b, blend="MIX", fac_out="Result"):
        m = self.add("ShaderNodeMix", _data_type="RGBA", _blend_type=blend)
        if isinstance(fac, (int, float)):
            m.inputs[0].default_value = fac
        else:
            self.tree.links.new(fac.outputs[fac_out], m.inputs[0])
        for sock, value in ((6, a), (7, b)):
            if isinstance(value, tuple) and not isinstance(value[0], bpy.types.Node):
                m.inputs[sock].default_value = (*value, 1.0)
            else:
                node, name = value
                self.tree.links.new(node.outputs[name], m.inputs[sock])
        return m

    def colour(self, node, out="Result"):
        idx = 2 if node.bl_idname == "ShaderNodeMix" else out
        self.tree.links.new(node.outputs[idx], self.bsdf.inputs["Base Color"])

    def bump(self, src, out, strength, distance=0.001, chain=None):
        b = self.add("ShaderNodeBump", Strength=strength, Distance=distance)
        self.wire(src, out, b, "Height")
        if chain is not None:
            self.wire(chain, "Normal", b, "Normal")
        self.wire(b, "Normal", self.bsdf, "Normal")
        return b

    def edges(self, radius=0.0012):
        """1 on worn outer edges, 0 on flats."""
        bev = self.add("ShaderNodeBevel", Radius=radius)
        bev.samples = 4
        geo = self.add("ShaderNodeNewGeometry")
        dot = self.add("ShaderNodeVectorMath", _operation="DOT_PRODUCT")
        self.wire(bev, "Normal", dot, 0)
        self.wire(geo, "Normal", dot, 1)
        return self.grey(dot, 0.995, 0.90, 0.0, 1.0, "Value")


def wood(name, dark, mid, light, grain="Z", rough=(0.28, 0.46), coat=0.35, scale=1.0, wear=0.25):
    g = Graph(name)
    long, across = 1.3 * scale, 26.0 * scale
    s = {"X": (long, across, across), "Y": (across, long, across), "Z": (across, across, long)}[grain]
    vec = g.coords(s)
    warp = g.noise(vec, 0.55, 3.0, 0.5)
    rings = g.noise(vec, 1.0, 9.0, 0.62, 1.4)
    fine = {"X": (6, 420, 420), "Y": (420, 6, 420), "Z": (420, 420, 6)}[grain]
    pore_vec = g.coords(tuple(v * scale for v in fine))
    pores = g.noise(pore_vec, 1.0, 2.0, 0.5)
    base = g.ramp(rings, [(0.30, dark), (0.46, mid), (0.60, light), (0.74, mid)])
    patch = g.mix(g.grey(warp, 0.35, 0.68, 0.0, 0.55), (base, "Color"), dark, "MULTIPLY")
    streak = g.grey(pores, 0.56, 0.70, 0.0, 0.62)
    col = g.tree.nodes.new("ShaderNodeMix")
    col.data_type = "RGBA"
    g.tree.links.new(streak.outputs["Result"], col.inputs[0])
    g.tree.links.new(patch.outputs[2], col.inputs[6])
    col.inputs[7].default_value = (*(c * 0.35 for c in dark), 1)
    # Edges rubbed through the lacquer to paler, drier wood.
    e = g.edges()
    smudge = g.noise(g.coords((9, 9, 9)), 1.0, 5.0, 0.6)
    em = g.add("ShaderNodeMath", _operation="MULTIPLY")
    g.wire(e, "Result", em, 0)
    g.wire(g.grey(smudge, 0.42, 0.62, 0.0, wear * 2.2), "Result", em, 1)
    worn = g.tree.nodes.new("ShaderNodeMix")
    worn.data_type = "RGBA"
    g.tree.links.new(em.outputs[0], worn.inputs[0])
    g.tree.links.new(col.outputs[2], worn.inputs[6])
    worn.inputs[7].default_value = (*(min(c * 1.9, 1.0) for c in light), 1)
    g.colour(worn)
    r = g.grey(smudge, 0.35, 0.70, *rough)
    g.wire(r, "Result", g.bsdf, "Roughness")
    g.set(Coat__Weight=coat, Coat__Roughness=0.16, IOR=1.5)
    g.bump(pores, "Fac", 0.16, 0.0004)
    return g.mat


def painted(name, colour, rough=(0.35, 0.6), wear=0.5, under=(0.10, 0.065, 0.04), orange=0.05, metal_under=0.0):
    """Brushed or sprayed paint, chipped to what is underneath at the edges."""
    g = Graph(name)
    smudge = g.noise(g.coords((14, 14, 14)), 1.0, 7.0, 0.62)
    peel = g.noise(g.coords((700, 700, 700)), 1.0, 2.0, 0.5)
    e = g.edges(0.0014)
    chips = g.noise(g.coords((160, 160, 160)), 1.0, 4.0, 0.7)
    m1 = g.add("ShaderNodeMath", _operation="MULTIPLY")
    g.wire(e, "Result", m1, 0)
    g.wire(g.grey(chips, 0.50, 0.58, 0.0, wear), "Result", m1, 1)
    tone = g.mix(g.grey(smudge, 0.35, 0.7, 0.0, 1.0), tuple(c * 0.82 for c in colour),
                 tuple(min(c * 1.18 + 0.004, 1) for c in colour))
    col = g.tree.nodes.new("ShaderNodeMix")
    col.data_type = "RGBA"
    g.tree.links.new(m1.outputs[0], col.inputs[0])
    g.tree.links.new(tone.outputs[2], col.inputs[6])
    col.inputs[7].default_value = (*under, 1)
    g.colour(col)
    g.wire(g.grey(smudge, 0.35, 0.68, *rough), "Result", g.bsdf, "Roughness")
    if metal_under > 0:
        g.wire(m1, "Value", g.bsdf, "Metallic")
    g.bump(peel, "Fac", orange, 0.0003)
    return g.mat


def metal(name, colour, rough=(0.22, 0.42), brushed=None, tarnish=0.25, bump=0.03):
    g = Graph(name)
    smudge = g.noise(g.coords((22, 22, 22)), 1.0, 7.0, 0.65)
    if brushed:
        vec = g.coords({"X": (8, 900, 900), "Y": (900, 8, 900), "Z": (900, 900, 8)}[brushed])
    else:
        vec = g.coords((500, 500, 500))
    lines = g.noise(vec, 1.0, 3.0, 0.6)
    col = g.mix(g.grey(smudge, 0.42, 0.75, 0.0, tarnish), colour, tuple(c * 0.42 for c in colour))
    g.colour(col)
    g.wire(g.grey(smudge, 0.32, 0.70, *rough), "Result", g.bsdf, "Roughness")
    g.set(Metallic=1.0)
    if brushed:
        g.set(Anisotropic=0.55)
    g.bump(lines, "Fac", bump, 0.0002)
    return g.mat


def plastic(name, colour, rough=(0.16, 0.34), coat=0.25, dust=0.18):
    """Phenolic mouldings: deep gloss gone hazy, dust lying on upward faces."""
    g = Graph(name)
    smudge = g.noise(g.coords((18, 18, 18)), 1.0, 7.0, 0.65)
    ge = g.add("ShaderNodeNewGeometry")
    sep = g.add("ShaderNodeSeparateXYZ")
    g.wire(ge, "Normal", sep, "Vector")
    up = g.grey(sep, 0.25, 1.0, 0.0, 1.0, "Z")
    m1 = g.add("ShaderNodeMath", _operation="MULTIPLY")
    g.wire(up, "Result", m1, 0)
    g.wire(g.grey(smudge, 0.38, 0.72, 0.15, 1.0), "Result", m1, 1)
    m2 = g.add("ShaderNodeMath", _operation="MULTIPLY")
    g.wire(m1, "Value", m2, 0)
    m2.inputs[1].default_value = dust
    col = g.mix(m2, colour, (0.34, 0.30, 0.25), fac_out="Value")
    g.colour(col)
    r = g.grey(smudge, 0.32, 0.70, *rough)
    add = g.add("ShaderNodeMath", _operation="ADD")
    g.wire(r, "Result", add, 0)
    g.wire(m2, "Value", add, 1)
    g.wire(add, "Value", g.bsdf, "Roughness")
    g.set(Coat__Weight=coat, Coat__Roughness=0.12)
    return g.mat


def flat(name, colour, rough=0.6, metallic=0.0, **extra):
    g = Graph(name)
    g.set(Base__Color=(*colour, 1.0), Roughness=rough, Metallic=metallic, **extra)
    return g.mat


def cloth(name, colour, scale=900.0):
    """Woven covering over board."""
    g = Graph(name)
    vec = g.coords((scale, scale, scale), jitter=False)
    weave = g.noise(vec, 1.0, 2.0, 0.5)
    smudge = g.noise(g.coords((10, 10, 10)), 1.0, 7.0, 0.65)
    dusty = g.mix(g.grey(smudge, 0.35, 0.72, 0.0, 0.5), colour, tuple(c * 2.2 + 0.014 for c in colour))
    g.colour(dusty)
    g.wire(g.grey(smudge, 0.3, 0.7, 0.62, 0.86), "Result", g.bsdf, "Roughness")
    g.set(Sheen__Weight=0.15)
    g.bump(weave, "Fac", 0.35, 0.0004)
    return g.mat


def glass(name, tint=(1, 1, 1)):
    g = Graph(name)
    g.set(Base__Color=(*tint, 1), Roughness=0.02, Transmission__Weight=1.0, IOR=1.47)
    return g.mat


def aged_paper(name, dark, light):
    g = Graph(name)
    stain = g.noise(g.coords((18, 18, 18)), 1.0, 8.0, 0.65, 0.4)
    g.colour(g.mix(g.grey(stain, 0.34, 0.66, 0.0, 1.0), dark, light))
    g.set(Roughness=0.85)
    g.bump(g.noise(g.coords((420, 420, 420)), 1.0, 3.0, 0.6), "Fac", 0.12, 0.0003)
    return g.mat


def leslie_set():
    m = {
        "walnut_v": shared.mat("walnut_y"),
        "walnut_h": shared.mat("walnut"),
        "inside_v": wood("inside.v", (0.120, 0.064, 0.036), (0.195, 0.108, 0.062), (0.262, 0.155, 0.092), "X",
                         (0.55, 0.78), 0.0, 2.6, 0.1),
        "shelf": wood("shelf", (0.19, 0.135, 0.085), (0.30, 0.225, 0.145), (0.38, 0.30, 0.20), "X",
                      (0.6, 0.85), 0.0, 1.3, 0.1),
        "pale_wood": wood("pale", (0.36, 0.25, 0.14), (0.50, 0.37, 0.22), (0.60, 0.46, 0.29), "Z",
                          (0.55, 0.8), 0.0, 1.6, 0.1),
        "dowel": wood("dowel", (0.30, 0.16, 0.07), (0.44, 0.25, 0.12), (0.55, 0.33, 0.17), "X", (0.5, 0.7), 0.0, 3.0),
        "black_paint": painted("black.paint", (0.012, 0.012, 0.0125), (0.34, 0.58), 0.8, (0.24, 0.15, 0.08)),
        "cast_black": painted("cast.black", (0.010, 0.0105, 0.011), (0.26, 0.46), 0.5, (0.30, 0.30, 0.29), 0.14),
        "drum_cloth": wood("drum.cloth", (0.0045, 0.0042, 0.0040), (0.0105, 0.0098, 0.0092), (0.021, 0.0185, 0.0160), "Z",
                           (0.52, 0.74), 0.0, 2.2, 0.5),
        "drum_scoop": wood("drum.scoop", (0.016, 0.0135, 0.0115), (0.032, 0.0275, 0.0235), (0.055, 0.047, 0.040), "Y",
                           (0.60, 0.85), 0.0, 1.8, 0.5),
        "drum_board": painted("drum.board", (0.034, 0.030, 0.026), (0.5, 0.8), 1.6, (0.30, 0.20, 0.115), 0.1),
        "bakelite": plastic("bakelite", (0.0085, 0.0080, 0.0080)),
        "bakelite_worn": plastic("bakelite.worn", (0.016, 0.014, 0.013), (0.3, 0.5), 0.1),
        "bakelite_brown": plastic("bakelite.brown", (0.060, 0.022, 0.011)),
        "zinc": metal("zinc", (0.62, 0.61, 0.58), (0.26, 0.5)),
        "steel": metal("steel", (0.58, 0.58, 0.57), (0.20, 0.40), None, 0.3),
        "steel_dark": metal("steel.dark", (0.20, 0.20, 0.205), (0.35, 0.6), None, 0.4),
        "brass": metal("brass", (0.72, 0.50, 0.20), (0.22, 0.45), None, 0.5),
        "copper": metal("copper", (0.72, 0.29, 0.13), (0.28, 0.45), None, 0.5, 0.2),
        "cast_grey": painted("cast.grey", (0.25, 0.255, 0.25), (0.35, 0.55), 0.6, (0.5, 0.5, 0.48), 0.2),
        "chassis": metal("chassis", (0.60, 0.60, 0.585), (0.30, 0.52), "Y", 0.35, 0.06),
        "lamination": metal("lamination", (0.30, 0.29, 0.28), (0.4, 0.65), None, 0.7),
        "transformer": painted("transformer", (0.060, 0.085, 0.100), (0.28, 0.5), 0.6, (0.4, 0.4, 0.38), 0.05),
        "coil_tape": flat("coil.tape", (0.36, 0.27, 0.13), 0.55),
        "cap_wax": flat("cap.wax", (0.44, 0.30, 0.12), 0.38),
        "cone": cloth("cone", (0.050, 0.024, 0.017), 420),
        "belt": flat("belt", (0.022, 0.020, 0.018), 0.75),
        "rubber": flat("rubber", (0.018, 0.017, 0.016), 0.8),
        "glass": glass("valve.glass", (0.97, 0.98, 0.98)),
        "getter": metal("getter", (0.50, 0.50, 0.50), (0.06, 0.16), None, 0.5, 0.0),
        "plate_grey": flat("plate.grey", (0.075, 0.075, 0.078), 0.6, 0.3),
        "mica": flat("mica", (0.55, 0.50, 0.42), 0.4),
        "tube_metal": metal("tube.metal", (0.52, 0.51, 0.49), (0.2, 0.4)),
        "tube_shield": metal("tube.shield", (0.66, 0.66, 0.65), (0.25, 0.45), "Z"),
        "label_black": flat("label.black", (0.012, 0.012, 0.012), 0.5),
        "ink_white": flat("ink.white", (0.70, 0.68, 0.60), 0.6),
        "paper_brown": aged_paper("paper.brown", (0.090, 0.058, 0.028), (0.190, 0.134, 0.072)),
        "ink_faded": flat("ink.faded", (0.012, 0.009, 0.007), 0.8),
        "paper_old": flat("paper.old", (0.62, 0.53, 0.37), 0.8),
        "wire_cloth": cloth("wire.cloth", (0.46, 0.40, 0.29), 1500),
        "wire_green": cloth("wire.green", (0.030, 0.090, 0.040), 1500),
        "wire_red": cloth("wire.red", (0.24, 0.022, 0.016), 1500),
        "wire_black": cloth("wire.black", (0.014, 0.013, 0.012), 1500),
    }
    h = Graph("heater")
    h.set(Base__Color=(0.05, 0.02, 0.01, 1), Emission__Color=(1.0, 0.20, 0.035, 1), Emission__Strength=9.0)
    m["heater"] = h.mat
    return m
