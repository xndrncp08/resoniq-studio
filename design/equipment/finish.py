"""Turn the Blender renders into the app's assets.

  python finish.py <renders dir> <repo root>     (needs Pillow and numpy)

Feathers shadow sprites so no frame edge shows, crops the console knobs to
their control box, compresses to WebP and copies the panel measurements.
"""
import json
import pathlib
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

src, root = map(pathlib.Path, sys.argv[1:3])
out = root / "plugin/ui/assets/equipment"
out.mkdir(parents=True, exist_ok=True)


def load(name):
    return Image.open(src / f"{name}.png").convert("RGBA")


def feather(im, inner, outer):
    """Alpha to zero between two radii, as fractions of the frame."""
    a = np.asarray(im).astype(np.float32)
    h, w = a.shape[:2]
    y, x = np.mgrid[0:h, 0:w]
    r = np.hypot((x + 0.5) / w - 0.5, (y + 0.5) / h - 0.5)
    t = np.clip((outer - r) / (outer - inner), 0, 1)
    a[..., 3] *= t * t * (3 - 2 * t)
    return Image.fromarray(a.round().astype(np.uint8), "RGBA")


def amber(im):
    """The tone curve bleaches a lamp's glow to salmon: put its amber back."""
    a = np.asarray(im).astype(np.float32)
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    glow = np.clip((r - 190) / 40, 0, 1) * np.clip((r - b - 45) / 40, 0, 1)
    a[..., 1] = g * (1 - 0.06 * glow)
    a[..., 2] = b * (1 - 0.66 * glow)
    return Image.fromarray(a.round().astype(np.uint8), "RGBA")


def crop(im, half):
    w, h = im.size
    return im.crop((round(w * (0.5 - half)), round(h * (0.5 - half)), round(w * (0.5 + half)), round(h * (0.5 + half))))


def save(im, name, longest=None):
    if longest and max(im.size) > longest:
        k = longest / max(im.size)
        im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    im.save(out / f"{name}.webp", quality=90, alpha_quality=96, method=6, exact=False)


def through_cloth(im, name):
    """What stands behind a cabinet's cloth, faintly, as the light through a
    loose weave shows it."""
    behind = np.asarray(load(f"{name}-behind").filter(ImageFilter.GaussianBlur(1.2))).astype(np.float32)[..., :3]
    a = np.asarray(im).astype(np.float32)
    mask = Image.new("L", im.size, 0)
    corners = [(x * im.width, y * im.height) for x, y in layout[f"{name}-cloth"]["corners"]]
    ImageDraw.Draw(mask).polygon(corners, fill=255)
    m = (np.asarray(mask.filter(ImageFilter.GaussianBlur(1.5))).astype(np.float32) / 255)[..., None]
    # The speakers as shades of the cloth, about their own middle grey.
    shade = behind.mean(axis=2, keepdims=True)
    inside = m[..., 0] > 0.5
    lo, hi = np.percentile(shade[inside], (3, 97))
    t = np.clip((shade - lo) / (hi - lo), 0, 1)
    a[..., :3] *= 1 + m * (0.62 + 0.80 * t - 1)
    return Image.fromarray(np.clip(a, 0, 255).round().astype(np.uint8), "RGBA")


layout = json.loads((src / "layout.json").read_text())
SHADOWED = {"knob-pedal", "toggle-up", "toggle-down", "stomp-up", "stomp-down"}
for path in sorted(src.glob("*.png")):
    name = path.stem
    im = load(name)
    if name.endswith("-behind"):
        continue
    if f"{name}-cloth" in layout:
        im = through_cloth(im, name)
    if name == "icon":
        im.save(root / "plugin/icon/icon-macos.png", optimize=True)
        continue
    if name == "knob-master":
        # The control box: collar at 72% of it, shadow gone by its edge.
        save(crop(feather(im, 0.335, 0.4055), 0.4055), "knob-primary", 320)
        continue
    if name == "knob-pedal":
        save(crop(feather(im, 0.338, 0.378), 0.378), "knob-secondary", 320)
    if name == "ledge":  # from the back edge of the board down
        im = im.crop((0, 39, im.width, im.height))
    if name.startswith("amp-") or name in ("lamp-lit", "rack"):
        im = amber(im)
    save(feather(im, 0.40, 0.5) if name in SHADOWED else im, name, 1200)

layout = {k: v for k, v in layout.items() if not k.endswith("-cloth")}
(out / "equipment.json").write_text(json.dumps(layout, separators=(",", ":"), sort_keys=True))
total = sum(p.stat().st_size for p in out.iterdir())
print(f"{len(list(out.iterdir()))} files, {total / 1e6:.2f} MB")
