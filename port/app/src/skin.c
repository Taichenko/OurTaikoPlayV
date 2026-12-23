#include "skin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asset_io.h"
#include "bench_vita.h"
#include "pictures.h"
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
} SkinEntry;

static char g_root[256] = "";
static SkinEntry g_entries[SKIN_MAX_ENTRIES];
static int g_count = 0;
static unsigned int g_clock = 0;
static unsigned int g_bytes = 0;

// Keep the decoded-texture cache inside a fixed budget instead of letting it grow with every
// genre backdrop visited. The active set of a screen is far below this (play ~30 MB).
#define SKIN_BUDGET_BYTES (64u * 1024u * 1024u)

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

static void evict_oldest(void) {
  if (g_count <= 0) return;
  int oldest = 0;
  for (int i = 1; i < g_count; ++i)
    if (g_entries[i].used < g_entries[oldest].used) oldest = i;
  entry_remove(oldest);
}

void skin_set_root(const char* root) {
  if (!root) root = "";
  snprintf(g_root, sizeof g_root, "%s", root);
}

const char* skin_root(void) { return g_root; }

void skin_evict(const char* prefix) {
  if (!prefix || !*prefix) return;
  const size_t n = strlen(prefix);
  int out = 0;
  for (int i = 0; i < g_count; ++i) {
    if (strncmp(g_entries[i].rel, prefix, n) == 0) {
      if (g_entries[i].tex) gfx_texture_free(g_entries[i].tex);
      if (g_bytes >= g_entries[i].bytes) g_bytes -= g_entries[i].bytes;
    } else {
      if (out != i) g_entries[out] = g_entries[i];
      ++out;
    }
  }
  g_count = out;
}

void skin_shutdown(void) {
  for (int i = 0; i < g_count; ++i) {
    if (g_entries[i].tex) gfx_texture_free(g_entries[i].tex);
    g_entries[i].tex = NULL;
    g_entries[i].rel[0] = '\0';
  }
  g_count = 0;
  g_bytes = 0;
  g_clock = 0;
}

static SkinEntry* entry_of(const char* rel) {
  ++g_clock;
  const unsigned int hash = hash_of(rel);
  for (int i = 0; i < g_count; ++i) {
    if (g_entries[i].hash == hash && strcmp(g_entries[i].rel, rel) == 0) {
      g_entries[i].used = g_clock;
      return &g_entries[i];
    }
  }
  return NULL;
}

static void entry_add(const char* rel, GfxTexture* t) {
  const unsigned int bytes = (unsigned int)gfx_texture_width(t) * (unsigned int)gfx_texture_height(t) * 4u;
  while (g_count > 0 && (g_bytes + bytes > SKIN_BUDGET_BYTES || g_count >= SKIN_MAX_ENTRIES))
    evict_oldest();
  SkinEntry* e = &g_entries[g_count++];
  snprintf(e->rel, sizeof e->rel, "%s", rel);
  e->hash = hash_of(rel);
  e->tex = t;
  e->used = g_clock;
  e->bytes = bytes;
  g_bytes += bytes;
}

// ---------------------------------------------------------------- ahead of time
enum { FREE, ASKED, DECODED };
typedef struct {
  int state;  // the thread sets DECODED, everything else happens on the game's
  char rel[160], path[420];
  uint32_t* px;  // NULL: it cannot be read
  int w, h;
} Ahead;
static Ahead g_ahead[2];

static void decode_ahead(void* arg) {
  Ahead* a = (Ahead*)arg;
  FILE* f = asset_open(a->path);
  if (f) {
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    void* data = size > 0 ? malloc((size_t)size) : NULL;
    fseek(f, 0, SEEK_SET);
    if (data && fread(data, 1, (size_t)size, f) == (size_t)size) a->px = pictures_decode(data, (int)size, &a->w, &a->h);
    free(data);
    fclose(f);
  }
  __atomic_store_n(&a->state, DECODED, __ATOMIC_RELEASE);
}

static void take(Ahead* a) {
  if (!entry_of(a->rel)) {
#ifdef OTPV_BENCH
    const uint64_t since = bench_us();
#endif
    GfxTexture* t = a->px ? gfx_texture_create(a->px, a->w, a->h) : NULL;
#ifdef OTPV_BENCH
    bench_spent(BENCH_TEXTURE, since);
#endif
    if (t) entry_add(a->rel, t);
    else skin_get(a->rel);
  }
  free(a->px);
  a->px = NULL;
  a->state = FREE;
}

int skin_want(const char* rel) {
  Ahead* unused = NULL;
  for (int i = 0; i < 2; ++i) {
    Ahead* a = &g_ahead[i];
    const int state = __atomic_load_n(&a->state, __ATOMIC_ACQUIRE);
    if (state == DECODED) {
      take(a);
      return !strcmp(a->rel, rel);  // one a frame, as they are large
    }
    if (state == FREE) unused = a;
    else if (!strcmp(a->rel, rel)) return 0;
  }
  if (entry_of(rel)) return 1;
  if (!unused) return 0;
  snprintf(unused->rel, sizeof unused->rel, "%s", rel);
  snprintf(unused->path, sizeof unused->path, "%s/%s", g_root, rel);
  unused->state = ASKED;
  pictures_run(decode_ahead, unused);
  if (__atomic_load_n(&unused->state, __ATOMIC_ACQUIRE) != DECODED) return 0;
  take(unused);
  return 1;
}

GfxTexture* skin_get(const char* rel) {
  if (!rel || !*rel) return NULL;
  const SkinEntry* known = entry_of(rel);
  if (known) return known->tex;

  char path[512];
  snprintf(path, sizeof path, "%s/%s", g_root, rel);
#ifdef OTPV_BENCH
  const uint64_t since = bench_us();
#endif
  GfxTexture* t = gfx_texture_load(path);
#ifdef OTPV_BENCH
  bench_spent(BENCH_PICTURE, since);
  sceClibPrintf("OTPV_BENCH loads %s\n", rel);
#endif
  if (!t) {
    fprintf(stderr, "skin: missing %s\n", path);
    return NULL;
  }
  entry_add(rel, t);
  return t;
}
