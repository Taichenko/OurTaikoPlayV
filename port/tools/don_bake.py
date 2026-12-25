# -*- coding: utf-8 -*-
"""Bake OurTaikoPlay's 3D Don (Resources/Chara/cos/0.glb + animations.glb + face sheet) for the
Vita port.

Outputs (to --out, default <repo>/build/assets/skin/don):
  body.png, facehip.png  - the two recolourable sheets with the 1P default colours applied
                            (Chara3D.SetDonColors: body=color1 (104,191,192), face=color2
                            (249,71,40), rim=color3 (249,240,225))
  body_raw.png, facehip_raw.png - the two as cos/0.glb has them, for the colours an account chose
  face.png               - Resources/Chara/face/face_000000.png (12 faces, 128x128 cells)
  *_streak.png           - the three sheets with the miss streak's tint (black, 0.35)
  *_full.png             - the three sheets with the full gauge's tint ((125,110,5) added)
  don3d.bin              - model + the 25 motions of the play and the menus as per-frame skin matrices

Binary layout (little endian):
  'D3D1', u32 version=2, u32 joints, u32 motions, u32 prims
  motions[motions]: { u32 anim_id, u32 frames, u32 mat_off, u32 face_off,
                      f32 min/step[k][12] (interleaved: min,step per component) }
  prims[prims]: { u32 kind (0/1/2), u32 vcount, u32 icount, u32 mat_off, u32 idx_off }
      vertices at mat_off: 56 bytes each = pos 3f, nrm 3f, uv 2f, thick f, joints 4 x u8,
      weights 4 x f32; indices at idx_off: u16[icount]
  then per motion: int16 skin matrices (frames*joints*12, 3x4 rows, quantised) and
      u8 faces[frames] (255 = the motion leaves the face alone)
  last, for the models of the site (don_model.h), which are matched to the motions by the joints' names:
  joints[joints]: { char name[32], f32 bind[12] } where a joint is in cos/0.glb's bind pose, 3x4 rows
"""
import io
import json
import os
import struct
import sys

import numpy as np
from PIL import Image

from otpv_paths import ASSETS, GAME

SRC = os.path.join(GAME, "Resources", "Chara")
FRAME_RATE = 60.0

# upstream DonAnim ids -> glb animation names
PLAY_ANIMS = [
    (20, "don_normal", "Normal"),
    (18, "don_norm_loop", "NormLoop"),
    (19, "don_norm_up", "NormUp"),
    (17, "don_norm_down", "NormDown"),
    (11, "don_full_gage", "FullGage"),
    (21, "don_sabi", "Sabi"),
    (22, "don_sabi_start", "SabiStart"),
    (14, "don_miss", "Miss"),
    (15, "don_miss6", "Miss6"),
    (5, "don_combo", "Combo"),
    (10, "don_full_combo", "FullCombo"),
    (1, "don_balloon_loop", "BalloonLoop"),
    (2, "don_balloon_nobeat", "BalloonNoBeat"),
    (3, "don_balloon_success", "BalloonSuccess"),
    (0, "don_balloon_failure", "BalloonFailure"),
    (79, "don_kusu1P_nobeat", "Kusu1PNoBeat"),
    (77, "don_kusu1P_in", "Kusu1PIn"),
    (78, "don_kusu1P_loop", "Kusu1PLoop"),
    (76, "don_kusu1P_failure", "Kusu1PFailure"),
    # Entry (EntryDons), song select (SongSelectScene) and result (ResultBoard)
    (6, "don_entry_in", "EntryIn"),
    (7, "don_entry_loop", "EntryLoop"),
    (23, "don_select_loop", "SelectLoop"),
    (24, "don_select_paneldown", "SelectPanelDown"),
    (25, "don_select_panelup", "SelectPanelUp"),
    (16, "don_miss_normal", "MissNormal"),
]


def load_glb(path):
    d = open(path, "rb").read()
    magic, ver, length = struct.unpack_from("<4sII", d, 0)
    assert magic == b"glTF"
    off = 12
    js = None
    binc = b""
    while off < length:
        clen, ctype = struct.unpack_from("<II", d, off)
        body = d[off + 8:off + 8 + clen]
        if ctype == 0x4E4F534A:
            js = json.loads(body.decode("utf-8"))
        elif ctype == 0x004E4942:
            binc = body
        off += 8 + clen
    return js, binc


COMP = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
NCOMP = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


def accessor(js, binc, idx):
    a = js["accessors"][idx]
    bv = js["bufferViews"][a["bufferView"]]
    dt = np.dtype(COMP[a["componentType"]])
    n = NCOMP[a["type"]]
    count = a["count"]
    start = bv.get("byteOffset", 0) + a.get("byteOffset", 0)
    stride = bv.get("byteStride", 0)
    if stride == 0 or stride == dt.itemsize * n:
        arr = np.frombuffer(binc, dtype=dt, count=count * n, offset=start).copy()
    else:
        arr = np.empty(count * n, dtype=dt)
        for i in range(count):
            arr[i * n:(i + 1) * n] = np.frombuffer(binc, dtype=dt, count=n, offset=start + i * stride)
    arr = arr.reshape(count, n) if n > 1 else arr
    if a.get("normalized"):
        info = {5121: 255.0, 5123: 65535.0}.get(a["componentType"])
        if info:
            arr = arr.astype(np.float32) / info
    return arr


def node_local(n):
    if "matrix" in n:
        return np.array(n["matrix"], dtype=np.float64).reshape(4, 4).T
    t = np.array(n.get("translation", [0, 0, 0]), dtype=np.float64)
    q = np.array(n.get("rotation", [0, 0, 0, 1]), dtype=np.float64)
    s = np.array(n.get("scale", [1, 1, 1]), dtype=np.float64)
    return trs_matrix(t, q, s)


def trs_matrix(t, q, s):
    x, y, z, w = q
    n = x * x + y * y + z * z + w * w
    if n < 1e-12:
        x, y, z, w = 0.0, 0.0, 0.0, 1.0
        n = 1.0
    s2 = 2.0 / n
    xx, yy, zz = x * x * s2, y * y * s2, z * z * s2
    xy, xz, yz = x * y * s2, x * z * s2, y * z * s2
    wx, wy, wz = w * x * s2, w * y * s2, w * z * s2
    m = np.eye(4, dtype=np.float64)
    m[0, 0] = (1 - (yy + zz)) * s[0]
    m[1, 0] = (xy + wz) * s[0]
    m[2, 0] = (xz - wy) * s[0]
    m[0, 1] = (xy - wz) * s[1]
    m[1, 1] = (1 - (xx + zz)) * s[1]
    m[2, 1] = (yz + wx) * s[1]
    m[0, 2] = (xz + wy) * s[2]
    m[1, 2] = (yz - wx) * s[2]
    m[2, 2] = (1 - (xx + yy)) * s[2]
    m[0, 3], m[1, 3], m[2, 3] = t
    return m


def quat_slerp(a, b, t):
    a = np.array(a, dtype=np.float64)
    b = np.array(b, dtype=np.float64)
    d = float(np.dot(a, b))
    if d < 0.0:
        b = -b
        d = -d
    if d > 0.9995:
        q = a + (b - a) * t
    else:
        th0 = np.arccos(min(1.0, d))
        th = th0 * t
        q = (a * np.sin(th0 - th) + b * np.sin(th)) / np.sin(th0)
    n = np.linalg.norm(q)
    return q / n if n > 1e-12 else q


class Track:
    def __init__(self, js, binc, sampler):
        self.t = accessor(js, binc, sampler["input"]).astype(np.float64)
        self.v = accessor(js, binc, sampler["output"]).astype(np.float64)
        self.interp = sampler.get("interpolation", "LINEAR")
        self.rot = self.v.shape[1] == 4 and len(self.v) > 0 and False

    def sample(self, time, rot=False):
        t = self.t
        v = self.v
        if self.interp == "CUBICSPLINE":
            # output holds (in-tangent, value, out-tangent) per key: keep the value part
            v = v.reshape(len(t), 3, -1)[:, 1, :]
            # linear fallback between keys (the play motions use LINEAR)
            self.interp = "LINEAR"
        n = len(t)
        if time <= t[0]:
            return v[0]
        if time >= t[n - 1]:
            return v[n - 1]
        i = int(np.searchsorted(t, time, side="right") - 1)
        i = max(0, min(i, n - 2))
        if self.interp == "STEP":
            return v[i]
        u = (time - t[i]) / (t[i + 1] - t[i])
        if rot:
            return quat_slerp(v[i], v[i + 1], u)
        return v[i] + (v[i + 1] - v[i]) * u


def ensure_dir(p):
    os.makedirs(p, exist_ok=True)


def recolor(img, body, face, rim):
    a = np.array(img.convert("RGBA"), dtype=np.int32)
    rgb = a[:, :, :3]
    mx = rgb.max(axis=2)
    mn = rgb.min(axis=2)
    mask = (mx > int(0.05 * 255)) & ((mx - mn) > int(0.08 * 255))
    r, g, b = rgb[:, :, 0], rgb[:, :, 1], rgb[:, :, 2]
    out = a.copy()
    # same predicates as Chara3D.SetDonColors
    rim_m = mask & (b > r) & (b >= g)
    face_m = mask & ~rim_m & (g > r) & (g > b)
    body_m = mask & ~rim_m & ~face_m
    for m, col in ((rim_m, rim), (face_m, face), (body_m, body)):
        out[:, :, 0][m] = col[0]
        out[:, :, 1][m] = col[1]
        out[:, :, 2][m] = col[2]
    return Image.fromarray(out.astype(np.uint8))


def linear(c):
    c = np.asarray(c, dtype=np.float64) / 255.0
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def srgb(v):
    v = np.clip(v, 0.0, 1.0)
    v = np.where(v <= 0.0031308, v * 12.92, 1.055 * v ** (1 / 2.4) - 0.055)
    return np.floor(v * 255.0 + 0.5).astype(np.uint8)


def tint(img, color, amount):
    """DonComposite.shader's rgb * (1 - _TintAmount) + _TintColor on a sheet.

    The project renders in linear light (ProjectSettings m_ActiveColorSpace 1), where the Vita
    blends sRGB values as they are, so the tints of DonLaneDriver.Update are baked."""
    a = np.array(img.convert("RGBA"))
    a[:, :, :3] = srgb(linear(a[:, :, :3]) * (1.0 - amount) + linear(color))
    return Image.fromarray(a)


def filter_rows(img, times):
    """The sheet with `times` as many rows, each the source's bilinear, repeating sample there in
    linear light. The body's 8 rows are read between two of them (its light band is the last row
    running into the first), which the Vita's filter would mix as sRGB values."""
    a = np.array(img.convert("RGBA"))
    h = a.shape[0]
    y = (np.arange(h * times) + 0.5) / times - 0.5
    lo = np.floor(y).astype(int)
    f = (y - lo)[:, None, None]
    rgb = linear(a[:, :, :3])
    out = a[lo % h].copy()
    out[:, :, :3] = srgb(rgb[lo % h] * (1.0 - f) + rgb[(lo + 1) % h] * f)
    return Image.fromarray(out)


def main():
    out_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ASSETS, "skin", "don")
    ensure_dir(out_dir)
    mjs, mbin = load_glb(os.path.join(SRC, "cos", "0.glb"))
    ajs, abin = load_glb(os.path.join(SRC, "animations.glb"))

    # ---- model --------------------------------------------------------------------------------
    # animations.glb's channels target its own node indices, so the skeleton hierarchy, rest
    # poses and channel lookup come from that file; its 40 joints have the model's joint
    # order and names (checked by the bake). The inverse bind matrices are the model's.
    nodes = ajs["nodes"]
    joint_nodes = list(ajs["skins"][0]["joints"])
    joint_of_node = {n: k for k, n in enumerate(joint_nodes)}
    nj = len(joint_nodes)
    parent_of = [-1] * len(nodes)
    for ni, n in enumerate(nodes):
        for c in n.get("children", []):
            parent_of[c] = ni
    parent_joint = [-1] * nj
    external = [np.eye(4) for _ in range(nj)]
    rest = []
    for k, ni in enumerate(joint_nodes):
        n = parent_of[ni]
        while n >= 0:
            if n in joint_of_node:
                parent_joint[k] = joint_of_node[n]
                break
            external[k] = node_local(nodes[n]) @ external[k]
            n = parent_of[n]
        rest.append(node_local(nodes[ni]))
    invbind = accessor(mjs, mbin, mjs["skins"][0]["inverseBindMatrices"]).astype(np.float64).reshape(nj, 4, 4)
    invbind = np.transpose(invbind, (0, 2, 1))  # column-major -> standard

    # order parents first
    order = []
    done = [False] * nj

    def visit(k):
        if done[k]:
            return
        if parent_joint[k] >= 0:
            visit(parent_joint[k])
        done[k] = True
        order.append(k)

    for k in range(nj):
        visit(k)

    # ---- textures -----------------------------------------------------------------------------
    def image_of(mat_index, mjs=mjs, mbin=mbin):
        mat = mjs["materials"][mat_index]
        tex = mjs["textures"][mat["pbrMetallicRoughness"]["baseColorTexture"]["index"]]
        im = mjs["images"][tex["source"]]
        bv = mjs["bufferViews"][im["bufferView"]]
        data = mbin[bv.get("byteOffset", 0):bv.get("byteOffset", 0) + bv["byteLength"]]
        return Image.open(io.BytesIO(data))

    BODY = (104, 191, 192)
    FACE = (249, 71, 40)
    RIM = (249, 240, 225)
    filter_rows(recolor(image_of(0), BODY, FACE, RIM), 8).save(os.path.join(out_dir, "body.png"))
    recolor(image_of(1), BODY, FACE, RIM).save(os.path.join(out_dir, "facehip.png"))
    image_of(0).convert("RGBA").save(os.path.join(out_dir, "body_raw.png"))
    image_of(1).convert("RGBA").save(os.path.join(out_dir, "facehip_raw.png"))
    face_sheet = Image.open(os.path.join(SRC, "face", "face_000000.png"))
    face_sheet.save(os.path.join(out_dir, "face.png"))
    for name in ("body", "facehip", "face"):
        sheet = Image.open(os.path.join(out_dir, name + ".png")).convert("RGBA")
        tint(sheet, (0, 0, 0), 0.35).save(os.path.join(out_dir, name + "_streak.png"))
        tint(sheet, (125, 110, 5), 0.0).save(os.path.join(out_dir, name + "_full.png"))
    face_count = max(1, face_sheet.height // 128)
    print("textures: body", image_of(0).size, "facehip", image_of(1).size,
          "face", face_sheet.size, "faces", face_count)

    # ---- primitives ---------------------------------------------------------------------------
    prims = []
    mat_kind = {0: 0, 1: 1, 2: 2}
    for mi, mesh in enumerate(mjs["meshes"]):
        for p in mesh["primitives"]:
            at = p["attributes"]
            pos = accessor(mjs, mbin, at["POSITION"]).astype(np.float32)
            nrm = accessor(mjs, mbin, at["NORMAL"]).astype(np.float32)
            uv = accessor(mjs, mbin, at["TEXCOORD_0"]).astype(np.float32)
            col = accessor(mjs, mbin, at["COLOR_0"]).astype(np.float32)
            jnt = accessor(mjs, mbin, at["JOINTS_0"]).astype(np.uint16)
            wgt = accessor(mjs, mbin, at["WEIGHTS_0"]).astype(np.float32)
            idx = accessor(mjs, mbin, p["indices"]).astype(np.uint16).reshape(-1)
            kind = mat_kind[int(p["material"])]
            if kind == 2:
                # DonPart.FitFacePlane(normalizeFace: false): the face plate is scaled to
                # FacePlaneSize * FacePlateScale (0.137 * 4/3) about its bounding-box centre.
                mn = pos.min(axis=0)
                mx = pos.max(axis=0)
                size = float(max(mx[0] - mn[0], mx[1] - mn[1]))
                if size > 0.0001:
                    plate = 0.137 if size > 0.137 * 1.02 else size
                    factor = (plate * 4.0 / 3.0) / size
                    centre = (mn + mx) * 0.5
                    pos = (centre + (pos - centre) * factor).astype(np.float32)
            prims.append(dict(kind=kind, pos=pos, nrm=nrm, uv=uv, thick=col[:, 1], jnt=jnt,
                              wgt=wgt, idx=idx))
            print("prim", len(prims) - 1, "kind", kind, "verts", len(pos), "tris", len(idx) // 3,
                  "thickness", float(col[:, 1].min()), float(col[:, 1].max()))
    total_v = sum(len(p["pos"]) for p in prims)
    total_i = sum(len(p["idx"]) for p in prims)

    # ---- motions ------------------------------------------------------------------------------
    anims = {a["name"]: a for a in ajs["animations"]}
    motions = []
    for anim_id, gname, label in PLAY_ANIMS:
        a = anims.get(gname)
        if a is None:
            raise SystemExit("motion missing: " + gname)
        # channels per joint
        chan = [dict() for _ in range(nj)]
        duration = 0.0
        for ch in a["channels"]:
            node = ch["target"]["node"]
            if node not in joint_of_node:
                continue
            k = joint_of_node[node]
            path = ch["target"]["path"]
            tr = Track(ajs, abin, a["samplers"][ch["sampler"]])
            chan[k][path] = tr
            if len(tr.t):
                duration = max(duration, float(tr.t[-1]))
        frames = int(duration * FRAME_RATE) + 1
        poses = np.empty((frames, nj, 4, 4), dtype=np.float64)
        faces = []
        face_joint = next((k for k, n in enumerate(joint_nodes) if nodes[n].get("name") == "EXTRA"), -1)
        for f in range(frames):
            tm = f / FRAME_RATE
            local = []
            face = 255
            for k in range(nj):
                t = np.array(nodes[joint_nodes[k]].get("translation", [0, 0, 0]), dtype=np.float64)
                q = np.array(nodes[joint_nodes[k]].get("rotation", [0, 0, 0, 1]), dtype=np.float64)
                s = np.array(nodes[joint_nodes[k]].get("scale", [1, 1, 1]), dtype=np.float64)
                tr = chan[k].get("translation")
                ro = chan[k].get("rotation")
                sc = chan[k].get("scale")
                if tr is not None:
                    t = np.array(tr.sample(tm), dtype=np.float64)
                if ro is not None:
                    q = np.array(ro.sample(tm, rot=True), dtype=np.float64)
                if sc is not None:
                    s = np.array(sc.sample(tm), dtype=np.float64)
                if k == face_joint and tr is not None:
                    v = t[0] * 100.0
                    face = int(np.floor(v + 0.5)) if v >= 0 else int(np.ceil(v - 0.5))
                    face = max(0, min(face_count - 1, face))
                local.append(external[k] @ trs_matrix(t, q, s))
            glob = [None] * nj
            for k in order:
                p = parent_joint[k]
                glob[k] = local[k] if p < 0 else glob[p] @ local[k]
            for k in range(nj):
                poses[f, k] = glob[k] @ invbind[k]
            faces.append(face)
        motions.append(dict(anim_id=anim_id, frames=frames, poses=poses, faces=faces, label=label))
        print("motion %2d %-20s %-14s frames %4d  %.2fs" % (anim_id, label, gname, frames, duration))

    # ---- quantise & write ---------------------------------------------------------------------
    # Layout: header (20), motion descriptors (16 each), primitive descriptors (20 each),
    # dequant tables (joints*12 (min,step) per motion), vertices, indices, motion matrices,
    # faces. Matrices are per frame * joint * 12 uint16 values (rows 0..2 of the 3x4 skin
    # matrix), quantised per motion / joint / component.
    motion_desc_size = len(motions) * 16
    prim_desc_size = len(prims) * 20
    deq_size = len(motions) * nj * 12 * 8
    deq_off = 20 + motion_desc_size + prim_desc_size
    vert_off = deq_off + deq_size
    all_verts = bytearray()
    prim_desc = []
    for p in prims:
        voff = vert_off + len(all_verts)
        for i in range(len(p["pos"])):
            all_verts += struct.pack("<3f3f2ff4B4f", *p["pos"][i], *p["nrm"][i], *p["uv"][i],
                                     float(p["thick"][i]), *[int(x) for x in p["jnt"][i]],
                                     *p["wgt"][i])
        prim_desc.append((p["kind"], len(p["pos"]), len(p["idx"]), voff, 0))
    idx_off = vert_off + len(all_verts)
    all_idx = bytearray()
    new_prim_desc = []
    for (kind, vc, ic, voff, _), p in zip(prim_desc, prims):
        ioff = idx_off + len(all_idx)
        for x in p["idx"]:
            all_idx += struct.pack("<H", int(x))
        new_prim_desc.append((kind, vc, ic, voff, ioff))
    data_off = idx_off + len(all_idx)
    deq = bytearray()
    mat_blobs = []
    for m in motions:
        m12 = m["poses"][:, :, 0:3, :].reshape(m["frames"], nj, 12)
        q = np.zeros((m["frames"], nj, 12), dtype=np.uint16)
        for k in range(nj):
            for c in range(12):
                col = m12[:, k, c]
                lo = float(col.min())
                hi = float(col.max())
                step = (hi - lo) / 65535.0 if hi > lo else 0.0
                if step > 0.0:
                    q[:, k, c] = np.clip(np.floor((col - lo) / step + 0.5), 0, 65535).astype(np.uint16)
                deq += struct.pack("<2f", lo, step)
        mat_blobs.append(q.tobytes())
    mat_offsets = []
    face_offsets = []
    mat_blob = bytearray()
    for mb in mat_blobs:
        mat_offsets.append(data_off + len(mat_blob))
        mat_blob += mb
    faces_start = data_off + len(mat_blob)
    face_blob = bytearray()
    for m in motions:
        face_offsets.append(faces_start + len(face_blob))
        face_blob += bytes(m["faces"])

    out = bytearray()
    out += b"D3D1" + struct.pack("<4I", 2, nj, len(motions), len(prims))
    for m, mo, fo in zip(motions, mat_offsets, face_offsets):
        out += struct.pack("<4I", m["anim_id"], m["frames"], mo, fo)
    for (kind, vc, ic, voff, ioff) in new_prim_desc:
        out += struct.pack("<5I", kind, vc, ic, voff, ioff)
    out += deq
    assert len(out) == vert_off, (len(out), vert_off)
    out += all_verts
    out += all_idx
    assert len(out) == data_off
    out += mat_blob + face_blob
    out += bytes(-len(out) % 4)
    for k in range(nj):
        name = nodes[joint_nodes[k]].get("name", "").encode("utf-8")
        assert len(name) < 32, name
        out += struct.pack("<32s12f", name, *np.linalg.inv(invbind[k])[0:3, :].reshape(12))
    path = os.path.join(out_dir, "don3d.bin")
    open(path, "wb").write(out)
    print("wrote", path, len(out), "bytes; verts", total_v, "indices", total_i,
          "motions", len(motions))


if __name__ == "__main__":
    main()