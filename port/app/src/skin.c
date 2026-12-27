#include "skin.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef __vita__
#include <unistd.h>
#endif

#include "asset_io.h"
#include "bench_vita.h"
#include "gfx_cover.h"
#include "log_vita.h"
#include "pack.h"
#include "pictures.h"
#include "threads_vita.h"
#include "work.h"
#ifdef OTPV_BENCH
#include <psp2/kernel/clib.h>
#endif

#define SKIN_MAX_ENTRIES 512

typedef struct {
  char rel[160];
  unsigned int hash;   // of rel: a frame looks up a few hundred
  GfxTexture* tex;
  unsigned int used;   // LRU stamp
  unsigned int bytes;  // RGBA estimate for the budget
  unsigned int screen; // the last one expected that begins with it
} SkinEntry;

static char g_root[256] = "";
static SkinEntry g_entries[SKIN_MAX_ENTRIES];
static int g_count = 0;
static unsigned short g_place[1024];  // where the entry of a hash was last found, for most of the lookups
static unsigned int g_clock = 0;
static unsigned int g_bytes = 0;

// Keep the decoded-texture cache inside a fixed budget instead of letting it grow with every
// genre backdrop visited. The largest set of a screen is a play's with a kusudama, some 60 MB with the curtain before it.
#define SKIN_BUDGET_BYTES (64u * 1024u * 1024u)
// What the screen at hand has read ahead goes beyond it: put out again, it is missing just when it is first shown.
#define SKIN_MOST_BYTES (76u * 1024u * 1024u)

static unsigned int hash_of(const char* s) {
  unsigned int h = 2166136261u;
  while (*s) h = (h ^ (unsigned char)*s++) * 16777619u;
  return h;
}

static void entry_remove(int idx) {
  if (g_entries[idx].tex) gfx_texture_free(g_entries[idx].tex);
  if (g_bytes >= g_entries[idx].bytes) g_bytes -= g_entries[idx].bytes;
  for (int i = idx; i + 1 < g_count; ++i) g_entries[i] = g_entries[i + 1];
  --g_count;
}

static unsigned g_screen = 1;  // counts skin_expect
static unsigned g_open;        // what that was before the screen at hand had begun, 0 while the next one is read ahead
static unsigned g_shown = ~0u, g_shown_next;  // the stamps after these are of this frame and the one before

// One that the screen at hand has not read ahead and does not show, or with `any` whichever is the oldest; 0 when there is none.
static int evict_oldest(int any) {
  // A small one is as long in coming back from the memory card, and makes no room.
  int oldest = -1, oldest_large = -1;
  for (int i = 0; i < g_count; ++i) {
    if (!any && (g_entries[i].screen == g_screen || (g_open && g_entries[i].screen == g_open) || g_entries[i].used > g_shown)) continue;
    if (oldest < 0 || g_entries[i].used < g_entries[oldest].used) oldest = i;
    if (g_entries[i].bytes >= 64 * 1024 && (oldest_large < 0 || g_entries[i].used < g_entries[oldest_large].used)) oldest_large = i;
  }
  if (oldest < 0) return 0;
  entry_remove(g_count < SKIN_MAX_ENTRIES && oldest_large >= 0 ? oldest_large : oldest);
  return 1;
}

void skin_set_root(const char* root) {
  if (!root) root = "";
  snprintf(g_root, sizeof g_root, "%s", root);
  char path[300];
  snprintf(path, sizeof path, "%s/pictures.pak", root);
  if (*root && pack_open(path)) pack_keep();
}

const char* skin_root(void) { return g_root; }

// What the screen that comes begins with stays, or it would be read again at once.
void skin_evict(const char* prefix) {
  if (!prefix || !*prefix) return;
  const size_t n = strlen(prefix);
  const int was = work_on(WORK_FREE);
  int out = 0;
  for (int i = 0; i < g_count; ++i) {
    if (g_entries[i].screen != g_screen && strncmp(g_entries[i].rel, prefix, n) == 0) {
      if (g_entries[i].tex) gfx_texture_free(g_entries[i].tex);
      if (g_bytes >= g_entries[i].bytes) g_bytes -= g_entries[i].bytes;
    } else {
      if (out != i) g_entries[out] = g_entries[i];
      ++out;
    }
  }
  g_count = out;
  work_on(was);
}

#ifndef __vita__
int skin_cached(const char* prefix) {
  int n = 0;
  for (int i = 0; i < g_count; ++i) n += g_entries[i].tex && !strncmp(g_entries[i].rel, prefix, strlen(prefix));
  return n;
}
#endif

#ifndef __vita__
static int g_slow;
void skin_slow(int us_per_kb) { __atomic_store_n(&g_slow, us_per_kb, __ATOMIC_RELAXED); }
#endif

static void ahead_stop(void);

void skin_shutdown(void) {
  ahead_stop();
  pack_close();
  for (int i = 0; i < g_count; ++i) {
    if (g_entries[i].tex) gfx_texture_free(g_entries[i].tex);
    g_entries[i].tex = NULL;
    g_entries[i].rel[0] = '\0';
  }
  g_count = 0;
  g_bytes = 0;
  g_clock = 0;
  g_shown = ~0u;
  g_shown_next = 0;
  g_open = 0;
}

static SkinEntry* entry_of(const char* rel) {
  ++g_clock;
  const unsigned int hash = hash_of(rel);
  const int place = g_place[hash % 1024];
  for (int k = place < g_count ? -1 : 0; k < g_count; ++k) {
    const int i = k < 0 ? place : k;
    if (g_entries[i].hash == hash && strcmp(g_entries[i].rel, rel) == 0) {
      g_entries[i].used = g_clock;
      g_place[hash % 1024] = (unsigned short)i;
      return &g_entries[i];
    }
  }
  return NULL;
}

// Without a texture: it cannot be had, and is not tried again before its folder has been evicted.
static void entry_add(const char* rel, GfxTexture* t) {
  const unsigned int bytes = t ? (unsigned int)gfx_texture_width(t) * (unsigned int)gfx_texture_height(t) * 4u : 0;
  while (g_count > 0 && (g_bytes + bytes > SKIN_BUDGET_BYTES || g_count >= SKIN_MAX_ENTRIES))
    if (!evict_oldest(0) && ((g_bytes + bytes <= SKIN_MOST_BYTES && g_count < SKIN_MAX_ENTRIES) || !evict_oldest(1))) break;
  SkinEntry* e = &g_entries[g_count++];
  snprintf(e->rel, sizeof e->rel, "%s", rel);
  e->hash = hash_of(rel);
  e->tex = t;
  e->used = g_clock;
  e->bytes = bytes;
  e->screen = 0;
  g_bytes += bytes;
}

// ---------------------------------------------------------------- reading
// Of these most is empty around the pictures: 16 MB of the 44 that they are, which a play had no room for.
static const struct { const char* path; SkinTrim trim; } TRIMS[] = {
    {"game/gogo_time/fire.png", {440, 440, 138, 29, 236, 267}},
    {"game/hit_effect/outer_good.png", {336, 336, 36, 37, 263, 263}},
    {"game/hit_effect/outer_ok.png", {336, 336, 37, 37, 262, 263}},
    {"game/hit_effect/outer_good_big.png", {336, 336, 16, 16, 304, 305}},
    {"game/hit_effect/outer_ok_big.png", {336, 336, 14, 14, 308, 308}},
    {"game/gogo_time/explosion/", {196, 381, 21, 0, 154, 381}},  // turned about its middle
    {"game/gauge/tamashii_fire/", {320, 320, 32, 28, 236, 268}},
    {"game/kusudama/kusudama/0.png", {1020, 936, 313, 0, 394, 648}},
    {"game/kusudama/kusudama/1.png", {1020, 936, 158, 0, 704, 688}},
    {"game/kusudama/kusudama/2.png", {1020, 936, 16, 0, 988, 936}},
    {"game/kusudama/kusudama/3.png", {1020, 936, 155, 0, 710, 936}},
    {"game/kusudama/kusudama/4.png", {1020, 936, 156, 0, 708, 936}}};

const SkinTrim* skin_trim(const char* rel) {
  for (size_t i = 0; i < sizeof TRIMS / sizeof *TRIMS; ++i)
    if (!strncmp(rel, TRIMS[i].path, strlen(TRIMS[i].path))) return &TRIMS[i].trim;
  return NULL;
}

static uint32_t* trimmed(const char* rel, uint32_t* px, int* w, int* h) {
  const SkinTrim* t = px ? skin_trim(rel) : NULL;
  if (!t) return px;
  const int across = *w / t->cell_w, down = *h / t->cell_h;
  if (!across || !down) return px;
  uint32_t* to = px;  // never past what is still to be read
  for (int y = 0; y < down * t->h; ++y)
    for (int cell = 0; cell < across; ++cell, to += t->w)
      memmove(to, px + (size_t)(y / t->h * t->cell_h + t->y + y % t->h) * (size_t)*w + cell * t->cell_w + t->x, (size_t)t->w * 4);
  *w = across * t->w;
  *h = down * t->h;
  uint32_t* const less = (uint32_t*)realloc(px, (size_t)*w * (size_t)*h * 4);
  return less ? less : px;
}

static uint32_t* decode_whole(const char* rel, int* w, int* h) {
  if (pack_is_open()) return pack_picture(rel, w, h);
  char path[420];
  snprintf(path, sizeof path, "%s/%s", g_root, rel);
  uint32_t* px = NULL;
  FILE* f = asset_open(path);
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  const long size = ftell(f);
  void* data = size > 0 ? malloc((size_t)size) : NULL;
  fseek(f, 0, SEEK_SET);
  if (data && fread(data, 1, (size_t)size, f) == (size_t)size) px = pictures_decode(data, (int)size, w, h);
  free(data);
  fclose(f);
  return px;
}

static uint32_t* decode(const char* rel, int* w, int* h) { return trimmed(rel, decode_whole(rel, w, h), w, h); }

uint32_t* skin_read(const char* rel, int* w, int* h) { return decode(rel, w, h); }

GfxTexture* skin_load(const char* rel) {
  int w = 0, h = 0;
  uint32_t* px = decode(rel, &w, &h);
  GfxTexture* t = px ? gfx_texture_create(px, w, h) : NULL;
  if (t) gfx_texture_cover(t, gfx_cover_of(px, w, h, 0));
  free(px);
  return t;
}

// ---------------------------------------------------------------- ahead of time
// Pictures that are about to be shown are decoded by THREADS threads, those asked for first first. What the
// game wants of them meanwhile it waits for, or decodes itself when none of them has begun with it.
#define THREADS 2
#define AHEAD 256
#define AHEAD_BYTES (64u << 20)  // decoded and not yet taken; the threads rest while there is more
enum { FREE, ASKED, DECODING, DECODED };
typedef struct {
  int state;
  int wanted;     // by skin_want: it goes before the others, however many wait to be taken
  unsigned turn, screen;
  int listed;     // that screen begins with it
  char rel[160];
  uint32_t* px;     // of these one, or none: it cannot be read
  GfxTexture* tex;  // where there was room for it, with its cover
  int w, h;
  GfxCover* cover;
} Ahead;
static Ahead g_ahead[AHEAD];
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_asked[THREADS] = {PTHREAD_COND_INITIALIZER, PTHREAD_COND_INITIALIZER};  // one each (threads_vita.h)
static pthread_cond_t g_decoded = PTHREAD_COND_INITIALIZER;
static pthread_t g_threads[THREADS];
static int g_thread_count, g_stop, g_large;  // g_large: skin_want has taken one this frame
static unsigned g_turn;
static size_t g_waiting;  // bytes

// With the lock held: its own number, or -1.
static int ahead_of(const char* rel) {
  for (int i = 0; i < AHEAD; ++i)
    if (g_ahead[i].state != FREE && !strcmp(g_ahead[i].rel, rel)) return i;
  return -1;
}

static void wake_threads(void) {
  for (int i = 0; i < THREADS; ++i) pthread_cond_signal(&g_asked[i]);
}

static void* ahead_main(void* arg) {
  // one of them on each of the helpers' cores
  thread_be(PRIORITY_PICTURES, arg ? CORE_SOUND : CORE_HELPERS & ~CORE_SOUND);
  pthread_cond_t* const asked = &g_asked[arg ? 1 : 0];
  pthread_mutex_lock(&g_lock);
  while (!g_stop) {
    int next = -1;
    for (int i = 0; i < AHEAD; ++i) {
      const Ahead* a = &g_ahead[i];
      if (a->state != ASKED || (!a->wanted && g_waiting >= AHEAD_BYTES)) continue;
      if (next < 0 || a->wanted > g_ahead[next].wanted || (a->wanted == g_ahead[next].wanted && (int)(a->turn - g_ahead[next].turn) < 0)) next = i;
    }
    if (next < 0) {
      sync_wait(asked, &g_lock);
      continue;
    }
    Ahead* a = &g_ahead[next];
    a->state = DECODING;  // and so nobody else changes it
    pthread_mutex_unlock(&g_lock);
    a->px = decode(a->rel, &a->w, &a->h);
    a->cover = gfx_cover_of(a->px, a->w, a->h, 0);
#ifndef __vita__
    const int slow = __atomic_load_n(&g_slow, __ATOMIC_RELAXED);
    if (slow && a->px) usleep((useconds_t)((size_t)a->w * (size_t)a->h * 4 / 1024 * (size_t)slow));
#endif
    // Straight to where the GPU reads it: a copy the game's thread does not have to make, and that much less memory.
    a->tex = a->px ? gfx_texture_ahead(a->px, a->w, a->h) : NULL;
    if (a->tex) {
      gfx_texture_cover(a->tex, a->cover);
      free(a->px);
      a->px = NULL;
      a->cover = NULL;
    }
    pthread_mutex_lock(&g_lock);
    if (a->px) g_waiting += (size_t)a->w * (size_t)a->h * 4;
    a->state = DECODED;
    pthread_cond_broadcast(&g_decoded);
  }
  pthread_mutex_unlock(&g_lock);
  return NULL;
}

static int ahead_start(void) {
  if (g_thread_count || pictures_are_at_once()) return g_thread_count;
  static int made;
  if (!made++) {
    sync_make(&g_lock, &g_decoded);
    for (int i = 0; i < THREADS; ++i) sync_make(NULL, &g_asked[i]);
  }
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 128 * 1024);
  g_stop = 0;
  while (g_thread_count < THREADS && !pthread_create(&g_threads[g_thread_count], &attr, ahead_main, g_thread_count ? g_threads : NULL)) ++g_thread_count;
  pthread_attr_destroy(&attr);
  return g_thread_count;
}

static void ahead_stop(void) {
  pthread_mutex_lock(&g_lock);
  g_stop = 1;
  wake_threads();
  pthread_mutex_unlock(&g_lock);
  while (g_thread_count) pthread_join(g_threads[--g_thread_count], NULL);
  for (int i = 0; i < AHEAD; ++i) {
    free(g_ahead[i].px);
    gfx_texture_free(g_ahead[i].tex);
    gfx_cover_free(g_ahead[i].cover);
    g_ahead[i].px = NULL;
    g_ahead[i].tex = NULL;
    g_ahead[i].cover = NULL;
    g_ahead[i].state = FREE;
  }
  g_waiting = 0;
}

// With the lock held. 0: there is no room for another.
static int ask(const char* rel, int wanted, int listed) {
  for (int i = 0; i < AHEAD; ++i) {
    Ahead* a = &g_ahead[i];
    if (a->state != FREE) continue;
    snprintf(a->rel, sizeof a->rel, "%s", rel);
    a->turn = g_turn++;
    a->screen = g_screen;
    a->wanted = wanted;
    a->listed = listed;
    a->px = NULL;
    a->tex = NULL;
    a->cover = NULL;
    a->w = a->h = 0;
    a->state = ASKED;
    wake_threads();
    return 1;
  }
  return 0;
}

// With the lock held: its pixels and their cover are the caller's, and its place is free.
static Ahead take(Ahead* a) {
  const Ahead taken = *a;
  if (a->px) g_waiting -= (size_t)a->w * (size_t)a->h * 4;
  a->px = NULL;
  a->tex = NULL;
  a->cover = NULL;
  a->state = FREE;
  wake_threads();
  return taken;
}

static void drop(Ahead got) {
  free(got.px);
  gfx_texture_free(got.tex);
  gfx_cover_free(got.cover);
}

static GfxTexture* keep(const char* rel, Ahead got) {
#ifdef OTPV_BENCH
  const uint64_t since = bench_us();
#endif
  GfxTexture* t = got.tex;
  got.tex = NULL;
  if (got.px && (t = gfx_texture_create(got.px, got.w, got.h))) {
    gfx_texture_cover(t, got.cover);
    got.cover = NULL;
  }
  drop(got);
#ifdef OTPV_BENCH
  bench_spent(BENCH_TEXTURE, since);
#endif
  if (!t) {
    fprintf(stderr, "skin: missing %s\n", rel);
    log_line("picture missing: %s", rel);
  }
  entry_add(rel, t);
  if (got.listed) g_entries[g_count - 1].screen = got.screen;
  return t;
}

#ifndef __vita__
static FILE* g_lists;          // OTPV_SCREEN_LISTS: what each screen begins with, for pack_pictures.py
static char g_beginning[32];
static int g_begun;            // frames since it has begun, of which two are recorded still
#endif

// For the log: what skin_get had to decode itself.
static int g_unexpected;
static char g_unexpected_last[96];
static void told_unexpected(const char* rel) {
  ++g_unexpected;
  snprintf(g_unexpected_last, sizeof g_unexpected_last, "%s", rel);
}

int skin_unexpected(const char** last) {
  const int n = g_unexpected;
  *last = g_unexpected_last;
  g_unexpected = 0;
  return n;
}

// What frames were drawn without, by name: counted while one is drawn, told between two.
#define LATE 48
static struct { SkinLate of; unsigned at; } g_late[LATE];  // at: the last frame without it
static int g_late_count;
static unsigned g_drawn;
static void drawn_without(const char* rel) {
  int i = 0;
  while (i < g_late_count && strcmp(g_late[i].of.rel, rel)) ++i;
  if (i == LATE) return;
  if (i == g_late_count) {
    snprintf(g_late[i].of.rel, sizeof g_late[i].of.rel, "%s", rel);
    g_late[i].of.frames = 0;
    ++g_late_count;
  }
  g_late[i].at = g_drawn;
}

void skin_drawn(int unseen, int screen, int ms) {
  for (int i = 0; i < g_late_count && !unseen; ++i)
    if (g_late[i].at == g_drawn && !g_late[i].of.frames++) g_late[i].of.screen = screen, g_late[i].of.ms = ms;
  ++g_drawn;
}

const SkinLate* skin_late(void) {
  static SkinLate told;
  for (int i = g_late_count - 1; i >= 0; --i) {
    if (g_late[i].at == g_drawn - 1) continue;
    told = g_late[i].of;
    g_late[i] = g_late[--g_late_count];
    if (told.frames) return &told;
  }
  return NULL;
}

static int g_patient, g_missing;
#define COPY_BYTES (2u << 20)  // some 10 ms of the console
static size_t g_copied;  // in this frame, of those there was no room for when they were decoded
int skin_patient(int on) {
  const int was = g_patient;
  g_patient = on;
  return was;
}
int skin_missing(void) {
  const int n = g_missing;
  g_missing = 0;
  return n;
}

void skin_frame(void) {
  g_shown = g_shown_next;
  g_shown_next = g_clock;
  g_large = 0;
  g_copied = 0;
#ifndef __vita__
  if (g_begun && ++g_begun > 3) g_beginning[0] = g_begun = 0;
#endif
}

int skin_want(const char* rel) {
  if (entry_of(rel)) return 1;
  if (!ahead_start()) {
    skin_get(rel);
    return 1;
  }
  pthread_mutex_lock(&g_lock);
  const int i = ahead_of(rel);
  Ahead got = {0};
  if (i < 0) ask(rel, 1, 0);
  else if (g_ahead[i].state == DECODED && (!g_ahead[i].px || !g_large)) {  // one a frame, as they are large
    got = take(&g_ahead[i]);
    g_large |= got.px != NULL;
  }
  else if (g_ahead[i].state == ASKED) g_ahead[i].wanted = 1;
  pthread_mutex_unlock(&g_lock);
  if (!got.state) return 0;
  keep(rel, got);
  return 1;
}

void skin_expect(const char* screen) {
#ifndef __vita__
  if (!g_lists && getenv("OTPV_SCREEN_LISTS")) g_lists = fopen(getenv("OTPV_SCREEN_LISTS"), "w");
  if (screen) snprintf(g_beginning, sizeof g_beginning, "%s", screen);
  g_begun = !screen;
#endif
  if (!ahead_start()) return;
  char* list = screen ? pack_list(screen) : NULL;
  pthread_mutex_lock(&g_lock);
  // What a screen has read ahead is still to be shown when it has begun.
  g_open = screen ? 0 : g_open ? g_open : g_screen;
  ++g_screen;
  for (char* at = list; at && *at;) {
    char* end = strchr(at, '\n');
    if (end) *end = 0;
    const int i = ahead_of(at);
    SkinEntry* const e = i < 0 ? entry_of(at) : NULL;
    if (i >= 0) g_ahead[i].screen = g_screen, g_ahead[i].listed = 1;
    else if (e) e->screen = g_screen;
    else if (*at && !ask(at, 0, 1)) break;
    if (!end) break;
    at = end + 1;
  }
  // What was expected of the one before and has not been asked for.
  for (int i = 0; i < AHEAD; ++i)
    if (!g_ahead[i].wanted && g_ahead[i].screen != g_screen && (g_ahead[i].state == ASKED || g_ahead[i].state == DECODED)) drop(take(&g_ahead[i]));
  pthread_mutex_unlock(&g_lock);
  free(list);
}

void skin_expect_too(const char* rel) {
  SkinEntry* const e = entry_of(rel);
  if (e) e->screen = g_screen;
  if (e || !ahead_start()) return;
  pthread_mutex_lock(&g_lock);
  if (ahead_of(rel) < 0) ask(rel, 0, 1);
  pthread_mutex_unlock(&g_lock);
}

int skin_settle(void) {
  if (!g_thread_count) return 0;
  int left = 0, more = 1;
  for (size_t copied = 0; more && copied < COPY_BYTES;) {
    Ahead got = {0};
    more = left = 0;
    pthread_mutex_lock(&g_lock);
    for (int i = 0; i < AHEAD; ++i) {
      Ahead* a = &g_ahead[i];
      if (a->state == FREE || a->wanted || a->screen != g_screen) continue;
      left = 1;
      if (a->state != DECODED) continue;
      ++more;
      if (!got.state || (int)(a->turn - got.turn) < 0) got = *a;
    }
    if (got.state) take(&g_ahead[ahead_of(got.rel)]);
    pthread_mutex_unlock(&g_lock);
    if (!got.state) break;
    if (got.px) copied += (size_t)got.w * (size_t)got.h * 4;
    if (!entry_of(got.rel)) keep(got.rel, got);
    else drop(got);
    left = --more ? 2 : 1;
  }
  return left;
}

#define HELP_PIXELS (128 * 1024)  // some 10 ms of the console

int skin_help(void) {
  if (!g_thread_count) return 0;
  Ahead got = {0};
  pthread_mutex_lock(&g_lock);
  int last = -1;
  for (int i = 0; i < AHEAD; ++i) {
    const Ahead* a = &g_ahead[i];
    if (a->state != ASKED || (last >= 0 && (int)(a->turn - g_ahead[last].turn) < 0)) continue;
    const int pixels = pack_pixels(a->rel);
    if (pixels && pixels <= HELP_PIXELS) last = i;
  }
  if (last >= 0) got = take(&g_ahead[last]);
  pthread_mutex_unlock(&g_lock);
  if (last < 0) return 0;
  if (entry_of(got.rel)) return 1;
  got.px = decode(got.rel, &got.w, &got.h);
  got.cover = gfx_cover_of(got.px, got.w, got.h, 0);
  keep(got.rel, got);
  return 1;
}

int skin_ready(const char* rel) {
  if (entry_of(rel) || !g_thread_count) return 1;
  pthread_mutex_lock(&g_lock);
  const int i = ahead_of(rel), ready = i < 0 || g_ahead[i].state == DECODED;
  pthread_mutex_unlock(&g_lock);
  return ready;
}

GfxTexture* skin_get(const char* rel) {
  if (!rel || !*rel) return NULL;
  const SkinEntry* known = entry_of(rel);
  if (known) return known->tex;

#ifndef __vita__
  if (g_lists && g_beginning[0]) {
    fprintf(g_lists, "%s %s\n", g_beginning, rel);
    fflush(g_lists);
  }
#endif
#ifdef OTPV_BENCH
  const uint64_t since = bench_us();
#endif
  Ahead got = {0};
  if (g_thread_count && g_patient) {
    pthread_mutex_lock(&g_lock);
    const int i = ahead_of(rel);
    const int made = i >= 0 && g_ahead[i].state == DECODED;
    const size_t bytes = made && g_ahead[i].px ? (size_t)g_ahead[i].w * (size_t)g_ahead[i].h * 4 : 0;
    const int there = made && (!bytes || !g_copied || g_copied + bytes <= COPY_BYTES);
    if (there) got = take(&g_ahead[i]), g_copied += bytes;
    const int asked = there || i >= 0 || ask(rel, 0, 0);
    pthread_mutex_unlock(&g_lock);
    if (there) return keep(rel, got);
    if (asked) {
      if (i < 0) told_unexpected(rel);
      drawn_without(rel);
      ++g_missing;
      return NULL;
    }
  }
  if (g_thread_count) {
    pthread_mutex_lock(&g_lock);
    const int i = ahead_of(rel);
    if (i >= 0) {
      if (g_ahead[i].state == ASKED) take(&g_ahead[i]);  // no thread has come to it: it is quicker here
      else {
        const int was = work_on(WORK_WAIT);
        while (g_ahead[i].state == DECODING) sync_wait(&g_decoded, &g_lock);
        work_on(was);
        got = take(&g_ahead[i]);
      }
    }
    pthread_mutex_unlock(&g_lock);
  }
  if (!got.state) {
    got.px = decode(rel, &got.w, &got.h);
    got.cover = gfx_cover_of(got.px, got.w, got.h, 0);
    told_unexpected(rel);
  }
#ifdef OTPV_BENCH
  bench_spent(BENCH_PICTURE, since);
#endif
  return keep(rel, got);
}
