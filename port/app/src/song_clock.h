#ifndef OTPV_SONG_CLOCK_H
#define OTPV_SONG_CLOCK_H

// SongClock.cs and AudioLockedClock.cs: the chart's clock is the console's own, held to the music by a rate
// near one. The music's position alone comes in steps of a buffer, and the notes with it.
// All times are seconds.

typedef struct {
  double time, rate;          // what it reads, and how fast it runs against the console's clock
  double last_real, last_heard, last_heard_real;
  double filtered, integral, slope, catch_up_left, sample_elapsed;
  double sample_real[64], sample_heard[64];
  int samples, head;
  int locked;                 // set on the music, from the first tick on
  double settle;              // how long the first difference takes to go, at least
} SongClock;

// It reads `time` at `real` and runs from there. Upstream's settle: 2, or half of a lead-in under 4.
void song_clock_start(SongClock* c, double real, double time, double settle);

// Advances to `real`, when the music is heard at `heard` (chart seconds), and returns the time.
double song_clock_tick(SongClock* c, double real, double heard);

#endif  // OTPV_SONG_CLOCK_H
