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
static StagePlan g_plan;
static int g_planned = 0;

// The files in the order they are loaded in. They are read and unpacked on a thread of their own (stage_prepare),
// which the console needs a second or two for; the game's makes the textures.
enum { FILE_HEADER, FILE_SCENE, FILE_CLEAR, FILE_DANCERS, FILE_FOOTER = FILE_DANCERS + STAGE_DANCERS_MOST, FILE_CROWD, FILE_RENDA, FILE_CHIBI, FILE_HEADER_2P, FILES };
static Otanim* g_files[FILES];
static int g_there[FILES];   // whether it has been read, or cannot be
static float g_scale[FILES]; // how much smaller its picture is made, for all of them to fit
static int g_measured;
static int g_next;           // the first that no thread has begun with
static int g_made;           // and of these the game's thread has the texture
static pthread_t g_readers[2];  // as many as there are cores for them: unpacking the clips is what the loading takes longest over
static int g_reading = 0;    // so many threads are
static int g_leave;
// The textures one backdrop may take. The play screen has some 73 MB without it and 5 more as a song ends, of 111; a
// chart's own picture and its lyrics want some of the rest, and what the player's Don wears comes off it (stage_leave).
// What is refused is not seen at all, so the few sets that take more (GUMI's 36, IA's, MIKU's) are drawn a little
// softer instead.
#define TEXTURES_MOST (28u << 20)
#define TEXTURES_LEAST (14u << 20)
static uint32_t g_most = TEXTURES_MOST;
static uint64_t g_wants;  // what the backdrop would take as it is, once measured

// What a clip is for, by its name (StageBandView.AddLayers, StageRendaView.UseCharacters).
enum { FOR_NOTHING, FOR_NORMAL, FOR_CLEAR, FOR_TOP, FOR_FULL, FOR_RELEASE, FOR_GOOD, FOR_BAD };
static uint8_t g_for[FILES][OTANIM_MOST_CLIPS];
static int g_header_hidden[2];  // nothing of a header's normal layers is seen under its clear ones: 1P's, 2P's own

// How far a band is with its clips: StageBandView's seconds, from the first time it is drawn.
static double g_started = NAN;
static double g_clear_started[2] = {NAN, NAN};  // while a lane's clear layers show
// The crowd's, which goes by the song's beats.
static struct {
  int full;
  double beats, shown_at;
  int out;     // it is still leaving
  float alpha; // of one that has no way out
} g_crowd;

// ---- StageRendaView.cs: what a drumroll hit throws, and a preset's characters that notes bring out ----------
// Every hit plays one of the file's clips once to its end, the newest on top; any number can be out at once. The
// longest of the published ones takes 2.7 s, and a roll hits once a frame at most.
#define THROWN_MOST 160
typedef struct {
  double start[THROWN_MOST];
  float rate[THROWN_MOST], dx[THROWN_MOST], dy[THROWN_MOST];
  int clip[THROWN_MOST];
  int next;  // the slots go round, so from here on they are in the order thrown
} Thrown;
static Thrown g_renda[2], g_chibi;
static double g_now = 0.0;  // of the last frame drawn
static double g_renda_last[2] = {-1.0, -1.0};
static unsigned int g_seed = 0x9E3779B9u;

static unsigned int stage_rand(void) {
  unsigned int x = g_seed;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  g_seed = x;
  return x;
}
static float within(float range) { return ((float)(stage_rand() & 0xFFFFFFu) / 8388608.0f - 1.0f) * range; }

static void thrown_clear(Thrown* t) {
  memset(t, 0, sizeof *t);
  for (int i = 0; i < THROWN_MOST; ++i) t->start[i] = -INFINITY;
}

static void throw_one(Thrown* t, int clip, double bpm_rate, const float spread[2]) {
  const int slot = t->next;
  t->next = (t->next + 1) % THROWN_MOST;
  t->clip[slot] = clip;
  t->start[slot] = g_now;
  t->rate[slot] = (float)bpm_rate;
  t->dx[slot] = spread ? within(spread[0]) : 0.0f;
  t->dy[slot] = spread ? within(spread[1]) : 0.0f;
}

void stage_renda_hit(int below) {
  if (!g_dir[0] || g_renda_last[below] == g_now) return;  // at most one a frame
  g_renda_last[below] = g_now;
  if (g_made < FILES || !g_files[FILE_RENDA]) return;
  const int clip = (int)(stage_rand() % (unsigned)otanim_clip_count(g_files[FILE_RENDA]));
  throw_one(&g_renda[below], clip, 1.0, g_plan.spreads ? g_plan.spread[clip % g_plan.spreads] : NULL);
}

void stage_judged(int below, int missed, double bpm) {
  if (below || g_made < FILES || !g_files[FILE_CHIBI]) return;
  int of[OTANIM_MOST_CLIPS], n = 0;
  for (int i = 0; i < otanim_clip_count(g_files[FILE_CHIBI]); ++i)
    if (g_for[FILE_CHIBI][i] == (missed ? FOR_BAD : FOR_GOOD)) of[n++] = i;
  if (n) throw_one(&g_chibi, of[stage_rand() % (unsigned)n], bpm > 0 ? bpm / 120.0 : 1.0, NULL);
}

// ---- DancerTroupe.cs (Core/DancerTroupe.cs): Nijiiro ArcadeDancerGroup ---------------------
// The whole troupe shares one playhead advancing BeatFrames per beat; every dancer's dance is a
// pure function of it. Three dance from the start, the fourth joins from half a gauge and the
// fifth with the clear state. Ways in/out take MoveSeconds whatever the tempo and start on a
// phrase. Slots: centre, left, right, far left, far right (the rig files <name>_0 .. 4). A troupe that is one movie
// (DancerTroupeView.IsMovie) is one slot whose whole clip is its dance.
#define DN_MAX STAGE_DANCERS_MOST
#define DN_BEAT_FRAMES 40
#define DN_PHRASE 80
#define DN_MOVE_SECONDS 0.5
enum { DN_IDLE = 0, DN_IN, DN_DANCING, DN_OUT };
typedef struct {
  int state;
  double start, join, exit;
} DancerSlot;
static DancerSlot g_dn[DN_MAX];
static int g_dn_members = 0;
static int g_dn_least = 3;  // DancerTroupe.MinDancers, or 1 of a troupe whose lead comes first
static int g_dn_active = 0;
static double g_dn_now = NAN, g_dn_clock = 0.0, g_dn_frame = 0.0, g_dn_rate = 0.0;
static int g_dn_frames[DN_MAX];
static int g_dn_dance = 0;            // where the looped dance starts, of all of them
static int g_dn_leave[DN_MAX];        // and where each one's way out does

static double dn_in_frames(void) {
  const double rate = g_dn_rate > 0.0 ? g_dn_rate : 80.0;
  return g_dn_dance > 0 ? DN_MOVE_SECONDS * rate : 0.0;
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
  d->join = dn_phrase_at_or_after(g_dn_frame + dn_in_frames(), g_dn_dance);
  d->start = g_dn_clock + (d->join - g_dn_frame) / rate - (g_dn_dance > 0 ? DN_MOVE_SECONDS : 0.0);
}
static void dn_leave(int slot) {
  DancerSlot* d = &g_dn[slot];
  if (d->state == DN_IDLE || d->state == DN_OUT) return;
  if (d->state == DN_IN && !(g_dn_frame >= d->join)) { d->state = DN_IDLE; return; }
  d->exit = dn_phrase_at_or_after(g_dn_frame, g_dn_dance);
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
    if (g_dn_members > 0) g_dn_frame = g_dn_dance - dn_in_frames();
    for (int i = 0; i < g_dn_members; ++i)
      if (g_dn[i].state == DN_IN) { g_dn[i].join = g_dn_dance; g_dn[i].start = g_dn_clock; }
  }
  double elapsed = time - g_dn_now;
  if (elapsed < 0) elapsed = 0;
  g_dn_now = time;
  g_dn_clock += elapsed;
  g_dn_frame += elapsed * g_dn_rate;
  for (int i = 0; i < g_dn_members; ++i) {
    if (g_dn[i].state == DN_IN && g_dn_frame >= g_dn[i].join) g_dn[i].state = DN_DANCING;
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
      if (isnan(g_dn_now) || g_dn_clock < d->start || g_dn_dance == 0) return -1;
      const int f = dn_progress(g_dn_dance, d->start);
      return f > g_dn_dance - 1 ? g_dn_dance - 1 : f;
    }
    case DN_OUT: {
      if (!isnan(d->start)) {
        const int f = g_dn_leave[slot] + dn_progress(frames - g_dn_leave[slot], d->start);
        return f >= frames ? -1 : f;
      }
      break;  // falling through to the looped dance while waiting for the exit phrase
    }
    default:
      break;
  }
  const double span = (double)(g_dn_leave[slot] - g_dn_dance);
  if (span <= 0.0) return g_dn_dance;
  double looped = fmod(g_dn_frame - g_dn_dance, span);
  if (looped < 0.0) looped += span;
  return g_dn_dance + (int)floor(looped);
}

static void dn_take_rigs(void) {
  g_dn_members = 0;
  // They come in order, so a missing one ends the troupe there.
  while (g_dn_members < g_plan.members && g_files[FILE_DANCERS + g_dn_members]) {
    g_dn_frames[g_dn_members] = otanim_frame_count(g_files[FILE_DANCERS + g_dn_members]);
    g_dn_leave[g_dn_members] = g_plan.movie ? g_dn_frames[0] : g_plan.leave[g_dn_members];
    ++g_dn_members;
  }
  g_dn_dance = g_plan.movie ? 0 : g_plan.dance;
  g_dn_least = g_plan.lead_first ? 1 : 3;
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
  // The first starts the second.
  for (int i = 0; i < __atomic_load_n(&g_reading, __ATOMIC_ACQUIRE); ++i) pthread_join(g_readers[i], NULL);
  g_reading = 0;
}

void stage_shutdown(void) {
  const int was = work_on(WORK_FREE);
  __atomic_store_n(&g_leave, 1, __ATOMIC_RELAXED);
  join_reader();
  g_leave = 0;
  stage_use_picture(NULL);
  for (int i = 0; i < FILES; ++i) {
    otanim_free(g_files[i]);
    g_files[i] = NULL;
    g_there[i] = 0;
  }
  g_next = g_made = g_measured = 0;
  g_dn_members = 0;
  stage_restart();
  work_on(was);
}

void stage_leave(uint32_t bytes) {
  const uint32_t most = bytes < TEXTURES_MOST - TEXTURES_LEAST ? TEXTURES_MOST - bytes : TEXTURES_LEAST;
  if (most == g_most) return;
  join_reader();
  if (g_measured && g_wants > (most < g_most ? most : g_most)) stage_shutdown();  // the plan stays
  g_most = most;
}

void stage_use(const StagePlan* plan) {
  if (g_planned && !memcmp(plan, &g_plan, sizeof g_plan)) return;
  stage_shutdown();
  g_plan = *plan;
  g_planned = 1;
}

// ---- the files ------------------------------------------------------------------------------
static int part_of(int file) {
  static const uint8_t PARTS_OF[FILES] = {STAGE_HEADER, STAGE_SCENE, STAGE_CLEAR, STAGE_DANCERS, STAGE_DANCERS, STAGE_DANCERS, STAGE_DANCERS, STAGE_DANCERS,
                                          STAGE_FOOTER, STAGE_CROWD, STAGE_RENDA, STAGE_CHIBI, STAGE_HEADER};
  return PARTS_OF[file];
}

// Its place from `place` on (stage_file), or -1.
static int find_file(int file, int place, char* path, size_t size) {
  const int part = part_of(file), dancer = file - FILE_DANCERS;
  char name[STAGE_NAME + 12];
  if (!g_plan.sets[part][0] || (part == STAGE_DANCERS && dancer >= g_plan.members) || (file == FILE_HEADER_2P && !g_plan.two)) return -1;
  if (part == STAGE_DANCERS && !g_plan.movie) snprintf(name, sizeof name, "%.63s_%d", g_plan.sets[part], dancer);
  else snprintf(name, sizeof name, "%.63s%s", g_plan.sets[part], file == FILE_HEADER_2P ? "_2p" : "");
  return stage_file(part, name, place, path, size);
}

// A picture that is larger than the others leaves them what they need: every one above one size is brought down to it.
static void measure(void) {
  uint32_t bytes[FILES], most = 0;
  uint64_t all = 0;
  char path[600];
  for (int i = 0; i < FILES; ++i) {
    const int place = find_file(i, 0, path, sizeof path);
    bytes[i] = place >= 0 ? otanim_picture_bytes(path, place ? OTANIM_HALVED : OTANIM_WHOLE) : 0;
    all += bytes[i];
    if (bytes[i] > most) most = bytes[i];
  }
  g_wants = all;
  uint32_t low = 0, high = most;
  while (all > g_most && high - low > 4096) {
    const uint32_t mid = low + (high - low) / 2;
    uint64_t sum = 0;
    for (int i = 0; i < FILES; ++i) sum += bytes[i] < mid ? bytes[i] : mid;
    if (sum > g_most) high = mid;
    else low = mid;
  }
  for (int i = 0; i < FILES; ++i) g_scale[i] = all > g_most && bytes[i] > low ? sqrtf((float)low / (float)bytes[i]) : 1.0f;
}

static int purpose(int file, const char* clip) {
  static const struct { const char* name; int files, is; } NAMES[] = {
      {"normal", 1 << FILE_HEADER | 1 << FILE_HEADER_2P | 1 << FILE_SCENE | 1 << FILE_FOOTER, FOR_NORMAL},
      {"clear", 1 << FILE_HEADER | 1 << FILE_HEADER_2P | 1 << FILE_SCENE | 1 << FILE_CLEAR, FOR_CLEAR},
      {"top", 1 << FILE_HEADER | 1 << FILE_HEADER_2P | 1 << FILE_SCENE | 1 << FILE_FOOTER, FOR_TOP},
      {"full", 1 << FILE_CROWD, FOR_FULL}, {"release", 1 << FILE_CROWD, FOR_RELEASE},
      {"good", 1 << FILE_CHIBI, FOR_GOOD}, {"bad", 1 << FILE_CHIBI, FOR_BAD}};
  for (size_t i = 0; i < sizeof NAMES / sizeof *NAMES; ++i) {
    const size_t n = strlen(NAMES[i].name);
    if (NAMES[i].files >> file & 1 && !strncmp(clip, NAMES[i].name, n) && (!clip[n] || clip[n] == '_')) return NAMES[i].is;
  }
  return FOR_NOTHING;
}

static Otanim* read_part(int file) {
  char path[600];
  Otanim* a = NULL;
  // What scrolls by, in these; dancers and what is thrown do not.
  const int part = part_of(file), bands = part == STAGE_HEADER || part == STAGE_SCENE || part == STAGE_CLEAR || part == STAGE_FOOTER ? OTANIM_STEADY : 0;
  // One that cannot be read leaves the next place's.
  for (int place = -1; !a && (place = find_file(file, place + 1, path, sizeof path)) >= 0;)
    a = otanim_open_all(path, (place ? OTANIM_HALVED : OTANIM_WHOLE) | bands, g_scale[file]);
  if (!a) return NULL;
  int hides = 0;
  for (int i = 0; i < otanim_clip_count(a); ++i) {
    g_for[file][i] = (uint8_t)purpose(file, otanim_clip_name(a, i));
    if (part_of(file) == STAGE_HEADER && g_for[file][i] == FOR_CLEAR && !hides) hides = otanim_hides(a, i);
  }
  if (part_of(file) == STAGE_HEADER) g_header_hidden[file == FILE_HEADER_2P] = hides;
  return a;
}

static void* reader_main(void* second) {
  thread_be(PRIORITY_PICTURES, CORE_HELPERS);
  if (!second) {
    if (!g_measured) measure();
    g_measured = 1;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 128 * 1024);
    if (!pthread_create(&g_readers[1], &attr, reader_main, &g_readers)) __atomic_store_n(&g_reading, 2, __ATOMIC_RELEASE);
    pthread_attr_destroy(&attr);
  }
  for (int i; !__atomic_load_n(&g_leave, __ATOMIC_RELAXED) && (i = __atomic_fetch_add(&g_next, 1, __ATOMIC_RELAXED)) < FILES;) {
    g_files[i] = read_part(i);
    otanim_make_ahead(g_files[i]);
    __atomic_store_n(&g_there[i], 1, __ATOMIC_RELEASE);
  }
  return NULL;
}

void stage_prepare(void) {
  if (!g_dir[0] || !g_planned || __atomic_load_n(&g_reading, __ATOMIC_ACQUIRE) || __atomic_load_n(&g_next, __ATOMIC_RELAXED) || g_made || pictures_are_at_once()) return;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 128 * 1024);
  g_reading = 1;
  if (pthread_create(&g_readers[0], &attr, reader_main, NULL)) g_reading = 0;
  pthread_attr_destroy(&attr);
}

void stage_restart(void) {
  g_started = g_clear_started[0] = g_clear_started[1] = NAN;
  memset(&g_crowd, 0, sizeof g_crowd);
  thrown_clear(&g_renda[0]);
  thrown_clear(&g_renda[1]);
  thrown_clear(&g_chibi);
  g_now = 0.0;
  g_renda_last[0] = g_renda_last[1] = -1.0;
  dn_restart();
}

int stage_load_step(void) {
  if (!g_dir[0] || g_made == FILES) return 0;
  if (!__atomic_load_n(&g_reading, __ATOMIC_ACQUIRE) && !g_there[g_made]) {
    if (!g_planned) {  // nobody said which
      stage_choose_here(NULL, 0, STAGE_SINGLE, 0, &g_plan);
      g_planned = 1;
    }
    if (!g_measured) measure();
    g_measured = 1;
    g_files[g_made] = read_part(g_made);
    g_there[g_made] = 1;
  }
  if (!__atomic_load_n(&g_there[g_made], __ATOMIC_ACQUIRE)) return -1;
  if (g_files[g_made]) otanim_make_texture(g_files[g_made]);
  if (++g_made == FILES) {
    dn_take_rigs();
    join_reader();
  }
  return 1;
}

// ---- drawing --------------------------------------------------------------------------------
typedef struct { float x, y, w, h; } Area;
static const Area HEADER_AREA = {0, 2, 960, 138}, LOWER_AREA = {0, 272, 960, 270}, WHOLE_AREA = {0, 2, 960, 540};
// Play.Double's StageUpper2P and StageRenda, StageRenda2P, with what the masks of these leave.
static const Area HEADER_2P_AREA = {0, 404, 960, 138}, RENDA_AREAS[2] = {{0, -319, 960, 540}, {0, 83, 960, 540}};
static const float RENDA_SHOWN[2][2] = {{2, 221}, {272, 542}};

static void draw_clip(int file, int clip, double seconds, Area at, float alpha, float shade) {
  otanim_draw_clip(g_files[file], clip, seconds, at.x, at.y, at.w, at.h, alpha, shade, NULL, 0);
}

static void draw_layers(int file, int purpose, double seconds, Area at, float alpha, float shade) {
  if (!g_files[file] || alpha <= 0.0f) return;
  for (int i = 0; i < otanim_clip_count(g_files[file]); ++i)
    if (g_for[file][i] == purpose) draw_clip(file, i, seconds, at, alpha, shade);
}

static void draw_thrown(const Thrown* t, int file, Area at) {
  const Otanim* a = g_files[file];
  for (int k = 0; k < THROWN_MOST && a; ++k) {
    const int i = (t->next + k) % THROWN_MOST, clip = t->clip[i];
    if (isinf(t->start[i])) continue;  // never thrown
    const double seconds = (g_now - t->start[i]) * t->rate[i], fps = otanim_clip_fps(a, clip);
    if (seconds < 0.0 || seconds > otanim_clip_frames(a, clip) / fps) continue;
    const Area moved = {at.x + t->dx[i] * 0.5f, at.y - t->dy[i] * 0.5f, at.w, at.h};
    // One-shot clips hold their last frame to its end.
    draw_clip(file, clip, fmin(seconds, (otanim_clip_frames(a, clip) - 1) / fps), moved, 1.0f, 1.0f);
  }
}

// StageBandView.Show with a "release": the crowd of a full gauge moves by the song's beats, and leaves once it is not.
static void draw_crowd(const StageView* v) {
  const Otanim* a = g_files[FILE_CROWD];
  if (!a) return;
  int full = -1, release = -1;
  for (int i = otanim_clip_count(a); i--;) {
    if (g_for[FILE_CROWD][i] == FOR_FULL) full = i;
    if (g_for[FILE_CROWD][i] == FOR_RELEASE) release = i;
  }
  const double step = fmax(0.0, g_crowd.shown_at > 0.0 ? v->now - g_crowd.shown_at : 0.0);
  g_crowd.shown_at = v->now;
  if (v->gauge_full != g_crowd.full) g_crowd.beats = 0.0;
  else g_crowd.beats += step * (v->bpm > 0 ? v->bpm : 120.0) / 60.0;
  g_crowd.full = v->gauge_full;
  if (full < 0) return;
  if (release < 0) {
    g_crowd.alpha = fminf(1.0f, fmaxf(0.0f, g_crowd.alpha + (float)(step / 0.25) * (v->gauge_full ? 1.0f : -1.0f)));
    draw_clip(FILE_CROWD, full, g_crowd.beats, LOWER_AREA, g_crowd.alpha, 1.0f);
    return;
  }
  if (v->gauge_full) g_crowd.out = 1;
  else if (g_crowd.beats > (otanim_clip_frames(a, release) - 1) / (double)otanim_clip_fps(a, release)) g_crowd.out = 0;
  if (g_crowd.out) draw_clip(FILE_CROWD, v->gauge_full ? full : release, g_crowd.beats, LOWER_AREA, 1.0f, 1.0f);
}

static void draw_dancers(const StageView* v) {
  if (!g_dn_members || !v->running) return;  // they come with the chart's clock and go by it
  dn_advance(v->song, v->bpm);
  if (g_plan.movie) {
    if (g_dn_frames[0] > 0) draw_clip(FILE_DANCERS, 0, (floor(fmod(g_dn_frame, g_dn_frames[0])) + 0.5) / DN_BEAT_FRAMES, WHOLE_AREA, 1.0f, 1.0f);
    return;
  }
  // DancerTroupe.CountFor(gauge relative to the clear line, clear).
  const double count = g_plan.lead_first ? 4.0 * v->gauge_ratio + 1.0 : 2.0 * v->gauge_ratio + 3.0;
  dn_assemble(v->is_clear ? 5 : (int)fmax(g_dn_least, fmin(5.0, floor(count))));
  // The first to come is drawn last, over the others.
  for (int i = g_dn_members - 1; i >= 0; --i) {
    const int frame = dn_frame_of(i);
    if (frame >= 0) draw_clip(FILE_DANCERS + i, 0, (frame + 0.5) / DN_BEAT_FRAMES, WHOLE_AREA, 1.0f, 1.0f);
  }
}

// The band above a lane, whose clips reach beyond it; `below`: 2P's, for which a set may have a file of its own.
// Returns for how long its lane has been clear.
static double draw_header(double now, double seconds, int below, const StageHeader* h, int shown) {
  const float clear_alpha = fminf(1.0f, fmaxf(0.0f, h->clear_alpha));
  double* const started = &g_clear_started[below];
  // A clear layer runs from the moment the line was crossed, and starts over once it has faded out.
  if (h->is_clear && isnan(*started)) *started = now;
  if (!h->is_clear && clear_alpha <= 0.0f) *started = NAN;
  const double clear_seconds = isnan(*started) ? 0.0 : now - *started;
  if (!shown) return clear_seconds;
  const int own = below && g_files[FILE_HEADER_2P], file = own ? FILE_HEADER_2P : FILE_HEADER;
  const Area at = below ? HEADER_2P_AREA : HEADER_AREA;
  gfx_clip(at.y, at.y + at.h);
  if (clear_alpha < 1.0f || !g_header_hidden[own]) draw_layers(file, FOR_NORMAL, seconds, at, 1.0f, h->shade);
  draw_layers(file, FOR_CLEAR, g_plan.sync_clear ? seconds : clear_seconds, at, clear_alpha, h->shade);
  draw_layers(file, FOR_TOP, seconds, at, 1.0f, h->shade);
  if (!below) draw_thrown(&g_chibi, FILE_CHIBI, at);
  return clear_seconds;
}

void stage_draw(const StageView* v) {
  if (!g_dir[0]) return;
  const float clear_alpha = fminf(1.0f, fmaxf(0.0f, v->clear_alpha));
  g_now = v->now;
  // the loading screen has usually done it
  for (int at; (at = stage_load_step()) != 0;)
    if (at < 0) usleep(1000);

  if (isnan(g_started)) g_started = v->now;
  const int picture = g_picture && g_picture_on;
  const double seconds = v->now - g_started;
  const StageHeader above = {v->is_clear, v->clear_alpha, v->header_shade};
  // over which the preset's characters come out
  const double clear_seconds = draw_header(v->now, seconds, 0, &above, !picture);
  if (v->two) draw_header(v->now, seconds, 1, &v->below, !picture);

  if (picture) {
    // ChartBackdropView.Cover: the middle part of the picture with the play area's proportions.
    const float w = (float)gfx_texture_width(g_picture), h = (float)gfx_texture_height(g_picture);
    const float cw = w / h > 16.0f / 9.0f ? h * 16.0f / 9.0f : w;
    const float ch = w / h > 16.0f / 9.0f ? h : w * 9.0f / 16.0f;
    gfx_texture_draw_uv(g_picture, (w - cw) * 0.5f, (h - ch) * 0.5f, cw, ch, 0.0f, 2.0f, 960.0f, 540.0f,
                        OTPV_RGBA(255, 255, 255, 255));
  } else if (!v->two) {
    // The scene below the lane, whose place the clear one takes; without one it may have clear layers of its own.
    gfx_clip(LOWER_AREA.y, LOWER_AREA.y + LOWER_AREA.h);
    const int own = !g_files[FILE_CLEAR] && !g_plan.clear_none;
    if (clear_alpha < 1.0f || !g_files[FILE_CLEAR]) draw_layers(FILE_SCENE, FOR_NORMAL, seconds, LOWER_AREA, 1.0f, 1.0f);
    draw_layers(own ? FILE_SCENE : FILE_CLEAR, FOR_CLEAR, clear_seconds, LOWER_AREA, clear_alpha, 1.0f);
    draw_layers(FILE_SCENE, FOR_TOP, seconds, LOWER_AREA, 1.0f, 1.0f);
    gfx_clip_off();
  }

  if (v->two) {
    for (int i = 0; i < 2; ++i) {
      gfx_clip(RENDA_SHOWN[i][0], RENDA_SHOWN[i][1]);
      draw_thrown(&g_renda[i], FILE_RENDA, RENDA_AREAS[i]);
    }
    gfx_clip_off();
    return;
  }
  draw_thrown(&g_renda[0], FILE_RENDA, WHOLE_AREA);
  draw_dancers(v);

  gfx_clip(LOWER_AREA.y, LOWER_AREA.y + LOWER_AREA.h);
  draw_layers(FILE_FOOTER, FOR_NORMAL, seconds, LOWER_AREA, 1.0f, 1.0f);
  draw_layers(FILE_FOOTER, FOR_TOP, seconds, LOWER_AREA, 1.0f, 1.0f);
  draw_crowd(v);
  gfx_clip_off();
}
