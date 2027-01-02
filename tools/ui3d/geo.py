"""Small modelling kit for the interface scenes. Metres, Z up."""
import math

import bmesh
import bpy
from mathutils import Matrix, Vector


def link(mesh, name, mat=None, parent=None, smooth_angle=None):
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    if mat is not None:
        obj.data.materials.append(mat)
    if parent is not None:
        obj.parent = parent
    if smooth_angle is not None:
        smooth(obj, smooth_angle)
    return obj


def smooth(obj, angle=40.0):
    limit = math.radians(angle)
    mesh = obj.data
    bm = bmesh.new()
    bm.from_mesh(mesh)
    for face in bm.faces:
        face.smooth = True
    for edge in bm.edges:
        edge.smooth = len(edge.link_faces) == 2 and edge.calc_face_angle(0.0) < limit
    bm.to_mesh(mesh)
    bm.free()


def empty(name, loc=(0, 0, 0), rot=(0, 0, 0), parent=None):
    obj = bpy.data.objects.new(name, None)
    bpy.context.scene.collection.objects.link(obj)
    obj.location = loc
    obj.rotation_euler = rot
    obj.parent = parent
    return obj


def bevel(obj, width, segments=3, angle=35.0):
    mod = obj.modifiers.new("bevel", "BEVEL")
    mod.width = width
    mod.segments = segments
    mod.limit_method = "ANGLE"
    mod.angle_limit = math.radians(angle)
    mod.harden_normals = False
    return obj


def box(name, size, loc, mat=None, parent=None, edge=0.0008, rot=(0, 0, 0)):
    """Box centred on loc with worn (rounded) edges."""
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=size, verts=bm.verts)
    mesh = bpy.data.meshes.new(name)
    if edge > 0:
        bmesh.ops.bevel(bm, geom=list(bm.edges), offset=min(edge, min(size) * 0.45),
                        segments=3, profile=0.5, affect="EDGES")
    bm.to_mesh(mesh)
    bm.free()
    obj = link(mesh, name, mat, parent, 30.0)
    obj.location = loc
    obj.rotation_euler = rot
    return obj


def span(name, lo, hi, mat=None, parent=None, edge=0.0008):
    """Box between two corners."""
    size = tuple(abs(b - a) for a, b in zip(lo, hi))
    centre = tuple((a + b) * 0.5 for a, b in zip(lo, hi))
    return box(name, size, centre, mat, parent, edge)


def lathe(name, profile, mat=None, parent=None, loc=(0, 0, 0), rot=(0, 0, 0), segments=64,
          angle=35.0, sweep=360.0):
    """Revolve (radius, z) points about Z."""
    full = abs(sweep - 360.0) < 1e-6
    steps = segments if full else segments + 1
    verts, faces = [], []
    n = len(profile)
    for s in range(steps):
        a = math.radians(sweep) * s / segments
        for r, z in profile:
            verts.append((r * math.cos(a), r * math.sin(a), z))
    for s in range(segments):
        t = (s + 1) % steps
        for i in range(n - 1):
            quad = [s * n + i, t * n + i, t * n + i + 1, s * n + i + 1]
            faces.append(quad)
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(verts, [], faces)
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-6)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()
    obj = link(mesh, name, mat, parent, angle)
    obj.location = loc
    obj.rotation_euler = rot
    return obj


def cylinder(name, radius, height, loc, mat=None, parent=None, edge=0.0006, rot=(0, 0, 0),
             segments=64):
    """Solid cylinder standing on loc."""
    e = min(edge, radius * 0.4, height * 0.4)
    q = e * 0.3
    return lathe(name, [(0, 0), (radius - e, 0), (radius - q, q), (radius, e),
                        (radius, height - e), (radius - q, height - q), (radius - e, height),
                        (0, height)], mat, parent, loc, rot, segments)


def sweep(name, path, radii, mat=None, parent=None, segments=48, angle=50.0, wall=0.0):
    """Round section along a path; wall > 0 makes an open-ended shell."""
    pts = [Vector(p) for p in path]
    tangents = []
    for i in range(len(pts)):
        a = pts[max(i - 1, 0)]
        b = pts[min(i + 1, len(pts) - 1)]
        tangents.append((b - a).normalized())
    normal = tangents[0].orthogonal().normalized()
    frames = []
    for i, t in enumerate(tangents):
        if i:
            normal = (normal - t * normal.dot(t)).normalized()
        frames.append((normal.copy(), t.cross(normal).normalized()))

    def rings(offset):
        out = []
        for p, r, (u, v) in zip(pts, radii, frames):
            out.append([p + (u * math.cos(2 * math.pi * s / segments) +
                             v * math.sin(2 * math.pi * s / segments)) * max(r - offset, 1e-5)
                        for s in range(segments)])
        return out

    verts, faces = [], []

    def skin(ring_list, flip):
        base = len(verts)
        for ring in ring_list:
            verts.extend(tuple(p) for p in ring)
        for i in range(len(ring_list) - 1):
            for s in range(segments):
                t = (s + 1) % segments
                quad = [base + i * segments + s, base + i * segments + t,
                        base + (i + 1) * segments + t, base + (i + 1) * segments + s]
                faces.append(quad[::-1] if flip else quad)
        return base

    outer = skin(rings(0.0), False)
    last = (len(pts) - 1) * segments
    if wall > 0:
        inner = skin(rings(wall), True)
        for end, flip in ((0, True), (last, False)):
            for s in range(segments):
                t = (s + 1) % segments
                quad = [outer + end + s, outer + end + t, inner + end + t, inner + end + s]
                faces.append(quad[::-1] if flip else quad)
    else:
        faces.append([outer + s for s in range(segments)][::-1])
        faces.append([outer + last + s for s in range(segments)])
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(verts, [], faces)
    mesh.validate()
    return link(mesh, name, mat, parent, angle)


def wire(name, points, radius, mat=None, parent=None, resolution=12):
    """Soft cable through the points."""
    curve = bpy.data.curves.new(name, "CURVE")
    curve.dimensions = "3D"
    curve.bevel_depth = radius
    curve.bevel_resolution = 4
    curve.resolution_u = resolution
    spline = curve.splines.new("BEZIER")
    spline.bezier_points.add(len(points) - 1)
    for bp, p in zip(spline.bezier_points, points):
        bp.co = p
        bp.handle_left_type = bp.handle_right_type = "AUTO"
    obj = bpy.data.objects.new(name, curve)
    bpy.context.scene.collection.objects.link(obj)
    if mat is not None:
        curve.materials.append(mat)
    obj.parent = parent
    return obj


def plate(name, outline, thickness, mat=None, parent=None, holes=(), edge=0.0, segments=48):
    """Flat plate in XY from z=0 to z=thickness. Holes are (x, y, r) or point lists."""
    curve = bpy.data.curves.new(name, "CURVE")
    curve.dimensions = "2D"
    curve.fill_mode = "BOTH"
    curve.extrude = max(thickness * 0.5 - edge, 1e-6)
    curve.bevel_depth = edge
    curve.bevel_resolution = 2 if edge > 0 else 0
    curve.offset = -edge

    def add(points):
        spline = curve.splines.new("POLY")
        spline.points.add(len(points) - 1)
        for sp, (x, y) in zip(spline.points, points):
            sp.co = (x, y, 0, 1)
        spline.use_cyclic_u = True

    add(outline)
    for hole in holes:
        if len(hole) == 3 and not isinstance(hole[0], (tuple, list)):
            x, y, r = hole
            add([(x + r * math.cos(2 * math.pi * s / segments),
                  y + r * math.sin(2 * math.pi * s / segments)) for s in range(segments)])
        else:
            add(hole)
    temp = bpy.data.objects.new(name, curve)
    bpy.context.scene.collection.objects.link(temp)
    dg = bpy.context.evaluated_depsgraph_get()
    mesh = bpy.data.meshes.new_from_object(temp.evaluated_get(dg))
    bpy.data.objects.remove(temp)
    bpy.data.curves.remove(curve)
    mesh.transform(Matrix.Translation((0, 0, thickness * 0.5)))
    mesh.materials.clear()
    return link(mesh, name, mat, parent, 35.0)


def rounded(w, h, r, segments=8, cx=0.0, cy=0.0):
    """Rounded-rectangle outline."""
    pts = []
    for sx, sy, start in ((1, 1, 0), (-1, 1, 90), (-1, -1, 180), (1, -1, 270)):
        for i in range(segments + 1):
            a = math.radians(start + 90 * i / segments)
            pts.append((cx + sx * (w / 2 - r) + r * math.cos(a),
                        cy + sy * (h / 2 - r) + r * math.sin(a)))
    return pts


def text(name, body, size, loc, rot=(0, 0, 0), mat=None, parent=None, font=None,
         align="CENTER", depth=0.0, spacing=1.0):
    curve = bpy.data.curves.new(name, "FONT")
    curve.body = body
    curve.size = size
    curve.align_x = align
    curve.align_y = "CENTER"
    curve.extrude = depth
    curve.space_character = spacing
    if font is not None:
        curve.font = font
    obj = bpy.data.objects.new(name, curve)
    bpy.context.scene.collection.objects.link(obj)
    if mat is not None:
        curve.materials.append(mat)
    obj.location = loc
    obj.rotation_euler = rot
    obj.parent = parent
    return obj


def screw(name, loc, mat, parent=None, radius=0.004, rot=(0, 0, 0), slot=0.0):
    """Slotted round-head screw standing on loc."""
    head = lathe(name, [(0, 0), (radius, 0), (radius, radius * 0.12), (radius * 0.86, radius * 0.38),
                        (radius * 0.5, radius * 0.55), (0, radius * 0.6)], mat, parent, loc, rot, 32)
    cutter = box(name + ".slot", (radius * 2.4, radius * 0.24, radius * 0.5),
                 (0, 0, radius * 0.62), None, head, 0.0, (0, 0, slot))
    cutter.hide_render = True
    cutter.hide_viewport = True
    mod = head.modifiers.new("slot", "BOOLEAN")
    mod.operation = "DIFFERENCE"
    mod.object = cutter
    mod.solver = "EXACT"
    return head
