#include "song_clock.h"

#include <math.h>
#include <string.h>

// AudioLockedClock.cs
#define MAX_RATE_DEVIATION 0.005
#define SLOPE_LIMIT 0.002
#define ACQUIRE_TRIM 0.002
#define LOCKED_TRIM 0.0002
#define LOCK_THRESHOLD 0.003
#define ERROR_FILTER_SEC 0.2
#define SAMPLE_SEC 0.1
#define WINDOW_SEC 4.0
#define MAX_SAMPLES 64
#define MIN_SAMPLES 8
#define MIN_WINDOW_SEC 2.0
#define RATE_SLEW 0.003
#define MAX_CATCH_UP_RATE 0.05
#define MAX_CATCH_UP 0.25
#define MIN_CATCH_UP 0.0002
#define JUMP_SEC 1.0

static double clamp(double v, double low, double high) { return fmax(low, fmin(high, v)); }

static double towards(double v, double target, double step) {
  if (step <= 0) return v;
  return fabs(target - v) <= step ? target : v + copysign(step, target - v);
}

static void start_catch_up(SongClock* c, double difference, double at_least) {
  const double size = fabs(difference);
  c->catch_up_left = 0;
  c->rate = 1;
  if (at_least <= 0 || size <= MIN_CATCH_UP || size >= MAX_CATCH_UP) return;
  c->catch_up_left = fmax(at_least, size / MAX_CATCH_UP_RATE);
  c->rate = 1 + difference / c->catch_up_left;
}

static void lock(SongClock* c, double real, double heard, double catch_up) {
  c->last_real = c->last_heard_real = real;
  c->last_heard = heard;
  c->filtered = heard - c->time;
  c->integral = c->sample_elapsed = 0;
  c->slope = 1;
  c->samples = c->head = 0;
  c->locked = 1;
  start_catch_up(c, c->filtered, catch_up);
}

// Least squares over the window's samples; one until it holds enough of them.
static double slope_at(const SongClock* c, double real) {
  if (c->samples < MIN_SAMPLES) return 1;
  double oldest = 1e300, newest = -1e300, sx = 0, sy = 0, sxx = 0, sxy = 0;
  int n = 0;
  for (int i = 0; i < c->samples; ++i) {
    const int k = (c->head + i) % MAX_SAMPLES;
    const double x = c->sample_real[k] - (real - WINDOW_SEC), y = c->sample_heard[k];
    if (x < 0) continue;
    ++n;
    sx += x;
    sy += y;
    sxx += x * x;
    sxy += x * y;
    oldest = fmin(oldest, x);
    newest = fmax(newest, x);
  }
  if (n < MIN_SAMPLES || newest - oldest < MIN_WINDOW_SEC) return 1;
  const double den = n * sxx - sx * sx;
  if (fabs(den) < 1e-9) return 1;
  return clamp((n * sxy - sx * sy) / den, 1 - SLOPE_LIMIT, 1 + SLOPE_LIMIT);
}

void song_clock_start(SongClock* c, double real, double time, double settle) {
  memset(c, 0, sizeof *c);
  c->time = time;
  c->rate = c->slope = 1;
  c->last_real = real;
  c->settle = settle;
}

double song_clock_tick(SongClock* c, double real, double heard) {
  const double delta = real - c->last_real;
  if (delta < 0) {
    c->last_real = real;
    return c->time;
  }
  if (!c->locked) {  // this tick keeps the console's time, so nothing steps
    c->time += delta;
    lock(c, real, heard, c->settle);
    return c->time;
  }
  const int jumped = fabs(heard - c->last_heard - fmax(0, real - c->last_heard_real) * c->slope) > JUMP_SEC;
  c->last_real = real;

  double caught_up = 0;
  if (c->catch_up_left > 0) {
    caught_up = jumped ? 0 : fmin(delta, c->catch_up_left);
    c->catch_up_left -= caught_up;
    c->time += delta + caught_up * (c->rate - 1);
    if (jumped || c->catch_up_left == 0) c->rate = 1;
  } else {
    c->time += delta * c->rate;
  }
  if (jumped) {
    lock(c, real, heard, 0);
    return c->time;
  }

  c->last_heard = heard;
  c->last_heard_real = real;
  c->filtered += (heard - c->time - c->filtered) * (1 - exp(-delta / ERROR_FILTER_SEC));
  c->sample_elapsed += delta;
  if (c->sample_elapsed >= SAMPLE_SEC) {
    const int k = (c->head + c->samples) % MAX_SAMPLES;
    if (c->samples < MAX_SAMPLES) ++c->samples;
    else c->head = (c->head + 1) % MAX_SAMPLES;
    c->sample_real[k] = real;
    c->sample_heard[k] = heard;
    c->sample_elapsed = fmod(c->sample_elapsed, SAMPLE_SEC);
  }
  c->slope = slope_at(c, real);
  if (c->catch_up_left > 0) return c->time;

  const double trimmed = delta - caught_up;
  const double limit = fabs(c->filtered) > LOCK_THRESHOLD ? ACQUIRE_TRIM : LOCKED_TRIM;
  c->integral = clamp(c->integral + c->filtered * trimmed * 0.05, -limit, limit);
  const double trim = clamp(0.25 * c->filtered + c->integral, -limit, limit);
  c->rate = towards(c->rate, clamp(c->slope + trim, 1 - MAX_RATE_DEVIATION, 1 + MAX_RATE_DEVIATION), RATE_SLEW * trimmed);
  return c->time;
}
