"""Works out a correct finger rig for the soldier's gloves (offline: numpy only, nothing in the project is changed).

ExternalAssets/tools/add_fingers.mjs took the glove finger that reaches least far for the thumb. On this glove that is the little
finger, so every finger was named backwards (thumb = little finger ... pinky = index finger) and the real thumb had no bones.
This places the 15 bones of each hand through the glove's real fingers and builds matching weights.

Usage: python rig_soldier_hands.py <handmesh.json from ExportHandMesh.py, original positions> <out rig.json> <preview.png>
Then run ApplyHandRig.py in the editor.
"""
import json
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from mpl_toolkits.mplot3d.art3d import Poly3DCollection

SRC, OUT, PNG = sys.argv[1:4]
data = json.load(open(SRC))
V = np.array([q["p"] for q in data["verts"]], float)
F = np.array(data["tris"], int)
B = {k: np.array(b["loc"], float) for k, b in data["bones"].items()}
FINGERS = ("Thumb", "Index", "Middle", "Ring", "Pinky")
COL = {"Thumb": "red", "Index": "orange", "Middle": "green", "Ring": "blue", "Pinky": "purple"}

# Rough centre lines (cm) in the hand frame: x toward the fingertips, y toward the real thumb. Refined below from the vertices.
SEED = {
    "Thumb": ((5.2, 5.2), (10.0, 9.2)),
    "Index": ((9.5, 2.9), (16.6, 3.5)),
    "Middle": ((10.0, 0.4), (17.2, 0.4)),
    "Ring": ((9.5, -2.2), (16.0, -2.7)),
    "Pinky": ((7.5, -4.6), (12.8, -5.5)),
}
# Joint positions as a fraction of wrist-to-fingertip distance along each finger's own line (knuckle, middle joint, end joint).
JOINT = {"Index": (0.50, 0.735, 0.875), "Middle": (0.49, 0.73, 0.87), "Ring": (0.49, 0.73, 0.87), "Pinky": (0.52, 0.745, 0.88)}


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def seg_dist(p, a, b):
    ab = b - a
    t = np.clip(((p - a) @ ab) / (ab @ ab), 0.0, 1.0)
    return np.linalg.norm(p - (a + t[:, None] * ab), axis=1)


def rotation(axis, deg):
    a = axis / np.linalg.norm(axis)
    c, s = np.cos(np.radians(deg)), np.sin(np.radians(deg))
    k = np.array([[0, -a[2], a[1]], [a[2], 0, -a[0]], [-a[1], a[0], 0]])
    return np.eye(3) + s * k + (1 - c) * (k @ k)


result = {"bones": {}, "weights": {}, "positions": {}}
fig = plt.figure(figsize=(20, 11))
for row, side in enumerate(("Left", "Right")):
    H = B[side + "Hand"]
    x = B[side + "HandMiddle1"] - H
    x /= np.linalg.norm(x)
    y = B[side + "HandPinky1"] - B[side + "HandIndex1"]      # old names: this points to the real thumb
    y -= x * (y @ x)
    y /= np.linalg.norm(y)
    palm = np.cross(x, y) * (-1.0 if side == "Left" else 1.0)  # out of the palm: the side the thumb and the relaxed fingers lean to
    M = np.stack([x, y, palm], 1)
    L = (V - H) @ M

    share = np.array([sum(w for b, w in q["w"].items() if b.startswith(side + "Hand")) for q in data["verts"]])
    own = np.where((share > 0.02) & (np.linalg.norm(V - H, axis=1) < 25))[0]
    P = L[own]

    # ---- centre lines ----
    lines = {}
    for name, (a, b) in SEED.items():
        a2, b2 = np.array(a, float), np.array(b, float)
        za = zb = None
        for _ in range(12):
            d2 = (b2 - a2) / np.linalg.norm(b2 - a2)
            rel = P[:, :2] - a2
            along = rel @ d2
            off = np.abs(rel @ np.array([-d2[1], d2[0]]))
            pick = (along > -0.3) & (along < np.linalg.norm(b2 - a2) + 1.6) & (off < 1.25)
            if name == "Thumb":
                pick &= P[:, 1] > 4.2
            q, t = P[pick], along[pick]
            # Mid-surface at each station, so uneven vertex density on one side does not pull the line off centre.
            st, cx, cz = [], [], []
            for lo in np.arange(t.min(), t.max(), 0.8):
                m = (t >= lo) & (t < lo + 0.8)
                if m.sum() >= 6:
                    side_off = (q[m][:, :2] - a2) @ np.array([-d2[1], d2[0]])
                    st.append(lo + 0.4)
                    cx.append((side_off.min() + side_off.max()) / 2)
                    cz.append((q[m][:, 2].min() + q[m][:, 2].max()) / 2)
            if len(st) < 3:
                break
            ky, kz = np.polyfit(st, cx, 1), np.polyfit(st, cz, 1)
            # The glove fingers are straight and nearly parallel. Skin from the web between two fingers can only shift a line, not swing it.
            seed_d = np.array(b, float) - np.array(a, float)
            now = np.degrees(np.arctan2(d2[1], d2[0]) - np.arctan2(seed_d[1], seed_d[0]))
            swing = np.clip(now + np.degrees(np.arctan(ky[0])), -4.0, 4.0) - now
            mid = float(np.mean(st))
            ky = np.array([np.tan(np.radians(swing)), np.polyval(ky, mid) - np.tan(np.radians(swing)) * mid])
            nrm = np.array([-d2[1], d2[0]])
            length = np.linalg.norm(b2 - a2)
            a2, b2 = a2 + nrm * np.polyval(ky, 0.0), a2 + d2 * length + nrm * np.polyval(ky, length)
            za, zb = np.polyval(kz, 0.0), np.polyval(kz, length)
        A, E = np.array([*a2, za]), np.array([*b2, zb])
        d = (E - A) / np.linalg.norm(E - A)
        near = seg_dist(P, A, E + d * 2.0) < 1.35
        tip = ((P[near] - A) @ d).max()
        lines[name] = (A, d, tip)

    joints = {}
    for name, (A, d, tip) in lines.items():
        T = A + d * tip
        if name == "Thumb":
            # base joint in the heel of the hand, then the knuckle and the end joint inside the free thumb
            total = np.linalg.norm(T - np.array([2.4, 2.6, T[2] * 0.45]))
            base = np.array([2.4, 2.6, T[2] * 0.45])
            joints[name] = [base, T - d * total * 0.52, T - d * total * 0.25]
        else:
            reach = T[0]
            joints[name] = [A + d * ((reach * f - A[0]) / d[0]) for f in JOINT[name]]
        joints[name].append(T)

    # ---- weights: which finger, then where along it ----
    names = list(FINGERS)
    D = np.stack([np.minimum.reduce([seg_dist(P, joints[n][k], joints[n][k + 1]) for k in range(3)]) for n in names], 1)
    W = np.zeros((len(own), 1 + 15))
    inv = 1.0 / np.maximum(D, 0.05) ** 6
    belong = inv / inv.sum(1, keepdims=True)
    for fi, n in enumerate(names):
        j = joints[n]
        dirs = [(j[k + 1] - j[k]) / np.linalg.norm(j[k + 1] - j[k]) for k in range(3)]
        s0 = (P - j[0]) @ dirs[0]
        s1 = (P - j[1]) @ ((dirs[0] + dirs[1]) / np.linalg.norm(dirs[0] + dirs[1]))
        s2 = (P - j[2]) @ ((dirs[1] + dirs[2]) / np.linalg.norm(dirs[1] + dirs[2]))
        root = smooth(-0.4, 3.0, s0) if n == "Thumb" else smooth(-1.1, 1.3, s0)
        reach = 1.0 - smooth(1.9, 3.3, D[:, fi]) if n == "Thumb" else 1.0
        w = belong[:, fi] * root * reach
        a, b = smooth(-0.75, 0.75, s1), smooth(-0.65, 0.65, s2)
        b = np.minimum(a, b)
        W[:, 1 + fi * 3] += w * (1 - a)
        W[:, 2 + fi * 3] += w * (a - b)
        W[:, 3 + fi * 3] += w * b
    W[:, 0] = np.maximum(0.0, 1.0 - W[:, 1:].sum(1))
    W /= W.sum(1, keepdims=True)

    bones = [side + "Hand"] + [f"{side}Hand{n}{k + 1}" for n in names for k in range(3)]
    for n in names:
        for k in range(3):
            result["bones"][f"{side}Hand{n}{k + 1}"] = (H + M @ joints[n][k]).tolist()
    for i, v in enumerate(own):
        new = {b: w for b, w in data["verts"][v]["w"].items() if not b.startswith(side + "Hand")}
        for b, w in zip(bones, W[i]):
            if w * share[v] > 0.004:
                new[b] = float(w * share[v])
        top = sorted(new.items(), key=lambda kv: -kv[1])[:8]
        total = sum(w for _, w in top)
        result["weights"][int(v)] = {b: w / total for b, w in top}
        result["positions"][int(v)] = V[v].tolist()

    print(side, "vertices", len(own))
    for n in names:
        j = joints[n]
        print("  %-6s reach from wrist %.1f  joints %s  segment lengths %s" % (n, np.linalg.norm(j[3]), [np.round(q, 1).tolist() for q in j[:3]],
              [round(float(np.linalg.norm(j[k + 1] - j[k])), 1) for k in range(3)]))

    # ---- preview: rest, and closed as on a grip ----
    def pose(curl):
        out = np.zeros_like(P)
        G = {0: (np.eye(3), np.zeros(3))}
        for fi, n in enumerate(names):
            R, t = np.eye(3), np.zeros(3)
            j = joints[n]
            d = (j[3] - j[0]) / np.linalg.norm(j[3] - j[0])
            hinge = np.cross(d, np.array([0.0, 0.0, 1.0])) if n != "Thumb" else np.cross(d, np.array([0.25, -0.75, 0.6]))
            for k in range(3):
                r = rotation(hinge, curl[n][k])
                pivot = R @ j[k] + t
                R = R @ (R.T @ rotation(R @ hinge, curl[n][k]) @ R)
                t = pivot - R @ j[k]
                G[1 + fi * 3 + k] = (R, t)
        for b, (R, t) in G.items():
            out += W[:, b:b + 1] * (P @ R.T + t)
        return out

    remap = -np.ones(len(V), int)
    remap[own] = np.arange(len(own))
    tri = remap[F]
    tri = tri[(tri >= 0).all(1)]
    label = W[:, 1:].reshape(-1, 5, 3).sum(2)
    rest = {n: (0, 0, 0) for n in names}
    grip = {n: (55, 70, 40) for n in names}
    grip["Thumb"] = (15, 25, 30)
    trig = dict(grip, Index=(15, 35, 20))
    views = ((rest, 90, -90, "rest, palm toward you"), (grip, 90, -90, "closed, palm toward you"), (grip, -90, 90, "closed, back of hand"), (trig, 15, 80, "trigger finger out, thumb side"))
    for v, (curl, el, az, title) in enumerate(views):
        ax = fig.add_subplot(2, 4, row * 4 + v + 1, projection="3d")
        S = pose(curl)
        T3 = S[tri]
        nn = np.cross(T3[:, 1] - T3[:, 0], T3[:, 2] - T3[:, 0])
        nn /= np.maximum(np.linalg.norm(nn, axis=1, keepdims=True), 1e-9)
        shade = 0.45 + 0.55 * np.abs(nn @ np.array([0.35, 0.45, 0.82]))
        base = np.full((len(tri), 3), 0.78)
        for fi, n in enumerate(names):
            m = label[tri].mean(1)[:, fi:fi + 1]
            base = base * (1 - m) + np.array(matplotlib.colors.to_rgb(COL[n])) * m
        ax.add_collection3d(Poly3DCollection(T3, facecolors=np.clip(base * shade[:, None], 0, 1), edgecolors="none", alpha=0.6 if curl is rest else 1.0))
        if curl is rest:
            for n in names:
                q = np.array([[0, 0, 0], *joints[n]])
                ax.plot(q[:, 0], q[:, 1], q[:, 2], "-o", color=COL[n], lw=2.5, ms=5, mec="k", zorder=10)
        c, r = np.array([8.0, 1.5, 1.0]), 6.6
        ax.set_xlim(c[0] - r, c[0] + r); ax.set_ylim(c[1] - r, c[1] + r); ax.set_zlim(c[2] - r, c[2] + r)
        ax.set_box_aspect((1, 1, 1)); ax.set_proj_type("ortho"); ax.view_init(el, az); ax.set_axis_off()
        ax.set_title(f"{side}: {title}", fontsize=10)

plt.tight_layout()
plt.savefig(PNG, dpi=80)
json.dump(result, open(OUT, "w"))
print("wrote", OUT, "bones", len(result["bones"]), "vertices", len(result["weights"]))
