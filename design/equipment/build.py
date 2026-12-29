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
AMBER = (1.0, 0.36, 0.045)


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
    return m.edge_wear((0.62, 0.60, 0.57)).m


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
    # id: (title, width cm, finish, knob labels, extras)
    "boost": ("BOOST", 8.0, ("enamel", (0.60, 0.51, 0.38)), ["GAIN", "TIGHT", "BRIGHT"]),
    "overdrive": ("OVERDRIVE", 8.0, ("enamel", (0.60, 0.235, 0.028)), ["DRIVE", "TONE", "LEVEL"]),
    "distortion": ("DISTORTION", 8.0, ("enamel", (0.27, 0.030, 0.018)), ["DRIVE", "TONE", "LEVEL"]),
    "compressor": ("COMPRESSOR", 12.4, ("cast", (0.40, 0.385, 0.36)), ["THRESHOLD", "RATIO", "ATTACK", "RELEASE", "MAKEUP"]),
    "wah": ("WAH", 8.0, ("cast", (0.055, 0.053, 0.050)), ["PEDAL", "RESONANCE", "AUTO"]),
    "phaser": ("PHASER", 12.4, ("enamel", (0.115, 0.050, 0.078)), ["RATE", "DEPTH", "FEEDBACK", "CENTRE"]),
    "chorus": ("CHORUS", 8.0, ("enamel", (0.018, 0.105, 0.130)), ["RATE", "DEPTH", "WIDTH"]),
    "flanger": ("FLANGER", 12.4, ("enamel", (0.055, 0.125, 0.075)), ["RATE", "DEPTH", "MANUAL", "FEEDBACK"]),
    "delay": ("DELAY", 12.4, ("enamel", (0.050, 0.070, 0.105)), ["TIME", "FEEDBACK", "TONE", "PING-PONG"]),
    "reverb": ("REVERB", 12.4, ("enamel", (0.022, 0.021, 0.021)), ["DECAY", "SIZE", "DAMPING", "PRE-DELAY", "LOW CUT"]),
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
    body = enamel("body", colour) if style == "enamel" else cast("body", colour)
    steel = turned("steel", (0.58, 0.56, 0.53), 0.18)
    dark = plain("dark", (0.010, 0.010, 0.010), 0.55)
    light_body = max(colour) > 0.35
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

    area("key", (-16, 14, 34), (0, 0, 2), (16, 16), 5200)
    area("strip", (22, -4, 20), (0, 0, 2), (3, 30), 1500, (1, 0.9, 0.78))
    area("front", (0, -34, 16), (0, 0, 2), (24, 8), 900, (0.9, 0.95, 1))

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
        area("front", (0, -34, 16), (0, 0, 0), (24, 8), 900, (0.9, 0.95, 1))
    camera((0, 0, 0), tilt, size_cm, size_cm, px)
    note(name, {"cm": [size_cm, size_cm], "tilt": tilt})
    shoot(name)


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
        lathe("jewel", [(0.25, 0.10), (0.19, 0.24), (0.08, 0.29), (0, 0.29)], glow("lit", AMBER, 14), (0, 0, 0), 10, 10)
    sprite("lamp-lit", build, 1.2, PEDAL_TILT, 200)


SHOTS = {**{k: (lambda k=k: pedal(k)) for k in PEDALS}, "knob-pedal": knob_pedal, "knob-master": knob_master, "lamp-lit": lamp_lit}

for shot, run in SHOTS.items():
    if not ONLY or shot in ONLY:
        run()
