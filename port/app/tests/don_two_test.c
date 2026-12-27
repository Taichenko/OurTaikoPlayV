// Two Dons and the one thread that makes their poses, in a play against a ghost: a wince is on the picture as soon as the
// Don winces, though the poses take the thread as long as the console's do. Time is made here: the thread's work lasts
// what it is given in refreshes that are counted, not waited for, so that a busy computer changes nothing.
//   don_two_test <skin>
#include "../src/don_poses.h"
#include "../src/gfx.h"
enum { ROOM = 92 };  // for a costume's poses on the console (its log of 2026-12-26)
static void slow(int by, int place, const DonPose* pose);
static int drawn(int pose, int behind, int picture, float thickness, float fx, float fy);
#define poses_start(n, make, ahead) poses_start(ROOM, slow, 1)
#define gfx_model_poses() ROOM
#define gfx_model_draw drawn
#include "../src/don3d.c"
#undef poses_start

#include <assert.h>

static int drawn(int pose, int behind, int picture, float thickness, float fx, float fy) {
  (void)pose, (void)behind, (void)picture, (void)thickness, (void)fx, (void)fy;
  return 1;
}

static double g_cost[2], g_clock, g_until;  // ms: a pose of either Don, the time, and when the thread is done with its pose
static int g_busy, g_own;                   // g_busy and g_clock: atomic, for the thread may take a pose up as the time is set
static double now(void) {
  double ms;
  __atomic_load(&g_clock, &ms, __ATOMIC_ACQUIRE);
  return ms;
}
static void set_now(double ms) {
  __atomic_store(&g_clock, &ms, __ATOMIC_RELEASE);
}
static void slow(int by, int place, const DonPose* pose) {
  (void)place;
  if (!by) {
    ++g_own;
    return;
  }
  g_until = now() + g_cost[pose->who];
  __atomic_store_n(&g_busy, 1, __ATOMIC_RELEASE);
  while (__atomic_load_n(&g_busy, __ATOMIC_ACQUIRE)) usleep(5);
}
// The thread has a pose in hand, or nothing to do.
static int at_work(void) {
  for (int i = 0; i < 60; ++i) {
    if (__atomic_load_n(&g_busy, __ATOMIC_ACQUIRE)) return 1;
    usleep(20);
  }
  return 0;
}
static void pass(double ms) {
  const double end = now() + ms;
  while (at_work() && g_until <= end) {
    set_now(g_until);
    __atomic_store_n(&g_busy, 0, __ATOMIC_RELEASE);
  }
  set_now(end);
}

typedef struct { int winces, late, most, refreshes, seen, made, own, old; } Told;  // old: refreshes with a picture older than a turn's
static Told play(double bpm, double own_ms, double other_ms) {
  static DonPose was[2];
  static DonModel costume;  // no other than the plain one, but its poses are the thread's alone
  Told told = {0};
  costume = g_plain;
  g_cost[0] = own_ms;
  g_cost[1] = other_ms;
  s_second = SECOND_HERE;
  for (int i = 0; i < 2; ++i) {
    don3d_as(i);
    don3d_lane(i);
    don3d_reset();
    don->model = &costume;
    don->shown_ready = 0;
  }
  don3d_as(0);
  const int before = poses_made(1), had = g_own;
  int since = -1;
  for (int i = 0; i < 1800; ++i) {
    const double now = i * 1000.0 / 60, beat = now * bpm / 60000, in_song = fmod(beat, 32);
    const int gogo = in_song >= 16, misses = i > 120 && i % 60 == 30 && !gogo;
    for (int d = 0; d < 2; ++d) {
      don3d_as(d);
      if (misses && !d) don3d_react(DON_ANIM_MISS);
      if (d && i % 97 == 50 && !gogo) don3d_react(DON_ANIM_COMBO);
      don3d_expect_gogo(((gogo ? 32 : 16) - in_song) * 60000 / bpm);
      don3d_drive(1000 + now, bpm, beat, gogo, 0, 1, !d && i % 60 >= 30, 0, 0);
    }
    don3d_as(0);
    don3d_prepare();
    for (int d = 0; d < 2; ++d) {
      don3d_as(d);
      const DonPose is = pose_now();
      told.old += i > 120 && !same_pose(&don->shown_pose, &is) && !same_pose(&don->shown_pose, &was[d]);
      was[d] = is;
    }
    don3d_as(0);
    if (misses) ++told.winces, since = 0;
    const int winces = don3d_anim() == DON_ANIM_MISS, shows = don->shown_pose.anim == DON_ANIM_MISS;
    told.refreshes += winces;
    told.seen += shows;
    if (since >= 0 && (shows || !winces)) {
      told.late += since > 1;  // every second refresh is the other's
      if (since > told.most) told.most = since;
      since = -1;
    }
    since += since >= 0;
    pass(1000.0 / 60);
  }
  told.made = poses_made(1) - before;
  told.own = g_own - had;
  return told;
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  skin_set_root(argv[1]);
  don3d_set_root(argv[1]);
  don3d_read();
  assert(don3d_ready());
  // The console made 210 a second in a battle: 4.7 ms each, more for a costume and less for the other's plain look.
  // The last is more than there is time for, and only told: it comes out otherwise each time.
  static const double COST[][2] = {{4.7, 4.7}, {6.4, 3.0}, {7.5, 3.5}, {9.0, 4.0}};
  static const double BPMS[] = {128, 150, 170, 200};
  int late = 0, beyond = 0;
  for (unsigned c = 0; c < sizeof COST / sizeof *COST; ++c)
    for (unsigned b = 0; b < sizeof BPMS / sizeof *BPMS; ++b) {
      const Told t = play(BPMS[b], COST[c][0], COST[c][1]);
      printf("%.1f and %.1f ms a pose, BPM %.0f: %d of %d winces late, by %d refreshes at most; %d refreshes long, %d on the picture; %d of 3600 pictures old; %d poses made ahead, %d in their frame\n",
             COST[c][0], COST[c][1], BPMS[b], t.late, t.winces, t.most, t.refreshes, t.seen, t.old, t.made, t.own);
      *(c < 3 ? &late : &beyond) += t.late;
    }
  printf("%d late, %d where the thread cannot keep up\n", late, beyond);
  __atomic_store_n(&g_busy, 0, __ATOMIC_RELEASE);
  don3d_tell();
  return late > 0;
}
