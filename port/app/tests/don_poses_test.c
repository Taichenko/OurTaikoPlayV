// The poses made ahead: each is the one asked for, none is written over while the GPU may read it, and a motion that
// goes on as foreseen, or round again, finds them made.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/don_poses.h"

static struct { DonPose pose; volatile int writing; } g_at[POSES_MOST];
static unsigned g_shown[POSES_MOST], g_frame = 100;
static int g_slow_us, g_broken;

static void make(int by, int place, const DonPose* pose) {
  (void)by;
  const unsigned now = __atomic_load_n(&g_frame, __ATOMIC_RELAXED);
  if (g_shown[place] && now - g_shown[place] < POSES_KEEP - 1) ++g_broken;  // it may be one on meanwhile
  if (__sync_lock_test_and_set(&g_at[place].writing, 1)) ++g_broken;
  g_at[place].pose = *pose;
  const int slow_us = __atomic_load_n(&g_slow_us, __ATOMIC_RELAXED);
  if (slow_us) usleep((useconds_t)slow_us);
  __sync_lock_release(&g_at[place].writing);
}

static int ahead(DonPose pose, int frames, DonPose* next) {
  for (int i = 0; i < 40; ++i) {
    pose.frame = (pose.frame + 1) % frames;
    next[i] = pose;
  }
  return 40;
}

// Shows `n` frames of a motion of `frames`; returns how many the frame made itself.
static int play(int anim, int frames, int n) {
  const int before = poses_made(0);
  DonPose next[40];
  for (int i = 0; i < n; ++i) {
    const DonPose pose = {anim, i % frames, 1, 0, 1.0f, 23.0f};
    poses_frame();
    __atomic_add_fetch(&g_frame, 1, __ATOMIC_RELAXED);
    const int count = ahead(pose, frames, next), place = poses_get(&pose, next, count);
    assert(place >= 0 && !g_at[place].writing && !memcmp(&g_at[place].pose, &pose, sizeof pose));
    g_shown[place] = g_frame;
    if (g_slow_us) usleep((useconds_t)g_slow_us * 2);
  }
  return poses_made(0) - before;
}

int main(void) {
  // Alone: whatever is asked for is made, and once only while there is room.
  poses_start(8, make, 0);
  assert(play(1, 3, 50) == 3);
  assert(play(2, 100, 200) == 200);
  poses_stop();
  // With the other thread, twice as fast as the frames: it is ahead after the first.
  memset(g_shown, 0, sizeof g_shown);
  g_slow_us = 1500;
  poses_start(64, make, 1);
  int late = play(1, 50, 200);
  assert(late <= 5);
  assert(poses_made(1) <= 50 + 40);  // the loop is kept
  late = play(3, 200, 120);
  printf("%d of 120 made in their own frame with a new motion\n", late);
  assert(late <= 5);
  // Fewer places than poses foreseen (a costume's): each is made once, not again and again in another one's place.
  poses_stop();
  memset(g_shown, 0, sizeof g_shown);
  poses_start(34, make, 1);
  const int before = poses_made(1);
  play(1, 200, 200);
  printf("%d made ahead for 200 shown, with 34 places\n", poses_made(1) - before);
  assert(poses_made(1) - before <= 200 + 34);
  // Only asked for, it comes a little later, and the game's thread makes none. Another model: none of the old is left.
  while (!poses_quiet()) usleep(100);
  poses_again(12);
  const int own = poses_made(0);
  const DonPose asked = {5, 3, 1, 0, 1.0f, 23.0f};
  assert(poses_ask(&asked, NULL, 0) < 0);
  int came = -1;
  for (int i = 0; i < 1000 && came < 0; ++i) {
    usleep(1000);
    came = poses_ask(&asked, NULL, 0);
  }
  assert(came >= 0 && came < 12 && !memcmp(&g_at[came].pose, &asked, sizeof asked) && poses_made(0) == own);
  // The least room there is: a motion that nobody foresaw is there at once.
  poses_stop();
  memset(g_shown, 0, sizeof g_shown);
  __atomic_store_n(&g_slow_us, 100, __ATOMIC_RELAXED);
  poses_start(10, make, 1);
  for (int i = 0; i < 100; ++i) play(i, 60, 1 + i % 3);
  poses_stop();
  memset(g_shown, 0, sizeof g_shown);
  poses_start(64, make, 1);
  // Motions change at any time, more than there is room for, and nobody waits.
  __atomic_store_n(&g_slow_us, 0, __ATOMIC_RELAXED);
  srand(3);
  for (int i = 0; i < 400; ++i) play(rand() % 12, 20 + rand() % 60, 1 + rand() % 20);
  for (int i = 0; i < 50; ++i) {  // and it stops at any time
    play(i, 30, rand() % 4);
    poses_stop();
    memset(g_shown, 0, sizeof g_shown);
    poses_start(16, make, 1);
  }
  poses_stop();
  assert(!g_broken);
  return 0;
}
