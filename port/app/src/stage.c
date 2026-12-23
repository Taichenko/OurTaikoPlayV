#include "stage.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "otanim.h"

static char g_dir[256] = "";
static GfxTexture* g_picture = NULL;  // the chart's BGIMAGE
static Otanim* g_header = NULL;
static Otanim* g_header_clear = NULL;
static Otanim* g_scene = NULL;
static Otanim* g_scene_clear = NULL;
static Otanim* g_footer = NULL;
static Otanim* g_crowd_full = NULL;
static Otanim* g_crowd_release = NULL;
static Otanim* g_dancers[5] = {NULL, NULL, NULL, NULL, NULL};
static int g_tried_header = 0, g_tried_scene = 0, g_tried_footer = 0, g_tried_header_clear = 0;
static int g_tried_scene_clear = 0;
static double g_scene_clear_t0 = 0.0;  // song seconds the current clear scene started at
static float g_clear_prev = 0.0f;      // previous frame's clear alpha (rising-edge detection)
// Crowd (StageBandView: ClearClip "full", release clip "release"): shown while the gauge is full,
// its beats count since the full state changed (Bpm), release plays out while beats <= its length.
static int g_crowd_tried = 0, g_crowd_was_full = 0, g_crowd_showing = 0;
static double g_crowd_beats = 0.0, g_crowd_prev_s = NAN;

// ---- StageRendaView.cs: what a drumroll hit throws -----------------------------------------
// renda/common_0 has six one-shot clips hit_0..hit_5 (60 fps, 1.72..2.23 s). Each hit plays a
// random clip once over the whole 1920x1080 play area at a random offset within the catalog's
// hit spread (common_0: [375, 15]); any number can be out at once, the newest on top.
#define RENDA_CLIPS 6
#define RENDA_SLOTS 24
static Otanim* g_renda[RENDA_CLIPS];
static int g_renda_tried = 0;
static double g_renda_start[RENDA_SLOTS];
static int g_renda_clip[RENDA_SLOTS];
static float g_renda_dx[RENDA_SLOTS], g_renda_dy[RENDA_SLOTS];
static int g_renda_next = 0;
static double g_renda_now = 0.0;
static unsigned int g_renda_seed = 0x9E3779B9u;

static unsigned int renda_rand(void) {
  unsigned int x = g_renda_seed;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  g_renda_seed = x;
  return x;
}
static float renda_rand01(void) { return (float)(renda_rand() & 0xFFFFFFu) / 16777216.0f; }

static void renda_load(void) {
  g_renda_tried = 1;
  for (int i = 0; i < RENDA_CLIPS; ++i) {
    char name[32];
    snprintf(name, sizeof name, "hit_%d", i);
    g_renda[i] = otanim_load(g_dir, "renda/common_0", name);
  }
  for (int i = 0; i < RENDA_SLOTS; ++i) {
    g_renda_start[i] = -1e12;
    g_renda_clip[i] = 0;
    g_renda_dx[i] = g_renda_dy[i] = 0.0f;
  }
  g_renda_next = 0;
}

void stage_renda_hit(void) {
  if (!g_dir[0]) return;
  if (!g_renda_tried) renda_load();
  int pick = -1;
  const int first = (int)(renda_rand() % (unsigned)RENDA_CLIPS);
  for (int k = 0; k < RENDA_CLIPS; ++k) {
    const int c = (first + k) % RENDA_CLIPS;
    if (g_renda[c]) { pick = c; break; }
  }
  if (pick < 0) return;
  const int slot = g_renda_next;
  g_renda_next = (g_renda_next + 1) % RENDA_SLOTS;
  g_renda_clip[slot] = pick;
  g_renda_start[slot] = g_renda_now;
  g_renda_dx[slot] = (renda_rand01() * 2.0f - 1.0f) * 375.0f;
  g_renda_dy[slot] = (renda_rand01() * 2.0f - 1.0f) * 15.0f;
}

// ---- DancerTroupe.cs (Core/DancerTroupe.cs): Nijiiro ArcadeDancerGroup ---------------------
// The whole troupe shares one playhead advancing BeatFrames per beat; every dancer's dance is a
// pure function of it. Three dance from the start, the fourth joins from half a gauge and the
// fifth with the clear state. Ways in/out take MoveSeconds whatever the tempo and start on a
// phrase. Slots: centre, left, right, far left, far right (the rig files common_0_0..4).
#define DN_MAX 5
#define DN_BEAT_FRAMES 40
#define DN_PHRASE 80
#define DN_MOVE_SECONDS 0.5
#define DN_DANCE 80      // StageTroupe.dance default
#define DN_LEAVE 720     // StageTroupe.leave default
enum { DN_IDLE = 0, DN_IN, DN_DANCE_STATE, DN_OUT };
typedef struct {
  int state;
  double start, join, exit;
} DancerSlot;
static DancerSlot g_dn[DN_MAX];
static int g_dn_members = 0;
static int g_dn_least = 3;  // leadFirst false: DancerTroupe.MinDancers
static int g_dn_active = 0;
static double g_dn_now = NAN, g_dn_clock = 0.0, g_dn_frame = 0.0, g_dn_rate = 0.0;
static double g_dn_shown = NAN;
static int g_dn_frames[DN_MAX];
static int g_dn_ready = 0;

static double dn_in_frames(void) {
  const double rate = g_dn_rate > 0.0 ? g_dn_rate : 80.0;
  return DN_DANCE > 0 ? DN_MOVE_SECONDS * rate : 0.0;
}
static double dn_phrase_at_or_after(double frame, double dance) {
  return dance + ceil((frame - dance) / (double)DN_PHRASE) * (double)DN_PHRASE;
}
static int dn_progress(int frames, double start) {
  return (int)floor((double)frames * (g_dn_clock - start) / DN_MOVE_SECONDS);
}
static void dn_enter(int slot) {
  DancerSlot* d = &g_dn[slot];
  d->state = DN_IN;
  if (isnan(g_dn_now)) { d->join = NAN; return; }  // opening troupe: Advance places it
  const double rate = g_dn_rate > 0.0 ? g_dn_rate : 80.0;
  d->join = dn_phrase_at_or_after(g_dn_frame + dn_in_frames(), DN_DANCE);
  d->start = g_dn_clock + (d->join - g_dn_frame) / rate - (DN_DANCE > 0 ? DN_MOVE_SECONDS : 0.0);
}
static void dn_leave(int slot) {
  DancerSlot* d = &g_dn[slot];
  if (d->state == DN_IDLE || d->state == DN_OUT) return;
  if (d->state == DN_IN && !(g_dn_frame >= d->join)) { d->state = DN_IDLE; return; }
  d->exit = dn_phrase_at_or_after(g_dn_frame, DN_DANCE);
  d->start = NAN;
  d->state = DN_OUT;
}
static void dn_assemble(int count) {
  if (count < 0) count = 0;
  if (count > g_dn_members) count = g_dn_members;
  while (g_dn_active < count) dn_enter(g_dn_active++);
  while (g_dn_active > count) dn_leave(--g_dn_active);
}
static void dn_restart(void) {
  for (int i = 0; i < DN_MAX; ++i) {
    g_dn[i].state = DN_IDLE;
    g_dn[i].start = g_dn[i].join = g_dn[i].exit = NAN;
  }
  g_dn_now = NAN;
  g_dn_clock = 0.0;
  g_dn_frame = 0.0;
  g_dn_rate = 0.0;
  g_dn_active = 0;
  g_dn_shown = NAN;
  dn_assemble(g_dn_least);
}
static void dn_advance(double time, double bpm) {
  bpm = fabs(bpm);
  g_dn_rate = (bpm > 0 ? bpm : 120.0) / 60.0 * DN_BEAT_FRAMES;
  if (isnan(g_dn_now)) {
    g_dn_now = time;
    if (g_dn_members > 0) g_dn_frame = DN_DANCE - dn_in_frames();
    for (int i = 0; i < g_dn_members; ++i)
      if (g_dn[i].state == DN_IN) { g_dn[i].join = DN_DANCE; g_dn[i].start = g_dn_clock; }
  }
  double elapsed = time - g_dn_now;
  if (elapsed < 0) elapsed = 0;
  g_dn_now = time;
  g_dn_clock += elapsed;
  g_dn_frame += elapsed * g_dn_rate;
  for (int i = 0; i < g_dn_members; ++i) {
    if (g_dn[i].state == DN_IN && g_dn_frame >= g_dn[i].join) g_dn[i].state = DN_DANCE_STATE;
    else if (g_dn[i].state == DN_OUT && g_dn_frame >= g_dn[i].exit) {
      if (isnan(g_dn[i].start)) g_dn[i].start = g_dn_clock - (g_dn_frame - g_dn[i].exit) / g_dn_rate;
      if (g_dn_clock - g_dn[i].start >= DN_MOVE_SECONDS) g_dn[i].state = DN_IDLE;
    }
  }
}
static int dn_frame_of(int slot) {
  const DancerSlot* d = &g_dn[slot];
  const int frames = g_dn_frames[slot];
  if (frames <= 0) return -1;
  switch (d->state) {
    case DN_IDLE:
      return -1;
    case DN_IN: {
      if (isnan(g_dn_now) || g_dn_clock < d->start || DN_DANCE == 0) return -1;
      const int f = dn_progress(DN_DANCE, d->start);
      return f > DN_DANCE - 1 ? DN_DANCE - 1 : f;
    }
    case DN_OUT: {
      if (!isnan(d->start)) {
        const int f = DN_LEAVE + dn_progress(frames - DN_LEAVE, d->start);
        return f >= frames ? -1 : f;
      }
      break;  // falling through to the looped dance while waiting for the exit phrase
    }
    default:
      break;
  }
  const double span = (double)(DN_LEAVE - DN_DANCE);
  if (span <= 0.0) return DN_DANCE;
  double looped = fmod(g_dn_frame - DN_DANCE, span);
  if (looped < 0.0) looped += span;
  return DN_DANCE + (int)floor(looped);
}

static void dn_load_rigs(void) {
  g_dn_members = 0;
  for (int i = 0; i < DN_MAX; ++i) {
    char name[32];
    snprintf(name, sizeof name, "dancers/common_0_%d", i);
    g_dancers[i] = otanim_load(g_dir, name, "rig");
    g_dn_frames[i] = g_dancers[i] ? otanim_frame_count(g_dancers[i]) : 0;
    if (g_dancers[i] && g_dn_frames[i] > 0) ++g_dn_members;
  }
  g_dn_ready = 1;
  dn_restart();
}

void stage_set_root(const char* dir) {
  if (!dir) dir = "";
  snprintf(g_dir, sizeof g_dir, "%s", dir);
}

int stage_use_picture(const char* path) {
  if (g_picture) gfx_texture_free(g_picture);
  g_picture = path && *path ? gfx_picture_load(path) : NULL;
  if (path && *path && !g_picture) fprintf(stderr, "stage: background picture %s cannot be shown\n", path);
  return g_picture != NULL;
}

void stage_shutdown(void) {
  stage_use_picture(NULL);
  otanim_free(g_header); g_header = NULL; g_tried_header = 0;
  otanim_free(g_header_clear); g_header_clear = NULL; g_tried_header_clear = 0;
  otanim_free(g_scene); g_scene = NULL; g_tried_scene = 0;
  otanim_free(g_scene_clear); g_scene_clear = NULL; g_tried_scene_clear = 0;
  g_scene_clear_t0 = 0.0; g_clear_prev = 0.0f;
  otanim_free(g_footer); g_footer = NULL; g_tried_footer = 0;
  otanim_free(g_crowd_full); g_crowd_full = NULL;
  otanim_free(g_crowd_release); g_crowd_release = NULL;
  g_crowd_tried = 0; g_crowd_was_full = 0; g_crowd_showing = 0;
  g_crowd_beats = 0.0; g_crowd_prev_s = NAN;
  for (int i = 0; i < RENDA_CLIPS; ++i) { otanim_free(g_renda[i]); g_renda[i] = NULL; }
  g_renda_tried = 0;
  g_renda_next = 0;
  g_renda_now = 0.0;
  for (int i = 0; i < RENDA_SLOTS; ++i) g_renda_start[i] = -1e12;
  for (int i = 0; i < 5; ++i) {
    otanim_free(g_dancers[i]);
    g_dancers[i] = NULL;
    g_dn_frames[i] = 0;
  }
  g_dn_ready = 0;
  g_dn_members = 0;
  g_dn_active = 0;
}

int stage_load_step(void) {
  if (!g_dir[0]) return 0;
  if (!g_tried_header) {
    g_header = otanim_load(g_dir, "header/common_0", "normal");
    g_tried_header = 1;
  } else if (!g_tried_header_clear) {
    g_header_clear = otanim_load(g_dir, "header/common_0", "clear");
    g_tried_header_clear = 1;
  } else if (!g_tried_scene) {
    g_scene = otanim_load(g_dir, "scene/common_0", "normal");
    g_tried_scene = 1;
  } else if (!g_tried_scene_clear) {
    g_scene_clear = otanim_load(g_dir, "clear/common_0", "clear");
    g_tried_scene_clear = 1;
  } else if (!g_dn_ready) {
    dn_load_rigs();
  } else if (!g_tried_footer) {
    g_footer = otanim_load(g_dir, "footer/common_0", "normal");
    g_tried_footer = 1;
  } else if (!g_crowd_tried) {
    g_crowd_full = otanim_load(g_dir, "crowd/common_0", "full");
    g_crowd_release = otanim_load(g_dir, "crowd/common_0", "release");
    g_crowd_tried = 1;
  } else if (!g_renda_tried) {
    renda_load();
  } else {
    return 0;
  }
  return 1;
}

void stage_draw(double seconds, double bpm, double gauge_ratio) {
  stage_draw_ex(seconds, bpm, gauge_ratio, 0.0f, 0, 0);
}

void stage_draw_ex(double seconds, double bpm, double gauge_ratio, float clear_alpha, int is_clear,
                   int is_full) {
  if (!g_dir[0]) return;
  if (clear_alpha < 0.0f) clear_alpha = 0.0f;
  if (clear_alpha > 1.0f) clear_alpha = 1.0f;
  g_renda_now = seconds;
  while (stage_load_step()) {}  // the loading screen has usually done it

  // ChartBackdropView.Cover: the middle part of the picture with the play area's proportions.
  if (g_picture) {
    const float w = (float)gfx_texture_width(g_picture), h = (float)gfx_texture_height(g_picture);
    const float cw = w / h > 16.0f / 9.0f ? h * 16.0f / 9.0f : w;
    const float ch = w / h > 16.0f / 9.0f ? h : w * 9.0f / 16.0f;
    gfx_texture_draw_uv(g_picture, (w - cw) * 0.5f, (h - ch) * 0.5f, cw, ch, 0.0f, 2.0f, 960.0f, 540.0f,
                        OTPV_RGBA(255, 255, 255, 255));
  }

  // Header band (1920x276 design = screen 0,2 960x138). StageBandView.cs keeps the normal layers
  // and the clear overlay resident from Use(): stage_load_step has loaded both clips of
  // header/common_0, so crossing the clear line never parses a file mid-frame.
  // StageBandView: the header set common_0 is syncClear=true (catalog.json), so its clear clip
  // stays in phase with the normal layers -- both sample at Seconds, not from the clear start.
  // The normal layers hide once the clear overlay is fully opaque.
  if (clear_alpha > 0.0f && g_clear_prev <= 0.0f) g_scene_clear_t0 = seconds;
  g_clear_prev = clear_alpha;
  if (!g_picture && g_header && clear_alpha < 1.0f)
    otanim_draw(g_header, seconds, 0.0f, 2.0f, 960.0f, 138.0f, 1.0f);
  if (!g_picture && g_header_clear && clear_alpha > 0.0f)
    otanim_draw(g_header_clear, seconds, 0.0f, 2.0f, 960.0f, 138.0f, clear_alpha);

  // Festival scene (LOWER: design y 540..1080 = screen y 272..542). StageView sets scene.Cleared
  // with the player's clear flag; StageBandView replaces the normal clip with the clear file's
  // "clear" clip (clear/common_0.otanim) over the same 0.25 s fade. common_0 has no syncClear,
  // so the clear clip runs from its own start (ClearSeconds) and restarts after a full fade-out.
  if (!g_picture && g_scene && clear_alpha < 1.0f)
    otanim_draw(g_scene, seconds, 0.0f, 272.0f, 960.0f, 270.0f, 1.0f);
  if (!g_picture && g_scene_clear && clear_alpha > 0.0f)
    otanim_draw(g_scene_clear, fmax(0.0, seconds - g_scene_clear_t0), 0.0f, 272.0f, 960.0f, 270.0f,
                clear_alpha);

  // Drumroll hits (StageRendaView): each active one-shot clip plays from its own start over the
  // full 1920x1080 play area; anchoredPosition (dx,dy) moves it right/up in design units.
  if (g_renda_tried) {
    for (int i = 0; i < RENDA_SLOTS; ++i) {
      Otanim* a = g_renda[g_renda_clip[i]];
      if (!a) continue;
      const double age = seconds - g_renda_start[i];
      if (age < 0.0) continue;
      const float fps = otanim_fps(a);
      const double dur = fps > 0.0f ? (double)(otanim_frame_count(a) - 1) / (double)fps : 0.0;
      if (age >= dur) continue;
      otanim_draw(a, age, g_renda_dx[i] * 0.5f, 2.0f - g_renda_dy[i] * 0.5f, 960.0f, 540.0f, 1.0f);
    }
  }

  // Dancers (DancerTroupeView.cs): CountFor(gauge relative to the clear line, clear). The
  // troupe's own clock only runs forward; a song restart (seconds jumps back) builds it anew.
  if (g_dn_members > 0) {
    const float g = (float)gauge_ratio;
    const int want = is_clear ? 5
        : (int)fmax(3.0f, fmin(5.0f, floorf(2.0f * g + 3.0f)));
    if (!isnan(g_dn_shown) && seconds < g_dn_shown - 1e-6) dn_restart();
    g_dn_shown = seconds;
    dn_advance(seconds, bpm);
    dn_assemble(want);
    for (int i = 0; i < g_dn_active; ++i) {
      const int frame = dn_frame_of(i);
      if (frame < 0 || !g_dancers[i]) continue;
      const float fps = otanim_fps(g_dancers[i]);
      const double t = fps > 0.0f ? (double)frame / (double)fps : 0.0;
      otanim_draw(g_dancers[i], t, 0.0f, 2.0f, 960.0f, 540.0f, 1.0f);
    }
  }

  // Footer sparkles over the scene (LOWER)
  if (g_footer) otanim_draw(g_footer, seconds, 0.0f, 272.0f, 960.0f, 270.0f, 1.0f);

  // Crowd (StageView: crowd.Cleared = GaugeFull; Bpm = bpm>0?bpm:120; StageBandView's release
  // path): the full clip plays on the beat count while the gauge is full; leaving full resets the
  // beats and plays "release" while the beat counter has not passed the release clip's length.
  {
    double delta = 0.0;
    if (!isnan(g_crowd_prev_s) && seconds > g_crowd_prev_s) delta = seconds - g_crowd_prev_s;
    g_crowd_prev_s = seconds;
    const int full = is_full ? 1 : 0;
    if (full != g_crowd_was_full) g_crowd_beats = 0.0;
    else g_crowd_beats += delta * (bpm > 0.0 ? bpm : 120.0) / 60.0;
    if (full && !g_crowd_was_full) g_crowd_showing = 1;
    double release_len = 0.0;
    if (g_crowd_release) {
      const float fps = otanim_fps(g_crowd_release);
      release_len = fps > 0.0f ? (double)otanim_frame_count(g_crowd_release) / (double)fps : 0.0;
    }
    if (!full) {
      if (g_crowd_showing && (g_crowd_release == NULL || g_crowd_beats > release_len))
        g_crowd_showing = 0;
    }
    if (g_crowd_showing) {
      Otanim* clip = full ? g_crowd_full : g_crowd_release;
      // The bundled crowd/common_0.otanim was baked with its fever_anim coordinates relative
      // to the view's centre (Otanim.Sample expects view-relative points: 0,0 is the view's
      // top-left). Drawing it around the band's centre restores the crowd the source draws
      // (with the view box 0,0,1920,540 the points all fall off the left edge and never show).
      if (clip) otanim_draw(clip, g_crowd_beats, 480.0f, 137.0f, 960.0f, 270.0f, 1.0f);
    }
    g_crowd_was_full = full;
  }
}