#include "branch.h"

#include <math.h>
#include <string.h>

void branch_reset(OtpvBranchPlay* p, OtpvLoadedChart* c) {
  memset(p, 0, sizeof *p);
  for (int i = 0; i < c->branch_count; ++i) c->branches[i].selected = -1;
}

static void tally_judge(OtpvTally* t, int judgment) {
  if (judgment == 1) ++t->good;
  else if (judgment == 2) ++t->ok;
  else ++t->bad;
}

void branch_count_judge(OtpvBranchPlay* p, const OtpvNote* n, int judgment, int points) {
  tally_judge(&p->all, judgment);
  if (n->kind == OTPV_NOTE_BIG_DON || n->kind == OTPV_NOTE_BIG_KA) tally_judge(&p->big, judgment);
  p->score += points;
}

void branch_count_long(OtpvBranchPlay* p, const OtpvNote* n, int points) {
  // r counts every hit on a long note, rb only those on balloons and kusudamas.
  const int balloon = n->kind == OTPV_NOTE_BALLOON || n->kind == OTPV_NOTE_KUSUDAMA;
  ++p->all.rolls;
  p->all.balloons += balloon;
  if (n->kind == OTPV_NOTE_BIG_ROLL || n->kind == OTPV_NOTE_KUSUDAMA) {
    ++p->big.rolls;
    p->big.balloons += balloon;
  }
  p->score += points;
}

static double percent(double points, int notes) {
  if (notes == 0) return 0.0;
  const int v = (int)(points / notes * 100.0);
  return v < 0 ? 0.0 : v > 100 ? 100.0 : (double)v;
}

static double condition_value(const OtpvBranchPlay* p, const OtpvBranch* b) {
  const OtpvTally* t = b->big_only ? &p->big : &p->all;
  const int notes = t->good + t->ok + t->bad;
  switch (b->condition) {
    case OTPV_COND_ACCURACY: return percent(t->good + t->ok * 0.5, notes);
    case OTPV_COND_PERCENT_PERFECT: return percent(t->good, notes);
    case OTPV_COND_JUDGE_PERFECT: return t->good;
    case OTPV_COND_JUDGE_GOOD: return t->ok;
    case OTPV_COND_JUDGE_BAD: return t->bad;
    case OTPV_COND_DRUMROLL: return t->rolls;
    case OTPV_COND_BALLOON_HITS: return t->balloons;
    case OTPV_COND_SCORE: return p->score;
    default: return 0.0;
  }
}

// PlaySession.SelectBranch. A branch without #E or #M is refused upstream outside practice; here
// it is played as practice plays it, on the route drawn in the missing one's place.
static void select_branch(OtpvBranchPlay* p, OtpvBranch* b) {
  if (p->forced) {
    p->current = b->selected;
    return;
  }
  const double v = condition_value(p, b);
  int chosen;
  if (p->level_held || b->condition == OTPV_COND_NONE) chosen = p->current;
  else if (b->less) chosen = v < b->master ? 2 : v < b->expert ? 1 : 0;
  else chosen = v >= b->master ? 2 : v >= b->expert ? 1 : 0;
  chosen = b->routes[chosen];
  if (b->hold[chosen]) p->level_held = 1;
  b->selected = chosen;
  p->current = chosen;
  p->last_value = v;
}

void branch_apply_event(OtpvBranchPlay* p, OtpvLoadedChart* c) {
  if (p->next_event >= c->event_count) return;
  const OtpvChartEvent* e = &c->events[p->next_event++];
  if (e->kind == OTPV_EVENT_LEVEL_HOLD) p->level_held = 1;
  else if (e->kind == OTPV_EVENT_BRANCH) select_branch(p, &c->branches[e->branch]);
  else {  // #SECTION, on any route: the score stays
    memset(&p->all, 0, sizeof p->all);
    memset(&p->big, 0, sizeof p->big);
  }
}

void branch_force(OtpvBranchPlay* p, OtpvLoadedChart* c, int route, double ms) {
  branch_reset(p, c);
  p->forced = 1;
  for (int i = 0; i < c->branch_count; ++i) c->branches[i].selected = c->branches[i].routes[route];
  while (p->next_event < c->event_count && c->events[p->next_event].time_ms <= ms) branch_apply_event(p, c);
}

int branch_active(const OtpvLoadedChart* c, int branch, int route) {
  return branch < 0 || c->branches[branch].selected == route;
}

int branch_shown(const OtpvLoadedChart* c, const OtpvBranchPlay* p, int branch, int route) {
  if (branch < 0) return 1;
  const OtpvBranch* b = &c->branches[branch];
  return route == (b->selected >= 0 ? b->selected : b->routes[p->current]);
}

int branch_on_route(const OtpvLoadedChart* c, int branch, int note_route, int route) {
  return branch < 0 || note_route == c->branches[branch].routes[route];
}

int branch_gauge_route(const OtpvBranchPlay* p, const OtpvNote* n) {
  return n->branch >= 0 ? n->route : p->current;
}

int branch_display_at(const OtpvLoadedChart* c, double ms) {
  for (int i = c->branch_count - 1; i >= 0; --i) {
    const OtpvBranch* b = &c->branches[i];
    if (ms < b->time_ms || ms >= b->end_ms) continue;
    return b->selected >= 0 ? b->selected : b->routes[OTPV_ROUTE_NORMAL];
  }
  return OTPV_ROUTE_NORMAL;
}

int branch_gogo_at(const OtpvLoadedChart* c, double ms, double* start_ms) {
  int on = 0;
  double start = -1e12;
  for (int i = 0; i < c->gogo_count && c->gogos[i].time_ms <= ms; ++i) {
    if (!branch_active(c, c->gogos[i].branch, c->gogos[i].route)) continue;
    on = c->gogos[i].on;
    if (on) start = c->gogos[i].time_ms;
  }
  if (start_ms) *start_ms = start;
  return on;
}

double branch_gogo_changes_in(const OtpvLoadedChart* c, double ms) {
  const int on = branch_gogo_at(c, ms, NULL);
  for (int i = 0; i < c->gogo_count; ++i)
    if (c->gogos[i].time_ms > ms && c->gogos[i].on != on && branch_active(c, c->gogos[i].branch, c->gogos[i].route))
      return c->gogos[i].time_ms - ms;
  return -1.0;
}

static const OtpvTempo* tempo_at(const OtpvLoadedChart* c, double ms) {
  int lo = 0, hi = c->tempo_count;
  while (lo < hi) {
    const int mid = (lo + hi) / 2;
    if (c->tempos[mid].time_ms <= ms) lo = mid + 1;
    else hi = mid;
  }
  for (int i = lo - 1; i >= 0; --i)
    if (branch_active(c, c->tempos[i].branch, c->tempos[i].route)) return &c->tempos[i];
  return NULL;
}

double branch_bpm_at(const OtpvLoadedChart* c, double ms) {
  const OtpvTempo* t = tempo_at(c, ms);
  return t ? t->bpm : c->bpm;
}

double branch_beat_at(const OtpvLoadedChart* c, double ms) {
  const OtpvTempo* t = tempo_at(c, ms);
  if (t) return t->beat + fmax(0.0, ms - t->resume_ms) * t->bpm / 60000.0;
  return ms * c->bpm / 60000.0;
}

static double alpha_value(const OtpvLaneAlpha* a, double from, double ms) {
  if (!a) return from;
  if (ms >= a->end_ms) return a->alpha;
  return from + (a->alpha - from) * (ms - a->start_ms) / (a->end_ms - a->start_ms);
}

double branch_lane_alpha_at(const OtpvLoadedChart* c, double ms) {
  // The command that started last is in charge; it fades from what the earlier ones gave then.
  const OtpvLaneAlpha* current = NULL;
  double from = 1.0;
  for (int i = 0; i < c->lane_alpha_count && c->lane_alphas[i].start_ms <= ms; ++i) {
    const OtpvLaneAlpha* a = &c->lane_alphas[i];
    if (!branch_active(c, a->branch, a->route)) continue;
    from = alpha_value(current, from, a->start_ms);
    current = a;
  }
  return alpha_value(current, from, ms);
}

double branch_whole_ms(const OtpvLoadedChart* c, double ms) {
  return trunc(round((ms - c->offset_ms) * 1e6) / 1e6) + c->offset_ms;
}

double branch_clock16_at(const OtpvLoadedChart* c, int route, double ms) {
  if (c->clock_count <= 0) return 0.0;
  const double now = branch_whole_ms(c, ms);
  const OtpvClockPoint* at = NULL;
  for (int i = 0; i < c->clock_count; ++i) {
    const OtpvClockPoint* p = &c->clocks[i];
    if (p->branch >= 0 && p->route != route) continue;
    if (at && branch_whole_ms(c, p->time_ms) > now) break;
    at = p;  // before the first point the clock runs back from it
  }
  return at->clock16 + (now - at->raw_ms) * at->bpm / 15000.0;
}
