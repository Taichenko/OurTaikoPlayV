"""World mode's hall for the spike (main.c): counts what upstream has, and packs what the spike draws.

    python convert.py <Assets/OurTaiko of OurTaikoPlay> [<world.bin to write>] [--preview <folder>]

Without a file to write it only counts. Meshes are read from Unity's YAML, people from glb. Everything is in Unity's
space: metres, x right, y up, z forward, left-handed; pictures' v runs down, as GXM reads them.
"""
import io
import json
import re
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

FORMATS = {0: ("f4", 4), 1: ("f2", 2), 2: ("u1", 1), 3: ("i1", 1), 4: ("u2", 2), 5: ("i2", 2)}
NAMES = ["pos", "normal", "tangent", "color", "uv0", "uv1", "uv2", "uv3"]
GAMMA = 2.2
np.seterr(all="ignore")  # macOS's BLAS raises flags in matmul that mean nothing


def unity_mesh(path):
    s = path.read_text()
    n = int(re.search(r"m_VertexCount: (\d+)", s).group(1))
    index = bytes.fromhex(re.search(r"m_IndexBuffer: ([0-9a-f]+)", s).group(1))
    raw = bytes.fromhex(re.search(r"_typelessdata: ([0-9a-f]+)", s).group(1))
    channels = [tuple(map(int, m)) for m in re.findall(r"- stream: (\d+)\n\s+offset: (\d+)\n\s+format: (\d+)\n\s+dimension: (\d+)", s)]
    stride = max(o + FORMATS[f][1] * (d & 15) for st, o, f, d in channels if d & 15)
    assert all(st == 0 for st, _, _, _ in channels) and stride * n <= len(raw)
    out = {"tris": np.frombuffer(index, "<u2" if "m_IndexFormat: 0" in s else "<u4").reshape(-1, 3), "stride": stride}
    for name, (_, o, f, d) in zip(NAMES, channels):
        if d & 15:
            v = np.ndarray((n, d & 15), "<" + FORMATS[f][0], raw, o, (stride, FORMATS[f][1])).astype("f4")
            out[name] = v / 255 if f == 2 else v
    return out


def glb(path):
    b = path.read_bytes()
    n = struct.unpack_from("<I", b, 12)[0]
    j, data = json.loads(b[20:20 + n]), b[28 + n:]
    kinds = {5120: "i1", 5121: "u1", 5122: "i2", 5123: "u2", 5125: "u4", 5126: "f4"}
    sizes = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}

    def read(i):
        a = j["accessors"][i]
        v = j["bufferViews"][a["bufferView"]]
        t, c = np.dtype("<" + kinds[a["componentType"]]), sizes[a["type"]]
        at = v.get("byteOffset", 0) + a.get("byteOffset", 0)
        return np.ndarray((a["count"], c), t, data, at, (v.get("byteStride", t.itemsize * c), t.itemsize)).copy()

    def picture(i):
        v = j["bufferViews"][j["images"][i]["bufferView"]]
        return Image.open(io.BytesIO(data[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]]))
    return j, read, picture


def count(root):
    print("meshes: file, triangles, corners, bytes a corner")
    for name in ["Hall/Hall", "Hall/HallHaze", "Cabinet/Cabinet", "Cabinet/CabinetFar", "Cabinet/CabinetScreen"]:
        m = unity_mesh(root / "World" / (name + ".asset"))
        print(f"  {name}.asset {len(m['tris'])} {len(m['pos'])} {m['stride']}")
    print("people: file, triangles, corners, parts, joints, pictures")
    for name in ["player.glb", "player_low.glb"]:
        j, _, picture = glb(root / "Resources/World" / name)
        parts = [p for m in j["meshes"] for p in m["primitives"]]
        tris = sum(j["accessors"][p["indices"]]["count"] // 3 for p in parts)
        corners = sum(j["accessors"][p["attributes"]["POSITION"]]["count"] for p in parts)
        print(f"  {name} {tris} {corners} {len(parts)} {len(j['skins'][0]['joints'])}",
              ", ".join(f"{i.get('name')} {picture(k).size[0]}x{picture(k).size[1]}" for k, i in enumerate(j["images"])))
    print("pictures: file, size")
    for name in ["Hall/hall_atlas.png", "Hall/hall_light.png", "Cabinet/cabinet.png"]:
        print("  " + name, Image.open(root / "World" / name).size)


# ---------------------------------------------------------------- the pack: named parts of one file

parts = []


def put(name, data, a=0, b=0):
    data = data.tobytes() if isinstance(data, np.ndarray) else data
    parts.append((name, data, a, b))
    print(f"  {name:14} {len(data):9} bytes {a} {b}")


def write(path):
    at = 16 + 32 * len(parts)
    head, body = struct.pack("<4sIII", b"OTWS", len(parts), 0, 0), b""
    for name, data, a, b in parts:
        pad = -(at + len(body)) % 16
        body += bytes(pad)
        head += struct.pack("<16sIIII", name.encode(), at + len(body), len(data), a, b)
        body += data
    path.write_bytes(head + body)
    print(f"{path}: {len(head) + len(body)} bytes")


def twiddled(side):
    """For a square of side x side, which of a picture's cells comes at each place in GXM's order: y in the lowest bit."""
    k = np.arange(side * side)
    x = np.zeros_like(k)
    y = np.zeros_like(k)
    for bit in range(side.bit_length()):
        y |= (k >> (2 * bit) & 1) << bit
        x |= (k >> (2 * bit + 1) & 1) << bit
    return y * side + x


def bc1(image, mipmaps):
    """Square, a power of two; 4 bits a pixel; the smallest step is 4 pixels wide."""
    out, steps = b"", 0
    while True:
        side = image.size[0]
        f = io.BytesIO()
        image.convert("RGB").save(f, "DDS", pixel_format="DXT1")
        blocks = np.frombuffer(f.getvalue()[128:], "<u8")
        assert len(blocks) == (side // 4) ** 2
        out += blocks[twiddled(side // 4)].tobytes()
        steps += 1
        if not mipmaps or side == 4:
            return out, steps
        image = image.resize((side // 2, side // 2), Image.BOX)


def put_bc1(name, image, mipmaps=True):
    data, steps = bc1(image, mipmaps)
    put(name, data, image.size[0], steps)


def norm16(v):
    return np.clip(np.rint(v * 65535), 0, 65535).astype("<u2")


def flipped(uv):
    return np.stack([uv[:, 0], 1 - uv[:, 1]], 1)


def to_linear(v):
    return np.where(v <= 0.04045, v / 12.92, ((v + 0.055) / 1.055) ** 2.4)


def bake(m, atlas, light, side):
    """What the light picture's texels are to be. All that Hall.shader does but its polish is worked out here, by the
    second set of coordinates, which no two triangles share: the light with the corners' tint and own shine in it, and
    the finished surface for the hall in one layer. Gamma's rule for products lets both be mixed as they are stored."""
    uv, at = flipped(m["uv0"]), flipped(m["uv1"]) * side - 0.5
    tint = to_linear(m["color"][:, :3])
    shine = m["color"][:, 3:4]
    lit = np.asarray(light.convert("RGB"), "f4") / 255
    own = np.zeros((side, side, 3), "f4")
    where = np.zeros((side, side, 2), "f4")
    much = np.zeros((side, side), "f4")
    seen = np.full((side, side), -9.0, "f4")
    for t in m["tris"]:
        p = at[t]
        lo = np.maximum(np.floor(p.min(0)).astype(int) - 2, 0)
        hi = np.minimum(np.ceil(p.max(0)).astype(int) + 3, side)
        d = (p[1, 0] - p[0, 0]) * (p[2, 1] - p[0, 1]) - (p[2, 0] - p[0, 0]) * (p[1, 1] - p[0, 1])
        if abs(d) < 1e-9 or (hi <= lo).any():
            continue
        y, x = np.mgrid[lo[1]:hi[1], lo[0]:hi[0]]
        b = ((x - p[0, 0]) * (p[2, 1] - p[0, 1]) - (p[2, 0] - p[0, 0]) * (y - p[0, 1])) / d
        c = ((p[1, 0] - p[0, 0]) * (y - p[0, 1]) - (x - p[0, 0]) * (p[1, 1] - p[0, 1])) / d
        # How far inside, in texels: the seams get two texels more, from the nearest triangle.
        edge = [np.linalg.norm(p[2] - p[0]), np.linalg.norm(p[1] - p[0]), np.linalg.norm(p[2] - p[1])]
        size = abs(d)
        inside = np.minimum(np.minimum(b * size / max(edge[0], 1e-6), c * size / max(edge[1], 1e-6)), (1 - b - c) * size / max(edge[2], 1e-6))
        box = np.s_[lo[1]:hi[1], lo[0]:hi[0]]
        better = (inside > -2.2) & (np.minimum(inside, 0) > seen[box])
        if not better.any():
            continue
        seen[box][better] = np.minimum(inside, 0)[better]
        w = np.stack([1 - b - c, b, c], -1)[better]
        own[box][better] = w @ tint[t]
        where[box][better] = w @ uv[t]
        much[box][better] = (w @ shine[t])[:, 0]
    own = np.clip(own, 0, 1)
    much = np.clip(much, 0, 1)[..., None]
    factor = own * (lit * lit * 4 * (1 - much) + 1.35 * much)
    a = np.asarray(atlas.convert("RGB"), "f4") / 255
    u = np.clip(where[..., 0] * a.shape[1] - 0.5, 0, a.shape[1] - 1.001)
    v = np.clip(where[..., 1] * a.shape[0] - 0.5, 0, a.shape[0] - 1.001)
    x0, y0 = u.astype(int), v.astype(int)
    fx, fy = (u - x0)[..., None], (v - y0)[..., None]
    surface = (a[y0, x0] * (1 - fx) + a[y0, x0 + 1] * fx) * (1 - fy) + (a[y0 + 1, x0] * (1 - fx) + a[y0 + 1, x0 + 1] * fx) * fy
    return factor, surface


def encoded(light):
    """A factor of light as it multiplies what is stored; the GPU doubles it (dst * src + src * dst), so 4.59 is the most."""
    return np.clip(np.maximum(light, 0) ** (1 / GAMMA) / 2, 0, 1)


def image_of(v):
    return Image.fromarray(np.rint(np.clip(v, 0, 1) * 255).astype("u1"))


# WorldSceneAssets.cs, SetUp: the ambient trilight and the one directional light. Unity's ambient probe spreads the
# three more smoothly than this; for the spike's pictures it does.
SKY, SIDE, GROUND = (to_linear(np.array(c)) for c in ([1, 0.84, 0.76], [0.62, 0.51, 0.62], [0.34, 0.22, 0.27]))
SUN = to_linear(np.array([1, 0.87, 0.72]))


def sun_way():
    a, b = np.radians(50), np.radians(18)
    return -np.array([np.sin(b) * np.cos(a), -np.sin(a), np.cos(b) * np.cos(a)])


def hall_light(normal):
    up = normal[:, 1:2]
    around = np.where(up > 0, SIDE + (SKY - SIDE) * up, SIDE + (GROUND - SIDE) * -up)
    return around + SUN * np.clip(normal @ sun_way()[:, None] * 0.7 + 0.3, 0, 1)


def chunks(m, cells=(6, 2, 4)):
    """The hall's triangles by where they are, so that what is behind the eye need not be gone through."""
    middle = m["pos"][m["tris"]].mean(1)
    lo, hi = m["pos"].min(0), m["pos"].max(0)
    cell = np.minimum(((middle - lo) / (hi - lo) * cells).astype(int), np.array(cells) - 1)
    key = cell[:, 0] + cells[0] * (cell[:, 1] + cells[1] * cell[:, 2])
    order = np.argsort(key, kind="stable")
    tris, key = m["tris"][order], key[order]
    out = []
    for k in np.unique(key):
        of = np.flatnonzero(key == k)
        p = m["pos"][tris[of]].reshape(-1, 3)
        out.append(struct.pack("<6f2I", *p.min(0), *p.max(0), of[0] * 3, len(of) * 3))
    return tris, b"".join(out), len(out)


def positions(p):
    """Three numbers of 16 bits and nothing, each -1 to 1 of ten metres (hall) or two (cabinet)."""
    span = 10 if np.abs(p).max() > 2.5 else 2.5
    return np.concatenate([np.rint(p / span * 32767), np.zeros((len(p), 1))], 1).astype("<i2"), span


def haze(m):
    """Its plates: four corners each. The falloff of Hall Glow.shader is drawn once for every kind of core."""
    quads = m["tris"].reshape(-1, 6)
    first = quads.min(1)
    assert (quads.max(1) - first == 3).all()
    kinds = np.unique(np.round(m["uv1"][first], 3), axis=0)
    cell, side = 64, 256
    sheet = np.zeros((side, side), "f4")
    g = (np.arange(cell) + 0.5) / cell * 2 - 1
    x, y = np.meshgrid(g, g)
    for i, (cx, cy) in enumerate(kinds):
        left = np.clip(1 - np.hypot(np.maximum(np.abs(x) - cx, 0) / (1 - cx), np.maximum(np.abs(y) - cy, 0) / (1 - cy)), 0, 1) ** 2
        sheet[i // 4 * cell:(i // 4 + 1) * cell, i % 4 * cell:(i % 4 + 1) * cell] = left
    colors, which = np.unique(np.round(m["color"][first], 3), axis=0, return_inverse=True)
    which = which.reshape(-1)
    order = np.argsort(which, kind="stable")
    out, uv, runs = [], [], []
    for q in order:
        v = first[q] + np.arange(4)
        kind = int(np.flatnonzero((np.abs(kinds - m["uv1"][first[q]]) < 2e-3).all(1))[0])
        out.append(np.concatenate([m["pos"][v], m["uv2"][v]], 1))
        local = np.clip((m["uv0"][v] + 1) / 2, 0.5 / cell, 1 - 0.5 / cell)
        uv.append((local + [kind % 4, kind // 4]) * cell / side)
    for k, c in enumerate(colors):
        light = to_linear(c[:3]) * c[3]
        runs.append(struct.pack("<4f2I", *np.clip(light ** (1 / GAMMA), 0, 1), 1, int((which[order] < k).sum()), int((which == k).sum())))
    print(f"  haze: {len(first)} plates, {len(kinds)} kinds of core, {len(colors)} colours")
    put("haze.at", np.concatenate(out).astype("<f4"), len(first) * 4)
    put("haze.uv", norm16(np.concatenate(uv)), len(first) * 4)
    put("haze.runs", b"".join(runs), len(colors))
    # Added as stored, light adds up too bright; near black the square of the falloff is close enough to look at.
    put("haze.tex", np.rint(sheet ** (1 / 1.4) * 255).astype("u1"), side, 1)


def person(root):
    j, read, picture = glb(root / "Resources/World/player_low.glb")
    bones = j["skins"][0]["joints"]
    assert bones == list(range(len(bones)))
    parent = np.full(len(bones), -1, "<i4")
    local = np.zeros((len(bones), 3), "<f4")
    for i in bones:
        node = j["nodes"][i]
        assert "rotation" not in node and "scale" not in node
        local[i] = np.array(node["translation"]) * [1, 1, -1]
        for c in node.get("children", []):
            parent[c] = i
    pos, nrm, uv, joints, weights, tris, runs, base = [], [], [], [], [], [], [], 0
    for mesh in j["meshes"]:
        for p in mesh["primitives"]:
            a = p["attributes"]
            pos.append(read(a["POSITION"]) * np.array([1, 1, -1], "f4"))
            nrm.append(read(a["NORMAL"]) * np.array([1, 1, -1], "f4"))
            uv.append(read(a["TEXCOORD_0"]))
            joints.append(read(a["JOINTS_0"]))
            weights.append(read(a["WEIGHTS_0"]).astype("f4"))
            t = read(p["indices"]).reshape(-1, 3)[:, [0, 2, 1]].astype(int) + base
            runs.append((sum(len(x) for x in tris) * 3, len(t) * 3))
            tris.append(t)
            base += len(pos[-1])
    weights = np.concatenate(weights)
    weights /= weights.sum(1, keepdims=True)
    assert len(runs) == 2  # the body, and the hair, whose edges are cut out
    put("man.pos", np.concatenate(pos).astype("<f4"), base)
    put("man.nrm", np.concatenate(nrm).astype("<f4"), base)
    put("man.uv", norm16(np.concatenate(uv)), base)
    put("man.joints", np.concatenate(joints).astype("u1"), base)
    put("man.weights", weights.astype("<f4"), base)
    put("man.idx", np.concatenate(tris).astype("<u2"), runs[0][1], runs[1][1])
    put("man.parents", parent, len(bones))
    put("man.bones", local, len(bones))
    put("man.names", b"".join(j["nodes"][i]["name"].encode().ljust(16, b"\0") for i in bones), len(bones))
    print("  corners by how many bones move them:", np.bincount((weights > 0).sum(1)).tolist())
    skin = picture(0).convert("RGBA")
    side = skin.size[0]
    put("man.tex", np.asarray(skin).reshape(-1, 4)[twiddled(side)], side, 1)


def cabinet(m, name):
    p, span = positions(m["pos"])
    put(name + ".pos", p, len(p), int(span * 10))
    put(name + ".uv", norm16(flipped(m["uv0"])), len(p))
    # Cabinet.shader at rest: the hall's light by the shade in the corners, and the lamps. Not its polish.
    light = hall_light(m["normal"]) * m["uv1"][:, 2:3] + to_linear(np.array([0.6, 0.6, 0.6])) * m["uv1"][:, 0:1]
    rgb = np.rint(encoded(light) * 255).astype("u1")
    put(name + ".light", np.concatenate([rgb, np.full((len(p), 1), 255, "u1")], 1), len(p))
    put(name + ".idx", m["tris"].astype("<u2"), len(m["tris"]) * 3)


def main():
    args = sys.argv[1:]
    preview = None
    if "--preview" in args:
        i = args.index("--preview")
        preview = Path(args[i + 1])
        del args[i:i + 2]
    root = Path(args[0])
    count(root)
    if len(args) < 2:
        return
    world = root / "World"
    hall = unity_mesh(world / "Hall/Hall.asset")
    atlas, light = Image.open(world / "Hall/hall_atlas.png"), Image.open(world / "Hall/hall_light.png")
    print("parts:")
    tris, cells, n = chunks(hall)
    p, span = positions(hall["pos"])
    put("hall.pos", p, len(p), int(span * 10))
    put("hall.uv", norm16(flipped(hall["uv0"])), len(p))
    put("hall.luv", norm16(flipped(hall["uv1"])), len(p))
    put("hall.idx", tris.astype("<u2"), len(tris) * 3)
    put("hall.cells", cells, n)
    factor, surface = bake(hall, atlas, light, 2048)
    a = hall["pos"][hall["tris"]]
    b = hall["uv1"][hall["tris"]] * 2048
    metres = np.linalg.norm(np.cross(a[:, 1] - a[:, 0], a[:, 2] - a[:, 0]), axis=1).sum() / 2
    u, v = b[:, 1] - b[:, 0], b[:, 2] - b[:, 0]
    texels = np.abs(u[:, 0] * v[:, 1] - u[:, 1] * v[:, 0]).sum() / 2
    print(f"  the hall: {metres:.0f} square metres on {texels / 2048 ** 2:.0%} of the light picture, {np.sqrt(texels / metres):.0f} texels a metre;"
          f" {np.mean((factor > 4.59).any(-1)):.3%} of the texels are brighter than can be told")
    # Two sizes of each: whole, and halved.
    small = lambda im: im.resize((im.size[0] // 2, im.size[1] // 2), Image.BOX)
    pictures = {"hall.atlas": atlas.convert("RGB"), "hall.light": image_of(encoded(factor)), "hall.flat": image_of(surface * encoded(factor) * 2)}
    for name, im in pictures.items():
        put_bc1(name + "2", im)
        put_bc1(name + "1", small(im))
        if preview:
            im.save(preview / (name + ".png"))
    haze(unity_mesh(world / "Hall/HallHaze.asset"))
    cabinet(unity_mesh(world / "Cabinet/Cabinet.asset"), "near")
    cabinet(unity_mesh(world / "Cabinet/CabinetFar.asset"), "far")
    im = Image.open(world / "Cabinet/cabinet.png").convert("RGB")
    put_bc1("cab.tex2", im)
    put_bc1("cab.tex1", small(im))
    s = unity_mesh(world / "Cabinet/CabinetScreen.asset")
    put("screen", np.concatenate([s["pos"], flipped(s["uv0"])], 1).astype("<f4"), 4)
    put("screen.idx", s["tris"].astype("<u2"), len(s["tris"]) * 3)
    person(root)
    write(Path(args[1]))


if __name__ == "__main__":
    main()
