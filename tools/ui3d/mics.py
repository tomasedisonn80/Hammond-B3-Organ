"""Two dynamic microphones on straight stands. Millimetres; the stand is the Z axis
and the microphone points along +Y when its swivel is at zero."""
import math

import bpy

import b3scene as b
from b3scene import M, Nodes, box, group, lathe, screw
from finishes import mat
from rack import _tube


def _mesh():
    """Woven wire over a dark basket."""
    k = Nodes("wiremesh")
    uv = k.n("ShaderNodeTexCoord").outputs["UV"]
    sep = k.n("ShaderNodeSeparateXYZ", {"Vector": uv})
    a = k.math("SINE", k.math("MULTIPLY", sep.outputs["X"], 2 * math.pi * 46))
    c = k.math("SINE", k.math("MULTIPLY", sep.outputs["Y"], 2 * math.pi * 20))
    wires = k.math("MAXIMUM", k.math("ABSOLUTE", a), k.math("ABSOLUTE", c))
    open_ = k.ramp(wires, [(0.55, 1.0), (0.78, 0.0)])
    tarnish = k.noise(k.coords((60, 60, 60)), 1.0, 5.0)
    col = k.mix(tarnish, (0.56, 0.54, 0.50), (0.30, 0.27, 0.23))
    k.set(base_color=k.mix(open_, col, (0.006, 0.006, 0.006)), normal=k.bump(wires, 0.8, 0.5 * M))
    k.put(k.bsdf.inputs["Metallic"], k.math("SUBTRACT", 1.0, open_))
    k.put(k.bsdf.inputs["Roughness"], 0.36)
    return k.mat


def _turned(name, profile, material, parent, steps=96):
    """Lathe about the microphone's own axis (+Y), with UVs for the mesh."""
    o = lathe(name, profile, material, (0, 0, 0), steps, parent)
    o.rotation_euler = (math.radians(-90), 0, 0)
    me = o.data
    uv = me.uv_layers.new(name="UVMap")
    n = len(profile)
    length = [0.0]
    for p, q in zip(profile, profile[1:]):
        length.append(length[-1] + math.dist(p, q))
    for poly in me.polygons:
        ids = [me.loops[i].vertex_index for i in poly.loop_indices]
        ring = [v // n for v in ids]
        wrap = max(ring) - min(ring) > 1
        for li, v in zip(poly.loop_indices, ids):
            r = v // n
            if wrap and r == 0:
                r = steps
            uv.data[li].uv = (r / steps, length[v % n] / length[-1])
    return o


def microphone(side, parent=None):
    """side is -1 for the left stand, 1 for the right."""
    stand = group("stand", parent=parent)
    swivel = group("swivel", (0, 0, 0), stand)
    tilt = group("tilt", (0, 0, 34), swivel)
    tilt.rotation_euler[0] = math.radians(7)
    mesh = bpy.data.materials.get("wiremesh") or _mesh()
    # Head: domed basket with a stiffening band.
    _turned("basket", [(23.5, 44), (25.0, 50), (25.6, 62), (25.0, 74), (22.0, 84), (16.0, 91), (8.0, 94.5), (0, 95.5)], mesh, tilt)
    _turned("band", [(25.2, 58.5), (26.6, 58.8), (26.9, 61), (26.6, 63.2), (25.2, 63.5)], mat("nickel"), tilt)
    _turned("collar", [(22.8, 36), (24.6, 37), (25.0, 40), (24.6, 44), (23.0, 45)], mat("nickel"), tilt)
    # Body: painted die casting, tapering back to the plug.
    _turned("body", [(20.8, 37), (20.6, 30), (19.4, -6), (17.6, -52), (16.2, -78), (15.2, -83), (12.6, -85.5), (10.5, -86)],
            mat("champagne"), tilt)
    for y in (26, 21.5):
        _turned("groove", [(20.72, y + 0.9), (20.1, y), (20.72, y - 0.9)], "void", tilt)
    _turned("plug", [(10.4, -84), (10.4, -112), (9.6, -118), (6.2, -123), (5.4, -136), (0, -136)], "nickel", tilt)
    _turned("boot", [(5.8, -122), (5.0, -150), (3.2, -152), (0, -152)], "rubber", tilt)
    box("latch", (5.0, 9.0, 2.2), (0, -94, 10.0), "steel", 0.7, parent=tilt)
    # Clamp: split ring, knuckle and wing screw.
    _turned("clamp", [(18.6, -24), (22.2, -24), (22.8, -23), (22.8, -7), (22.2, -6), (19.4, -6)], "bakelite", tilt)
    box("lug", (11, 15, 20), (0, -15, -38), "bakelite", 2.0, parent=tilt)
    o = lathe("knuckle", [(0, 9), (6.5, 9), (7.5, 8), (7.5, -8), (6.5, -9), (0, -9)], "nickel", (0, -6, 2), 40, swivel)
    o.rotation_euler = (0, math.radians(90), 0)
    w = box("wing", (3.0, 17, 8), (side * 13, -6, -2), "nickel", 1.3, parent=swivel)
    w.rotation_euler[0] = 0.5
    # Lead out of the plug, looping down and taped along the stand.
    _tube("lead", [(0, -150, 34 - 18), (0, -172, 10), (side * 5, -178, -28), (side * 9, -130, -98), (side * 11, -52, -150),
                   (side * 9, -12, -172)], 3.0, "cord", swivel)
    _tube("lead2", [(side * 9, -12, -172), (side * 8.5, -9, -210), (side * 10, -8, -400), (side * 7, -9, -620), (side * 10, -7, -800),
                    (side * 8, -8, -1000)], 3.0, "cord", stand)
    # Stand: thin inner tube, clutch, heavier outer tube.
    lathe("thread", [(0, 2), (7.5, 2), (8.0, 0), (8.0, -12), (0, -12)], "nickel", (0, 0, 0), 40, stand)
    lathe("inner", [(5.6, -8), (5.6, -300)], "nickel", (0, 0, 0), 48, stand)
    lathe("clutch", [(5.8, -262), (9.0, -264), (12.4, -270), (12.8, -280), (12.8, -318), (11.6, -326), (9.4, -330)], "bakelite", (0, 0, 0), 48, stand)
    for i in range(16):
        a = 2 * math.pi * i / 16
        rib = box("rib", (1.4, 2.0, 34), (12.7 * math.cos(a), 12.7 * math.sin(a), -317), "bakelite", 0.5, 2, parent=stand)
        rib.rotation_euler[2] = a + math.pi / 2
    lathe("outer", [(9.0, -322), (9.0, -1000)], mat("nickel"), (0, 0, 0), 48, stand)
    for z in (-205, -420, -690):
        lathe("tape", [(6.4 if z > -262 else 9.5, z), (14.0, z + 1), (14.2, z + 20), (6.4 if z > -262 else 9.5, z + 21)], mat("gaffer"), (side * 3.5, -3, 0), 20, stand)
    return stand, swivel
