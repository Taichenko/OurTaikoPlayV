#include "locks_vita.h"

#include <psp2/kernel/threadmgr.h>
#include <pthread.h>
#include <reent.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "work.h"

int __real_pthread_mutex_lock(pthread_mutex_t* lock);
void __real___malloc_lock(struct _reent* r);
void __real___malloc_unlock(struct _reent* r);
FILE* __real___sfp(struct _reent* r);

#define PLACES 256  // two locks in one only make the wrong thread go first, and only while the game's waits
static SceUID g_taken_by[PLACES];
static volatile SceUID g_malloc_by;
static int g_malloc_deep;  // it may be taken again by who has it: realloc calls malloc

#define NAMES 40
static struct { const void* lock; const char* name; } g_names[NAMES];
static int g_named;

static struct { uint64_t us; const char* name; char by[32]; int priority; } g_longest;

void locks_name(const void* lock, const char* name) {
  const int at = __atomic_fetch_add(&g_named, 1, __ATOMIC_ACQ_REL);
  if (at < NAMES) {
    g_names[at].name = name;
    g_names[at].lock = lock;
  }
}

void locks_frame(void) { g_longest.us = 0; }

const char* locks_told(void) {
  static char text[96];
  text[0] = 0;
  if (g_longest.us >= 1000)
    snprintf(text, sizeof text, "the longest for %s, %.31s at %d had it", g_longest.name, g_longest.by, g_longest.priority);
  return text;
}

static SceUID* place_of(const void* lock) { return &g_taken_by[((uintptr_t)lock >> 4 ^ (uintptr_t)lock >> 12) % PLACES]; }

typedef struct {
  SceKernelThreadInfo holder;
  SceUID by;
  int was, raised;
  uint64_t since;
} Wait;

static void wait_begins(Wait* w, SceUID by) {
  w->was = work_on(WORK_LOCKS);
  w->since = work_clock();
  w->by = by;
  w->raised = 0;
  memset(&w->holder, 0, sizeof w->holder);
  w->holder.size = sizeof w->holder;
  if (by <= 0 || sceKernelGetThreadInfo(by, &w->holder) < 0) return;
  const int mine = sceKernelGetThreadCurrentPriority();
  w->raised = w->holder.currentPriority > mine && sceKernelChangeThreadPriority(by, mine) >= 0;
}

static void wait_ends(Wait* w, const void* lock) {
  if (w->raised) sceKernelChangeThreadPriority(w->by, w->holder.currentPriority);
  const uint64_t us = work_clock() - w->since;
  work_did(WORK_LOCKS, 0);
  work_on(w->was);
  if (us <= g_longest.us) return;
  g_longest.us = us;
  g_longest.name = lock ? "a lock" : "malloc";
  for (int i = 0; lock && i < g_named && i < NAMES; ++i)
    if (g_names[i].lock == lock) g_longest.name = g_names[i].name;
  memcpy(g_longest.by, w->holder.name, sizeof g_longest.by);
  g_longest.priority = w->holder.currentPriority;
}

int __wrap_pthread_mutex_lock(pthread_mutex_t* lock) {
  const SceUID me = sceKernelGetThreadId();
  SceUID* const taken_by = place_of(lock);
  int failed;
  if (work_counted() && pthread_mutex_trylock(lock)) {
    Wait w;
    wait_begins(&w, __atomic_load_n(taken_by, __ATOMIC_RELAXED));
    failed = __real_pthread_mutex_lock(lock);
    wait_ends(&w, lock);
  } else {
    failed = work_counted() ? 0 : __real_pthread_mutex_lock(lock);
  }
  if (!failed) __atomic_store_n(taken_by, me, __ATOMIC_RELAXED);
  return failed;
}

void __wrap___malloc_lock(struct _reent* r) {
  const SceUID me = sceKernelGetThreadId(), by = g_malloc_by;
  if (by && by != me && work_counted()) {
    Wait w;
    wait_begins(&w, by);
    __real___malloc_lock(r);
    wait_ends(&w, NULL);
  } else {
    __real___malloc_lock(r);
  }
  g_malloc_by = me;
  ++g_malloc_deep;
}

void __wrap___malloc_unlock(struct _reent* r) {
  if (!--g_malloc_deep) g_malloc_by = 0;
  __real___malloc_unlock(r);
}

// fopen, fmemopen and the like: the C library looks for a FILE nobody has with no lock at all, so that two threads may be
// given the same one, and whoever closes it first takes the file from the other. The places it has for a lock are empty.
// malloc's is taken instead, for a few instructions: it is there already, and __sfp calls malloc itself.
FILE* __wrap___sfp(struct _reent* r) {
  __wrap___malloc_lock(r);
  FILE* const f = __real___sfp(r);
  __wrap___malloc_unlock(r);
  return f;
}
void __wrap___sfp_lock_acquire(void) { __wrap___malloc_lock(_REENT); }  // as fclose gives one back
void __wrap___sfp_lock_release(void) { __wrap___malloc_unlock(_REENT); }
