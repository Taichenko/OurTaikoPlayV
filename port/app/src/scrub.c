#include "scrub.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "branch.h"

#define LANE_PX 1440.0  // NoteScroll: a measure at #SCROLL 1

LaneHold scrub_hold(int mode, int route, double scroll, double bpm, double speed, double still_ms) {
  const double px = mode == 0 ? scroll * speed * bpm / 240000.0 * LANE_PX : (mode == 1 ? 1.0 : scroll * speed) / 16.0 * LANE_PX;
  return (LaneHold){mode, route, px, still_ms};
}

typedef struct ScrubKnot Knot;
static int by_ms(const void* a, const void* b) {
  const double d = ((const Knot*)a)->ms - ((const Knot*)b)->ms;
  return (d > 0) - (d < 0);
}

static void add(ScrubMap* m, double ms) {
  if (ms > m->knots[0].ms && ms < m->knots[1].ms) m->knots[m->count++].ms = ms;
}

// How long a #JPOSSCROLL takes, which the next one cuts short (chart_judge_shift in game.c).
static double judge_move_ends(const OtpvLoadedChart* c, int i) {
  const OtpvJudgeMove* const j = &c->judge_moves[i];
  double lasts = j->duration_ms;
  if (i + 1 < c->judge_move_count) lasts = fmin(lasts, fmax(0.0, c->judge_moves[i + 1].time_ms - j->time_ms));
  return j->time_ms + lasts;
}

int scrub_begin(ScrubMap* m, const OtpvLoadedChart* c, const LaneHold* hold, double speed, double low, double high, double ms, double x) {
  scrub_free(m);
  m->way = 1;
  m->x = x;
  m->px = ms;  // what scrub_at gives without knots
  m->knots = (Knot*)calloc((size_t)(4 + c->clock_count + 2 * c->judge_move_count), sizeof *m->knots);
  if (!m->knots) return 0;
  m->knots[0].ms = low;
  m->knots[1].ms = fmax(low, high);
  m->count = 2;
  add(m, ms);
  add(m, hold->still_ms);
  for (int i = 0; i < c->clock_count && hold->mode; ++i)
    if (c->clocks[i].branch < 0 || c->clocks[i].route == hold->route) add(m, branch_whole_ms(c, c->clocks[i].time_ms));
  for (int i = 0; i < c->judge_move_count; ++i) {
    add(m, c->judge_moves[i].time_ms);
    add(m, judge_move_ends(c, i));
  }
  qsort(m->knots, (size_t)m->count, sizeof *m->knots, by_ms);

  // Which way the thing goes across the screen where it was taken hold of holds for the whole drag; where it stands, goes
  // the other way or hardly moves, time still passes under the finger, at the chart's common pace.
  const double common = fmax(SCRUB_SLOWEST, fmin(SCRUB_FASTEST, c->bpm * speed / 240000.0 * LANE_PX));
  double held = 0.0, off = 1e30;
  for (int turn = 0; turn < 2; ++turn) {
    int clock = -1, next = 0, move = 0;
    for (int i = 0; i + 1 < m->count; ++i) {
      const double from = m->knots[i].ms, to = m->knots[i + 1].ms, middle = from + (to - from) * 0.5;
      double pace = middle < hold->still_ms ? 0.0 : hold->px;
      if (hold->mode) {
        for (; next < c->clock_count; ++next) {
          if (c->clocks[next].branch >= 0 && c->clocks[next].route != hold->route) continue;
          if (clock >= 0 && branch_whole_ms(c, c->clocks[next].time_ms) > middle) break;
          clock = next;
        }
        pace *= clock >= 0 ? c->clocks[clock].bpm / 15000.0 : 0.0;
      }
      while (move < c->judge_move_count && judge_move_ends(c, move) <= middle) ++move;
      if (move < c->judge_move_count && c->judge_moves[move].time_ms < middle)
        pace -= c->judge_moves[move].move_x * 1.5 / (judge_move_ends(c, move) - c->judge_moves[move].time_ms);
      if (!turn) {
        const double apart = ms < from ? from - ms : ms > to ? ms - to : 0.0;
        if (fabs(pace) > 1e-9 && apart < off) {
          held = pace;
          off = apart;
        }
        continue;
      }
      pace *= m->way;
      pace = pace <= 1e-6 ? common : fmax(SCRUB_SLOWEST, fmin(SCRUB_FASTEST, pace));
      m->knots[i + 1].px = m->knots[i].px + pace * (to - from);
    }
    if (!turn) m->way = held < 0.0 ? -1 : 1;
  }
  int i = 0;
  while (i + 1 < m->count && m->knots[i].ms < ms) ++i;
  m->px = m->knots[i].px;
  return 1;
}

double scrub_at(const ScrubMap* m, double x) {
  if (!m->knots) return m->px;
  const double px = m->px - m->way * (x - m->x);
  int low = 0, high = m->count - 1;
  if (px <= m->knots[low].px) return m->knots[low].ms;
  if (px >= m->knots[high].px) return m->knots[high].ms;
  while (high - low > 1) {
    const int middle = (low + high) / 2;
    if (m->knots[middle].px <= px) low = middle;
    else high = middle;
  }
  const Knot *const a = &m->knots[low], *const b = &m->knots[high];
  return px == a->px ? a->ms : a->ms + (px - a->px) / (b->px - a->px) * (b->ms - a->ms);
}

void scrub_free(ScrubMap* m) {
  free(m->knots);
  m->knots = NULL;
  m->count = 0;
}

int scrub_drags(int playing, int dx, int dy, double ms) {
  if (!playing) return abs(dx) >= SCRUB_PAUSED_PX && abs(dx) >= abs(dy);
  return ms <= SCRUB_PLAYING_MS && abs(dx) >= SCRUB_PLAYING_PX && 2 * abs(dx) >= 3 * abs(dy);
}

void scrub_time(char* out, size_t size, double ms) {
  const long long whole = llround(ms), at = whole < 0 ? -whole : whole;
  snprintf(out, size, "%s%d:%02d.%03d", whole < 0 ? "-" : "", (int)(at / 60000), (int)(at / 1000 % 60), (int)(at % 1000));
}
