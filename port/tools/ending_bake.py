# -*- coding: utf-8 -*-
"""Bake OurTaikoPlay's Ending.prefab + Ending{Fail,Clear,FullCombo,Donderful}.anim clips
into a C header for the Vita port (26-layer逐层动画回放).

Sources (authoritative, per docs/pc28):
  ref/OurTaikoPlay/Assets/OurTaiko/Generated/Ending.prefab        (26 Layer Image nodes)
  ref/OurTaikoPlay/Assets/OurTaiko/Generated/Clips/Ending*.anim   (keyframes)
  ref/OurTaikoPlay/Assets/OurTaiko/DefaultSkin/Graphics/game/ending/*.png  (original sprites)
  port/tools/ending_guid_map.json                                  (GUID -> path in OurTaikoPlay)

Outputs:
  port/app/src/ending_clips.h     generated C data + sampler declarations
  port/tools/ending_manifest.txt  staged sprite file names (game/ending/*.png)

Unity semantics reproduced:
  - Root "Ending" RectTransform anchored at (0.6296875, 0.58522725) of LaneForeground (the
    1920x264 lane band at design y 276..540 inside NoteLane) => design centre (1209, 385.5)
    measured from the top-left, y down.
  - Each Layer: Image stretched into its animated rect (sizeDelta * localScale), positioned by
    anchoredPosition (pivot offset), rotated around the pivot (localEulerAngles z), tinted by
    m_Color.a, sprite swapped by PPtr keys, blend by material key (UI Additive => additive).
  - m_Enabled / m_Sprite / m_Material keys are stepped; the rest interpolate linearly between
    keys (60 fps keys make the difference to per-frame constant tangents negligible).
"""
import json
import os
import re
import struct

from otpv_paths import APP_SRC, GAME, TOOLS

REF = os.path.join(GAME, "Generated")
CLIPS_DIR = os.path.join(REF, "Clips")
GUID_MAP = os.path.join(TOOLS, "ending_guid_map.json")
OUT_HEADER = os.path.join(APP_SRC, "ending_clips.h")
OUT_MANIFEST = os.path.join(TOOLS, "ending_manifest.txt")

CLIP_ORDER = ["EndingFail", "EndingClear", "EndingFullCombo", "EndingDonderful"]
IMAGE_SCRIPT_GUID = "fe87c0e1cc204ed48ad3b37840f39efc"  # UnityEngine.UI Image
ADDITIVE_MAT_GUID = "2182d91d8462a49e884639657659999c"  # Generated/UI Additive.mat

# channel ids (must match game.c)
CH_ENABLED, CH_SPRITE, CH_MAT, CH_ALPHA, CH_POSX, CH_POSY, CH_SIZEW, CH_SIZEH, \
    CH_PIVX, CH_PIVY, CH_SCAX, CH_SCAY, CH_ROT, CH_COUNT = range(14)
CH_NAMES = ["ENABLED", "SPRITE", "MAT", "ALPHA", "POSX", "POSY", "SIZEW", "SIZEH",
            "PIVX", "PIVY", "SCAX", "SCAY", "ROT"]

# quantisation: (scale, name)
def q_time(t):
    return int(round(t * 240.0))

def q_value(ch, v):
    if ch in (CH_ENABLED, CH_SPRITE, CH_MAT):
        return int(round(v))
    if ch == CH_ALPHA or ch in (CH_PIVX, CH_PIVY):
        return int(round(v * 1000.0))
    if ch in (CH_SCAX, CH_SCAY):
        return int(round(v * 256.0))
    if ch == CH_ROT:
        return int(round(v * 8.0))
    # positions / sizes: 1/8 px
    return int(round(v * 8.0))

# ---------------------------------------------------------------- prefab parse
def parse_prefab():
    text = open(os.path.join(REF, "Ending.prefab"), encoding="utf-8", errors="replace").read()
    docs = re.split(r"\n--- !u!(\d+) &(\d+)[^\n]*\n", text)
    # docs: [pre, classid, fileid, body, classid, fileid, body, ...]
    objs = {}
    for i in range(1, len(docs), 3):
        cls, fid, body = docs[i], docs[i + 1], docs[i + 2]
        objs[fid] = (int(cls), body)

    def field(body, name):
        m = re.search(r"^\s*%s: (.*)$" % re.escape(name), body, re.M)
        return m.group(1).strip() if m else None

    def vec(body, name):
        m = re.search(r"%s: \{x: ([\d.eE+-]+), y: ([\d.eE+-]+)(?:, z: ([\d.eE+-]+))?\}" % re.escape(name), body)
        if not m:
            return None
        return tuple(float(g) if g else 0.0 for g in m.groups())

    # GameObject name + components
    go_name, go_comps = {}, {}
    for fid, (cls, body) in objs.items():
        if cls == 1:
            go_name[fid] = field(body, "m_Name")
            comps = re.findall(r"- component: \{fileID: (\d+)\}", body)
            go_comps[fid] = comps

    # RectTransforms
    rects = {}
    for fid, (cls, body) in objs.items():
        if cls == 224:
            rects[fid] = {
                "go": re.search(r"m_GameObject: \{fileID: (\d+)\}", body).group(1),
                "anchor_pos": vec(body, "m_AnchoredPosition") or (0.0, 0.0),
                "size": vec(body, "m_SizeDelta") or (0.0, 0.0),
                "pivot": vec(body, "m_Pivot") or (0.5, 0.5),
                "scale": vec(body, "m_LocalScale") or (1.0, 1.0),
                "children": re.findall(r"- \{fileID: (\d+)\}", re.search(r"m_Children:\n((?:\s*- \{fileID: \d+\}\n)+)", body).group(1)) if re.search(r"m_Children:\n((?:\s*- \{fileID: \d+\}\n)+)", body) else [],
            }

    # Images (MonoBehaviour with the Image script)
    images = {}
    for fid, (cls, body) in objs.items():
        if cls == 114 and IMAGE_SCRIPT_GUID in body:
            images[fid] = {
                "go": re.search(r"m_GameObject: \{fileID: (\d+)\}", body).group(1),
                "enabled": field(body, "m_Enabled") == "1",
                "color": vec(body, "m_Color") or (1.0, 1.0, 1.0, 1.0),
            }

    root_rect = "5752010469411211077"
    root = rects[root_rect]
    # The Ending instance lives in NoteLane.prefab parented to LaneForeground (fileID
    # 8797724709606764172), which is stretched over NoteLane: anchor (0,1), anchoredPosition
    # (0,-276), size 1920x264, pivot (0,1). So the anchors are relative to the 1920x264 lane band
    # at design y 276..540 -- NOT the full 1920x1080 canvas.
    m = re.search(r"m_AnchorMin: \{x: ([\d.eE+-]+), y: ([\d.eE+-]+)\}", objs[root_rect][1])
    ax, ay = float(m.group(1)), float(m.group(2))
    root_x = ax * 1920.0
    root_y_top = 276.0 + (1.0 - ay) * 264.0

    layers = []
    for child in root["children"]:
        r = rects[child]
        name = go_name.get(r["go"], "?")
        img = None
        for comp in go_comps.get(r["go"], []):
            if comp in images:
                img = images[comp]
        layers.append({
            "name": name,
            "rect": child,
            "pos": r["anchor_pos"],
            "size": r["size"],
            "pivot": r["pivot"],
            "scale": r["scale"],
            "enabled": bool(img and img["enabled"]),
            "alpha": float(img["color"][3]) if img else 1.0,
        })
    return root_x, root_y_top, layers

# ---------------------------------------------------------------- anim parse
def parse_anim(path):
    """Return dict[(path, channel)] -> list[(t, value)] plus sprite/material guids."""
    text = open(path, encoding="utf-8", errors="replace").read()
    keys = {}

    def add(p, ch, t, v):
        keys.setdefault((p, ch), []).append((t, v))

    # section slicing: find each "  m_XCurves:" header and take text until the next top-level key
    sections = {}
    hdr = re.compile(r"\n  (m_(?:Euler|Float|Editor|PPtr)Curves):\n")
    ms = list(hdr.finditer(text))
    top = re.compile(r"\n  [A-Za-z_]")
    for k, m in enumerate(ms):
        start = m.end()
        end = len(text)
        nxt = top.search(text, start)
        if nxt:
            end = nxt.start()
        sections[m.group(1)] = text[start:end]

    # Euler curves: entries "  - curve:" ... "    path: LayerN"; value {x,y,z}
    for entry in re.split(r"\n  - curve:\n", sections.get("m_EulerCurves", "")):
        pm = re.search(r"\n    path: (\S+)", entry)
        if not pm:
            continue
        p = pm.group(1)
        for km in re.finditer(r"time: ([\d.eE+-]+)\n\s*value: \{x: ([\d.eE+-]+), y: ([\d.eE+-]+), z: ([\d.eE+-]+)\}", entry):
            add(p, CH_ROT, float(km.group(1)), float(km.group(4)))

    ATTR_MAP = {
        "m_AnchoredPosition.x": CH_POSX, "m_AnchoredPosition.y": CH_POSY,
        "m_LocalScale.x": CH_SCAX, "m_LocalScale.y": CH_SCAY,
        "m_SizeDelta.x": CH_SIZEW, "m_SizeDelta.y": CH_SIZEH,
        "m_Pivot.x": CH_PIVX, "m_Pivot.y": CH_PIVY,
        "m_Color.a": CH_ALPHA, "m_Color.r": None, "m_Color.g": None, "m_Color.b": None,
        "m_Enabled": CH_ENABLED,
    }
    for sec in ("m_FloatCurves", "m_EditorCurves"):
        for entry in re.split(r"\n  - serializedVersion: 2\n", sections.get(sec, "")):
            am = re.search(r"\n    attribute: (\S+)", entry)
            pm = re.search(r"\n    path: (\S+)", entry)
            if not am or not pm:
                continue
            attr, p = am.group(1), pm.group(1)
            if attr not in ATTR_MAP or ATTR_MAP[attr] is None:
                continue
            ch = ATTR_MAP[attr]
            for km in re.finditer(r"time: ([\d.eE+-]+)\n\s*value: ([\d.eE+-]+)", entry):
                add(p, ch, float(km.group(1)), float(km.group(2)))

    # PPtr curves: m_Sprite / m_Material
    pptr = {}
    for entry in re.split(r"\n  - serializedVersion: 2\n", sections.get("m_PPtrCurves", "")):
        am = re.search(r"\n    attribute: (\S+)", entry)
        pm = re.search(r"\n    path: (\S+)", entry)
        if not am or not pm:
            continue
        attr, p = am.group(1), pm.group(1)
        for km in re.finditer(r"- time: ([\d.eE+-]+)\n\s*value: \{fileID: \d+(?:, guid: ([0-9a-f]{32}))?", entry):
            t = float(km.group(1))
            g = km.group(2)
            pptr.setdefault((p, attr), []).append((t, g))
    return keys, pptr

# ---------------------------------------------------------------- bake
def main():
    gmap = json.load(open(GUID_MAP, encoding="utf-8"))["found"]
    guid_to_path = {g: info["path"] for g, info in gmap.items()}

    root_x, root_y, layers = parse_prefab()
    print("prefab root design centre: (%.2f, %.2f), layers: %d" % (root_x, root_y, len(layers)))

    # sprite table: png paths referenced by any clip
    sprites = []
    sprite_index = {}
    manifest = []

    def sprite_id(guid):
        if guid is None:
            return -1
        path = guid_to_path.get(guid)
        if not path:
            raise SystemExit("sprite guid not resolved: %s" % guid)
        name = os.path.basename(path)
        if name not in sprite_index:
            sprite_index[name] = len(sprites)
            sprites.append(name)
            manifest.append(name)
        return sprite_index[name]

    mat_additive = []  # guids treated as additive

    clips_data = []
    for clip in CLIP_ORDER:
        keys, pptr = parse_anim(os.path.join(CLIPS_DIR, clip + ".anim"))
        length = 0.0
        for (p, ch), ks in keys.items():
            for t, v in ks:
                length = max(length, t)
        for (p, attr), ks in pptr.items():
            for t, g in ks:
                length = max(length, t)
        # per (layer, channel) curve tables
        curves = {}
        for (p, ch), ks in keys.items():
            ks.sort(key=lambda kv: kv[0])
            curves[(p, ch)] = ks
        for (p, attr), ks in pptr.items():
            ks.sort(key=lambda kv: kv[0])
            if attr == "m_Sprite":
                curves[(p, CH_SPRITE)] = [(t, sprite_id(g)) for t, g in ks]
            elif attr == "m_Material":
                vals = []
                for t, g in ks:
                    if g is None:
                        vals.append((t, 0))
                    elif g == ADDITIVE_MAT_GUID:
                        vals.append((t, 1))
                    else:
                        mat_additive.append(g)
                        vals.append((t, 1))
                curves[(p, CH_MAT)] = vals
            else:
                raise SystemExit("unknown PPtr attribute %s" % attr)
        # sanity: unknown paths
        known = {l["name"] for l in layers}
        for (p, ch) in list(curves):
            if p not in known:
                print("WARN unknown layer path %s (dropped)" % p)
                del curves[(p, ch)]
        clips_data.append({"name": clip, "length": length, "curves": curves})
        print("%s: length %.4f s, curves %d" % (clip, length, len(curves)))

    if mat_additive:
        print("WARN unknown additive material guids:", set(mat_additive))

    # clip length: use the authored m_StopTime values (max key time can be shorter)
    known_len = {"EndingFail": 3.0, "EndingClear": 3.0, "EndingFullCombo": 5.4166665, "EndingDonderful": 5.4166665}
    for clip in clips_data:
        kl = known_len.get(clip["name"])
        if kl:
            if abs(clip["length"] - kl) > 0.01:
                print("NOTE %s max key time %.4f vs authored clip length %.4f (using authored)"
                      % (clip["name"], clip["length"], kl))
            clip["length"] = kl

    # ---------------------------------------------------------------- emit header
    out = []
    out.append("// Generated by port/tools/ending_bake.py -- do not edit.")
    out.append("#ifndef OTPV_ENDING_CLIPS_H")
    out.append("#define OTPV_ENDING_CLIPS_H")
    out.append("")
    out.append("#include <stdint.h>")
    out.append("")
    out.append("enum {")
    for i, n in enumerate(CH_NAMES):
        out.append("  OTPV_END_CH_%s = %d," % (n, i))
    out.append("  OTPV_END_CH_COUNT = %d" % CH_COUNT)
    out.append("};")
    out.append("")
    out.append("// Interleaved (time_q, value_q) int16 pairs; time_q in 1/240 s.")
    out.append("typedef struct {")
    out.append("  const int16_t* keys;")
    out.append("  int n;          // number of (t,v) pairs")
    out.append("  unsigned char step;  // 1 = hold until next key")
    out.append("} OtpvEndCurve;")
    out.append("")
    out.append("// Layer defaults from Ending.prefab (Image disabled, white, zero rect).")
    out.append("typedef struct {")
    out.append("  unsigned char enabled;")
    out.append("  float alpha, posx, posy, sizew, sizeh, pivx, pivy, scax, scay, rot;")
    out.append("  int sprite;  // -1 = none")
    out.append("  unsigned char mat;")
    out.append("} OtpvEndLayer;")
    out.append("")
    out.append("typedef struct {")
    out.append("  const char* name;")
    out.append("  float length;")
    out.append("  const OtpvEndCurve (*curves)[%d];  // [layer][channel]" % CH_COUNT)
    out.append("} OtpvEndClip;")
    out.append("")
    out.append("// Sample one channel of one layer at time t (seconds).")
    out.append("float otpv_ending_sample(const OtpvEndClip* clip, int layer, int ch, float t);")
    out.append("")

    # sprite name table
    out.append("static const char* const otpv_end_sprites[] = {")
    for s in sprites:
        out.append('    "game/ending/%s",' % s)
    out.append("};")
    out.append("#define OTPV_END_NSPRITES %d" % len(sprites))
    out.append("")

    # layer defaults
    out.append("static const OtpvEndLayer otpv_end_layer_defaults[%d] = {" % len(layers))
    for l in layers:
        out.append('    { %d, %.4ff, %.2ff, %.2ff, %.2ff, %.2ff, %.4ff, %.4ff, %.4ff, %.4ff, 0.0f, -1, 0 },'
                   % (1 if l["enabled"] else 0, l["alpha"], l["pos"][0], l["pos"][1],
                      l["size"][0], l["size"][1], l["pivot"][0], l["pivot"][1],
                      l["scale"][0], l["scale"][1]))
    out.append("};")
    out.append("")
    out.append("#define OTPV_END_ROOT_X %.4ff" % root_x)
    out.append("#define OTPV_END_ROOT_Y %.4ff" % root_y)
    out.append("#define OTPV_END_NLAYERS %d" % len(layers))
    out.append("")

    # curve key arrays
    # Unity evaluates every key of the Ending clips with infinite tangents (all curves are
    # tangentMode 103 / Infinity slopes), i.e. constant (stepped) interpolation: the previous
    # key's value holds until the next key. So every channel is a step channel.
    step_channels = set(range(CH_COUNT))
    curve_ids = {}
    curve_n = {}
    for ci, clip in enumerate(clips_data):
        for (p, ch), ks in sorted(clip["curves"].items()):
            layer = next(i for i, l in enumerate(layers) if l["name"] == p)
            pairs = []
            for t, v in ks:
                pairs.append((q_time(t), q_value(ch, v)))
            # dedupe consecutive identical quantised pairs
            ded = []
            for pr in pairs:
                if not ded or ded[-1] != pr:
                    ded.append(pr)
            flat = []
            for t, v in ded:
                flat.append(t)
                flat.append(v)
            cid = len(curve_ids)
            curve_ids[(ci, layer, ch)] = cid
            curve_n[cid] = len(ded)  # pair count AFTER dedupe
            arr_name = "otpv_end_k_%d" % cid
            out.append("static const int16_t %s[] = {" % arr_name)
            line = "   "
            for n, v in enumerate(flat):
                tok = "%d," % v
                if len(line) + len(tok) > 100:
                    out.append(line)
                    line = "   "
                line += tok
            if line.strip():
                out.append(line)
            out.append("};")
    out.append("")

    # per-clip curve pointer tables
    for ci, clip in enumerate(clips_data):
        out.append("static const OtpvEndCurve otpv_end_curves_%s[%d][%d] = {" % (clip["name"], len(layers), CH_COUNT))
        for li, l in enumerate(layers):
            row = []
            for ch in range(CH_COUNT):
                cid = curve_ids.get((ci, li, ch))
                if cid is None:
                    row.append("0")
                else:
                    n = curve_n[cid]
                    st = 1 if ch in step_channels else 0
                    row.append("{otpv_end_k_%d, %d, %d}" % (cid, n, st))
            out.append("    { %s }," % ", ".join(row))
        out.append("};")
    out.append("")

    out.append("static const OtpvEndClip otpv_end_clips[4] = {")
    for ci, clip in enumerate(clips_data):
        out.append('    { "%s", %.6ff, otpv_end_curves_%s },' % (clip["name"], clip["length"], clip["name"]))
    out.append("};")
    out.append("")
    out.append("#endif  // OTPV_ENDING_CLIPS_H")

    os.makedirs(os.path.dirname(OUT_HEADER), exist_ok=True)
    with open(OUT_HEADER, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")
    print("wrote %s (%.1f KB)" % (OUT_HEADER, os.path.getsize(OUT_HEADER) / 1024.0))

    with open(OUT_MANIFEST, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(sorted(set(manifest))) + "\n")
    print("wrote %s (%d files)" % (OUT_MANIFEST, len(set(manifest))))


if __name__ == "__main__":
    main()