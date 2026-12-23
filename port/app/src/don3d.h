#ifndef OTPV_DON3D_H
#define OTPV_DON3D_H

// OurTaikoPlay's 3D Don (Chara3D / DonLaneDriver) for the play screen. The model, its 19 play
// motions (60 fps skin matrices) and the recoloured 1P sheets are baked by
// port/tools/don_bake.py into <skin root>/don/ (don3d.bin + body.png / facehip.png / face.png).
// It is skinned on the CPU and drawn under a depth test into the gfx backends' model target.

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// DonAnim ids in animations.glb order (only the motions the play uses).
enum {
  DON_ANIM_BALLOON_FAILURE = 0,
  DON_ANIM_BALLOON_LOOP = 1,
  DON_ANIM_BALLOON_NOBEAT = 2,
  DON_ANIM_BALLOON_SUCCESS = 3,
  DON_ANIM_COMBO = 5,
  DON_ANIM_FULL_COMBO = 10,
  DON_ANIM_FULL_GAGE = 11,
  DON_ANIM_MISS = 14,
  DON_ANIM_MISS6 = 15,
  DON_ANIM_NORM_DOWN = 17,
  DON_ANIM_NORM_LOOP = 18,
  DON_ANIM_NORM_UP = 19,
  DON_ANIM_NORMAL = 20,
  DON_ANIM_SABI = 21,
  DON_ANIM_SABI_START = 22,
  DON_ANIM_KUSU_FAILURE = 76,
  DON_ANIM_KUSU_IN = 77,
  DON_ANIM_KUSU_LOOP = 78,
  DON_ANIM_KUSU_NOBEAT = 79
};

// `skin_root` is the game's skin root (the directory holding don/don3d.bin); app0:/data/skin on
// the Vita, the staged skin directory on the host.
void don3d_set_root(const char* skin_root);
void don3d_shutdown(void);
int don3d_ready(void);

void don3d_reset(void);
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
void don3d_balloon_hit(double now_ms, int hits, int total, int popped);
void don3d_kusu_hit(double now_ms, int broken);
// The Don stands over the lane (balloon spot) while it holds a balloon, its counter is out or
// it is showing the balloon result motion.
int don3d_holding_balloon(void);
// Draws the Don into the model target when its picture changed. Call once a frame before
// gfx_vita_begin (the target is a GPU scene of its own), after the game's update.
void don3d_prepare(void);

// For tests: holds a frame of a motion, and how many it has (0: not baked).
void don3d_pose(int anim_id, int frame);
int don3d_frames(int anim_id);

// Shows the Don in its 640x640 DonView area in the 1920x1080 design space (the lane top is at
// design y 276; the Don stands at the area's (320, 512)).
void don3d_draw(void);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_DON3D_H
