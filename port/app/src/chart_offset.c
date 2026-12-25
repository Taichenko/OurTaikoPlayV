#include "chart_offset.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979323846
#define BINS (ONSET_FRAME / 2 + 1)

// ---------------------------------------------------------------- the music at 16 kHz, one channel
#define LOBES 6       // of the sinc on each side
#define PASS 0.94     // of half the lower rate, where that is not the file's own
#define KEPT 8192     // frames of the file at hand

struct OnsetBuilder {
  int channels, up, down, half, taps;  // `up` samples come out of every `down` that go in
  float* kernel;                       // `up` phases of `taps` each
  float in[KEPT];
  int held;                            // of them, the first standing at -half
  int phase;                           // of the next sample, between in[half] and the one after it
  float pcm[ONSET_FRAME + ONSET_HOP];  // the frame at hand and the one after it
  int have;
  long long out;                       // samples made
  float window[ONSET_FRAME], cosine[ONSET_FRAME / 2], sine[ONSET_FRAME / 2], before[BINS];
  uint8_t reversed[ONSET_FRAME];
  float* flux;
  int count, room, failed;
};

static int common(int a, int b) { return b ? common(b, a % b) : a; }

static int make_kernel(OnsetBuilder* b, int rate) {
  const int g = common(rate, ONSET_RATE);
  b->up = ONSET_RATE / g;
  b->down = rate / g;
  const double lower = rate > ONSET_RATE ? (double)ONSET_RATE / rate : 1.0;  // against the file's rate
  b->half = (int)ceil(LOBES / lower);
  b->taps = 2 * b->half;
  if (b->taps > KEPT / 4) return 0;
  b->kernel = (float*)malloc((size_t)b->up * (size_t)b->taps * sizeof *b->kernel);
  if (!b->kernel) return 0;
  for (int p = 0; p < b->up; ++p) {
    float* k = b->kernel + p * b->taps;
    double sum = 0;
    for (int i = 0; i < b->taps; ++i) {
      const double x = i - (b->half - 1) - (double)p / b->up, a = PI * x * (lower < 1 ? lower * PASS : 1);
      const double shape = fabs(x) < b->half ? 0.5 + 0.5 * cos(PI * x / b->half) : 0.0;
      k[i] = (float)((fabs(a) < 1e-9 ? 1.0 : sin(a) / a) * shape);
      sum += k[i];
    }
    for (int i = 0; i < b->taps; ++i) k[i] = (float)(k[i] / sum);
  }
  return 1;
}

OnsetBuilder* onsets_begin(int rate, int channels) {
  if (rate < 4000 || rate > 192000 || channels < 1 || channels > 2) return NULL;
  OnsetBuilder* b = (OnsetBuilder*)calloc(1, sizeof *b);
  if (!b) return NULL;
  b->channels = channels;
  if (!make_kernel(b, rate)) {
    free(b->kernel);
    free(b);
    return NULL;
  }
  b->held = b->half - 1;         // silence before the music
  b->have = ONSET_FRAME / 2;     // a frame is centred on its time
  for (int i = 0; i < ONSET_FRAME; ++i) {
    b->window[i] = (float)(0.5 - 0.5 * cos(2 * PI * i / ONSET_FRAME));
    int r = 0;
    for (int bit = 0; bit < 8; ++bit)
      if (i >> bit & 1) r |= 128 >> bit;
    b->reversed[i] = (uint8_t)r;
  }
  for (int i = 0; i < ONSET_FRAME / 2; ++i) {
    b->cosine[i] = (float)cos(-2 * PI * i / ONSET_FRAME);
    b->sine[i] = (float)sin(-2 * PI * i / ONSET_FRAME);
  }
  return b;
}

// The two frames at hand in one transform: one as its real part, one as its imaginary part.
static void two_frames(OnsetBuilder* b, float magnitude[2][BINS]) {
  float re[ONSET_FRAME], im[ONSET_FRAME];
  for (int i = 0; i < ONSET_FRAME; ++i) {
    re[b->reversed[i]] = b->pcm[i] * b->window[i];
    im[b->reversed[i]] = b->pcm[i + ONSET_HOP] * b->window[i];
  }
  for (int length = 2; length <= ONSET_FRAME; length <<= 1) {
    const int half = length >> 1, stride = ONSET_FRAME / length;
    for (int start = 0; start < ONSET_FRAME; start += length)
      for (int k = 0; k < half; ++k) {
        const float wr = b->cosine[k * stride], wi = b->sine[k * stride];
        const int p = start + k, q = p + half;
        const float tr = re[q] * wr - im[q] * wi, ti = re[q] * wi + im[q] * wr;
        re[q] = re[p] - tr;
        im[q] = im[p] - ti;
        re[p] += tr;
        im[p] += ti;
      }
  }
  for (int k = 0; k < BINS; ++k) {
    const int other = (ONSET_FRAME - k) % ONSET_FRAME;
    const float ar = re[k] + re[other], ai = im[k] - im[other], br = im[k] + im[other], bi = re[other] - re[k];
    magnitude[0][k] = 0.5f * sqrtf(ar * ar + ai * ai);
    magnitude[1][k] = 0.5f * sqrtf(br * br + bi * bi);
  }
}

static void flux_of(OnsetBuilder* b, const float magnitude[BINS]) {
  if (b->count == b->room) {
    const int room = b->room ? 2 * b->room : 16384;
    float* more = (float*)realloc(b->flux, (size_t)room * sizeof *more);
    if (!more) {
      b->failed = 1;
      return;
    }
    b->flux = more;
    b->room = room;
  }
  float rise = 0;
  for (int k = 0; k < BINS; ++k) {
    const float compressed = logf(1 + 10 * magnitude[k]);
    if (b->count && compressed > b->before[k]) rise += compressed - b->before[k];
    b->before[k] = compressed;
  }
  b->flux[b->count++] = rise;
}

static void sample(OnsetBuilder* b, float x) {
  b->pcm[b->have++] = x;
  if (b->have < ONSET_FRAME + ONSET_HOP) return;
  float magnitude[2][BINS];
  two_frames(b, magnitude);
  flux_of(b, magnitude[0]);
  flux_of(b, magnitude[1]);
  b->have -= 2 * ONSET_HOP;
  memmove(b->pcm, b->pcm + 2 * ONSET_HOP, (size_t)b->have * sizeof *b->pcm);
}

// What can be made of the frames at hand.
static void resample(OnsetBuilder* b) {
  int at = 0;
  while (at + b->taps <= b->held) {
    const float *k = b->kernel + b->phase * b->taps, *in = b->in + at;
    float sum = 0;
    for (int i = 0; i < b->taps; ++i) sum += in[i] * k[i];
    ++b->out;
    sample(b, sum);
    b->phase += b->down;
    at += b->phase / b->up;
    b->phase %= b->up;
  }
  if (at > b->held) at = b->held;  // unreachable: a step is shorter than the kernel
  b->held -= at;
  memmove(b->in, b->in + at, (size_t)b->held * sizeof *b->in);
}

void onsets_add(OnsetBuilder* b, const int16_t* samples, int frames) {
  while (frames > 0) {
    const int room = KEPT - b->held, n = frames < room ? frames : room;
    float* to = b->in + b->held;
    if (b->channels == 1)
      for (int i = 0; i < n; ++i) to[i] = (float)samples[i] * (1.0f / 32768);
    else
      for (int i = 0; i < n; ++i) to[i] = (float)(samples[2 * i] + samples[2 * i + 1]) * (0.5f / 32768);
    b->held += n;
    samples += n * b->channels;
    frames -= n;
    resample(b);
  }
}

static int smooth(OnsetEnvelope* e, const float* flux, int count) {
  enum { RADIUS = 5 };  // ceil(3 * 6 ms / 4 ms)
  double weights[2 * RADIUS + 1];
  for (int i = -RADIUS; i <= RADIUS; ++i) {
    const double x = i * ONSET_SECONDS / 0.006;
    weights[i + RADIUS] = exp(-0.5 * x * x);
  }
  e->values = (float*)malloc((size_t)count * sizeof *e->values);
  if (!e->values) return 0;
  e->count = count;
  for (int i = 0; i < count; ++i) {
    double sum = 0, weight = 0;
    for (int j = -RADIUS; j <= RADIUS; ++j) {
      if (i + j < 0 || i + j >= count) continue;
      sum += flux[i + j] * weights[j + RADIUS];
      weight += weights[j + RADIUS];
    }
    e->values[i] = (float)(sum / weight);
  }
  return 1;
}

int onsets_end(OnsetBuilder* b, OnsetEnvelope* out) {
  static const int16_t SILENCE[2 * 64];
  memset(out, 0, sizeof *out);
  if (!b) return 0;
  for (int left = b->half; left > 0; left -= 64) onsets_add(b, SILENCE, left < 64 ? left : 64);
  const long long made = b->out;
  const int count = made < 2 * ONSET_FRAME ? 0 : (int)(1 + made / ONSET_HOP);
  while (count && b->count < count && !b->failed) sample(b, 0);
  const int whole = count && !b->failed && smooth(out, b->flux, count);
  free(b->flux);
  free(b->kernel);
  free(b);
  return whole;
}

// ---------------------------------------------------------------- the notes against it (OffsetAnalyzer.cs)
#define LATENCY_MS (-2.7)  // what the detector reads for an impulse
#define STEP 0.001
#define MOST_STEPS 100     // on each side, for the widest window
#define FEWEST_NOTES 16
#define RIVAL 0.95

// By Catmull-Rom between the frames, NaN outside the music.
static double envelope_at(const OnsetEnvelope* e, double seconds) {
  const double x = seconds / ONSET_SECONDS;
  const int last = e->count - 1;
  if (!(x >= 0) || x > last) return NAN;
  const int i = (int)x < e->count - 2 ? (int)x : e->count - 2;
  const float* v = e->values;
  const double t = x - i, p0 = v[i > 0 ? i - 1 : 0], p1 = v[i], p2 = v[i + 1], p3 = v[i + 2 < last ? i + 2 : last];
  return p1 + 0.5 * t * (p2 - p0 + t * (2 * p0 - 5 * p1 + 4 * p2 - p3 + t * (3 * (p1 - p2) + p3 - p0)));
}

static int by_size(const void* a, const void* b) {
  const double x = *(const double*)a, y = *(const double*)b;
  return (x > y) - (x < y);
}

typedef struct { double delta, score; } Peak;
typedef struct {
  double best, best_score, contrast;
  Peak peaks[OFFSET_CANDIDATES];
  int count;
} Scan;

static double score(const OnsetEnvelope* e, const double* notes, int count, double delta) {
  double sum = 0;
  int counted = 0;
  for (int i = 0; i < count; ++i) {
    const double v = envelope_at(e, notes[i] + delta);
    if (isnan(v)) continue;
    sum += v;
    ++counted;
  }
  return counted ? sum / counted : 0;
}

// Where a parabola through three neighbours has its top, in steps from the middle one.
static double vertex(double y0, double y1, double y2) {
  const double d = y0 - 2 * y1 + y2;
  return fabs(d) > 1e-12 ? fmax(-0.5, fmin(0.5, 0.5 * (y0 - y2) / d)) : 0;
}

static Scan scan(const OnsetEnvelope* e, const double* notes, int count, double center, double radius) {
  double scores[2 * MOST_STEPS + 1], sorted[2 * MOST_STEPS + 1];
  int steps = (int)rint(radius / STEP), best = 0;
  if (steps < 1) steps = 1;
  if (steps > MOST_STEPS) steps = MOST_STEPS;
  const int n = 2 * steps + 1;
  for (int i = 0; i < n; ++i) {
    scores[i] = score(e, notes, count, center + (i - steps) * STEP);
    if (scores[i] > scores[best]) best = i;
  }
  Scan r = {.best = center + (best - steps) * STEP, .best_score = scores[best]};
  if (best > 0 && best < n - 1) r.best += vertex(scores[best - 1], scores[best], scores[best + 1]) * STEP;
  memcpy(sorted, scores, (size_t)n * sizeof *sorted);
  qsort(sorted, (size_t)n, sizeof *sorted, by_size);
  const double median = sorted[n / 2];
  r.contrast = median > 0 ? r.best_score / median : INFINITY;
  for (int i = 0; i < n; ++i) {
    const int left = i == 0 || scores[i] >= scores[i - 1], right = i == n - 1 || scores[i] > scores[i + 1];
    if (!left || !right || scores[i] <= median) continue;
    double at = center + (i - steps) * STEP;
    if (i > 0 && i < n - 1) at += vertex(scores[i - 1], scores[i], scores[i + 1]) * STEP;
    int position = r.count;
    while (position > 0 && r.peaks[position - 1].score < scores[i]) --position;
    if (position >= OFFSET_CANDIDATES) continue;
    if (r.count < OFFSET_CANDIDATES) ++r.count;
    memmove(r.peaks + position + 1, r.peaks + position, (size_t)(r.count - 1 - position) * sizeof *r.peaks);
    r.peaks[position] = (Peak){at, scores[i]};
  }
  return r;
}

// A regular pattern scores nearly as well one step of its grid away: of what comes that close to the best, the one
// nearest to a chart that is right is taken.
static void prefer_smallest(Scan* s, double zero) {
  int chosen = 0;
  for (int i = 1; i < s->count; ++i)
    if (s->peaks[i].score >= RIVAL * s->best_score && fabs(s->peaks[i].delta - zero) < fabs(s->peaks[chosen].delta - zero)) chosen = i;
  if (!chosen) return;
  const Peak peak = s->peaks[chosen];
  memmove(s->peaks + 1, s->peaks, (size_t)chosen * sizeof *s->peaks);
  s->peaks[0] = peak;
  s->best = peak.delta;
}

// The spread of the notes' distances to the strongest attack near each of them.
static double scatter(const OnsetEnvelope* e, const double* notes, int count, double delta, double radius) {
  const int span = (int)rint(radius / ONSET_SECONDS);
  const float* v = e->values;
  double* off = (double*)malloc((size_t)count * sizeof *off);
  int n = 0;
  for (int k = 0; off && k < count; ++k) {
    const double center = notes[k] + delta;
    const int middle = (int)rint(center / ONSET_SECONDS), from = middle - span, to = middle + span;
    if (from < 1 || to > e->count - 2) continue;
    int peak = from;
    for (int f = from + 1; f <= to; ++f)
      if (v[f] > v[peak]) peak = f;
    if (peak == from || peak == to || v[peak] <= 0) continue;
    off[n++] = (peak + vertex(v[peak - 1], v[peak], v[peak + 1])) * ONSET_SECONDS - center;
  }
  double spread = NAN;
  if (n) {
    qsort(off, (size_t)n, sizeof *off, by_size);
    const double median = off[n / 2];
    for (int i = 0; i < n; ++i) off[i] = fabs(off[i] - median);
    qsort(off, (size_t)n, sizeof *off, by_size);
    spread = off[n / 2] * 1.4826 * 1000;
  }
  free(off);
  return spread;
}

// How far the best shifts of the chart's four quarters are apart.
static double drift(const OnsetEnvelope* e, const double* notes, int count, double delta, double radius) {
  const int quarter = count / 4;
  if (quarter < 8) return NAN;
  double least = INFINITY, most = -INFINITY;
  for (int q = 0; q < 4; ++q) {
    const int from = q * quarter, to = q == 3 ? count : from + quarter;
    const double local = scan(e, notes + from, to - from, delta, radius).best;
    least = fmin(least, local);
    most = fmax(most, local);
  }
  return (most - least) * 1000;
}

// Sorted, within the music, and those at the same time counted once.
static int prepare(double* times, int count, double duration) {
  int n = 0, kept = 0;
  for (int i = 0; i < count; ++i)
    if (times[i] >= 0 && times[i] <= duration) times[n++] = times[i];
  if (n) qsort(times, (size_t)n, sizeof *times, by_size);
  for (int i = 0; i < n; ++i)
    if (!kept || times[i] - times[kept - 1] > 0.0005) times[kept++] = times[i];
  return kept;
}

// Half of what the notes are usually apart, within 50 to 100 ms.
static double window_of(const double* notes, int count) {
  if (count < 2) return 0.1;
  double* gaps = (double*)malloc((size_t)(count - 1) * sizeof *gaps);
  if (!gaps) return 0.1;
  for (int i = 1; i < count; ++i) gaps[i - 1] = notes[i] - notes[i - 1];
  qsort(gaps, (size_t)(count - 1), sizeof *gaps, by_size);
  const double half = gaps[(count - 1) / 2] / 2;
  free(gaps);
  return fmax(0.05, fmin(0.1, half));
}

static void because(OffsetResult* r, const char* format, double a, double b) {
  const size_t at = strlen(r->reason);
  if (at + 2 >= sizeof r->reason) return;
  if (at) memcpy(r->reason + at, ", ", 3);
  snprintf(r->reason + at + (at ? 2 : 0), sizeof r->reason - at - (at ? 2 : 0), format, a, b);
}

static void judge(OffsetResult* r) {
  if (!(r->contrast >= 1.10)) because(r, "contrast %.2f < %.2f", r->contrast, 1.10);
  if (!(r->scatter_ms <= 20)) because(r, "scatter %.1f ms > %.0f", r->scatter_ms, 20);
  if (r->drift_ms > 25) because(r, "drift %.1f ms > %.0f", r->drift_ms, 25);
  if (r->beyond_window) because(r, "best shift at the edge of +-%.0f ms", r->window_ms, 0);
  if (r->reason[0]) return;
  if (r->candidates > 1 && r->candidate[1].relative >= RIVAL)
    because(r, "rival shift %+.1f ms scores %.0f %%", r->candidate[1].delta_ms, 100 * r->candidate[1].relative);
  if (r->contrast < 1.25) because(r, "contrast %.2f < %.2f", r->contrast, 1.25);
  if (r->scatter_ms > 8) because(r, "scatter %.1f ms > %.0f", r->scatter_ms, 8);
  if (r->drift_ms > 12) because(r, "drift %.1f ms > %.0f", r->drift_ms, 12);
  r->confidence = r->reason[0] ? OFFSET_MEDIUM : OFFSET_HIGH;
}

void offset_measure(const OnsetEnvelope* e, double* times, int count, OffsetResult* out) {
  const int n = prepare(times, count, (e->count - 1) * ONSET_SECONDS);
  const double window = window_of(times, n), latency = LATENCY_MS / 1000;
  *out = (OffsetResult){.delta_ms = NAN, .contrast = NAN, .scatter_ms = NAN, .drift_ms = NAN, .window_ms = window * 1000,
                        .notes = n, .confidence = OFFSET_UNRELIABLE};
  if (n < FEWEST_NOTES) {
    because(out, "only %.0f notes inside the track", n, 0);
    return;
  }
  Scan s = scan(e, times, n, 0, window);
  prefer_smallest(&s, latency);
  out->delta_ms = (s.best - latency) * 1000;
  out->contrast = s.contrast;
  out->beyond_window = fabs(s.best) > window - 2 * STEP;
  out->candidates = s.count;
  for (int i = 0; i < s.count; ++i) {
    out->candidate[i].delta_ms = (s.peaks[i].delta - latency) * 1000;
    out->candidate[i].relative = s.peaks[i].score / s.best_score;
  }
  out->scatter_ms = scatter(e, times, n, s.best, fmin(0.04, window));
  out->drift_ms = drift(e, times, n, s.best, fmin(0.05, window));
  judge(out);
}

float offset_correction(const OffsetResult* r) { return r->confidence == OFFSET_HIGH ? (float)r->delta_ms : 0; }

void offset_told(const OffsetResult* r, char* out, int size) {
  static const char* const SURE[] = {"Unreliable", "Medium", "High"};
  if (isnan(r->delta_ms)) snprintf(out, (size_t)size, "no measurement (%s)", r->reason);
  else
    snprintf(out, (size_t)size, "%+.1f ms %s contrast=%.2f scatter=%.1f drift=%.1f window=+-%.0f notes=%d%s%s%s", r->delta_ms, SURE[r->confidence],
             r->contrast, r->scatter_ms, r->drift_ms, r->window_ms, r->notes, r->reason[0] ? " (" : "", r->reason, r->reason[0] ? ")" : "");
}
