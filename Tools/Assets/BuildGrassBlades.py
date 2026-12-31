"""Build small ground-cover patches from the Poly Haven CC0 model grass_bermuda_01.

Source: https://polyhaven.com/a/grass_bermuda_01 (CC0 1.0), downloaded into ExternalAssets/polyhaven/grass/grass_bermuda_01.
Each output is a glTF binary in ExternalAssets/ue plus a parts sidecar in Content/Models, so the vegetation code can load it
the same way as the other imported models. The diffuse image gets the separate alpha mask in its alpha channel and the
material is marked as alpha masked, so the blade cards are cut out to the shape of the blades.
"""
import io
import json
import math
import os
import random
import struct

from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SRC = os.path.join(ROOT, "ExternalAssets", "polyhaven", "grass", "grass_bermuda_01")
OUT = os.path.join(ROOT, "ExternalAssets", "ue")
MODELS = os.path.join(ROOT, "Content", "Models")

gltf = json.load(open(os.path.join(SRC, "grass_bermuda_01_1k.gltf"), encoding="utf-8"))
blob = open(os.path.join(SRC, "grass_bermuda_01.bin"), "rb").read()

COMP = {5120: ("b", 1), 5121: ("B", 1), 5122: ("h", 2), 5123: ("H", 2), 5125: ("I", 4), 5126: ("f", 4)}
NUM = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


def read_accessor(index):
    acc = gltf["accessors"][index]
    bv = gltf["bufferViews"][acc["bufferView"]]
    fmt, size = COMP[acc["componentType"]]
    n = NUM[acc["type"]]
    stride = bv.get("byteStride", size * n)
    base = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
    out = []
    for i in range(acc["count"]):
        out.append(struct.unpack_from("<" + fmt * n, blob, base + i * stride))
    return out


variants = {}
for node in gltf["nodes"]:
    mesh = gltf["meshes"][node["mesh"]]
    prim = mesh["primitives"][0]
    attrs = prim["attributes"]
    variants[node["name"].replace("grass_bermuda_01_", "")] = {
        "pos": read_accessor(attrs["POSITION"]),
        "nrm": read_accessor(attrs["NORMAL"]) if "NORMAL" in attrs else None,
        "uv": read_accessor(attrs["TEXCOORD_0"]),
        "idx": [i[0] for i in read_accessor(prim["indices"])],
    }

# Alpha mask into the colour texture.
diff = Image.open(os.path.join(SRC, "textures", "grass_bermuda_01_diff_1k.jpg")).convert("RGB")
alpha = Image.open(os.path.join(SRC, "textures", "grass_bermuda_01_alpha_1k.png")).convert("L").resize(diff.size)
rgba = diff.copy()
rgba.putalpha(alpha)
# Spread the blade colours into the transparent texels around them. Otherwise bilinear filtering and the lower mip
# levels mix the black background into the blade edges and the blades render as dark slivers.
import numpy as np

from scipy import ndimage

rgb_arr = np.asarray(rgba.convert("RGB")).astype(np.float32)
a_arr = np.asarray(alpha).astype(np.float32) / 255.0
# Seed from the lit interior of the blades; the dark antialiased rim would otherwise be what spreads outward.
seed = (a_arr > 0.5) & (rgb_arr.mean(axis=2) > 25.0)
_, (iy, ix) = ndimage.distance_transform_edt(~seed, return_indices=True)
filled = rgb_arr[iy, ix]
filled[seed] = rgb_arr[seed]
rgba = Image.fromarray(np.clip(filled, 0, 255).astype(np.uint8))
rgba.putalpha(alpha)
buf = io.BytesIO()
rgba.save(buf, format="PNG")
color_png = buf.getvalue()
normal_jpg = open(os.path.join(SRC, "textures", "grass_bermuda_01_nor_gl_1k.jpg"), "rb").read()

# Patches: several blade tufts from the source arranged over a small patch of ground.
PATCHES = {
    "grass-blades-a": ["medium_a", "medium_b", "medium_c", "small_b", "small_c", "seedling_a", "single_a", "medium_d"],
    "grass-blades-b": ["medium_e", "medium_f", "small_d", "small_e", "small_f", "seedling_b", "single_b", "medium_a"],
    "grass-blades-c": ["seedling_c", "seedling_d", "medium_c", "medium_e", "small_a", "small_c", "flattened_a", "medium_f"],
}


def build_patch(slug, names, seed):
    rng = random.Random(seed)
    pos, nrm, uv, idx = [], [], [], []
    # A patch about 3 m across, so fewer instances cover the ground while each one still shows separate blades.
    count = 420
    for k in range(count):
        name = names[k % len(names)] if k < len(names) else rng.choice(names)
        v = variants[name]
        ang = rng.uniform(0, 2 * math.pi)
        rad = 0.0 if k == 0 else 1.5 * math.sqrt(rng.uniform(0.0, 1.0))
        ox, oz = math.cos(ang) * rad, math.sin(ang) * rad
        yaw = rng.uniform(0, 2 * math.pi)
        c, s = math.cos(yaw), math.sin(yaw)
        scale = rng.uniform(0.8, 1.25)
        base = len(pos)
        for i, p in enumerate(v["pos"]):
            x, y, z = p[0] * scale, p[1] * scale, p[2] * scale
            pos.append((x * c + z * s + ox, y - 0.004, -x * s + z * c + oz))
            if v["nrm"]:
                nx, ny, nz = v["nrm"][i]
                nrm.append((nx * c + nz * s, ny, -nx * s + nz * c))
            else:
                nrm.append((0.0, 0.0, 1.0))
            uv.append(v["uv"][i])
        idx.extend(base + i for i in v["idx"])
    return pos, nrm, uv, idx


def write_glb(slug, pos, nrm, uv, idx):
    chunks = []

    def add(data):
        while len(data) % 4:
            data += b"\0"
        offset = sum(len(c) for c in chunks)
        chunks.append(data)
        return offset, len(data)

    views, accessors = [], []

    def accessor(values, fmt, comp, typ, target, minmax=False):
        flat = b"".join(struct.pack("<" + fmt * len(v), *v) for v in values)
        off, ln = add(flat)
        views.append({"buffer": 0, "byteOffset": off, "byteLength": ln, "target": target})
        a = {"bufferView": len(views) - 1, "componentType": comp, "count": len(values), "type": typ}
        if minmax:
            n = len(values[0])
            a["min"] = [min(v[i] for v in values) for i in range(n)]
            a["max"] = [max(v[i] for v in values) for i in range(n)]
        accessors.append(a)
        return len(accessors) - 1

    p_acc = accessor(pos, "f", 5126, "VEC3", 34962, True)
    n_acc = accessor(nrm, "f", 5126, "VEC3", 34962)
    t_acc = accessor(uv, "f", 5126, "VEC2", 34962)
    i_acc = accessor([(i,) for i in idx], "I", 5125, "SCALAR", 34963)
    c_off, c_len = add(color_png)
    views.append({"buffer": 0, "byteOffset": c_off, "byteLength": c_len})
    c_view = len(views) - 1
    nimg_off, nimg_len = add(normal_jpg)
    views.append({"buffer": 0, "byteOffset": nimg_off, "byteLength": nimg_len})
    n_view = len(views) - 1
    binary = b"".join(chunks)

    doc = {
        "asset": {"version": "2.0", "generator": "CONTACT grass blades from Poly Haven grass_bermuda_01 (CC0)"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": slug, "mesh": 0}],
        "meshes": [{"name": slug, "primitives": [{"attributes": {"POSITION": p_acc, "NORMAL": n_acc, "TEXCOORD_0": t_acc}, "indices": i_acc, "material": 0}]}],
        "materials": [{
            "name": "grass_bermuda_01",
            "alphaMode": "MASK",
            "alphaCutoff": 0.5,
            "doubleSided": True,
            "normalTexture": {"index": 0},
            "pbrMetallicRoughness": {"baseColorTexture": {"index": 1}, "metallicFactor": 0, "roughnessFactor": 0.7},
        }],
        "textures": [{"source": 0}, {"source": 1}],
        "images": [
            {"bufferView": n_view, "mimeType": "image/jpeg", "name": "grass_bermuda_01_nor_gl"},
            {"bufferView": c_view, "mimeType": "image/png", "name": "grass_bermuda_01_diff_alpha"},
        ],
        "bufferViews": views,
        "accessors": accessors,
        "buffers": [{"byteLength": len(binary)}],
    }
    js = json.dumps(doc, separators=(",", ":")).encode("utf-8")
    while len(js) % 4:
        js += b" "
    total = 12 + 8 + len(js) + 8 + len(binary)
    glb = struct.pack("<III", 0x46546C67, 2, total)
    glb += struct.pack("<II", len(js), 0x4E4F534A) + js
    glb += struct.pack("<II", len(binary), 0x004E4942) + binary
    path = os.path.join(OUT, slug + ".glb")
    open(path, "wb").write(glb)

    mn = accessors[p_acc]["min"]
    mx = accessors[p_acc]["max"]
    sidecar = {"parts": [{
        "node": slug, "parent": None, "mesh": slug,
        "pivot": [0, 0, 0], "localT": [0, 0, 0], "localR": [0, 0, 0, 1], "localS": [1, 1, 1],
        "boundsMin": mn, "boundsMax": mx,
    }]}
    text = json.dumps(sidecar, indent=1)
    open(os.path.join(OUT, slug + ".parts.json"), "w", encoding="utf-8").write(text)
    open(os.path.join(MODELS, slug + ".parts.json"), "w", encoding="utf-8").write(text)
    print(slug, "vertices", len(pos), "triangles", len(idx) // 3, "height m", round(mx[1] - mn[1], 3),
          "width m", round(max(mx[0] - mn[0], mx[2] - mn[2]), 3), "bytes", len(glb))


for i, (slug, names) in enumerate(PATCHES.items()):
    write_glb(slug, *build_patch(slug, names, 100 + i))
