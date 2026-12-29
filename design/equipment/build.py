"""Studio's equipment: geometry, materials, light and renders.

Everything here is original. No product was measured, traced or copied. The
image maps are Poly Haven's (CC0); see assets/ATTRIBUTION.md.

  blender -b -P design/equipment/build.py -- <materials dir> <out dir> [names...]

Units are centimetres. Every shot is orthographic, so one knob render fits
every knob position on a panel: the app draws knobs, pointers, needles and
lamps over the bodies rendered here, at positions written to layout.json.
"""
import json
import math
import pathlib
import sys

import bmesh
import bpy
from mathutils import Vector

ARGS = sys.argv[sys.argv.index("--") + 1:]
MATERIALS, OUT = pathlib.Path(ARGS[0]), pathlib.Path(ARGS[1])
ONLY = set(ARGS[2:])
FONTS = pathlib.Path(__file__).resolve().parents[2] / "plugin/ui/assets/fonts"
OUT.mkdir(parents=True, exist_ok=True)
LAYOUT = OUT / "layout.json"

IVORY = (0.80, 0.72, 0.58)
AMBER = (1.0, 0.27, 0.012)


# ------------------------------------------------------------------ scene

def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.render.engine = "CYCLES"
    prefs = bpy.context.preferences.addons["cycles"].preferences
    prefs.compute_device_type = "METAL"
    prefs.get_devices()
    for d in prefs.devices:
        d.use = d.type == "METAL"
    s.cycles.device = "GPU"
    s.cycles.samples = 160
    s.cycles.use_denoising = True
    s.cycles.denoiser = "OPENIMAGEDENOISE"
    s.cycles.max_bounces = 8
    s.render.film_transparent = True
    s.view_settings.view_transform = "AgX"
    s.view_settings.look = "AgX - Medium High Contrast"
    s.render.image_settings.file_format = "PNG"
    s.render.image_settings.color_mode = "RGBA"
    s.render.image_settings.compression = 90
    return s


def world(strength=0.5, rotation=0.0, hdri="studio_small_09_4k.hdr"):
    w = bpy.data.worlds.new("studio")
    bpy.context.scene.world = w
    w.use_nodes = True
    n, l = w.node_tree.nodes, w.node_tree.links
    env = n.new("ShaderNodeTexEnvironment")
    env.image = bpy.data.images.load(str(MATERIALS / hdri))
    m, c = n.new("ShaderNodeMapping"), n.new("ShaderNodeTexCoord")
    m.inputs["Rotation"].default_value[2] = rotation
    l.new(c.outputs["Generated"], m.inputs["Vector"])
    l.new(m.outputs["Vector"], env.inputs["Vector"])
    hsv = n.new("ShaderNodeHueSaturation")
    hsv.inputs["Saturation"].default_value = 0.35
    l.new(env.outputs["Color"], hsv.inputs["Color"])
    l.new(hsv.outputs["Color"], n["Background"].inputs["Color"])
    n["Background"].inputs["Strength"].default_value = strength


def area(name, loc, target, size, power, colour=(1, 0.95, 0.88)):
    d = bpy.data.lights.new(name, "AREA")
    d.shape, d.size, d.size_y = "RECTANGLE", size[0], size[1]
    d.energy, d.color = power, colour
    o = bpy.data.objects.new(name, d)
    o.location = loc
    o.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    bpy.context.collection.objects.link(o)
    return o


def camera(target, tilt_deg, width, height, px):
    """Orthographic, `tilt_deg` away from straight on, framing width x height cm."""
    cam = bpy.data.cameras.new("cam")
    cam.type = "ORTHO"
    o = bpy.data.objects.new("cam", cam)
    bpy.context.collection.objects.link(o)
    s = bpy.context.scene
    s.camera = o
    s.render.resolution_x, s.render.resolution_y = round(width * px), round(height * px)
    s.render.resolution_percentage = 100
    cam.ortho_scale = max(width, height)
    t = math.radians(tilt_deg)
    o.location = Vector(target) + Vector((0, -math.sin(t), math.cos(t))) * 200
    o.rotation_euler = (t, 0, 0)
    cam.clip_end = 600
    bpy.context.view_layer.update()
    return o


def project(cam, point, width, height):
    """A world point as a fraction of the frame, origin top left."""
    v = cam.matrix_world.inverted() @ Vector(point)
    return [round(0.5 + v.x / width, 5), round(0.5 - v.y / height, 5)]


def shoot(name):
    bpy.context.scene.render.filepath = str(OUT / f"{name}.png")
    bpy.ops.render.render(write_still=True)
    print("rendered", name)


def note(name, data):
    layout = json.loads(LAYOUT.read_text()) if LAYOUT.exists() else {}
    layout[name] = data
    LAYOUT.write_text(json.dumps(layout, indent=1, sort_keys=True))


# -------------------------------------------------------------- materials

class Mat:
    def __init__(self, name):
        self.m = bpy.data.materials.new(name)
        self.m.use_nodes = True
        self.n, self.l = self.m.node_tree.nodes, self.m.node_tree.links
        self.b = self.n["Principled BSDF"]

    def set(self, **kw):
        for k, v in kw.items():
            sock = self.b.inputs[k.replace("_", " ")]
            sock.default_value = (*v, 1) if isinstance(v, tuple) and len(v) == 3 else v
        return self

    def coords(self, scale=(1, 1, 1)):
        c, m = self.n.new("ShaderNodeTexCoord"), self.n.new("ShaderNodeMapping")
        m.inputs["Scale"].default_value = scale
        self.l.new(c.outputs["Object"], m.inputs["Vector"])
        return m.outputs["Vector"]

    def noise(self, scale, stretch=(1, 1, 1), detail=4.0, rough=0.6):
        t = self.n.new("ShaderNodeTexNoise")
        t.inputs["Scale"].default_value = scale
        t.inputs["Detail"].default_value = detail
        t.inputs["Roughness"].default_value = rough
        self.l.new(self.coords(stretch), t.inputs["Vector"])
        return t.outputs["Fac"]

    def image(self, file, size_cm, colour=False):
        t = self.n.new("ShaderNodeTexImage")
        t.image = bpy.data.images.load(str(MATERIALS / file), check_existing=True)
        t.image.colorspace_settings.name = "sRGB" if colour else "Non-Color"
        t.projection, t.projection_blend = "BOX", 0.2
        self.l.new(self.coords((1 / size_cm,) * 3), t.inputs["Vector"])
        return t.outputs["Color"]

    def bump(self, height, strength, distance=0.02, chain=None):
        b = self.n.new("ShaderNodeBump")
        b.inputs["Strength"].default_value = strength
        b.inputs["Distance"].default_value = distance
        self.l.new(height, b.inputs["Height"])
        if chain is not None:
            self.l.new(chain, b.inputs["Normal"])
        self.l.new(b.outputs["Normal"], self.b.inputs["Normal"])
        return b.outputs["Normal"]

    def ramp(self, fac, lo, hi, socket):
        r = self.n.new("ShaderNodeMapRange")
        r.inputs["To Min"].default_value, r.inputs["To Max"].default_value = lo, hi
        r.inputs["From Min"].default_value, r.inputs["From Max"].default_value = 0.3, 0.7
        self.l.new(fac, r.inputs["Value"])
        self.l.new(r.outputs["Result"], self.b.inputs[socket])

    def edge_wear(self, bare, radius=0.06, amount=0.55):
        """Paint thinned to bare metal along the edges, broken up by noise."""
        bev = self.n.new("ShaderNodeBevel")
        bev.inputs["Radius"].default_value = radius
        geo = self.n.new("ShaderNodeNewGeometry")
        dot = self.n.new("ShaderNodeVectorMath")
        dot.operation = "DOT_PRODUCT"
        self.l.new(bev.outputs["Normal"], dot.inputs[0])
        self.l.new(geo.outputs["Normal"], dot.inputs[1])
        inv = self.n.new("ShaderNodeMath")
        inv.operation, inv.inputs[0].default_value = "SUBTRACT", 1.0
        self.l.new(dot.outputs["Value"], inv.inputs[1])
        mul = self.n.new("ShaderNodeMath")
        mul.operation, mul.use_clamp = "MULTIPLY", True
        self.l.new(inv.outputs[0], mul.inputs[0])
        noise = self.n.new("ShaderNodeMapRange")
        noise.inputs["From Min"].default_value, noise.inputs["From Max"].default_value = 0.5, 0.75
        noise.inputs["To Max"].default_value = 9.0 * amount
        self.l.new(self.noise(2.2, detail=8), noise.inputs["Value"])
        self.l.new(noise.outputs["Result"], mul.inputs[1])
        metal = self.n.new("ShaderNodeBsdfPrincipled")
        metal.inputs["Base Color"].default_value = (*bare, 1)
        metal.inputs["Metallic"].default_value, metal.inputs["Roughness"].default_value = 1.0, 0.35
        mix = self.n.new("ShaderNodeMixShader")
        out = self.n["Material Output"]
        self.l.new(mul.outputs[0], mix.inputs[0])
        self.l.new(self.b.outputs[0], mix.inputs[1])
        self.l.new(metal.outputs[0], mix.inputs[2])
        self.l.new(mix.outputs[0], out.inputs["Surface"])
        return self


def enamel(name, colour, rough=0.34):
    """Baked enamel over a cast body: faint orange peel, thin at the edges."""
    m = Mat(name).set(Base_Color=colour, Roughness=rough, Coat_Weight=0.35, Coat_Roughness=0.12)
    m.bump(m.noise(26, detail=2), 0.06, 0.01, m.bump(m.noise(220, detail=2), 0.05, 0.004))
    m.ramp(m.noise(0.9), rough - 0.06, rough + 0.10, "Roughness")
    return m.edge_wear((0.62, 0.60, 0.57), radius=0.09, amount=0.8).m


def hammered(name, colour, rough=0.30):
    """Hammertone: enamel that pooled into shallow cells as it dried."""
    m = Mat(name).set(Base_Color=colour, Metallic=0.55, Roughness=rough, Coat_Weight=0.5, Coat_Roughness=0.08)
    v = m.n.new("ShaderNodeTexVoronoi")
    v.feature, v.inputs["Scale"].default_value = "SMOOTH_F1", 3.4
    m.l.new(m.coords(), v.inputs["Vector"])
    m.bump(v.outputs["Distance"], 0.35, 0.05)
    return m.edge_wear((0.62, 0.60, 0.57), radius=0.09, amount=0.6).m


def cast(name, colour=(0.40, 0.385, 0.36), rough=0.40):
    """Bead-blasted, anodised aluminium."""
    m = Mat(name).set(Base_Color=colour, Metallic=1.0, Roughness=rough)
    m.bump(m.noise(140, detail=3), 0.16, 0.006)
    m.ramp(m.noise(1.1), rough - 0.05, rough + 0.06, "Roughness")
    return m.edge_wear((0.70, 0.68, 0.65), amount=0.25).m


def brushed(name, colour=(0.46, 0.44, 0.41), rough=0.30, axis=0):
    stretch = [6.0, 6.0, 6.0]
    stretch[axis] = 0.05
    m = Mat(name).set(Base_Color=colour, Metallic=1.0, Roughness=rough, Anisotropic=0.7)
    line = m.n.new("ShaderNodeCombineXYZ")
    line.inputs[axis].default_value = 1.0
    m.l.new(line.outputs[0], m.b.inputs["Tangent"])
    fine = m.noise(9, tuple(stretch), detail=10, rough=0.8)
    m.bump(fine, 0.10, 0.006)
    m.ramp(fine, rough - 0.09, rough + 0.12, "Roughness")
    return m.m


def turned(name, colour=(0.52, 0.50, 0.47), rough=0.22):
    """Lathe-turned face: concentric grooves around the object's own axis."""
    m = Mat(name).set(Base_Color=colour, Metallic=1.0, Roughness=rough)
    w = m.n.new("ShaderNodeTexWave")
    w.wave_type, w.rings_direction = "RINGS", "Z"
    w.inputs["Scale"].default_value, w.inputs["Distortion"].default_value = 26.0, 0.15
    m.l.new(m.coords(), w.inputs["Vector"])
    m.bump(w.outputs["Fac"], 0.10, 0.003)
    return m.m


def tolex(name, colour, size=9.0):
    """Coated cloth covering: the grain of a real leather scan, dyed dark."""
    m = Mat(name).set(Base_Color=colour, Roughness=0.52, Specular_IOR_Level=0.45)
    m.bump(m.image("leather_white_rough.jpg", size), 0.55, 0.035)
    m.ramp(m.noise(0.6), 0.44, 0.60, "Roughness")
    return m.m


def cloth(name, tint, size=5.0, gain=1.6):
    m = Mat(name).set(Roughness=0.92, Sheen_Weight=0.25)
    mix = m.n.new("ShaderNodeMix")
    mix.data_type, mix.blend_type = "RGBA", "MULTIPLY"
    mix.inputs[0].default_value = 1.0
    weave = m.image("hessian_230_diff.jpg", size, colour=True)
    m.l.new(weave, mix.inputs[6])
    mix.inputs[7].default_value = (*[c * gain for c in tint], 1)
    m.l.new(mix.outputs[2], m.b.inputs["Base Color"])
    m.bump(weave, 0.8, 0.05)
    return m.m


def plain(name, colour, rough=0.5, metallic=0.0, **kw):
    return Mat(name).set(Base_Color=colour, Roughness=rough, Metallic=metallic, **kw).m


def rubber(name="rubber"):
    m = Mat(name).set(Base_Color=(0.018, 0.017, 0.016), Roughness=0.72)
    m.bump(m.noise(60, detail=5), 0.18, 0.012)
    return m.m


def glow(name, colour, strength):
    # Above about 1.2 the tone curve bleaches amber to peach.
    return Mat(name).set(Base_Color=colour, Emission_Color=colour, Emission_Strength=strength).m


def wood(name="walnut"):
    m = Mat(name).set(Roughness=0.42, Coat_Weight=0.25, Coat_Roughness=0.2)
    m.l.new(m.image("black_walnut_veneer_01_diff.jpg", 24, colour=True), m.b.inputs["Base Color"])
    m.bump(m.image("black_walnut_veneer_01_rough.jpg", 24), 0.12, 0.01)
    return m.m


# --------------------------------------------------------------- geometry

def link(name, bm, mat, loc=(0, 0, 0), bevel=0.0, segments=4, smooth=35, angle=40):
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new(name, me)
    o.location = loc
    bpy.context.collection.objects.link(o)
    if mat is not None:
        me.materials.append(mat)
    if bevel > 0:
        b = o.modifiers.new("bevel", "BEVEL")
        b.width, b.segments, b.limit_method = bevel, segments, "ANGLE"
        b.angle_limit, b.harden_normals = math.radians(angle), False
    for p in me.polygons:
        p.use_smooth = True
    es = o.modifiers.new("split", "EDGE_SPLIT")
    es.split_angle = math.radians(smooth)
    return o


def rounded_outline(w, d, r, steps=14):
    pts = []
    for cx, cy, a0 in ((w / 2 - r, d / 2 - r, 0), (-w / 2 + r, d / 2 - r, 90),
                       (-w / 2 + r, -d / 2 + r, 180), (w / 2 - r, -d / 2 + r, 270)):
        for i in range(steps + 1):
            a = math.radians(a0 + 90 * i / steps)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def slab(name, w, d, h, r, mat, loc=(0, 0, 0), taper=0.0, bevel=0.15, top=None):
    """Rounded-plan block sitting on z=0. `top(x, y)` lifts the upper face."""
    bm = bmesh.new()
    low = [bm.verts.new((x, y, 0)) for x, y in rounded_outline(w, d, r)]
    high = []
    for x, y in rounded_outline(w - 2 * taper, d - 2 * taper, max(0.05, r - taper)):
        high.append(bm.verts.new((x, y, h + (top(x, y) if top else 0))))
    n = len(low)
    bm.faces.new(reversed(low))
    bm.faces.new(high)
    for i in range(n):
        bm.faces.new((low[i], low[(i + 1) % n], high[(i + 1) % n], high[i]))
    return link(name, bm, mat, loc, bevel, 5)


def lathe(name, profile, mat, loc=(0, 0, 0), steps=128, smooth=30):
    """Spin (radius, z) points around z."""
    bm = bmesh.new()
    rings = []
    for r, z in profile:
        if r <= 1e-6:
            rings.append([bm.verts.new((0, 0, z))])
        else:
            rings.append([bm.verts.new((r * math.cos(2 * math.pi * i / steps), r * math.sin(2 * math.pi * i / steps), z))
                          for i in range(steps)])
    for a, b in zip(rings, rings[1:]):
        for i in range(steps):
            j = (i + 1) % steps
            if len(a) == 1:
                bm.faces.new((a[0], b[i], b[j]))
            elif len(b) == 1:
                bm.faces.new((a[i], a[j], b[0]))
            else:
                bm.faces.new((a[i], a[j], b[j], b[i]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return link(name, bm, mat, loc, 0, smooth=smooth)


def knurl(name, r, z0, z1, teeth, depth, mat, loc=(0, 0, 0)):
    """A straight-knurled ring."""
    bm = bmesh.new()
    n = teeth * 4
    def ring(z, scale=1.0):
        out = []
        for i in range(n):
            k = 1 - depth * (0.5 - 0.5 * math.cos(2 * math.pi * i / 4 + math.pi / 4))
            a = 2 * math.pi * i / n
            out.append(bm.verts.new((r * k * scale * math.cos(a), r * k * scale * math.sin(a), z)))
        return out
    c = 0.05
    rows = [ring(z0, 0.97), ring(z0 + c), ring(z1 - c), ring(z1, 0.95)]
    for a, b in zip(rows, rows[1:]):
        for i in range(n):
            j = (i + 1) % n
            bm.faces.new((a[i], a[j], b[j], b[i]))
    bm.faces.new(rows[-1])
    return link(name, bm, mat, loc, 0, smooth=22)


def text(body, size, mat, loc, face="Archivo-Expanded.ttf", spacing=1.12, align="CENTER", rot=(0, 0, 0)):
    c = bpy.data.curves.new("text", "FONT")
    c.body, c.size, c.font = body, size, bpy.data.fonts.load(str(FONTS / face), check_existing=True)
    c.align_x, c.align_y, c.space_character = align, "CENTER", spacing
    c.extrude = 0.004
    o = bpy.data.objects.new("text", c)
    o.location, o.rotation_euler = loc, rot
    o.data.materials.append(mat)
    bpy.context.collection.objects.link(o)
    return o


def screw(loc, mat, slot):
    lathe("screw", [(0, 0.10), (0.20, 0.10), (0.27, 0.05), (0.28, 0)], mat, loc, 48)
    for a in (0.5, 0.5 + math.pi / 2):  # cross recess
        o = slab("recess", 0.30, 0.055, 0.012, 0.02, slot, (loc[0], loc[1], loc[2] + 0.094), bevel=0)
        o.rotation_euler[2] = a


# ------------------------------------------------------------------ knobs

def pedal_knob(at, dark, face, scale=1.0):
    """Black fluted skirt, turned titanium cap. The app draws the pointer."""
    x, y, z = at
    s = scale
    lathe("skirt", [(0.98 * s, 0), (0.98 * s, 0.14 * s), (0.90 * s, 0.24 * s), (0.80 * s, 0.30 * s)], dark, at)
    knurl("grip", 0.82 * s, z * 0 + 0.24 * s, 1.25 * s, 30, 0.07, dark, at)
    lathe("cap", [(0.66 * s, 1.20 * s), (0.66 * s, 1.28 * s), (0.63 * s, 1.31 * s), (0, 1.31 * s)], face, at)


def master_knob(at, side, face, scale=1.0):
    """The console knob: one piece of knurled titanium with a dished face."""
    s = scale
    lathe("collar", [(1.52 * s, 0), (1.52 * s, 0.10 * s), (1.46 * s, 0.16 * s), (1.2 * s, 0.16 * s)], side, at)
    knurl("grip", 1.36 * s, 0.16 * s, 1.50 * s, 64, 0.035, side, at)
    lathe("rim", [(1.29 * s, 1.44 * s), (1.27 * s, 1.56 * s), (1.20 * s, 1.60 * s), (1.12 * s, 1.58 * s)], side, at)
    lathe("dish", [(1.12 * s, 1.58 * s), (0.9 * s, 1.535 * s), (0.5 * s, 1.51 * s), (0, 1.50 * s)], face, at)


# ----------------------------------------------------------------- pedals

PEDAL_TILT = 24
PX = 64  # render pixels per centimetre for pedals
GRAPHITE = (0.030, 0.029, 0.028)
PEDALS = {
    # id: (title, width cm, (finish, colour), labels); a * marks a switch
    "boost": ("BOOST", 8.0, ("enamel", (0.60, 0.51, 0.38)), ["GAIN", "TIGHT", "BRIGHT"]),
    "overdrive": ("OVERDRIVE", 8.0, ("enamel", (0.56, 0.215, 0.026)), ["DRIVE", "TONE", "LEVEL"]),
    "distortion": ("DISTORTION", 8.0, ("enamel", (0.27, 0.030, 0.018)), ["DRIVE", "TONE", "LEVEL"]),
    "fuzz": ("FUZZ", 12.4, ("hammer", (0.36, 0.34, 0.31)), ["FUZZ", "TONE", "BIAS", "LEVEL"]),
    "bassdrive": ("BASS DRIVE", 12.4, ("hammer", (0.115, 0.095, 0.050)), ["DRIVE", "TONE", "CROSSOVER", "BLEND", "LEVEL"]),
    "compressor": ("COMPRESSOR", 12.4, ("cast", (0.40, 0.385, 0.36)), ["THRESHOLD", "RATIO", "ATTACK", "RELEASE", "MAKEUP"]),
    "limiter": ("LIMITER", 8.0, ("cast", (0.165, 0.158, 0.148)), ["GAIN", "CEILING", "RELEASE"]),
    "wah": ("WAH", 8.0, ("cast", (0.055, 0.053, 0.050)), ["PEDAL", "RESONANCE", "AUTO"]),
    "phaser": ("PHASER", 12.4, ("enamel", (0.115, 0.050, 0.078)), ["RATE", "DEPTH", "FEEDBACK", "CENTRE"]),
    "vibe": ("VIBE", 12.4, ("enamel", (0.070, 0.060, 0.120)), ["RATE", "DEPTH", "COLOUR", "VIBRATO*"]),
    "chorus": ("CHORUS", 8.0, ("enamel", (0.018, 0.105, 0.130)), ["RATE", "DEPTH", "WIDTH"]),
    "flanger": ("FLANGER", 12.4, ("enamel", (0.055, 0.125, 0.075)), ["RATE", "DEPTH", "MANUAL", "FEEDBACK"]),
    "tremolo": ("TREMOLO", 12.4, ("enamel", (0.33, 0.39, 0.30)), ["RATE", "DEPTH", "SHAPE", "HARMONIC*"]),
    "rotary": ("ROTARY", 12.4, ("wood", (0.2, 0.1, 0.05)), ["SPEED*", "DRIVE", "BALANCE", "DISTANCE"]),
    "octaver": ("OCTAVER", 8.0, ("enamel", (0.26, 0.075, 0.040)), ["SUB 1", "SUB 2", "UP"]),
    "delay": ("DELAY", 12.4, ("enamel", (0.050, 0.070, 0.105)), ["TIME", "FEEDBACK", "TONE", "PING-PONG*"]),
    "tapeecho": ("TAPE ECHO", 12.4, ("hammer", (0.40, 0.42, 0.33)), ["TIME", "REPEATS", "WEAR", "TONE"]),
    "reverb": ("REVERB", 12.4, ("enamel", (0.022, 0.021, 0.021)), ["DECAY", "SIZE", "DAMPING", "PRE-DELAY", "LOW CUT"]),
    "spring": ("SPRING", 8.0, ("enamel", (0.42, 0.32, 0.18)), ["DWELL", "DECAY", "TONE"]),
    "shimmer": ("SHIMMER", 12.4, ("enamel", (0.40, 0.46, 0.50)), ["DECAY", "SHIMMER", "INTERVAL", "DAMPING"]),
    "capture": ("CAPTURE", 8.0, ("cast", (0.105, 0.100, 0.094)), ["INPUT", "MIX", "OUTPUT"]),
}


def knob_places(n, w):
    if n == 3:
        return [(-w / 4.1, 4.0), (w / 4.1, 4.0), (0, 1.15)]
    if n == 4:
        return [(-w * 0.345 + i * w * 0.23, 3.1) for i in range(4)]
    return [(-w * 0.33, 4.0), (0, 4.0), (w * 0.33, 4.0), (-w * 0.165, 1.1), (w * 0.165, 1.1)]


def pedal(kind):
    title, w, (style, colour), labels = PEDALS[kind]
    reset()
    world(0.42, math.radians(200))
    depth, h = 13.0, 3.6
    body = {"enamel": enamel, "cast": cast, "hammer": hammered}.get(style, lambda n, c: wood(n))("body", colour)
    steel = turned("steel", (0.58, 0.56, 0.53), 0.18)
    dark = plain("dark", (0.010, 0.010, 0.010), 0.55)
    light_body = max(colour) > 0.32 or style == "wood"
    ink = plain("ink", (0.020, 0.018, 0.016) if light_body else IVORY, 0.55)

    # The house form: a tall control deck that steps down, along the logo's
    # slanted slot, to a lower tread. Both plates share one silhouette.
    slab("base", w, depth, h - 0.55, 1.05, body, taper=0.12, bevel=0.22)
    split = -1.35
    bm = bmesh.new()
    outline = [p for p in rounded_outline(w - 0.24, depth - 0.24, 0.95)]
    skew = 0.7
    def edge(x):
        return split + skew * (x / (w / 2)) * 0.55
    deck = [p for p in outline if p[1] > edge(p[0])]
    left, right = -(w - 0.24) / 2, (w - 0.24) / 2
    # Order the clipped outline: right edge up, round the top, left edge down.
    deck = [(right, edge(right))] + [p for p in deck] + [(left, edge(left))]
    seen, ring = set(), []
    for p in deck:
        key = (round(p[0], 3), round(p[1], 3))
        if key not in seen:
            seen.add(key)
            ring.append(p)
    ring.sort(key=lambda p: math.atan2(p[1] - 2.2, p[0]))
    lo = [bm.verts.new((x, y, h - 0.6)) for x, y in ring]
    hi = [bm.verts.new((x, y, h)) for x, y in ring]
    bm.faces.new(hi)
    bm.faces.new(list(reversed(lo)))
    for i in range(len(ring)):
        j = (i + 1) % len(ring)
        bm.faces.new((lo[i], lo[j], hi[j], hi[i]))
    link("deck", bm, body, bevel=0.16, segments=5, angle=50)

    places = knob_places(len(labels), w)
    for (x, y), label in zip(places, labels):
        switch, label = label.endswith("*"), label.rstrip("*")
        if not switch:
            lathe("well", [(1.18, 0.012), (1.12, 0.018), (0, 0.018)], dark, (x, y, h))
        text(label, 0.40 if len(label) < 8 else 0.345, ink, (x, y - 1.62, h + 0.006))

    tread = h - 0.55
    fx, fy = 0, -4.35
    if kind == "wah":
        pad = rubber()
        slab("treadle", w - 1.3, 4.0, 0.35, 0.5, pad, (0, fy + 0.25, tread), bevel=0.1)
        for i in range(9):
            slab("rib", w - 2.0, 0.17, 0.16, 0.08, pad, (0, fy - 1.35 + i * 0.4, tread + 0.33), bevel=0.05)
        title_y, lamp = -2.38 + 0.0, (w / 2 - 1.0, 5.55)
    else:
        lathe("nut", [(1.02, 0), (1.02, 0.18), (0.96, 0.25), (0.70, 0.25)], steel, (fx, fy, tread), 6, 20)
        lathe("washer", [(1.28, 0), (1.28, 0.05), (1.22, 0.08), (0.9, 0.08)], steel, (fx, fy, tread))
        lathe("stomp", [(0.62, 0.2), (0.62, 0.95), (0.58, 1.06), (0.46, 1.12), (0.2, 1.145), (0, 1.15)], steel, (fx, fy, tread))
        title_y, lamp = -2.62, (0 if len(labels) != 3 else 0, 5.55)
    if kind != "wah":
        text(title, 0.62 if w > 10 or len(title) < 10 else 0.54, ink, (0, title_y, tread + 0.006), spacing=1.2)
    else:
        text(title, 0.62, ink, (0, -6.0 + 0.12, tread + 0.006), spacing=1.2)

    # Lamp: a faceted jewel in a turned bezel, dark in this render.
    lx, ly = lamp if len(labels) != 5 else (w / 2 - 1.05, 5.5)
    if len(labels) == 4:
        lx, ly = 0, 5.45
    lathe("bezel", [(0.36, 0), (0.36, 0.13), (0.31, 0.18), (0.25, 0.16), (0.25, 0.05)], steel, (lx, ly, h))
    lathe("jewel", [(0.25, 0.10), (0.19, 0.24), (0.08, 0.29), (0, 0.29)],
          plain("jewel", (0.17, 0.045, 0.008), 0.12, Coat_Weight=1.0), (lx, ly, h), 10, 10)

    for sx in (-1, 1):
        for sy in (-1, 1):
            if kind == "wah" and sy < 0:
                continue
            screw((sx * (w / 2 - 0.62), sy * (depth / 2 - 0.62), h if sy > 0 else tread), steel, dark)
    for sx in (-1, 1):  # jacks
        j = lathe("jack", [(0.72, 0), (0.72, 0.5), (0.62, 0.58), (0.36, 0.58), (0.36, 0.1)], steel, (sx * (w / 2 - 0.12), 2.4, 1.7), 48)
        j.rotation_euler[1] = sx * math.pi / 2

    bench()
    area("key", (-16, 14, 34), (0, 0, 2), (16, 16), 5200)
    area("strip", (22, -4, 20), (0, 0, 2), (3, 30), 1500, (1, 0.9, 0.78))
    area("front", (0, -34, 22), (0, 0, 2), (24, 6), 150, (0.9, 0.95, 1))

    fw, fh = w + 2.0, 14.6
    cam = camera((0, 0, h * 0.5), PEDAL_TILT, fw, fh, PX)
    top = 0.012
    note(kind, {"cm": [fw, fh], "knobs": [project(cam, (x, y, h + top), fw, fh) for x, y in places],
                "lamp": project(cam, (lx, ly, h + 0.2), fw, fh),
                "stomp": project(cam, (fx, fy, tread + 1.1), fw, fh)})
    shoot(kind)


def sprite(name, build, size_cm, tilt, px, light=True):
    """A part alone, lit and tilted like the panel it sits on."""
    reset()
    world(0.42, math.radians(200))
    build()
    if light:
        area("key", (-16, 14, 34), (0, 0, 0), (16, 16), 5200)
        area("strip", (22, -4, 20), (0, 0, 0), (3, 30), 1500, (1, 0.9, 0.78))
        area("front", (0, -34, 22), (0, 0, 0), (24, 6), 260, (0.9, 0.95, 1))
    camera((0, 0, 0), tilt, size_cm, size_cm, px)
    note(name, {"cm": [size_cm, size_cm], "tilt": tilt})
    shoot(name)


def bench(z=0.0, size=120):
    bpy.ops.mesh.primitive_plane_add(size=size, location=(0, 0, z))
    o = bpy.context.object
    o.data.materials.append(plain("bench", (0.012, 0.0115, 0.011), 0.7))
    o.visible_camera = False


def catcher(size=60):
    """Collects contact shadow only."""
    bpy.ops.mesh.primitive_plane_add(size=size)
    bpy.context.object.is_shadow_catcher = True


def knob_pedal():
    def build():
        catcher()
        pedal_knob((0, 0, 0), plain("bakelite", (0.012, 0.0115, 0.011), 0.33, Coat_Weight=0.5, Coat_Roughness=0.1),
                   turned("cap", (0.50, 0.48, 0.45)))
    sprite("knob-pedal", build, 3.6, PEDAL_TILT, 128)


def knob_master():
    def build():
        catcher()
        master_knob((0, 0, 0), cast("side", (0.34, 0.325, 0.305), 0.30), turned("dish", (0.42, 0.405, 0.38), 0.24))
    sprite("knob-master", build, 5.2, 18, 96)


def lamp_lit():
    def build():
        lathe("bezel", [(0.36, 0), (0.36, 0.13), (0.31, 0.18), (0.25, 0.16), (0.25, 0.05)], turned("steel", (0.58, 0.56, 0.53), 0.18))
        lathe("jewel", [(0.25, 0.10), (0.19, 0.24), (0.08, 0.29), (0, 0.29)], glow("lit", AMBER, 1.1), (0, 0, 0), 10, 10)
    sprite("lamp-lit", build, 1.2, PEDAL_TILT, 200)


def toggle(up):
    def build():
        catcher()
        steel = turned("steel", (0.58, 0.56, 0.53), 0.18)
        lathe("nut", [(0.62, 0), (0.62, 0.16), (0.58, 0.21), (0.34, 0.21)], steel, (0, 0, 0), 6, 20)
        lathe("bush", [(0.36, 0.1), (0.36, 0.42), (0.31, 0.47), (0, 0.47)], steel)
        bat = lathe("bat", [(0.13, 0), (0.15, 0.5), (0.20, 1.2), (0.17, 1.38), (0.08, 1.46), (0, 1.47)], steel, (0, 0, 0.35), 48)
        bat.rotation_euler[0] = math.radians(-26 if up else 26)
    sprite("toggle-up" if up else "toggle-down", build, 3.6, PEDAL_TILT, 128)


# ---------------------------------------------------- amplifiers and cabinets
# Built lying on their backs: z is the front, y is up. A negative tilt looks
# down on the top edge.

AMP_TILT = -9
MARK = [("M", -40, -176), ("C", -60, -179, -190, -118, -190, -21), ("C", -190, 17, -180, 38, -162, 38),
        ("C", -150, 38, -140, 36, -130, 33), ("L", 100, -36), ("C", 62, -45, 40, -75, 40, -125)]


def mark_outline(steps=20):
    pts = [(MARK[0][1], MARK[0][2])]
    for seg in MARK[1:]:
        x0, y0 = pts[-1]
        if seg[0] == "L":
            pts.append((seg[1], seg[2]))
            continue
        x1, y1, x2, y2, x3, y3 = seg[1:]
        for i in range(1, steps + 1):
            t = i / steps
            u = 1 - t
            pts.append((u**3 * x0 + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t**3 * x3,
                        u**3 * y0 + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t**3 * y3))
    return pts


def mark(size, depth, mat, loc, bevel=0.02):
    """The Studio mark (design/studio/mark.svg) as two solid plates."""
    k = size / 380
    for turn in (1, -1):
        bm = bmesh.new()
        ring = [(turn * x * k, -turn * y * k) for x, y in mark_outline()]
        lo = [bm.verts.new((x, y, 0)) for x, y in ring]
        hi = [bm.verts.new((x, y, depth)) for x, y in ring]
        bm.faces.new(lo)
        bm.faces.new(hi)
        for i in range(len(ring)):
            j = (i + 1) % len(ring)
            bm.faces.new((lo[i], lo[j], hi[j], hi[i]))
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        link("plate", bm, mat, loc, bevel, 4, angle=30)


def polygon(name, pts, z0, z1, mat, bevel=0.1):
    bm = bmesh.new()
    lo = [bm.verts.new((x, y, z0)) for x, y in pts]
    hi = [bm.verts.new((x, y, z1)) for x, y in pts]
    bm.faces.new(lo)
    bm.faces.new(hi)
    for i in range(len(pts)):
        j = (i + 1) % len(pts)
        bm.faces.new((lo[i], lo[j], hi[j], hi[i]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return link(name, bm, mat, (0, 0, 0), bevel, 3)


def frame(name, w, h, depth, wall, r, mat):
    """An open box: the shell every head and cabinet sits in."""
    bm = bmesh.new()
    outer, inner = rounded_outline(w, h, r), rounded_outline(w - 2 * wall, h - 2 * wall, max(0.2, r - wall * 0.6))
    rows = [[bm.verts.new((x, y, z)) for x, y in ring] for ring, z in
            ((outer, 0), (outer, depth), (inner, depth), (inner, depth - 6))]
    n = len(outer)
    for a, b in zip(rows, rows[1:]):
        for i in range(n):
            j = (i + 1) % n
            bm.faces.new((a[i], a[j], b[j], b[i]))
    bm.faces.new(rows[0])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return link(name, bm, mat, bevel=0.45, segments=5)


def piping(w, h, r, z, mat, radius=0.22):
    c = bpy.data.curves.new("piping", "CURVE")
    c.dimensions, c.bevel_depth, c.bevel_resolution = "3D", radius, 6
    sp = c.splines.new("POLY")
    pts = rounded_outline(w, h, r)
    sp.points.add(len(pts) - 1)
    for p, (x, y) in zip(sp.points, pts):
        p.co = (x, y, z, 1)
    sp.use_cyclic_u = True
    c.materials.append(mat)
    bpy.context.collection.objects.link(bpy.data.objects.new("piping", c))


def amp_light(size):
    k = size / 60
    area("key", (-55 * k, 50 * k, 95 * k), (0, 0, 10), (45 * k, 45 * k), 62000 * k * k)
    area("rake", (75 * k, 12 * k, 40 * k), (0, 0, 10), (8 * k, 90 * k), 15000 * k * k, (1, 0.88, 0.74))
    area("top", (0, 85 * k, 35 * k), (0, 0, 15), (90 * k, 12 * k), 16000 * k * k, (0.92, 0.96, 1))
    # What flat metal facing the camera mirrors: a wide soft strip.
    area("sky", (-20 * k, 52 * k, 130 * k), (0, 0, 0), (170 * k, 34 * k), 30000 * k * k)


AMPS = {
    # covering, front cloth tint, plate, knob labels
    "amp-graphite": ("tolex", (0.022, 0.021, 0.020), (0.105, 0.098, 0.090), (0.115, 0.110, 0.103)),
    "amp-ivory": ("tolex", (0.56, 0.47, 0.34), (0.42, 0.33, 0.21), (0.135, 0.128, 0.120)),
    "amp-walnut": ("wood", None, (0.050, 0.046, 0.042), (0.055, 0.052, 0.049)),
    "amp-iron": ("cast", (0.090, 0.086, 0.081), None, (0.055, 0.052, 0.049)),
}


def small_knob(x, y, z, angle, dark, face, ink, s=1.0):
    pedal_knob((x, y, z), dark, face, s)
    a = math.radians(angle)
    o = slab("pointer", 0.11 * s, 0.52 * s, 0.03, 0.05, ink, (x - 0.38 * s * math.sin(a), y + 0.38 * s * math.cos(a), z + 1.305 * s), bevel=0)
    o.rotation_euler[2] = a


def amp(kind):
    covering, colour, weave, plate_colour = AMPS[kind]
    reset()
    world(0.55, math.radians(160))
    w, h, d = 62.0, 25.0, 22.0
    shell = {"tolex": lambda: tolex("shell", colour), "wood": lambda: wood("shell"), "cast": lambda: cast("shell", colour, 0.5)}[covering]()
    steel = turned("steel", (0.58, 0.56, 0.53), 0.2)
    plate = brushed("plate", plate_colour, 0.32)
    dark = plain("bakelite", (0.012, 0.0115, 0.011), 0.33, Coat_Weight=0.5, Coat_Roughness=0.1)
    cap = turned("cap", (0.50, 0.48, 0.45))
    pale = plain("pale", IVORY, 0.5)
    wall = 1.9
    frame("shell", w, h, d, wall, 2.4, shell)
    iw, ih = w - 2 * wall, h - 2 * wall
    face = d - 1.5
    piping(iw, ih, 1.2, d - 0.25, plain("cord", (0.50, 0.42, 0.30) if kind == "amp-ivory" else (0.30, 0.285, 0.265), 0.5, 0.0 if kind == "amp-ivory" else 0.9), 0.2)

    # Cloth above, control plate below, meeting along the logo's slant.
    l, r, t, b = -iw / 2, iw / 2, ih / 2, -ih / 2
    yl, yr = b + 7.4, b + 10.4
    if kind == "amp-iron":  # an open grille with the valves glowing behind it
        slab("cavity", iw, ih, 0.1, 0.5, plain("void", (0.006, 0.006, 0.006), 0.9), (0, 0, face - 5.5), bevel=0)
        glass = Mat("glass").set(Base_Color=(1, 0.93, 0.85), Roughness=0.03, Transmission_Weight=1.0, IOR=1.45).m
        for i in range(6):
            x = -20 + i * 8
            lathe("valve", [(1.5, 0), (1.5, 6.6), (1.2, 7.6), (0.5, 8.1), (0, 8.1)], glass, (x, 0.2, face - 3.6), 48).rotation_euler[0] = -math.pi / 2
            lathe("plate", [(0.95, 1.2), (0.95, 5.2), (0.7, 5.4), (0, 5.4)], plain("anode", (0.05, 0.047, 0.043), 0.6), (x, 0.2, face - 4.2), 32).rotation_euler[0] = -math.pi / 2
            lathe("heater", [(0.13, 0.6), (0.13, 6.2), (0, 6.2)], glow("heater", AMBER, 1.2), (x, 0.2, face - 2.9), 24).rotation_euler[0] = -math.pi / 2
            ember = bpy.data.lights.new("ember", "POINT")
            ember.energy, ember.color, ember.shadow_soft_size = 260, (1.0, 0.36, 0.06), 0.4
            eo = bpy.data.objects.new("ember", ember)
            eo.location = (x, 3.4, face - 2.7)
            eo.visible_camera = eo.visible_transmission = False
            bpy.context.collection.objects.link(eo)
        bar = cast("bar", (0.16, 0.152, 0.142), 0.42)
        n = 34
        for i in range(n):
            x = l + (i + 0.5) * iw / n
            y0 = yl + (yr - yl) * (x - l) / iw
            slab("bar", 0.62, t - y0, 0.55, 0.12, bar, (x, (t + y0) / 2, face - 0.55), bevel=0.08)
    else:
        polygon("grille", [(l, yl), (r, yr), (r, t), (l, t)], face - 1.0, face - 0.15, cloth("weave", weave, 11.0), 0.25)
    polygon("control", [(l, b), (r, b), (r, yr - 0.35), (l, yl - 0.35)], face - 1.0, face + 0.15, plate, 0.14)
    z = face + 0.15
    ky = b + 4.0
    lathe("jewel-bezel", [(0.95, 0), (0.95, 0.35), (0.8, 0.45), (0.68, 0.4)], steel, (l + 3.6, ky, z))
    lathe("jewel", [(0.68, 0.2), (0.5, 0.62), (0.2, 0.76), (0, 0.76)], glow("lamp", AMBER, 1.0), (l + 3.6, ky, z), 12, 10)
    names = ["GAIN", "BASS", "MIDDLE", "TREBLE", "PRESENCE", "MASTER"]
    for i, (name, angle) in enumerate(zip(names, (52, 8, 28, -34, -12, 74))):
        x = l + 11.5 + i * 7.3
        small_knob(x, ky + 0.85, z, angle, dark, cap, pale, 1.62)
        text(name, 0.86, pale, (x, ky - 2.55, z + 0.01))
    for i, x in enumerate((r - 5.4, r - 2.4)):
        lathe("nut", [(0.8, 0), (0.8, 0.22), (0.74, 0.3), (0.45, 0.3)], steel, (x, ky, z), 6, 20)
        lathe("bat", [(0.2, 0), (0.24, 0.8), (0.32, 1.9), (0.26, 2.2), (0, 2.32)], steel, (x, ky, z + 0.2), 40).rotation_euler[0] = math.radians(-24)
    badge = brushed("badge", (0.60, 0.575, 0.54), 0.24) if kind != "amp-ivory" else brushed("badge", (0.13, 0.125, 0.118), 0.3)
    mark(5.0, 0.35, badge, (l + 5.4, t - 4.6, face - 0.1), 0.06)
    # Handle
    strap = rubber("strap") if kind != "amp-ivory" else plain("strap", (0.11, 0.06, 0.03), 0.5)
    slab("strap", 21, 2.6, 0.9, 0.42, strap, (0, h / 2 + 1.7, d * 0.52), bevel=0.3)
    for sx in (-1, 1):
        slab("post", 3.4, 3.0, 2.6, 0.5, steel, (sx * 10.6, h / 2 + 0.7, d * 0.45), bevel=0.3)
    amp_light(60)
    fw, fh = 68, 34
    cam = camera((0, 1.2, d * 0.5), AMP_TILT, fw, fh, 20)
    note(kind, {"cm": [fw, fh], "lamp": project(cam, (l + 3.6, ky, z + 0.5), fw, fh)})
    shoot(kind)


CABS = {
    # width, height, speakers across, down, speaker diameter, covering, cloth
    "cab-412": (74.0, 74.0, 2, 2, 30.5, (0.022, 0.021, 0.020), (0.075, 0.070, 0.064)),
    "cab-212": (70.0, 50.0, 2, 1, 30.5, (0.56, 0.47, 0.34), (0.42, 0.33, 0.21)),
    "cab-112": (48.0, 46.0, 1, 1, 30.5, None, (0.050, 0.046, 0.042)),
    "cab-810": (62.0, 116.0, 2, 4, 25.4, (0.022, 0.021, 0.020), (0.16, 0.152, 0.142)),
}


def driver(x, y, z, dia, basket, paper, gasket, cap_mat):
    """A paper-cone guitar speaker, seen from the front."""
    r = dia / 2
    lathe("frame", [(r, 0), (r, 0.45), (r * 0.955, 0.6), (r * 0.93, 0.5), (r * 0.925, 0)], basket, (x, y, z), 160)
    prof, n = [], 9  # accordion surround, then the cone falling to the coil
    for i in range(n * 6 + 1):
        t = i / (n * 6)
        prof.append((r * (0.925 - 0.125 * t), 0.22 + 0.16 * math.cos(2 * math.pi * 3 * t)))
    lathe("surround", prof, gasket, (x, y, z), 160, 60)
    cone = [(r * (0.80 - 0.58 * t), 0.36 - 5.2 * (t ** 0.82) + 0.035 * math.sin(2 * math.pi * 7 * t)) for t in [i / 80 for i in range(81)]]
    lathe("cone", cone, paper, (x, y, z), 160, 60)
    rc = r * 0.235
    lathe("cap", [(rc, -4.95), (rc * 0.94, -4.5), (rc * 0.75, -3.95), (rc * 0.4, -3.55), (0, -3.42)], cap_mat, (x, y, z), 96, 60)


def speaker_mats():
    paper = Mat("paper").set(Base_Color=(0.030, 0.028, 0.026), Roughness=0.86)
    paper.bump(paper.noise(7, (1, 1, 1), 9, 0.75), 0.35, 0.05)
    cap_mat = Mat("cap").set(Base_Color=(0.040, 0.037, 0.034), Roughness=0.62)
    cap_mat.bump(cap_mat.noise(16, detail=6), 0.2, 0.02)
    return plain("basket", (0.05, 0.048, 0.045), 0.35, 1.0), paper.m, plain("doping", (0.012, 0.0115, 0.011), 0.24), cap_mat.m


def cab(kind, open_front=False, behind=False):
    """`behind` is the open cabinet from the closed one's camera: what shows
    through the cloth (finish.py lays it in)."""
    open_front = open_front or behind
    w, h, nx, ny, dia, colour, weave = CABS[kind]
    reset()
    world(0.55, math.radians(160))
    d, wall = 26.0, 2.2
    steel = turned("steel", (0.58, 0.56, 0.53), 0.2)
    shell = tolex("shell", colour) if colour else wood("shell")
    frame("shell", w, h, d, wall, 2.6, shell)
    iw, ih, face = w - 2 * wall, h - 2 * wall, d - 1.8
    piping(iw, ih, 1.2, d - 0.25, plain("cord", (0.50, 0.42, 0.30) if kind == "cab-212" else (0.30, 0.285, 0.265), 0.5, 0.0 if kind == "cab-212" else 0.9), 0.24)
    places = [((i - (nx - 1) / 2) * iw / nx * 0.97, ((ny - 1) / 2 - j) * ih / ny * 0.985) for j in range(ny) for i in range(nx)]
    if open_front:
        baffle = Mat("baffle").set(Base_Color=(0.020, 0.019, 0.018), Roughness=0.6)
        baffle.bump(baffle.noise(3, (0.15, 4, 4), 8), 0.15, 0.03)
        slab("baffle", iw, ih, 1.0, 0.6, baffle.m, (0, 0, face - 6.6), bevel=0.1)
        mats = speaker_mats()
        for x, y in places:  # each driver sits proud of the board, so its cone has room to fall away
            lathe("hole", [(dia / 2 * 0.93, 0.02), (0, 0.02)], plain("void", (0.004, 0.004, 0.004), 0.95), (x, y, face - 5.6))
            driver(x, y, face - 0.6, dia, *mats)
            for k in range(8):
                a = math.radians(22.5 + 45 * k)
                lathe("bolt", [(0.42, 0), (0.42, 0.3), (0.3, 0.42), (0, 0.42)], steel, (x + dia * 0.487 * math.cos(a), y + dia * 0.487 * math.sin(a), face - 0.1), 24)
    else:
        # The cloth's lower corner is cut on the slant, showing the plate.
        l, r, t, b = -iw / 2, iw / 2, ih / 2, -ih / 2
        polygon("grille", [(l, b + 3.2), (r, b + 6.4), (r, t), (l, t)], face - 1.0, face, cloth("weave", weave, 13.0), 0.3)
        polygon("kick", [(l, b), (r, b), (r, b + 6.05), (l, b + 2.85)], face - 1.0, face + 0.1, brushed("plate", (0.40, 0.385, 0.36) if kind in ("cab-412", "cab-810") else (0.20, 0.19, 0.178), 0.32), 0.14)
        mark(4.6, 0.35, brushed("badge", (0.60, 0.575, 0.54) if kind != "cab-212" else (0.13, 0.125, 0.118), 0.24), (l + 5.0, t - 4.6, face), 0.06)
    amp_light(max(w, h))
    fw, fh = w + 6, h + 9
    name = kind + ("-behind" if behind else "-open" if open_front else "")
    cam = camera((0, 1.0, d * 0.5), 0 if open_front and not behind else AMP_TILT, fw, fh, 15 if max(w, h) > 60 else 20)
    if behind:
        return shoot(name)
    if not open_front:
        corners = [(l, b + 3.2), (r, b + 6.4), (r, t), (l, t)]
        note(name + "-cloth", {"corners": [project(cam, (x, y, face), fw, fh) for x, y in corners]})
    note(name, {"cm": [fw, fh], "speakers": [project(cam, (x, y, face), fw, fh) for x, y in places], "speakerCm": dia})
    shoot(name)


def speaker():
    """One driver in its baffle, straight on: the target in Cabinet Lab."""
    reset()
    world(0.5, math.radians(160))
    baffle = Mat("baffle").set(Base_Color=(0.020, 0.019, 0.018), Roughness=0.6)
    baffle.bump(baffle.noise(3, (0.15, 4, 4), 8), 0.15, 0.03)
    lathe("rim", [(40, 0), (15.0, 0)], baffle.m)
    lathe("void", [(16, -6), (0, -6)], plain("void", (0.004, 0.004, 0.004), 0.95))
    driver(0, 0, 0.1, 30.5, *speaker_mats())
    steel = turned("steel", (0.58, 0.56, 0.53), 0.2)
    for k in range(8):
        a = math.radians(22.5 + 45 * k)
        lathe("bolt", [(0.42, 0), (0.42, 0.3), (0.3, 0.42), (0, 0.42)], steel, (14.85 * math.cos(a), 14.85 * math.sin(a), 0.5), 24)
    amp_light(34)
    camera((0, 0, 0), 0, 38, 38, 36)
    note("speaker", {"cm": [38, 38], "speakerCm": 30.5})
    shoot("speaker")


# ------------------------------------------------------------- microphones
# Pointing down at -y, as if at a speaker off the lower edge.

def wire_basket(name, profile, mat, steps=64, wire=0.05):
    core = plain("core", (0.010, 0.0095, 0.009), 0.9)
    lathe(name + "-core", [(max(0.0, r - 0.10), z) for r, z in profile], core)
    o = lathe(name, profile, mat, steps=steps)
    o.modifiers.clear()
    w = o.modifiers.new("wire", "WIREFRAME")
    w.thickness, w.use_even_offset = wire, False
    return [o, bpy.data.objects[name + "-core"]]


def dense(profile, step=0.16):
    """Points every `step` along a profile, for even wire spacing."""
    out = [profile[0]]
    for (r0, z0), (r1, z1) in zip(profile, profile[1:]):
        n = max(1, round(math.hypot(r1 - r0, z1 - z0) / step))
        out += [(r0 + (r1 - r0) * i / n, z0 + (z1 - z0) * i / n) for i in range(1, n + 1)]
    return out


def dome(r, z, steps=14, squash=1.0):
    return [(r * math.cos(a), z + squash * r * math.sin(a)) for a in [math.pi / 2 * i / steps for i in range(steps + 1)]]


def mic(kind):
    reset()
    world(0.5, math.radians(160))
    body = cast("body", {"mic-dynamic": (0.060, 0.057, 0.053), "mic-ribbon": (0.42, 0.405, 0.38), "mic-condenser": (0.42, 0.405, 0.38)}[kind], 0.36)
    steel = turned("steel", (0.58, 0.56, 0.53), 0.18)
    grille = turned("wire", (0.50, 0.48, 0.45), 0.28)
    if kind == "mic-dynamic":
        o = [lathe("handle", [(0, 0), (0.95, 0), (1.05, 0.3), (1.12, 6), (1.35, 10.2), (1.42, 10.6)], body),
             lathe("ring", [(1.42, 10.6), (1.55, 10.7), (1.55, 11.3), (1.42, 11.4)], steel),
             *wire_basket("basket", dense([(1.42, 11.4), (1.9, 12.1), (2.2, 13.0)]) + dome(2.2, 13.0)[1:], grille)]
        length = 15.2
    elif kind == "mic-ribbon":
        o = [lathe("stem", [(0, 0), (0.9, 0), (0.9, 1.6), (1.3, 1.9)], steel),
             lathe("case", [(1.3, 1.9), (2.1, 2.3), (2.1, 5.0)], body),
             *wire_basket("window", dense([(2.02, 5.0), (2.02, 14.4)]), grille, 80, 0.04),
             lathe("crown", [(2.1, 14.4), (2.1, 15.6), (1.7, 16.5), (0.8, 17.0), (0, 17.05)], body)]
        for i in range(5):
            o.append(lathe("rib", [(2.1, 6.4 + i * 1.7), (2.18, 6.5 + i * 1.7), (2.18, 6.75 + i * 1.7), (2.1, 6.85 + i * 1.7)], body))
        length = 17.05
    else:
        o = [lathe("stem", [(0, 0), (1.0, 0), (1.0, 0.8), (2.3, 1.1)], steel),
             lathe("case", [(2.3, 1.1), (2.55, 1.4), (2.55, 11.5)], body),
             lathe("ring", [(2.55, 11.5), (2.66, 11.6), (2.66, 11.95), (2.55, 12.05)], steel),
             *wire_basket("basket", dense([(2.5, 12.05), (2.5, 15.6)]) + dome(2.5, 15.6, 16, 0.95)[1:], grille, 80, 0.045)]
        length = 17.98
    for part in o:  # lie down along -y
        part.rotation_euler[0] = math.pi / 2
        part.location = (0, length / 2, 0)
    area("key", (-20, 16, 40), (0, 0, 0), (18, 18), 8200)
    area("strip", (24, 0, 22), (0, 0, 0), (3, 34), 2600, (1, 0.9, 0.78))
    fw, fh = 7.0, 20.0
    camera((0, 0, 0), 0, fw, fh, 44)
    note(kind, {"cm": [fw, fh], "length": length})
    shoot(kind)


# ------------------------------------------------- console and performance

def rack():
    """Space and outboard captures: a two-unit rack processor."""
    reset()
    world(0.5, math.radians(160))
    w, h = 48.2, 8.8
    plate = brushed("plate", (0.17, 0.162, 0.152), 0.34)
    steel = turned("steel", (0.58, 0.56, 0.53), 0.18)
    dark = plain("bakelite", (0.012, 0.0115, 0.011), 0.33, Coat_Weight=0.5, Coat_Roughness=0.1)
    pale = plain("pale", IVORY, 0.5)
    slab("chassis", w - 4.6, h - 0.5, 9, 0.2, cast("chassis", (0.05, 0.048, 0.045), 0.5), (0, 0, 0), bevel=0.1)
    slab("panel", w, h, 0.45, 0.25, plate, (0, 0, 9), bevel=0.1)
    z = 9.45
    for sx in (-1, 1):
        for sy in (-1, 1):
            screw((sx * (w / 2 - 1.3), sy * 3.1, z - 0.02), steel, dark)
        c = bpy.data.curves.new("pull", "CURVE")
        c.dimensions, c.bevel_depth, c.bevel_resolution = "3D", 0.42, 8
        sp = c.splines.new("POLY")
        pts = [(0, -2.7, 0), (0, -2.7, 2.4)] + [(0, -2.7 + 0.8 * (1 - math.cos(a)), 2.4 + 0.8 * math.sin(a)) for a in [i * math.pi / 16 for i in range(1, 9)]]
        pts += [(0, -y, zz) for _, y, zz in reversed(pts)]
        sp.points.add(len(pts) - 1)
        for p, co in zip(sp.points, pts):
            p.co = (*co, 1)
        c.materials.append(steel)
        o = bpy.data.objects.new("pull", c)
        o.location = (sx * (w / 2 - 3.2), 0, z)
        bpy.context.collection.objects.link(o)
    for i, (name, a) in enumerate(zip(["INPUT", "SIZE", "DECAY", "TONE", "MIX"], (18, 40, -22, 6, -48))):
        small_knob(-15.5 + i * 5.1, 0.75, z, a, dark, turned("cap", (0.50, 0.48, 0.45)), pale, 1.05)
        text(name, 0.52, pale, (-15.5 + i * 5.1, -2.05, z + 0.01))
    lathe("bezel", [(0.42, 0), (0.42, 0.16), (0.36, 0.2), (0.3, 0.18)], steel, (17.6, 0, z))
    lathe("jewel", [(0.3, 0.08), (0.2, 0.3), (0, 0.36)], glow("lamp", AMBER, 1.0), (17.6, 0, z), 12, 10)
    mark(3.6, 0.2, brushed("badge", (0.60, 0.575, 0.54), 0.24), (13.0, 0, z), 0.04)
    amp_light(46)
    fw, fh = 52, 14
    camera((0, 0.4, 8), AMP_TILT, fw, fh, 26)
    note("rack", {"cm": [fw, fh]})
    shoot("rack")


def stage_switch(down):
    """Performance view: a heavy momentary switch, straight on."""
    def build():
        catcher()
        steel = turned("steel", (0.56, 0.54, 0.51), 0.2)
        dz = -0.55 if down else 0.0
        lathe("washer", [(2.9, 0), (2.9, 0.12), (2.8, 0.18), (2.0, 0.18)], cast("washer", (0.10, 0.096, 0.09), 0.4))
        lathe("nut", [(2.25, 0.18), (2.25, 0.75), (2.12, 0.9), (1.5, 0.9)], steel, (0, 0, 0), 6, 20)
        lathe("button", [(1.42, 0.3), (1.42, 2.1), (1.34, 2.3), (1.1, 2.42), (0.5, 2.36), (0, 2.34)], steel, (0, 0, dz))
    sprite("stomp-down" if down else "stomp-up", build, 8.0, 16, 64)


def meter():
    """A needle meter. The app draws the needle over it, from the pivot."""
    reset()
    world(0.35, math.radians(200))
    w, h = 9.0, 5.6
    steel = brushed("bezel", (0.20, 0.19, 0.178), 0.3)
    frame("bezel", w, h, 1.4, 0.42, 0.55, steel)
    paper = Mat("scale").set(Base_Color=(0.78, 0.66, 0.46), Roughness=0.8, Emission_Color=(1.0, 0.50, 0.13), Emission_Strength=0.28)
    slab("scale", w - 0.7, h - 0.7, 0.1, 0.3, paper.m, (0, 0, 0.35), bevel=0)
    ink, red = plain("ink", (0.03, 0.022, 0.016), 0.7), plain("over", (0.42, 0.075, 0.012), 0.7)
    pivot, radius = (0, -3.1, 0.45), 4.7
    marks = [(-40, 0.0), (-30, 0.17), (-20, 0.36), (-12, 0.55), (-6, 0.72), (-3, 0.82), (0, 0.92), (3, 1.0)]
    for db, t in marks:
        a = math.radians(-44 + 88 * t)
        mat = red if db >= 0 else ink
        x, y = pivot[0] + radius * math.sin(a), pivot[1] + radius * math.cos(a)
        slab("tick", 0.05, 0.34, 0.01, 0.02, mat, (x, y, 0.45), bevel=0).rotation_euler[2] = -a
        rr = radius + 0.42
        text(str(abs(db)), 0.36, mat, (pivot[0] + rr * math.sin(a), pivot[1] + rr * math.cos(a), 0.455), "Archivo-SemiBold.ttf", 1.0, rot=(0, 0, -a))
    def arc(t0, t1, r, width, mat):
        c = bpy.data.curves.new("arc", "CURVE")
        c.dimensions, c.bevel_depth = "3D", width / 2
        sp = c.splines.new("POLY")
        n = 40
        sp.points.add(n)
        for i, p in enumerate(sp.points):
            a = math.radians(-44 + 88 * (t0 + (t1 - t0) * i / n))
            p.co = (pivot[0] + r * math.sin(a), pivot[1] + r * math.cos(a), 0.45, 1)
        c.materials.append(mat)
        bpy.context.collection.objects.link(bpy.data.objects.new("arc", c))
    arc(0.0, 0.92, radius - 0.2, 0.035, ink)
    arc(0.92, 1.0, radius - 0.14, 0.13, red)
    for (d0, t0), (d1, t1) in zip(marks[:4], marks[1:5]):
        for i in (1, 2, 3):
            a = math.radians(-44 + 88 * (t0 + (t1 - t0) * i / 4))
            x, y = pivot[0] + (radius - 0.1) * math.sin(a), pivot[1] + (radius - 0.1) * math.cos(a)
            slab("minor", 0.03, 0.17, 0.01, 0.01, ink, (x, y, 0.45), bevel=0).rotation_euler[2] = -a
    text("dBFS", 0.40, ink, (0, -0.55, 0.455), "Archivo-SemiBold.ttf", 1.05)
    area("key", (-14, 16, 30), (0, 0, 0), (12, 12), 2600)
    fw, fh = w + 0.6, h + 0.6
    cam = camera((0, 0, 0.7), 0, fw, fh, 80)
    note("meter", {"cm": [fw, fh], "pivot": project(cam, pivot, fw, fh), "radius": round(radius / fw, 5), "sweep": 44,
                   "scale": [[db, t] for db, t in marks]})
    shoot("meter")


def panel():
    """The console's brushed plate. Its middle stretches, its ends do not."""
    reset()
    world(0.6, math.radians(160))
    w, h = 60.0, 9.0
    slab("plate", w, h, 0.6, 0.35, brushed("plate", (0.105, 0.100, 0.094), 0.36), (0, 0, 0), bevel=0.09)
    area("key", (0, 40, 46), (0, 0, 0), (120, 14), 26000)
    camera((0, 0, 0), 0, w, h, 34)
    shoot("panel")


def even_light():
    """The same light at every point along x, so a picture can repeat."""
    area("key", (0, 60, 90), (0, 0, 0), (900, 40), 30000)
    area("top", (0, 90, 20), (0, 0, 0), (900, 16), 9000, (1, 0.90, 0.78))
    area("front", (0, 30, 260), (0, 0, 0), (900, 60), 420000)


def ledge():
    """What the gear stands on: a walnut shelf with a titanium lip. One tile
    of it, two repeats of the veneer wide; the app lays them side by side."""
    reset()
    world(0.10, math.radians(160))
    w, depth, face = 400, 9.0, 4.4
    board = slab("board", w, face, depth, 0.05, wood(), (0, -face / 2, 0), bevel=0.12)
    board.data.materials[0].node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = 0.36
    slab("lip", w, face + 0.02, 0.35, 0.03, brushed("lip", (0.24, 0.228, 0.212), 0.42), (0, -face / 2, depth), bevel=0.07)
    even_light()
    fw, fh = 48, 7.6
    camera((0, -1.3, depth / 2), AMP_TILT * 2, fw, fh, 32)
    note("ledge", {"cm": [fw, fh]})
    shoot("ledge")


def wall():
    """The cloth behind the gear. Repeats both ways."""
    reset()
    world(0.5, math.radians(160))
    m = Mat("cloth").set(Roughness=0.95, Sheen_Weight=0.2)
    weave = m.image("poly_wool_herringbone_diff.jpg", 24, colour=True)
    mix = m.n.new("ShaderNodeMix")
    mix.data_type, mix.blend_type = "RGBA", "MULTIPLY"
    mix.inputs[0].default_value = 1.0
    m.l.new(weave, mix.inputs[6])
    mix.inputs[7].default_value = (0.055, 0.045, 0.036, 1)
    m.l.new(mix.outputs[2], m.b.inputs["Base Color"])
    m.bump(weave, 0.7, 0.05)
    slab("wall", 300, 300, 1, 0.05, m.m, bevel=0)
    area("key", (0, 300, 220), (0, 0, 0), (900, 60), 5200000)
    camera((0, 0, 0), 0, 24, 24, 24)
    shoot("wall")


def icon():
    """The app icon: the mark as two titanium plates, amber light in the slot."""
    reset()
    world(0.55, math.radians(170))
    slab("tile", 8.24, 8.24, 0.9, 1.86, cast("tile", (0.105, 0.100, 0.094), 0.42), (0, 0, 0), bevel=0.2)
    z = 0.9
    lathe("well", [(3.05, 0.004), (0, 0.004)], cast("floor", (0.020, 0.019, 0.018), 0.5), (0, 0, z), 128)
    lathe("surround", [(3.34, 0.0), (3.34, 0.14), (3.2, 0.24), (3.05, 0.14), (3.05, 0.0)], cast("ring", (0.20, 0.19, 0.178), 0.32), (0, 0, z), 160)
    strip = slab("light", 3.7, 0.42, 0.05, 0.2, glow("light", AMBER, 1.1), (0, 0, z + 0.02), bevel=0)
    strip.rotation_euler[2] = math.atan2(69, 230)
    mark(5.5, 0.55, brushed("plates", (0.70, 0.675, 0.635), 0.30), (0, 0, z + 0.22), 0.09)
    area("key", (-9, 12, 17), (0, 0, 0), (9, 9), 1500)
    area("rim", (13, -5, 9), (0, 0, 0), (2, 16), 420, (1, 0.88, 0.74))
    area("sky", (-3, 7, 26), (0, 0, 0), (26, 12), 2600)
    camera((0, 0, 0), 0, 10.24, 10.24, 100)
    shoot("icon")


def speaker_side():
    """The driver cut in half, for setting a microphone's distance."""
    reset()
    world(0.5, math.radians(160))
    basket, paper, gasket, cap_mat = speaker_mats()
    r = 15.25
    def half(name, profile, mat, smooth=60):
        o = lathe(name, profile, mat, steps=160, smooth=smooth)
        bm = bmesh.new()
        bm.from_mesh(o.data)
        bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.y > 1e-4], context="VERTS")
        bm.to_mesh(o.data)
        bm.free()
        sol = o.modifiers.new("wall", "SOLIDIFY")
        sol.thickness = 0.14
        o.rotation_euler = (math.pi / 2, 0, math.pi / 2)  # cone opens to the right, cut faces the camera
        return o
    half("cone", [(r * (0.80 - 0.58 * t), 0.36 - 5.2 * (t ** 0.82)) for t in [i / 60 for i in range(61)]], paper)
    half("surround", [(r * (0.925 - 0.125 * i / 54), 0.22 + 0.16 * math.cos(2 * math.pi * 3 * i / 54)) for i in range(55)], gasket)
    rc = r * 0.235
    half("cap", [(rc, -4.95), (rc * 0.94, -4.5), (rc * 0.75, -3.95), (rc * 0.4, -3.55), (0.01, -3.42)], cap_mat)
    half("frame", [(r, 0.4), (r * 0.93, 0.4), (r * 0.86, -1.5), (r * 0.52, -6.4), (r * 0.46, -6.8)], basket, 30)
    half("magnet", [(0.01, -7.0), (r * 0.54, -7.0), (r * 0.54, -9.8), (0.01, -9.8)], plain("ferrite", (0.030, 0.029, 0.028), 0.55), 20)
    half("plate", [(0.01, -9.9), (r * 0.47, -9.9), (r * 0.47, -10.6), (0.01, -10.6)], turned("steel", (0.58, 0.56, 0.53), 0.3), 20)
    amp_light(34)
    fw, fh = 16, 34
    camera((-5, 0, 0), 0, fw, fh, 40)
    note("speaker-side", {"cm": [fw, fh], "capX": round((8 + 5 - 3.42) / fw, 5), "rimX": round((8 + 5 + 0.4) / fw, 5)})
    shoot("speaker-side")


SHOTS = {
    **{k: (lambda k=k: pedal(k)) for k in PEDALS},
    "knob-pedal": knob_pedal, "knob-master": knob_master, "lamp-lit": lamp_lit,
    "toggle-up": lambda: toggle(True), "toggle-down": lambda: toggle(False),
    **{k: (lambda k=k: amp(k)) for k in AMPS},
    **{k: (lambda k=k: cab(k)) for k in CABS},
    **{k + "-open": (lambda k=k: cab(k, True)) for k in CABS},
    **{k + "-behind": (lambda k=k: cab(k, behind=True)) for k in CABS},
    "speaker": speaker, "speaker-side": speaker_side, "mic-dynamic": lambda: mic("mic-dynamic"), "mic-ribbon": lambda: mic("mic-ribbon"),
    "mic-condenser": lambda: mic("mic-condenser"), "rack": rack,
    "stomp-up": lambda: stage_switch(False), "stomp-down": lambda: stage_switch(True),
    "meter": meter, "panel": panel, "ledge": ledge, "wall": wall, "icon": icon,
}

for shot, run in SHOTS.items():
    if not ONLY or shot in ONLY:
        run()
