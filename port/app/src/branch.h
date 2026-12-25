#ifndef OTPV_BRANCH_H
#define OTPV_BRANCH_H

// The routes of a branching chart as it is played (OurTaikoPlay Core/PlaySession.cs and
// Core/BranchConditions.cs) and what a chart says at a time on them: GOGO, tempo, beat, the
// BM/HB scroll clock and #LANE_ALPHA. Times are the chart's milliseconds from #START.

#include "songlib.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { OTPV_ROUTE_NORMAL = 0, OTPV_ROUTE_EXPERT = 1, OTPV_ROUTE_MASTER = 2 };

// BranchCounter.Tally.
typedef struct { int good, ok, bad, rolls, balloons; } OtpvTally;

typedef struct {
  OtpvTally all, big;   // since the last #SECTION; big: big notes, big drumrolls, kusudamas
  int score;            // never reset
  int current;          // PlaySession.CurrentBranch
  int level_held;       // a #LEVELHOLD took effect
  int forced;           // practice: the routes are chosen, nothing is counted for them
  int next_event;       // into OtpvLoadedChart.events
  double last_value;    // what the last decision measured
} OtpvBranchPlay;

// A fresh play: no branch decided, Normal played.
void branch_reset(OtpvBranchPlay* p, OtpvLoadedChart* c);

// Practice: every branch takes `route`, or what stands in its place, and the play begins at `ms`
// (PlaySession.PracticeAt).
void branch_force(OtpvBranchPlay* p, OtpvLoadedChart* c, int route, double ms);

// Applies events[next_event]: a #LEVELHOLD, a branch's decision or a #SECTION. The notes due by
// its time are judged first (PlaySession.Advance).
void branch_apply_event(OtpvBranchPlay* p, OtpvLoadedChart* c);

// What a condition counts: a judged note (1 good, 2 ok, 3 bad) and a hit on a long note.
void branch_count_judge(OtpvBranchPlay* p, const OtpvNote* n, int judgment, int points);
void branch_count_long(OtpvBranchPlay* p, const OtpvNote* n, int points);

// PlaySession.IsActive: outside any branch, or on the route its branch was decided for.
int branch_active(const OtpvLoadedChart* c, int branch, int route);
// PlaySession.IsShown: before the decision, the route played so far.
int branch_shown(const OtpvLoadedChart* c, const OtpvBranchPlay* p, int branch, int route);
// ShinuchiScoring: whether a note is on the whole route `route`.
int branch_on_route(const OtpvLoadedChart* c, int branch, int note_route, int route);
// PlaySession.GaugeRoute.
int branch_gauge_route(const OtpvBranchPlay* p, const OtpvNote* n);
// PlaySession.DisplayBranchAt: the lane label's route; common measures show Normal.
int branch_display_at(const OtpvLoadedChart* c, double ms);

// PlaySession.GogoStateAt: whether GOGO is on, and in `start_ms` (may be NULL) when it last started, also once
// it is over; far in the past when it never has.
int branch_gogo_at(const OtpvLoadedChart* c, double ms, double* start_ms);
// How long after `ms` that changes, on the routes played; under 0 if it does not any more.
double branch_gogo_changes_in(const OtpvLoadedChart* c, double ms);
double branch_bpm_at(const OtpvLoadedChart* c, double ms);
double branch_beat_at(const OtpvLoadedChart* c, double ms);
// LaneAlpha.At on the routes played: 0..1.
double branch_lane_alpha_at(const OtpvLoadedChart* c, double ms);
// ScrollClockTimeline.At16: a route's beat clock in sixteenths, at the time's whole millisecond.
double branch_clock16_at(const OtpvLoadedChart* c, int route, double ms);
// TjaTime.Ms: the whole millisecond of the song time `ms` stands at, back on the chart's clock.
double branch_whole_ms(const OtpvLoadedChart* c, double ms);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_BRANCH_H
