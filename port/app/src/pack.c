#include "pack.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "work.h"

#ifdef __vita__
#include <psp2/io/fcntl.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "threads_vita.h"
#else
#include "asset_io.h"
#endif

#define HEAD 20
typedef struct { uint32_t name, at, size, raw; uint16_t w, h; uint32_t spare; } Item;
_Static_assert(sizeof(Item) == 24, "as pack_pictures.py writes it");

static Item* g_items;
static char* g_names;
static uint32_t g_count, g_size;
static uint8_t* g_kept;            // the file in memory,
static volatile uint32_t g_have;   // as far as it has been read
static volatile int g_stop;

// ---------------------------------------------------------------- the file, which several threads read
#ifdef __vita__
static SceUID g_file = -1, g_block = -1, g_thread = -1;
static int file_open(const char* path) { return (g_file = sceIoOpen(path, SCE_O_RDONLY, 0)) >= 0; }
static int file_read(void* to, uint32_t n, uint32_t at) {
  const int was = work_on(WORK_FILES);
  uint32_t got = 0;
  for (int k; got < n && (k = sceIoPread(g_file, (char*)to + got, n - got, at + got)) > 0;) got += (uint32_t)k;
  work_did(WORK_FILES, got);
  work_on(was);
  return got == n;
}
static void file_close(void) {
  if (g_file >= 0) sceIoClose(g_file);
  g_file = -1;
}
#else
static FILE* g_file;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int file_open(const char* path) { return (g_file = asset_open(path)) != NULL; }
static int file_read(void* to, uint32_t n, uint32_t at) {
  pthread_mutex_lock(&g_lock);
  const int ok = fseek(g_file, (long)at, SEEK_SET) == 0 && fread(to, 1, n, g_file) == n;
  pthread_mutex_unlock(&g_lock);
  return ok;
}
static void file_close(void) {
  if (g_file) fclose(g_file);
  g_file = NULL;
}
#endif

int pack_open(const char* path) {
  uint32_t head[HEAD / 4];
  pack_close();
  if (!file_open(path)) return 0;
  if (file_read(head, sizeof head, 0) && !memcmp(head, "OTPP", 4) && head[1] == 1 && head[2] < 65536 && head[3] < 1u << 24) {
    g_items = (Item*)malloc(head[2] * sizeof *g_items);
    g_names = (char*)malloc(head[3] + 1);
    if (g_items && g_names && file_read(g_items, head[2] * (uint32_t)sizeof *g_items, HEAD) &&
        file_read(g_names, head[3], HEAD + head[2] * (uint32_t)sizeof *g_items)) {
      g_names[head[3]] = 0;
      g_count = head[2];
      g_size = head[4];
      return 1;
    }
  }
  fprintf(stderr, "pack: %s cannot be used\n", path);
  pack_close();
  return 0;
}

int pack_is_open(void) { return g_count > 0; }

static const Item* find(const char* name) {
  uint32_t from = 0, to = g_count;
  while (from < to) {
    const uint32_t middle = (from + to) / 2;
    const int order = strcmp(name, g_names + g_items[middle].name);
    if (!order) return &g_items[middle];
    if (order < 0) to = middle;
    else from = middle + 1;
  }
  return NULL;
}

int pack_has(const char* name) { return find(name) != NULL; }

int pack_pixels(const char* name) {
  const Item* it = find(name);
  return it ? it->w * it->h : 0;
}

// The entry's bytes and `more` after them.
static void* unpack(const Item* it, uint32_t more) {
  uint8_t *own = NULL, *out = (uint8_t*)malloc(it->raw + more);
  const uint8_t* in = NULL;
  if (g_kept && __atomic_load_n(&g_have, __ATOMIC_ACQUIRE) >= it->at + it->size) in = g_kept + it->at;
  else if ((own = (uint8_t*)malloc(it->size)) && file_read(own, it->size, it->at)) in = own;
  int ok = 0;
  const int was = work_on(WORK_DECODE);
  work_did(WORK_DECODE, it->raw);
  z_stream z;
  memset(&z, 0, sizeof z);
  if (in && out && inflateInit2(&z, -15) == Z_OK) {
    z.next_in = (Bytef*)in;
    z.avail_in = it->size;
    z.next_out = out;
    z.avail_out = it->raw;
    ok = inflate(&z, Z_FINISH) == Z_STREAM_END && z.total_out == it->raw;
    inflateEnd(&z);
  }
  work_on(was);
  free(own);
  if (ok) return out;
  free(out);
  return NULL;
}

uint32_t* pack_picture(const char* name, int* w, int* h) {
  const Item* it = find(name);
  if (!it || !it->w || it->raw != (uint32_t)it->w * it->h * 4) return NULL;
  *w = it->w;
  *h = it->h;
  return (uint32_t*)unpack(it, 0);
}

char* pack_list(const char* screen) {
  char name[64];
  snprintf(name, sizeof name, "@%s", screen);
  const Item* it = find(name);
  char* text = it ? (char*)unpack(it, 1) : NULL;
  if (text) text[it->raw] = 0;
  return text;
}

#ifdef __vita__
static int keep_thread(SceSize n, void* arg) {
  (void)n; (void)arg;
  enum { PIECE = 64 * 1024 };  // the card does one read after the other, and somebody waits for another's
  while (!g_stop && g_have < g_size) {
    const uint32_t at = g_have, k = g_size - at < PIECE ? g_size - at : PIECE;
    if (!file_read(g_kept + at, k, at)) break;
    __atomic_store_n(&g_have, at + k, __ATOMIC_RELEASE);
    sceKernelDelayThread(1000);  // others read from the card as well
  }
  return 0;
}

void pack_keep(void) {
  if (g_kept || !g_size) return;
  void* at = NULL;
  g_block = sceKernelAllocMemBlock("otpv_pack", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, (g_size + 4095) & ~4095u, NULL);
  if (g_block < 0 || sceKernelGetMemBlockBase(g_block, &at) < 0) return;  // it is read from the card, then
  g_stop = 0;
  g_have = 0;
  g_kept = (uint8_t*)at;
  g_thread = sceKernelCreateThread("otpv_pack", keep_thread, PRIORITY_IDLE, 0x4000, 0, CORE_HELPERS, NULL);
  if (g_thread >= 0) sceKernelStartThread(g_thread, 0, NULL);
}
#else
void pack_keep(void) {}
#endif

void pack_close(void) {
  g_stop = 1;
#ifdef __vita__
  if (g_thread >= 0) {
    sceKernelWaitThreadEnd(g_thread, NULL, NULL);
    sceKernelDeleteThread(g_thread);
  }
  if (g_block >= 0) sceKernelFreeMemBlock(g_block);
  g_thread = g_block = -1;
#endif
  g_kept = NULL;
  g_have = g_size = g_count = 0;
  free(g_items);
  free(g_names);
  g_items = NULL;
  g_names = NULL;
  file_close();
}
