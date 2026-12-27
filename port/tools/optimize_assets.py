#!/usr/bin/env python
"""Stage a PS Vita-sized copy of OTPlayNijiiroSkin and OurTaikoPlay's .otanim stage files.

The Vita renders the game's 1920x1080 design at exactly 0.5 scale, so textures drawn 1:1 in the
design can be stored at half resolution: same picture on screen, a quarter of the GPU memory.
Only pictures that the game draws whole (never by pixel UV coordinates) are downscaled here.

usage:
  python optimize_assets.py --skin <OTPlayNijiiroSkin/Graphics> --stage <OurTaikoPlay/.../Resources/Stage>
                            --fonts <make_fonts.py's output> --out <output dir>
  python optimize_assets.py --skin <...> --only rating --out <output dir>      (these folders of the skin alone)
"""
import argparse
import io
import os
import re
import shutil
import struct
import sys
import zlib

from PIL import Image

# Directories taken from the skin (same list as port/app/CMakeLists.txt).
SKIN_DIRS = [
    "entry/background", "entry/mode_select", "entry/side_select",
    "song_select/box", "song_select/diff_select", "song_select/modifier", "song_select/score_table",
    "song_select/yellow_box",
    "game/lane", "game/gauge", "game/notes", "game/hit_effect", "game/combo",
    "game/drumroll_counter", "game/gogo_time", "game/balloon", "game/rank_result_anim",
    "game/branch", "game/kusudama", "game/judge_counter", "game/practice",
    "result/background", "result/bottom", "result/gauge", "result/score", "result/crown",
    "result",
    "ui/material_symbols",  # global/rainbow_transition: curtain_bake.py
    "rating", "multi", "remote", "ghost",
    "dan_select", "dan_loading", "dan_result", "game/dan_info", "game/gauge_dan", "song_select/dan_transition",
]
# Of multi/ (the online rooms' art) only what something is drawn with: ChartRatingPrompt and the cards of friends who
# came, and then room_parts.c.
MULTI_FILES = ["multi/panel.png", "multi/plate.png", "multi/focus.png",
               "multi/inset.png", "multi/disc.png", "multi/bubble.png", "multi/check.png", "multi/wait.png", "multi/offline.png",
               "multi/crown_host.png", "multi/open.png", "multi/lock.png", "multi/mark.png",
               "multi/room_bg.png", "multi/clock.png"] + ["multi/stamps/%d.png" % i for i in range(16)]
# And what ghost_select.c is.
GHOST_MULTI_FILES = ["multi/inset.png", "multi/disc.png", "multi/ribbon.png", "multi/crown_clear.png", "multi/crown_fc.png", "multi/crown_dfc.png"]
MULTI_FILES += GHOST_MULTI_FILES
# And of the scoreboard of a round (room_play.c).
ROUND_FILES = ["multi/bar.png"]
MULTI_FILES += ROUND_FILES
# remote_screen.c's; Entry's two boards of the folder are staged with its others (stage_mode_boards).
REMOTE_FILES = ["remote/remote_bg.png", "remote/remote_mark.png", "remote/remote_ring.png", "remote/remote_seat.png"]
# Entry's board of the rooms.
ROOM_BOARDS = ["multi/entry_board_closed.png", "multi/entry_board_open.png"]
MULTI_FILES += ROOM_BOARDS
REMOTE_BOARDS = ["remote/remote_board_closed.png", "remote/remote_board_open.png"]

# Flip-book sheets that select_bake.py packs instead.
SKIP_FILES = ["song_select/yellow_box/s_crown_dfc.png", "song_select/yellow_box/s_crown_fc.png"] + REMOTE_BOARDS

# Files the game draws whole, safe to store at half resolution (source size shown for reference).
HALF_PNG_SUFFIXES = [
    "entry/background/bg.png",
    "entry/mode_select/box/0.png", "entry/mode_select/box/1.png",
    "entry/mode_select/box/2.png", "entry/mode_select/box/3.png",
    "entry/mode_select/box/6.png", "entry/mode_select/box/7.png",
    "entry/mode_select/box/9.png", "entry/mode_select/box/10.png",
    "entry/mode_select/box_highlight_center.png",
    "entry/side_select/credit_pill.png",
    "song_select/box/song_count_balloon.png",
    "song_select/modifier/mod_bg.png",
    "song_select/score_table/score_table.png",
    "result/background/bg_sky_clear.png", "result/background/background_1p.png",
    "result/background/bg_header.png", "result/background/bg_fuji.png",
    "result/background/bg_fuji_clear.png", "result/background/footer_1p.png",
    "result/background/footer_2p/0.png", "result/background/footer_2p/1.png",
    "result/score/overlay/0.png", "result/score/overlay/1.png",
    "result/crown/gleam.png",
    "game/lane/1p_lane_cover.png", "game/lane/2p_lane_cover.png", "game/lane/drum.png", "game/lane/drum_don.png",
    "game/lane/drum_kat.png", "game/lane/lane_score_cover.png", "game/lane/lane_hit_circle.png",
    "game/hit_effect/judge_good.png", "game/hit_effect/judge_ok.png", "game/hit_effect/judge_bad.png",
    "game/drumroll_counter/bubble.png",
]
HALF_PNG_PREFIXES = [
    "song_select/box/box_chara/",
    "song_select/box/background/",
    "song_select/box/bar_genre/",
    "song_select/diff_select/difficulty_bar/",
    "game/gogo_time/explosion/",
    "game/kusudama/",
    "game/rank_result_anim/",
    "result/background/bg_cloud",
    "result/bottom/",
    "result/crown/crown_",
    "result/crown/message/",
    # 段位道場: every picture is drawn whole, each digit is one of its own
    "dan_select/", "dan_loading/", "dan_result/", "game/dan_info/", "game/gauge_dan/", "game/lane/dan_",
    "song_select/dan_transition/",
    "multi/stamps/", "ghost/",
]
HALF_PNG_SUFFIXES += MULTI_FILES[3:15] + GHOST_MULTI_FILES + ROUND_FILES + ROOM_BOARDS + REMOTE_FILES

# ChartRatingPrompt's faces, 512 x 512 in the skin and drawn 204 design px wide: two texels to a pixel of the
# console, as they stand half a pixel off its rows.
RATING_FACE = 204

# The 26-layer Ending clips reference these frames (port/tools/ending_bake.py writes the
# manifest). Stored at half resolution like the other whole-drawn textures: the Vita renders
# the 1920x1080 design at 0.5 scale, so half-res pixels are 1:1 on screen.
ENDING_MANIFEST = os.path.join(os.path.dirname(os.path.abspath(__file__)), "ending_manifest.txt")

ENDING_FILES = [
    "fail_s365.png", "clear_s411.png", "fullcombo_s234.png",
    "donderful_s140.png", "fullcombo_s243.png",
    "fullcombo_s1.png", "fullcombo_s21.png", "fullcombo_s41.png",
    "fullcombo_s61.png", "fullcombo_s81.png",
]
# EndingView.BeginDan's texts, in place of the clips' own.
DAN_ENDING_FILES = [
    "dan_fail.png", "dan_fail_drop.png", "dan_pass.png", "dan_pass_white.png", "dan_pass_0.png", "dan_pass_1.png",
]


def stage_ending(skin_root: str, out_root: str) -> None:
    src_dir = os.path.join(skin_root, "game", "ending")
    dst_dir = os.path.join(out_root, "skin", "game", "ending")
    os.makedirs(dst_dir, exist_ok=True)
    names = ENDING_FILES
    if os.path.exists(ENDING_MANIFEST):
        with open(ENDING_MANIFEST, encoding="utf-8") as f:
            names = [line.strip() for line in f if line.strip()]
    names = names + DAN_ENDING_FILES
    for name in names:
        src = os.path.join(src_dir, name)
        if not os.path.exists(src):
            print("missing ending frame", src)
            continue
        try:
            small = downscale_png(open(src, "rb").read(), 0.5)
        except Exception as e:
            print("  ! %s: %s (copied whole)" % (name, e))
            small = open(src, "rb").read()
        with open(os.path.join(dst_dir, name), "wb") as f:
            f.write(small)


OTANIM_FILES = [
    "header/practice", "scene/practice", "header/dojo", "scene/dojo",
    "header/common_0", "scene/common_0", "clear/common_0", "footer/common_0",
    "crowd/common_0", "renda/common_0",
    "dancers/common_0_0", "dancers/common_0_1", "dancers/common_0_2",
    "dancers/common_0_3", "dancers/common_0_4",
]


def want_half(rel: str) -> bool:
    rel = rel.replace("\\", "/")
    if rel in HALF_PNG_SUFFIXES:
        return True
    return any(rel.startswith(p) for p in HALF_PNG_PREFIXES)


# The other languages' texts, which DanResultScene.BindCelebration never shows.
def unused(rel: str) -> bool:
    return bool(re.match(r"dan_result/congrats/text_0\d/[1-9]", rel))


def downscale_png(data: bytes, factor: float = 0.5) -> bytes:
    im = Image.open(io.BytesIO(data))
    im.load()
    w, h = im.size
    nw, nh = max(1, int(round(w * factor))), max(1, int(round(h * factor)))
    out = im.convert("RGBA").resize((nw, nh), Image.LANCZOS) if im.mode != "P" else im.resize((nw, nh), Image.NEAREST)
    buf = io.BytesIO()
    out.save(buf, format="PNG", optimize=True)
    return buf.getvalue()


def stage_skin(skin_root: str, out_root: str, dirs=SKIN_DIRS) -> None:
    for d in dirs:
        src = os.path.join(skin_root, d)
        for dp, dn, fn in os.walk(src):
            for name in sorted(fn):
                if not name.lower().endswith(".png"):
                    continue
                full = os.path.join(dp, name)
                rel_actual = os.path.relpath(full, skin_root).replace("\\", "/")
                if rel_actual in SKIP_FILES or unused(rel_actual) or (rel_actual.startswith("multi/") and rel_actual not in MULTI_FILES):
                    continue
                dst_full = os.path.join(out_root, "skin", rel_actual)
                os.makedirs(os.path.dirname(dst_full), exist_ok=True)
                if rel_actual.startswith("rating/"):
                    with open(full, "rb") as f:
                        data = f.read()
                    with open(dst_full, "wb") as f:
                        f.write(downscale_png(data, RATING_FACE / Image.open(io.BytesIO(data)).width))
                elif want_half(rel_actual):
                    with open(full, "rb") as f:
                        data = f.read()
                    try:
                        small = downscale_png(data, 0.5)
                    except Exception as e:
                        print("  ! %s: %s (copied whole)" % (rel_actual, e))
                        small = data
                    with open(dst_full, "wb") as f:
                        f.write(small)
                else:
                    im = Image.open(full)
                    if im.mode in ("L", "LA"):
                        im.convert("RGBA").save(dst_full, format="PNG", optimize=True)
                    else:
                        im.close()
                        shutil.copyfile(full, dst_full)


def stage_touch_drum(skin_root: str, out_root: str) -> None:
    """DrumPad's picture, 1920x1080 with the half drum at its bottom: that part (settings_overlay.c: DRUM_X), halved."""
    rel = os.path.join("global", "overlay", "touch_drum.png")
    dst = os.path.join(out_root, "skin", rel)
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    buf = io.BytesIO()
    Image.open(os.path.join(skin_root, rel)).convert("RGBA").crop((396, 614, 1524, 1080)).save(buf, format="PNG")
    with open(dst, "wb") as f:
        f.write(downscale_png(buf.getvalue()))


def stage_mode_boards(skin_root: str, stage_root: str, out_root: str) -> None:
    """Entry's boards of the modes that are not announced (modes.h), beside its others. World mode has its own art."""
    dst = os.path.join(out_root, "skin", "entry", "mode_select")
    os.makedirs(dst, exist_ok=True)
    for src in (os.path.join(skin_root, "remote"), os.path.join(stage_root, "..", "..", "World", "Art")):
        for name in sorted(os.listdir(src)):
            if name.endswith(("_board_closed.png", "_board_open.png")):
                with open(os.path.join(src, name), "rb") as f:
                    small = downscale_png(f.read())
                with open(os.path.join(dst, name), "wb") as f:
                    f.write(small)


def repack_otanim(src_path: str, dst_path: str) -> None:
    data = open(src_path, "rb").read()
    out = bytearray()
    out += data[:8]  # OTAN, version, flags
    p = 8
    while p < len(data):
        tag = data[p:p + 4]
        count = struct.unpack_from("<I", data, p + 4)[0]
        chunk = data[p + 8:p + 8 + count]
        p += 8 + count
        if tag == b"TEXR":
            try:
                chunk = downscale_png(chunk, 0.5)
            except Exception as e:
                print("  ! TEXR in %s: %s (kept)" % (src_path, e))
        out += tag + struct.pack("<I", len(chunk)) + chunk
    with open(dst_path, "wb") as f:
        f.write(out)


def stage_rankup(stage_root: str, out_root: str) -> None:
    """The nameplate's rank-up effect (PlateComposition.RankUpItem), which the game carries itself."""
    dst = os.path.join(out_root, "stage", "nameplate")
    os.makedirs(dst, exist_ok=True)
    name = "lumen-rankup.otanim"
    repack_otanim(os.path.join(stage_root, "..", "Nameplate", "icon", name), os.path.join(dst, name))


def stage_stage_assets(stage_root: str, out_root: str) -> None:
    dst_root = os.path.join(out_root, "stage")
    for name in OTANIM_FILES:
        src = os.path.join(stage_root, name + ".otanim")
        dst = os.path.join(dst_root, name + ".otanim")
        if not os.path.exists(src):
            print("missing stage file", src)
            continue
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        repack_otanim(src, dst)
    shutil.copyfile(os.path.join(stage_root, "catalog.json"), os.path.join(dst_root, "catalog.json"))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--skin", required=True)
    ap.add_argument("--stage")
    ap.add_argument("--fonts")
    ap.add_argument("--only", nargs="+", metavar="DIR", choices=SKIN_DIRS)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    if not a.only and not (a.stage and a.fonts):
        ap.error("--stage and --fonts are needed without --only")

    os.makedirs(a.out, exist_ok=True)
    if a.only:
        stage_skin(a.skin, a.out, a.only)
        return 0
    stage_skin(a.skin, a.out)
    stage_ending(a.skin, a.out)
    stage_touch_drum(a.skin, a.out)
    stage_mode_boards(a.skin, a.stage, a.out)
    # EntryAbout's icons (Resources/About), each as large as it is shown.
    about = os.path.join(a.out, "skin", "about")
    os.makedirs(about, exist_ok=True)
    for name, side in (("github", 50), ("feedback", 44), ("star", 30)):
        with open(os.path.join(a.stage, "..", "About", name + ".png"), "rb") as f:
            icon = f.read()
        with open(os.path.join(about, name + ".png"), "wb") as f:
            f.write(downscale_png(icon, side / 2 / Image.open(io.BytesIO(icon)).width))
    # The settings' console, drawn by pad_diagram.py.
    pad = os.path.join(a.out, "skin", "pad")
    os.makedirs(pad, exist_ok=True)
    shutil.copyfile(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "app", "assets", "pad", "pad.png"), os.path.join(pad, "pad.png"))
    # The packed select sheets shipped with this port (made from the same skin) go under skin/.
    sel_src = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "app", "assets", "select_nijiiro")
    if os.path.isdir(sel_src):
        sel_dst = os.path.join(a.out, "skin", "select_nijiiro")
        os.makedirs(sel_dst, exist_ok=True)
        for name in os.listdir(sel_src):
            if name.lower().endswith(".png"):
                shutil.copyfile(os.path.join(sel_src, name), os.path.join(sel_dst, name))
    tj_src = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "app", "assets", "tj_select")
    if os.path.isdir(tj_src):
        tj_dst = os.path.join(a.out, "skin", "tj_select")
        os.makedirs(tj_dst, exist_ok=True)
        for name in os.listdir(tj_src):
            if name.lower().endswith(".png"):
                shutil.copyfile(os.path.join(tj_src, name), os.path.join(tj_dst, name))
    stage_stage_assets(a.stage, a.out)
    stage_rankup(a.stage, a.out)
    font_dst = os.path.join(a.out, "fonts")
    os.makedirs(font_dst, exist_ok=True)
    for name in ("ui.ttf", "title.ttf", "zh.ttf", "faces.bin"):
        src = os.path.join(a.fonts, name)
        if os.path.exists(src):
            shutil.copyfile(src, os.path.join(font_dst, name))

    total = 0
    for dp, dn, fn in os.walk(a.out):
        for f in fn:
            total += os.path.getsize(os.path.join(dp, f))
    print("staged %.1f MB in %s" % (total / 1e6, a.out))
    return 0


if __name__ == "__main__":
    sys.exit(main())
