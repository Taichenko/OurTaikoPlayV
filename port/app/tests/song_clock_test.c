// The song's clock over a music position that comes in steps of a buffer.
//   cc -I../src song_clock_test.c ../src/song_clock.c -lm -o song_clock_test && ./song_clock_test
#include "song_clock.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int g_failed;
static void check(const char* what, double got, double most) {
  const int ok = got <= most;
  printf("%-52s %.6f (at most %.6f) %s\n", what, got, most, ok ? "ok" : "FAILED");
  if (!ok) g_failed = 1;
}

// Plays `seconds` at 60 frames each, with an output `skew` faster than the console's clock and heard
// `late` seconds behind; the position is known to a buffer. Gives the most a frame's step was off, and how
// far the clock was from the music at the end.
static void play(double seconds, double skew, double late, double settle, double* step, double* end) {
  SongClock c;
  srand(1);
  double real = 100, was = -2;
  song_clock_start(&c, real, was, settle);
  *step = 0;
  double heard = 0;
  for (int i = 0; i < (int)(seconds * 60); ++i) {
    const double dt = 1 / 60.0 + ((double)rand() / RAND_MAX - 0.5) * 0.002;
    real += dt;
    heard = -2 + (real - 100) * (1 + skew) - late;
    const double at = song_clock_tick(&c, real, floor(heard / (512 / 48000.0)) * (512 / 48000.0));
    *step = fmax(*step, fabs(at - was - dt));
    was = at;
  }
  *end = fabs(was - (heard - 256 / 48000.0));
}

int main(void) {
  double step, end;
  play(120, 0, 0, 1, &step, &end);
  check("a frame's step, the same clock", step, 0.001);
  check("the end", end, 0.002);
  play(120, 0.0005, 0, 1, &step, &end);
  check("a frame's step, an output 0.05% fast", step, 0.001);
  check("the end", end, 0.003);
  play(120, 0, 0.02, 1, &step, &end);
  check("a frame's step, heard 20 ms late", step, 0.001);
  check("the end", end, 0.003);

  // A jump of more than a second is taken as a new place, without a step of the clock.
  SongClock c;
  song_clock_start(&c, 0, 0, 0);
  for (int i = 1; i < 60; ++i) song_clock_tick(&c, i / 60.0, i / 60.0);
  const double before = c.time;
  check("over a jump of the music", fabs(song_clock_tick(&c, 1, 9) - before - 1 / 60.0), 0.001);
  // The console's clock never takes it back.
  check("time given back", fmax(0, c.time - song_clock_tick(&c, 0.5, 9)), 0);
  return g_failed;
}
