#include "don_poses.h"

#include <pthread.h>
#include <string.h>

#include "threads_vita.h"
#include "work.h"

enum { NONE, MAKING, MADE };
static struct { DonPose pose; int state; unsigned used, shown, wanted; } g_places[POSES_MOST];
static int g_count, g_ahead, g_stop, g_made[2];
static DonPose g_next[1 + POSES_WANTED];  // what is shown now, and what comes after it
static int g_nexts;
static int g_from;        // where in g_next the thread begins
static unsigned g_asked;  // how many times g_next has changed
static unsigned g_now = POSES_KEEP;
static void (*g_make)(int by, int place, const DonPose* pose);
static pthread_t g_thread;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_work = PTHREAD_COND_INITIALIZER, g_done = PTHREAD_COND_INITIALIZER;  // the thread's, the game's

static int same(const DonPose* a, const DonPose* b) {
  return a->frame == b->frame && a->anim == b->anim && a->face == b->face && a->tint == b->tint && a->scale == b->scale && a->turn == b->turn && a->who == b->who && a->mirror == b->mirror;
}

static int find(const DonPose* pose) {
  for (int i = 0; i < g_count; ++i)
    if (g_places[i].state != NONE && same(&g_places[i].pose, pose)) return i;
  return -1;
}

// The place whose pose was not used for the longest time and which the GPU cannot be reading. The thread (`by` == 1)
// leaves those that come next, too, and those that did a moment ago: of what may come some frames do not have each.
// -1: there is none.
static int take(int by, const DonPose* pose) {
  int best = -1;
  unsigned oldest = 0;
  for (int i = 0; i < g_count; ++i) {
    if (g_places[i].state == NONE) { best = i; break; }
    if (g_places[i].state == MAKING || g_now - g_places[i].shown < POSES_KEEP || (by && g_now - g_places[i].wanted < 4)) continue;
    const unsigned age = g_now - g_places[i].used;
    if (age >= oldest) {
      oldest = age + 1;
      best = i;
    }
  }
  if (best >= 0) {
    g_places[best].pose = *pose;
    g_places[best].state = MAKING;
  }
  return best;
}

// With the lock, which is let go meanwhile.
static void make(int by, int place, const DonPose* pose) {
  pthread_mutex_unlock(&g_lock);
  const int was = work_on(WORK_MODEL);
  g_make(by, place, pose);
  work_did(WORK_MODEL, 0);
  work_on(was);
  pthread_mutex_lock(&g_lock);
  g_places[place].state = MADE;
  g_places[place].used = g_now;
  g_places[place].shown = g_now - POSES_KEEP;  // not yet
  ++g_made[by];
}

static void* ahead(void* arg) {
  (void)arg;
  thread_be(PRIORITY_DON, CORE_HELPERS);
  pthread_mutex_lock(&g_lock);
  int i = 0;  // those before it are there: the game waits for the lock, so they are not all looked for every time
  int whose = 0;  // the Don that asked last
  unsigned asked = g_asked, now = g_now;
  while (!g_stop) {
    int place = -1;
    DonPose pose;
    if (asked != g_asked || now != g_now) {
      i = g_from;
      // Two Dons ask by turns, and this thread may not come to the end of one's list before the other asks: what is there
      // of the rest stays all the same, or the other's poses would take the places of a miss's that is yet to come.
      if (g_nexts && g_next[0].who != whose) {
        whose = g_next[0].who;
        for (int k = i; k < g_nexts; ++k) {
          const int at = find(&g_next[k]);
          if (at >= 0) g_places[at].wanted = g_now;
        }
      }
    }
    asked = g_asked;
    now = g_now;
    for (; i < g_nexts && place < 0; ++i) {
      const int at = find(&g_next[i]);
      if (at >= 0) {
        g_places[at].wanted = g_now;
        continue;
      }
      pose = g_next[i];
      if ((place = take(1, &pose)) < 0) break;
    }
    if (place < 0) {
      sync_wait(&g_work, &g_lock);
      continue;
    }
    g_places[place].wanted = g_now;
    make(1, place, &pose);
    pthread_cond_signal(&g_done);
  }
  pthread_mutex_unlock(&g_lock);
  return NULL;
}

void poses_prepare(void) {
  static int made;
  if (made++) return;
  sync_make(&g_lock, &g_work);
  sync_make(NULL, &g_done);
}

void poses_start(int n, void (*make_one)(int by, int place, const DonPose* pose), int with_thread) {
  poses_stop();
  poses_prepare();
  memset(g_places, 0, sizeof g_places);
  g_count = n < POSES_MOST ? n : POSES_MOST;
  g_make = make_one;
  g_nexts = g_stop = 0;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 128 * 1024);
  g_ahead = with_thread && !pthread_create(&g_thread, &attr, ahead, NULL);
  pthread_attr_destroy(&attr);
}

void poses_stop(void) {
  if (g_ahead) {
    pthread_mutex_lock(&g_lock);
    g_stop = 1;
    pthread_cond_signal(&g_work);
    pthread_mutex_unlock(&g_lock);
    pthread_join(g_thread, NULL);
  }
  g_ahead = g_count = 0;
}

void poses_frame(void) {
  pthread_mutex_lock(&g_lock);
  ++g_now;
  pthread_mutex_unlock(&g_lock);
}

// With the lock.
static void want(const DonPose* pose, const DonPose* next, int nexts) {
  ++g_asked;
  g_from = 0;
  g_next[0] = *pose;  // the thread leaves this one where it is
  // More than there are places for, beside those the GPU may read yet, and the thread would make each again and again
  // in the place of another that is wanted as well.
  const int room = g_count - POSES_KEEP - 2, most = room < POSES_WANTED ? room > 0 ? room : 0 : POSES_WANTED;
  g_nexts = 1 + (nexts < most ? nexts : most);
  memcpy(g_next + 1, next, (size_t)(g_nexts - 1) * sizeof *next);
}

int poses_ask(const DonPose* pose, const DonPose* next, int nexts) {
  if (!g_ahead) return poses_get(pose, next, nexts);
  pthread_mutex_lock(&g_lock);
  want(pose, next, nexts);
  int place = find(pose);
  // By the time it is made another one is to be shown, and so on: rather the next, until the thread is ahead again.
  g_from = place < 0 && g_nexts > 1;
  if (place >= 0 && g_places[place].state == MAKING) place = -1;
  if (place >= 0) g_places[place].used = g_places[place].shown = g_now;
  pthread_cond_signal(&g_work);
  pthread_mutex_unlock(&g_lock);
  return place;
}

int poses_quiet(void) {
  int busy = 0;
  pthread_mutex_lock(&g_lock);
  ++g_asked;
  g_nexts = 0;
  for (int i = 0; i < g_count; ++i) busy |= g_places[i].state == MAKING;
  pthread_mutex_unlock(&g_lock);
  return !busy;
}

void poses_again(int n) {
  pthread_mutex_lock(&g_lock);
  memset(g_places, 0, sizeof g_places);
  g_count = n < POSES_MOST ? n : POSES_MOST;
  pthread_mutex_unlock(&g_lock);
}

int poses_get(const DonPose* pose, const DonPose* next, int nexts) {
  pthread_mutex_lock(&g_lock);
  want(pose, next, nexts);
  int place;
  const int was = work_on(WORK_WAIT);
  // The place may have gone to another pose by the time a wait is over.
  while ((place = find(pose)) >= 0 && g_places[place].state == MAKING) sync_wait(&g_done, &g_lock);
  work_on(was);
  if (place < 0 && (place = take(0, pose)) >= 0) make(0, place, pose);
  if (place >= 0) g_places[place].used = g_places[place].shown = g_now;
  if (g_ahead) pthread_cond_signal(&g_work);
  pthread_mutex_unlock(&g_lock);
  return place;
}

int poses_made(int by) {
  pthread_mutex_lock(&g_lock);
  const int n = g_made[by];
  pthread_mutex_unlock(&g_lock);
  return n;
}
