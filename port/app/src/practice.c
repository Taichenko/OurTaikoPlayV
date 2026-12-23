#include "practice.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SLACK_MS 1e-4  // 1e-7 s

void practice_free(PracticeProgress* p) {
  free(p->bars);
  p->bars = NULL;
  p->count = 0;
}

static int by_time(const void* a, const void* b) {
  const double d = *(const double*)a - *(const double*)b;
  return (d > 0) - (d < 0);
}

void practice_set_bars(PracticeProgress* p, const double* times, int n) {
  practice_free(p);
  p->bars = (double*)malloc(sizeof(double) * (size_t)(n > 0 ? n : 1));
  if (!p->bars) return;
  if (n > 0) memcpy(p->bars, times, sizeof(double) * (size_t)n);
  qsort(p->bars, (size_t)(n > 0 ? n : 0), sizeof(double), by_time);
  for (int i = 0; i < n; ++i)
    if (!p->count || p->bars[i] != p->bars[p->count - 1]) p->bars[p->count++] = p->bars[i];
  if (!p->count) p->bars[p->count++] = 0.0;
}

int practice_measure_of(const PracticeProgress* p, double position) {
  int at = 0;
  for (int i = 1; i < p->count && p->bars[i] <= position + SLACK_MS; ++i) at = i;
  return at;
}

double practice_first(const PracticeProgress* p) { return p->count ? p->bars[0] : 0.0; }

double practice_fraction(const PracticeProgress* p, double position, double end) {
  const double first = practice_first(p);
  return end <= first ? 0.0 : fmax(0.0, fmin(1.0, (position - first) / (end - first)));
}

void practice_pause_at(PracticeProgress* p, double position, double now) {
  p->position = p->target = p->from = p->to = position;
  p->began = now;
  p->scrolling = 0;
  p->measure = practice_measure_of(p, position);
}

void practice_update(PracticeProgress* p, double now) {
  const double t = fmax(0.0, fmin(1.0, (now - p->began) / PRACTICE_SCROLL_MS));
  p->position = t < 1.0 ? p->from + (p->to - p->from) * t : p->to;
  p->scrolling = t < 1.0;
}

static void scroll_to(PracticeProgress* p, double position, double now) {
  p->from = p->position;
  p->to = position;
  p->began = now;
  p->scrolling = 1;
}

void practice_move(PracticeProgress* p, int direction, double now) {
  practice_update(p, now);
  int next = -1;
  if (direction > 0) {
    for (int i = p->count - 1; i >= 0 && p->bars[i] > p->target + SLACK_MS; --i) next = i;
  } else {
    for (int i = 0; i < p->count && p->bars[i] < p->target - SLACK_MS; ++i) next = i;
  }
  if (next < 0) return;
  p->target = p->bars[next];
  p->measure = next;
  scroll_to(p, p->target, now);
}

void practice_rewind(PracticeProgress* p, double position, double now) {
  practice_update(p, now);
  scroll_to(p, position, now);
}

void practice_change_speed(PracticeProgress* p, int tenths) {
  p->speed += tenths;
  if (p->speed < 1) p->speed = 1;
  if (p->speed > 30) p->speed = 30;
}
