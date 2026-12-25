#include "stage.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "gfx.h"
#include "gfx_cover.h"
#include "otanim.h"
#include "pictures.h"
#include "threads_vita.h"
#include "work.h"

static char g_dir[256] = "";
static GfxTexture* g_picture = NULL;  // the chart's BGIMAGE
static int g_picture_on = 1;
static const char* g_preset = NULL;  // the preset PRACTICE or DAN, by its set: a header, a scene and nothing else
// The files in the order they are loaded in. They are read and unpacked on a thread of their own (stage_prepare),
// which the console needs a second or two for; the game's makes the textures.
enum { PART_HEADER, PART_SCENE, PART_CLEAR, PART_DANCERS, PART_FOOTER = PART_DANCERS + 5, PART_RENDA, PARTS };
static Otanim* g_parts[PARTS];
static int g_there[PARTS];   // whether it has been read, or cannot be
static int g_next;           // the first that no thread has begun with
static int g_made;           // and of these the game's thread has the texture
static int g_header_layers = 1;     // its clips named normal and normal_*, back to front (StageBandView.AddLayers)
static int g_header_has_clear = 0;  // the clip after them
static pthread_t g_readers[2];  // as many as there are cores for them: unpacking the clips is what the loading takes longest over
static int g_reading = 0;    // so many threads are
static int g_leave;
#define g_header g_parts[PART_HEADER]
#define g_scene g_parts[PART_SCENE]
#define g_scene_clear_clip g_parts[PART_CLEAR]
#define g_dancers (&g_parts[PART_DANCERS])
#define g_footer g_parts[PART_FOOTER]
#define g_renda g_parts[PART_RENDA]
static double g_scene_clear_t0 = 0.0;  // when on the frames' clock the clear scene started
static int g_scene_clear = 0;

// ---- StageRendaView.cs: what a drumroll hit throws -----------------------------------------
// renda/common_0 has six one-shot clips hit_0..hit_5 (60 fps, 1.72..2.23 s). Each hit plays a
// random clip once over the whole 1920x1080 play area at a random offset within the catalog's
// hit spread (common_0: [375, 15]); any number can be out at once, the newest on top:
// an autoplayed drumroll throws 30 a second.
#define RENDA_CLIPS 6
#define RENDA_SLOTS 72
static double g_renda_start[RENDA_SLOTS];
static int g_renda_clip[RENDA_SLOTS];
static float g_renda_dx[RENDA_SLOTS], g_renda_dy[RENDA_SLOTS];
static int g_renda_next = 0;  // the slots go round, so from here on they are in the order thrown
static double g_renda_now = 0.0;
static double g_renda_last = -1.0;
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

static void renda_clear(void) {
  for (int i = 0; i < RENDA_SLOTS; ++i) {
    g_renda_start[i] = -1e12;
    g_renda_clip[i] = 0;
    g_renda_dx[i] = g_renda_dy[i] = 0.0f;
  }
  g_renda_next = 0;
}

void stage_renda_hit(void) {
  if (!g_dir[0] || g_preset || g_renda_last == g_renda_now) return;  // at most one a frame
  g_renda_last = g_renda_now;
  if (!g_renda || g_made < PARTS) return;
  const int pick = (int)(renda_rand() % (unsigned)RENDA_CLIPS);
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

static void dn_take_rigs(void) {
  g_dn_members = 0;
  for (int i = 0; i < DN_MAX; ++i) {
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

const char* stage_root(void) { return g_dir; }

void stage_picture_read(const char* path, StagePicture* out) {
  memset(out, 0, sizeof *out);
  if (!path || !*path) return;
  out->px = gfx_picture_read(path, &out->w, &out->h);
  if (!out->px) out->px = pictures_webp(path, &out->w, &out->h);
  if (!out->px) {
    fprintf(stderr, "stage: background picture %s cannot be shown\n", path);
    return;
  }
  out->tex = gfx_texture_ahead(out->px, out->w, out->h);
  if (!out->tex) return;
  gfx_texture_cover(out->tex, gfx_cover_of(out->px, out->w, out->h, 0));
  free(out->px);
  out->px = NULL;
}

int stage_picture_show(StagePicture* p) {
  if (g_picture) gfx_texture_free(g_picture);
  if (p->px && (p->tex = gfx_texture_create(p->px, p->w, p->h))) gfx_texture_cover(p->tex, gfx_cover_of(p->px, p->w, p->h, 0));
  g_picture = p->tex;
  p->tex = NULL;
  stage_picture_free(p);
  g_picture_on = 1;
  return g_picture != NULL;
}

void stage_picture_free(StagePicture* p) {
  gfx_texture_free(p->tex);
  free(p->px);
  memset(p, 0, sizeof *p);
}

int stage_use_picture(const char* path) {
  StagePicture p;
  stage_picture_read(path, &p);
  return stage_picture_show(&p);
}

void stage_show_picture(int on) { g_picture_on = on; }

static void join_reader(void) {
  while (g_reading) pthread_join(g_readers[--g_reading], NULL);
}

void stage_shutdown(void) {
  const int was = work_on(WORK_FREE);
  __atomic_store_n(&g_leave, 1, __ATOMIC_RELAXED);
  join_reader();
  g_leave = 0;
  stage_use_picture(NULL);
  for (int i = 0; i < PARTS; ++i) {
    otanim_free(g_parts[i]);
    g_parts[i] = NULL;
    g_there[i] = 0;
  }
  g_next = g_made = 0;
  for (int i = 0; i < 5; ++i) g_dn_frames[i] = 0;
  g_dn_ready = 0;
  g_dn_members = 0;
  stage_restart();
  work_on(was);
}

void stage_use_preset(const char* set) {
  if (set == g_preset || (set && g_preset && !strcmp(set, g_preset))) return;
  stage_shutdown();
  g_preset = set;
}

static Otanim* open_clips(const char* name, const char* const* clips, int n) {
  char path[320];
  snprintf(path, sizeof path, "%s/%s.otanim", g_dir, name);
  return otanim_open(path, clips, n);
}

static Otanim* open_band(const char* part, const char* const* clips, int n) {
  char name[48];
  snprintf(name, sizeof name, "%s/%s", part, g_preset ? g_preset : "common_0");
  return open_clips(name, clips, n);
}

static Otanim* read_part(int part) {
  static const char* const DOJO[] = {"normal_back", "normal_mid_b", "normal_mid_c", "normal_petals", "normal_front"};
  static const char* const BAND[] = {"normal", "clear"};
  static const char* const HITS[RENDA_CLIPS] = {"hit_0", "hit_1", "hit_2", "hit_3", "hit_4", "hit_5"};
  static const char* const RIG[] = {"rig"};
  if (part == PART_HEADER) {
    g_header_layers = 1;
    g_header_has_clear = 0;
    if (g_preset && !strcmp(g_preset, "dojo")) {  // it has no clear one
      g_header_layers = (int)(sizeof DOJO / sizeof *DOJO);
      return open_band("header", DOJO, g_header_layers);
    }
    Otanim* both = open_band("header", BAND, 2);
    g_header_has_clear = both != NULL;
    return both ? both : open_band("header", BAND, 1);
  }
  if (part == PART_SCENE) return open_band("scene", BAND, 1);
  if (g_preset) return NULL;
  if (part == PART_CLEAR) return open_clips("clear/common_0", BAND + 1, 1);
  if (part == PART_FOOTER) return open_clips("footer/common_0", BAND, 1);
  if (part == PART_RENDA) return open_clips("renda/common_0", HITS, RENDA_CLIPS);
  char name[32];
  snprintf(name, sizeof name, "dancers/common_0_%d", part - PART_DANCERS);
  return open_clips(name, RIG, 1);
}

static void* reader_main(void* arg) {
  (void)arg;
  thread_be(PRIORITY_PICTURES, CORE_HELPERS);
  for (int i; !__atomic_load_n(&g_leave, __ATOMIC_RELAXED) && (i = __atomic_fetch_add(&g_next, 1, __ATOMIC_RELAXED)) < PARTS;) {
    g_parts[i] = read_part(i);
    otanim_make_ahead(g_parts[i]);
    __atomic_store_n(&g_there[i], 1, __ATOMIC_RELEASE);
  }
  return NULL;
}

void stage_prepare(void) {
  if (!g_dir[0] || g_reading || g_next || g_made || pictures_are_at_once()) return;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 128 * 1024);
  while (g_reading < 2 && !pthread_create(&g_readers[g_reading], &attr, reader_main, NULL)) ++g_reading;
  pthread_attr_destroy(&attr);
}

void stage_restart(void) {
  g_scene_clear = 0;
  for (int i = 0; i < RENDA_SLOTS; ++i) g_renda_start[i] = -1e12;
  g_renda_next = 0;
  g_renda_now = 0.0;
  g_renda_last = -1.0;
  dn_restart();
}

int stage_load_step(void) {
  if (!g_dir[0] || g_made == PARTS) return 0;
  if (!g_reading && !g_there[g_made]) {
    g_parts[g_made] = read_part(g_made);
    g_there[g_made] = 1;
  }
  if (!__atomic_load_n(&g_there[g_made], __ATOMIC_ACQUIRE)) return -1;
  if (g_parts[g_made]) otanim_make_texture(g_parts[g_made]);
  ++g_made;
  if (g_made == PART_FOOTER && !g_preset) dn_take_rigs();
  if (g_made == PARTS) {
    renda_clear();
    join_reader();
  }
  return 1;
}

// One-shot clips stay for all their frames, the last one held to its end.
static double held_end(const Otanim* a, int clip, double seconds) {
  return fmin(seconds, (otanim_clip_frames(a, clip) - 1) / (double)otanim_clip_fps(a, clip));
}

void stage_draw(const StageView* v) {
  if (!g_dir[0]) return;
  const float clear_alpha = fminf(1.0f, fmaxf(0.0f, v->clear_alpha));
  g_renda_now = v->now;
  // the loading screen has usually done it
  for (int at; (at = stage_load_step()) != 0;)
    if (at < 0) usleep(1000);

  const int picture = g_picture && g_picture_on;
  // ChartBackdropView.Cover: the middle part of the picture with the play area's proportions.
  if (picture) {
    const float w = (float)gfx_texture_width(g_picture), h = (float)gfx_texture_height(g_picture);
    const float cw = w / h > 16.0f / 9.0f ? h * 16.0f / 9.0f : w;
    const float ch = w / h > 16.0f / 9.0f ? h : w * 9.0f / 16.0f;
    gfx_texture_draw_uv(g_picture, (w - cw) * 0.5f, (h - ch) * 0.5f, cw, ch, 0.0f, 2.0f, 960.0f, 540.0f,
                        OTPV_RGBA(255, 255, 255, 255));
  }

  // Header band (1920x276 design = screen 0,2 960x138). Its set common_0 is syncClear (catalog.json): the
  // clear clip runs along with the normal one, which goes once the other covers it (StageBandView.Show).
  if (!picture && g_header && (clear_alpha < 1.0f || g_preset))
    for (int i = 0; i < g_header_layers; ++i)
      otanim_draw_clip(g_header, i, v->now, 0.0f, 2.0f, 960.0f, 138.0f, 1.0f, v->header_shade, NULL, 0);
  if (!picture && g_header_has_clear && clear_alpha > 0.0f)
    otanim_draw_clip(g_header, g_header_layers, v->now, 0.0f, 2.0f, 960.0f, 138.0f, clear_alpha, v->header_shade, NULL, 0);

  // Festival scene (LOWER: design y 540..1080 = screen y 272..542). clear/common_0 is not syncClear: its
  // clip runs from the moment the line was crossed, and starts over once it has faded out.
  if (v->is_clear && !g_scene_clear) {
    g_scene_clear = 1;
    g_scene_clear_t0 = v->now;
  }
  if (!v->is_clear && clear_alpha <= 0.0f) g_scene_clear = 0;
  if (!picture && g_scene && (clear_alpha < 1.0f || g_preset))
    otanim_draw(g_scene, v->now, 0.0f, 272.0f, 960.0f, 270.0f, 1.0f, 1.0f);
  if (!picture && g_scene_clear_clip && g_scene_clear && clear_alpha > 0.0f)
    otanim_draw(g_scene_clear_clip, v->now - g_scene_clear_t0, 0.0f, 272.0f, 960.0f, 270.0f, clear_alpha, 1.0f);

  // Drumroll hits (StageRendaView): each active one-shot clip plays from its own start over the
  // full 1920x1080 play area; anchoredPosition (dx,dy) moves it right/up in design units.
  for (int k = 0; k < RENDA_SLOTS && g_renda; ++k) {
    const int i = (g_renda_next + k) % RENDA_SLOTS, clip = g_renda_clip[i];
    const double age = v->now - g_renda_start[i];
    if (age < 0.0 || age > otanim_clip_frames(g_renda, clip) / (double)otanim_clip_fps(g_renda, clip)) continue;
    otanim_draw_clip(g_renda, clip, held_end(g_renda, clip, age), g_renda_dx[i] * 0.5f, 2.0f - g_renda_dy[i] * 0.5f, 960.0f, 540.0f, 1.0f, 1.0f,
                     NULL, 0);
  }

  // Dancers (DancerTroupeView.cs): CountFor(gauge relative to the clear line, clear). They come with the
  // chart's clock and go by it. The first to come is drawn last, over the others.
  if (g_dn_members > 0 && v->running) {
    const int want = v->is_clear ? 5 : (int)fmax(3.0, fmin(5.0, floor(2.0 * v->gauge_ratio + 3.0)));
    dn_advance(v->song, v->bpm);
    dn_assemble(want);
    for (int i = g_dn_members - 1; i >= 0; --i) {
      const int frame = dn_frame_of(i);
      if (frame < 0 || !g_dancers[i]) continue;
      otanim_draw(g_dancers[i], (frame + 0.5) / otanim_fps(g_dancers[i]), 0.0f, 2.0f, 960.0f, 540.0f, 1.0f, 1.0f);
    }
  }

  // Footer sparkles over the scene (LOWER)
  if (g_footer) otanim_draw(g_footer, v->now, 0.0f, 272.0f, 960.0f, 270.0f, 1.0f, 1.0f);

  // crowd/common_0 is never seen upstream: its clip "full" keeps to x -530..-395 of a view that begins at 0,
  // and "release" is clear all through.
}
