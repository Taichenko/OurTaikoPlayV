// Frames through a display queue as vita2d has it: three buffers, two frames waiting at most, one shown a refresh.
// What a frame is told must go as far from the one before as its picture comes after it.
//   cc -I../src pace_test.c ../src/pace.c -lm -o pace_test && ./pace_test
#include "pace.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N 1200
#define START_US 5000000.0

typedef struct { double refresh_us, wake_us, told_late; unsigned first; int depth_more; double cpu[N], gpu[N]; } Run;
typedef struct {
  int repeats, uneven, uneven_most, bursts;  // refreshes that repeated a picture; frames told another step than shown
  double early, late, mean;                  // of the time told against the clock at a frame's begin, ms
  double step_most;                          // ms off a whole refresh
  int latency;                               // refreshes, of the last frame
  double clock_most, told_most;              // ms that a step is off from the pictures', of the clock's time and of the told
} Seen;

static int g_failed;
static void check(const char* what, double got, double most) {
  const int ok = got <= most;
  printf("  %-58s %8.3f (at most %.3f) %s\n", what, got, most, ok ? "ok" : "FAILED");
  if (!ok) g_failed = 1;
}

static double jitter(double most) { return most * rand() / RAND_MAX; }

static Seen play(const Run* r) {
  static double begun[N], handed[N], set[N], told[N];
  static long on[N];  // the refresh each picture comes on with, from 0
  Pace p;
  Seen s = {0};
  double now = START_US, gpu_free = 0, sum = 0;
  memset(&p, 0, sizeof p);
  srand(1);
  s.early = 1e9;
  s.late = -1e9;
  for (int i = 0; i < N; ++i) {
    // What the display's thread has told by now: pictures are set right after the one before came on.
    PaceDisplay d = {0};
    for (int k = i - 1; k >= 0 && !d.shown; --k)
      if (set[k] <= now) {
        d.shown = (unsigned)k + 1;
        d.shown_at = r->first + (unsigned)on[k];
        const long blank = (long)floor((set[k] - START_US) / r->refresh_us);
        d.blank = r->first + (unsigned)blank;
        d.blank_us = (uint64_t)fmin(now, START_US + blank * r->refresh_us + (k % 40 == 7 ? r->told_late : 0));
      }
    begun[i] = now;
    const unsigned refresh = r->first + (unsigned)floor((now - START_US) / r->refresh_us);
    told[i] = (double)pace_begin(&p, (uint64_t)now, refresh, &d, (unsigned)i, i ? (uint64_t)handed[i - 1] : 0, (int)r->gpu[0]);
    // The GPU draws one after the other, each into a buffer that has left the display.
    double drawn = fmax(now + r->cpu[i], gpu_free);
    if (i >= 3) drawn = fmax(drawn, START_US + on[i - 2] * r->refresh_us);
    gpu_free = drawn += r->gpu[i];
    const double before = i ? START_US + on[i - 1] * r->refresh_us : START_US;
    set[i] = fmax(drawn, before) + 20;
    on[i] = (long)floor((set[i] - START_US) / r->refresh_us) + 1;
    // It is handed over once at most `2` others wait: when the one before those came on.
    handed[i] = now + r->cpu[i];
    const int free_at = i - 2 - r->depth_more;
    now = handed[i];
    if (free_at >= 0) now = fmax(now, START_US + on[free_at] * r->refresh_us);
    now += 30 + jitter(r->wake_us);
  }
  for (int i = 60; i < N; ++i) {
    const double off = (told[i] - begun[i]) / 1000, step = (told[i] - told[i - 1]) / r->refresh_us;
    const int went = (int)lround(step), came = (int)(on[i] - on[i - 1]);
    s.repeats += came - 1;
    s.uneven += went != came;
    if (abs(went - came) > s.uneven_most) s.uneven_most = abs(went - came);
    s.bursts += begun[i] - begun[i - 1] < r->refresh_us * 0.7;
    s.step_most = fmax(s.step_most, fabs(step - went) * r->refresh_us / 1000);
    s.early = fmin(s.early, off);
    s.late = fmax(s.late, off);
    sum += off;
    s.clock_most = fmax(s.clock_most, fabs(begun[i] - begun[i - 1] - came * r->refresh_us) / 1000);
    s.told_most = fmax(s.told_most, fabs(told[i] - told[i - 1] - came * r->refresh_us) / 1000);
    if (told[i] < told[i - 1]) g_failed = 1, printf("  time went back at %d FAILED\n", i);
  }
  s.mean = sum / (N - 60);
  s.latency = (int)(on[N - 1] - (long)floor((begun[N - 1] - START_US) / r->refresh_us));
  printf("  repeated %d, bursts %d, told unlike shown %d (by %d at most), told against the clock %.2f..%.2f ms, mean %.3f, latency %d\n"
         "  a step off from the pictures', ms at most: by the clock %.1f, told %.1f\n",
         s.repeats, s.bursts, s.uneven, s.uneven_most, s.early, s.late, s.mean, s.latency,
         s.clock_most, s.told_most);
  return s;
}

static Run even(double cpu, double gpu) {
  static Run r;
  memset(&r, 0, sizeof r);
  r.refresh_us = PACE_REFRESH_US;
  r.wake_us = 300;
  r.first = 1000;
  srand(2);
  for (int i = 0; i < N; ++i) {
    r.cpu[i] = cpu + jitter(1500);
    r.gpu[i] = gpu + jitter(1500);
  }
  return r;
}

int main(void) {
  static Run r;
  Seen s;

  printf("play, steady\n");
  r = even(3500, 11000);
  s = play(&r);
  check("repeated", s.repeats, 0);
  check("told unlike shown", s.uneven, 0);
  check("a step off a whole refresh, ms", s.step_most, 0.05);
  check("the mean against the clock, ms", fabs(s.mean), 0.4);
  check("latency", s.latency, 3);

  printf("a refresh of 60.0 a second, as an emulator's\n");
  r = even(3500, 11000);
  r.refresh_us = 1000000 / 60.0;
  s = play(&r);
  check("told unlike shown", s.uneven, 0);
  check("the mean against the clock, ms", fabs(s.mean), 0.7);

  for (int which = 0; which < 2; ++which) {
    printf("the CPU held up for 83 ms, the GPU at %d ms\n", which ? 14 : 4);
    r = even(3500, which ? 14000 : 4000);
    r.cpu[500] += 83000;
    s = play(&r);
    check("told unlike shown: the stall itself, and taking it up", s.uneven, 2);
    check("the mean against the clock, ms", fabs(s.mean), 0.6);
    check("ahead of the clock, ms", s.late, 17);
  }

  printf("the display's queue held up for 83 ms\n");
  r = even(3500, 11000);
  r.gpu[500] += 83000;
  s = play(&r);
  // Two frames were begun before anybody could know.
  check("told unlike shown", s.uneven, 3);
  check("the mean against the clock, ms", fabs(s.mean), 0.6);

  printf("one GPU frame of 19 ms, into a buffer that has to leave the display first\n");
  r = even(3500, 11000);
  for (int i = 100; i < N; i += 50) r.gpu[i] = 19000;
  s = play(&r);
  check("repeated", s.repeats, 0);
  check("told unlike shown", s.uneven, 0);

  printf("the GPU anywhere from 12 to 19 ms\n");
  r = even(3500, 11000);
  for (int i = 0; i < N; ++i) r.gpu[i] = 12000 + jitter(7000);
  s = play(&r);
  check("repeated", s.repeats, 0);
  check("told unlike shown", s.uneven, 0);

  printf("CPU frames of 25 ms now and then\n");
  r = even(3500, 9000);
  for (int i = 100; i < N; i += 40) r.cpu[i] = 25000;
  s = play(&r);
  check("repeated", s.repeats, 0);
  check("told unlike shown", s.uneven, 0);
  check("behind the clock, ms", -s.early, 17);

  printf("a GPU too slow for 60\n");
  r = even(2600, 18000);
  s = play(&r);
  check("told unlike shown, of the repeats", (double)s.uneven / s.repeats, 2.01);
  check("the most", s.uneven_most, 1);
  check("the mean against the clock, ms", fabs(s.mean), 0.6);

  printf("the display's thread wakes up 12 ms late now and then\n");
  r = even(3500, 11000);
  r.told_late = 12000;
  s = play(&r);
  check("told unlike shown", s.uneven, 0);
  check("a step off a whole refresh, ms", s.step_most, 1);

  printf("the count of refreshes wraps around\n");
  r = even(3500, 11000);
  r.first = 0xFFFFFF00u;
  s = play(&r);
  check("told unlike shown", s.uneven, 0);
  check("the mean against the clock, ms", fabs(s.mean), 0.4);

  printf("a queue longer by one\n");
  r = even(3500, 11000);
  r.depth_more = 1;
  s = play(&r);
  check("told unlike shown", s.uneven, 0);
  check("the mean against the clock, ms", fabs(s.mean), 0.4);

  printf("a queue shorter by one\n");
  r = even(3500, 11000);
  r.depth_more = -1;
  s = play(&r);
  check("told unlike shown: once, when it is known", s.uneven, 1);

  printf("no word from the display\n");
  Pace p = {0};
  const PaceDisplay none = {0};
  check("the clock's time", fabs((double)pace_begin(&p, 123456, 7, &none, 5, 0, 0) - 123456), 0);
  check("and never back", fabs((double)pace_begin(&p, 123000, 7, &none, 6, 0, 0) - 123456), 0);
  return g_failed;
}
