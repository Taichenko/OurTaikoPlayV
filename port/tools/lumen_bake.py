# -*- coding: utf-8 -*-
"""Bake the result-screen Lumen timelines (Animations/*.txt) into C keyframe tables.

The source (ResultBoard.cs) samples these with `frame = first + (ms - cue) * 0.06`
(the cabinet's 60 fps container clock) and linear interpolation between rows:
  result_digit_judge.txt #147@0 sx   judge row landing pop
  result_digit_score.txt #225@0 sx   total score landing pop
  best_score.txt         #196@0 ty,a high-score drop-in / rebound / settle
  crown_mc.txt           crown, crown_effect, #38@0, #38@1, #50@4  crown pop + shine loop
  crown_loop.txt         #65@1,#67@1,#69@1 windows -> gleam cels
  result_msg.txt         #277@0 sx,a message bubble pop

  folder_board / song_board / cursor_glow / song_board_ura / credit_side   song select

  entry_bg / credit_row / credit_fade / mode_board         Entry
  loading_song                                             the loading curtain's Dons

Output: port/app/src/result_clips.h, select_clips.h, menu_clips.h
"""
import os
import re

from otpv_paths import APP_SRC, GAME

ANIM = os.path.join(GAME, "Animations")
OUT = os.path.join(APP_SRC, "result_clips.h")

# (clip file, track, field) -> C symbol
WANTS = [
    ("result_digit_judge.txt", "#147@0", "sx", "JUDGE_SX"),
    ("result_digit_score.txt", "#225@0", "sx", "SCORE_SX"),
    ("best_score.txt", "#196@0", "ty", "HS_TY"),
    ("best_score.txt", "#196@0", "a", "HS_A"),
    ("crown_mc.txt", "crown", "sx", "CROWN_SX"),
    ("crown_mc.txt", "crown", "a", "CROWN_A"),
    ("crown_mc.txt", "crown_effect", "sx", "CFX_SX"),
    ("crown_mc.txt", "crown_effect", "a", "CFX_A"),
    ("crown_mc.txt", "#38@0", "sx", "B0_SX"),
    ("crown_mc.txt", "#38@1", "sx", "B1_SX"),
    ("crown_mc.txt", "#38@1", "a", "B1_A"),
    ("crown_mc.txt", "#50@4", "tx", "ST_TX"),
    ("crown_mc.txt", "#50@4", "ty", "ST_TY"),
    ("crown_mc.txt", "#50@4", "sx", "ST_SX"),
    ("crown_mc.txt", "#50@4", "a", "ST_A"),
    ("result_msg.txt", "#277@0", "sx", "MSG_SX"),
    ("result_msg.txt", "#277@0", "a", "MSG_A"),
]
LABELS = [("best_score.txt", "HS_START", "start"),
          ("crown_mc.txt", "CROWN_START", "start"),
          ("crown_mc.txt", "CROWN_END", "end"),
          ("result_msg.txt", "MSG_START", "success")]
# Song select (SongSelectScene): the song and folder boards, their glow, the Oni / Ura plates and
# the 2P invite.
SELECT_OUT = os.path.join(APP_SRC, "select_clips.h")
SELECT_WANTS = [
    ("folder_board.txt", "instance_board_center", "sy", "FB_BOARD_SY"),
    ("folder_board.txt", "instance_character_l", "tx", "FB_CHARA_TX"),
    ("folder_board.txt", "instance_character_l", "a", "FB_CHARA_A"),
    ("folder_board.txt", "text_kanban_intro_genre", "a", "FB_INTRO_A"),
    ("song_board.txt", "instance_board_center", "sy", "SB_BOARD_SY"),
    ("song_board.txt", "song_kanban_info", "a", "SB_INFO_A"),
    ("cursor_glow.txt", "#12@0", "a", "GLOW_A"),
    ("song_board_ura.txt", "oni/text_course_oni", "a", "URA_ONI_A"),
    ("song_board_ura.txt", "ura/text_course_ura", "a", "URA_URA_A"),
    ("credit_side.txt", "#3@0", "a", "INVITE_A"),
    ("credit_side.txt", "credit_all_instance", "a", "INVITE_TEXT_A"),
]
SELECT_LABELS = [("folder_board.txt", "FB_SELECT_ON", "select_on"),
                 ("folder_board.txt", "FB_SELECT_OFF", "select_off"),
                 ("song_board.txt", "SB_SELECT_ON", "select_on"),
                 ("song_board.txt", "SB_SELECT_OFF", "select_off")]
# Entry (EntryViews.cs) and the loading curtain (SongTransition.cs).
MENU_OUT = os.path.join(APP_SRC, "menu_clips.h")
MENU_WANTS = [
    ("entry_bg.txt", "#11@1/#5@0/#3@0", "sx", "TW0_SX"),
    ("entry_bg.txt", "#11@1/#5@0/#3@0", "a", "TW0_A"),
    ("entry_bg.txt", "#11@1/#9@2/#3@0", "sx", "TW1_SX"),
    ("entry_bg.txt", "#11@1/#9@2/#3@0", "a", "TW1_A"),
    ("entry_bg.txt", "#11@1/#8@1/#6@0", "sx", "TW2_SX"),
    ("entry_bg.txt", "#11@1/#8@1/#6@0", "a", "TW2_A"),
    ("entry_bg.txt", "#11@1/#10@3/#6@0", "sx", "TW3_SX"),
    ("entry_bg.txt", "#11@1/#10@3/#6@0", "a", "TW3_A"),
    ("entry_bg.txt", "#16@3/#14@0", "a", "LANTERN_A"),
    ("entry_bg.txt", "#17@7", "a", "STREET_A"),
    ("credit_row.txt", "#8@4", "a", "CREDIT_FLASH_A"),
    ("credit_row.txt", "text_message_instance", "a", "CREDIT_TEXT_A"),
    ("credit_fade.txt", "player1_text_instance", "a", "CREDIT_FADE_A"),
    ("mode_board.txt", "board_bg_center_instance", "sy", "MODE_SY"),
    ("mode_board.txt", "board_bg_center_instance", "a", "MODE_A"),
    ("mode_board.txt", "text_info_instance", "a", "MODE_INFO_A"),
    ("mode_board.txt", "cursor_center", "a", "MODE_CURSOR_A"),
    ("mode_board.txt", "#22@6", "a", "MODE_FLASH_A"),
    ("loading_song.txt", "don", "tx", "LOAD_DON_TX"),
    ("loading_song.txt", "don", "ty", "LOAD_DON_TY"),
    ("loading_song.txt", "don", "a", "LOAD_DON_A"),
]
MENU_LABELS = [("credit_row.txt", "CREDIT_CHOOSE", "choose"),
               ("mode_board.txt", "MODE_ON", "select_on"),
               ("mode_board.txt", "MODE_OFF", "select_off"),
               ("mode_board.txt", "MODE_IN", "in"),
               ("mode_board.txt", "MODE_CHOOSE", "choose")]
# crown_loop windows: (track, gleam frame)
LOOP_WINDOWS = [("crown_loop.txt", "#65@1", 0), ("crown_loop.txt", "#67@1", 1),
                ("crown_loop.txt", "#69@1", 2)]


def parse_clip(path):
    text = open(path, encoding="utf-8", errors="replace").read()
    fields = re.search(r'fields = \{([^}]*)\}', text).group(1)
    fields = [f.strip().strip('"') for f in fields.split(",") if f.strip()]
    rng = re.search(r"range = \{\s*([\d.]+),\s*([\d.]+)\s*\}", text)
    labels = dict((m.group(1), float(m.group(2)))
                  for m in re.finditer(r'\["(\w+)"\] = ([\d.]+)', text))
    labels["__range_first"] = float(rng.group(1)) if rng else 0.0
    labels["__range_last"] = float(rng.group(2)) if rng else 0.0
    tracks = {}
    for m in re.finditer(r'\["([^"]+)"\] = \{\n((?:\s*\{[^}]*\},?\n)+)\s*\},', text):
        name = m.group(1)
        rows = []
        for rm in re.finditer(r'\{([^}]*)\}', m.group(2)):
            vals = [float(v) for v in rm.group(1).split(",")]
            rows.append(vals)
        tracks[name] = rows
    return fields, labels, tracks


def bake(path, guard, wants, labels_wanted, loop):
    cache = {}
    out = ["// Generated by port/tools/lumen_bake.py -- do not edit.",
           "#ifndef " + guard, "#define " + guard, "", '#include "lumen.h"', ""]

    def emit_series(sym, rows, fidx):
        flat = []
        for r in rows:
            flat.append(r[0])
            flat.append(r[fidx])
        first, last = rows[0][0], rows[-1][0]
        out.append("static const float otpv_%s_keys[] = {" % sym.lower())
        line = "   "
        for v in flat:
            tok = "%.4ff," % v
            if len(line) + len(tok) > 96:
                out.append(line)
                line = "   "
            line += tok
        if line.strip():
            out.append(line)
        out.append("};")
        out.append("static const OtpvLumen otpv_%s = {otpv_%s_keys, %d, %.1ff, %.1ff};"
                   % (sym.lower(), sym.lower(), len(rows), first, last))
        out.append("")

    for clip_file, track, field, sym in wants:
        if clip_file not in cache:
            cache[clip_file] = parse_clip(os.path.join(ANIM, clip_file))
        fields, labels, tracks = cache[clip_file]
        rows = tracks[track]
        fidx = 1 + fields.index(field)
        emit_series(sym, rows, fidx)

    for clip_file, sym, label in labels_wanted:
        if clip_file not in cache:
            cache[clip_file] = parse_clip(os.path.join(ANIM, clip_file))
        fields, labels, tracks = cache[clip_file]
        out.append("#define OTPV_%s %.1ff" % (sym, labels[label]))
    out.append("")

    if loop:
        # crown_loop windows
        fields, labels, tracks = parse_clip(os.path.join(ANIM, "crown_loop.txt"))
        first, last = labels["__range_first"], labels["__range_last"]
        out.append("#define OTPV_LOOP_FIRST %.1f" % first)
        out.append("#define OTPV_LOOP_LAST %.1f" % last)
        out.append("static const float otpv_loop_win[3][2] = {")
        for clip_file, track, frame in LOOP_WINDOWS:
            rows = tracks[track]
            out.append("    { %.1ff, %.1ff },  // gleam cel %d (%s)" % (rows[0][0], rows[-1][0], frame, track))
        out.append("};")
        out.append("")
    out.append("#endif  // " + guard)

    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")
    print("wrote %s (%.1f KB)" % (path, os.path.getsize(path) / 1024.0))


def main():
    bake(OUT, "OTPV_RESULT_CLIPS_H", WANTS, LABELS, True)
    bake(SELECT_OUT, "OTPV_SELECT_CLIPS_H", SELECT_WANTS, SELECT_LABELS, False)
    bake(MENU_OUT, "OTPV_MENU_CLIPS_H", MENU_WANTS, MENU_LABELS, False)


if __name__ == "__main__":
    main()