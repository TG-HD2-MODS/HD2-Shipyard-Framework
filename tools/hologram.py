#!/usr/bin/env python3
"""Draws a ship as the menu's teal hologram, for its preview.png. Needs numpy and Pillow.

  hologram.py <model.glb> <out.png> [turn] [tilt]    a model in the game's own axes for glb files (Y up)
  hologram.py super-destroyer <out.png>              the plain one Shipyard shows for the game's own ship

turn and tilt are the camera's, in degrees (default 118 and 17). Parts whose material is named Ceiling are left out, so that
plain rooms can be looked into from above.
"""
import json, struct, sys
import numpy as np
from PIL import Image, ImageFilter

W, H, FINE = 1400, 500, 2
KIND = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}


def triangles(path):
    b = open(path, "rb").read()
    n = struct.unpack("<I", b[12:16])[0]
    doc, blob = json.loads(b[20:20 + n]), b[28 + n:]

    def read(i, width):
        a = doc["accessors"][i]
        v = doc["bufferViews"][a["bufferView"]]
        kind = np.dtype(KIND[a["componentType"]])
        start, step = v.get("byteOffset", 0) + a.get("byteOffset", 0), v.get("byteStride", kind.itemsize * width)
        raw = np.ndarray((a["count"], width), kind, blob, start, (step, kind.itemsize))
        return raw.copy()
    out = []
    for m in doc["meshes"]:
        for p in m["primitives"]:
            if "material" in p and doc["materials"][p["material"]].get("name") == "Ceiling":
                continue
            out.append(read(p["attributes"]["POSITION"], 3)[read(p["indices"], 1)[:, 0].astype(int)].reshape(-1, 3, 3))
    return np.concatenate(out).astype(np.float64)


def block(x, y, z, front=None):
    """A box from its three ranges; front: how wide and high it still is at its bow end (max z), as shares."""
    c = np.array([[a, b, d] for d in z for b in y for a in x], float)
    if front:
        mid = np.array([sum(x) / 2, sum(y) / 2])
        c[4:, :2] = mid + (c[4:, :2] - mid) * front
    quads = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    return np.array([[c[q[0]], c[q[i]], c[q[i + 1]]] for q in quads for i in (1, 2)])


def super_destroyer():
    """A plain likeness of the game's own ship, from boxes: a tall stern with slanted plates, and two long walls that stick out ahead."""
    def pair(x, y, z, front=None):
        return [block(tuple(sorted((s * x[0], s * x[1]))), y, z, front) for s in (-1, 1)]
    parts = [block((-17, 17), (-9, 13), (-150, -60)), block((-14, 14), (-8, 11), (-60, 40)), block((-9, 9), (-5, 8), (40, 112)),       # hull
             block((-15, 15), (13, 17), (-140, -66), (0.8, 0.6)), block((-10, 10), (17, 20), (-128, -84)), block((-6, 6), (11, 13.5), (-60, 60)),
             block((-13, 13), (-15, -9), (-112, 6), (0.75, 1)), block((-9, 9), (-19, -15), (-90, -24), (0.8, 1))]                       # belly
    parts += pair((9, 15), (-7, 9), (30, 160)) + pair((14, 16.5), (3, 6), (-60, 158)) + pair((8, 16), (9, 10.5), (36, 150))             # the walls ahead
    parts += pair((17, 27), (-5, 11), (-152, -82), (0.9, 0.85)) + pair((14, 25), (-6, 7), (-76, -8), (0.8, 0.8)) + pair((25, 26.5), (0, 3), (-70, -16))
    parts += pair((14, 19), (-4, 5), (-8, 22), (0.8, 0.6))
    for s in (-1, 1):                                                                                                                 # slanted plates at the stern
        c = np.array([(s * 20, -5, -158), (s * 20, -5, -92), (s * 38, -21, -104), (s * 38, -21, -150)], float)
        d = c + (s * 1.5, 1.5, 0)
        for q in (c, d, (c[0], c[1], d[1], d[0]), (c[2], c[3], d[3], d[2]), (c[1], c[2], d[2], d[1]), (c[3], c[0], d[0], d[3])):
            parts.append(np.array([[q[0], q[1], q[2]], [q[0], q[2], q[3]]]))
    for z in range(-54, 26, 16):
        parts += pair((8, 12), (11, 13), (z, z + 9))
    for z in (-62, -46, -30):                                                                                                         # windows along the side
        parts += pair((25, 25.8), (-4, -1.5), (z, z + 11))
    for z in range(44, 146, 17):
        parts += pair((15, 15.8), (-5, 1), (z, z + 11))
    parts += [block((-5, 5), (13, 16), (-52, -38)), block((-3, 3), (13, 15), (-28, -16)), block((-0.5, 0.5), (20, 31), (-122, -121)), block((-5.5, -4.5), (20, 27), (-108, -107))]
    parts += pair((5, 11), (-7, 1), (-158, -150)) + [block((-7, 7), (3, 10), (-157, -150))]                                             # engines
    parts += [block((-1.2, 1.2), (-12, -8), (z, z + 14)) for z in (26, 48)]
    return np.concatenate(parts) * (1, 1, -1)  # the bow at -z, as in glb files


def draw(tri, turn, tilt):
    a, e = np.radians(turn), np.radians(tilt)
    away = np.array([np.sin(a) * np.cos(e), np.sin(e), np.cos(a) * np.cos(e)])  # from the ship to the camera
    side = np.cross([0, 1, 0], away)
    side /= np.linalg.norm(side)
    up = np.cross(away, side)
    mid = (tri.min((0, 1)) + tri.max((0, 1))) / 2
    span = np.ptp(tri.reshape(-1, 3), 0).max()
    p = (tri - mid) / span
    p = np.stack([p @ side, p @ up, p @ away], -1)
    p[..., :2] /= (1 - 0.45 * p[..., 2:])                                       # a little perspective
    w, h = W * FINE, H * FINE
    lo, hi = p[..., :2].min((0, 1)), p[..., :2].max((0, 1))
    k = min(w * 0.92 / (hi[0] - lo[0]), h * 0.86 / (hi[1] - lo[1]))
    p[..., 0] = (p[..., 0] - (lo[0] + hi[0]) / 2) * k + w / 2
    p[..., 1] = h / 2 - (p[..., 1] - (lo[1] + hi[1]) / 2) * k
    n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    size = np.linalg.norm(n, axis=1)
    ok = size > 1e-9
    p, n = p[ok], n[ok] / size[ok, None]
    # every triangle becomes a grid of points under a pixel apart; the nearest wins its pixel
    depth, face = np.full(w * h, -np.inf), np.full(w * h, -1)
    long = np.maximum.reduce([np.abs(p[:, i, :2] - p[:, j, :2]).max(1) for i, j in ((0, 1), (1, 2), (0, 2))])
    steps = np.ceil(long * 1.3).astype(int) + 1
    order = np.argsort(steps)
    start = 0
    while start < len(order):
        s = steps[order[start]]
        s = max(s, min(int(s * 1.25) + 1, steps.max()))
        end = np.searchsorted(steps[order], s, "right")
        i, j = np.meshgrid(np.arange(s + 1), np.arange(s + 1), indexing="ij")
        keep = i + j <= s
        b = np.stack([i[keep], j[keep], s - i[keep] - j[keep]], -1) / s
        for at in range(start, end, max(1, 4_000_000 // len(b))):
            t = order[at:min(end, at + max(1, 4_000_000 // len(b)))]
            q = np.einsum("bc,tcd->tbd", b, p[t])
            pix = q[..., 1].astype(int).clip(0, h - 1) * w + q[..., 0].astype(int).clip(0, w - 1)
            z, f = q[..., 2].ravel(), np.repeat(t, len(b))
            pix = pix.ravel()
            o = np.argsort(z)                                                  # the last written is the nearest
            best = np.full(w * h, -1)
            best[pix[o]] = o
            hit = np.nonzero(best >= 0)[0]
            hit = hit[z[best[hit]] > depth[hit]]
            depth[hit], face[hit] = z[best[hit]], f[best[hit]]
        start = end
    depth, face = depth.reshape(h, w), face.reshape(h, w)
    seen = face >= 0
    normal = np.where(seen[..., None], n[face], 0)
    d = np.where(seen, depth, depth[seen].min() - 0.5)
    line = np.zeros((h, w))
    for axis in (0, 1):
        near = np.roll(normal, 1, axis)
        line = np.maximum(line, np.clip(1 - np.abs((normal * near).sum(-1)), 0, 1) * (seen & np.roll(seen, 1, axis)))
        line = np.maximum(line, np.clip((np.abs(d - np.roll(d, 1, axis)) - 0.006) * 60, 0, 1))
    n_up, across = normal[..., 1], np.abs(normal @ side)
    light = np.clip(normal @ (np.array([0.0, 0.9, 0.0]) + away * 0.25), 0, 1)
    fill = np.where(seen, 0.18 + 0.16 * across + 0.74 * light ** 2 + 0.12 * (n_up < -0.3), 0)  # see-through sides, bright decks, as the game's
    glow = np.asarray(Image.fromarray((line * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(5)), float) / 255
    alpha = np.clip(fill + 0.55 * line + 0.18 * glow, 0, 0.96)
    shade = np.where(seen, 0.62 + 0.38 * np.maximum(light, line), 1)[..., None]
    rgb = np.array([124, 214, 222]) * shade
    out = Image.fromarray(np.concatenate([rgb, alpha[..., None] * 255], -1).astype(np.uint8), "RGBA")
    return out.resize((W, H), Image.LANCZOS)


if __name__ == "__main__":
    if len(sys.argv) not in (3, 5):
        sys.exit(__doc__)
    angles = [float(v) for v in sys.argv[3:]] or [118, 17]
    draw(super_destroyer() if sys.argv[1] == "super-destroyer" else triangles(sys.argv[1]), *angles).save(sys.argv[2])
