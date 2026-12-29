"""Download the CC0 Poly Haven maps the equipment scenes use."""
import json, pathlib, sys, urllib.request
from concurrent.futures import ThreadPoolExecutor
out = pathlib.Path(sys.argv[1]); UA = {"User-Agent": "asset-fetcher/1.0"}
def get(url):
    return urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=120).read()
jobs = []
for slug in ("studio_small_09", "studio_small_08"):
    f = json.loads(get(f"https://api.polyhaven.com/files/{slug}"))
    jobs.append((f["hdri"]["4k"]["hdr"]["url"], out / f"{slug}_4k.hdr"))
for slug in ("leather_white", "fabric_leather_02", "hessian_230", "poly_wool_herringbone", "black_walnut_veneer_01", "rubber_tiles"):
    f = json.loads(get(f"https://api.polyhaven.com/files/{slug}"))
    for key, name in (("Diffuse", "diff"), ("nor_gl", "nor"), ("Rough", "rough")):
        if key in f and "2k" in f[key] and "jpg" in f[key]["2k"]:
            jobs.append((f[key]["2k"]["jpg"]["url"], out / f"{slug}_{name}.jpg"))
def run(j):
    j[1].write_bytes(get(j[0])); return f"{j[1].name} {j[1].stat().st_size // 1024} KB"
with ThreadPoolExecutor(6) as ex:
    for r in ex.map(run, jobs): print(r)
