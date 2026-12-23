#include "skin.h"
#include "asset_io.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

// Single resident sibling PNG, including negative caching for missing covers.
GfxTexture* skin_jacket(const char* chart_path) {
  static char previous[256];
  static GfxTexture* cover;
  if (!chart_path) chart_path = "";
  if (!strcmp(previous, chart_path)) return cover;
  if (cover) gfx_texture_free(cover);
  cover = NULL;
  snprintf(previous, sizeof previous, "%s", chart_path);
  char path[400];
  snprintf(path, sizeof path, "%s", previous);
  char* ext = strrchr(path, '.');
  if (!ext) {
    size_t n = strlen(path);
    if (n + 4 >= sizeof path) return NULL;
    strcat(path, ".png");
  } else {
    char* e = ext + 1;
    if ((e[0]=='p'||e[0]=='P') && (e[1]=='n'||e[1]=='N') && (e[2]=='g'||e[2]=='G')) {
      /* already a PNG */
    } else if ((e[0]=='t'||e[0]=='T') && (e[1]=='j'||e[1]=='J') && (e[2]=='a'||e[2]=='A')) {
      strcpy(ext, ".png");
    } else {
      return NULL;
    }
  }
  FILE* f = asset_open(path);
  if (!f) return NULL;
  unsigned char h[24];
  size_t n = fread(h, 1, sizeof h, f);
  fclose(f);
  if (n != sizeof h || memcmp(h, "\211PNG\r\n\032\n", 8) || memcmp(h+12,"IHDR",4)) return NULL;
  for (int i=16; i<=20; i+=4) {
    unsigned size = h[i+2]*256u + h[i+3];
    if (h[i] || h[i+1] || !size || size > 1024) return NULL;
  }
  cover = gfx_texture_load(path);
  return cover;
}

void skin_shutdown(void) {
  skin_jacket(NULL);
  for (int i = 0; i < g_count; ++i) {
    if (g_entries[i].tex) gfx_texture_free(g_entries[i].tex);
    g_entries[i].tex = NULL;
    g_entries[i].rel[0] = '\0';
  }
  g_count = 0;
  g_bytes = 0;
  g_clock = 0;
}

GfxTexture* skin_get(const char* rel) {
  if (!rel || !*rel) return NULL;
  ++g_clock;
  const unsigned int hash = hash_of(rel);
  for (int i = 0; i < g_count; ++i) {
    if (g_entries[i].hash == hash && strcmp(g_entries[i].rel, rel) == 0) {
      g_entries[i].used = g_clock;
      return g_entries[i].tex;
    }
  }

  char path[512];
  snprintf(path, sizeof path, "%s/%s", g_root, rel);
  GfxTexture* t = gfx_texture_load(path);
  if (!t) {
    fprintf(stderr, "skin: missing %s\n", path);
    return NULL;
  }
  unsigned int bytes = (unsigned int)gfx_texture_width(t) * (unsigned int)gfx_texture_height(t) * 4u;
  while (g_count > 0 && (g_bytes + bytes > SKIN_BUDGET_BYTES || g_count >= SKIN_MAX_ENTRIES))
    evict_oldest();

  snprintf(g_entries[g_count].rel, sizeof g_entries[g_count].rel, "%s", rel);
  g_entries[g_count].hash = hash;
  g_entries[g_count].tex = t;
  g_entries[g_count].used = g_clock;
  g_entries[g_count].bytes = bytes;
  ++g_count;
  g_bytes += bytes;
  return t;
}
