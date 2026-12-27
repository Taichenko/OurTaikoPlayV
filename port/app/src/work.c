#include "work.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
static uintptr_t self(void) { return (uintptr_t)sceKernelGetThreadId(); }
uint64_t work_clock(void) { return sceKernelGetProcessTimeWide(); }
#else
#include <pthread.h>
#include <time.h>
static uintptr_t self(void) { return (uintptr_t)pthread_self(); }
uint64_t work_clock(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}
#endif

static uintptr_t g_thread;  // 0: nothing is counted
static int g_kind;
static uint64_t g_since;
static struct { uint64_t us; size_t bytes; int count; } g_done[WORK_KINDS];

static struct { const char *now, *longest; uint64_t since, us; } g_part;

int work_counted(void) {
  const uintptr_t thread = __atomic_load_n(&g_thread, __ATOMIC_RELAXED);
  return thread && thread == self();
}

void work_frame(void) {
  __atomic_store_n(&g_thread, self(), __ATOMIC_RELAXED);
  memset(g_done, 0, sizeof g_done);
  memset(&g_part, 0, sizeof g_part);
  g_kind = WORK_ELSE;
}

int work_on(int kind) {
  if (!work_counted() || kind == g_kind) return kind;
  const int before = g_kind;
  const uint64_t now = work_clock();
  if (before != WORK_ELSE) g_done[before].us += now - g_since;
  g_since = now;
  g_kind = kind;
  return before;
}

const char* work_at(const char* part) {
  if (!work_counted()) return part;
  const uint64_t now = work_clock();
  if (g_part.now && now - g_part.since > g_part.us) {
    g_part.us = now - g_part.since;
    g_part.longest = g_part.now;
  }
  const char* const before = g_part.now;
  g_part.now = part;
  g_part.since = now;
  return before;
}

void work_did(int kind, size_t bytes) {
  if (!work_counted()) return;
  ++g_done[kind].count;
  g_done[kind].bytes += bytes;
}

int work_count(int kind) { return g_done[kind].count; }
size_t work_bytes(int kind) { return g_done[kind].bytes; }

const char* work_told(void) {
  static const char* const NAMES[WORK_KINDS] = {"", "files", "decoding", "textures", "glyphs", "chart", "model", "freeing", "waiting", "songs and scores", "locks"};
  static char text[240];
  int n = 0;
  text[0] = 0;
  for (int i = WORK_ELSE + 1; i < WORK_KINDS; ++i) {
    if (g_done[i].us < 1000 || n >= (int)sizeof text) continue;
    n += snprintf(text + n, sizeof text - (size_t)n, "%s%s %d ms", n ? ", " : "", NAMES[i], (int)(g_done[i].us / 1000));
    if (g_done[i].count && n < (int)sizeof text) n += snprintf(text + n, sizeof text - (size_t)n, " in %d", g_done[i].count);
    if (g_done[i].bytes && n < (int)sizeof text)
      n += snprintf(text + n, sizeof text - (size_t)n, " (%u KB)", (unsigned)(g_done[i].bytes / 1024));
  }
  work_at(NULL);
  if (g_part.us >= 10000 && n < (int)sizeof text)
    snprintf(text + n, sizeof text - (size_t)n, "%slongest in %s %d ms", n ? ", " : "", g_part.longest, (int)(g_part.us / 1000));
  return text;
}
