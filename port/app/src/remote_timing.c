#include "remote_timing.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MARGIN_MS 34       // RemoteDelay.cs:28
#define ENOUGH 5           // :29
#define LEAD_SLACK_SEC 1   // RemoteMode.cs:23

// ---- the delay ----

static int sample_room(RemoteSample* s, int count) {
  if (count <= s->room) return 1;
  int more = s->room ? s->room : REMOTE_ROOM;
  while (more < count) more *= 2;
  double* moved = (double*)realloc(s->ms, sizeof *moved * (size_t)more);
  if (!moved) return 0;
  s->ms = moved;
  s->room = more;
  return 1;
}

static int ascending(const void* a, const void* b) {
  const double x = *(const double*)a, y = *(const double*)b;
  return (x > y) - (x < y);
}

static void sample_sort(RemoteSample* s) {
  if (s->sorted < s->count) qsort(s->ms, (size_t)s->count, sizeof *s->ms, ascending);
  s->sorted = s->count;
}

// The smallest value that at least `share` of them do not exceed; 0 of none.
static double percentile(const double* sorted, int count, double share) {
  if (!count) return 0;
  const int i = (int)ceil(count * share) - 1;
  return sorted[i > 0 ? i : 0];
}

static void choose(RemoteDelay* d) {
  if (d->fixed) return;
  // This song's own once there are enough of them; the last song's fill in until then.
  double few[ENOUGH + REMOTE_CARRIED];
  const double* used = d->batches.ms;
  int count = d->batches.count;
  if (count < ENOUGH) {
    memcpy(few, d->batches.ms, sizeof few[0] * (size_t)count);
    memcpy(few + count, d->earlier, sizeof few[0] * (size_t)d->earlier_count);
    count += d->earlier_count;
    qsort(few, (size_t)count, sizeof few[0], ascending);
    used = few;
  }
  const double needed = count >= ENOUGH ? percentile(used, count, 0.95) + MARGIN_MS : d->least_ms;
  d->chosen_ms = fmax(REMOTE_DELAY_LEAST, fmin(REMOTE_DELAY_MOST, needed));
}

int remote_delay_make(RemoteDelay* d, const double* earlier, int count) {
  memset(d, 0, sizeof *d);
  d->least_ms = d->chosen_ms = REMOTE_DELAY_LEAST;
  if (!sample_room(&d->batches, 1) || !sample_room(&d->strikes, 1)) {
    remote_delay_free(d);
    return 0;
  }
  d->earlier_count = count < REMOTE_CARRIED ? count : REMOTE_CARRIED;
  if (d->earlier_count) memcpy(d->earlier, earlier, sizeof *earlier * (size_t)d->earlier_count);
  choose(d);
  return 1;
}

void remote_delay_free(RemoteDelay* d) {
  free(d->batches.ms);
  free(d->strikes.ms);
  memset(d, 0, sizeof *d);
}

void remote_delay_fix(RemoteDelay* d) { d->fixed = 1; }

void remote_delay_start_trip(RemoteDelay* d, double start_trip_ms, double own_round_trip_ms) {
  d->least_ms = fmax(REMOTE_DELAY_LEAST, (start_trip_ms + own_round_trip_ms) / 2 + MARGIN_MS);
  choose(d);
}

void remote_delay_batch(RemoteDelay* d, double behind_ms) {
  d->recent[d->recent_count++ % REMOTE_CARRIED] = behind_ms;
  RemoteSample* s = &d->batches;
  if (!sample_room(s, s->count + 1)) return;
  int i = s->count++;
  if (!d->fixed) {  // kept in order while something is chosen by it
    for (; i > 0 && s->ms[i - 1] > behind_ms; --i) s->ms[i] = s->ms[i - 1];
    s->sorted = s->count;
  }
  s->ms[i] = behind_ms;
  choose(d);
}

void remote_delay_strike(RemoteDelay* d, double behind_ms) {
  if (sample_room(&d->strikes, d->strikes.count + 1)) d->strikes.ms[d->strikes.count++] = behind_ms;
}

int remote_delay_measured(const RemoteDelay* d, double out[REMOTE_CARRIED]) {
  if (!d->recent_count) {
    memcpy(out, d->earlier, sizeof *out * (size_t)d->earlier_count);
    return d->earlier_count;
  }
  const int count = d->recent_count < REMOTE_CARRIED ? d->recent_count : REMOTE_CARRIED;
  for (int i = 0; i < count; ++i) out[i] = d->recent[(d->recent_count - count + i) % REMOTE_CARRIED];
  return count;
}

double remote_delay_late_rate(const RemoteDelay* d) {
  int late = 0;
  for (int i = 0; i < d->strikes.count; ++i) late += d->strikes.ms[i] > d->chosen_ms;
  return d->strikes.count ? late / (double)d->strikes.count : 0;
}

double remote_delay_feedback_ms(RemoteDelay* d, double share) {
  sample_sort(&d->strikes);
  return d->strikes.count ? fmax(d->chosen_ms, percentile(d->strikes.ms, d->strikes.count, share)) : 0;
}

void remote_delay_told(RemoteDelay* d, char* out, int size) {
  sample_sort(&d->batches);
  snprintf(out, (size_t)size,
           "delay %.0f ms, %d strikes, %.1f%% late, strike to feedback median %.0f ms, p95 %.0f ms, batches behind median %.0f ms, p95 %.0f ms",
           d->chosen_ms, d->strikes.count, remote_delay_late_rate(d) * 100, remote_delay_feedback_ms(d, 0.5), remote_delay_feedback_ms(d, 0.95),
           percentile(d->batches.ms, d->batches.count, 0.5), percentile(d->batches.ms, d->batches.count, 0.95));
}

// ---- the round ----

int remote_timing_make(RemoteTiming* t, const double* earlier, int count) {
  memset(t, 0, sizeof *t);
  t->started_at = t->zero_at = NAN;
  t->line_since_ms = -INFINITY;
  if (remote_own_make(&t->own) && remote_inputs_make(&t->partner) && remote_delay_make(&t->delay, earlier, count)) return 1;
  remote_timing_free(t);
  return 0;
}

void remote_timing_free(RemoteTiming* t) {
  remote_own_free(&t->own);
  remote_inputs_free(&t->partner);
  remote_delay_free(&t->delay);
}

int remote_lead_ms(double lead_sec) { return (int)ceil(fmax(0, lead_sec) * 1000); }

int remote_timing_start(RemoteTiming* t, const RemoteClock* clock, double start_server_ms, double at) {
  if (!isnan(t->zero_at)) return 0;
  t->started_at = at;
  t->zero_at = remote_clock_to_local(clock, start_server_ms);
  return 1;
}

int remote_zero_in_time(double zero_at, double now, double lead_sec) { return zero_at - now >= lead_sec - LEAD_SLACK_SEC; }
int remote_timing_in_time(const RemoteTiming* t, double now, double lead_sec) { return remote_zero_in_time(t->zero_at, now, lead_sec); }

void remote_timing_agreed(RemoteTiming* t, const RemoteClock* clock, double at) {
  remote_delay_start_trip(&t->delay, (at - t->started_at) * 1000, remote_clock_round_trip_ms(clock));
}

double remote_zero_song_ms(double zero_at, double now, double offset_ms) {
  const double song_ms = (now - zero_at) * 1000;
  return song_ms + offset_ms;
}
double remote_timing_song_ms(const RemoteTiming* t, double now, double offset_ms) { return remote_zero_song_ms(t->zero_at, now, offset_ms); }

void remote_timing_partner_up(RemoteTiming* t, int up, double at) {
  if (!up) t->line_since_ms = INFINITY;
  else if (t->line_since_ms == INFINITY) t->line_since_ms = remote_own_at(&t->own, at);
}

void remote_timing_line_lost(RemoteTiming* t) { t->line_since_ms = INFINITY; }

int remote_timing_batch(RemoteTiming* t, uint32_t batch, const double* times_ms, const uint8_t* types, int count,
                        double progress_ms, double at) {
  const int news = batch > t->partner.last_batch;
  const int added = remote_inputs_add(&t->partner, batch, times_ms, types, count, progress_ms);
  if (added == REMOTE_NOT_A_BATCH || added == REMOTE_NO_MEMORY || !news || t->own.progress_ms == -INFINITY) return added;
  const double own = remote_own_at(&t->own, at);
  if (at >= t->zero_at) remote_delay_fix(&t->delay);
  // What was played while a line was lost was held back by that, and does not measure it.
  if (progress_ms >= t->line_since_ms) remote_delay_batch(&t->delay, own - progress_ms);
  for (int i = 0; i < count; ++i) remote_delay_strike(&t->delay, own - times_ms[i]);
  return added;
}

double remote_timing_delay_sec(RemoteTiming* t, double now) {
  if (now >= t->zero_at) remote_delay_fix(&t->delay);
  return t->delay.chosen_ms / 1000;
}

void remote_timing_follow(RemoteTiming* t, RemotePlayout* playout, double now) {
  remote_playout_follow(playout, remote_timing_delay_sec(t, now), now - t->zero_at);
}
