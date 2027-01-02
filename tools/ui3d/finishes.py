"""Panel finishes for the outboard rack, on top of the shared palette in b3scene."""
import b3scene as b
from b3scene import M, Nodes

_made = {}


def _hammertone(name, color, metallic=0.55):
    """Hammer finish: silicone-cratered paint with aluminium flake floating in it."""
    k = Nodes(name)
    co = k.coords((1, 1, 1))
    warp = k.n("ShaderNodeVectorMath", {0: k.n("ShaderNodeTexNoise", {"Vector": co, "Scale": 210.0, "Detail": 1.0}).outputs["Color"],
                                        1: (0.0036, 0.0036, 0.0036)}, operation="MULTIPLY").outputs[0]
    vec = k.n("ShaderNodeVectorMath", {0: co, 1: warp}, operation="ADD").outputs[0]
    cell = k.n("ShaderNodeTexVoronoi", {"Vector": vec, "Scale": 300.0, "Smoothness": 0.35}, feature="SMOOTH_F1").outputs["Distance"]
    pool = k.ramp(cell, [(0.05, 1.0), (0.34, 0.72), (0.58, 0.0)], "EASE")
    flake = k.noise(k.coords((2600, 2600, 2600)), 1.0, 2.0)
    col = k.mix(pool, tuple(c * 0.76 for c in color), tuple(min(1.0, c * 1.08) for c in color))
    col = k.mix(k.math("MULTIPLY", flake, 0.30), col, tuple(min(1.0, c * 1.7) for c in color))
    grime = k.noise(k.coords((9, 9, 9)), 1.0, 6.0, 0.65)
    col = k.mix(k.ramp(grime, [(0.45, 0.0), (0.85, 0.35)]), col, tuple(c * 0.45 for c in color))
    edge = k.math("MULTIPLY", k.edges(1.0 * M, 3.5), k.ramp(k.noise(k.coords((150, 150, 150)), 1.0, 5.0, 0.7), [(0.47, 0.0), (0.58, 1.0)]))
    col = k.mix(k.math("MULTIPLY", edge, 0.8), col, (0.42, 0.41, 0.38))
    k.set(base_color=col, metallic=metallic, normal=k.bump(pool, 0.16, 0.30 * M))
    k.put(k.bsdf.inputs["Roughness"], k.math("ADD", 0.36, k.math("MULTIPLY", grime, 0.12)))
    k.put(k.bsdf.inputs["Coat Weight"], 0.5)
    k.put(k.bsdf.inputs["Coat Roughness"], 0.14)
    k.put(k.bsdf.inputs["Coat Normal"], k.bump(pool, 0.20, 0.30 * M))
    return k.mat


def _leathercloth(name, color, metallic=0.0):
    """Embossed leathercloth glued over the sheet, rubbed shiny on its grain."""
    k = Nodes(name)
    co = k.coords((1, 1, 1))
    warp = k.n("ShaderNodeVectorMath", {0: k.n("ShaderNodeTexNoise", {"Vector": co, "Scale": 150.0, "Detail": 3.0}).outputs["Color"],
                                        1: (0.0042, 0.0042, 0.0042)}, operation="MULTIPLY").outputs[0]
    vec = k.n("ShaderNodeVectorMath", {0: co, 1: warp}, operation="ADD").outputs[0]
    cell = k.n("ShaderNodeTexVoronoi", {"Vector": vec, "Scale": 330.0}, feature="DISTANCE_TO_EDGE").outputs["Distance"]
    dome = k.ramp(cell, [(0.0, 0.0), (0.10, 0.55), (0.42, 1.0)], "EASE")
    col = k.mix(dome, tuple(c * 0.74 for c in color), tuple(min(1.0, c * 1.10) for c in color))
    grime = k.noise(k.coords((9, 9, 9)), 1.0, 6.0, 0.65)
    col = k.mix(k.ramp(grime, [(0.45, 0.0), (0.85, 0.35)]), col, tuple(c * 0.45 for c in color))
    edge = k.math("MULTIPLY", k.edges(1.0 * M, 3.5), k.ramp(k.noise(k.coords((150, 150, 150)), 1.0, 5.0, 0.7), [(0.47, 0.0), (0.58, 1.0)]))
    col = k.mix(k.math("MULTIPLY", edge, 0.8), col, (0.42, 0.41, 0.38))
    k.set(base_color=col, metallic=metallic, normal=k.bump(dome, 0.42, 0.30 * M))
    k.put(k.bsdf.inputs["Roughness"], k.math("ADD", 0.34, k.math("MULTIPLY", grime, 0.12)))
    k.put(k.bsdf.inputs["Coat Weight"], 0.30)
    k.put(k.bsdf.inputs["Coat Roughness"], 0.20)
    return k.mat


def _wrinkle(name, color, rough=0.46):
    """Baked wrinkle enamel, the black crackle of broadcast gear."""
    k = Nodes(name)
    n1 = k.n("ShaderNodeTexNoise", {"Vector": k.coords((1, 1, 1)), "Scale": 820.0, "Detail": 3.0, "Distortion": 2.2}).outputs["Fac"]
    ridge = k.math("ABSOLUTE", k.math("SUBTRACT", n1, 0.5))
    ridge = k.ramp(ridge, [(0.0, 1.0), (0.13, 0.0)])
    grime = k.noise(k.coords((11, 11, 11)), 1.0, 6.0, 0.65)
    edge = k.math("MULTIPLY", k.edges(1.0 * M, 3.5), k.ramp(k.noise(k.coords((170, 170, 170)), 1.0, 5.0, 0.7), [(0.47, 0.0), (0.57, 1.0)]))
    col = k.mix(k.math("MULTIPLY", ridge, 0.5), tuple(c * 0.6 for c in color), tuple(c * 1.7 + 0.003 for c in color))
    col = k.mix(k.ramp(grime, [(0.48, 0.0), (0.85, 0.35)]), col, (0.055, 0.048, 0.040))
    col = k.mix(k.math("MULTIPLY", edge, 0.85), col, (0.40, 0.39, 0.36))
    k.set(base_color=col, normal=k.bump(ridge, 0.85, 0.16 * M), metallic=k.math("MULTIPLY", edge, 0.7))
    k.put(k.bsdf.inputs["Roughness"], k.math("ADD", rough, k.math("MULTIPLY", k.math("SUBTRACT", grime, 0.5), 0.3)))
    return k.mat


def _brushed(name, color=(0.44, 0.43, 0.41), rough=0.44):
    """Clear-anodised sheet, brushed along its length and handled for years."""
    k = Nodes(name)
    lines = k.noise(k.coords((5, 2100, 2100)), 1.0, 3.0, 0.6)
    broad = k.noise(k.coords((2.5, 190, 190)), 1.0, 4.0, 0.65)
    hands = k.noise(k.coords((21, 21, 21)), 1.0, 7.0, 0.70)
    spots = k.ramp(k.noise(k.coords((240, 240, 240)), 1.0, 3.0, 0.6), [(0.70, 0.0), (0.76, 1.0)])
    col = k.mix(k.math("MULTIPLY", broad, 0.5), color, tuple(c * 0.70 for c in color))
    col = k.mix(k.math("MULTIPLY", spots, 0.5), col, tuple(c * 0.30 for c in color))
    k.set(base_color=col, metallic=0.72, normal=k.bump(lines, 0.22, 0.02 * M))
    k.put(k.bsdf.inputs["Roughness"], k.math("ADD", rough, k.math("MULTIPLY", k.math("SUBTRACT", hands, 0.5), 0.16)))
    k.put(k.bsdf.inputs["Anisotropic"], 0.4)
    return k.mat


def _enamel(name, color, rough=0.34):
    """Smooth stoved enamel with polish swirls and chipped edges."""
    k = Nodes(name)
    peel = k.noise(k.coords((330, 330, 330)), 1.0, 2.0)
    hands = k.noise(k.coords((13, 13, 13)), 1.0, 7.0, 0.66)
    edge = k.math("MULTIPLY", k.edges(1.2 * M, 3.5), k.ramp(k.noise(k.coords((140, 140, 140)), 1.0, 5.0, 0.7), [(0.46, 0.0), (0.56, 1.0)]))
    col = k.mix(k.ramp(hands, [(0.42, 0.0), (0.85, 0.5)]), color, tuple(c * 0.55 for c in color))
    col = k.mix(k.math("MULTIPLY", edge, 0.9), col, (0.30, 0.29, 0.27))
    k.set(base_color=col, normal=k.bump(peel, 0.05, 0.05 * M), metallic=k.math("MULTIPLY", edge, 0.6))
    k.put(k.bsdf.inputs["Roughness"], k.math("ADD", rough, k.math("MULTIPLY", k.math("SUBTRACT", hands, 0.5), 0.34)))
    return k.mat


def _glow(name, color, strength):
    k = Nodes(name)
    k.set(base_color=color)
    k.put(k.bsdf.inputs["Emission Color"], color)
    k.put(k.bsdf.inputs["Emission Strength"], strength)
    return k.mat


def _glass(name, rough=0.02, tint=(1, 1, 1)):
    k = Nodes(name)
    k.set(base_color=tint, roughness=rough, ior=1.49)
    k.put(k.bsdf.inputs["Transmission Weight"], 1.0)
    return k.mat


TABLE = {
    "hammer_green": lambda: _hammertone("hammer.green", (0.150, 0.172, 0.150)),
    "leather": lambda: _leathercloth("leather", (0.108, 0.054, 0.034)),
    "wrinkle": lambda: _wrinkle("wrinkle", (0.0115, 0.0115, 0.0118)),
    "brushed": lambda: _brushed("brushed"),
    "spun": lambda: b.metal("spun", (0.60, 0.59, 0.57), 0.24, 0.2),
    "slate": lambda: _enamel("slate", (0.062, 0.080, 0.096)),
    "rackblack": lambda: _enamel("rackblack", (0.010, 0.010, 0.0105), 0.5),
    "card": lambda: b.paper("card", (0.72, 0.62, 0.42)),
    "red": lambda: b.paint("red", (0.42, 0.028, 0.018), 0.55, 0.1),
    "glass": lambda: _glass("glass"),
    "jewel": lambda: _glow("jewel", (0.95, 0.10, 0.02), 2.4),
    "cord": lambda: b.plastic("cord", (0.017, 0.016, 0.0155), 0.55, scratch=0.4),
    "gaffer": lambda: b.felt("gaffer", (0.020, 0.020, 0.021)),
    "mesh": lambda: b.metal("mesh", (0.46, 0.45, 0.43), 0.34, 0.5),
    "champagne": lambda: b.metal("champagne", (0.50, 0.45, 0.37), 0.34, 0.25),
}


def mat(name):
    if not isinstance(name, str):
        return name
    if name not in TABLE:
        return b.mat(name)
    if name in _made and _made[name].name in bpy_materials():
        return _made[name]
    _made[name] = TABLE[name]()
    return _made[name]


def bpy_materials():
    import bpy
    return bpy.data.materials
