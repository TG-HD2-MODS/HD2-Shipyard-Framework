#!/usr/bin/env python3
"""Makes and checks ships for the Shipyard mod. Needs Python 3.10+, numpy and Pillow.

  ship.py rooms <ship folder>               plain rooms from the folder's layout.json: models, solids, stations, lamps
  ship.py art <ship folder> <art folder>    modelled rooms instead: <room>.glb files, solids.json, textures
  ship.py shop <ship folder>                the ship's price and preview, from ship.txt and preview.png, as the menu reads them
  ship.py check <ship folder>               walks the ship: floor, walls, stations, hellpods, files
  ship.py pack <ship folder> <out folder>   checks it, then makes the zip HellForge installs

Metres, Z up, +Y to the bow. `rooms` and `art` rewrite only the part of ship.txt between the two marks.
"""
import json, math, re, shutil, struct, sys, zipfile
from collections import deque
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw

BEGIN, END = "# >>> rooms (written by ship.py)", "# <<< rooms"
T = 0.5             # thickness of walls, floors and ceilings
STATIONS = {"war_table", "armory", "ship_management", "control_center", "arcade", "deck_officer", "service_tech", "helm_1", "helm_2", "loadout"}
RENAMED = {"stratagem_loadout": "loadout"}
MATERIALS = {"Floor": (74, 78, 84), "Wall": (104, 110, 116), "Ceiling": (52, 55, 60), "Trim": (150, 122, 30), "Mark": (214, 176, 24)}


CURRENCIES = {"medals": 250, "requisition": 50000, "common-samples": 500, "rare-samples": 250, "super-samples": 100, "forge-credits": 1000000}  # the most one costs
TOKEN = 3608481516  # a requisition slip: what a price without a strike hands over. HellForge sells the same item twice only when it can be used up


class Bad(Exception):
    pass


# ---- plain rooms from a layout ----------------------------------------------------------------------------------

def cut(a0, a1, z0, z1, holes):
    """The rectangles left of a wall a0..a1 by z0..z1 once the holes (b0, b1, low, high) are taken out."""
    out, at = [], a0
    for b0, b1, low, high in sorted(holes):
        if b0 < at - 1e-6 or b1 > a1 + 1e-6:
            raise Bad(f"a door at {b0}..{b1} does not fit its wall {a0}..{a1}")
        out += [(at, b0, z0, z1), (b0, b1, z0, low), (b0, b1, high, z1)]
        at = b1
    out.append((at, a1, z0, z1))
    return [r for r in out if r[1] - r[0] > 1e-6 and r[3] - r[2] > 1e-6]


def build(layout):
    """{room: [(material, low, high, solid)]}, ramps [(room, from, to, y0, y1)]. Each door is a hole in both rooms' walls and a passage between."""
    rooms, parts = layout["rooms"], {}
    for name, r in rooms.items():
        x0, x1, y0, y1, z0 = r["x0"], r["x1"], r["y0"], r["y1"], r["floor"]
        z1 = z0 + r["height"]
        holes = {"x0": [], "x1": [], "y0": [], "y1": []}
        for d in layout.get("doors", []):
            if name not in (d["from"], d["to"]):
                continue
            along = "y" if d["wall_along"] == "x" else "x"  # the axis one walks through it
            side = min((along + "0", along + "1"), key=lambda s: abs(r[s] - d[along]))
            mid = d["x"] if along == "y" else d["y"]
            holes[side].append((mid - d["width"] / 2, mid + d["width"] / 2, d["floor"], d["floor"] + d["height"]))
        p = [("Floor", (x0 - T, y0 - T, z0 - T), (x1 + T, y1 + T, z0), 1), ("Ceiling", (x0 - T, y0 - T, z1), (x1 + T, y1 + T, z1 + T), 1)]
        for side in holes:
            for a, b, low, high in (cut(y0, y1, z0, z1, holes[side]) if side[0] == "x" else cut(x0, x1, z0, z1, holes[side])):
                e = r[side]
                w = (e - T, e) if side[1] == "0" else (e, e + T)
                p.append(("Wall", (w[0], a, low), (w[1], b, high), 1) if side[0] == "x" else ("Wall", (a, w[0], low), (b, w[1], high), 1))
        for x, y in r.get("columns", []):
            p.append(("Trim", (x - 0.6, y - 0.6, z0), (x + 0.6, y + 0.6, z1), 1))
        parts[name] = p
    for d in layout.get("doors", []):
        a, b = rooms[d["from"]], rooms[d["to"]]
        along = "y" if d["wall_along"] == "x" else "x"
        ends = sorted((min((a[along + "0"], a[along + "1"]), key=lambda v: abs(v - d[along])), min((b[along + "0"], b[along + "1"]), key=lambda v: abs(v - d[along]))))
        g0, g1 = ends[0] - T if ends[1] - ends[0] < 0.1 else ends[0], ends[1] + T if ends[1] - ends[0] < 0.1 else ends[1]
        mid = d["x"] if along == "y" else d["y"]
        c0, c1, z0, z1 = mid - d["width"] / 2, mid + d["width"] / 2, d["floor"], d["floor"] + d["height"]
        def put(material, side0, side1, low, high):
            lo, hi = ((side0, g0, low), (side1, g1, high)) if along == "y" else ((g0, side0, low), (g1, side1, high))
            parts[d["from"]].append((material, lo, hi, 1))
        put("Trim", c0 - T, c1 + T, z0 - T, z0)
        if ends[1] - ends[0] >= 0.1:
            put("Trim", c0 - T, c1 + T, z1, z1 + T)
            put("Trim", c0 - T, c0, z0, z1)
            put("Trim", c1, c1 + T, z0, z1)
    for b in layout.get("boxes", []):
        parts[b["room"]].append((b.get("material", "Trim"), tuple(b["low"]), tuple(b["high"]), b.get("solid", 1)))
    for m in list(layout.get("stations", {}).values()) + layout.get("hellpods", []):
        room = next((n for n, r in rooms.items() if r["x0"] <= m[0] <= r["x1"] and r["y0"] <= m[1] <= r["y1"]), None)
        if room is None:
            raise Bad(f"the place {m} is in no room")
        parts[room].append(("Mark", (m[0] - 1.6, m[1] - 1.6, m[2]), (m[0] + 1.6, m[1] + 1.6, m[2] + 0.02), 0))
    return parts


CORNERS = [((1, 0, 0), ((1, 0, 0), (1, 1, 0), (1, 1, 1), (1, 0, 1)), (1, 2)), ((-1, 0, 0), ((0, 1, 0), (0, 0, 0), (0, 0, 1), (0, 1, 1)), (1, 2)),
           ((0, 1, 0), ((1, 1, 0), (0, 1, 0), (0, 1, 1), (1, 1, 1)), (0, 2)), ((0, -1, 0), ((0, 0, 0), (1, 0, 0), (1, 0, 1), (0, 0, 1)), (0, 2)),
           ((0, 0, 1), ((0, 0, 1), (1, 0, 1), (1, 1, 1), (0, 1, 1)), (0, 1)), ((0, 0, -1), ((0, 1, 0), (1, 1, 0), (1, 0, 0), (0, 0, 0)), (0, 1))]


def faces(low, high, solid=None):
    """The six faces of a box: (normal, four corners, uv). With `solid` (a dict of a ramp) the box is turned by its yaw and pitch."""
    for n, corners, (u, v) in CORNERS:
        pts = np.array([[(low, high)[c[a]][a] for a in range(3)] for c in corners], float)
        uv = np.stack([pts[:, u] / 4, -pts[:, v] / 4], 1)
        n = np.array(n, float)
        if solid:
            m = turn(solid)
            pts, n = pts @ m + solid["center"], n @ m
        yield n, pts, uv


def turn(s):
    """Rows: a solid's own three axes in the ship."""
    y, p = math.radians(s.get("yaw", 0)), math.radians(s.get("pitch", 0))
    return np.array([[math.cos(y) * math.cos(p), math.sin(y) * math.cos(p), math.sin(p)], [-math.sin(y), math.cos(y), 0],
                     [-math.cos(y) * math.sin(p), -math.sin(y) * math.sin(p), math.cos(p)]])


def write_glb(path, parts, ramps):
    blob, views, accessors, prims, materials = bytearray(), [], [], [], []

    def add(a, target, kind, component, bounds=False):
        blob.extend(b"\0" * (-len(blob) % 4))
        views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": a.nbytes, "target": target})
        blob.extend(a.tobytes())
        acc = {"bufferView": len(views) - 1, "componentType": component, "count": len(a), "type": kind}
        if bounds:
            acc["min"], acc["max"] = a.min(0).tolist(), a.max(0).tolist()
        accessors.append(acc)
        return len(accessors) - 1

    for material in sorted({p[0] for p in parts} | ({"Trim"} if ramps else set())):
        pos, nrm, uvs, idx = [], [], [], []
        shapes = [faces(p[1], p[2]) for p in parts if p[0] == material]
        if material == "Trim":
            shapes += [faces([-h for h in r["half"]], r["half"], r) for r in ramps]
        for shape in shapes:
            for n, pts, uv in shape:
                base = len(pos)
                pos += [(x, z, -y) for x, y, z in pts]  # glTF has Y up
                nrm += [(n[0], n[2], -n[1])] * 4
                uvs += uv.tolist()
                idx += [base, base + 1, base + 2, base, base + 2, base + 3]
        if len(pos) > 65535:
            raise Bad(f"{path.name}: too many corners for one material")
        prims.append({"attributes": {"POSITION": add(np.array(pos, "<f4"), 34962, "VEC3", 5126, True), "NORMAL": add(np.array(nrm, "<f4"), 34962, "VEC3", 5126),
                                     "TEXCOORD_0": add(np.array(uvs, "<f4"), 34962, "VEC2", 5126)},
                      "indices": add(np.array(idx, "<u2"), 34963, "SCALAR", 5123), "material": len(materials)})
        materials.append({"name": material})
    blob.extend(b"\0" * (-len(blob) % 4))
    doc = {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"name": "body", "mesh": 0}], "meshes": [{"primitives": prims}],
           "materials": materials, "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": len(blob)}]}
    text = json.dumps(doc, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    path.write_bytes(struct.pack("<III", 0x46546C67, 2, 28 + len(text) + len(blob)) + struct.pack("<II", len(text), 0x4E4F534A) + text + struct.pack("<II", len(blob), 0x004E4942) + blob)


def plain_textures(folder):
    folder.mkdir(exist_ok=True)
    noise = np.random.default_rng(7).normal(0, 3, (512, 512, 1))
    for name, colour in MATERIALS.items():
        img = Image.new("RGB", (512, 512), colour)
        d = ImageDraw.Draw(img)
        dark, light = tuple(int(c * 0.62) for c in colour), tuple(min(255, int(c * 1.18)) for c in colour)
        step = 512 if name == "Mark" else 256
        for x in range(0, 512, step):
            for y in range(0, 512, step):
                d.rectangle((x, y, x + step - 1, y + step - 1), outline=dark, width=5)
                d.line((x + 6, y + 6, x + step - 7, y + 6), fill=light, width=2)
        a = np.clip(np.asarray(img, float) + noise, 0, 255).astype("uint8")
        Image.fromarray(a).save(folder / f"{name}_albedo.png")
        Image.new("RGB", (64, 64), (60, 150, 255) if name != "Floor" else (90, 120, 255)).save(folder / f"{name}_mra.png")
        Image.new("RGB", (64, 64), (128, 128, 255)).save(folder / f"{name}_normal.png")


def write_data(folder, space, models):
    """hellforge-data.json: every room's model, and the materials they use from textures/<material>_albedo, _mra and _normal."""
    used = sorted({m["name"] for g in models for m in glb(folder / "models" / f"{g}.glb").get("materials", [])})
    out = []
    for m in used:
        for kind, form in (("albedo", "bc1"), ("mra", "bc1"), ("normal", "bc5")):
            if not (folder / "textures" / f"{m}_{kind}.png").is_file():
                raise Bad(f"textures/{m}_{kind}.png is missing")
            out.append({"texture": f"textures/{m}_{kind}.png", "name": f"{space}/{m}_{kind}", "format": form})
        out.append({"type": "material", "copy": "0xCCCD68522D7E714E", "name": f"{space}/m_{m}",
                    "textures": {"0xAC652E43": f"{space}/{m}_albedo", "0x756F6FA6": f"{space}/{m}_mra", "0xCAED6CD6": f"{space}/{m}_normal"}})
    for g in models:
        names = [m["name"] for m in glb(folder / "models" / f"{g}.glb").get("materials", [])]
        out.append({"model": f"models/{g}.glb", "name": f"{space}/{g}", "materials": {n: f"{space}/m_{n}" for n in names}})
    out += [{"shader": "transparent", "name": f"{space}/glow_{g}", "dxbc": "glow/glow.dxbc", "mesh": {"obj": f"glow/{g}.obj", "yUp": False, "unitSpace": True}} for g in glows(folder)]
    lines = ",\n".join("        " + json.dumps(r) for r in out)
    (folder / "hellforge-data.json").write_text('{\n  "format": 1,\n  "patches": [\n    { "package": "%s/rooms", "load": "request", "resources": [\n%s\n    ] }\n  ]\n}\n' % (space, lines))


def glows(folder):
    """Rooms with a glow/<room>.obj: lamps, screens, holograms and glass, drawn by glow/glow.dxbc."""
    names = sorted(p.stem for p in (folder / "glow").glob("*.obj"))
    if names and not (folder / "glow" / "glow.dxbc").is_file():
        raise Bad("glow/glow.dxbc is missing")
    return names


def glb(path):
    b = path.read_bytes()
    if b[:4] != b"glTF":
        raise Bad(f"{path.name} is not a glb")
    return json.loads(b[20:20 + struct.unpack("<I", b[12:16])[0]])


def num(v):
    return f"{v:.3f}".rstrip("0").rstrip(".") if abs(v) > 5e-4 else "0"


def space_of(folder):
    m = re.search(r"^package\s+(\S+)/rooms\s*$", (folder / "ship.txt").read_text(), re.M)
    if not m:
        raise Bad("ship.txt needs a line like: package yourname/your_ship/rooms")
    return m.group(1)


def write_rooms(folder, models, solids, layout):
    space = space_of(folder)
    lines = [BEGIN] + [f"look {space}/{g}" for g in models] + [f"glow {space}/glow_{g}" for g in glows(folder)]
    for s in solids:
        values = s["center"] + s["half"] + ([s.get("yaw", 0), s.get("pitch", 0)] if s.get("yaw") or s.get("pitch") else [])
        lines.append("solid " + " ".join(num(float(v)) for v in values))
    for name, at in layout.get("stations", {}).items():
        name = RENAMED.get(name, name)
        if name == "spawn":
            lines.append("spawn " + " ".join(num(v) for v in at))
        elif name in STATIONS:
            lines.append(f"station {name} " + " ".join(num(v) for v in at))
        else:
            raise Bad(f"the station {name} is not known")
    lines += ["hellpod " + " ".join(num(v) for v in at) for at in layout.get("hellpods", [])]
    lines += ["lamp " + " ".join(num(v) for v in at[:3]) for at in layout.get("lamps", [])]
    text = (folder / "ship.txt").read_text()
    block = "\n".join(lines + [END])
    if BEGIN in text:
        text = text[:text.index(BEGIN)] + block + text[text.index(END) + len(END):]
    else:
        text = text.rstrip("\n") + "\n\n" + block + "\n"
    (folder / "ship.txt").write_text(text)
    write_data(folder, space, models)


def lamps_of(rooms, spacing=15.0):
    out = []
    for r in rooms.values():
        nx, ny = (max(1, round((r[k + "1"] - r[k + "0"]) / spacing)) for k in "xy")
        out += [[r["x0"] + (i + 0.5) * (r["x1"] - r["x0"]) / nx, r["y0"] + (j + 0.5) * (r["y1"] - r["y0"]) / ny, r["floor"] + min(r["height"] - 1.5, 9)] for i in range(nx) for j in range(ny)]
    return out


def rooms(folder):
    layout = json.loads((folder / "layout.json").read_text())
    parts = build(layout)
    ramps = layout.get("ramps", [])
    (folder / "models").mkdir(exist_ok=True)
    for old in (folder / "models").glob("*.glb"):
        old.unlink()
    solids = []
    for name, p in parts.items():
        mine = [r for r in ramps if r["room"] == name]
        write_glb(folder / "models" / f"{name}.glb", p, mine)
        solids += [{"center": [(a + b) / 2 for a, b in zip(low, high)], "half": [(b - a) / 2 for a, b in zip(low, high)]} for _, low, high, solid in p if solid] + mine
    plain_textures(folder / "textures")
    layout.setdefault("lamps", lamps_of(layout["rooms"]))
    write_rooms(folder, list(parts), solids, layout)
    print(f"{len(parts)} rooms, {len(solids)} solids, {len(layout['lamps'])} lamps")


def art(folder, source):
    layout = json.loads((folder / "layout.json").read_text())
    data = json.loads((source / "solids.json").read_text())
    models = sorted(p.stem for p in source.glob("*.glb"))
    if not models:
        raise Bad("the art folder has no .glb files")
    solids = [s for group in (data.values() if isinstance(data, dict) else [data]) for s in group]
    for where in ("models", "textures", "glow"):
        (folder / where).mkdir(exist_ok=True)
        for old in (folder / where).glob("*.*"):
            old.unlink()
    for g in models:
        shutil.copy(source / f"{g}.glb", folder / "models")
    for t in list(source.glob("*.png")) + list((source / "textures").glob("*.png")):
        shutil.copy(t, folder / "textures")
    for t in (source / "glow").glob("*.*"):
        shutil.copy(t, folder / "glow")
    if not any((folder / "glow").iterdir()):
        (folder / "glow").rmdir()
    if (source / "lamps.json").is_file():
        layout["lamps"] = json.loads((source / "lamps.json").read_text())
    layout.setdefault("lamps", lamps_of(layout["rooms"]))
    write_rooms(folder, models, solids, layout)
    print(f"{len(models)} models, {len(solids)} solids, {len(layout['lamps'])} lamps")


# ---- checks -------------------------------------------------------------------------------------------------------

def read_ship(folder):
    s = {"origin": [0, 0, 500], "looks": [], "glows": [], "solids": [], "lamps": [], "pods": [], "stations": {}, "table": None, "prices": [], "sold": [], "orbitals": []}
    for line in (folder / "ship.txt").read_text().splitlines():
        w = line.split("#")[0].split()
        if not w:
            continue
        if w[0] in ("origin", "spawn"):
            s[w[0]] = [float(v) for v in w[1:4]]
        elif w[0] in ("look", "glow"):
            s[w[0] + "s"].append(w[1])
        elif w[0] == "solid":
            v = [float(x) for x in w[1:]] + [0.0, 0.0]
            s["solids"].append({"center": v[:3], "half": v[3:6], "yaw": v[6], "pitch": v[7]})
        elif w[0] == "lamp":
            s["lamps"].append([float(v) for v in w[1:4]])
        elif w[0] == "table":
            if len(w) != 3 or not 1 <= float(w[1]) <= 6 or not 0.3 <= float(w[2]) <= 3:
                raise Bad(f"not understood: {line}")
            s["table"] = [float(v) for v in w[1:3]]
        elif w[0] == "hellpod":
            s["pods"].append([float(v) for v in w[1:4]])
        elif w[0] == "station":
            s["stations"][w[1]] = [float(v) for v in w[2:5]]
        elif w[0] in ("price", "sell"):
            if len(w) < 3 or w[1] not in CURRENCIES or not w[2].isdigit() or not 1 <= int(w[2]) <= CURRENCIES[w[1]] or len(w) > 4 or (w[0] == "sell" and len(w) < 4):
                raise Bad(f"not understood: {line}")
            s["prices" if w[0] == "price" else "sold"].append((w[1], int(w[2]), w[3] if len(w) > 3 else None))
        elif w[0] == "orbital":
            s["orbitals"].append(w[1])
    return s


def shop_of(ship, manifest, art):
    """The hellforge-warbonds.json that sells the ship: an item for each currency of its price, then the strikes sold on their own."""
    items, taken = [], set()
    for kind, (currency, cost, strike) in [("price", p) for p in ship["prices"]] + [("sell", p) for p in ship["sold"]]:
        key = f"price-{currency}" if kind == "price" else f"sell-{strike}"
        if key in taken or (strike and strike in taken):
            raise Bad(f"{key}: a price has each currency once, and a strike is sold once")
        if strike and strike not in ship["orbitals"]:
            raise Bad(f"{key}: ship.txt makes no strike {strike}")
        taken |= {key, strike} - {None}
        what = {"stratagem": f"{manifest['id']}/{strike}", "mod": "tg.shipyard", "size": [1, 2]} if strike else {"mixId": TOKEN}
        items.append({**what, "key": key, "cost": cost, "currency": currency})
    if not items:
        return None
    if len(items) > 5:
        raise Bad("a ship sells five things at most: its price's currencies and its strikes")
    page = {"key": "ship", "name": manifest["name"], "currency": items[0]["currency"], "pages": [{"items": items}]}
    if art:
        page["art"] = {"image": "card.png"}
    return {"format": 1, "warbonds": [page]}


def shop(folder):
    manifest = json.loads((folder / "hellforge-mod.json").read_text())
    made = shop_of(read_ship(folder), manifest, (folder / "card.png").is_file()) if (folder / "ship.txt").is_file() else None
    if made:
        (folder / "hellforge-warbonds.json").write_text(json.dumps(made, indent=2) + "\n")
    else:
        (folder / "hellforge-warbonds.json").unlink(missing_ok=True)
    if (folder / "preview.png").is_file():
        picture = Image.open(folder / "preview.png").convert("RGBA")
        picture.thumbnail((1400, 500), Image.LANCZOS)
        (folder / "preview.img").write_bytes(b"YIMG" + struct.pack("<II", *picture.size) + picture.tobytes())


CELL, STEP, HEAD = 0.5, 0.55, 1.9  # a grid cell, the highest step up, a Helldiver's height


def columns(solids):
    """For every grid cell, the heights each solid fills there: {(i, j): [(low, high)]}."""
    grid = {}
    for s in solids:
        m, c, h = turn(s), np.array(s["center"]), np.array(s["half"])
        reach = np.abs(m.T) @ h
        lo, hi = np.floor((c - reach)[:2] / CELL).astype(int), np.ceil((c + reach)[:2] / CELL).astype(int)
        i, j = np.meshgrid(np.arange(lo[0], hi[0] + 1), np.arange(lo[1], hi[1] + 1), indexing="ij")
        x, y = i * CELL + CELL / 2 - c[0], j * CELL + CELL / 2 - c[1]
        # where the upright line through (x, y) is inside the box: |(x, y, z) . axis| <= half for all three axes
        low, high = np.full(x.shape, -1e9), np.full(x.shape, 1e9)
        for k in range(3):
            flat, up = x * m[k, 0] + y * m[k, 1], m[k, 2]
            if abs(up) < 1e-9:
                low = np.where(np.abs(flat) <= h[k] + 1e-6, low, 1e9)
                continue
            a, b = (-h[k] - flat) / up, (h[k] - flat) / up
            low, high = np.maximum(low, np.minimum(a, b)), np.minimum(high, np.maximum(a, b))
        for a, b, l, t in zip(i[low < high].tolist(), j[low < high].tolist(), low[low < high].tolist(), high[low < high].tolist()):
            grid.setdefault((a, b), []).append((l + c[2], t + c[2]))
    return grid


def walk(ship):
    """Where a Helldiver can get to from the spawn. Raises Bad where one could step out of the ship."""
    grid = columns(ship["solids"])
    cell = lambda p: (math.floor(p[0] / CELL), math.floor(p[1] / CELL))

    def stand(at, z):
        """The floor one stands on after stepping from height z into a cell: a height, None (blocked) or -inf (nothing there)."""
        here = grid.get(at, ())
        tops = [t for _, t in here if t <= z + STEP and not any(l < t + HEAD and h > t + 0.02 for l, h in here)]
        blocked = any(l < z + HEAD and h > z + STEP for l, h in here)
        if blocked:
            return None
        return max(tops) if tops else -math.inf

    first = cell(ship["spawn"])
    z = stand(first, ship["spawn"][2])
    if z is None or z < ship["spawn"][2] - 0.6:
        raise Bad("nobody can stand on the spawn")
    seen, todo = {(first, round(z, 1))}, deque([(first, z)])
    reached = {}
    while todo:
        at, z = todo.popleft()
        reached.setdefault(at, []).append(z)
        for d in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            to = (at[0] + d[0], at[1] + d[1])
            t = stand(to, z)
            if t is None:
                continue
            if t == -math.inf:
                raise Bad(f"one can walk out of the ship at {to[0] * CELL:.1f}, {to[1] * CELL:.1f}, height {z:.1f}")
            if (to, round(t, 1)) not in seen:
                seen.add((to, round(t, 1)))
                todo.append((to, t))
    if ship["table"] and "war_table" in ship["stations"]:  # the middle of a large war table is not to be stood on, but its rim is to be reached
        x, y, z0 = ship["stations"]["war_table"]
        rim = 1.9 * ship["table"][0]
        if not any(math.hypot((a + 0.5) * CELL - x, (b + 0.5) * CELL - y) < rim and any(abs(z - z0) < 0.6 for z in zs) for (a, b), zs in reached.items()):
            raise Bad("war_table cannot be reached on foot from the spawn")
    for what, p in list((k, v) for k, v in ship["stations"].items() if k != "war_table" or not ship["table"]) + [(f"hellpod {i + 1}", p) for i, p in enumerate(ship["pods"])]:
        if not any(abs(z - p[2]) < 0.6 for z in reached.get(cell(p), ())):
            raise Bad(f"{what} cannot be reached on foot from the spawn")
    return len(reached) * CELL * CELL


def check(folder):
    ship, manifest = read_ship(folder), json.loads((folder / "hellforge-mod.json").read_text())
    data = json.loads((folder / "hellforge-data.json").read_text())
    made = {r["name"]: r for p in data["patches"] for r in p["resources"] if "name" in r}
    for r in made.values():
        for f in [r[k] for k in ("model", "texture", "dxbc") if k in r] + ([r["mesh"]["obj"]] if "mesh" in r else []):
            if not (folder / f).is_file():
                raise Bad(f"{f} is missing")
    for u in ship["looks"] + ship["glows"]:
        if u not in made:
            raise Bad(f"ship.txt looks for {u}, which hellforge-data.json does not make")
    for u, r in made.items():
        if "model" not in r:
            continue
        doc = glb(folder / r["model"])
        names = [n.get("name") for n in doc["nodes"]]
        if "body" not in names or len(set(names)) != len(names):
            raise Bad(f"{r['model']}: it needs a node named body, and no two nodes of one name")
        corners = sum(doc["accessors"][p["attributes"]["POSITION"]]["count"] for m in doc["meshes"] for p in m["primitives"])
        if corners > 1_200_000 or len(doc.get("materials", [])) > 64:
            raise Bad(f"{r['model']}: {corners} corners and {len(doc.get('materials', []))} materials are too many")
        if set(m["name"] for m in doc.get("materials", [])) - set(r["materials"]):
            raise Bad(f"{r['model']}: a material of it is not in hellforge-data.json")
    for s in ship["solids"]:
        if min(s["half"]) < 0.2499:
            raise Bad(f"the solid at {s['center']} is thinner than half a metre: a Helldiver could be pushed through")
        far = math.dist((0, 0, 0), [a + b for a, b in zip(ship["origin"], s["center"])]) + max(s["half"])
        if far > 1800:
            raise Bad(f"the solid at {s['center']} reaches {far:.0f} m from the world's middle, 1800 is the most")
    if len(ship["solids"]) > 1024 or len(ship["looks"]) > 96 or len(ship["glows"]) > 96 or len(ship["lamps"]) > 256 or len(ship["pods"]) > 8:
        raise Bad("too many solids, looks, glows, lamps or hellpods")
    warbond = folder / "hellforge-warbonds.json"
    if shop_of(ship, manifest, (folder / "card.png").is_file()) != (json.loads(warbond.read_text()) if warbond.is_file() else None):
        raise Bad("the price in ship.txt is not the one on sale: run ship.py shop")
    if (folder / "preview.png").is_file() != (folder / "preview.img").is_file():
        raise Bad("the preview the menu shows is not made: run ship.py shop")
    print(f"{manifest['name']}: {walk(ship):.0f} square metres to walk on, {len(ship['stations'])} stations and {len(ship['pods'])} hellpods in reach")


def pack(folder, out):
    if (folder / "ship.txt").is_file():  # Shipyard itself has none
        check(folder)
    manifest = json.loads((folder / "hellforge-mod.json").read_text())
    out.mkdir(parents=True, exist_ok=True)
    build = re.search(r"Build (\d+)", (folder / "README.md").read_text()).group(1)
    target = out / f"{folder.name}-pre-release-build-{build}.zip"
    skip = {"layout.json", "preview.png"}
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as z:
        for p in sorted(folder.rglob("*")):
            if p.is_file() and p.name not in skip and "src" not in p.relative_to(folder).parts:
                info = zipfile.ZipInfo(f"{manifest['id']}/{p.relative_to(folder).as_posix()}", (2026, 1, 1, 0, 0, 0))
                info.compress_type = zipfile.ZIP_DEFLATED
                z.writestr(info, p.read_bytes())
    print(target)


if __name__ == "__main__":
    commands = {"rooms": (rooms, 1), "art": (art, 2), "shop": (shop, 1), "check": (check, 1), "pack": (pack, 2)}
    if len(sys.argv) < 2 or sys.argv[1] not in commands or len(sys.argv) != 2 + commands[sys.argv[1]][1]:
        sys.exit(__doc__)
    try:
        commands[sys.argv[1]][0](*(Path(a) for a in sys.argv[2:]))
    except Bad as e:
        sys.exit(f"NOT GOOD: {e}")
