// OurTaikoPlay's 3D Don: Chara3D (motion stepping, face, colours, outline), and for the play screen
// DonLaneDriver (gogo / gauge / clear / miss / balloon / kusudama reactions). Data is baked by
// port/tools/don_bake.py from Resources/Chara (cos/0.glb, animations.glb, face/face_000000.png).
#include "don3d.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asset_io.h"
#include "don_poses.h"
#include "gfx.h"
#include "skin.h"
#include "work.h"

// The console's CPU takes several ms of a frame's 16 for the model unless four vertices are done at a time.
// The plain C it stands for is what the host runs; port/app/tests/don_test.c built with -DDON_NEON=1 has the other.
#if defined __vita__ && !defined DON_NEON
#define DON_NEON 1
#endif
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
#define DON_MAX_VERTS 2048
#define DON_MAX_IDX 8192
#define DON_MAX_JOINTS 64
#define DON_FACE_CELL 128
#define DON_MAX_SUBTRIS 12000
#define DON_MAX_DYN 20000
#define DON_MAX_DRAW_VERTS (DON_MAX_SUBTRIS * 3)

typedef struct {
  float px, py, pz;
  float nx, ny, nz;
  float u, v;
  float thick;
  uint8_t j[4];
  float w[4];
} DonVertex;  // 56 bytes, matches don_bake.py

typedef struct {
  int anim_id, frames;
  const float* deq;        // [joint][12] (min, step)
  const uint16_t* mats;    // frames * joints * 12
  const uint8_t* faces;    // frames (255 = leave the face alone)
} DonMotion;

typedef struct {
  int kind;  // 0 body, 1 facehip, 2 face plane
  int vcount, icount, base;
  const DonVertex* verts;
  const uint16_t* idx;
} DonPrim;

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
static int g_joints = 0, g_nmot = 0, g_nprim = 0, g_total_verts = 0;
static DonMotion g_mot[32];
static int g_slot[128];
static DonPrim g_prim[8];
static GfxTexture* g_tex[3][3];  // [tint][kind]
static int g_face_count = 12;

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

// What a pose is worked out in: the game's, and the second thread's.
#define DON_MAX_LINE 4096
typedef struct {
  DonPose of;                       // vert and line are of this one
  float rot[9];
  GfxModelVertex vert[DON_MAX_VERTS];  // on the 640x640 area, the sheet's raw UV
  GfxModelVertex line[DON_MAX_VERTS];  // the same pushed out for the outline
  float nz[DON_MAX_VERTS];             // view-space normal z, + toward the camera
#if DON_NEON
  int32_t at[DON_MAX_VERTS][2], line_at[DON_MAX_VERTS][2];  // x, y in 1/64: whole numbers compare faster
#endif
  GfxModelVertex mv[DON_MAX_LINE];
  uint16_t mi[DON_MAX_IDX];
} DonWork;
static DonWork s_work[2];
#if DON_NEON
// The vertices that hang on the same joints by the same weights, by four: position, normal and thickness, and
// which ones they are.
typedef struct { float px[4], py[4], pz[4], nx[4], ny[4], nz[4], thick[4]; uint16_t at[4]; } DonFour;
typedef struct { const DonVertex* bound; int count, four; } DonSet;
static DonFour* s_fours;
static DonSet s_sets[256];
static int s_set_n = 0;
#endif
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

static void set_anim(DonState* s, int anim_id) {
  if (!don3d_ready()) return;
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
  if (g_loaded != 1) return;
  const double step = now_ms - g_now_ms;
  if (step > 12.0 && step < 22.0) g_step_ms = step;  // a refresh; not after a stall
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
  if (!g_loaded) return;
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
  if (!g_loaded) return;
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
  if (!g_loaded) return;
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
}

void don3d_move(float x, float y) {
  g_spot_x = x;
  g_spot_y = y;
}

void don3d_scale(float scale) {
  if (scale != g_scale) set_pose(scale, g_rot_y);
}

void don3d_place(float x, float y, float scale, int anim_id) {
  don3d_reset();
  don3d_move(x, y);
  set_pose(scale, DON_ROT_Y);
  g_don.bpm = 100.0;
  g_don.beat_adv = 0;  // no chart: the motion runs on the clock
  g_don.beat = -1e18;
  don3d_set_anim(anim_id);
}

static void set_pose(float scale, float rot_y) {
  g_scale = scale;
  g_rot_y = rot_y;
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

#if DON_NEON
static int same_binding(const DonVertex* a, const DonVertex* b) {
  return !memcmp(a->j, b->j, sizeof a->j) && !memcmp(a->w, b->w, sizeof a->w);
}

static int make_sets(void) {
  static uint8_t of[DON_MAX_VERTS];
  int fours = 0;
  s_set_n = 0;
  for (int pi = 0; pi < g_nprim; ++pi)
    for (int vi = 0; vi < g_prim[pi].vcount; ++vi) {
      const DonVertex* v = &g_prim[pi].verts[vi];
      int k = 0;
      while (k < s_set_n && !same_binding(s_sets[k].bound, v)) ++k;
      if (k == (int)(sizeof s_sets / sizeof *s_sets)) return 0;
      if (k == s_set_n) s_sets[s_set_n++] = (DonSet){v, 0, 0};
      ++s_sets[k].count;
      of[g_prim[pi].base + vi] = (uint8_t)k;
    }
  for (int k = 0; k < s_set_n; ++k) {
    s_sets[k].four = fours;
    fours += (s_sets[k].count + 3) / 4;
    s_sets[k].count = 0;
  }
  free(s_fours);
  s_fours = (DonFour*)calloc((size_t)fours, sizeof *s_fours);
  if (!s_fours) return 0;
  for (int pi = 0; pi < g_nprim; ++pi)
    for (int vi = 0; vi < g_prim[pi].vcount; ++vi) {
      const DonVertex* v = &g_prim[pi].verts[vi];
      const int at = g_prim[pi].base + vi;
      DonSet* set = &s_sets[of[at]];
      DonFour* f = &s_fours[set->four + set->count / 4];
      const int k = set->count++ % 4;
      f->at[k] = (uint16_t)at;
      f->px[k] = v->px;
      f->py[k] = v->py;
      f->pz[k] = v->pz;
      f->nx[k] = v->nx;
      f->ny[k] = v->ny;
      f->nz[k] = v->nz;
      f->thick[k] = v->thick;
      for (int by = 0; by < 2; ++by) {
        s_work[by].vert[at].u = v->u;
        s_work[by].vert[at].v = v->v;
        s_work[by].line[at].u = s_work[by].line[at].v = 0.0f;
      }
    }
  return 1;
}
#endif

// The sheets' pixels, from don3d_read to the textures.
static struct { uint32_t* px; GfxTexture* tex; int w, h, opaque; } s_sheets[3][3];  // `tex`: there was room for it already
static void drop_sheets(void) {
  for (int i = 0; i < 9; ++i) {
    free(s_sheets[i / 3][i % 3].px);
    gfx_texture_free(s_sheets[i / 3][i % 3].tex);
  }
  memset(s_sheets, 0, sizeof s_sheets);
}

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
  g_nprim = (int)rd32(g_bin + 16);
  if (version != 1 || g_joints > DON_MAX_JOINTS || g_nmot > 32 || g_nprim > 8) {
    fprintf(stderr, "don3d: unsupported data (v%u, %d joints, %d motions, %d prims)\n", version,
            g_joints, g_nmot, g_nprim);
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
  const size_t deq_off = off + (size_t)g_nprim * 20;
  for (int i = 0; i < g_nmot; ++i) g_mot[i].deq = (const float*)(g_bin + deq_off + (size_t)i * g_joints * 12 * 8);
  int base = 0;
  for (int i = 0; i < g_nprim; ++i) {
    DonPrim* p = &g_prim[i];
    p->kind = (int)rd32(g_bin + off);
    p->vcount = (int)rd32(g_bin + off + 4);
    p->icount = (int)rd32(g_bin + off + 8);
    const size_t v_off = rd32(g_bin + off + 12);
    const size_t i_off = rd32(g_bin + off + 16);
    off += 20;
    p->verts = (const DonVertex*)(g_bin + v_off);
    p->idx = (const uint16_t*)(g_bin + i_off);
    p->base = base;
    base += p->vcount;
    if (p->icount > DON_MAX_IDX) {
      fprintf(stderr, "don3d: too many corners (%d)\n", p->icount);
      return 0;
    }
  }
  if (base > DON_MAX_VERTS || g_nprim <= 0) {
    fprintf(stderr, "don3d: too many vertices (%d)\n", base);
    return 0;
  }
  g_total_verts = base;
#if DON_NEON
  if (!make_sets()) return 0;
#endif
  static const char* const tex_names[3] = {"body", "facehip", "face"};
  static const char* const tint_names[3] = {"", "_streak", "_full"};
  for (int t = 0; t < 3; ++t) {
    for (int i = 0; i < 3; ++i) {
      snprintf(path, sizeof path, "don/%s%s.png", tex_names[i], tint_names[t]);
      s_sheets[t][i].px = skin_read(path, &s_sheets[t][i].w, &s_sheets[t][i].h);
      if (!s_sheets[t][i].px) {
        fprintf(stderr, "don3d: missing texture %s\n", path);
        return 0;
      }
      uint32_t all = 0xFFFFFFFFu;
      for (int k = 0; k < s_sheets[t][i].w * s_sheets[t][i].h; ++k) all &= s_sheets[t][i].px[k];
      s_sheets[t][i].opaque = all >> 24 == 255;
      s_sheets[t][i].tex = gfx_texture_ahead(s_sheets[t][i].px, s_sheets[t][i].w, s_sheets[t][i].h);
      if (s_sheets[t][i].tex) {
        free(s_sheets[t][i].px);
        s_sheets[t][i].px = NULL;
      }
    }
  }
  printf("don3d: read %d joints, %d motions, %d prims, %d vertices (bin %u KB)\n", g_joints,
         g_nmot, g_nprim, g_total_verts, (unsigned)(len / 1024));
  return 1;
}

void don3d_read(void) {
  if (!g_loaded) g_loaded = read_files() ? 2 : -1;
}

static int make_textures(void) {
  g_loaded = -1;
  for (int i = 0; i < 9; ++i) {
    GfxTexture** const to = &g_tex[i / 3][i % 3];
    *to = s_sheets[i / 3][i % 3].tex;
    s_sheets[i / 3][i % 3].tex = NULL;
    if (!*to) *to = gfx_texture_create(s_sheets[i / 3][i % 3].px, s_sheets[i / 3][i % 3].w, s_sheets[i / 3][i % 3].h);
    if (!*to) break;
    if (s_sheets[i / 3][i % 3].opaque) gfx_texture_opaque(*to);
  }
  drop_sheets();
  if (!g_tex[2][2]) return 0;
  const int fh = gfx_texture_height(g_tex[0][2]);
  g_face_count = fh > 0 ? (fh / DON_FACE_CELL) : 12;
  if (g_face_count < 1) g_face_count = 1;
  g_loaded = 1;
  return 1;
}

void don3d_set_root(const char* skin_root) {
  if (!skin_root) skin_root = "";
  snprintf(g_root, sizeof g_root, "%s", skin_root);
  poses_prepare();
}

static int s_shown = 1;
void don3d_show(int on) { s_shown = on; }

int don3d_ready(void) {
  don3d_read();
  if (g_loaded == 2) make_textures();
  return g_loaded > 0;
}

void don3d_shutdown(void) {
  poses_stop();
  s_started = 0;
  for (int t = 0; t < 3; ++t) {
    for (int i = 0; i < 3; ++i) {
      if (g_tex[t][i]) gfx_texture_free(g_tex[t][i]);
      g_tex[t][i] = NULL;
    }
  }
  drop_sheets();
  s_shown_ready = 0;
  s_work[0].of.anim = -1;
#if DON_NEON
  free(s_fours);
  s_fours = NULL;
#endif
  free(g_bin);
  g_bin = NULL;
  g_loaded = 0;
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

static void pose_set(DonWork* work, const DonSet* set, const float* B, float zk) {
  const float32x4_t push = vdupq_n_f32(DON_OUTLINE * work->of.scale);
  for (int i = 0; i < set->count; i += 4) {
    const DonFour* f = &s_fours[set->four + i / 4];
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

static void blend_joints(const DonVertex* v, float joints[][12], float B[12]) {
  memset(B, 0, 12 * sizeof *B);
  for (int i = 0; i < 4; ++i) {
    const float w = v->w[i];
    if (w == 0.0f || v->j[i] >= g_joints) continue;
    for (int c = 0; c < 12; ++c) B[c] += w * joints[v->j[i]][c];
  }
}

static void compute_pose(DonWork* work, const DonPose* pose) {
  const DonMotion* m = &g_mot[slot_of(pose->anim)];
  if (work->of.turn != pose->turn || !work->rot[4]) turn_to(work->rot, pose->turn);
  work->of = *pose;
  const int nj = g_joints;
  const float size = DON_SIZE * pose->scale;
  // ModelMatrix, T(anchor) * S(size) * RotationXyz, after each joint's.
  // z is GfxModelVertex's, 0..1 over 2 * DON_SIZE with the Don in the middle.
  const float zk = 1.0f / (2.0f * DON_SIZE);
  const uint16_t* q = m->mats + (size_t)pose->frame * (size_t)nj * 12;
  float joints[DON_MAX_JOINTS][12];
  for (int k = 0; k < nj; ++k) {
    float M[12];
    for (int c = 0; c < 12; ++c) {
      const float* mnst = &m->deq[(k * 12 + c) * 2];
      M[c] = mnst[0] + (float)q[k * 12 + c] * mnst[1];
    }
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 4; ++c)
        joints[k][4 * r + c] = size * (work->rot[3 * r] * M[c] + work->rot[3 * r + 1] * M[4 + c] + work->rot[3 * r + 2] * M[8 + c]);
  }
#if DON_NEON
  for (int k = 0; k < s_set_n; ++k) {
    float B[12];
    blend_joints(s_sets[k].bound, joints, B);
    pose_set(work, &s_sets[k], B, zk);
  }
#else
  for (int pi = 0; pi < g_nprim; ++pi) {
    const DonPrim* p = &g_prim[pi];
    // Runs of vertices hang on the same joints by the same weights (53 sets for 1849 of them), so
    // the joints' matrices are blended rather than what each makes of the vertex.
    const DonVertex* bound = NULL;
    float B[12];
    for (int vi = 0; vi < p->vcount; ++vi) {
      const DonVertex* v = &p->verts[vi];
      if (!bound || memcmp(v->j, bound->j, sizeof v->j) != 0 || memcmp(v->w, bound->w, sizeof v->w) != 0) {
        bound = v;
        blend_joints(v, joints, B);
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
      o->u = v->u;
      o->v = v->v;
      l->u = l->v = 0.0f;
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

// Chara3D.Draw: the model's front faces (glTF winding), the face plate after the opaque parts, all
// under the depth test.
static void draw_model_faces(DonWork* work, int place) {
  for (int stage = 0; stage < 2; ++stage) {
    for (int pi = 0; pi < g_nprim; ++pi) {
      const DonPrim* p = &g_prim[pi];
      if ((p->kind == 2) != (stage == 1)) continue;
      const GfxModelVertex* verts = &work->vert[p->base];
      // Chara3D.ApplyFace: the face plate shows one cell of the sheet; the others repeat theirs.
      if (p->kind == 2) {
        const float mv = 1.0f / (float)g_face_count;
        for (int i = 0; i < p->vcount; ++i) {
          work->mv[i] = verts[i];
          work->mv[i].v = (verts[i].v + (float)work->of.face) * mv;
        }
        verts = work->mv;
      }
      int n = 0;
      for (int t = 0; t + 2 < p->icount; t += 3) {
        const uint16_t* i = &p->idx[t];
        if (turns(work, 0, p->base + i[0], p->base + i[1], p->base + i[2]) >= 0) continue;
        work->mi[n++] = i[0];
        work->mi[n++] = i[1];
        work->mi[n++] = i[2];
      }
      gfx_model_textured(place, g_tex[work->of.tint][p->kind], verts, p->vcount, work->mi, n);
    }
  }
}

// The black line (pass 1): the back faces pushed out, less the part whose interpolated normal is
// turned toward the camera. The shader discards that per pixel; the normal is linear over a
// triangle under this orthographic camera, so cutting the triangle at the same value is the same.
static void draw_model_outline(DonWork* work, int place) {
  const int max_v = DON_MAX_LINE, max_i = DON_MAX_IDX;
  // The model's own vertices, and after them those the cuts make.
  int nv = g_total_verts, ni = 0;
  memcpy(work->mv, work->line, (size_t)nv * sizeof *work->mv);
  for (int pi = 0; pi < g_nprim; ++pi) {
    const DonPrim* p = &g_prim[pi];
    if (p->kind == 2) continue;
    for (int t = 0; t + 2 < p->icount; t += 3) {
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
          const GfxModelVertex* from = &work->line[at[k]];
          const GfxModelVertex* to = &work->line[at[j]];
          GfxModelVertex* cut = &work->mv[nv];
          *cut = *from;
          cut->x += (to->x - from->x) * w;
          cut->y += (to->y - from->y) * w;
          cut->z += (to->z - from->z) * w;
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
  gfx_model_solid(place, work->mv, nv, work->mi, ni, outline_color(work->of.tint));
}

static void area_origin(float* x, float* y) {
  *x = (g_spot_x - DON_ANCHOR_X) * 0.5f;
  *y = (g_spot_y - DON_ANCHOR_Y) * 0.5f + 2.0f;
}

static DonPose pose_of(const DonState* s) {
  const int last = g_mot[slot_of(s->cur)].frames - 1;
  return (DonPose){s->cur, s->frame < last ? s->frame : last, s->face, s->tint, g_scale, g_rot_y};
}
static DonPose pose_now(void) { return pose_of(&g_don); }

static int same_pose(const DonPose* a, const DonPose* b) {
  return a->anim == b->anim && a->frame == b->frame && a->face == b->face && a->tint == b->tint && a->scale == b->scale && a->turn == b->turn;
}

static void make_pose(int by, int place, const DonPose* pose) {
  DonWork* work = &s_work[by];
  compute_pose(work, pose);
  gfx_model_pose(place);
  draw_model_faces(work, place);
  draw_model_outline(work, place);
}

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
      DonState then = g_don;
      double never = -1.0;
      set_anim(&then, may[k]);
      if (may[k] == DON_ANIM_FULL_GAGE) then.tint = DON_TINT_FULL;
      if (may[k] == DON_ANIM_MISS6) then.tint = DON_TINT_STREAK;
      for (int j = 1; j <= 2; ++j) {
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
  for (int pi = 0; pi < g_nprim; ++pi) {
    const DonPrim* p = &g_prim[pi];
    if (p->kind == 2) continue;
    const int ntri = p->icount / 3;
    int n = 0;
    for (int t = 0; t < ntri; ++t) {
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
  for (int pi = 0; pi < g_nprim; ++pi) {
    const DonPrim* p = &g_prim[pi];
    const int ntri = p->icount / 3;
    // No per-pixel depth buffer: the face plate sits on the drum's opening at almost the same
    // depth as the rim's inner wall, so bias it a little toward the camera (the face plane a
    // little more), where the source's depth test puts it.
    const float bias = p->kind == 1 ? -0.045f * DON_SIZE : p->kind == 2 ? -0.065f * DON_SIZE : 0.0f;
    for (int t = 0; t < ntri; ++t) {

      const int a = don_add_vert(p->base + p->idx[t * 3]);
      const int b = don_add_vert(p->base + p->idx[t * 3 + 1]);
      const int c = don_add_vert(p->base + p->idx[t * 3 + 2]);
      if (a < 0 || b < 0 || c < 0) break;
      don_emit_tri(pi, bias, a, b, c, 0);
    }
  }
  qsort(s_tris, (size_t)s_tri_n, sizeof(DonTri), tri_cmp);
  const float fcount = (float)g_face_count > 0.0f ? (float)g_face_count : 12.0f;
  int i = 0;
  while (i < s_tri_n) {
    const int pi = s_tris[i].prim;
    const DonPrim* p = &g_prim[pi];
    const GfxTexture* tex = g_tex[g_don.tint][p->kind];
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
        if (p->kind == 2) {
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

void don3d_prepare(void) {
  if (!s_shown || !don3d_ready() || !gfx_model_ready() || slot_of(g_don.cur) < 0) return;
  if (!s_started) {
#ifdef __vita__
    poses_start(gfx_model_poses(), make_pose, 1);
#else
    poses_start(gfx_model_poses(), make_pose, 0);
#endif
    s_started = 1;
  }
  poses_frame();
  float x, y;
  area_origin(&x, &y);
  const float fx = x - floorf(x), fy = y - floorf(y);
  const DonPose pose = pose_now();
  // DonView.Draw: rendered again only when something it shows changed.
  const int there = s_shown_ready && s_shown_fx == fx && s_shown_fy == fy;
  if (there && same_pose(&s_shown_pose, &pose)) return;
  DonPose next[POSES_WANTED];
  // While it leaps over from the title its scale is another each frame: none made ahead would be right.
  static float scale;
  const int steady = scale == g_scale;
  scale = g_scale;
  const int place = poses_get(&pose, next, steady ? coming(next) : 0);
  if (place < 0) return;
  gfx_model_draw(place, DON_RIM * g_scale, fx, fy);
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

void don3d_draw(void) { don3d_draw_at(0.0f, 1.0f); }

void don3d_draw_at(float dx, float alpha) {
  if (!s_shown || !don3d_ready()) return;
  if (gfx_model_ready()) {
    float x, y;
    area_origin(&x, &y);
    if (s_shown_ready) gfx_model_show(floorf(x) + dx * 0.5f, floorf(y), 1, alpha);
    return;
  }
  draw_painter(dx, alpha);
}

void don3d_place_still(void) {
  don3d_place(960.0f, 540.0f, 1.0f, DON_ANIM_NORMAL);
  don3d_pose(DON_ANIM_NORMAL, 0);
}

void don3d_still(float x, float y, float scale, float alpha) {
  if (!s_shown || !don3d_ready() || !gfx_model_ready() || !s_shown_ready) return;
  float ax, ay;
  area_origin(&ax, &ay);
  gfx_model_show(x * 0.5f - (g_spot_x * 0.5f - floorf(ax)) * scale, y * 0.5f + 2.0f - (g_spot_y * 0.5f + 2.0f - floorf(ay)) * scale, scale, alpha);
}
