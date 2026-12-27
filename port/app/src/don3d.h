#ifndef OTPV_DON3D_H
#define OTPV_DON3D_H

// OurTaikoPlay's 3D Don (Chara3D) for the play screen (DonLaneDriver) and the menus (DonStage,
// EntryDons, ResultBoard). The model, its 25 motions (60 fps skin matrices) and the recoloured 1P sheets are baked by
// port/tools/don_bake.py into <skin root>/don/ (don3d.bin + body.png / facehip.png / face.png).
// It is skinned on the CPU and drawn under a depth test into the gfx backends' model target.

#include <stdint.h>

#include "don_outfit.h"

#ifdef __cplusplus
extern "C" {
#endif

// DonAnim ids in animations.glb order (only the motions the port uses).
enum {
  DON_ANIM_BALLOON_FAILURE = 0,
  DON_ANIM_BALLOON_LOOP = 1,
  DON_ANIM_BALLOON_NOBEAT = 2,
  DON_ANIM_BALLOON_SUCCESS = 3,
  DON_ANIM_COMBO = 5,
  DON_ANIM_ENTRY_IN = 6,
  DON_ANIM_ENTRY_LOOP = 7,
  DON_ANIM_FULL_COMBO = 10,
  DON_ANIM_FULL_GAGE = 11,
  DON_ANIM_MISS = 14,
  DON_ANIM_MISS6 = 15,
  DON_ANIM_MISS_NORMAL = 16,
  DON_ANIM_NORM_DOWN = 17,
  DON_ANIM_NORM_LOOP = 18,
  DON_ANIM_NORM_UP = 19,
  DON_ANIM_NORMAL = 20,
  DON_ANIM_SABI = 21,
  DON_ANIM_SABI_START = 22,
  DON_ANIM_SELECT_LOOP = 23,
  DON_ANIM_SELECT_PANEL_DOWN = 24,
  DON_ANIM_SELECT_PANEL_UP = 25,
  DON_ANIM_KUSU_FAILURE = 76,
  DON_ANIM_KUSU_IN = 77,
  DON_ANIM_KUSU_LOOP = 78,
  DON_ANIM_KUSU_NOBEAT = 79
};

// `skin_root` is the game's skin root (the directory holding don/don3d.bin); app0:/data/skin on
// the Vita, the staged skin directory on the host.
void don3d_set_root(const char* skin_root);
void don3d_shutdown(void);
// Reads its files, on any thread and while no other function here runs, for a don3d_ready that only makes the
// textures. Without it the pictures' thread reads them once they are first needed, and it is not ready until then.
void don3d_read(void);
int don3d_ready(void);
// DonView.Show, OnLookChanged: it wears this from now on, its motion going on as it was. The files are read on the
// pictures' thread, and until all is there it stays as it is. NULL: the plain one.
void don3d_wear(const DonDress* dress);
int don3d_dressed(void);  // whether it wears what it was told to
// Whether the player's (0) or the other (1) is drawn in the look it was told to wear, where it stands now; 1 too where
// none is drawn at all.
int don3d_there(int who);
void don3d_show(int on);  // display.chara3D: off, nothing of it is drawn

// What the looks take of the video memory beside the plain Don's textures, which stay.
unsigned don3d_look_bytes(void);

// In a play of two the other seat has a Don too, in a look of its own and by the lower or the upper lane. Everything
// here that does not say otherwise is about the one that don3d_as named last: 0 the player's, 1 the other. Whoever
// names the other names the player's again. There is a second one from the first call with a dress until one with NULL.
void don3d_second(const DonDress* dress);
void don3d_as(int who);
void don3d_lane(int below);  // where it stands from the next don3d_reset on: by the upper lane or the lower
// A new play: the Don at its spot under the lane, in the skin's pose (23 degrees).
void don3d_reset(void);
// DonStage.Place: a menu's Don with its feet at (x, y) of the 1920x1080 layout, at a draw scale, in
// Chara3D's default pose (27.5 degrees) and tempo (100).
void don3d_place(float x, float y, float scale, int anim_id);
// Chara3D.Mirrored, after don3d_place: the Don of 2P's side of a menu, who looks the other way and moves the other way
// round.
void don3d_mirror(void);
void don3d_move(float x, float y);
void don3d_scale(float scale);
void don3d_set_anim(int anim_id);
// DonLaneDriver.React: a reaction that does not interrupt a balloon or kusudama motion.
void don3d_react(int anim_id);
int don3d_anim(void);
void don3d_set_bpm(double bpm);
void don3d_set_beat(double beat);
void don3d_update(double now_ms);

// DonLaneDriver.Update: carries the gogo / full gauge / clear / miss-streak / balloon / kusudama
// state through to the Don's motions, tint and step positions, then advances the motion.
void don3d_drive(double now_ms, double bpm, double beat, int gogo, int gauge_full, int gauge_clear,
                 int miss_streak, int balloon_visible, int kusu_active);
// How long until the chart begins or ends GOGO TIME, under 0 for never: that motion is made ready before.
void don3d_expect_gogo(double in_ms);
void don3d_balloon_hit(double now_ms, int hits, int total, int popped);
void don3d_kusu_hit(double now_ms, int broken);
// DonLaneDriver.OnEnding: a cleared play without a bad cheers.
void don3d_ending(int cleared, int bad);
// The Don stands over the lane (balloon spot) while it holds a balloon, its counter is out or
// it is showing the balloon result motion.
int don3d_holding_balloon(void);
// Draws the Don into the model target when its picture changed. Call once a frame before
// gfx_vita_begin (the target is a GPU scene of its own), after the game's update.
void don3d_prepare(void);
void don3d_tell(void);  // to the log: how the player's Don took the misses since it was last asked

#if !defined __vita__ || defined OTPV_BENCH
// For tests: what a guest wears instead of the plain look, by a text file. Its lines are "cos 80 <file>" and so on by
// don_look_kind, and "colors rrggbb rrggbb rrggbb". 0 without one.
int don3d_guest_wears(const char* path);
#endif
// For tests: holds a frame of a motion, and how many it has (0: not baked).
void don3d_pose(int anim_id, int frame);
int don3d_frames(int anim_id);

// Shows the Don in its 640x640 DonView area, dx layout units to the right of where it stands (a
// page sliding), faded by alpha.
void don3d_draw(void);
void don3d_draw_at(float dx, float alpha);
// DonStill: a Don in its rest pose and in a look of its own, without the puchichara and the background. Each is made
// once it was asked for, one after another in don3d_prepare, and shown any number of times, feet at (x, y): not at all
// until it is there, or if it cannot be. While they are made the moving Don is at rest (don3d_place_still).
#define DON3D_STILLS 7  // the login panel's guest, and its accounts
enum { DON3D_BACK = 1 };  // of gfx.h's pictures: the background's, and then the stills'
void don3d_place_still(void);
// What still `which` wears is what `dress` says of `who`, on the pictures' thread; the plain Don if that returns 0 or
// `who` is "". It may be called every frame: only another `who` changes anything.
void don3d_still_of(int which, const char* who, int (*dress)(const char* who, DonDress* out));
void don3d_still(int which, float x, float y, float scale, float alpha);
void don3d_stills_over(void);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_DON3D_H
