#include "loudness.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979323846

AudioLevel audio_level(double peak, double loudness) {
  AudioLevel l;
  l.peak = isnan(peak) ? 1.0f : (float)fmin(1.0, fmax(0.0, peak));
  l.loudness = isinf(loudness) ? NAN : loudness;
  return l;
}

AudioLevel audio_level_unmeasured(void) { return audio_level(1.0, NAN); }

float audio_level_gain(AudioLevel level, int balance) {
  const float most = level.peak > 0 ? 1.0f / level.peak : 1.0f;
  if (!balance || isnan(level.loudness)) return most;
  return fminf(most, (float)pow(10.0, (LOUDNESS_TARGET - level.loudness) / 20.0));
}

int loudness_begin(LoudnessMeter* m, int rate, int channels) {
  memset(m, 0, sizeof *m);
  if (rate <= 0 || channels < 1 || channels > 2) return 0;
  m->channels = channels;
  m->block_frames = rate >= 10 ? rate / 10 : 1;
  // The filters behind BS.1770's coefficients for 48 kHz, so that any rate measures the same.
  double k = tan(PI * 1681.974450955533 / rate), q = 0.7071752369554196;
  const double vh = pow(10.0, 3.999843853973347 / 20.0), vb = pow(vh, 0.4996667741545416);
  double a0 = 1 + k / q + k * k;
  m->shelf_b[0] = (vh + vb * k / q + k * k) / a0;
  m->shelf_b[1] = 2 * (k * k - vh) / a0;
  m->shelf_b[2] = (vh - vb * k / q + k * k) / a0;
  m->shelf_a[1] = 2 * (k * k - 1) / a0;
  m->shelf_a[2] = (1 - k / q + k * k) / a0;
  k = tan(PI * 38.13547087602444 / rate);
  q = 0.5003270373238773;
  a0 = 1 + k / q + k * k;
  m->pass_b[0] = 1;
  m->pass_b[1] = -2;
  m->pass_b[2] = 1;
  m->pass_a[1] = 2 * (k * k - 1) / a0;
  m->pass_a[2] = (1 - k / q + k * k) / a0;
  return 1;
}

static void block_done(LoudnessMeter* m) {
  if (m->count == m->room) {
    const int room = m->room ? 2 * m->room : 1024;
    double* more = (double*)realloc(m->blocks, (size_t)room * sizeof *more);
    if (!more) {
      m->failed = 1;
      return;
    }
    m->blocks = more;
    m->room = room;
  }
  m->blocks[m->count++] = m->current;
}

// The squares of one channel's next `n` frames, K-weighted: direct form II transposed, the shelf and then the pass.
static double weigh(LoudnessMeter* m, int channel, const int16_t* in, int step, int n) {
  const double b0 = m->shelf_b[0], b1 = m->shelf_b[1], b2 = m->shelf_b[2], a1 = m->shelf_a[1], a2 = m->shelf_a[2];
  const double c1 = m->pass_a[1], c2 = m->pass_a[2];
  double* const kept = m->state[channel];
  double s0 = kept[0], s1 = kept[1], s2 = kept[2], s3 = kept[3], sum = 0;
  int peak = m->peak;
  for (int i = 0; i < n; ++i, in += step) {
    const int whole = *in, size = whole < 0 ? -whole : whole;
    if (size > peak) peak = size;
    const double x = whole * (1.0 / 32768.0), y = b0 * x + s0;
    s0 = b1 * x - a1 * y + s1;
    s1 = b2 * x - a2 * y;
    const double z = y + s2;  // the pass is 1, -2, 1
    s2 = -2 * y - c1 * z + s3;
    s3 = y - c2 * z;
    sum += z * z;
  }
  kept[0] = s0;
  kept[1] = s1;
  kept[2] = s2;
  kept[3] = s3;
  m->peak = peak;
  return sum;
}

void loudness_add(LoudnessMeter* m, const int16_t* samples, int frames) {
  while (frames > 0) {
    const int left = m->block_frames - m->frames, n = frames < left ? frames : left;
    // A file with one channel is heard from both speakers: twice its square.
    if (m->channels == 1) m->current += 2.0 * weigh(m, 0, samples, 1, n);
    else {
      m->current += weigh(m, 0, samples, 2, n);
      m->current += weigh(m, 1, samples + 1, 2, n);
    }
    samples += n * m->channels;
    frames -= n;
    m->frames += n;
    if (m->frames < m->block_frames) continue;
    block_done(m);
    m->current = 0;
    m->frames = 0;
  }
}

static double loudness_of(double power) { return power > 0 ? -0.691 + 10 * log10(power) : -INFINITY; }
static double power_of(double loudness) { return pow(10.0, (loudness + 0.691) / 10); }

static double block_power(const LoudnessMeter* m, int i) {
  return (m->blocks[i] + m->blocks[i + 1] + m->blocks[i + 2] + m->blocks[i + 3]) / (4.0 * m->block_frames);
}

// The mean of the 400 ms blocks above `least`, 0 without any.
static double mean_above(const LoudnessMeter* m, double least) {
  double sum = 0;
  int n = 0;
  for (int i = 0; i + 3 < m->count; ++i) {
    const double p = block_power(m, i);
    if (p > least) sum += p, ++n;
  }
  return n ? sum / n : 0;
}

AudioLevel loudness_level(const LoudnessMeter* m) {
  if (m->failed) return audio_level_unmeasured();
  const double absolute = power_of(-70), relative = power_of(loudness_of(mean_above(m, absolute)) - 10);
  const double gated = mean_above(m, fmax(absolute, relative));
  return audio_level(m->peak / 32768.0, gated > 0 ? loudness_of(gated) : NAN);
}

void loudness_end(LoudnessMeter* m) {
  free(m->blocks);
  m->blocks = NULL;
}
