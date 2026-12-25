// OurTaikoPlay's 3D Don: Chara3D (motion stepping, face, colours, outline), and for the play screen
// DonLaneDriver (gogo / gauge / clear / miss / balloon / kusudama reactions). Data is baked by
// port/tools/don_bake.py from Resources/Chara (cos/0.glb, animations.glb, face/face_000000.png).
#include "don3d.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "asset_io.h"
#include "don_model.h"
#include "don_poses.h"
#include "gfx.h"
#include "log_vita.h"
#include "pictures.h"
#include "skin.h"
#include "work.h"

#if DON_NEON
#include <arm_neon.h>
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// DonView: the 640x640 area, the Don at (320, 512) of it, 975 layout units a metre.
#define DON_AREA_W 640.0f
#define DON_AREA_H 640.0f
#define DON_ANCHOR_X 320.0f
#define DON_ANCHOR_Y 512.0f
#define DON_SIZE 975.0f
#define DON_LANE_TOP 276.0f
// DonLaneDriver: 1P home (248,29), the balloon spot (615,180) from the lane's top left.
#define DON_HOME_X 248.0f
#define DON_HOME_Y 29.0f
#define DON_BALLOON_X 615.0f
#define DON_BALLOON_Y 180.0f
// DonView.Draw: outline = 2.5 * 1080 * ppu / 720 target px and thickness = 1.5 * ppu, with one
// target pixel a unit here (0.5 screen px * Supersample 2).
#define DON_OUTLINE 3.75f
#define DON_RIM 1.5f
// Chara3D.Begin (_DonOutline.y): the line leaves out what is turned toward the camera beyond this.
#define DON_OUTLINE_FACING 0.3f
#define DON_SKIN_ROT_Y 23.0f
#define DON_ROT_Y 27.5f
#define DON_MAX_JOINTS 64
#define DON_FACE_CELL 128
#define DON_MAX_SUBTRIS 12000
#define DON_MAX_DYN 20000
#define DON_MAX_DRAW_VERTS (DON_MAX_SUBTRIS * 3)

typedef struct {
  int anim_id, frames;
  const float* deq;        // [joint][12] (min, step)
  const uint16_t* mats;    // frames * joints * 12
  const uint8_t* faces;    // frames (255 = leave the face alone)
} DonMotion;

typedef struct {
  float x, y, z, u, v;  // design-area coordinates, depth, raw glTF UV
} DonV;

typedef struct {
  float depth;
  int a, b, c;  // indices into s_dyn
  unsigned char prim;
} DonTri;

static char g_root[256] = "";
static unsigned char* g_bin = NULL;
static int g_loaded = 0;  // 0 not tried, 2 read, 1 ready, -1 failed
static int g_joints = 0, g_nmot = 0;
static const DonBone* g_bones;  // NULL: baked before there were outfits
static DonMotion g_mot[32];
static int g_slot[128];
static DonModel g_plain;              // cos/0 in the seat's own colours
static DonModel* g_model = &g_plain;  // what it wears

// Chara3D.lastFrameMs of a motion that has just started: long ago, so its first update steps one frame.
#define JUST_STARTED -1e9
// What the motion goes by (Chara3D, DonLaneDriver): all of it, so that a copy can be run ahead (coming).
typedef struct {
  int cur, requested, prev, looping, holding, frame, face, tint;
  double last_ms, bpm, beat;
  int beat_adv;
  int gogo, clear, miss_streak, balloon, kusu;
} DonState;
static DonState g_don = {.cur = DON_ANIM_NORMAL, .requested = DON_ANIM_NORMAL, .prev = DON_ANIM_NORMAL, .looping = 1, .last_ms = JUST_STARTED, .bpm = 120.0};
static double g_now_ms, g_step_ms = 1000.0 / 60.0;  // when it was updated, and how long after the time before
static double g_gogo_in_ms = -1.0;                  // don3d_expect_gogo
static int g_driven;                                // by a play, not a menu
// Chara3D.SetTint (DonLaneDriver.Update): none, black at 0.35 for a miss streak, or the full
// gauge's (125,110,5) at 0, which DonComposite.shader adds. The sheets are baked with each
// (don_bake.py) since the shader works in linear light.
enum { DON_TINT_NONE, DON_TINT_STREAK, DON_TINT_FULL };

// driver state (DonLaneDriver)
static int g_full = 0, g_tint_streak = 0, g_tint_rainbow = 0;
static int g_balloon_idle = 0;
static double g_balloon_last = -1e9;
static int g_balloon_visible = 0;
// Where the Don stands in the 1920x1080 layout, its draw scale and its turn (Chara3D.RotY, or
// SkinRotY during play).
static float g_spot_x = DON_HOME_X, g_spot_y = DON_LANE_TOP + DON_HOME_Y;
static float g_scale = 1.0f, g_rot_y = DON_SKIN_ROT_Y;
// A costume is not posed for each size of a leap (don3d_scale): its picture is shown larger or smaller, about the feet.
static float g_place_scale = 1.0f, g_shown_by = 1.0f;

// What a pose is worked out in: the game's, and the second thread's. Room for the model's vertices.
typedef struct {
  const DonModel* model;
  DonPose of;            // vert and line are of this one
  float rot[9];
  GfxModelVertex* vert;  // on the 640x640 area, the sheet's raw UV
  GfxModelVertex* line;  // the same pushed out for the outline; u is the sheet's alpha there
  float* nz;             // view-space normal z, + toward the camera
#if DON_NEON
  int32_t (*at)[2], (*line_at)[2];  // x, y in 1/64: whole numbers compare faster
#endif
  GfxModelVertex* mv;  // `most_mv`, for a list to be handed over
  uint16_t* mi;        // `most_mi`
  int most_mv, most_mi;
} DonWork;
static DonWork s_work[2];
static DonTri s_tris[DON_MAX_SUBTRIS];
static DonV s_dyn[DON_MAX_DYN];
static int s_dyn_n = 0, s_tri_n = 0;
static float s_draw_xy[DON_MAX_DRAW_VERTS * 2];
static float s_draw_uv[DON_MAX_DRAW_VERTS * 2];
// what the model target holds (don3d_prepare)
static int s_shown_ready = 0;
static DonPose s_shown_pose;
static float s_shown_fx, s_shown_fy;
static int s_started = 0;  // the poses
static int s_few;          // there is room for few poses: 30 a second at most are shown (dress)
static unsigned s_frame = POSES_KEEP, s_drawn;  // don3d_prepare's calls, and which one last gave the GPU a pose to draw

// What it wears (don3d_wear), from the dress to the models: read on the pictures' thread.
enum { DRESS_NONE, DRESS_WAITS, DRESS_READS, DRESS_READ };  // s_dress.state
static struct {
  DonDress dress;       // what is to be worn
  unsigned asked, met;  // how many times that has changed, and up to which time it has been seen to
  int state;            // of the thread's part: atomic, whose value says who `made` is of
  DonDress reads;       // what is being read
  unsigned of;          // for the time of asking
  DonOutfit* made;
  DonOutfit *next, *worn;  // to be put on as soon as the GPU has drawn the last of the old; NULL: the plain one
  int changing, patience;  // for so many more frames the old picture may stay until the thread has the pose
} s_dress;

// What a look has beside the Don: the background it stands in, drawn once and kept, and the puchichara.
static struct {
  int place, ready;   // where its model is posed, and whether the picture is of
  float scale, turn;  // these, and where in a pixel
  float fx, fy;
} s_back = {.place = -1};
static struct { double at, ms; int clip, pass; double since; } s_puchi;  // Chara3D.PuchiAnimMs, PuchiAnimGraphic

// The Dons that stand still (DonStill), one after another: read and posed on the pictures' thread.
enum { STILL_NONE, STILL_WANTED, STILL_READS, STILL_READ, STILL_POSES, STILL_POSED, STILL_THERE, STILL_FAILED };
// Whether a second thread makes the poses. A host has the time, and its pictures are to be the same each time.
#ifndef DON_AHEAD
#ifdef __vita__
#define DON_AHEAD 1
#else
#define DON_AHEAD 0
#endif
#endif

static struct {
  struct { char who[64]; int (*dress)(const char* who, DonDress* out); int state, plain; unsigned turn; } of[DON3D_STILLS];
  int plain_there;    // the plain one's picture, for all who wear it: what follows DON3D_BACK
  int now;            // which one is being made, -1: none
  int over;           // and nobody wants it any more
  int job;            // atomic: 1 it waits for the pictures' thread, 2 that is at it
  int step;           // STILL_READS to STILL_POSED: atomic, whose value says who the rest is of
  DonOutfit* outfit;  // NULL: the plain one
  DonWork work;
  int place;
} s_still = {.now = -1};
static void still_end(int state);

static uint32_t rd32(const unsigned char* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int slot_of(int anim_id) {
  return (anim_id >= 0 && anim_id < 128) ? g_slot[anim_id] : -1;
}

static int rest_anim(const DonState* s) {
  // DonLaneDriver.RestAnim
  if (s->gogo) return DON_ANIM_SABI;
  if (s->clear) return DON_ANIM_NORM_LOOP;
  return DON_ANIM_NORMAL;
}

static int is_looping_anim(int anim, int slot) {
  switch (anim) {
    case DON_ANIM_NORMAL:
    case DON_ANIM_SABI:
    case DON_ANIM_BALLOON_NOBEAT:
    case DON_ANIM_MISS6:
    case DON_ANIM_KUSU_NOBEAT:
      return 1;
    case DON_ANIM_NORM_LOOP:
    case DON_ANIM_BALLOON_LOOP:
    case DON_ANIM_ENTRY_LOOP:
    case DON_ANIM_SELECT_LOOP:
      return 1;  // names containing "loop", except the kusudama pump (Kusu1PLoop)
    case DON_ANIM_KUSU_LOOP:
      return 0;
    default:
      break;
  }
  (void)slot;
  return 0;
}

static void apply_frame_face(DonState* s) {
  const int slot = slot_of(s->cur);
  if (slot < 0) return;
  const DonMotion* m = &g_mot[slot];
  const uint8_t face = m->faces[s->frame < m->frames ? s->frame : m->frames - 1];
  if (face != 255) s->face = face;
}

static int s_awaits = -1;  // the motion asked for while the files are being read
static void set_anim(DonState* s, int anim_id) {
  if (!don3d_ready()) {
    if (!__atomic_load_n(&g_loaded, __ATOMIC_ACQUIRE)) s_awaits = anim_id;
    return;
  }
  if (anim_id == DON_ANIM_ENTRY_IN) set_anim(s, DON_ANIM_ENTRY_LOOP);  // what it goes on to
  const int slot = slot_of(anim_id);
  if (slot < 0) {
    if (anim_id != DON_ANIM_NORMAL) set_anim(s, DON_ANIM_NORMAL);
    return;
  }
  if (is_looping_anim(anim_id, slot)) {
    s->looping = 1;
  } else {
    if (s->looping) s->prev = s->requested;
    s->looping = 0;
  }
  s->cur = anim_id;
  s->requested = anim_id;
  s->frame = 0;
  s->holding = 0;
  s->last_ms = JUST_STARTED;
  apply_frame_face(s);
}

void don3d_set_anim(int anim_id) { set_anim(&g_don, anim_id); }

int don3d_anim(void) { return g_don.cur; }

static void react(DonState* s, int anim_id) {
  if (!s->balloon && !s->kusu) set_anim(s, anim_id);
}

void don3d_react(int anim_id) { react(&g_don, anim_id); }

void don3d_set_bpm(double bpm) { g_don.bpm = fabs(bpm); }

static void set_beat(DonState* s, double beat) {
  s->beat_adv = beat > s->beat;
  s->beat = beat;
}

void don3d_set_beat(double beat) { set_beat(&g_don, beat); }

void don3d_expect_gogo(double in_ms) { g_gogo_in_ms = in_ms; }

// DonLaneDriver.Update: GOGO TIME begins or ends.
static void set_gogo(DonState* s, int on) {
  s->gogo = on;
  if (on) {
    react(s, DON_ANIM_SABI);
    react(s, DON_ANIM_SABI_START);
  } else {
    react(s, rest_anim(s));
    if (s->miss_streak >= 6) react(s, DON_ANIM_MISS6);
    else if (s->miss_streak > 0) react(s, DON_ANIM_MISS);
  }
}

static double ms_per_beat_for(double bpm, int anim, int kf) {
  double mpb = 60000.0 / (bpm > 0.0 ? bpm : 120.0);
  const int b = anim;
  const int beat_synced = b < 52 || kf <= 2;  // first 52 motions; later ones only if tiny
  if (!beat_synced) {
    mpb = (double)(kf - 1) * 1000.0 / 60.0;
  } else if (b == DON_ANIM_NORMAL) {
    mpb *= 4.0;
  } else if (b == DON_ANIM_NORM_LOOP) {
    mpb *= 2.0;
  } else if (b == DON_ANIM_SABI) {
    mpb *= 8.0;
  }
  if (b == DON_ANIM_ENTRY_LOOP || b == DON_ANIM_SELECT_LOOP) mpb /= 1.20;
  if (b == DON_ANIM_BALLOON_LOOP) mpb /= 2.0;
  return mpb;
}

// Chara3D.Update.
static void update(DonState* s, double now_ms) {
  if (s->holding || s->bpm <= 0.0) return;
  const int slot = slot_of(s->cur);
  if (slot < 0) return;
  const int kf = g_mot[slot].frames;
  const int loop_frames = kf - 1;
  const double ms_per_beat = ms_per_beat_for(s->bpm, s->cur, kf);
  if (loop_frames <= 0) {
    if (now_ms - s->last_ms >= ms_per_beat && !s->looping) {
      s->last_ms = now_ms;
      set_anim(s, s->prev);
      s->looping = 1;
    }
    return;
  }
  const int beat_synced = s->cur < 52 || kf <= 2;
  if (s->looping && beat_synced && s->beat_adv) {
    const double beats_per_loop = ms_per_beat * s->bpm / 60000.0;
    double phase = fmod(s->beat, beats_per_loop);
    if (phase < 0.0) phase += beats_per_loop;
    int frame = (int)(phase / beats_per_loop * (double)loop_frames);
    if (frame > loop_frames - 1) frame = loop_frames - 1;
    s->last_ms = now_ms;
    if (frame != s->frame) {
      s->frame = frame;
      apply_frame_face(s);
    }
  } else {
    const double ms_per_frame = ms_per_beat / (double)loop_frames;
    int steps = (int)((now_ms - s->last_ms) / ms_per_frame);
    if (steps > loop_frames * 2) {
      steps = 1;
      s->last_ms = now_ms - ms_per_frame;
    }
    for (int i = 0; i < steps; ++i) {
      s->last_ms += ms_per_frame;
      s->frame = (s->frame + 1) % loop_frames;
      if (!s->looping && s->frame == loop_frames - 1) {
        set_anim(s, s->prev);
        s->looping = 1;
        break;
      }
    }
    if (steps > 0) apply_frame_face(s);
  }
}

void don3d_update(double now_ms) {
  if (__atomic_load_n(&g_loaded, __ATOMIC_ACQUIRE) != 1) return;
  const double step = now_ms - g_now_ms;
  if (step > 12.0 && step < 22.0) g_step_ms = step;  // a refresh; not after a stall
  if (now_ms > s_puchi.at) s_puchi.ms += (now_ms - s_puchi.at) * fmax(0.0, g_don.bpm) / 100.0;  // Chara3D.PuchiAnimBpm
  s_puchi.at = now_ms;
  g_now_ms = now_ms;
  update(&g_don, now_ms);
}

void don3d_drive(double now_ms, double bpm, double beat, int gogo, int gauge_full,
                 int gauge_clear, int miss_streak, int balloon_visible, int kusu_active) {
  if (!don3d_ready()) return;
  DonState* const s = &g_don;
  g_driven = 1;
  s->bpm = fabs(bpm);
  s->miss_streak = miss_streak;
  g_balloon_visible = balloon_visible;
  set_beat(s, beat);
  if (gogo != s->gogo) set_gogo(s, gogo);
  if (gauge_full && !g_full) react(s, DON_ANIM_FULL_GAGE);
  g_full = gauge_full;
  const int streak_now = miss_streak >= 6;
  if (streak_now != g_tint_streak || gauge_full != g_tint_rainbow) {
    if (g_tint_streak && !streak_now) react(s, rest_anim(s));
    g_tint_streak = streak_now;
    g_tint_rainbow = gauge_full;
    s->tint = streak_now ? DON_TINT_STREAK : gauge_full ? DON_TINT_FULL : DON_TINT_NONE;
  }
  if (gauge_clear != s->clear) {
    s->clear = gauge_clear;
    if (!gogo) {
      react(s, rest_anim(s));
      react(s, gauge_clear ? DON_ANIM_NORM_UP : DON_ANIM_NORM_DOWN);
    }
  }
  // Balloon: an unpopped balloon whose time is over sulks; hits stopped for 400 ms wait.
  if (s->balloon && !balloon_visible) {
    s->balloon = 0;
    react(s, rest_anim(s));
    react(s, DON_ANIM_BALLOON_FAILURE);
  }
  if (s->balloon && !g_balloon_idle && now_ms - g_balloon_last > 400.0) {
    g_balloon_idle = 1;
    set_anim(s, DON_ANIM_BALLOON_NOBEAT);
  }
  if (s->kusu && !kusu_active) {
    s->kusu = 0;
    react(s, rest_anim(s));
    react(s, DON_ANIM_KUSU_FAILURE);
  }
  // Player::chara_at_balloon: hold the balloon while it is hit, its counter is out, or the
  // balloon result motion plays.
  const int holding = s->balloon || balloon_visible || s->cur == DON_ANIM_BALLOON_SUCCESS ||
                      s->cur == DON_ANIM_BALLOON_FAILURE;
  g_spot_x = holding ? DON_BALLOON_X : DON_HOME_X;
  g_spot_y = DON_LANE_TOP + (holding ? DON_BALLOON_Y : DON_HOME_Y);
  don3d_update(now_ms);
}

void don3d_balloon_hit(double now_ms, int hits, int total, int popped) {
  if (!__atomic_load_n(&g_loaded, __ATOMIC_ACQUIRE)) return;
  if (hits <= 0) return;
  DonState* const s = &g_don;
  if (!s->balloon || g_balloon_idle) {
    s->balloon = 1;
    g_balloon_idle = 0;
    set_anim(s, DON_ANIM_BALLOON_LOOP);
  }
  g_balloon_last = now_ms;
  if (popped) {
    s->balloon = 0;
    set_anim(s, rest_anim(s));
    set_anim(s, DON_ANIM_BALLOON_SUCCESS);
  }
}

void don3d_kusu_hit(double now_ms, int broken) {
  (void)now_ms;
  if (!__atomic_load_n(&g_loaded, __ATOMIC_ACQUIRE)) return;
  DonState* const s = &g_don;
  if (!s->kusu) {
    s->kusu = 1;
    set_anim(s, DON_ANIM_KUSU_NOBEAT);
    set_anim(s, DON_ANIM_KUSU_IN);
  } else {
    set_anim(s, DON_ANIM_KUSU_LOOP);
  }
  if (broken) {
    s->kusu = 0;
    set_anim(s, rest_anim(s));
    set_anim(s, DON_ANIM_KUSU_FAILURE);
  }
}

void don3d_ending(int cleared, int bad) {
  if (!__atomic_load_n(&g_loaded, __ATOMIC_ACQUIRE)) return;
  DonState* const s = &g_don;
  s->balloon = g_balloon_idle = s->kusu = 0;
  if (cleared && bad == 0) set_anim(s, DON_ANIM_FULL_COMBO);
}

int don3d_holding_balloon(void) {
  return g_don.balloon || g_balloon_visible || g_don.cur == DON_ANIM_BALLOON_SUCCESS ||
         g_don.cur == DON_ANIM_BALLOON_FAILURE;
}

static void set_pose(float scale, float rot_y);

void don3d_reset(void) {
  g_don = (DonState){.cur = DON_ANIM_NORMAL, .requested = DON_ANIM_NORMAL, .prev = DON_ANIM_NORMAL, .looping = 1,
                     .last_ms = JUST_STARTED, .bpm = g_don.bpm, .beat = g_don.beat, .beat_adv = g_don.beat_adv};
  g_full = g_tint_streak = g_tint_rainbow = 0;
  g_balloon_idle = 0;
  g_balloon_visible = 0;
  g_balloon_last = -1e9;
  g_gogo_in_ms = -1.0;
  g_driven = 0;
  g_spot_x = DON_HOME_X;
  g_spot_y = DON_LANE_TOP + DON_HOME_Y;
  set_pose(1.0f, DON_SKIN_ROT_Y);
  g_place_scale = 1.0f;
}

void don3d_move(float x, float y) {
  g_spot_x = x;
  g_spot_y = y;
}

void don3d_scale(float scale) {
  if (g_model != &g_plain) g_shown_by = scale / g_scale;
  else if (scale != g_scale) set_pose(scale, g_rot_y);
}

void don3d_place(float x, float y, float scale, int anim_id) {
  don3d_reset();
  don3d_move(x, y);
  set_pose(scale, DON_ROT_Y);
  g_place_scale = scale;
  g_don.bpm = 100.0;
  g_don.beat_adv = 0;  // no chart: the motion runs on the clock
  g_don.beat = -1e18;
  don3d_set_anim(anim_id);
}

static void set_pose(float scale, float rot_y) {
  g_scale = scale;
  g_rot_y = rot_y;
  g_shown_by = 1.0f;
  s_shown_ready = 0;
}

static void turn_to(float* rot, float rot_y) {
  // Chara3D.RotationXyz(RotationX=181.25deg, RotationY, 0): the angles are negated inside.
  const double ax = -181.25 * M_PI / 180.0;
  const double ay = -(double)rot_y * M_PI / 180.0;
  const double az = 0.0;
  const double cx = cos(ax), sx = sin(ax);
  const double cy = cos(ay), sy = sin(ay);
  const double cz = cos(az), sz = sin(az);
  rot[0] = (float)(cz * cy);
  rot[1] = (float)(sz * cy);
  rot[2] = (float)(-sy);
  rot[3] = (float)(cz * sy * sx - sz * cx);
  rot[4] = (float)(sz * sy * sx + cz * cx);
  rot[5] = (float)(cy * sx);
  rot[6] = (float)(cz * sy * cx + sz * sx);
  rot[7] = (float)(sz * sy * cx - cz * sx);
  rot[8] = (float)(cy * cx);
}

static unsigned char* read_all(const char* path, size_t* out_len) {
  FILE* f = asset_open(path);
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (n <= 0) {
    fclose(f);
    return NULL;
  }
  unsigned char* d = (unsigned char*)malloc((size_t)n);
  if (!d) {
    fclose(f);
    return NULL;
  }
  const int was = work_on(WORK_FILES);
  const size_t got = fread(d, 1, (size_t)n, f);
  fclose(f);
  work_did(WORK_FILES, got);
  work_on(was);
  if (got != (size_t)n) {
    free(d);
    return NULL;
  }
  *out_len = (size_t)n;
  return d;
}

static void free_one(DonWork* w) {
  free(w->vert);
  free(w->line);
  free(w->nz);
#if DON_NEON
  free(w->at);
  free(w->line_at);
#endif
  free(w->mv);
  free(w->mi);
  memset(w, 0, sizeof *w);
  w->of.anim = -1;
}

// Room to pose `m` in, with what stays the same from pose to pose.
static int make_one(DonWork* w, const DonModel* m) {
  free_one(w);
  const size_t n = (size_t)m->verts + 1;
  w->model = m;
  w->most_mv = m->verts + m->verts / 4 + 2048;  // and those that the line's cuts make
  if (w->most_mv > 65535) w->most_mv = 65535;
  w->most_mi = 2 * m->corners + 512;
  w->vert = (GfxModelVertex*)malloc(n * sizeof *w->vert);
  w->line = (GfxModelVertex*)malloc(n * sizeof *w->line);
  w->nz = (float*)malloc(n * sizeof *w->nz);
#if DON_NEON
  w->at = (int32_t(*)[2])malloc(n * sizeof *w->at);
  w->line_at = (int32_t(*)[2])malloc(n * sizeof *w->line_at);
  if (!w->at || !w->line_at) return 0;
#endif
  w->mv = (GfxModelVertex*)malloc((size_t)w->most_mv * sizeof *w->mv);
  w->mi = (uint16_t*)malloc((size_t)w->most_mi * sizeof *w->mi);
  if (!w->vert || !w->line || !w->nz || !w->mv || !w->mi) return 0;
  for (int i = 0; i < m->nprim; ++i) {
    const DonPrim* p = &m->prim[i];
    for (int k = p->base; k < p->base + p->vcount; ++k) {
      w->vert[k].u = m->uv[k][0];
      w->vert[k].v = m->uv[k][1];
      w->line[k].u = p->alpha ? (float)p->alpha[k - p->base] / 255.0f : 1.0f;
      w->line[k].v = 0.0f;
    }
  }
  return 1;
}

static void free_work(void) {
  for (int by = 0; by < 2; ++by) free_one(&s_work[by]);
}
static int make_work(const DonModel* m) { return make_one(&s_work[0], m) && make_one(&s_work[1], m); }

static int read_files(void) {
  char path[512];
  snprintf(path, sizeof path, "%s/don/don3d.bin", g_root);
  size_t len = 0;
  g_bin = read_all(path, &len);
  if (!g_bin) {
    fprintf(stderr, "don3d: missing %s\n", path);
    return 0;
  }
  if (len < 20 || memcmp(g_bin, "D3D1", 4) != 0) {
    fprintf(stderr, "don3d: bad header %s\n", path);
    return 0;
  }
  const unsigned version = rd32(g_bin + 4);
  g_joints = (int)rd32(g_bin + 8);
  g_nmot = (int)rd32(g_bin + 12);
  const int prims = (int)rd32(g_bin + 16);
  if (version < 1 || version > 2 || g_joints > DON_MAX_JOINTS || g_nmot > 32 || prims < 1 || prims > 8) {
    fprintf(stderr, "don3d: unsupported data (v%u, %d joints, %d motions, %d prims)\n", version,
            g_joints, g_nmot, prims);
    return 0;
  }
  for (int i = 0; i < 128; ++i) g_slot[i] = -1;
  size_t off = 20;
  for (int i = 0; i < g_nmot; ++i) {
    DonMotion* m = &g_mot[i];
    m->anim_id = (int)rd32(g_bin + off);
    m->frames = (int)rd32(g_bin + off + 4);
    const size_t mat_off = rd32(g_bin + off + 8);
    const size_t face_off = rd32(g_bin + off + 12);
    off += 16;
    m->mats = (const uint16_t*)(g_bin + mat_off);
    m->faces = (const uint8_t*)(g_bin + face_off);
    if (m->anim_id >= 0 && m->anim_id < 128) g_slot[m->anim_id] = i;
  }
  const size_t deq_off = off + (size_t)prims * 20;
  for (int i = 0; i < g_nmot; ++i) g_mot[i].deq = (const float*)(g_bin + deq_off + (size_t)i * g_joints * 12 * 8);
  g_bones = version > 1 ? (const DonBone*)(g_bin + len - (size_t)g_joints * sizeof *g_bones) : NULL;
  DonModel* const m = &g_plain;
  m->parts = 1;
  m->nprim = prims;
  m->nsheet = 3;
  m->njoint = g_joints;
  for (int k = 0; k < g_joints; ++k) m->joint[k].of = k;
  for (int i = 0; i < prims; ++i) {
    DonPrim* p = &m->prim[i];
    p->sheet = (int)rd32(g_bin + off);  // 0 body, 1 facehip, 2 face
    p->stage = p->sheet == 2 ? DON_FACE : DON_OPAQUE;
    p->vcount = (int)rd32(g_bin + off + 4);
    p->icount = p->solid = (int)rd32(g_bin + off + 8);
    p->verts = (const DonVertex*)(g_bin + rd32(g_bin + off + 12));
    p->idx = (const uint16_t*)(g_bin + rd32(g_bin + off + 16));
    off += 20;
  }
  if (!don_model_finish(m) || !make_work(m)) return 0;
  static const char* const tex_names[3] = {"body", "facehip", "face"};
  static const char* const tint_names[3] = {"", "_streak", "_full"};
  for (int t = 0; t < 3; ++t) {
    for (int i = 0; i < 3; ++i) {
      DonSheet* const to = &m->sheet[i];
      snprintf(path, sizeof path, "don/%s%s.png", tex_names[i], tint_names[t]);
      uint32_t* const px = to->px[t] = skin_read(path, &to->w, &to->h);
      if (!px) {
        fprintf(stderr, "don3d: missing texture %s\n", path);
        return 0;
      }
      uint32_t all = 0xFFFFFFFFu;
      for (int k = 0; k < to->w * to->h; ++k) all &= px[k];
      to->opaque = all >> 24 == 255;
      to->tex[t] = gfx_texture_ahead(px, to->w, to->h);
      if (to->tex[t]) {
        free(px);
        to->px[t] = NULL;
      }
    }
  }
  for (int i = 0; i < prims; ++i)
    if (!m->sheet[m->prim[i].sheet].opaque) m->prim[i].solid = 0;
  m->faces = m->sheet[2].h / DON_FACE_CELL > 0 ? m->sheet[2].h / DON_FACE_CELL : 1;
  printf("don3d: read %d joints, %d motions, %d prims, %d vertices (bin %u KB)\n", g_joints,
         g_nmot, m->nprim, m->verts, (unsigned)(len / 1024));
  return 1;
}

void don3d_read(void) {
  if (!__atomic_load_n(&g_loaded, __ATOMIC_ACQUIRE)) __atomic_store_n(&g_loaded, read_files() ? 2 : -1, __ATOMIC_RELEASE);
}

// Turned on in the settings: nobody has read them yet, and it takes many frames.
enum { READ_NONE, READ_ASKED, READ_NOW, READ_DONE };
static int s_reads;
static void read_job(void* arg) {
  (void)arg;
  int asked = READ_ASKED;
  if (!__atomic_compare_exchange_n(&s_reads, &asked, READ_NOW, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
  don3d_read();
  __atomic_store_n(&s_reads, READ_DONE, __ATOMIC_RELEASE);
}

static void make_textures(void) { g_loaded = don_model_textures(&g_plain, 0) == 1 ? 1 : -1; }

void don3d_set_root(const char* skin_root) {
  if (!skin_root) skin_root = "";
  snprintf(g_root, sizeof g_root, "%s", skin_root);
  poses_prepare();
}

static int s_shown = 1;
void don3d_show(int on) { s_shown = on; }

int don3d_ready(void) {
  const int loaded = __atomic_load_n(&g_loaded, __ATOMIC_ACQUIRE);
  if (!loaded) {
    if (!s_shown) return 0;  // nobody needs it
    if (!pictures_are_at_once()) {
      if (__atomic_load_n(&s_reads, __ATOMIC_ACQUIRE) == READ_NONE) {
        __atomic_store_n(&s_reads, READ_ASKED, __ATOMIC_RELEASE);
        pictures_run(read_job, NULL);
      }
      return 0;
    }
    don3d_read();
  }
  if (g_loaded == 2) {
    make_textures();
    const int anim = s_awaits;
    s_awaits = -1;
    if (g_loaded == 1 && anim >= 0) don3d_set_anim(anim);
  }
  return g_loaded > 0;
}

#if !defined __vita__ || defined OTPV_BENCH
static DonDress s_guest;
static int s_guest_wears;
int don3d_guest_wears(const char* path) {
  static const DonLook DEFAULT = DON_LOOK_DEFAULT;
  FILE* f = fopen(path, "r");
  if (!f) return 0;
  memset(&s_guest, 0, sizeof s_guest);
  s_guest.look = DEFAULT;
  char line[400], kind[16], file[256];
  int id;
  unsigned c[3];
  while (fgets(line, sizeof line, f)) {
    if (sscanf(line, "colors %x %x %x", &c[0], &c[1], &c[2]) == 3)
      for (int i = 0; i < 9; ++i) s_guest.look.color[i / 3][i % 3] = (unsigned char)(c[i / 3] >> 8 * (2 - i % 3));
    if (sscanf(line, "%15s %d %255s", kind, &id, file) != 3) continue;
    DonLook* const l = &s_guest.look;
    if (!strcmp(kind, "head") || !strcmp(kind, "body")) l->costume = 0;
    int* const to = !strcmp(kind, "cos") ? &l->cos : !strcmp(kind, "head") ? &l->head : !strcmp(kind, "body") ? &l->body
                  : !strcmp(kind, "puchi") ? &l->puchi : !strcmp(kind, "paint") ? &l->paint : &l->background;
    *to = id;
    for (int i = 0; i < DON_FILES; ++i)
      if (!strcmp(don_look_kind(l, i, &id), kind)) strcpy(s_guest.path[i], file);
  }
  fclose(f);
  s_guest_wears = 1;
  don3d_wear(NULL);
  return 1;
}
#endif

void don3d_wear(const DonDress* dress) {
  static const DonDress PLAIN = {.look = DON_LOOK_DEFAULT};
  if (!dress) dress = &PLAIN;
#if !defined __vita__ || defined OTPV_BENCH
  if (s_guest_wears && don_look_same(&dress->look, &PLAIN.look)) dress = &s_guest;
#endif
  if (!s_dress.asked) s_dress.dress = PLAIN;
  if (!memcmp(&s_dress.dress, dress, sizeof *dress)) return;
  s_dress.dress = *dress;
  ++s_dress.asked;
}

int don3d_dressed(void) {
  return !s_shown || __atomic_load_n(&g_loaded, __ATOMIC_ACQUIRE) != 1 || !gfx_model_ready() || (s_dress.met == s_dress.asked && !s_dress.changing);
}

unsigned don3d_look_bytes(void) {
  const DonOutfit* const o = s_dress.changing ? s_dress.next : s_dress.worn;
  if (!o) return 0;
  return don_outfit_texture_bytes(o) + (o->back.nprim ? GFX_MODEL_PICTURE_BYTES : 0);
}

static void read_dress(void* arg) {
  (void)arg;
  int waits = DRESS_WAITS;
  if (!__atomic_compare_exchange_n(&s_dress.state, &waits, DRESS_READS, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
  s_dress.made = don_outfit_read(&s_dress.reads, &g_plain, g_bones, g_joints);
  __atomic_store_n(&s_dress.state, DRESS_READ, __ATOMIC_RELEASE);
}

static void let_go_of_dress(void) {
  int waits = DRESS_WAITS;
  if (!__atomic_compare_exchange_n(&s_dress.state, &waits, DRESS_NONE, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
    while (__atomic_load_n(&s_dress.state, __ATOMIC_ACQUIRE) == DRESS_READS) usleep(1000);
  don_outfit_free(s_dress.made);
  don_outfit_free(s_dress.next);
  don_outfit_free(s_dress.worn);
  memset(&s_dress, 0, sizeof s_dress);
  s_back.place = -1;
  s_back.ready = 0;
  s_few = 0;
  g_model = &g_plain;
}

void don3d_shutdown(void) {
  poses_stop();
  s_started = 0;
  don3d_stills_over();
  int waits = 1;  // the pictures' thread may be gone, and what it had not come to with it
  if (!__atomic_compare_exchange_n(&s_still.job, &waits, 0, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
    while (__atomic_load_n(&s_still.job, __ATOMIC_ACQUIRE)) usleep(1000);
  int asked = READ_ASKED;
  if (!__atomic_compare_exchange_n(&s_reads, &asked, READ_NONE, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
    while (__atomic_load_n(&s_reads, __ATOMIC_ACQUIRE) == READ_NOW) usleep(1000);
  if (s_still.now >= 0) still_end(STILL_NONE);
  let_go_of_dress();
  don_model_free(&g_plain);
  free_work();
  s_shown_ready = 0;
  free(g_bin);
  g_bin = NULL;
  g_loaded = 0;
  __atomic_store_n(&s_reads, READ_NONE, __ATOMIC_RELEASE);  // a job that was given up may look at it yet
  s_awaits = -1;
  g_joints = 0;
}

// ---- posing ---------------------------------------------------------------------------------
#if DON_NEON
// 1 / sqrt(v), to all but the last bits; 0 for what is not over 0.
static float32x4_t inverse_root(float32x4_t v) {
  float32x4_t r = vrsqrteq_f32(v);
  r = vmulq_f32(r, vrsqrtsq_f32(vmulq_f32(v, r), r));
  r = vmulq_f32(r, vrsqrtsq_f32(vmulq_f32(v, r), r));
  return vreinterpretq_f32_u32(vandq_u32(vreinterpretq_u32_f32(r), vcgtq_f32(v, vdupq_n_f32(0))));
}

// A row of the binding's matrix times four positions or normals.
static float32x4_t row(const float* b, float32x4_t x, float32x4_t y, float32x4_t z) {
  return vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(x, b[0]), y, b[1]), z, b[2]);
}

static void pose_set(DonWork* work, const DonFour* fours, const DonSet* set, const float* B, float zk) {
  const float32x4_t push = vdupq_n_f32(DON_OUTLINE * work->of.scale);
  for (int i = 0; i < set->count; i += 4) {
    const DonFour* f = &fours[set->four + i / 4];
    const float32x4_t px = vld1q_f32(f->px), py = vld1q_f32(f->py), pz = vld1q_f32(f->pz);
    const float32x4_t nx = vld1q_f32(f->nx), ny = vld1q_f32(f->ny), nz = vld1q_f32(f->nz);
    const float32x4_t x = vaddq_f32(row(B, px, py, pz), vdupq_n_f32(B[3] + DON_ANCHOR_X));
    const float32x4_t y = vaddq_f32(row(B + 4, px, py, pz), vdupq_n_f32(B[7] + DON_ANCHOR_Y));
    const float32x4_t z = vaddq_f32(vmulq_n_f32(row(B + 8, px, py, pz), zk), vdupq_n_f32(B[11] * zk + 0.5f));
    const float32x4_t a = row(B, nx, ny, nz), b = row(B + 4, nx, ny, nz), c = row(B + 8, nx, ny, nz);
    const float32x4_t n2 = vmlaq_f32(vmulq_f32(a, a), b, b), n3 = vmlaq_f32(n2, c, c);
    const float32x4_t facing = vnegq_f32(vmulq_f32(c, inverse_root(n3)));
    // no way to push it where the normal points at the camera
    const uint32x4_t some = vcgtq_f32(n2, vmulq_n_f32(n3, 1e-12f));
    const float32x4_t len = vreinterpretq_f32_u32(
        vandq_u32(some, vreinterpretq_u32_f32(vmulq_f32(vmulq_f32(push, vld1q_f32(f->thick)), inverse_root(n2)))));
    const float32x4_t lx = vmlaq_f32(x, a, len), ly = vmlaq_f32(y, b, len);
    float o[6][4];
    int32_t w[4][4];
    vst1q_f32(o[0], x);
    vst1q_f32(o[1], y);
    vst1q_f32(o[2], z);
    vst1q_f32(o[3], lx);
    vst1q_f32(o[4], ly);
    vst1q_f32(o[5], facing);
    vst1q_s32(w[0], vcvtq_n_s32_f32(x, 6));
    vst1q_s32(w[1], vcvtq_n_s32_f32(y, 6));
    vst1q_s32(w[2], vcvtq_n_s32_f32(lx, 6));
    vst1q_s32(w[3], vcvtq_n_s32_f32(ly, 6));
    const int n = set->count - i < 4 ? set->count - i : 4;
    // moved as bits: the CPU's own registers do it without waiting for the other unit's
    const uint32_t (*bits)[4] = (const uint32_t (*)[4])o;
    for (int k = 0; k < n; ++k) {
      const int at = f->at[k];
      uint32_t* to = (uint32_t*)&work->vert[at];
      uint32_t* line = (uint32_t*)&work->line[at];
      to[0] = bits[0][k];
      to[1] = bits[1][k];
      to[2] = line[2] = bits[2][k];
      line[0] = bits[3][k];
      line[1] = bits[4][k];
      ((uint32_t*)work->nz)[at] = bits[5][k];
      work->at[at][0] = w[0][k];
      work->at[at][1] = w[1][k];
      work->line_at[at][0] = w[2][k];
      work->line_at[at][1] = w[3][k];
    }
  }
}
#endif

static void blend_joints(const uint8_t j[4], const float w[4], int joints_n, float joints[][12], float B[12]) {
  memset(B, 0, 12 * sizeof *B);
  for (int i = 0; i < 4; ++i) {
    if (w[i] == 0.0f || j[i] >= joints_n) continue;
    for (int c = 0; c < 12; ++c) B[c] += w[i] * joints[j[i]][c];
  }
}

// a * b, of 3x4 matrices.
static void times(const float a[12], const float b[12], float out[12]) {
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 4; ++c) out[4 * r + c] = a[4 * r] * b[c] + a[4 * r + 1] * b[4 + c] + a[4 * r + 2] * b[8 + c] + (c == 3 ? a[4 * r + 3] : 0.0f);
}

static void compute_pose(DonWork* work, const DonPose* pose) {
  const DonMotion* m = &g_mot[slot_of(pose->anim)];
  if (work->of.turn != pose->turn || !work->rot[4]) turn_to(work->rot, pose->turn);
  work->of = *pose;
  const DonModel* const model = work->model;
  const float size = DON_SIZE * pose->scale;
  // ModelMatrix, T(anchor) * S(size) * RotationXyz, after each joint's.
  // z is GfxModelVertex's, 0..1 over 2 * DON_SIZE with the Don in the middle.
  const float zk = 1.0f / (2.0f * DON_SIZE);
  const uint16_t* q = m->mats + (size_t)pose->frame * (size_t)g_joints * 12;
  float joints[DON_MOST_JOINTS][12];
  for (int i = 0; i < model->njoint; ++i) {
    const DonJoint* joint = &model->joint[i];
    const int k = joint->of;
    float M[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    for (int c = 0; k >= 0 && c < 12; ++c) {
      const float* mnst = &m->deq[(k * 12 + c) * 2];
      M[c] = mnst[0] + (float)q[k * 12 + c] * mnst[1];
    }
    if (joint->moved) {
      float own[12];
      times(M, joint->fix, own);
      memcpy(M, own, sizeof M);
    }
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 4; ++c)
        joints[i][4 * r + c] = size * (work->rot[3 * r] * M[c] + work->rot[3 * r + 1] * M[4 + c] + work->rot[3 * r + 2] * M[8 + c]);
  }
#if DON_NEON
  for (int k = 0; k < model->nset; ++k) {
    float B[12];
    blend_joints(model->sets[k].j, model->sets[k].w, model->njoint, joints, B);
    pose_set(work, model->fours, &model->sets[k], B, zk);
  }
#else
  for (int pi = 0; pi < model->nprim; ++pi) {
    const DonPrim* p = &model->prim[pi];
    // Runs of vertices hang on the same joints by the same weights (53 sets for 1849 of them), so
    // the joints' matrices are blended rather than what each makes of the vertex.
    const DonVertex* bound = NULL;
    float B[12];
    for (int vi = 0; vi < p->vcount - p->mids; ++vi) {
      const DonVertex* v = &p->verts[vi];
      if (!bound || memcmp(v->j, bound->j, sizeof v->j) != 0 || memcmp(v->w, bound->w, sizeof v->w) != 0) {
        bound = v;
        blend_joints(v->j, v->w, model->njoint, joints, B);
      }
      const float pos[3] = {B[0] * v->px + B[1] * v->py + B[2] * v->pz + B[3] + DON_ANCHOR_X,
                            B[4] * v->px + B[5] * v->py + B[6] * v->pz + B[7] + DON_ANCHOR_Y,
                            B[8] * v->px + B[9] * v->py + B[10] * v->pz + B[11]};
      const float n[3] = {B[0] * v->nx + B[1] * v->ny + B[2] * v->nz, B[4] * v->nx + B[5] * v->ny + B[6] * v->nz,
                          B[8] * v->nx + B[9] * v->ny + B[10] * v->nz};
      const int gi = p->base + vi;
      GfxModelVertex* o = &work->vert[gi];
      GfxModelVertex* l = &work->line[gi];
      o->x = l->x = pos[0];
      o->y = l->y = pos[1];
      o->z = l->z = pos[2] * zk + 0.5f;
      // DonModel.shader OutlineVertex: the view-space normal, and the push along its xy (the
      // view's y is up and so is clip space's, so on this y-down area it is the normal's own).
      const float n2 = n[0] * n[0] + n[1] * n[1], n3 = n2 + n[2] * n[2];
      work->nz[gi] = 0.0f;
      if (n3 <= 0.0f) continue;
      work->nz[gi] = -n[2] / sqrtf(n3);
      if (n2 > 1e-12f * n3) {
        const float len = DON_OUTLINE * pose->scale * v->thick / sqrtf(n2);
        l->x += n[0] * len;
        l->y += n[1] * len;
      }
    }
  }
#endif
  for (int pi = 0; pi < model->nprim; ++pi) {
    const DonPrim* p = &model->prim[pi];
    for (int k = 0; k < p->mids; ++k) {
      const int a = p->base + p->mid[k][0], b = p->base + p->mid[k][1], to = p->base + p->vcount - p->mids + k;
      GfxModelVertex* list[2] = {work->vert, work->line};
      for (int l = 0; l < 2; ++l) {
        list[l][to].x = (list[l][a].x + list[l][b].x) * 0.5f;
        list[l][to].y = (list[l][a].y + list[l][b].y) * 0.5f;
        list[l][to].z = (list[l][a].z + list[l][b].z) * 0.5f;
      }
      work->nz[to] = (work->nz[a] + work->nz[b]) * 0.5f;
#if DON_NEON
      for (int c = 0; c < 2; ++c) {
        work->at[to][c] = (work->at[a][c] + work->at[b][c]) >> 1;
        work->line_at[to][c] = (work->line_at[a][c] + work->line_at[b][c]) >> 1;
      }
#endif
    }
  }
}

static int tri_cmp(const void* pa, const void* pb) {
  const DonTri* a = (const DonTri*)pa;
  const DonTri* b = (const DonTri*)pb;
  if (a->depth < b->depth) return 1;  // far (large z) first
  if (a->depth > b->depth) return -1;
  return 0;
}

// Dynamic vertices for the painter's subdivision: the skinned vertices and the midpoints
// the subdivider adds (area coordinates, depth and raw UV, interpolated linearly).
static int don_add_vert(int gi) {
  if (s_dyn_n >= DON_MAX_DYN) return -1;
  DonV* d = &s_dyn[s_dyn_n];
  d->x = s_work[0].vert[gi].x;
  d->y = s_work[0].vert[gi].y;
  d->z = s_work[0].vert[gi].z * (2.0f * DON_SIZE);
  d->u = s_work[0].vert[gi].u;
  d->v = s_work[0].vert[gi].v;
  return s_dyn_n++;
}

static int don_mid_vert(int a, int b) {
  if (s_dyn_n >= DON_MAX_DYN) return -1;
  const DonV* A = &s_dyn[a];
  const DonV* B = &s_dyn[b];
  DonV* d = &s_dyn[s_dyn_n];
  d->x = (A->x + B->x) * 0.5f;
  d->y = (A->y + B->y) * 0.5f;
  d->z = (A->z + B->z) * 0.5f;
  d->u = (A->u + B->u) * 0.5f;
  d->v = (A->v + B->v) * 0.5f;
  return s_dyn_n++;
}

// Painter triangle emission. A triangle with more than 40 design px^2 (10 screen px^2) is split
// into four, three levels at most: the source has a depth test, and the drum's front disc and
// the face plate overlap at almost the same depth, so a big triangle's average depth would
// paint the wrong layer. Leaves go into the far-to-near list.
static void don_emit_tri(int prim, float bias, int a, int b, int c, int level) {
  if (a < 0 || b < 0 || c < 0 || s_tri_n >= DON_MAX_SUBTRIS) return;
  const DonV* A = &s_dyn[a];
  const DonV* B = &s_dyn[b];
  const DonV* C = &s_dyn[c];
  const float cross = (B->x - A->x) * (C->y - A->y) - (C->x - A->x) * (B->y - A->y);
  if (level < 3 && fabsf(cross) > 80.0f && s_dyn_n + 3 <= DON_MAX_DYN &&
      s_tri_n + 4 <= DON_MAX_SUBTRIS) {
    const int ab = don_mid_vert(a, b);
    const int bc = don_mid_vert(b, c);
    const int ca = don_mid_vert(c, a);
    if (ab < 0 || bc < 0 || ca < 0) return;
    don_emit_tri(prim, bias, a, ab, ca, level + 1);
    don_emit_tri(prim, bias, ab, b, bc, level + 1);
    don_emit_tri(prim, bias, ca, bc, c, level + 1);
    don_emit_tri(prim, bias, ab, bc, ca, level + 1);
    return;
  }
  DonTri* t = &s_tris[s_tri_n++];
  t->depth = (A->z + B->z + C->z) * (1.0f / 3.0f) + bias;
  t->a = a;
  t->b = b;
  t->c = c;
  t->prim = (unsigned char)prim;
}

// DonModel.shader draws the line at 0.05 in linear light: (63,63,63) on screen; then the tints.
static uint32_t outline_color(int tint) {
  static const uint32_t k[3] = {OTPV_RGB(63, 63, 63), OTPV_RGB(51, 51, 51), OTPV_RGB(138, 125, 64)};
  return k[tint];
}

// Which way the triangle of three vertices turns on the area, of the model itself or of its pushed out line:
// under 0 for the model's front faces.
#if DON_NEON
static int32_t turns(const DonWork* work, int line, int a, int b, int c) {
  const int32_t (*at)[2] = line ? work->line_at : work->at;
  return (at[b][0] - at[a][0]) * (at[c][1] - at[a][1]) - (at[c][0] - at[a][0]) * (at[b][1] - at[a][1]);
}
#else
static float turns(const DonWork* work, int line, int ia, int ib, int ic) {
  const GfxModelVertex* v = line ? work->line : work->vert;
  const GfxModelVertex *a = &v[ia], *b = &v[ib], *c = &v[ic];
  return (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);
}
#endif

// Those of the triangles idx[from..to) that show their front, or either side of a two-sided one, into work->mi.
static int facing(DonWork* work, const DonPrim* p, int from, int to) {
  int n = 0;
  for (int t = from; t + 2 < to; t += 3) {
    const uint16_t* i = &p->idx[t];
    if (turns(work, 0, p->base + i[0], p->base + i[1], p->base + i[2]) >= 0 && !p->two_sided) continue;
    work->mi[n++] = i[0];
    work->mi[n++] = i[1];
    work->mi[n++] = i[2];
  }
  return n;
}

// The `n` corners of work->mi, of triangles whose first vertex is `base`, by how far away they are: the farthest first.
static void far_first(DonWork* work, int base, int n) {
  enum { STEPS = 512 };
  uint16_t at[STEPS + 1] = {0};
  uint16_t* const in = work->mi + n;  // there is room for all corners twice
  const float scale = STEPS / 3.0f;
  const GfxModelVertex* v = &work->vert[base];
  memcpy(in, work->mi, (size_t)n * sizeof *in);
#define STEP_OF(t) ({ \
    const int step = (int)((3.0f - v[in[t]].z - v[in[(t) + 1]].z - v[in[(t) + 2]].z) * scale); \
    step < 0 ? 0 : step >= STEPS ? STEPS - 1 : step; })
  for (int t = 0; t < n; t += 3) ++at[STEP_OF(t) + 1];
  for (int k = 0; k < STEPS; ++k) at[k + 1] = (uint16_t)(at[k + 1] + at[k]);
  for (int t = 0; t < n; t += 3) memcpy(&work->mi[3 * at[STEP_OF(t)]++], &in[t], 3 * sizeof *in);
#undef STEP_OF
}

// One primitive's triangles without clear texels, or (`clear`) those with some.
static void draw_faces(DonWork* work, int place, const DonPrim* p, int clear) {
  const DonModel* const m = work->model;
  if (clear ? p->solid == p->icount : !p->solid) return;
  const GfxModelVertex* verts = &work->vert[p->base];
  int n = clear ? facing(work, p, p->solid, p->icount) : facing(work, p, 0, p->solid);
  // Chara3D.ApplyFace: the face plate shows one cell of the sheet; the others repeat theirs.
  if (p->stage == DON_FACE) {
    const float mv = 1.0f / (float)m->faces;
    for (int i = 0; i < p->vcount; ++i) {
      work->mv[i] = verts[i];
      work->mv[i].v = (verts[i].v + (float)work->of.face) * mv;
    }
    verts = work->mv;
  } else if (clear) {
    far_first(work, p->base, n);
  }
  gfx_model_textured(place, m->sheet[p->sheet].tex[work->of.tint], verts, p->vcount, work->mi, n, !clear && p->stage != DON_FACE);
}

// The black line (pass 1): the back faces pushed out, less the part whose interpolated normal is
// turned toward the camera. The shader discards that per pixel; the normal is linear over a
// triangle under this orthographic camera, so cutting the triangle at the same value is the same.
// It is as opaque as the sheet: that is told per vertex, for the triangles that need it.
static void draw_model_outline(DonWork* work, int place, int clear) {
  const DonModel* const m = work->model;
  const int max_v = work->most_mv, max_i = work->most_mi;
  // The model's own vertices, and after them those the cuts make.
  int nv = m->verts, ni = 0, any = 0;
  for (int pi = 0; pi < m->nprim; ++pi) {
    const DonPrim* p = &m->prim[pi];
    const int from = clear ? p->solid : 0, to = clear ? p->icount : p->solid;
    if (p->stage == DON_FACE || from == to) continue;
    if (!any++) memcpy(work->mv, work->line, (size_t)nv * sizeof *work->mv);
    for (int t = from; t + 2 < to; t += 3) {
      const int at[3] = {p->base + p->idx[t], p->base + p->idx[t + 1], p->base + p->idx[t + 2]};
      if (turns(work, 1, at[0], at[1], at[2]) <= 0) continue;
      const float f[3] = {work->nz[at[0]] - DON_OUTLINE_FACING, work->nz[at[1]] - DON_OUTLINE_FACING,
                          work->nz[at[2]] - DON_OUTLINE_FACING};
      if (f[0] > 0.0f && f[1] > 0.0f && f[2] > 0.0f) continue;
      if (ni + 6 > max_i || nv + 2 > max_v) break;
      if (f[0] <= 0.0f && f[1] <= 0.0f && f[2] <= 0.0f) {
        for (int k = 0; k < 3; ++k) work->mi[ni++] = (uint16_t)at[k];
        continue;
      }
      int n = 0, out[4];
      for (int k = 0; k < 3; ++k) {
        const int j = (k + 1) % 3;
        if (f[k] <= 0.0f) out[n++] = at[k];
        if ((f[k] <= 0.0f) != (f[j] <= 0.0f)) {
          const float w = f[k] / (f[k] - f[j]);
          const GfxModelVertex* from_v = &work->line[at[k]];
          const GfxModelVertex* to_v = &work->line[at[j]];
          GfxModelVertex* cut = &work->mv[nv];
          *cut = *from_v;
          cut->x += (to_v->x - from_v->x) * w;
          cut->y += (to_v->y - from_v->y) * w;
          cut->z += (to_v->z - from_v->z) * w;
          cut->u += (to_v->u - from_v->u) * w;
          out[n++] = nv++;
        }
      }
      for (int k = 2; k < n; ++k) {
        work->mi[ni++] = (uint16_t)out[0];
        work->mi[ni++] = (uint16_t)out[k - 1];
        work->mi[ni++] = (uint16_t)out[k];
      }
    }
  }
  if (ni) gfx_model_solid(place, work->mv, nv, work->mi, ni, outline_color(work->of.tint), clear);
}

static void area_origin(float* x, float* y) {
  *x = (g_spot_x - DON_ANCHOR_X) * 0.5f;
  *y = (g_spot_y - DON_ANCHOR_Y) * 0.5f + 2.0f;
}

static DonPose pose_of(const DonState* s) {
  const int last = g_mot[slot_of(s->cur)].frames - 1;
  const int frame = s->frame < last ? s->frame : last;
  int every = 1;  // so many frames of the motion go by in two refreshes
  if (s_few && last > 0) every = (int)ceil(2000.0 / 60.0 * last / ms_per_beat_for(s->bpm, s->cur, last + 1) - 0.05);
  return (DonPose){s->cur, every > 1 ? frame - frame % every : frame, s->face, s->tint, g_scale, g_rot_y};
}
static DonPose pose_now(void) { return pose_of(&g_don); }

static int same_pose(const DonPose* a, const DonPose* b) {
  return a->anim == b->anim && a->frame == b->frame && a->face == b->face && a->tint == b->tint && a->scale == b->scale && a->turn == b->turn;
}

static void pose_into(DonWork* work, int place, const DonPose* pose) {
  compute_pose(work, pose);
  gfx_model_pose(place);
  // Chara3D.Draw: each part's front faces (glTF winding), the face plate after the opaque ones and the blended last,
  // and then the line, all under the depth test. DonModel.shader leaves out the texels that are clear (_AlphaClip), so
  // that they hide nothing. Without that, what is clear must come after what is behind it: the clear triangles were left
  // out and the others cut smaller when the model was read (don_outfit.cpp); those with clear texels come after those of
  // their stage that have none, the farthest first, and the blended ones after the line.
  const DonModel* const m = work->model;
  for (int part = 0; part < m->parts; ++part)
    for (int stage = 0; stage < DON_STAGES; ++stage)
      for (int clear = 0; clear < (stage == DON_BLEND ? 1 : 2); ++clear)
        for (int i = 0; i < m->nprim; ++i)
          if (m->prim[i].part == part && m->prim[i].stage == stage) draw_faces(work, place, &m->prim[i], clear);
  draw_model_outline(work, place, 0);
  int soft = 0;
  for (int i = 0; i < m->nprim; ++i) {
    if (m->prim[i].stage == DON_BLEND) draw_faces(work, place, &m->prim[i], 1);
    soft |= m->prim[i].stage != DON_FACE && m->prim[i].solid < m->prim[i].icount;
  }
  if (soft) draw_model_outline(work, place, 1);
}
static void make_pose(int by, int place, const DonPose* pose) { pose_into(&s_work[by], place, pose); }

static int add_pose(DonPose* out, int n, const DonState* s) {
  const DonPose pose = pose_of(s);
  for (int i = n; i-- > 0;)
    if (same_pose(&out[i], &pose)) return n;
  if (n < POSES_WANTED) out[n++] = pose;
  return n;
}

// Runs the state on by a refresh, `at` ms after the last update.
static void run_on(DonState* s, double at, double* gogo_in) {
  if (s->beat_adv) set_beat(s, s->beat + s->bpm * g_step_ms / 60000.0);
  if (*gogo_in >= 0.0 && at >= *gogo_in) {
    set_gogo(s, !s->gogo);
    *gogo_in = -1.0;
  }
  update(s, g_now_ms + at);
}

// The poses that the next refreshes show if nothing happens but what the chart says (don3d_expect_gogo), by the very
// code that will choose them: a motion of a beat steps two to six frames a refresh, and those between are never
// seen. Among them the first two of each motion that something may start at any time. Returns how many.
static int coming(DonPose* out) {
  enum { SOON = 6, AHEAD = 40 };  // refreshes: before those that only may come, and in all
  static const unsigned char PLAY[] = {DON_ANIM_MISS, DON_ANIM_MISS6, DON_ANIM_COMBO, DON_ANIM_FULL_GAGE, DON_ANIM_NORM_UP, DON_ANIM_NORM_DOWN,
                                       DON_ANIM_BALLOON_LOOP, DON_ANIM_BALLOON_SUCCESS, DON_ANIM_BALLOON_FAILURE, DON_ANIM_KUSU_IN,
                                       DON_ANIM_KUSU_LOOP, DON_ANIM_KUSU_FAILURE, DON_ANIM_FULL_COMBO};
  static const unsigned char MENU[] = {DON_ANIM_SELECT_PANEL_UP, DON_ANIM_SELECT_PANEL_DOWN};
  const unsigned char* const may = g_driven ? PLAY : MENU;
  const int mays = g_driven ? (int)sizeof PLAY : (int)sizeof MENU;
  DonState s = g_don;
  double gogo_in = g_gogo_in_ms;
  int n = 0;
  for (int i = 1; i <= AHEAD; ++i) {
    run_on(&s, i * g_step_ms, &gogo_in);
    n = add_pose(out, n, &s);
    for (int k = 0; i == SOON && k < mays; ++k) {
      if (slot_of(may[k]) < 0 || (may[k] == DON_ANIM_MISS6 && s.miss_streak != 5)) continue;
      // It begins where the beat stands, each time with another pose. Where there is room for few it comes when it is
      // asked for (poses_ask).
      if (s_few && may[k] == DON_ANIM_BALLOON_LOOP) continue;
      DonState then = g_don;
      double never = -1.0;
      set_anim(&then, may[k]);
      if (may[k] == DON_ANIM_FULL_GAGE) then.tint = DON_TINT_FULL;
      if (may[k] == DON_ANIM_MISS6) then.tint = DON_TINT_STREAK;
      for (int j = 1; j <= (s_few ? 1 : 2); ++j) {
        run_on(&then, j * g_step_ms, &never);
        n = add_pose(out, n, &then);
      }
    }
  }
  return n;
}

// Without a model target (gfx_model_ready): straight onto the screen in painter's order. No lines
// inside the silhouette, and hard edges.
static void draw_painter(float dx, float alpha) {
  const DonPose pose = pose_now();
  if (!same_pose(&s_work[0].of, &pose)) compute_pose(&s_work[0], &pose);
  const float x0 = g_spot_x + dx - DON_ANCHOR_X;
  const float y0 = g_spot_y - DON_ANCHOR_Y;
  const uint32_t tint = OTPV_RGBA(255, 255, 255, (uint32_t)(alpha * 255.0f + 0.5f));

  // Outline: every non-face triangle pushed along its projected normal, solid black. Drawn
  // first; the textured passes cover the interior (the face plane has no outline).
  gfx_set_blend(GFX_BLEND_ALPHA);
  const DonModel* const m = g_model;
  for (int pi = 0; pi < m->nprim; ++pi) {
    const DonPrim* p = &m->prim[pi];
    if (p->stage == DON_FACE) continue;
    const int ntri = p->icount / 3;
    int n = 0;
    for (int t = 0; t < ntri && n + 3 <= DON_MAX_DRAW_VERTS; ++t) {
      for (int k = 0; k < 3; ++k) {
        const int vi = p->base + p->idx[t * 3 + k];
        s_draw_xy[2 * n] = (x0 + s_work[0].line[vi].x) * 0.5f;
        s_draw_xy[2 * n + 1] = (y0 + s_work[0].line[vi].y) * 0.5f + 2.0f;
        ++n;
      }
    }
    if (n > 0) gfx_solid_tris(s_draw_xy, n, outline_color(g_don.tint) & (tint | 0xFFFFFFu));
  }

  // Main pass: all primitives in one far-to-near list (Chara3D draws them under one depth
  // test; without a z-buffer the painter's order does the occlusion). Large triangles are
  // subdivided (don_emit_tri) so a local depth stands in for the per-pixel one. Equal-texture
  // runs are batched into one gfx call.
  s_dyn_n = 0;
  s_tri_n = 0;
  for (int pi = 0; pi < m->nprim; ++pi) {
    const DonPrim* p = &m->prim[pi];
    const int ntri = p->icount / 3;
    // No per-pixel depth buffer: the face plate sits on the drum's opening at almost the same
    // depth as the rim's inner wall, so bias it a little toward the camera (the face plane a
    // little more), where the source's depth test puts it.
    const float bias = p->stage == DON_FACE ? -0.065f * DON_SIZE : m == &g_plain && pi == 1 ? -0.045f * DON_SIZE : 0.0f;
    for (int t = 0; t < ntri; ++t) {

      const int a = don_add_vert(p->base + p->idx[t * 3]);
      const int b = don_add_vert(p->base + p->idx[t * 3 + 1]);
      const int c = don_add_vert(p->base + p->idx[t * 3 + 2]);
      if (a < 0 || b < 0 || c < 0) break;
      don_emit_tri(pi, bias, a, b, c, 0);
    }
  }
  qsort(s_tris, (size_t)s_tri_n, sizeof(DonTri), tri_cmp);
  const float fcount = (float)m->faces;
  int i = 0;
  while (i < s_tri_n) {
    const int pi = s_tris[i].prim;
    const DonPrim* p = &m->prim[pi];
    const GfxTexture* tex = m->sheet[p->sheet].tex[g_don.tint];
    if (!tex) { ++i; continue; }
    const float tw = (float)gfx_texture_width(tex), th = (float)gfx_texture_height(tex);
    gfx_set_blend(GFX_BLEND_ALPHA);
    int n = 0;
    while (i < s_tri_n && s_tris[i].prim == pi) {
      const DonTri* tr = &s_tris[i];
      const int vs[3] = {tr->a, tr->b, tr->c};
      for (int k = 0; k < 3; ++k) {
        const DonV* v = &s_dyn[vs[k]];
        s_draw_xy[2 * n] = (x0 + v->x) * 0.5f;
        s_draw_xy[2 * n + 1] = (y0 + v->y) * 0.5f + 2.0f;
        if (p->stage == DON_FACE) {
          // The face plane keeps its 0..1 UVs, offset to the motion's face cell.
          s_draw_uv[2 * n] = v->u * tw;
          s_draw_uv[2 * n + 1] = (v->v + (float)g_don.face) / fcount * th;
        } else {
          // glTF texture wrap is REPEAT: the facehip sheet's V runs -1..0 and the body's
          // edges sit a hair outside 0..1; wrap them like the source textures do.
          s_draw_uv[2 * n] = (v->u - floorf(v->u)) * tw;
          s_draw_uv[2 * n + 1] = (v->v - floorf(v->v)) * th;
        }
        ++n;
      }
      ++i;
    }
    if (n > 0) gfx_texture_draw_tris(tex, s_draw_xy, s_draw_uv, n, tint);
  }
}

// What a pose of the model takes of the GPU's memory at most: of a closed body about half the triangles show their
// front, and the line is of the others.
static unsigned pose_bytes(const DonModel* m) {
  unsigned bytes = 1024;
  for (int i = 0; i < m->nprim; ++i) {
    const DonPrim* p = &m->prim[i];
    const unsigned faces = gfx_model_bytes(p->vcount, p->icount);
    bytes += p->two_sided ? faces : faces * 5 / 8;
    if (p->stage != DON_FACE) bytes += faces * 5 / 8;
  }
  return bytes;
}

static int room_for(const DonModel* m) { return gfx_model_room(m == &g_plain ? 0 : pose_bytes(m)); }

// The background of what it wears (DonView.BakeBackground): posed and drawn when it is new or another size, else kept.
// 1: this frame's drawing went to it.
static int draw_back(float fx, float fy, int steady) {
  const DonModel* const m = s_dress.worn && s_dress.worn->back.nprim ? &s_dress.worn->back : NULL;
  if (!m) {
    if (s_back.place >= 0) {
      gfx_model_apart(GFX_MODEL_BACK, 0);
      gfx_model_forget(DON3D_BACK);
    }
    s_back.place = -1;
    s_back.ready = 0;
    return 0;
  }
  const int same = s_back.place >= 0 && s_back.scale == g_scale && s_back.turn == g_rot_y;
  if ((same && s_back.ready && s_back.fx == fx && s_back.fy == fy) || (s_back.ready && !steady)) return 0;
  if (!same) {
    DonWork work = {0};
    s_back.ready = 0;
    s_back.place = gfx_model_apart(GFX_MODEL_BACK, pose_bytes(m));
    if (s_back.place < 0 || !make_one(&work, m)) return 0;
    const DonPose pose = {.anim = DON_ANIM_NORMAL, .scale = g_scale, .turn = g_rot_y};
    pose_into(&work, s_back.place, &pose);
    free_one(&work);
  }
  s_back.ready = gfx_model_draw(s_back.place, -1, DON3D_BACK, DON_RIM * g_scale, fx, fy);
  s_back.scale = g_scale;
  s_back.turn = g_rot_y;
  s_back.fx = fx;
  s_back.fy = fy;
  return s_back.ready;
}

static void still_job(void* arg) {
  (void)arg;
  int waits = 1;
  if (!__atomic_compare_exchange_n(&s_still.job, &waits, 2, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
  const int step = __atomic_load_n(&s_still.step, __ATOMIC_ACQUIRE);
  if (step == STILL_READS) {
    static const DonLook PLAIN = DON_LOOK_DEFAULT;
    DonDress dress;
    const char* const who = s_still.of[s_still.now].who;
    if (s_still.of[s_still.now].dress(who, &dress) && !don_look_same(&dress.look, &PLAIN))
      s_still.outfit = don_outfit_read(&dress, &g_plain, g_bones, g_joints);
  }
  if (step == STILL_POSES) {
    const uint8_t face = g_mot[slot_of(DON_ANIM_NORMAL)].faces[0];
    const DonPose pose = {DON_ANIM_NORMAL, 0, face == 255 ? 0 : face, DON_TINT_NONE, 1.0f, DON_ROT_Y};
    pose_into(&s_still.work, s_still.place, &pose);
  }
  __atomic_store_n(&s_still.step, step + 1, __ATOMIC_RELEASE);
  int at_it = 2;  // unless the game's thread, having seen the step, asks for the next one already
  __atomic_compare_exchange_n(&s_still.job, &at_it, 0, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

static void still_run(int here) {
  __atomic_store_n(&s_still.job, 1, __ATOMIC_RELEASE);
  if (here) still_job(NULL);
  else pictures_run(still_job, NULL);
}

static void still_end(int state) {
  s_still.of[s_still.now].state = state;
  s_still.of[s_still.now].plain = !s_still.outfit;
  s_still.now = -1;
  s_still.over = 0;
  free_one(&s_still.work);
  gfx_model_apart(GFX_MODEL_STILL, 0);
  don_outfit_free(s_still.outfit);
  s_still.outfit = NULL;
}

// LoginPanel.MakeStill, a step a frame. 1: this frame's drawing went to it.
static int draw_still(void) {
  if (s_still.now < 0) {
    for (int i = 0; i < DON3D_STILLS; ++i)
      if (s_still.of[i].state == STILL_WANTED && (s_still.now < 0 || s_still.of[i].turn < s_still.of[s_still.now].turn)) s_still.now = i;
    if (s_still.now < 0) return 0;
    if (!s_still.of[s_still.now].who[0]) {
      s_still.step = STILL_READ;  // it is what the panel opens with
    } else {
      s_still.step = STILL_READS;
      still_run(0);
    }
  }
  const int which = s_still.now, step = __atomic_load_n(&s_still.step, __ATOMIC_ACQUIRE);
  if (step == STILL_READS || step == STILL_POSES) return 0;
  if (s_still.over) {
    still_end(STILL_NONE);
    return 0;
  }
  const int plain = !s_still.outfit;
  if (step == STILL_READ) {
    if (plain && s_still.plain_there) {
      still_end(STILL_THERE);
      return 0;
    }
    const int is = plain ? 1 : don_outfit_ready(s_still.outfit);
    if (!is) return 0;
    const DonModel* const m = plain ? &g_plain : &s_still.outfit->model;
    if (is < 0 || !m->nprim || (s_still.place = gfx_model_apart(GFX_MODEL_STILL, pose_bytes(m))) < 0 || !make_one(&s_still.work, m)) {
      still_end(STILL_FAILED);
      return 0;
    }
    __atomic_store_n(&s_still.step, STILL_POSES, __ATOMIC_RELEASE);
    still_run(!s_still.of[which].who[0]);
  }
  if (__atomic_load_n(&s_still.step, __ATOMIC_ACQUIRE) == STILL_POSED) {
    float x, y;
    area_origin(&x, &y);
    if (!gfx_model_draw(s_still.place, -1, DON3D_BACK + 1 + (plain ? 0 : 1 + which), DON_RIM, x - floorf(x), y - floorf(y))) {
      still_end(STILL_FAILED);
      return 0;
    }
    s_still.of[which].state = STILL_THERE;
    s_still.of[which].plain = plain;
    s_still.plain_there |= plain;
    s_still.step = STILL_THERE;
    return 1;
  }
  if (step == STILL_THERE) still_end(STILL_THERE);  // the memory of its model stays until the GPU is through with it
  return 0;
}

void don3d_still_of(int which, const char* who, int (*dress_of)(const char* who, DonDress* out)) {
  if (which < 0 || which >= DON3D_STILLS || which == s_still.now) return;
  static unsigned turn;
  s_still.of[which].turn = ++turn;
  if (s_still.of[which].state != STILL_NONE && !strcmp(s_still.of[which].who, who)) return;
  if (s_still.of[which].state == STILL_THERE && !s_still.of[which].plain) gfx_model_forget(DON3D_BACK + 2 + which);
  snprintf(s_still.of[which].who, sizeof s_still.of[which].who, "%s", who);
  s_still.of[which].dress = dress_of;
  s_still.of[which].state = STILL_WANTED;
}

void don3d_stills_over(void) {
  s_still.over = s_still.now >= 0;
  for (int i = 0; i < DON3D_STILLS; ++i) {
    if (i == s_still.now && __atomic_load_n(&s_still.step, __ATOMIC_ACQUIRE) != STILL_THERE) continue;
    if (s_still.of[i].state == STILL_THERE && !s_still.of[i].plain) gfx_model_forget(DON3D_BACK + 2 + i);
    s_still.of[i].state = STILL_NONE;
  }
  if (s_still.plain_there) gfx_model_forget(DON3D_BACK + 1);
  s_still.plain_there = 0;
}

// Puts on what don3d_wear asked for, step by step over the frames. 0: the old one is to stay as it was last drawn.
static int dress(void) {
  if (__atomic_load_n(&s_dress.state, __ATOMIC_ACQUIRE) == DRESS_READ) {
    DonOutfit* const made = s_dress.made;
    s_dress.made = NULL;
    __atomic_store_n(&s_dress.state, DRESS_NONE, __ATOMIC_RELEASE);
    if (s_dress.of != s_dress.asked) {  // it was to be another one meanwhile
      don_outfit_free(made);
    } else {
      don_outfit_free(s_dress.next);
      s_dress.next = made;
      s_dress.met = s_dress.of;
      s_dress.changing = made || s_dress.worn;
      if (!made) log_line("the Don's look could not be read");
    }
  }
  if (s_dress.met != s_dress.asked && __atomic_load_n(&s_dress.state, __ATOMIC_ACQUIRE) == DRESS_NONE) {
    static const DonLook DEFAULT = DON_LOOK_DEFAULT;
    if (don_look_same(&s_dress.dress.look, &DEFAULT) || !g_bones) {
      don_outfit_free(s_dress.next);
      s_dress.next = NULL;
      s_dress.met = s_dress.asked;
      s_dress.changing = s_dress.worn != NULL;
    } else {
      s_dress.reads = s_dress.dress;
      s_dress.of = s_dress.asked;
      __atomic_store_n(&s_dress.state, DRESS_WAITS, __ATOMIC_RELEASE);
      pictures_run(read_dress, NULL);
    }
  }
  if (!s_dress.changing) return 1;
  if (s_dress.next) {
    const int is = don_outfit_ready(s_dress.next);
    if (!is) return 1;
    if (is < 0) {
      log_line("no room for the Don's look");
      don_outfit_free(s_dress.next);
      s_dress.next = NULL;
    }
  }
  if (s_started && !poses_quiet()) return 0;
  if (s_frame - s_drawn < POSES_KEEP) return 0;  // the GPU may read the old one yet
  DonModel* model = s_dress.next ? &s_dress.next->model : &g_plain;
  if (!make_work(model)) {
    don_outfit_free(s_dress.next);
    s_dress.next = NULL;
    model = &g_plain;
    if (!make_work(model)) {
      g_loaded = -1;
      return 0;
    }
  }
  g_model = model;
  const float scale = g_scale * g_shown_by;
  g_scale = model == &g_plain ? scale : g_place_scale;
  g_shown_by = scale / g_scale;
  don_outfit_free(s_dress.worn);
  s_dress.worn = s_dress.next;
  s_dress.next = NULL;
  s_dress.changing = 0;
  s_shown_pose.anim = -1;
  s_back.ready = 0;
  s_back.place = -1;
  s_puchi.clip = -1;
  const int places = room_for(model);
  // The heaviest costume takes over four times what the plain Don does, more than a refresh for a pose. Where there is
  // no room for all that coming() foresees a pose stands for two refreshes.
  s_few = places < POSES_WANTED && gfx_model_poses() > 2 * POSES_KEEP;
  if (s_started) poses_again(places);
  s_dress.patience = 30;
  log_line("the Don wears another look: %d vertices, %d triangles, %d sheets of %u KB, room for %d poses", model->verts, model->corners / 3,
           model->nsheet, don_model_texture_bytes(model) / 1024, places);
  return 1;
}

void don3d_prepare(void) {
  ++s_frame;
  if (!s_shown || !don3d_ready() || !gfx_model_ready() || !dress() || slot_of(g_don.cur) < 0) return;
  if (!s_started) {
    poses_start(room_for(g_model), make_pose, DON_AHEAD);
    s_started = 1;
  }
  poses_frame();
  if (draw_still()) return;
  float x, y;
  area_origin(&x, &y);
  const float fx = x - floorf(x), fy = y - floorf(y);
  const DonPose pose = pose_now();
  // While it leaps over from the title its scale is another each frame: none made ahead would be right.
  static float scale;
  const int steady = scale == g_scale;
  scale = g_scale;
  if (draw_back(fx, fy, steady)) return;
  // DonView.Draw: rendered again only when something it shows changed.
  const int there = s_shown_ready && s_shown_fx == fx && s_shown_fy == fy;
  if (there && same_pose(&s_shown_pose, &pose)) return;
  DonPose next[POSES_WANTED];
  const int nexts = steady ? coming(next) : 0;
  // A costume's pose that is not there yet is the thread's to make, and the last picture stands meanwhile: made here it
  // would take the frame. Not for long, or where the picture is of another place.
  if (!s_shown_ready || (g_model == &g_plain && s_shown_pose.anim >= 0)) s_dress.patience = 0;
  const int place = s_dress.patience ? poses_ask(&pose, next, nexts) : poses_get(&pose, next, nexts);
  if (place < 0) {
    if (s_dress.patience) --s_dress.patience;
    return;
  }
  s_dress.patience = g_model == &g_plain ? 0 : 6;
  if (!gfx_model_draw(place, s_back.ready && s_back.scale == g_scale ? s_back.place : -1, 0, DON_RIM * g_scale, fx, fy)) return;
  s_drawn = s_frame;
  s_shown_ready = 1;
  s_shown_pose = pose;
  s_shown_fx = fx;
  s_shown_fy = fy;
}

void don3d_pose(int anim_id, int frame) {
  if (!don3d_ready() || slot_of(anim_id) < 0) return;
  g_don.cur = g_don.requested = anim_id;
  g_don.frame = frame;
  apply_frame_face(&g_don);
}

int don3d_frames(int anim_id) {
  return don3d_ready() && slot_of(anim_id) >= 0 ? g_mot[slot_of(anim_id)].frames : 0;
}

// PuchiAnimGraphic.PickClip, ClipsFor.
static int puchi_clip(const Otanim* a, int anim) {
  int want = DON_PUCHI_IDLE;
  switch (anim) {
    case DON_ANIM_SABI:
    case DON_ANIM_SABI_START: want = DON_PUCHI_GOGO; break;
    case DON_ANIM_COMBO: want = DON_PUCHI_COMBO; break;
    case DON_ANIM_FULL_GAGE: want = otanim_clip_frames(a, DON_PUCHI_FULL_GAUGE) ? DON_PUCHI_FULL_GAUGE : DON_PUCHI_COMBO; break;
    case DON_ANIM_FULL_COMBO:
    case DON_ANIM_BALLOON_SUCCESS: want = DON_PUCHI_HAPPY; break;
    case DON_ANIM_MISS:
    case DON_ANIM_MISS6:
    case DON_ANIM_MISS_NORMAL:
    case DON_ANIM_BALLOON_FAILURE: want = DON_PUCHI_MISS; break;
    case DON_ANIM_NORM_UP:
    case DON_ANIM_NORM_LOOP: want = DON_PUCHI_CLEAR; break;
    case DON_ANIM_BALLOON_LOOP:
    case DON_ANIM_BALLOON_NOBEAT: want = DON_PUCHI_BALLOON; break;
    default: break;
  }
  return otanim_clip_frames(a, want) ? want : DON_PUCHI_IDLE;
}

// Otanim.Pass: how many times the clip is over.
static int puchi_pass(const Otanim* a, int clip, double seconds) {
  const double fps = otanim_clip_fps(a, clip) > 0 ? otanim_clip_fps(a, clip) : 60.0;
  const int n = otanim_clip_frames(a, clip), loop = otanim_clip_loop(a, clip);
  const double at = fmax(0, seconds) * fps;
  if (loop >= 0) return at < n ? 0 : 1 + (int)fmin(1e9, (at - n) / (n - loop));
  return (int)fmin(1e9, n > 1 ? at / (n - 1) : at);
}

// PuchiAnimGraphic.Advance.
static void puchi_advance(const Otanim* a) {
  const int want = puchi_clip(a, g_don.cur);
  if (s_puchi.clip < 0 || (want != s_puchi.clip && (s_puchi.clip == DON_PUCHI_IDLE ||
                                                    puchi_pass(a, s_puchi.clip, (s_puchi.ms - s_puchi.since) / 1000.0) > s_puchi.pass))) {
    s_puchi.clip = want;
    s_puchi.since = s_puchi.ms;
  }
  s_puchi.pass = puchi_pass(a, s_puchi.clip, (s_puchi.ms - s_puchi.since) / 1000.0);
}

// DonView.DrawPuchi, DrawPuchiAnim: beside the Don's feet, over it.
static void draw_puchi(float dx, float alpha) {
  const DonOutfit* const o = s_dress.worn;
  if (!o || (!o->puchi.w && !o->puchi_anim) || alpha <= 0.0f) return;
  const float s = 1.5f * g_scale * g_shown_by, size = 150.0f * s * 0.5f;
  const float cx = (g_spot_x + dx - 90.0f * s) * 0.5f;
  float cy = (g_spot_y - 120.0f * s) * 0.5f + 2.0f;
  if (o->puchi_anim) {
    float w, h;
    otanim_view(o->puchi_anim, &w, &h);
    if (w <= 0.0f || h <= 0.0f) return;
    puchi_advance(o->puchi_anim);
    const float fit = fminf(size / w, size / h);
    const double fps = otanim_clip_fps(o->puchi_anim, s_puchi.clip);
    const int n = otanim_clip_frames(o->puchi_anim, s_puchi.clip);
    double seconds = (s_puchi.ms - s_puchi.since) / 1000.0;
    // PuchiAnimGraphic.PlaySeconds: one that is not a loop begins again.
    if (otanim_clip_loop(o->puchi_anim, s_puchi.clip) < 0) seconds = n > 1 ? fmod(seconds, (n - 1) / (fps > 0 ? fps : 60.0)) : 0;
    const float x = cx - w * fit * 0.5f, y = cy - h * fit * 0.5f;
    // The streak's black at 0.35 leaves 0.65 of the light, which is 211 of the values.
    if (g_don.tint == DON_TINT_FULL) otanim_draw_other(o->puchi_anim, s_puchi.clip, seconds, x, y, w * fit, h * fit, alpha);
    else otanim_draw_clip(o->puchi_anim, s_puchi.clip, seconds, x, y, w * fit, h * fit, alpha, g_don.tint == DON_TINT_STREAK ? 211.0f / 255.0f : 1.0f, NULL, 0);
    return;
  }
  const double frame_ms = 850.0;  // whatever the tempo
  const double ms = g_now_ms > 0 ? g_now_ms : 0;
  const int second = (int)fmod(ms / frame_ms, 2.0);
  cy += sinf((float)fmod(ms / frame_ms * M_PI, 2 * M_PI)) * 6.0f * s * 0.5f;
  const float h = (float)o->puchi.h * 0.5f;
  const GfxPiece piece = {0, second ? h : 0, (float)o->puchi.w, h, cx - size * 0.5f, cy - size * 0.5f, size, size};
  gfx_texture_draw_pieces(o->puchi.tex[g_don.tint], &piece, 1, OTPV_RGBA(255, 255, 255, (uint32_t)(alpha * 255.0f + 0.5f)));
}

void don3d_draw(void) { don3d_draw_at(0.0f, 1.0f); }

void don3d_draw_at(float dx, float alpha) {
  if (!s_shown || !don3d_ready()) return;
  if (gfx_model_ready()) {
    float x, y;
    area_origin(&x, &y);
    if (s_shown_ready) {
      const float by = g_shown_by, shown_x = floorf(x) + dx * 0.5f + (g_spot_x * 0.5f - floorf(x)) * (1.0f - by);
      const float shown_y = floorf(y) + (g_spot_y * 0.5f + 2.0f - floorf(y)) * (1.0f - by);
      if (s_back.ready) gfx_model_show(DON3D_BACK, shown_x, shown_y, by, alpha);
      gfx_model_show(0, shown_x, shown_y, by, alpha);
      draw_puchi(dx, alpha);
    }
    return;
  }
  draw_painter(dx, alpha);
  draw_puchi(dx, alpha);
}

void don3d_place_still(void) {
  don3d_place(960.0f, 540.0f, 1.0f, DON_ANIM_NORMAL);
  don3d_pose(DON_ANIM_NORMAL, 0);
}

void don3d_still(int which, float x, float y, float scale, float alpha) {
  if (!s_shown || !don3d_ready() || !gfx_model_ready()) return;
  if (which < 0 || which >= DON3D_STILLS || s_still.of[which].state != STILL_THERE) return;
  float ax, ay;
  area_origin(&ax, &ay);
  gfx_model_show(DON3D_BACK + 1 + (s_still.of[which].plain ? 0 : 1 + which), x * 0.5f - (g_spot_x * 0.5f - floorf(ax)) * scale, y * 0.5f + 2.0f - (g_spot_y * 0.5f + 2.0f - floorf(ay)) * scale,
                 scale, alpha);
}
