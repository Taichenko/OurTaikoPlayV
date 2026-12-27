// The start of a remote play's music on this console (audio_pace.h): a sound port that takes buffers by a clock of its
// own, a thread that learns of it late, and the first of the music, which is to be heard at the agreed moment.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/audio_pace.h"

enum { SAMPLES = 256, RATE = 48000 };
static int s_failed;
static void check(const char* what, double got, double most) {
  const int ok = fabs(got) <= most;
  printf("%s %s: %.1f us (at most %.0f)\n", ok ? "ok  " : "FAIL", what, got, most);
  s_failed |= !ok;
}

// How late the first of the music is heard. `late_us`: how much later than it is so the thread learns of a buffer, at
// most, one in `one_in` not at all late; `drift`: of the port's clock, in millionths; `gap`: the buffer that came too late.
static double start(unsigned seed, int late_us, int one_in, double drift, int gap, double lead_us) {
  AudioPace pace;
  memset(&pace, 0, sizeof pace);
  srand(seed);
  const double period = 1e6 * SAMPLES / RATE * (1 + drift / 1e6), from = 1e9 + rand() % 5000;
  const double zero = from + 200 * 1e6 * SAMPLES / RATE + lead_us + rand() % 100000 / 10.0;
  double heard = from;  // when the buffer being given out begins to be heard
  uint64_t given = 0, silence = 0;
  for (int i = 0;; ++i, heard += period) {
    if (i == gap) heard += 40000;
    if (i >= 200) {  // the play has said when; until the music each buffer corrects it
      if (i == 200) given = 0;
      silence = given + audio_silence_until(zero, audio_pace_next_us(&pace, SAMPLES, RATE, (uint64_t)heard), RATE);
      if (silence < given + SAMPLES) return heard + (double)(silence - given) * period / SAMPLES - zero;
      given += SAMPLES;
    }
    audio_pace_taken(&pace, (uint64_t)(heard + (rand() % one_in ? rand() % (late_us + 1) : 0)));
  }
}

int main(void) {
  AudioPace none;
  memset(&none, 0, sizeof none);
  check("before any buffer the next is now", audio_pace_next_us(&none, SAMPLES, RATE, 1234) - 1234, 0);
  check("no silence once the moment has passed", (double)audio_silence_until(1000, 2000, RATE), 0);
  check("a second of it", (double)audio_silence_until(1e6, 0, RATE) - RATE, 0);
  double steady = 0, late = 0, slow = 0, fast = 0, gap = 0;
  for (unsigned seed = 1; seed <= 200; ++seed) {
    steady = fmax(steady, fabs(start(seed, 0, 1, 0, -1, 3e6)));
    late = fmax(late, fabs(start(seed, 3000, 4, 0, -1, 3e6)));
    slow = fmax(slow, fabs(start(seed, 3000, 4, 100, -1, 6e6)));
    fast = fmax(fast, fabs(start(seed, 3000, 4, -100, -1, 6e6)));
    gap = fmax(gap, fabs(start(seed, 3000, 4, 0, 300, 3e6)));
  }
  check("told at once", steady, 13);  // half a sample, and the microseconds' own steps
  check("told up to 3 ms late", late, 150);
  check("with a port 100 ppm slow", slow, 150);
  check("with a port 100 ppm fast", fast, 150);
  check("after a buffer that came 40 ms too late", gap, 150);
  return s_failed;
}
