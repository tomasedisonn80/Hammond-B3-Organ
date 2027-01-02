"""Camera, light and export shared by the rotary, preset and setup scenes.

Every picture is drawn in logical pixels of the 1280 x 800 window. The top 56
rows belong to the walnut rail, so a plate covers x 0..1280, y 56..800.
"""
import math
import os

import bpy
from mathutils import Vector

RAIL = 56
WIDTH, HEIGHT = 1280, 800


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    return bpy.context.scene


def area(loc, to, size, power, colour, name="area", camera=False, spread=180.0):
    light = bpy.data.lights.new(name, "AREA")
    light.shape = "RECTANGLE"
    light.size, light.size_y = size
    light.energy = power
    light.color = colour
    light.spread = math.radians(spread)
    obj = bpy.data.objects.new(name, light)
    bpy.context.scene.collection.objects.link(obj)
    obj.location = loc
    obj.rotation_euler = (Vector(to) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    obj.visible_camera = camera
    return obj


WARM = (1.0, 0.84, 0.66)
COOL = (0.72, 0.84, 1.0)


class Camera:
    """Level camera with a shifted lens, so uprights stay upright.

    focal is logical pixels per unit of x/depth; (vx, vy) is where the optical
    axis meets the window, in logical pixels.
    """

    def __init__(self, loc, focal, vx, vy, pitch=0.0):
        self.loc, self.focal, self.vx, self.vy = Vector(loc), focal, vx, vy
        data = bpy.data.cameras.new("camera")
        self.obj = bpy.data.objects.new("camera", data)
        scene = bpy.context.scene
        scene.collection.objects.link(self.obj)
        scene.camera = self.obj
        self.obj.location = loc
        self.obj.rotation_euler = (math.radians(90 - pitch), 0, 0)
        self.pitch = math.radians(pitch)
        data.sensor_fit = "HORIZONTAL"
        data.sensor_width = 36.0
        data.lens = focal / WIDTH * 36.0
        data.clip_start = 0.02
        data.clip_end = 60.0
        self.data = data

    def project(self, p):
        """World point to logical pixels."""
        d = Vector(p) - self.loc
        c, s = math.cos(self.pitch), math.sin(self.pitch)
        depth = d.y * c - d.z * s
        up = d.y * s + d.z * c
        return self.vx + self.focal * d.x / depth, self.vy - self.focal * up / depth

    def frame(self, x0, y0, x1, y1, density=2.0):
        """Aim the render at a window rectangle; density is pixels per logical pixel."""
        scene = bpy.context.scene
        w, h = x1 - x0, y1 - y0
        scene.render.resolution_x = round(w * density)
        scene.render.resolution_y = round(h * density)
        scene.render.resolution_percentage = 100
        self.data.lens = self.focal / w * 36.0
        self.data.shift_x = ((x0 + x1) * 0.5 - self.vx) / w
        self.data.shift_y = -((y0 + y1) * 0.5 - self.vy) / w


def quality(samples, exposure=0.0, bounces=8, look="AgX - Medium High Contrast", threshold=0.01):
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    c = scene.cycles
    c.samples = samples
    c.use_adaptive_sampling = True
    c.adaptive_threshold = threshold
    c.use_denoising = True
    c.denoiser = "OPENIMAGEDENOISE"
    c.max_bounces = bounces
    c.glossy_bounces = min(bounces, 5)
    c.diffuse_bounces = min(bounces, 4)
    c.transmission_bounces = bounces
    c.caustics_reflective = c.caustics_refractive = False
    c.sample_clamp_indirect = 6.0
    c.blur_glossy = 0.5
    scene.render.use_persistent_data = True
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = look
    scene.view_settings.exposure = exposure
    scene.render.image_settings.file_format = "PNG"


def world(colour=(0.5, 0.52, 0.58), strength=0.03):
    scene = bpy.context.scene
    w = bpy.data.worlds.new("world")
    w.use_nodes = True
    bg = w.node_tree.nodes["Background"]
    bg.inputs[0].default_value = (*colour, 1)
    bg.inputs[1].default_value = strength
    scene.world = w


def render(path, alpha=False):
    scene = bpy.context.scene
    scene.render.film_transparent = alpha
    scene.render.image_settings.color_mode = "RGBA" if alpha else "RGB"
    scene.render.filepath = os.path.abspath(path)
    os.makedirs(os.path.dirname(scene.render.filepath), exist_ok=True)
    bpy.ops.render.render(write_still=True)


def font(name="routed-gothic"):
    here = os.path.dirname(os.path.abspath(__file__))
    path = os.path.join(here, "..", "..", "assets", "ui", "fonts", name + ".ttf")
    return bpy.data.fonts.load(path, check_existing=True)
