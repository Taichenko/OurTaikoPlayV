# -*- coding: utf-8 -*-
"""Scan all .meta files under ref/OurTaikoPlay and resolve sprite GUIDs used by Ending*.anim."""
import os, re, sys, json

from otpv_paths import GAME, TOOLS, UPSTREAM

ROOTS = [UPSTREAM]  # the skin is its DefaultSkin submodule
CLIPS = os.path.join(GAME, "Generated", "Clips")

# 1) collect GUIDs referenced by the four ending clips
guid_re = re.compile(r"guid: ([0-9a-f]{32})")
needed = {}
for name in ("EndingFail", "EndingClear", "EndingFullCombo", "EndingDonderful"):
    p = os.path.join(CLIPS, name + ".anim")
    with open(p, "r", encoding="utf-8", errors="replace") as f:
        text = f.read()
    for g in set(guid_re.findall(text)):
        needed.setdefault(g, []).append(name)

print(f"unique guids referenced: {len(needed)}", flush=True)

# 2) build guid -> path map from all .meta files
guid_map = {}
meta_re = re.compile(rb"guid: ([0-9a-f]{32})")
count = 0
for ROOT in ROOTS:
  for dirpath, dirnames, filenames in os.walk(ROOT):
    for fn in filenames:
        if not fn.endswith(".meta"):
            continue
        path = os.path.join(dirpath, fn)
        try:
            with open(path, "rb") as f:
                head = f.read(400)
        except OSError:
            continue
        m = meta_re.search(head)
        if m:
            guid_map[m.group(1).decode()] = os.path.relpath(path[:-5], UPSTREAM).replace(os.sep, "/")  # strip .meta
        count += 1
print(f"meta files scanned: {count}, guids: {len(guid_map)}", flush=True)

# 3) report
out = {}
missing = []
for g, clips in sorted(needed.items()):
    if g in guid_map:
        out[g] = {"path": guid_map[g], "clips": sorted(set(clips))}
    else:
        missing.append((g, sorted(set(clips))))

with open(os.path.join(TOOLS, "ending_guid_map.json"), "w", encoding="utf-8") as f:
    json.dump({"found": out, "missing": missing}, f, indent=1, ensure_ascii=False)

print(f"found: {len(out)}  missing: {len(missing)}", flush=True)
for g, clips in missing[:20]:
    print("MISSING", g, clips)
# sample of found
for g, info in list(out.items())[:15]:
    print("FOUND", g, info["path"], info["clips"])