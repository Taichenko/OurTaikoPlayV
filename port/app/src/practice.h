// PracticeProgress.cs: practice's cursor over the chart's measures, the lane's scroll to it and the speed.
// Positions are chart milliseconds, `now` is any clock that runs evenly, in milliseconds.
#ifndef OTPV_PRACTICE_H
#define OTPV_PRACTICE_H

#ifdef __cplusplus
extern "C" {
#endif

#define PRACTICE_SCROLL_MS 200.0
#define PRACTICE_LEAD_MS 2000.0  // of real time, before the measure

typedef struct {
  double* bars;     // where the measures start, in order
  int count;
  double from, to, began;
  double position;  // what the lane shows
  double target;    // the cursor
  int measure;      // the cursor's, from 0
  int scrolling;
  int speed;        // tenths, 1 to 30
} PracticeProgress;

void practice_free(PracticeProgress* p);
// The times of the bar lines, in any order and with repeats.
void practice_set_bars(PracticeProgress* p, const double* times, int n);
void practice_pause_at(PracticeProgress* p, double position, double now);
// The next measure or the one before; at either end the cursor stays.
void practice_move(PracticeProgress* p, int direction, double now);
// Scrolls the lane back to where playback starts; the cursor stays.
void practice_rewind(PracticeProgress* p, double position, double now);
void practice_update(PracticeProgress* p, double now);
void practice_change_speed(PracticeProgress* p, int tenths);
int practice_measure_of(const PracticeProgress* p, double position);
double practice_first(const PracticeProgress* p);
// How far through the song a position is: 0 at the first measure, 1 at `end`.
double practice_fraction(const PracticeProgress* p, double position, double end);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_PRACTICE_H
